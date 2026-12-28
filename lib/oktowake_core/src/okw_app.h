#pragma once
#include "okw_types.h"
#include "okw_settings.h"
#include "okw_schedule.h"
#include "okw_config.h"
#include "okw_power.h"

#ifndef FAULT_SLOTS
#define FAULT_SLOTS (TOUCH_FAULT_MAX_EVENTS + 1)
#endif

namespace okw {

// Everything needed to draw one screen. Two equal Frames draw identical pixels.
struct Frame {
  Screen screen = Screen::Scene;
  Scene scene = Scene::Setup;
  int16_t ringPermille = -1;    // ring left in 1/1000ths, -1 = none (quantised so redraws stay rare)
  int16_t dx = 0, dy = 0;       // burn-in drift
  uint8_t brightness = 0;       // target panel brightness, 0 = screen off
  int16_t clockMin = -1;        // minutes after midnight shown on the clock
  int16_t greenMin = -1;        // "green at" / "nap ends" time
  bool napLine = false;         // line under the clock says "nap ends" instead of "green at"
  int16_t testLevel = -1;       // brightness test: the value shown on screen, -1 = no test
  bool napButtons = false;
  bool apOn = false;
  bool radioOn = false;         // "Set me up" screen: radio on (getting the time) or off (tap to set up)
  bool noWifiSaved = false;     // clock screen: say that no Wi-Fi is saved
  int16_t editWd = 0, editWe = 0;
  bool editWifiOn = false;      // edit screen's Wi-Fi button state
  int8_t batteryPct = -1;       // battery badge / low icon (only set where it's drawn)
  uint8_t batteryFlags = 0;     // bit0 pmuOk, bit1 usb, bit2 present, bit3 charging
  bool lowBattery = false;

  bool operator==(const Frame &o) const;
  bool operator!=(const Frame &o) const { return !(*this == o); }
};

enum class Source : uint8_t { Motion = 0, Touch = 1 };

// The night light's whole behaviour, minus hardware. Time comes in as
// arguments (ms = millis-style counter, now = Unix time), so tests can run
// a whole night in milliseconds.
class App {
 public:
  explicit App(Settings &s) : s_(s) {}

  void setTimeValid(bool v) { timeValid_ = v; }
  void setApOn(bool v) { apOn_ = v; }
  void setPower(const PowerState &p) { power_ = p; }
  void setWifiOn(bool v) { wifiOn_ = v; }
  void setHasSsid(bool v) { hasSsid_ = v; }

  // Inputs
  void tap(int x, int y, uint32_t ms, time_t now);
  void longPress(uint32_t ms, time_t now);
  void pickedUp(uint32_t ms);          // motion detector fired
  void stillHandling(uint32_t ms);     // still moving in hand: keep the clock up (capped)
  void startNap(int minutes, time_t now);
  void endNap();
  void preview(Scene sc, uint32_t ms);

  // Call often. Handles timeouts.
  void update(uint32_t ms, time_t now);

  Frame frame(uint32_t ms, time_t now) const;
  SceneInfo sceneInfo(time_t now) const;

  bool takeSettingsChanged() { bool c = settingsChanged_; settingsChanged_ = false; return c; }
  bool takeWifiToggle() { bool t = wifiToggle_; wifiToggle_ = false; return t; }   // edit screen's Wi-Fi button
  bool takeWifiOpen() { bool t = wifiOpen_; wifiOpen_ = false; return t; }         // tap on the "Set me up" screen
  void startBrightnessTest(uint32_t ms);
  int brightnessTestLevel(uint32_t ms) const;   // -1 when no test is running
  bool previewActive(uint32_t ms) const;
  Screen screen() const { return screen_; }
  const Nap &nap() const { return nap_; }
  bool muted(Source src, uint32_t ms) const;

  // Diagnostics
  uint32_t clockShows = 0, mutedEvents = 0;
  const char *lastReason = "none";

 private:
  bool allow(Source src, uint32_t ms);   // fault guard
  void showClock(uint32_t ms, const char *why);

  Settings &s_;
  mutable Nap nap_;
  bool timeValid_ = false, apOn_ = false, settingsChanged_ = false, wifiOn_ = true, wifiToggle_ = false;
  bool hasSsid_ = true, wifiOpen_ = false;
  PowerState power_;
  Screen screen_ = Screen::Scene;
  uint32_t clockShownAt_ = 0, uiUntil_ = 0, cooldownUntil_ = 0, previewUntil_ = 0;
  Scene previewScene_ = Scene::Dark;
  bool previewOn_ = false;
  bool brightTestOn_ = false;
  uint32_t brightTestStart_ = 0;

  // fault guard: ring buffer of recent trigger times per source
  uint32_t evt_[2][FAULT_SLOTS] = {};
  uint8_t evtN_[2] = {0, 0}, evtHead_[2] = {0, 0};
  uint32_t muteUntil_[2] = {0, 0};
  bool mutedFlag_[2] = {false, false};
  uint32_t capHits_[FAULT_CAP_HITS] = {};
  uint8_t capN_ = 0, capHead_ = 0;
  bool clockByMotion_ = false;
  void mute(Source src, uint32_t ms);

 public:
  static constexpr int kFaultSlots = FAULT_SLOTS;
};

// Screen layout, shared by drawing and touch handling.
void napButtonRects(const Frame &f, Rect out[3], int minutesOut[3]);
constexpr int kEditButtons = 6;
void editButtonRects(Rect out[kEditButtons]);   // wd-, wd+, we-, we+, done, wifi

}  // namespace okw
