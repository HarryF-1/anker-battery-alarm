// Settings.h — runtime settings, saved in flash (NVS) and editable from the web page.
#pragma once
#include <stdint.h>

static const int kMaxLevels = 10;   // most alarms you can set up on the page
static const int kMaxBeeps = 20;    // most beeps one alarm can sound

struct Settings {
  uint32_t version;

  // alarm
  int16_t levelCount;                // how many alarms are in use (1..kMaxLevels)
  int16_t levelPct[kMaxLevels];      // highest first, e.g. 50 / 40 / 30 / 20 / 10
  int16_t levelBeeps[kMaxLevels];    // beeps for each, e.g. 1 / 2 / 3 / 4 / 5
  int16_t repeatMin;
  int16_t hysteresisPct;
  int16_t chargingWatts;
  bool includeExpansion;
  bool startupChirp;
  bool linkLostAlarm;
  int16_t linkLostMin;

  // buzzer
  bool passiveBuzzer;
  int16_t toneHz;
  int16_t beepMs;
  int16_t gapMs;

  // connection / access
  char mac[18];       // optional C1000 MAC filter, lowercase
  char pin[9];        // web PIN
  char apSsid[33];
  char apPass[64];
};

extern Settings cfg;

void settingsDefaults();
void settingsLoad();
void settingsSortLevels(Settings& s);   // puts alarms highest % first
bool settingsSave();
