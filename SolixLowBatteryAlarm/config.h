// config.h — build-time options and the factory defaults.
//
// Everything marked [web] can also be changed on the web page and is saved
// in flash; the value here is only used on first boot or after a
// "Reset to defaults". To force these values again, also bump SETTINGS_VERSION.
#pragma once

#define SETTINGS_VERSION  1
#define FIRMWARE_VERSION  "1.5.0"   // shown on the web page; bump when you change the code

// ---------- Web page / access point ----------
#define AP_SSID           "SOLIX-Alarm"   // [web] Wi-Fi network the ESP32 creates
#define AP_PASSWORD       "solixalarm"    // [web] 8-63 chars, or "" for an open network
#define WEB_PIN           "1234"          // [web] 4-8 digit PIN for the page
#define HOSTNAME          "solix-alarm"   // page at http://solix-alarm.local (or 192.168.4.1)

// Sign-in pop-up when a phone joins the network. Off by default: while a phone
// shows "Requires authorisation", Android only lets its sign-in window use the
// network, and that window can't pick files (so firmware updates fail) and
// Chrome can't reach the page. With it off the phone shows "No internet":
// choose to stay connected and open http://192.168.4.1 in your browser.
#define CAPTIVE_PORTAL    false

// ---------- Buzzer ----------
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define BUZZER_PIN        4      // ESP32-C3 (e.g. C3 Super Mini): GPIO4
#else
#define BUZZER_PIN        25     // classic ESP32: GPIO25
#endif
#define BUZZER_IS_PASSIVE false  // [web] false = active buzzer, true = passive piezo (tone)
#define BUZZER_TONE_HZ    2700   // [web] passive buzzer only
#define BEEP_MS           180    // [web] length of each beep
#define BEEP_GAP_MS       180    // [web] silence between beeps in a group

// ---------- Alarm levels ----------
// Default alarms (add, remove and edit them on the web page, up to 10).
// At or below each percentage, the alarm sounds the matching number of beeps. [web]
#define DEFAULT_ALARM_PERCENT { 20, 10, 5 }
#define DEFAULT_ALARM_BEEPS   {  1,  2, 3 }

#define REPEAT_EVERY_MIN  5      // [web] repeat the warning every N minutes (0 = once only)
#define HYSTERESIS_PCT    2      // [web] must rise this far above a level before it re-arms
#define CHARGING_WATTS    15     // [web] input above this counts as charging -> no repeats

// Use combined charge of C1000 + BP1000 expansion battery (average) if fitted. [web]
#define INCLUDE_EXPANSION_BATTERY true

// ---------- Extras ----------
// BOOT button: press to silence repeats until the next lower level. -1 to disable.
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define MUTE_BUTTON_PIN   9      // BOOT button on ESP32-C3 boards
#else
#define MUTE_BUTTON_PIN   0      // BOOT button on classic ESP32 boards
#endif
#define STARTUP_CHIRP     true   // [web] short chirp when the first reading arrives
#define LINK_LOST_ALARM   true   // [web] one long beep if no data for LINK_LOST_MIN minutes
#define LINK_LOST_MIN     3      // [web]

// ---------- Power station ----------
// Blank = unlocked: the alarm looks for C1000s and, if more than one is in range,
// asks you on the web page which to use. Picking one (or auto-connecting to a lone
// unit) LOCKS to it by saving its Bluetooth MAC here; press Unlock on the Status
// tab to search again. You can also type a MAC by hand, e.g. "e8:ee:cc:12:34:56". [web]
#define SOLIX_MAC         ""
#define SOLIX_NAME_MATCH  "C1000"   // advertised name must contain this
// Unlocked search: if exactly one C1000 has been in range for this many seconds,
// connect to it (and lock to it) without asking.
#define AUTO_PICK_SECONDS 20
// Rough distance shown on the picker, from signal strength (RSSI). It is only an
// estimate: walls, batteries and orientation move it a lot.
#define RSSI_AT_1M        -59    // typical RSSI at 1 m; raise/lower to calibrate
#define PATH_LOSS_EXP     2.5    // 2.0 open space ... 3.0+ cluttered room
#define POSIX_TZ          "GMT0BST,M3.5.0/1,M10.5.0"   // UK time; sent during handshake

// ---------- Optional Wi-Fi time sync ----------
// The handshake includes a timestamp. Without this the sketch sends its
// build time plus uptime. If the handshake stalls, fill these in: at boot the
// ESP32 joins your router briefly for NTP time, then starts its own network.
#define WIFI_SSID         ""
#define WIFI_PASSWORD     ""
