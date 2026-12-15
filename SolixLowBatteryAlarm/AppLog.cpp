// AppLog.cpp — see AppLog.h
#include "AppLog.h"

#include <stdarg.h>

static const int kLines = 120;
static const int kLineLen = 140;
static char ring[kLines][kLineLen];
static uint32_t written = 0;  // total lines ever written
static SemaphoreHandle_t mutex = nullptr;

void logBegin() {
  if (!mutex) mutex = xSemaphoreCreateMutex();
}

void logf(const char* fmt, ...) {
  char msg[kLineLen];
  uint32_t s = millis() / 1000;
  int n = snprintf(msg, sizeof(msg), "[%02lu:%02lu:%02lu] ", (unsigned long)(s / 3600),
                   (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg + n, sizeof(msg) - n, fmt, ap);
  va_end(ap);
  size_t len = strlen(msg);
  while (len && (msg[len - 1] == '\n' || msg[len - 1] == '\r')) msg[--len] = 0;

  Serial.println(msg);
  if (!mutex) return;
  xSemaphoreTake(mutex, portMAX_DELAY);
  memcpy(ring[written % kLines], msg, len + 1);
  written++;
  xSemaphoreGive(mutex);
}

static void appendEscaped(String& out, const char* s) {
  out += '"';
  for (; *s; s++) {
    char c = *s;
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if ((uint8_t)c < 0x20) {
      out += ' ';
    } else {
      out += c;
    }
  }
  out += '"';
}

String logJson(uint32_t since) {
  String out;
  out.reserve(4096);
  if (!mutex) return "{\"next\":0,\"lines\":[]}";
  xSemaphoreTake(mutex, portMAX_DELAY);
  uint32_t first = written > (uint32_t)kLines ? written - kLines : 0;
  if (since < first || since > written) since = first;
  out += "{\"next\":";
  out += written;
  out += ",\"lines\":[";
  for (uint32_t i = since; i < written; i++) {
    if (i != since) out += ',';
    appendEscaped(out, ring[i % kLines]);
  }
  out += "]}";
  xSemaphoreGive(mutex);
  return out;
}
