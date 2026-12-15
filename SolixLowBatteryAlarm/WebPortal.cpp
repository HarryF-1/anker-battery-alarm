// WebPortal.cpp — see WebPortal.h
#include "WebPortal.h"

#include <DNSServer.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

#include "AppLog.h"
#include "Settings.h"
#include "WebPage.h"
#include "config.h"

AppStatus appStatus;

static const char* chipName(uint16_t id);

static WebServer server(80);
static DNSServer dns;
static bool started = false;

// ---------------------------------------------------------------- sessions
static const int kSessions = 4;
static String sessions[kSessions];
static int nextSession = 0;
static int badPins = 0;
static uint32_t lockedUntil = 0;
static uint32_t restartAt = 0;

static String newToken() {
  char buf[33];
  for (int i = 0; i < 4; i++) snprintf(buf + i * 8, 9, "%08lx", (unsigned long)esp_random());
  return String(buf);
}

static bool authed() {
  if (!server.hasHeader("Cookie")) return false;
  String c = server.header("Cookie");
  for (auto& s : sessions)
    if (s.length() && c.indexOf("sid=" + s) >= 0) return true;
  return false;
}

static bool requireAuth() {
  if (authed()) return true;
  server.send(401, "application/json", "{\"error\":\"login\"}");
  return false;
}

// Escapes a string for use inside JSON quotes.
static String jsonEsc(const char* in) {
  String o;
  for (; *in; in++) {
    char c = *in;
    if (c == '"' || c == '\\') o += '\\';
    if ((uint8_t)c >= 0x20) o += c;
  }
  return o;
}

static void sendJson(const String& s) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", s);
}

static void sendError(const String& msg) {
  server.send(400, "application/json", "{\"ok\":false,\"error\":\"" + msg + "\"}");
}

// ---------------------------------------------------------------- handlers
static void handleRoot() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html", WEB_PAGE);
}

static void handleLogin() {
  if (millis() < lockedUntil) {
    sendError("Too many attempts, wait a minute");
    return;
  }
  if (server.arg("pin") != cfg.pin) {
    if (++badPins >= 5) {
      badPins = 0;
      lockedUntil = millis() + 60000;
      logf("Web: 5 wrong PINs, login locked for 60 s");
    }
    delay(400);  // slow down guessing
    sendError("Wrong PIN");
    return;
  }
  badPins = 0;
  String tok = newToken();
  sessions[nextSession] = tok;
  nextSession = (nextSession + 1) % kSessions;
  server.sendHeader("Set-Cookie", "sid=" + tok + "; Path=/; HttpOnly; SameSite=Strict");
  sendJson("{\"ok\":true}");
  logf("Web: logged in from %s", server.client().remoteIP().toString().c_str());
}

static void handleLogout() {
  String c = server.header("Cookie");
  for (auto& s : sessions)
    if (s.length() && c.indexOf("sid=" + s) >= 0) s = "";
  server.sendHeader("Set-Cookie", "sid=; Path=/; Max-Age=0");
  sendJson("{\"ok\":true}");
}

static void handleStatus() {
  if (!requireAuth()) return;
  const AppStatus& a = appStatus;
  long age = a.lastTelemetryMs ? (long)((millis() - a.lastTelemetryMs) / 1000) : -1;
  char buf[640];
  snprintf(buf, sizeof(buf),
           "{\"link\":\"%s\",\"device\":\"%s\",\"battery\":%d,\"main\":%d,\"exp\":%d,"
           "\"expCount\":%d,\"inW\":%d,\"outW\":%d,\"level\":%d,\"levelPct\":%d,\"beeps\":%d,"
           "\"levels\":%d,\"muted\":%s,\"age\":%ld,\"uptime\":%lu,\"heap\":%u,\"clients\":%d,\"locked\":%s,\"lockMac\":\"%s\",\"pick\":%s,\"autoIn\":%d}",
           a.link, jsonEsc(a.device).c_str(), a.battery, a.mainPct, a.expPct, a.expCount, a.inW, a.outW, a.level,
           a.levelPct, a.levelBeeps, cfg.levelCount, a.muted ? "true" : "false", age,
           (unsigned long)(millis() / 1000), (unsigned)ESP.getFreeHeap(),
           WiFi.softAPgetStationNum(), cfg.mac[0] ? "true" : "false", cfg.mac,
           a.choosing ? "true" : "false", a.autoInS);
  sendJson(buf);
}

