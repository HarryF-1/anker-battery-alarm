// SolixProtocol.cpp — see SolixProtocol.h
#include "SolixProtocol.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

#include "mbedtls/aes.h"
#include "mbedtls/bignum.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/ecp.h"

#if defined(ARDUINO) || defined(ESP_PLATFORM)
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#else
#include <esp_system.h>
#endif
static int rngFill(void*, unsigned char* buf, size_t len) {
  esp_fill_random(buf, len);
  return 0;
}
#else
#include <stdlib.h>
static int rngFill(void*, unsigned char* buf, size_t len) {  // host builds (tests) only
  for (size_t i = 0; i < len; i++) buf[i] = (unsigned char)rand();
  return 0;
}
#endif

namespace {

// UUID string the app identifies itself with during the handshake.
const char kAppUuid[] = "b2dc0b17-b75d-4abf-ba6e-ec7c997c23e7";

// Fixed ECDH key pair used by SolixBLE (P-256). The private key only protects
// a short-range Bluetooth link to your own power station.
const uint8_t kPrivateKey[32] = {
    0x7d, 0xfb, 0xea, 0x61, 0xcd, 0x95, 0xce, 0xe4, 0x9c, 0x45, 0x8a, 0xd7, 0x41, 0x9e, 0x81, 0x7f,
    0x1a, 0xde, 0x9a, 0x66, 0x13, 0x6d, 0xe3, 0xc7, 0xd5, 0x78, 0x7a, 0xf1, 0x45, 0x8e, 0x39, 0xf4};
const uint8_t kPublicKey[64] = {
    0x06, 0x0e, 0xa1, 0x68, 0xf2, 0x32, 0xae, 0xdb, 0x37, 0xfb, 0x2d, 0x12, 0x0c, 0x49, 0x18, 0x03,
    0x29, 0xac, 0x72, 0xab, 0x5e, 0xc3, 0xeb, 0x8f, 0xd3, 0x0a, 0x2f, 0x25, 0x2d, 0xc5, 0xe1, 0x51,
    0xda, 0xbc, 0xcd, 0x9b, 0x1d, 0xc1, 0xe2, 0x88, 0x70, 0x4c, 0xa7, 0x60, 0xa0, 0xd8, 0xc9, 0x18,
    0xe5, 0xc9, 0x48, 0x23, 0xa1, 0xf6, 0x09, 0xa4, 0xbf, 0x07, 0xfb, 0x4c, 0x33, 0xee, 0x21, 0x90};

const uint8_t kPatternNegotiation[3] = {0x03, 0x00, 0x01};

constexpr uint8_t kChannelNegotiation = 0x01;
constexpr uint8_t kChannelSession = 0x0F;
constexpr uint8_t kChannelApp = 0x11;

// Message types that carry telemetry (0300 / c402 / c405 with flags stripped).
bool isTelemetryType(uint16_t msgtype) {
  return msgtype == 0x300 || msgtype == 0x402 || msgtype == 0x405 || msgtype == 0x840;
}

const uint8_t kPatternCommand[3] = {0x03, 0x00, 0x0F};

// Seconds WEST of UTC for the given POSIX zone at time t (UK: 0 in winter, -3600 in summer).
// The sketch keeps the process zone at UTC, so switch briefly and restore it.
int32_t secondsWest(const char* tz, uint32_t t) {
  time_t tt = (time_t)t;
  struct tm g, l;
  gmtime_r(&tt, &g);
  setenv("TZ", tz, 1);
  tzset();
  localtime_r(&tt, &l);
  setenv("TZ", "UTC0", 1);
  tzset();
  long east = (l.tm_hour - g.tm_hour) * 3600L + (l.tm_min - g.tm_min) * 60L;
  int dd = l.tm_yday - g.tm_yday;
  if (dd == 1 || dd < -1) east += 86400L;
  else if (dd == -1 || dd > 1) east -= 86400L;
  return (int32_t)(-east);
}

size_t putTlv(uint8_t* out, uint8_t key, const uint8_t* data, size_t len) {
  out[0] = key;
  out[1] = (uint8_t)len;
  memcpy(out + 2, data, len);
  return 2 + len;
}

// Finds a TLV entry. Returns pointer to its data (incl. type byte) or nullptr.
const uint8_t* findTlv(const uint8_t* p, size_t len, uint8_t key, uint8_t* outLen) {
  size_t i = (len > 0 && p[0] < 0xA1) ? 1 : 0;  // skip reply status byte
  while (i + 2 <= len) {
    uint8_t k = p[i], l = p[i + 1];
    if (i + 2 + l > len) break;
    if (k == key) {
      *outLen = l;
      return p + i + 2;
    }
    i += 2 + l;
  }
  return nullptr;
}

// Reads a little-endian unsigned int from a TLV, skipping its first (type) byte.
int tlvUint(const uint8_t* p, size_t len, uint8_t key) {
  uint8_t l = 0;
  const uint8_t* d = findTlv(p, len, key, &l);
  if (!d || l < 2 || l > 5) return -1;
  uint32_t v = 0;
  for (int i = l - 1; i >= 1; i--) v = (v << 8) | d[i];
  return (int)v;
}

}  // namespace

