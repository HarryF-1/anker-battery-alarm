// AppLog.h — log to Serial and to a ring buffer the web monitor reads.
#pragma once
#include <Arduino.h>

void logBegin();
void logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// JSON: {"next":N,"lines":["...", ...]} with every line after sequence `since`.
String logJson(uint32_t since);