static void handleDevices() {
  if (!requireAuth()) return;
  sendJson(alarmDevicesJson());
}

static void handlePick() {
  if (!requireAuth()) return;
  String mac = server.arg("mac");
  mac.trim();
  mac.toLowerCase();
  String err;
  if (mac.length() != 17) return sendError("Bad address");
  if (!alarmPickDevice(mac.c_str(), err)) return sendError(err);
  sendJson("{\"ok\":true}");
}

static void handleUnlock() {
  if (!requireAuth()) return;
  alarmUnlock();
  sendJson("{\"ok\":true}");
}

static void handleLog() {
  if (!requireAuth()) return;
  sendJson(logJson(server.arg("since").toInt()));
}

static void handleGetSettings() {
  if (!requireAuth()) return;
  String lv = "[";
  for (int i = 0; i < cfg.levelCount; i++) {
    if (i) lv += ',';
    lv += '[';
    lv += cfg.levelPct[i];
    lv += ',';
    lv += cfg.levelBeeps[i];
    lv += ']';
  }
  lv += ']';
  char buf[960];
  snprintf(buf, sizeof(buf),
           "{\"levels\":%s,\"maxLevels\":%d,\"maxBeeps\":%d,"
           "\"repeat\":%d,\"hyst\":%d,\"chargeW\":%d,\"exp\":%s,\"chirp\":%s,"
           "\"lostAlarm\":%s,\"lostMin\":%d,\"passive\":%s,\"toneHz\":%d,\"beepMs\":%d,"
           "\"gapMs\":%d,\"mac\":\"%s\",\"apSsid\":\"%s\",\"apOpen\":%s,\"host\":\"%s\","
           "\"fw\":\"%s\",\"built\":\"%s %s\",\"chip\":\"%s\",\"otaMax\":%u}",
           lv.c_str(), kMaxLevels, kMaxBeeps, cfg.repeatMin, cfg.hysteresisPct, cfg.chargingWatts,
           cfg.includeExpansion ? "true" : "false", cfg.startupChirp ? "true" : "false",
           cfg.linkLostAlarm ? "true" : "false", cfg.linkLostMin,
           cfg.passiveBuzzer ? "true" : "false", cfg.toneHz, cfg.beepMs, cfg.gapMs, cfg.mac,
           jsonEsc(cfg.apSsid).c_str(), cfg.apPass[0] ? "false" : "true", HOSTNAME,
           FIRMWARE_VERSION, __DATE__, __TIME__, chipName(CONFIG_IDF_FIRMWARE_CHIP_ID),
           (unsigned)(esp_ota_get_next_update_partition(nullptr)
                          ? esp_ota_get_next_update_partition(nullptr)->size
                          : 0));
  sendJson(buf);
}

// Reads an int field; returns false (and sets err) if missing or out of range.
static bool argInt(const char* name, int lo, int hi, int16_t& out, String& err) {
  if (!server.hasArg(name)) {
    err = String("Missing ") + name;
    return false;
  }
  long v = server.arg(name).toInt();
  if (v < lo || v > hi) {
    err = String(name) + " must be " + lo + "-" + hi;
    return false;
  }
  out = (int16_t)v;
  return true;
}

static bool argBool(const char* name) { return server.arg(name) == "1"; }