void SolixProtocol::begin(SendFn send, TelemetryFn onTelemetry, ClockFn clock,
                          const char* posixTz, LogFn log) {
  send_ = send;
  onTelemetry_ = onTelemetry;
  clock_ = clock;
  if (posixTz && *posixTz) tz_ = posixTz;
  log_ = log;
  reset();
}

void SolixProtocol::reset() {
  haveSecret_ = false;
  haveDevKey_ = false;
  sessionReady_ = false;
  decryptWarned_ = false;
  method_ = Method::Unknown;
  serialLen_ = 0;
  memset(secret_, 0, sizeof(secret_));
  fragLen_ = 0;
  fragNext_ = 1;
  fragCmd_ = 0;
}

bool SolixProtocol::sharedSecret(uint8_t out[32]) const {
  if (!haveSecret_) return false;
  memcpy(out, secret_, 32);
  return true;
}

void SolixProtocol::log(const char* fmt, ...) const {
  if (!log_) return;
  char buf[160];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  log_(buf);
}

// ---------------------------------------------------------------- sending

void SolixProtocol::sendPacket(const uint8_t pattern[3], uint16_t cmd, const uint8_t* payload,
                               size_t len) {
  static uint8_t pkt[300];
  size_t total = 10 + len;  // header..payload, checksum excluded
  if (total + 1 > sizeof(pkt)) {
    log("packet too large (%u)", (unsigned)total);
    return;
  }
  pkt[0] = 0xFF;
  pkt[1] = 0x09;
  pkt[2] = total & 0xFF;
  pkt[3] = total >> 8;
  memcpy(pkt + 4, pattern, 3);
  pkt[7] = cmd >> 8;
  pkt[8] = cmd & 0xFF;
  memcpy(pkt + 9, payload, len);
  uint8_t x = 0;
  for (size_t i = 0; i < total - 1; i++) x ^= pkt[i];
  pkt[total - 1] = x;
  send_(pkt, total);
}

void SolixProtocol::sendNegotiation(uint16_t cmd, const uint8_t* tlv, size_t len) {
  if (haveSecret_) {
    uint8_t enc[272];
    size_t n = encrypt(tlv, len, enc, sizeof(enc));
    sendPacket(kPatternNegotiation, cmd, enc, n);
  } else {
    sendPacket(kPatternNegotiation, cmd, tlv, len);
  }
}

// a1 = unix time (4B LE), a2 = app UUID string
size_t SolixProtocol::tlvTimeAndUuid(uint8_t* out) {
  uint32_t t = clock_ ? clock_() : 0;
  uint8_t ts[4] = {(uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16), (uint8_t)(t >> 24)};
  size_t n = putTlv(out, 0xA1, ts, 4);
  n += putTlv(out + n, 0xA2, (const uint8_t*)kAppUuid, sizeof(kAppUuid) - 1);
  return n;
}

