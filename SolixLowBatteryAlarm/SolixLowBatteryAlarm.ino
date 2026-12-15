// SolixLowBatteryAlarm — ESP32 + buzzer low-battery warning for Anker SOLIX C1000(X)
//
// Connects to the power station directly over Bluetooth LE (no cloud), reads the
// battery %, and beeps:   <= 20%  1 beep    <= 10%  2 beeps    <= 5%  3 beeps
//
// It also runs its own Wi-Fi network ("SOLIX-Alarm") with a PIN-protected page at
// http://solix-alarm.local (or http://192.168.4.1): live status, live serial
// monitor, and all alarm/buzzer settings (saved in flash).
//
// Requires: ESP32 board package 3.x, library "NimBLE-Arduino" by h2zero (2.x).
// Use a partition scheme with >= 1.5 MB app space, e.g. "Minimal SPIFFS" or
// "Huge APP" (Tools > Partition Scheme) — Wi-Fi + Bluetooth together are large.
// Protocol port of SolixBLE by flip-dots (MIT). Unofficial; not affiliated with Anker.

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <math.h>
#include <time.h>

#include "AppLog.h"
#include "Settings.h"
#include "SolixProtocol.h"
#include "WebPortal.h"
#include "config.h"

// ---------------------------------------------------------------- BLE ids
static const NimBLEUUID kAdvertisedService("ff09");
static const NimBLEUUID kTelemetryChar("8c850003-0302-41c5-b46e-cf057c562025");
static const NimBLEUUID kCommandChar("8c850002-0302-41c5-b46e-cf057c562025");

// ---------------------------------------------------------------- state
enum class Link { Scanning, Connecting, Handshaking, Running };
static Link linkState = Link::Scanning;

static SolixProtocol proto;
static NimBLEClient* client = nullptr;
static NimBLERemoteCharacteristic* cmdChr = nullptr;
static NimBLEAddress targetAddr;
static char targetName[40] = "";
static volatile bool targetFound = false;
static volatile bool disconnected = false;
static volatile bool reconnectRequested = false;

// Notifications arrive on the BLE task; queue them and handle in loop().
struct Notif {
  uint16_t len;
  uint8_t data[256];
};
static QueueHandle_t notifQueue;

static uint32_t lastPacketMs = 0, lastTelemetryMs = 0, handshakeStartMs = 0;
static uint32_t buildEpoch = 0;
static bool haveNtp = false;

// alarm state
static int activeLevel = 0;  // 0 = OK, else 1..cfg.levelCount (1 = highest %)
static volatile bool levelsChanged = false;
static void publishAlarmState();
static uint32_t lastBeepMs = 0;
static bool muted = false;
static bool firstReading = true;
static bool linkLostBeeped = false;
static bool everConnected = false;
static int connectCount = 0;   // connections made since boot (handshake chatter is only logged for the first)

static void setLink(Link l) {
  linkState = l;
  static const char* names[] = {"Scanning", "Connecting", "Handshaking", "Connected"};
  appStatus.link = names[(int)l];
}

// ---------------------------------------------------------------- buzzer
// Passive buzzer: the LEDC (PWM) peripheral is set up from scratch for every beep, at an
// exact 50% duty. Relying on tone()/noTone() left the PWM in a stale state after a while
// (tone drifting / muffled until the frequency setting was changed).
static bool toneActive = false;
static void toneStop() {
  if (!toneActive) return;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(BUZZER_PIN, 0);
  ledcDetach(BUZZER_PIN);
#else
  ledcWrite(7, 0);
  ledcDetachPin(BUZZER_PIN);
#endif
  toneActive = false;
}
static void toneStart(int hz) {
  toneStop();
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(BUZZER_PIN, hz, 8);
  ledcWrite(BUZZER_PIN, 128);
#else
  ledcSetup(7, hz, 8);
  ledcAttachPin(BUZZER_PIN, 7);
  ledcWrite(7, 128);
#endif
  toneActive = true;
}
static void buzzerOn() {
  if (cfg.passiveBuzzer) toneStart(cfg.toneHz);
  else digitalWrite(BUZZER_PIN, HIGH);
}
static void buzzerOff() {
  toneStop();
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
}
static void beep(int count, int onMs = -1) {
  if (onMs < 0) onMs = cfg.beepMs;
  for (int i = 0; i < count; i++) {
    buzzerOn();
    delay(onMs);
    buzzerOff();
    if (i < count - 1) delay(cfg.gapMs);
  }
}