// Alarm list from the page, e.g. "50:1,40:2,30:3". Validates, sorts highest first.
static bool parseLevels(const String& in, Settings& n, String& err) {
  int16_t pct[kMaxLevels], beeps[kMaxLevels];
  int count = 0, pos = 0;
  String s = in;
  s.trim();
  if (!s.length()) {
    err = "Add at least one alarm";
    return false;
  }
  while (pos <= (int)s.length()) {
    int comma = s.indexOf(',', pos);
    if (comma < 0) comma = s.length();
    String item = s.substring(pos, comma);
    pos = comma + 1;
    item.trim();
    if (!item.length()) continue;
    int colon = item.indexOf(':');
    if (colon < 0) {
      err = "Each alarm needs a percentage and a beep count";
      return false;
    }
    long p = item.substring(0, colon).toInt(), b = item.substring(colon + 1).toInt();
    if (count >= kMaxLevels) {
      err = String("You can have up to ") + kMaxLevels + " alarms";
      return false;
    }
    if (p < 1 || p > 99) {
      err = "Alarm percentages must be 1-99";
      return false;
    }
    if (b < 1 || b > kMaxBeeps) {
      err = String("Beeps must be 1-") + kMaxBeeps;
      return false;
    }
    for (int i = 0; i < count; i++)
      if (pct[i] == p) {
        err = String("Two alarms are both set to ") + p + "%";
        return false;
      }
    pct[count] = p;
    beeps[count] = b;
    count++;
  }
  if (!count) {
    err = "Add at least one alarm";
    return false;
  }
  memset(n.levelPct, 0, sizeof(n.levelPct));
  memset(n.levelBeeps, 0, sizeof(n.levelBeeps));
  n.levelCount = count;
  for (int i = 0; i < count; i++) {
    n.levelPct[i] = pct[i];
    n.levelBeeps[i] = beeps[i];
  }
  settingsSortLevels(n);
  return true;
}

static void handleSaveSettings() {
  if (!requireAuth()) return;
  Settings n = cfg;  // edit a copy, apply only if everything validates
  String err;
  bool ok = argInt("repeat", 0, 240, n.repeatMin, err) && argInt("hyst", 0, 20, n.hysteresisPct, err) &&
            argInt("chargeW", 0, 2000, n.chargingWatts, err) &&
            argInt("lostMin", 1, 120, n.linkLostMin, err) &&
            argInt("toneHz", 100, 10000, n.toneHz, err) && argInt("beepMs", 20, 2000, n.beepMs, err) &&
            argInt("gapMs", 20, 2000, n.gapMs, err);
  if (!ok) return sendError(err);
  if (!parseLevels(server.arg("levels"), n, err)) return sendError(err);
  bool levelsDiffer = n.levelCount != cfg.levelCount ||
                      memcmp(n.levelPct, cfg.levelPct, sizeof(n.levelPct)) ||
                      memcmp(n.levelBeeps, cfg.levelBeeps, sizeof(n.levelBeeps));

  n.includeExpansion = argBool("exp");
  n.startupChirp = argBool("chirp");
  n.linkLostAlarm = argBool("lostAlarm");
  n.passiveBuzzer = argBool("passive");

  String mac = server.arg("mac");
  mac.trim();
  mac.toLowerCase();
  if (mac.length() && mac.length() != 17) return sendError("MAC must look like e8:ee:cc:12:34:56");
  strlcpy(n.mac, mac.c_str(), sizeof(n.mac));

  String pin = server.arg("newPin");
  if (pin.length()) {
    bool digits = pin.length() >= 4 && pin.length() <= 8;
    for (char c : pin) digits = digits && isdigit(c);
    if (!digits) return sendError("PIN must be 4-8 digits");
    strlcpy(n.pin, pin.c_str(), sizeof(n.pin));
  }

  String ssid = server.arg("apSsid");
  ssid.trim();
  if (ssid.length() < 1 || ssid.length() > 32) return sendError("Network name must be 1-32 characters");
  strlcpy(n.apSsid, ssid.c_str(), sizeof(n.apSsid));
  if (argBool("apOpen")) {
    n.apPass[0] = 0;
  } else {
    String pass = server.arg("newApPass");
    if (pass.length()) {
      if (pass.length() < 8 || pass.length() > 63) return sendError("Wi-Fi password must be 8-63 characters");
      strlcpy(n.apPass, pass.c_str(), sizeof(n.apPass));
    } else if (!cfg.apPass[0]) {
      return sendError("Enter a Wi-Fi password (or tick open network)");
    }
  }

  bool restart = strcmp(n.apSsid, cfg.apSsid) || strcmp(n.apPass, cfg.apPass);
  bool macChanged = strcmp(n.mac, cfg.mac);
  cfg = n;
  if (!settingsSave()) return sendError("Could not write flash");
  logf("Web: settings saved%s", restart ? " (restarting to apply Wi-Fi changes)" : "");
  sendJson(restart ? "{\"ok\":true,\"restart\":true}" : "{\"ok\":true,\"restart\":false}");
  if (levelsDiffer) alarmLevelsChanged();
  if (restart) restartAt = millis() + 1500;
  else if (macChanged) alarmSettingsChanged();
}