// 4022 body: a1 time, a2 client id, a3 20, a4 int32 seconds west of UTC, a5 POSIX time zone.
// With the 36-char client id and the UK zone this is 79 bytes -> 80 encrypted, the same size
// the Anker app sends.
size_t SolixProtocol::tlvClock(uint8_t* out) {
  size_t n = tlvTimeAndUuid(out);
  uint32_t t = clock_ ? clock_() : 0;
  int32_t w = secondsWest(tz_, t);
  const uint8_t a3 = 0x20;
  const uint8_t a4[4] = {(uint8_t)w, (uint8_t)(w >> 8), (uint8_t)(w >> 16), (uint8_t)(w >> 24)};
  n += putTlv(out + n, 0xA3, &a3, 1);
  n += putTlv(out + n, 0xA4, a4, 4);
  n += putTlv(out + n, 0xA5, (const uint8_t*)tz_, strlen(tz_));
  return n;
}

void SolixProtocol::poll() {
  if (!sessionReady_) return;
  uint32_t t = clock_ ? clock_() : 0;
  const uint8_t body[10] = {0xA1, 0x01, 0x21, 0xFE, 0x05, 0x03,
                            (uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16), (uint8_t)(t >> 24)};
  uint8_t enc[32];
  size_t n = encrypt(body, sizeof(body), enc, sizeof(enc));
  if (n) sendPacket(kPatternCommand, 0x4040, enc, n);
}

void SolixProtocol::startNegotiation() {
  uint8_t tlv[64];
  size_t n = tlvTimeAndUuid(tlv);
  log("-> handshake 0001");
  sendNegotiation(0x0001, tlv, n);
}

// ---------------------------------------------------------------- receiving

void SolixProtocol::onNotification(const uint8_t* data, size_t len) {
  if (len < 11 || data[0] != 0xFF || data[1] != 0x09) {
    log("ignoring non-ff09 notification (%u bytes)", (unsigned)len);
    return;
  }
  size_t plen = data[2] | (data[3] << 8);
  if (plen != len) {
    log("length mismatch: header %u, got %u", (unsigned)plen, (unsigned)len);
    return;
  }
  uint8_t x = 0;
  for (size_t i = 0; i < len - 1; i++) x ^= data[i];
  if (x != data[len - 1]) {
    log("bad checksum");
    return;
  }

  const uint8_t* pattern = data + 4;
  uint16_t cmd = (data[7] << 8) | data[8];
  const uint8_t* payload = data + 9;
  size_t payloadLen = len - 10;
  bool fragmented = cmd & 0x8000;
  bool encrypted = cmd & 0x4000;
  uint16_t msgtype = cmd & 0x0FFF;
  uint8_t channel = pattern[2];

  // Reassemble fragments (payload[0] = index << 4 | total, index starts at 1)
  if (fragmented) {
    if (payloadLen < 1) return;
    uint8_t index = payload[0] >> 4, total = payload[0] & 0x0F;
    if (index == 1 || cmd != fragCmd_) {
      fragLen_ = 0;
      fragNext_ = 1;
      fragCmd_ = cmd;
    }
    if (index != fragNext_ || fragLen_ + payloadLen - 1 > kMaxPayload) {
      log("fragment out of order, dropping");
      fragLen_ = 0;
      fragNext_ = 1;
      return;
    }
    memcpy(fragBuf_ + fragLen_, payload + 1, payloadLen - 1);
    fragLen_ += payloadLen - 1;
    fragNext_++;
    if (index != total) return;  // wait for more
    payload = fragBuf_;
    payloadLen = fragLen_;
    fragLen_ = 0;
    fragNext_ = 1;
  }

  static uint8_t plain[kMaxPayload];

  if (channel == kChannelNegotiation) {
    // Negotiation replies are decrypted whenever a session key exists.
    if (haveSecret_ && encrypted) {
      size_t n = decrypt(payload, payloadLen, plain);
      if (n == 0 && payloadLen) {
        char hex[72];
        size_t k = 0;
        for (size_t i = 0; i < payloadLen && i < 32; i++) k += snprintf(hex + k, sizeof(hex) - k, "%02x", payload[i]);
        hex[k] = 0;
        log("could not decrypt %04x (%u bytes): %s", cmd, (unsigned)payloadLen, hex);
      }
      handleNegotiation(cmd, plain, n);
    } else {
      handleNegotiation(cmd, payload, payloadLen);
    }
    return;
  }

  if (channel != kChannelSession && channel != kChannelApp) return;

  const uint8_t* body = payload;
  size_t bodyLen = payloadLen;
  if (encrypted) {
    if (!haveSecret_) return;
    bodyLen = decrypt(payload, payloadLen, plain);
    if (bodyLen == 0) {
      if (!decryptWarned_) log("decrypt failed (cmd %04x) - further failures not logged", cmd);
      decryptWarned_ = true;
      return;
    }
    body = plain;
  }
  if (isTelemetryType(msgtype)) handleTelemetryTyped(msgtype, body, bodyLen);
}

