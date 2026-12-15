# Anker Battery Alarm

ESP32-C3 low-battery alarm for Anker SOLIX C1000 power stations. Connects over Bluetooth and beeps
when the battery drops to levels you set, with a phone-friendly settings page served over its own Wi-Fi.

<img width="639" height="463" alt="ESP32C3 Buzzer" src="https://github.com/user-attachments/assets/4c95aee0-26ed-4bbb-82a2-4be06c5be09d" />
<p align="center">
  <img src="https://github.com/user-attachments/assets/9cd756df-cd6b-4868-abb5-067b06e756ab" width="250" alt="Status tab">
  &nbsp;&nbsp;
  <img src="https://github.com/user-attachments/assets/9f45b836-aeeb-442e-88ee-3ccea4541ce7" width="250" alt="Settings tab">
</p>

[![Build firmware](https://github.com/HarryF-1/anker-battery-alarm/actions/workflows/build.yml/badge.svg)](https://github.com/HarryF-1/anker-battery-alarm/actions/workflows/build.yml)

**Ready-made firmware:** the latest `.bin` is on the [Releases page](https://github.com/HarryF-1/anker-battery-alarm/releases).

It talks to an Anker SOLIX C1000 / C1000X directly over Bluetooth — no cloud,
no Anker account, no Wi-Fi required — and beeps when the battery runs low.

| Battery | Alarm (defaults) |
|---|---|
| ≤ 20 % | 1 beep |
| ≤ 10 % | 2 beeps |
| ≤ 5 % | 3 beeps |

You can add, remove and change alarms on the web page: up to 10 of them, each
with its own percentage and 1-20 beeps (e.g. 50/40/30/20/10 % with 1-5 beeps).

The warning sounds as soon as a level is crossed, then repeats every 5 minutes
while discharging (silent while charging). Press the BOOT button to mute
repeats until the next level. All of this is adjustable in `config.h`.

## Parts
- Any ESP32 dev board with Bluetooth (ESP32-WROOM, ESP32-C3, ESP32-S3 all fine)
- Buzzer: 3.3 V **active** buzzer (simplest) or a passive piezo
- Optional: NPN transistor (2N2222 / S8050) + 1 kΩ resistor for a 5 V or louder buzzer

## Wiring
Small 3.3 V active buzzer:
```
GPIO25 ──── buzzer +
GND    ──── buzzer −
```
5 V / louder buzzer (via transistor):
```
GPIO25 ── 1kΩ ── base (NPN)
                 emitter ── GND
                 collector ── buzzer − ;  buzzer + ── 5V
```
You can power the ESP32 from one of the C1000's USB ports.

## ESP32-C3 (e.g. C3 Super Mini)
Works too. In the Arduino IDE pick board **"ESP32C3 Dev Module"** and set
**USB CDC On Boot → Enabled** (otherwise the Serial Monitor stays blank).
The buzzer goes on **GPIO4** and the mute button is the board's BOOT button (GPIO9);
both are set automatically in `config.h`.

## Install
The first install has to go over USB from the Arduino IDE. After that, updates can go
through the web page (see *Updating over Wi-Fi*).

The sketch is in the `SolixLowBatteryAlarm` folder.

1. Arduino IDE → Boards Manager → install **esp32** by Espressif (3.x).
2. Library Manager → install **NimBLE-Arduino** by h2zero (2.x).
3. Open `SolixLowBatteryAlarm.ino`, check `config.h` (buzzer pin, Wi-Fi name, password, PIN).
4. **Tools → Partition Scheme → "Minimal SPIFFS (1.9MB APP with OTA)"**.
   Wi-Fi + Bluetooth together don't fit the default partition.
5. Upload, open Serial Monitor at 115200 baud.

## Web page
The ESP32 creates its own Wi-Fi network:

| | Default |
|---|---|
| Network | `SOLIX-Alarm` |
| Password | `solixalarm` |
| Page | http://solix-alarm.local or http://192.168.4.1 |
| PIN | `1234` |

Join the network from your phone. It will say the network has **no internet**:
choose to stay connected, then open **http://192.168.4.1** in your normal
browser (Chrome, Safari). Change the password and PIN on the Settings tab
straight away.

(The automatic sign-in pop-up is off by default, because on Android it stops
Chrome reaching the page and its pop-up window can't pick files for firmware
updates. Set `CAPTIVE_PORTAL true` in `config.h` if you want it back.)

- **Status**: battery %, input/output watts, alarm level, test-beep and mute buttons.
- **Monitor**: live copy of the serial monitor (refreshes every second). Use **Copy** to put the whole log on the clipboard. Scroll up to read back; auto-scroll pauses by itself and resumes when you scroll to the bottom.
- **Settings**: up to 10 alarms (each a % and 1-20 beeps; add, remove and test
  each one), repeat interval, charging threshold,
  buzzer type/tone/timing, power station MAC, Wi-Fi name/password, PIN.
  Saved to flash; survive power cuts. Wi-Fi changes restart the ESP32.

## Several power stations in the room
With the alarm **unlocked** (default) it listens for C1000s. If two or more are in range, the web
page pops up a list with signal strength and a rough distance (from this alarm) so you can tell them
apart; tap **Connect** on one. If only one has been in range for `AUTO_PICK_SECONDS` (20 s) it connects
to that one by itself. Either way the alarm then **locks** (padlock on the Status tab) and from then on
searches only for that unit, even after a reboot. Press **Unlock** to disconnect and search for others.
Distance is only an estimate; tune `RSSI_AT_1M` / `PATH_LOSS_EXP` in `config.h`.

## Bluetooth login (C1000 firmware differences)
The C1000 says during the handshake which login it accepts. Older firmware uses an ECDH key
exchange; newer firmware asks for an AES login instead (the "legacy AES" path documented by the
SolixBLE project). The alarm reads that and picks the matching one, logging for example
`C1000 login options a1=02 a3=04 a5=no -> using AES login`. When the login completes the log says
`secure link up` and the C1000 keeps the connection. If the C1000 refuses a login, the alarm tries
the other method on the next connection.

Until the login completes, some C1000s close the link after about 38 s. The alarm copes with that:
the alarm level is remembered across reconnects, so a level crossed while the link was down sounds
on the first reading after reconnecting.

## Updating over Wi-Fi
After the first USB upload, updates can go through the web page. Get the `.bin` one of two ways:

- **From GitHub (no PC needed):** open the [Releases page](https://github.com/HarryF-1/anker-battery-alarm/releases)
  on your phone and download `anker-battery-alarm-vX.Y.Z-esp32c3.bin`. It is built for the
  ESP32-C3 with the OTA partition scheme.
- **From the Arduino IDE:** **Sketch → Export Compiled Binary** writes `.bin` files into the
  sketch folder under `build/…`. Use `SolixLowBatteryAlarm.ino.bin`, **not** the one with
  `merged` in its name.

Then:

1. Join the alarm's Wi-Fi and open http://192.168.4.1.
2. **Settings → Firmware → Choose File**, pick the `.bin`, then **Install update**.
3. It uploads, checks the file, and restarts into the new version (about 30 s).
   Settings are kept.

A file for the wrong board, the `merged` file, or an interrupted upload is
rejected, and the current firmware keeps running. Needs the
"Minimal SPIFFS (… with OTA)" partition scheme. Bump `FIRMWARE_VERSION` in
`config.h` so the page shows which version is running.

### Making a new release (for the maintainer)
GitHub builds the `.bin` itself (`.github/workflows/build.yml`):

1. Bump `FIRMWARE_VERSION` in `SolixLowBatteryAlarm/config.h` (e.g. `"1.5.1"`) and push.
2. Start the release, whichever is handiest:
   - **Actions** tab → **Build firmware** → **Run workflow** → tick **Publish as a GitHub
     Release** → **Run workflow**. The tag (`v1.5.1`) is taken from `FIRMWARE_VERSION`. Notes
     come from `.github/release-notes/v1.5.1.md` if you add one, otherwise from the commits.
   - Or **Releases → Draft a new release**, create the tag `v1.5.1` (it must match
     `FIRMWARE_VERSION`), write the notes and **Publish**.
   - Or push the tag from git: `git tag v1.5.1 && git push origin v1.5.1`.
3. A few minutes later the `.bin` appears on the Release. If the tag and `FIRMWARE_VERSION`
   don't match, the build stops with an error saying so.

Every push to `main` is also built, as a check that it still compiles; that `.bin` is kept
under the run on the **Actions** tab.

Five wrong PINs lock the login for a minute. If you forget the PIN, bump
`SETTINGS_VERSION` in `config.h` and re-upload to restore the defaults.

Android phones sometimes don't resolve `.local` names — use 192.168.4.1 there.

Expected output in the Serial Monitor (or the Monitor tab):
```
Scanning for C1000...
Found Anker SOLIX C1000  [e8:xx:xx:xx:xx:xx]
Connected, MTU 512
  [solix] -> handshake 0001
  ...
  [solix] session key established
Battery 87% (main 87%, exp 0%)  in 0W  out 1W
```

## Notes
- Turn on Bluetooth on the C1000 (it's on whenever the unit is on). While the
  ESP32 is connected, your phone may not be able to connect over Bluetooth at
  the same time; the Anker app over Wi-Fi is unaffected.
- **C1000 Gen 2 is not supported** — it uses a different message set.
- With a BP1000 expansion battery fitted, the alarm uses the average of both
  packs (set `INCLUDE_EXPANSION_BATTERY false` to use the main unit only).
- If the handshake keeps stalling, set `WIFI_SSID` / `WIFI_PASSWORD` in
  `config.h` so the ESP32 gets the real time from your router at boot.
- The defaults in `config.h` (network password `solixalarm`, PIN `1234`) are public here, so
  change them on the Settings tab after the first install.
- Anker has no official API. This uses the protocol reverse-engineered by the
  [SolixBLE](https://github.com/flip-dots/SolixBLE) project (MIT); a firmware
  update from Anker could break it.