static void handleResetDefaults() {
  if (!requireAuth()) return;
  settingsDefaults();
  settingsSave();
  logf("Web: settings reset to defaults, restarting");
  sendJson("{\"ok\":true,\"restart\":true}");
  restartAt = millis() + 1500;
}

static void handleTest() {
  if (!requireAuth()) return;
  int n = constrain((int)server.arg("beeps").toInt(), 1, kMaxBeeps);
  sendJson("{\"ok\":true}");
  alarmTestBeep(n);
}

static void handleMute() {
  if (!requireAuth()) return;
  alarmMute();
  sendJson("{\"ok\":true}");
}

// ---------------------------------------------------------------- firmware update
// Upload a .bin (Arduino IDE: Sketch > Export Compiled Binary, the file WITHOUT
// "merged" in its name). It is written to the spare app slot; the running
// firmware is only replaced once the new image has been fully written and checked.
#ifndef CONFIG_IDF_FIRMWARE_CHIP_ID
#define CONFIG_IDF_FIRMWARE_CHIP_ID 0xFFFF
#endif

static bool otaAuthed = false;
static bool otaStarted = false;
static String otaError;
static size_t otaBytes = 0;

static const char* chipName(uint16_t id) {
  switch (id) {
    case 0x0000: return "ESP32";
    case 0x0002: return "ESP32-S2";
    case 0x0005: return "ESP32-C3";
    case 0x0009: return "ESP32-S3";
    case 0x000C: return "ESP32-C2";
    case 0x000D: return "ESP32-C6";
    case 0x0010: return "ESP32-H2";
    default: return "another chip";
  }
}

// Checks the start of the file is an application image for this chip.
static bool otaCheckHeader(const uint8_t* d, size_t n) {
  if (n < 0x24) {
    otaError = "File too small to be firmware";
    return false;
  }
  if (d[0] != 0xE9) {
    otaError = "Not an ESP32 firmware file";
    return false;
  }
  uint16_t chip = d[12] | (d[13] << 8);
  if (chip != CONFIG_IDF_FIRMWARE_CHIP_ID) {
    otaError = String("This file is for ") + chipName(chip) + ", but this board is " +
               chipName(CONFIG_IDF_FIRMWARE_CHIP_ID);
    return false;
  }
  // esp_app_desc_t magic sits right after the image + first segment headers
  uint32_t magic = d[0x20] | (d[0x21] << 8) | (d[0x22] << 16) | ((uint32_t)d[0x23] << 24);
  if (magic != 0xABCD5432) {
    otaError = "That looks like the \"merged\" file. Upload the .bin without \"merged\" in its name";
    return false;
  }
  return true;
}

