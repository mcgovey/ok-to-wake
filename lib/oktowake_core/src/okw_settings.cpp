#include "okw_settings.h"
#include "okw_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

namespace okw {

Settings::Settings()
    : wakeWd(DEFAULT_WAKE_WEEKDAY), wakeWe(DEFAULT_WAKE_WEEKEND), bed(DEFAULT_BEDTIME),
      almost(DEFAULT_ALMOST_MIN), green(DEFAULT_GREEN_MIN), ring(DEFAULT_RING_MIN),
      nap(DEFAULT_NAP_MIN), nightLvl(DEFAULT_NIGHT_LEVEL), wakeLvl(DEFAULT_WAKE_LEVEL), nightBri(0) {}

int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static int wrapDay(int m) { return ((m % 1440) + 1440) % 1440; }

void Settings::sanitize() {
  wakeWd = wrapDay(wakeWd);
  wakeWe = wrapDay(wakeWe);
  bed = wrapDay(bed);
  almost = clampInt(almost, 0, 60);
  green = clampInt(green, 5, 240);
  ring = clampInt(ring, 0, 240);
  nap = clampInt(nap, 15, 240);
  nightLvl = clampInt(nightLvl, 1, 10);
  wakeLvl = clampInt(wakeLvl, 1, 10);
  nightBri = clampInt(nightBri, 0, 60);
}

int parseHHMM(const char *s, int fallback) {
  if (!s) return fallback;
  const char *c = strchr(s, ':');
  if (!c || c == s) return fallback;
  for (const char *p = s; p < c; p++) if (!isdigit((unsigned char)*p)) return fallback;
  if (!isdigit((unsigned char)c[1]) || !isdigit((unsigned char)c[2])) return fallback;
  if (c[3] != 0 && c[3] != ':') return fallback;   // allow HH:MM:SS from some browsers
  int h = atoi(s), m = atoi(c + 1);
  if (h < 0 || h > 23 || m < 0 || m > 59) return fallback;
  return h * 60 + m;
}

void formatHHMM(int minutes, bool ampm, char *out, size_t n) {
  minutes = wrapDay(minutes);
  int h = minutes / 60, m = minutes % 60;
  if (ampm) {
    int h12 = h % 12;
    if (h12 == 0) h12 = 12;
    snprintf(out, n, "%d:%02d %s", h12, m, h < 12 ? "AM" : "PM");
  } else {
    snprintf(out, n, "%02d:%02d", h, m);
  }
}

static const uint8_t NIGHT_BRI[10] = {1, 2, 3, 5, 8, 12, 18, 26, 38, 55};
static const uint8_t WAKE_BRI[10] = {10, 18, 28, 40, 55, 75, 100, 130, 170, 220};

uint8_t nightBrightness(const Settings &s) {
  if (s.nightBri > 0) return (uint8_t)clampInt(s.nightBri, 1, 60);
  return NIGHT_BRI[clampInt(s.nightLvl, 1, 10) - 1];
}
uint8_t almostBrightness(const Settings &s) { return (uint8_t)clampInt(nightBrightness(s) * 2 + 2, 0, 255); }
uint8_t wakeBrightness(const Settings &s) { return WAKE_BRI[clampInt(s.wakeLvl, 1, 10) - 1]; }

}  // namespace okw