// Called from the web page
void alarmTestBeep(int count) {
  logf("Test: %d beep(s)", count);
  beep(count);
}
void alarmMute() {
  if (activeLevel > 0 && !muted) {
    muted = true;
    publishAlarmState();
    logf("Muted until next level");
  }
}
void alarmSettingsChanged() {
  // MAC filter changed: reconnect so the new filter applies
  reconnectRequested = true;
}
void alarmLevelsChanged() {
  // Alarm list edited: re-check the current % against the new list (quietly)
  levelsChanged = true;
}

// ---------------------------------------------------------------- time
static uint32_t parseBuildEpoch() {
  // __DATE__ "Oct 15 2026", __TIME__ "21:47:00"
  static const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char m[4] = {0};
  int d, y, hh, mm, ss;
  sscanf(__DATE__, "%3s %d %d", m, &d, &y);
  sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  struct tm t = {};
  t.tm_year = y - 1900;
  t.tm_mon = (strstr(months, m) - months) / 3;
  t.tm_mday = d;
  t.tm_hour = hh;
  t.tm_min = mm;
  t.tm_sec = ss;
  setenv("TZ", "UTC0", 1);
  tzset();
  return (uint32_t)mktime(&t);
}

static uint32_t nowEpoch() {
  if (haveNtp) return (uint32_t)time(nullptr);
  return buildEpoch + millis() / 1000;
}