void SolixProtocol::handleTelemetryTyped(uint16_t msgtype, const uint8_t* p, size_t len) {
  if (msgtype == 0x840) {  // status reply: only use it if it carries the battery level
    if (tlvUint(p, len, 0xC1) < 0) return;
  }
  handleTelemetry(p, len);
}

void SolixProtocol::handleNegotiation(uint16_t cmd, const uint8_t* p, size_t len) {
  uint8_t tlv[160];
  size_t n;
  {
    char hex[48];
    size_t k = 0;
    for (size_t i = 0; i < len && i < 16; i++) k += snprintf(hex + k, sizeof(hex) - k, "%02x", p[i]);
    hex[k] = 0;
    log("<- handshake %04x (%u bytes) %s%s", cmd, (unsigned)len, hex, len > 16 ? "..." : "");
  }
  // The device's public key may arrive in any of the replies: keep the first valid one.
  if (!haveDevKey_ && cmd != 0x0821 && findDeviceKey(p, len))
    log("device public key found in %04x", cmd);

  switch (cmd) {
    case 0x0801: {  // stage 1
      n = tlvTimeAndUuid(tlv);
      const uint8_t a3 = 0x20, a4[2] = {0x00, 0xF0};
      n += putTlv(tlv + n, 0xA3, &a3, 1);
      n += putTlv(tlv + n, 0xA4, a4, 2);
      sendNegotiation(0x0003, tlv, n);
      break;
    }
    case 0x0803: {  // stage 2: capabilities -> pick the login method
      uint8_t l = 0;
      const uint8_t* a1 = findTlv(p, len, 0xA1, &l);
      uint8_t cap1 = (a1 && l) ? a1[0] : 0;
      const uint8_t* a3 = findTlv(p, len, 0xA3, &l);
      uint8_t cap3 = (a3 && l) ? a3[0] : 0;
      bool hasA5 = findTlv(p, len, 0xA5, &l) != nullptr;
      bool ecdhOk = (cap3 & 0x44) && hasA5;
      bool aesOk = cap1 & 0x02;
      if (forceMethod_ >= 0) method_ = (Method)forceMethod_;
      else method_ = ecdhOk ? Method::Ecdh : (aesOk ? Method::Aes : Method::Ecdh);
      log("C1000 login options a1=%02x a3=%02x a5=%s -> using %s login", cap1, cap3,
          hasA5 ? "yes" : "no", methodName());
      n = tlvTimeAndUuid(tlv);
      sendNegotiation(0x0029, tlv, n);
      break;
    }
    case 0x0829: {  // stage 3: device info (a4 = serial) -> state the login method
      uint8_t l = 0;
      const uint8_t* sn = findTlv(p, len, 0xA4, &l);
      serialLen_ = 0;
      if (sn && l) {
        serialLen_ = l > sizeof(serial_) ? sizeof(serial_) : l;
        memcpy(serial_, sn, serialLen_);
      }
      n = tlvTimeAndUuid(tlv);
      const uint8_t a3 = 0x20, a4[2] = {0x00, 0xF0};
      const uint8_t a5 = method_ == Method::Aes ? 0x02 : 0x40;
      n += putTlv(tlv + n, 0xA3, &a3, 1);
      n += putTlv(tlv + n, 0xA4, a4, 2);
      n += putTlv(tlv + n, 0xA5, &a5, 1);
      sendNegotiation(0x0005, tlv, n);
      break;
    }
    case 0x0805: {  // stage 4: method accepted?
      uint8_t status = len ? p[0] : 0;
      if (status != 0) {
        Method other = method_ == Method::Aes ? Method::Ecdh : Method::Aes;
        forceMethod_ = (int8_t)other;
        log("C1000 refused the %s login (status %02x) - will try %s on the next connection",
            methodName(), status, other == Method::Aes ? "AES" : "ECDH");
        break;
      }
      if (method_ == Method::Aes) {
        if (serialLen_ == 0) {
          log("no serial number in 0829 - cannot start the AES login");
          break;
        }
        // Starter key: first 16 bytes of our client id; IV: first 16 bytes of the serial.
        memset(secret_, 0, sizeof(secret_));
        memcpy(secret_, kAppUuid, 16);
        memcpy(secret_ + 16, serial_, serialLen_ < 16 ? serialLen_ : 16);
        haveSecret_ = true;  // sendNegotiation now encrypts
        n = tlvClock(tlv);
        sendNegotiation(0x4022, tlv, n);
        log("-> handshake 4022 (clock, %u bytes before encryption)", (unsigned)n);
        break;
      }
      n = putTlv(tlv, 0xA1, kPublicKey, sizeof(kPublicKey));
      sendNegotiation(0x0021, tlv, n);
      break;
    }
    case 0x0821: {  // stage 5: device public key in a1 -> shared secret
      if (!haveDevKey_) findDeviceKey(p, len);
      if (!haveDevKey_ || !computeSecret(devKey_, true)) {
        // This C1000 never sends a public key (and streams its data unencrypted anyway).
        // Experiment: finish the handshake in the clear with the same final message.
        n = tlvTimeAndUuid(tlv);
        const uint8_t a3 = 0x20, a4[4] = {0, 0, 0, 0};
        n += putTlv(tlv + n, 0xA3, &a3, 1);
        n += putTlv(tlv + n, 0xA4, a4, 4);
        n += putTlv(tlv + n, 0xA5, (const uint8_t*)tz_, strlen(tz_));
        sendNegotiation(0x0022, tlv, n);  // haveSecret_ is false, so this goes out unencrypted
        log("no device key offered - sent final handshake message unencrypted");
        break;
      }
      n = tlvClock(tlv);
      sendNegotiation(0x4022, tlv, n);  // encrypted with the new key
      log("session key established (ECDH)");
      break;
    }
    case 0x4822: {
      if (method_ != Method::Aes) {  // ECDH: the clock was accepted, session is up
        sessionReady_ = true;
        log("secure link up (ECDH)");
        break;
      }
      // AES: 00 a1 10 <16-byte session key>, decrypted with the starter key
      uint8_t l = 0;
      const uint8_t* key = findTlv(p, len, 0xA1, &l);
      if (!key || l != 16) {
        log("4822 carried no session key (%u bytes, status %02x) - AES login failed",
            (unsigned)len, len ? p[0] : 0);
        forceMethod_ = (int8_t)Method::Ecdh;
        break;
      }
      memcpy(secret_, key, 16);  // IV (serial) stays the same
      // Bind this alarm as a client: a1 time, a2 client id, a3 serial
      n = tlvTimeAndUuid(tlv);
      n += putTlv(tlv + n, 0xA3, serial_, serialLen_);
      sendNegotiation(0x4023, tlv, n);
      log("session key received - binding (4023, %u bytes before encryption)", (unsigned)n);
      break;
    }
    case 0x4823: {
      uint8_t status = len ? p[0] : 0xFF;
      if (status == 0x00) {
        sessionReady_ = true;
        log("secure link up (AES) - the C1000 should now keep the connection");
        poll();
      } else if (status == 0x09) {
        log("C1000 wants confirmation: briefly press its power button now");
      } else {
        log("bind answered with status %02x (%u bytes)", status, (unsigned)len);
      }
      break;
    }
    default:
      log("unexpected handshake message %04x", cmd);
  }
}

