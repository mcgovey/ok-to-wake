#pragma once
// Logging that can't slow the night light down: every line is timestamped,
// written to USB serial without waiting (a Mac that isn't reading the port
// used to stall each print for up to 2 s), and kept in a RAM ring that
// http://oktowake.local/log serves.
#include <Arduino.h>

void logInit();
void logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
String logDump();   // the ring, oldest first
#define LOGF(...) logf(__VA_ARGS__)
#define LOGLN(s) logf("%s", s)

#ifndef OKW_DIAG
#define OKW_DIAG 0
#endif
#define DLOGF(...) do { if (OKW_DIAG) logf(__VA_ARGS__); } while (0)