static void syncTimeOverWifi() {
  if (strlen(WIFI_SSID) == 0) return;
  logf("Wi-Fi: joining %s for time sync...", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(200);
  if (WiFi.status() == WL_CONNECTED) {
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    start = millis();
    while (time(nullptr) < 1700000000 && millis() - start < 10000) delay(200);
    haveNtp = time(nullptr) > 1700000000;
  }
  logf(haveNtp ? "Wi-Fi: time synced" : "Wi-Fi: time sync failed, using build time");
  WiFi.disconnect(true);
}

// ---------------------------------------------------------------- alarm logic
static int levelFor(int pct, int current) {
  // Alarms are sorted highest % first, so a lower battery gives a higher index.
  // Hysteresis: once in a level, stay there until pct rises hysteresisPct above it.
  int lvl = 0;
  for (int i = 0; i < cfg.levelCount; i++)
    if (pct <= cfg.levelPct[i]) lvl = i + 1;
  if (current > cfg.levelCount) current = cfg.levelCount;
  if (lvl < current && pct <= cfg.levelPct[current - 1] + cfg.hysteresisPct) lvl = current;
  return lvl;
}

static void publishAlarmState() {
  appStatus.level = activeLevel;
  appStatus.levelPct = activeLevel ? cfg.levelPct[activeLevel - 1] : 0;
  appStatus.levelBeeps = activeLevel ? cfg.levelBeeps[activeLevel - 1] : 0;
  appStatus.muted = muted;
}

static void onTelemetry(const SolixTelemetry& t) {
  lastTelemetryMs = millis();
  linkLostBeeped = false;
  if (linkState != Link::Running) {
    setLink(Link::Running);
    logf("Receiving data from %s", targetName);
  }

  int pct = t.batteryPercent;
  if (cfg.includeExpansion && t.expansionCount > 0 && t.expansionPercent >= 0)
    pct = (t.batteryPercent + t.expansionPercent) / 2;  // C1000 and BP1000 are equal size
  bool charging = t.powerInWatts > cfg.chargingWatts;

  appStatus.battery = pct;
  appStatus.mainPct = t.batteryPercent;
  appStatus.expPct = t.expansionPercent;
  appStatus.expCount = t.expansionCount;
  appStatus.inW = t.powerInWatts;
  appStatus.outW = t.powerOutWatts;
  appStatus.lastTelemetryMs = lastTelemetryMs;

  static int lastLogged = -1;
  if (pct != lastLogged) {
    logf("Battery %d%% (main %d%%, exp %d%%)  in %dW  out %dW", pct, t.batteryPercent,
         t.expansionPercent, t.powerInWatts, t.powerOutWatts);
    lastLogged = pct;
  }

  if (firstReading) {
    firstReading = false;
    if (cfg.startupChirp) beep(1, 40);
  }

  if (levelsChanged) {  // alarm list was edited: adopt the new level without beeping
    levelsChanged = false;
    activeLevel = levelFor(pct, 0);
    lastBeepMs = millis();
    logf("Alarm list updated: %d alarm(s), battery %d%% is %s", cfg.levelCount, pct,
         activeLevel ? "in an alarm band" : "above all alarms");
  }

  int lvl = levelFor(pct, activeLevel);
  if (lvl > activeLevel) {  // dropped into a lower band -> warn now
    activeLevel = lvl;
    muted = false;
    logf("ALARM: battery %d%% (at or below %d%%) -> %d beep(s)", pct, cfg.levelPct[lvl - 1],
         cfg.levelBeeps[lvl - 1]);
    beep(cfg.levelBeeps[lvl - 1]);
    lastBeepMs = millis();
  } else if (lvl < activeLevel) {  // recovered (charged back up)
    activeLevel = lvl;
    muted = false;
    if (lvl) logf("Battery back up to %d%%, now in the %d%% alarm band", pct, cfg.levelPct[lvl - 1]);
    else logf("Battery back up to %d%%, above all alarms", pct);
  } else if (lvl > 0 && cfg.repeatMin > 0 && !muted && !charging &&
             millis() - lastBeepMs > (uint32_t)cfg.repeatMin * 60000UL) {
    beep(cfg.levelBeeps[lvl - 1]);
    lastBeepMs = millis();
  }
  publishAlarmState();
}

// ---------------------------------------------------------------- C1000s in range
// While unlocked, every C1000 heard is kept here (strongest signal first on the
// web picker). The BLE task writes it, loop() reads it, so it sits behind a mutex.
struct Cand {
  bool used = false;
  NimBLEAddress addr;
  char mac[18] = "";
  char name[40] = "";
  float rssi = -100;
  uint32_t lastMs = 0;
};
static const int kMaxCand = 8;
static const uint32_t kKeepMs = 30000;   // forget a unit not heard for this long
static Cand cands[kMaxCand];
static SemaphoreHandle_t candMutex = nullptr;
static char pickPending[18] = "";        // MAC chosen on the web page, handled in loop()
static uint32_t singleSinceMs = 0;       // when exactly one C1000 first became the only one
static uint32_t lastScanKickMs = 0;

static float distanceM(float rssi) {
  return powf(10.0f, ((float)RSSI_AT_1M - rssi) / (10.0f * (float)PATH_LOSS_EXP));
}

static void clearCands() {
  if (!candMutex) return;
  xSemaphoreTake(candMutex, portMAX_DELAY);
  for (auto& c : cands) c.used = false;
  xSemaphoreGive(candMutex);
}

// BLE task: remember (or refresh) a C1000 that was just heard.
static void noteCandidate(const NimBLEAdvertisedDevice* dev, const std::string& name,
                          const std::string& mac) {
  if (!candMutex) return;
  float rssi = (float)dev->getRSSI();
  uint32_t now = millis();
  bool isNew = false;
  xSemaphoreTake(candMutex, portMAX_DELAY);
  int slot = -1, oldest = 0;
  for (int i = 0; i < kMaxCand; i++) {
    if (cands[i].used && mac == cands[i].mac) { slot = i; break; }
  }
  if (slot < 0) {
    for (int i = 0; i < kMaxCand; i++) if (!cands[i].used) { slot = i; break; }
  }
  if (slot < 0) {  // full: replace the one heard longest ago
    for (int i = 1; i < kMaxCand; i++) if (cands[i].lastMs < cands[oldest].lastMs) oldest = i;
    slot = oldest;
  }
  Cand& c = cands[slot];
  if (!c.used || mac != c.mac) {
    isNew = true;
    c.used = true;
    c.addr = dev->getAddress();
    snprintf(c.mac, sizeof(c.mac), "%s", mac.c_str());
    c.rssi = rssi;
  } else {
    c.rssi = (now - c.lastMs < 15000) ? 0.5f * c.rssi + 0.5f * rssi : rssi;  // smooth the jumps
  }
  const char* nm = name.empty() ? "C1000" : name.c_str();
  size_t k = 0;
  for (; nm[k] && k < sizeof(c.name) - 1; k++) {
    char ch = nm[k];
    c.name[k] = (ch == '"' || ch == '\\' || (uint8_t)ch < 0x20) ? ' ' : ch;
  }
  c.name[k] = 0;
  c.lastMs = now;
  xSemaphoreGive(candMutex);
  if (isNew) logf("Heard %s [%s] %d dBm (~%.1f m)", nm, mac.c_str(), (int)rssi, distanceM(rssi));
}

// Lock onto candidate `i` and let the state machine connect to it.
static void selectCandidate(int i, const char* why) {
  xSemaphoreTake(candMutex, portMAX_DELAY);
  targetAddr = cands[i].addr;
  snprintf(targetName, sizeof(targetName), "%s", cands[i].name);
  strlcpy(cfg.mac, cands[i].mac, sizeof(cfg.mac));
  xSemaphoreGive(candMutex);
  settingsSave();
  logf("Locked to %s [%s] (%s)", targetName, cfg.mac, why);
  singleSinceMs = 0;
  pickPending[0] = 0;
  appStatus.choosing = false;
  appStatus.autoInS = -1;
  targetFound = true;
  NimBLEDevice::getScan()->stop();
}

// loop(): unlocked search. Applies the web pick, or auto-selects a lone C1000.
static void manageCandidates() {
  if (!candMutex) return;
  uint32_t now = millis();
  int live = 0, only = -1, picked = -1;
  xSemaphoreTake(candMutex, portMAX_DELAY);
  for (int i = 0; i < kMaxCand; i++) {
    if (!cands[i].used) continue;
    if (now - cands[i].lastMs > kKeepMs) { cands[i].used = false; continue; }
    live++;
    only = i;
    if (pickPending[0] && strcmp(pickPending, cands[i].mac) == 0) picked = i;
  }
  xSemaphoreGive(candMutex);

  if (pickPending[0]) {
    if (picked >= 0) { selectCandidate(picked, "chosen on the web page"); return; }
    logf("The chosen power station is no longer in range");
    pickPending[0] = 0;
  }

  appStatus.choosing = live >= 2;
  if (live != 1) {
    singleSinceMs = 0;
    appStatus.autoInS = -1;
    return;
  }
  if (!singleSinceMs) singleSinceMs = now ? now : 1;
  uint32_t waited = now - singleSinceMs, need = (uint32_t)AUTO_PICK_SECONDS * 1000UL;
  appStatus.autoInS = waited >= need ? 0 : (int)((need - waited + 999) / 1000);
  if (waited >= need) selectCandidate(only, "the only C1000 in range");
}

// ---- called from the web page
bool alarmPickDevice(const char* mac, String& err) {
  if (linkState != Link::Scanning) {
    err = "Already connected - press Unlock first";
    return false;
  }
  bool found = false;
  xSemaphoreTake(candMutex, portMAX_DELAY);
  for (auto& c : cands) if (c.used && strcmp(c.mac, mac) == 0) found = true;
  xSemaphoreGive(candMutex);
  if (!found) {
    err = "That power station is no longer in range";
    return false;
  }
  strlcpy(pickPending, mac, sizeof(pickPending));
  return true;
}

void alarmUnlock() {
  if (!cfg.mac[0]) return;
  logf("Unlocked from %s - searching for any C1000", cfg.mac);
  cfg.mac[0] = 0;
  settingsSave();
  pickPending[0] = 0;
  singleSinceMs = 0;
  clearCands();
  reconnectRequested = true;  // drops the link (if any) and restarts the search
}

String alarmDevicesJson() {
  int order[kMaxCand], n = 0;
  uint32_t now = millis();
  String o;
  o.reserve(900);
  o += "{\"locked\":";
  o += cfg.mac[0] ? "true" : "false";
  o += ",\"list\":[";
  if (candMutex) {
    xSemaphoreTake(candMutex, portMAX_DELAY);
    for (int i = 0; i < kMaxCand; i++) if (cands[i].used) order[n++] = i;
    for (int a = 1; a < n; a++) {  // strongest signal first
      int v = order[a], b = a - 1;
      while (b >= 0 && cands[order[b]].rssi < cands[v].rssi) { order[b + 1] = order[b]; b--; }
      order[b + 1] = v;
    }
    for (int k = 0; k < n; k++) {
      const Cand& c = cands[order[k]];
      char buf[200];
      snprintf(buf, sizeof(buf), "%s{\"mac\":\"%s\",\"name\":\"%s\",\"rssi\":%d,\"dist\":%.1f,\"age\":%lu}",
               k ? "," : "", c.mac, c.name, (int)c.rssi, distanceM(c.rssi),
               (unsigned long)((now - c.lastMs) / 1000));
      o += buf;
    }
    xSemaphoreGive(candMutex);
  }
  o += "]}";
  return o;
}

// ---------------------------------------------------------------- BLE
class ScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* dev) override {
    std::string name = dev->getName();
    if (cfg.mac[0]) {  // locked: only the chosen unit matters
      if (targetFound || dev->getAddress().toString() != std::string(cfg.mac)) return;
      targetAddr = dev->getAddress();
      snprintf(targetName, sizeof(targetName), "%s", name.empty() ? "C1000" : name.c_str());
      targetFound = true;
      NimBLEDevice::getScan()->stop();
      return;
    }
    // unlocked: note every C1000 heard; loop() decides (pick / auto-connect)
    bool match = name.find(SOLIX_NAME_MATCH) != std::string::npos &&
                 name.find("Gen 2") == std::string::npos &&
                 (dev->isAdvertisingService(kAdvertisedService) ||
                  name.find("SOLIX") != std::string::npos);
    if (match) noteCandidate(dev, name, dev->getAddress().toString());
  }
} scanCallbacks;

