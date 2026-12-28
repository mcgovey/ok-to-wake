#include "okw_app.h"
#include "okw_config.h"
#include <math.h>

namespace okw {

bool Frame::operator==(const Frame &o) const {
  return screen == o.screen && scene == o.scene && ringPermille == o.ringPermille && dx == o.dx &&
         dy == o.dy && brightness == o.brightness && clockMin == o.clockMin && greenMin == o.greenMin &&
         napLine == o.napLine && napButtons == o.napButtons && apOn == o.apOn && radioOn == o.radioOn && noWifiSaved == o.noWifiSaved && editWd == o.editWd &&
         editWe == o.editWe && editWifiOn == o.editWifiOn && batteryPct == o.batteryPct &&
         batteryFlags == o.batteryFlags && lowBattery == o.lowBattery && testLevel == o.testLevel;
}

static bool before(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }   // wrap-safe a < b

bool App::muted(Source src, uint32_t ms) const {
  int i = (int)src;
  return mutedFlag_[i] && before(ms, muteUntil_[i]);
}

bool App::allow(Source src, uint32_t ms) {
  int i = (int)src;
  if (mutedFlag_[i]) {
    if (before(ms, muteUntil_[i])) { mutedEvents++; return false; }
    mutedFlag_[i] = false;
    evtN_[i] = 0;
  }
  // record this event
  evt_[i][evtHead_[i]] = ms;
  evtHead_[i] = (uint8_t)((evtHead_[i] + 1) % FAULT_SLOTS);
  if (evtN_[i] < FAULT_SLOTS) evtN_[i]++;
  // count events in the window
  int inWindow = 0;
  for (int k = 0; k < evtN_[i]; k++)
    if ((uint32_t)(ms - evt_[i][k]) <= FAULT_WINDOW_MS) inWindow++;
  if (inWindow > (src == Source::Touch ? TOUCH_FAULT_MAX_EVENTS : FAULT_MAX_EVENTS)) {
    mute(src, ms);
    return false;
  }
  return true;
}

void App::mute(Source src, uint32_t ms) {
  int i = (int)src;
  mutedFlag_[i] = true;
  muteUntil_[i] = ms + (src == Source::Touch ? TOUCH_FAULT_MUTE_MS : FAULT_MUTE_MS);
  mutedEvents++;
}

void App::showClock(uint32_t ms, const char *why) {
  screen_ = Screen::Clock;
  clockByMotion_ = false;
  clockShownAt_ = ms;
  uiUntil_ = ms + CLOCK_SHOW_MS;
  clockShows++;
  lastReason = why;
}

void App::tap(int x, int y, uint32_t ms, time_t now) {
  if (screen_ == Screen::Edit) {
    uiUntil_ = ms + EDIT_TIMEOUT_MS;
    Rect r[kEditButtons];
    editButtonRects(r);
    for (int i = 0; i < kEditButtons; i++) {
      if (!r[i].contains(x, y, 4)) continue;
      if (i == 5) {
        wifiToggle_ = true;
      } else if (i == 4) {
        screen_ = Screen::Scene;
        cooldownUntil_ = ms + MOTION_COOLDOWN_MS;
      } else {
        int &v = (i < 2) ? s_.wakeWd : s_.wakeWe;
        v += (i % 2 == 0) ? -EDIT_STEP_MIN : EDIT_STEP_MIN;
        s_.sanitize();
        settingsChanged_ = true;
      }
      return;
    }
    return;
  }
  if (!timeValid_) {   // "Set me up" screen: a tap turns the radio and hotspot on for a while
    if (!wifiOn_) wifiOpen_ = true;
    return;
  }
  if (screen_ == Screen::Clock) {
    Frame f = frame(ms, now);
    if (f.napButtons) {
      Rect r[3]; int mins[3];
      napButtonRects(f, r, mins);
      for (int i = 0; i < 3; i++)
        if (r[i].contains(x, y)) { startNap(mins[i], now); return; }
    }
  }
  if (!allow(Source::Touch, ms)) return;
  showClock(ms, "tap");
}

void App::longPress(uint32_t ms, time_t now) {
  if (nap_.active() && now < nap_.end + (time_t)NAP_GREEN_MIN * 60) {
    endNap();
    showClock(ms, "nap ended by long press");
    return;
  }
  if (!timeValid_) return;
  screen_ = Screen::Edit;
  uiUntil_ = ms + EDIT_TIMEOUT_MS;
}

void App::pickedUp(uint32_t ms) {
  if (screen_ == Screen::Edit) return;
  if (screen_ == Screen::Clock) { stillHandling(ms); return; }
  if (before(ms, cooldownUntil_)) return;
  if (!allow(Source::Motion, ms)) return;
  showClock(ms, "picked up");
  clockByMotion_ = true;
}

void App::stillHandling(uint32_t ms) {
  if (screen_ != Screen::Clock) return;
  uint32_t want = ms + CLOCK_SHOW_MS, cap = clockShownAt_ + CLOCK_MAX_MS;
  uiUntil_ = before(cap, want) ? cap : want;
}

void App::startNap(int minutes, time_t now) {
  if (!timeValid_ || minutes <= 0) return;
  nap_.start = now;
  nap_.end = now + (time_t)minutes * 60;
  screen_ = Screen::Scene;
}

void App::endNap() { nap_ = Nap(); }

void App::preview(Scene sc, uint32_t ms) {
  previewScene_ = sc;
  previewOn_ = true;
  previewUntil_ = ms + PREVIEW_MS;
  screen_ = Screen::Scene;
}

void App::update(uint32_t ms, time_t now) {
  if (screen_ != Screen::Scene && !before(ms, uiUntil_)) {
    if (screen_ == Screen::Edit) settingsChanged_ = true;
    // A pick-up that kept the clock up to its hard cap is suspicious; a few of
    // those in a row means the motion sensor is misbehaving, so mute it.
    if (screen_ == Screen::Clock && clockByMotion_ && (uint32_t)(ms - clockShownAt_) >= CLOCK_MAX_MS) {
      capHits_[capHead_] = ms;
      capHead_ = (uint8_t)((capHead_ + 1) % FAULT_CAP_HITS);
      if (capN_ < FAULT_CAP_HITS) capN_++;
      int recent = 0;
      for (int k = 0; k < capN_; k++) if ((uint32_t)(ms - capHits_[k]) <= FAULT_CAP_WINDOW_MS) recent++;
      if (recent >= FAULT_CAP_HITS) { mute(Source::Motion, ms); capN_ = 0; }
    }
    screen_ = Screen::Scene;
    cooldownUntil_ = ms + MOTION_COOLDOWN_MS;
  }
  if (previewOn_ && !before(ms, previewUntil_)) previewOn_ = false;
  if (timeValid_) sceneAt(now, s_, nap_);   // lets a finished nap clear itself
}

bool App::previewActive(uint32_t ms) const {
  return (previewOn_ && before(ms, previewUntil_)) || brightnessTestLevel(ms) >= 0;
}

static const uint8_t BRIGHT_TEST[] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30, 40, 50, 60};
static const int BRIGHT_TEST_N = sizeof BRIGHT_TEST / sizeof BRIGHT_TEST[0];

