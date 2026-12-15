// SolixProtocol.h — Anker SOLIX C1000 Bluetooth protocol (no BLE stack inside).
//
// Port of the handshake and telemetry parsing from the open-source SolixBLE
// Python library by flip-dots (MIT): https://github.com/flip-dots/SolixBLE
// Unofficial; not affiliated with Anker.
//
// Packet:  ff 09 | len (2B LE, whole packet) | pattern (3B) | cmd (2B) | payload | xor checksum
// cmd:     bit15 = fragmented, bit14 = encrypted, low 12 bits = message type
// payload: [optional status byte < 0xA1] then TLV entries: key (1B) | len (1B) | data
// Session: AES-128-CBC, key = secret[0..15], IV = secret[16..31]. The key comes from one of:
//   ECDH  - P-256 exchange (0021/0821), older firmware
//   AES   - "legacy AES" (newer C1000 firmware whose 0803 reply has a1 & 0x02 and no a5):
//           0005 asks for AES (a5=02); 4022 (clock) is sent CBC-sealed with key = first 16
//           bytes of our client id, IV = first 16 bytes of the device serial; 4822 returns
//           00 a1 10 <session key>; 4023 binds the client (a1 time, a2 client id, a3 serial).
//           Reference: SolixBLE PR #80 / issue #63 (flip-dots/SolixBLE).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <functional>

struct SolixTelemetry {
  int batteryPercent = -1;           // main unit (key c1)
  int expansionPercent = -1;         // expansion battery (key c2)
  int expansionCount = -1;           // number of expansion batteries fitted (key c5)
  int powerInWatts = -1;             // total input (key af)
  int powerOutWatts = -1;            // total output (key b0)
};

class SolixProtocol {
 public:
  // Called to write a packet to the device's command characteristic.
  using SendFn = std::function<void(const uint8_t* data, size_t len)>;
  // Called whenever a telemetry message has been decoded.
  using TelemetryFn = std::function<void(const SolixTelemetry& t)>;
  // Returns current Unix time (seconds). The device is sent this during the handshake.
  using ClockFn = std::function<uint32_t()>;
  // Optional debug logger.
  using LogFn = std::function<void(const char* msg)>;

  void begin(SendFn send, TelemetryFn onTelemetry, ClockFn clock, const char* posixTz,
             LogFn log = nullptr);

  // Forget the session (call on disconnect).
  void reset();

  // Send the first handshake message. Call after subscribing to notifications,
  // and again if the device has not answered for a while.
  void startNegotiation();

  // Feed every notification received from the telemetry characteristic.
  void onNotification(const uint8_t* data, size_t len);

  bool negotiated() const { return haveSecret_; }
  // True once the encrypted session is fully set up (the C1000 will then keep the link).
  bool secure() const { return sessionReady_; }
  // Ask the device for a full status report (4040). Only does anything when secure().
  void poll();
  // Which login the last handshake used ("ECDH", "AES" or "?").
  const char* methodName() const { return method_ == Method::Aes ? "AES" : method_ == Method::Ecdh ? "ECDH" : "?"; }

  // Exposed for host-side testing.
  bool sharedSecret(uint8_t out[32]) const;

 private:
  static constexpr size_t kMaxPayload = 4096;

  void sendPacket(const uint8_t pattern[3], uint16_t cmd, const uint8_t* payload, size_t len);
  void sendNegotiation(uint16_t cmd, const uint8_t* tlv, size_t len);
  void handleNegotiation(uint16_t cmd, const uint8_t* payload, size_t len);
  void handleTelemetry(const uint8_t* payload, size_t len);
  bool computeSecret(const uint8_t devicePub64[64], bool quiet = false);
  static bool validPoint(const uint8_t k64[64]);
  bool findDeviceKey(const uint8_t* p, size_t len);  // stores into devKey_ if one is in p
  uint8_t devKey_[64] = {0};
  bool haveDevKey_ = false;
  size_t encrypt(const uint8_t* in, size_t len, uint8_t* out, size_t outCap) const;
  size_t decrypt(const uint8_t* in, size_t len, uint8_t* out) const;
  size_t tlvTimeAndUuid(uint8_t* out);
  size_t tlvClock(uint8_t* out);            // the 4022 body: time, id, a3, UTC offset, POSIX tz
  void handleTelemetryTyped(uint16_t msgtype, const uint8_t* p, size_t len);

  enum class Method : uint8_t { Unknown, Ecdh, Aes };
  Method method_ = Method::Unknown;
  int8_t forceMethod_ = -1;                // survives reset(): try the other method next time
  uint8_t serial_[32] = {0};
  uint8_t serialLen_ = 0;
  bool sessionReady_ = false;
  bool decryptWarned_ = false;
  void log(const char* fmt, ...) const;

  SendFn send_;
  TelemetryFn onTelemetry_;
  ClockFn clock_;
  LogFn log_;
  const char* tz_ = "GMT0BST,M3.5.0/1,M10.5.0";

  bool haveSecret_ = false;
  uint8_t secret_[32] = {0};

  uint8_t fragBuf_[kMaxPayload];
  size_t fragLen_ = 0;
  uint8_t fragNext_ = 1;
  uint16_t fragCmd_ = 0;
};