class ClientCallbacks : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient*, int reason) override {
    logf("Disconnected (reason %d%s) after %lus", reason,
         reason == 531 ? ": the C1000 closed the link" : "",
         (unsigned long)((millis() - handshakeStartMs) / 1000));
    disconnected = true;
  }
} clientCallbacks;

static void onNotify(NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
  if (len > sizeof(Notif::data)) return;
  Notif n;
  n.len = len;
  memcpy(n.data, data, len);
  xQueueSend(notifQueue, &n, 0);
}

static void sendToDevice(const uint8_t* data, size_t len) {
  if (!cmdChr) return;
  bool withResponse = cmdChr->canWrite();
  if (!cmdChr->writeValue(data, len, withResponse)) logf("Write failed");
}

static void startScan() {
  setLink(Link::Scanning);
  targetFound = false;
  singleSinceMs = 0;
  appStatus.choosing = false;
  appStatus.autoInS = -1;
  clearCands();
  lastScanKickMs = millis();
  if (cfg.mac[0]) logf("Locked to %s - scanning for it...", cfg.mac);
  else logf("Unlocked - searching for C1000 power stations...");
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&scanCallbacks, false);
  scan->setActiveScan(true);
  scan->setInterval(160);  // leave radio time for Wi-Fi
  scan->setWindow(80);
  scan->start(0, false, true);  // scan until found
}