void SolixProtocol::handleTelemetry(const uint8_t* p, size_t len) {
  SolixTelemetry t;
  t.batteryPercent = tlvUint(p, len, 0xC1);
  t.expansionPercent = tlvUint(p, len, 0xC2);
  t.expansionCount = tlvUint(p, len, 0xC5);
  t.powerInWatts = tlvUint(p, len, 0xAF);
  t.powerOutWatts = tlvUint(p, len, 0xB0);
  if (t.batteryPercent < 0 || t.batteryPercent > 100) {
    log("telemetry without battery level (%u bytes)", (unsigned)len);
    return;
  }
  if (onTelemetry_) onTelemetry_(t);
}

// ---------------------------------------------------------------- crypto

bool SolixProtocol::validPoint(const uint8_t k64[64]) {
  mbedtls_ecp_group grp;
  mbedtls_ecp_point Q;
  mbedtls_ecp_group_init(&grp);
  mbedtls_ecp_point_init(&Q);
  uint8_t pub[65];
  pub[0] = 0x04;
  memcpy(pub + 1, k64, 64);
  int rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
  if (!rc) rc = mbedtls_ecp_point_read_binary(&grp, &Q, pub, sizeof(pub));
  if (!rc) rc = mbedtls_ecp_check_pubkey(&grp, &Q);
  mbedtls_ecp_group_free(&grp);
  mbedtls_ecp_point_free(&Q);
  return rc == 0;
}

