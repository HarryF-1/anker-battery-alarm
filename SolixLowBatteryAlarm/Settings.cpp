// Settings.cpp — see Settings.h
#include "Settings.h"

#include <Preferences.h>
#include <ctype.h>
#include <string.h>

#include "config.h"

Settings cfg;

static const char* kNamespace = "solixalarm";
static const char* kKey = "cfg";
static const uint32_t kVersion = 0x51A50000u | SETTINGS_VERSION;

// Layout used by the first release (fixed 3 alarms). Kept so saved settings
// (Wi-Fi name, password, PIN...) survive the upgrade.
struct SettingsV1 {
  uint32_t version;
  int16_t levelPct[3];
  int16_t levelBeeps[3];
  int16_t repeatMin;
  int16_t hysteresisPct;
  int16_t chargingWatts;
  bool includeExpansion;
  bool startupChirp;
  bool linkLostAlarm;
  int16_t linkLostMin;
  bool passiveBuzzer;
  int16_t toneHz;
  int16_t beepMs;
  int16_t gapMs;
  char mac[18];
  char pin[9];
  char apSsid[33];
  char apPass[64];
};

static void copyStr(char* dst, size_t cap, const char* src) {
  strncpy(dst, src, cap - 1);
  dst[cap - 1] = 0;
}

void settingsDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.version = kVersion;
  const int16_t pct[] = DEFAULT_ALARM_PERCENT;
  const int16_t beeps[] = DEFAULT_ALARM_BEEPS;
  static_assert(sizeof(pct) == sizeof(beeps), "DEFAULT_ALARM_PERCENT and _BEEPS need the same length");
  cfg.levelCount = sizeof(pct) / sizeof(pct[0]);
  if (cfg.levelCount > kMaxLevels) cfg.levelCount = kMaxLevels;
  for (int i = 0; i < cfg.levelCount; i++) {
    cfg.levelPct[i] = pct[i];
    cfg.levelBeeps[i] = beeps[i];
  }
  settingsSortLevels(cfg);
  cfg.repeatMin = REPEAT_EVERY_MIN;
  cfg.hysteresisPct = HYSTERESIS_PCT;
  cfg.chargingWatts = CHARGING_WATTS;
  cfg.includeExpansion = INCLUDE_EXPANSION_BATTERY;
  cfg.startupChirp = STARTUP_CHIRP;
  cfg.linkLostAlarm = LINK_LOST_ALARM;
  cfg.linkLostMin = LINK_LOST_MIN;
  cfg.passiveBuzzer = BUZZER_IS_PASSIVE;
  cfg.toneHz = BUZZER_TONE_HZ;
  cfg.beepMs = BEEP_MS;
  cfg.gapMs = BEEP_GAP_MS;
  copyStr(cfg.mac, sizeof(cfg.mac), SOLIX_MAC);
  for (char* c = cfg.mac; *c; c++) *c = tolower(*c);
  copyStr(cfg.pin, sizeof(cfg.pin), WEB_PIN);
  copyStr(cfg.apSsid, sizeof(cfg.apSsid), AP_SSID);
  copyStr(cfg.apPass, sizeof(cfg.apPass), AP_PASSWORD);
}

void settingsSortLevels(Settings& s) {
  // highest % first; simple insertion sort (at most 10 entries)
  for (int i = 1; i < s.levelCount; i++) {
    int16_t p = s.levelPct[i], b = s.levelBeeps[i];
    int j = i - 1;
    while (j >= 0 && s.levelPct[j] < p) {
      s.levelPct[j + 1] = s.levelPct[j];
      s.levelBeeps[j + 1] = s.levelBeeps[j];
      j--;
    }
    s.levelPct[j + 1] = p;
    s.levelBeeps[j + 1] = b;
  }
}

static bool migrateV1(const SettingsV1& o) {
  if ((o.version & 0xFFFF0000u) != 0x51A50000u) return false;
  settingsDefaults();  // fills new fields
  cfg.levelCount = 3;
  for (int i = 0; i < 3; i++) {
    cfg.levelPct[i] = o.levelPct[i];
    cfg.levelBeeps[i] = o.levelBeeps[i];
  }
  cfg.repeatMin = o.repeatMin;
  cfg.hysteresisPct = o.hysteresisPct;
  cfg.chargingWatts = o.chargingWatts;
  cfg.includeExpansion = o.includeExpansion;
  cfg.startupChirp = o.startupChirp;
  cfg.linkLostAlarm = o.linkLostAlarm;
  cfg.linkLostMin = o.linkLostMin;
  cfg.passiveBuzzer = o.passiveBuzzer;
  cfg.toneHz = o.toneHz;
  cfg.beepMs = o.beepMs;
  cfg.gapMs = o.gapMs;
  copyStr(cfg.mac, sizeof(cfg.mac), o.mac);
  copyStr(cfg.pin, sizeof(cfg.pin), o.pin);
  copyStr(cfg.apSsid, sizeof(cfg.apSsid), o.apSsid);
  copyStr(cfg.apPass, sizeof(cfg.apPass), o.apPass);
  settingsSortLevels(cfg);
  return true;
}

void settingsLoad() {
  Preferences p;
  size_t n = 0;
  bool ok = false, migrated = false;
  if (p.begin(kNamespace, true)) {
    n = p.getBytesLength(kKey);
    if (n == sizeof(Settings)) {
      p.getBytes(kKey, &cfg, n);
      ok = cfg.version == kVersion && cfg.levelCount >= 1 && cfg.levelCount <= kMaxLevels;
    } else if (n == sizeof(SettingsV1)) {
      SettingsV1 old;
      p.getBytes(kKey, &old, n);
      ok = migrated = migrateV1(old);
    }
    p.end();
  }
  if (!ok) settingsDefaults();
  if (migrated) settingsSave();
}

bool settingsSave() {
  Preferences p;
  if (!p.begin(kNamespace, false)) return false;
  bool ok = p.putBytes(kKey, &cfg, sizeof(cfg)) == sizeof(cfg);
  p.end();
  return ok;
}