static void dropConnection() {
  if (client && client->isConnected()) client->disconnect();
  cmdChr = nullptr;
  proto.reset();
  xQueueReset(notifQueue);
}

static bool connectAndSubscribe() {
  setLink(Link::Connecting);
  logf("Found %s [%s], connecting...", targetName, targetAddr.toString().c_str());
  snprintf(appStatus.device, sizeof(appStatus.device), "%s · %s", targetName,
           targetAddr.toString().c_str());
  if (!client) {
    client = NimBLEDevice::createClient();
    client->setClientCallbacks(&clientCallbacks, false);
    client->setConnectTimeout(10 * 1000);
  }
  if (!client->connect(targetAddr)) {
    logf("Connect failed");
    return false;
  }
  logf("Connected, MTU %u", client->getMTU());

  NimBLERemoteCharacteristic* telChr = nullptr;
  cmdChr = nullptr;
  for (auto* svc : client->getServices(true)) {
    if (!telChr) telChr = svc->getCharacteristic(kTelemetryChar);
    if (!cmdChr) cmdChr = svc->getCharacteristic(kCommandChar);
  }
  if (!telChr || !cmdChr) {
    logf("Solix characteristics not found - is this a C1000 (not Gen 2)?");
    client->disconnect();
    return false;
  }
  if (!telChr->subscribe(true, onNotify)) {
    logf("Subscribe failed");
    client->disconnect();
    return false;
  }

  disconnected = false;
  everConnected = true;
  connectCount++;
  setLink(Link::Handshaking);
  handshakeStartMs = lastPacketMs = millis();
  proto.reset();
  proto.startNegotiation();
  return true;
}