static void handleUpdateUpload() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    otaAuthed = authed();
    otaStarted = false;
    otaError = "";
    otaBytes = 0;
    if (!otaAuthed) return;
    logf("Update: receiving %s", up.filename.c_str());
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (!otaAuthed || otaError.length()) return;
    if (!otaStarted) {
      if (!otaCheckHeader(up.buf, up.currentSize)) {
        logf("Update: rejected - %s", otaError.c_str());
        return;
      }
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
        otaError = String("Can't start update: ") + Update.errorString() +
                   ". Check the partition scheme includes OTA";
        logf("Update: %s", otaError.c_str());
        return;
      }
      otaStarted = true;
    }
    if (Update.write(up.buf, up.currentSize) != up.currentSize) {
      otaError = String("Write failed: ") + Update.errorString();
      logf("Update: %s", otaError.c_str());
      Update.abort();
      otaStarted = false;
      return;
    }
    otaBytes += up.currentSize;
  } else if (up.status == UPLOAD_FILE_END) {
    if (!otaAuthed || !otaStarted || otaError.length()) return;
    if (!Update.end(true)) {
      otaError = String("Firmware check failed: ") + Update.errorString();
      logf("Update: %s", otaError.c_str());
      otaStarted = false;
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (otaStarted) Update.abort();
    otaStarted = false;
    otaError = "Upload interrupted";
    logf("Update: upload interrupted, keeping current firmware");
  }
}

static void handleUpdateDone() {
  if (!otaAuthed) {
    server.send(401, "application/json", "{\"error\":\"login\"}");
    return;
  }
  if (otaError.length() || !otaStarted) {
    if (!otaError.length()) otaError = "No file received";
    String msg = otaError;
    msg.replace("\"", "'");
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"" + msg + "\"}");
    return;
  }
  logf("Update: %u bytes written and checked, restarting into new firmware", (unsigned)otaBytes);
  sendJson("{\"ok\":true}");
  restartAt = millis() + 1500;
}

static void handleRestart() {
  if (!requireAuth()) return;
  sendJson("{\"ok\":true}");
  restartAt = millis() + 1000;
}

// Anything else. With the captive portal on, phones are sent to the page (sign-in
// pop-up). With it off, unknown addresses just get a short "not found" page.
static void handleNotFound() {
#if CAPTIVE_PORTAL
  server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
  server.send(302, "text/plain", "");
#else
  server.send(404, "text/html",
              "<!doctype html><meta name=viewport content='width=device-width'>"
              "<p style='font:16px system-ui;padding:16px'>Not found. "
              "<a href='/'>Open the SOLIX Alarm page</a></p>");
#endif
}

// ---------------------------------------------------------------- public
void webBegin() {
  WiFi.mode(WIFI_AP);
  bool open = !cfg.apPass[0];
  if (!WiFi.softAP(cfg.apSsid, open ? nullptr : cfg.apPass)) {
    logf("Web: could not start access point");
    return;
  }
  WiFi.setSleep(true);  // required while Bluetooth is also running
  IPAddress ip = WiFi.softAPIP();

#if CAPTIVE_PORTAL
  dns.start(53, "*", ip);  // answer every name with our IP -> phones show a sign-in pop-up
#endif
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);

  const char* headers[] = {"Cookie"};
  server.collectHeaders(headers, 1);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/login", HTTP_POST, handleLogin);
  server.on("/api/logout", HTTP_POST, handleLogout);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/log", HTTP_GET, handleLog);
  server.on("/api/devices", HTTP_GET, handleDevices);
  server.on("/api/pick", HTTP_POST, handlePick);
  server.on("/api/unlock", HTTP_POST, handleUnlock);
  server.on("/api/settings", HTTP_GET, handleGetSettings);
  server.on("/api/settings", HTTP_POST, handleSaveSettings);
  server.on("/api/defaults", HTTP_POST, handleResetDefaults);
  server.on("/api/test", HTTP_POST, handleTest);
  server.on("/api/mute", HTTP_POST, handleMute);
  server.on("/api/restart", HTTP_POST, handleRestart);
  server.on("/api/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.onNotFound(handleNotFound);
  server.begin();
  started = true;

  logf("Web: network \"%s\" (%s), page http://%s.local or http://%s", cfg.apSsid,
       open ? "open" : "password protected", HOSTNAME, ip.toString().c_str());
}

void webLoop() {
  if (!started) return;
#if CAPTIVE_PORTAL
  dns.processNextRequest();
#endif
  server.handleClient();
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) ESP.restart();
}