// Look for a 64-byte block that is a valid P-256 point (a wrong block essentially never is):
// first where the a1 TLV says, then at every offset.
bool SolixProtocol::findDeviceKey(const uint8_t* p, size_t len) {
  if (len < 64) return false;
  uint8_t l = 0;
  const uint8_t* k = findTlv(p, len, 0xA1, &l);
  if (k && l >= 64 && validPoint(k + l - 64)) {
    memcpy(devKey_, k + l - 64, 64);
    return haveDevKey_ = true;
  }
  for (size_t o = 0; o + 64 <= len; o++) {
    if (validPoint(p + o)) {
      memcpy(devKey_, p + o, 64);
      return haveDevKey_ = true;
    }
  }
  return false;
}

bool SolixProtocol::computeSecret(const uint8_t devicePub64[64], bool quiet) {
  mbedtls_ecp_group grp;
  mbedtls_ecp_point Q;
  mbedtls_mpi d, z;
  mbedtls_ecp_group_init(&grp);
  mbedtls_ecp_point_init(&Q);
  mbedtls_mpi_init(&d);
  mbedtls_mpi_init(&z);

  uint8_t pub[65];
  pub[0] = 0x04;  // uncompressed point
  memcpy(pub + 1, devicePub64, 64);

  int rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
  if (!rc) rc = mbedtls_ecp_point_read_binary(&grp, &Q, pub, sizeof(pub));
  if (!rc) rc = mbedtls_ecp_check_pubkey(&grp, &Q);
  if (!rc) rc = mbedtls_mpi_read_binary(&d, kPrivateKey, sizeof(kPrivateKey));
  if (!rc) rc = mbedtls_ecdh_compute_shared(&grp, &z, &Q, &d, rngFill, nullptr);
  if (!rc) rc = mbedtls_mpi_write_binary(&z, secret_, 32);

  mbedtls_ecp_group_free(&grp);
  mbedtls_ecp_point_free(&Q);
  mbedtls_mpi_free(&d);
  mbedtls_mpi_free(&z);

  haveSecret_ = (rc == 0);
  if (rc && !quiet) log("ECDH failed: -0x%04x", -rc);
  return haveSecret_;
}

size_t SolixProtocol::encrypt(const uint8_t* in, size_t len, uint8_t* out, size_t outCap) const {
  size_t padded = (len / 16 + 1) * 16;  // PKCS#7 always adds 1..16 bytes
  if (padded > outCap) return 0;
  memcpy(out, in, len);
  memset(out + len, (int)(padded - len), padded - len);
  uint8_t iv[16];
  memcpy(iv, secret_ + 16, 16);
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  mbedtls_aes_setkey_enc(&aes, secret_, 128);
  mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, padded, iv, out, out);
  mbedtls_aes_free(&aes);
  return padded;
}

size_t SolixProtocol::decrypt(const uint8_t* in, size_t len, uint8_t* out) const {
  if (len == 0 || len % 16 || len > kMaxPayload) return 0;
  uint8_t iv[16];
  memcpy(iv, secret_ + 16, 16);
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  mbedtls_aes_setkey_dec(&aes, secret_, 128);
  mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, len, iv, in, out);
  mbedtls_aes_free(&aes);
  uint8_t pad = out[len - 1];
  if (pad == 0 || pad > 16) return 0;
  for (size_t i = len - pad; i < len; i++)
    if (out[i] != pad) return 0;
  return len - pad;
}
