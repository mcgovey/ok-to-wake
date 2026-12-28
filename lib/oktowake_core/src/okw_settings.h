#pragma once
#include <stddef.h>
#include <stdint.h>

namespace okw {

struct Settings {
  int wakeWd, wakeWe, bed, almost, green, ring, nap, nightLvl, wakeLvl;
  int nightBri;             // night panel value as the brightness test shows it (1..60); 0 = use nightLvl
  Settings();
  void sanitize();          // clamp everything to sane ranges
};

// "07:30" -> 450. Returns fallback for anything malformed.
int parseHHMM(const char *s, int fallback);
// 450 -> "7:30 AM" (ampm) or "07:30"
void formatHHMM(int minutes, bool ampm, char *out, size_t n);
int clampInt(int v, int lo, int hi);

uint8_t nightBrightness(const Settings &s);
uint8_t almostBrightness(const Settings &s);
uint8_t wakeBrightness(const Settings &s);

}  // namespace okw
