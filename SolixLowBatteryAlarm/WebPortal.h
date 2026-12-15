// WebPortal.h — the ESP32's own Wi-Fi network + PIN-protected web page.
#pragma once
#include <Arduino.h>

// Live values shown on the Status tab (written by the main sketch).
struct AppStatus {
  const char* link = "Starting";
  int battery = -1;       // value the alarm uses
  int mainPct = -1;
  int expPct = -1;
  int expCount = -1;
  int inW = -1;
  int outW = -1;
  int level = 0;          // 0 = OK, else index of the active alarm (1 = highest %)
  int levelPct = 0;       // the active alarm's threshold
  int levelBeeps = 0;     // and its beep count
  bool muted = false;
  bool choosing = false;  // several C1000s in range, waiting for the user to pick
  int autoInS = -1;       // seconds until a lone C1000 is auto-selected (-1 = n/a)
  uint32_t lastTelemetryMs = 0;
  char device[48] = "";
};
extern AppStatus appStatus;

// Implemented in the main sketch, called from the page.
void alarmTestBeep(int count);
void alarmMute();
void alarmSettingsChanged();
void alarmLevelsChanged();
bool alarmPickDevice(const char* mac, String& err);  // lock onto a C1000 seen while searching
void alarmUnlock();                                  // forget the lock, search for others
String alarmDevicesJson();                           // C1000s currently in range, for the picker

void webBegin();
void webLoop();