void App::startBrightnessTest(uint32_t ms) {
  brightTestOn_ = true;
  brightTestStart_ = ms;
  screen_ = Screen::Scene;
}

int App::brightnessTestLevel(uint32_t ms) const {
  if (!brightTestOn_) return -1;
  uint32_t step = (uint32_t)(ms - brightTestStart_) / BRIGHT_TEST_STEP_MS;
  return step < (uint32_t)BRIGHT_TEST_N ? BRIGHT_TEST[step] : -1;
}

SceneInfo App::sceneInfo(time_t now) const {
  SceneInfo si;
  if (!timeValid_) { si.scene = Scene::Setup; return si; }
  return sceneAt(now, s_, nap_);
}

Frame App::frame(uint32_t ms, time_t now) const {
  Frame f;
  f.apOn = apOn_;
  f.radioOn = !timeValid_ && wifiOn_;
  uint32_t k = ms / DRIFT_STEP_MS;
  f.dx = (int16_t)lroundf(DRIFT_PX * sinf(k * 0.37f));
  f.dy = (int16_t)lroundf(DRIFT_PX * sinf(k * 0.23f + 1.0f));

  SceneInfo si = sceneInfo(now);
  if (previewOn_ && before(ms, previewUntil_)) {
    si.scene = previewScene_;
    si.ring = (previewScene_ == Scene::Wake) ? -1.0f : 0.6f;
  }
  f.scene = si.scene;
  f.screen = screen_;
  int testLevel = brightnessTestLevel(ms);
  if (testLevel >= 0) {
    f.scene = Scene::Night;
    f.screen = Screen::Scene;
    f.ringPermille = -1;
    f.brightness = (uint8_t)testLevel;
    f.testLevel = (int16_t)testLevel;
    return f;
  }
  if (!timeValid_ && screen_ != Screen::Scene) f.screen = Screen::Scene;

  struct tm lt;
  localtime_r(&now, &lt);
  int nowMin = lt.tm_hour * 60 + lt.tm_min;
  auto setBattery = [&]() {
    f.batteryPct = (int8_t)power_.pct;
    f.batteryFlags = (uint8_t)((power_.pmuOk ? 1 : 0) | (power_.usb ? 2 : 0) | (power_.batteryPresent ? 4 : 0) |
                               (power_.charging ? 8 : 0));
    f.lowBattery = lowBattery(power_);
  };

  switch (f.screen) {
    case Screen::Scene:
      f.ringPermille = si.ring < 0 ? -1 : (int16_t)lroundf(si.ring * 200.0f) * 5;
      switch (si.scene) {
        case Scene::Night:  f.brightness = nightBrightness(s_); break;
        case Scene::Almost: f.brightness = almostBrightness(s_); break;
        case Scene::Wake:   f.brightness = wakeBrightness(s_); break;
        // Amber at 15: readable in daylight, low at night. (Dec 22: dropping it to the
        // night level made it look like a dead black screen in the day.)
        case Scene::Setup:  f.brightness = 15; break;
        default:            f.brightness = 0; break;
      }
      if (si.scene != Scene::Dark && lowBattery(power_)) setBattery();   // low-battery icon
      break;
    case Screen::Clock: {
      f.clockMin = (int16_t)nowMin;
      struct tm g;
      localtime_r(&si.nextGreen, &g);
      f.greenMin = (int16_t)(g.tm_hour * 60 + g.tm_min);
      f.napLine = nap_.active() && now < nap_.end;
      f.napButtons = si.scene == Scene::Dark;
      f.noWifiSaved = !hasSsid_;
      if (power_.pmuOk) setBattery();   // battery badge
      if (si.scene == Scene::Night || si.scene == Scene::Almost) f.brightness = (uint8_t)(nightBrightness(s_) + 1);
      else if (si.scene == Scene::Wake) f.brightness = wakeBrightness(s_);
      else f.brightness = 80;
      break;
    }
    case Screen::Edit:
      f.editWd = (int16_t)s_.wakeWd;
      f.editWe = (int16_t)s_.wakeWe;
      f.editWifiOn = wifiOn_;
      f.brightness = (si.scene == Scene::Night || si.scene == Scene::Almost) ? 30 : 90;
      break;
  }
  return f;
}

void napButtonRects(const Frame &f, Rect out[3], int minutesOut[3]) {
  const int cx = SCREEN_W / 2 + f.dx, cy = SCREEN_H / 2 + f.dy;
  const int vals[3] = {60, 90, 120};
  for (int i = 0; i < 3; i++) {
    out[i].w = 96; out[i].h = 64;
    out[i].x = cx - 160 + i * 112;
    out[i].y = cy + 120;
    minutesOut[i] = vals[i];
  }
}

void editButtonRects(Rect out[kEditButtons]) {
  for (int r = 0; r < 2; r++) {
    int y = 84 + r * 124;
    out[r * 2] = Rect{196, y + 10, 72, 72};
    out[r * 2 + 1] = Rect{282, y + 10, 72, 72};
  }
  out[4] = Rect{192, 356, 156, 62};   // Done
  out[5] = Rect{20, 356, 156, 62};    // Wi-Fi 5 min (on battery)
}

}  // namespace okw
