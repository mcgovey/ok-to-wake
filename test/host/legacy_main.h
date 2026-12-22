#pragma once
// The firmware that was on main before this pull request (commit 3fba092),
// transcribed for the computer: its pick-up check (pollMotion), touch handling
// (pollTouch/onTap/onLongPress), clock and edit timeouts, and the brightness
// it asked the panel for. Wi-Fi and drawing are left out. Used only to show
// last night's problems happening on the old code.
#include <cmath>
#include "okw_app.h"
#include "okw_schedule.h"
#include "okw_settings.h"

struct LegacyMotion {   // old pollMotion(), line for line
  float fx = 0, fy = 0, fz = 1, bx = 0, by = 0, bz = 1, px = 0, py = 0, pz = 1;
  bool baseInit = false;
  unsigned char hist = 0;
  int still = 0;
  bool moved(float x, float y, float z) {
    fx += 0.3f * (x - fx); fy += 0.3f * (y - fy); fz += 0.3f * (z - fz);
    if (!baseInit) { bx = fx; by = fy; bz = fz; px = x; py = y; pz = z; baseInit = true; return false; }
    float step = std::sqrt((x - px) * (x - px) + (y - py) * (y - py) + (z - pz) * (z - pz));
    px = x; py = y; pz = z;
    still = (step < 0.03f) ? still + 1 : 0;
    if (still >= 40) { bx = fx; by = fy; bz = fz; still = 40; }
    float nf = std::sqrt(fx * fx + fy * fy + fz * fz), nb = std::sqrt(bx * bx + by * by + bz * bz);
    float c = (fx * bx + fy * by + fz * bz) / std::fmax(1e-3f, nf * nb);
    float tilt = std::acos(std::fmin(1.f, std::fmax(-1.f, c))) * 57.2958f;
    float jolt = std::sqrt((x - bx) * (x - bx) + (y - by) * (y - by) + (z - bz) * (z - bz));
    hist = ((hist << 1) | (jolt > 0.35f ? 1 : 0)) & 0x3F;
    return tilt > 20 || __builtin_popcount(hist) >= 4;
  }
};

struct LegacyMain {
  enum Ui { SCENE, CLOCK, EDIT } ui = SCENE;
  okw::Settings s;
  okw::Nap nap;
  LegacyMotion motion;
  uint32_t uiUntil = 0, cooldown = 0, lastImu = 0, lastTouch = 0;
  bool pressing = false, longFired = false;
  uint32_t pressStart = 0, lastSeen = 0;
  bool timeValid = true;

  void showClock(uint32_t ms) { ui = CLOCK; uiUntil = ms + 8000; }
  void onTap(uint32_t ms) {
    if (ui == EDIT) { uiUntil = ms + 20000; return; }
    showClock(ms);
  }
  void onLongPress(uint32_t ms, time_t now) {
    if (nap.active() && now < nap.end + 20 * 60) { nap = okw::Nap(); showClock(ms); return; }
    ui = EDIT;
    uiUntil = ms + 20000;
  }
  // one pass of the old loop(); the old loop ran about every 10 ms
  void loop(uint32_t ms, time_t now, float ax, float ay, float az, int fingers) {
    if (ms - lastTouch >= 30) {   // pollTouch
      lastTouch = ms;
      if (fingers > 0) {
        if (!pressing) { pressing = true; longFired = false; pressStart = ms; }
        lastSeen = ms;
        if (!longFired && ms - pressStart >= 3000) { longFired = true; onLongPress(ms, now); }
      } else if (pressing && ms - lastSeen > 150) {
        pressing = false;
        if (!longFired && lastSeen - pressStart < 1000) onTap(ms);
      }
    }
    if (ms - lastImu >= 50) {     // pollMotion
      lastImu = ms;
      if (motion.moved(ax, ay, az) && ui != EDIT) {
        if (ui == CLOCK) uiUntil = ms + 8000;
        else if ((int32_t)(cooldown - ms) <= 0) showClock(ms);
      }
    }
    if (ui != SCENE && (int32_t)(uiUntil - ms) <= 0) { ui = SCENE; cooldown = ms + 4000; }
  }
  okw::Scene scene(time_t now) {
    if (!timeValid) return okw::Scene::Setup;
    return okw::sceneAt(now, s, nap).scene;
  }
  // brightness the old code asked for (0 = panel switched off)
  uint8_t brightness(time_t now) {
    okw::Scene sc = scene(now);
    bool night = sc == okw::Scene::Night || sc == okw::Scene::Almost;
    if (ui == EDIT) return night ? 30 : 90;
    if (ui == CLOCK) return night ? okw::nightBrightness(s) + 1 : sc == okw::Scene::Wake ? okw::wakeBrightness(s) : 80;
    switch (sc) {
      case okw::Scene::Night: return okw::nightBrightness(s);
      case okw::Scene::Almost: return okw::almostBrightness(s);
      case okw::Scene::Wake: return okw::wakeBrightness(s);
      case okw::Scene::Setup: return 15;
      default: return 0;
    }
  }
};