// ---------------------------------------------------------------- setup / loop
void setup() {
  Serial.begin(115200);
  delay(300);
  logBegin();
  logf("SOLIX C1000 low battery alarm starting");

  settingsLoad();
  pinMode(BUZZER_PIN, OUTPUT);
  buzzerOff();
  if (MUTE_BUTTON_PIN >= 0) pinMode(MUTE_BUTTON_PIN, INPUT_PULLUP);

  buildEpoch = parseBuildEpoch();
  syncTimeOverWifi();
  webBegin();

  candMutex = xSemaphoreCreateMutex();
  notifQueue = xQueueCreate(24, sizeof(Notif));
  proto.begin(sendToDevice, onTelemetry, nowEpoch, POSIX_TZ,
              [](const char* m) {
                // The C1000 drops this link every ~38 s, so keep the log readable: handshake
                // details only for the first connection after boot.
                if (connectCount > 1 && strstr(m, "handshake")) return;
                logf("  [solix] %s", m);
              });

  NimBLEDevice::init("");
  NimBLEDevice::setMTU(512);  // C1000 sends packets of up to 253 bytes
  startScan();
}

void loop() {
  webLoop();

  // Handle queued notifications
  Notif n;
  while (xQueueReceive(notifQueue, &n, 0) == pdTRUE) {
    lastPacketMs = millis();
    proto.onNotification(n.data, n.len);
  }

  // Mute button: silence repeats until the next lower level
  if (MUTE_BUTTON_PIN >= 0 && activeLevel > 0 && !muted && digitalRead(MUTE_BUTTON_PIN) == LOW) {
    alarmMute();
    beep(1, 40);
  }

  // Settings changed which device to use
  if (reconnectRequested) {
    reconnectRequested = false;
    logf("Device lock changed, reconnecting");
    if (client && client->isConnected()) {
      dropConnection();  // onDisconnect -> rescan
    } else {
      NimBLEDevice::getScan()->stop();
      startScan();
    }
  }

  // Connection state machine
  if (disconnected) {
    disconnected = false;
    dropConnection();
    delay(1000);  // short: the alarm is blind while the link is down
    startScan();
  }

  switch (linkState) {
    case Link::Scanning:
      if (!cfg.mac[0] && !targetFound) {
        manageCandidates();
        // restart the scan now and then so signal strengths stay fresh
        if (!targetFound && millis() - lastScanKickMs > 4000) {
          lastScanKickMs = millis();
          NimBLEDevice::getScan()->start(0, false, true);
        }
      }
      if (targetFound) {
        if (!connectAndSubscribe()) {
          dropConnection();
          delay(3000);
          startScan();
        }
      } else if (!NimBLEDevice::getScan()->isScanning()) {
        startScan();
      }
      break;

    case Link::Handshaking:
      if (proto.negotiated()) break;  // waiting for first telemetry
      if (millis() - lastPacketMs > 15000) {  // no reply: retry from stage 0
        logf("Handshake stalled, retrying");
        lastPacketMs = millis();
        proto.reset();
        proto.startNegotiation();
      }
      if (millis() - handshakeStartMs > 90000) {
        logf("Handshake timed out, reconnecting");
        dropConnection();
      }
      break;

    case Link::Running:
    case Link::Connecting:
      break;
  }

  // Secure link: ask for a status report every 30 s. The C1000 only pushes data when something
  // changes, so this keeps readings fresh and stops the no-telemetry watchdog firing.
  static uint32_t lastPollMs = 0;
  static bool wasSecure = false;
  if (proto.secure() && (linkState == Link::Running || linkState == Link::Handshaking)) {
    if (!wasSecure || millis() - lastPollMs > 30000) {
      lastPollMs = millis();
      if (wasSecure) proto.poll();  // the protocol already polled once when the link came up
    }
    wasSecure = true;
  } else {
    wasSecure = false;
  }

  // Handshake done but no telemetry for 2 min, or running but silent -> reconnect
  if ((linkState == Link::Running || (linkState == Link::Handshaking && proto.negotiated())) &&
      millis() - max(lastTelemetryMs, handshakeStartMs) > 120000) {
    logf("No telemetry, reconnecting");
    dropConnection();
  }

  // Link-lost warning: one long beep
  if (cfg.linkLostAlarm && everConnected && !firstReading && !linkLostBeeped &&
      millis() - lastTelemetryMs > (uint32_t)cfg.linkLostMin * 60000UL) {
    logf("WARNING: no data from power station");
    beep(1, 1000);
    linkLostBeeped = true;
  }

  delay(5);
}
