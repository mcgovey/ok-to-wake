#include "okw_power.h"
#include "okw_config.h"
#include <stdio.h>

namespace okw {

static bool before(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }

bool onBattery(const PowerState &p) { return p.pmuOk && !p.usb; }

bool lowBattery(const PowerState &p) {
  return p.pmuOk && p.batteryPresent && !p.usb && p.pct >= 0 && p.pct <= LOW_BATTERY_PCT;
}

void batterySummary(const PowerState &p, char *out, size_t n) {
  if (!p.pmuOk) { snprintf(out, n, "USB power"); return; }
  if (!p.batteryPresent) { snprintf(out, n, "%s", p.usb ? "USB (no battery)" : "no battery"); return; }
  if (p.pct < 0) { snprintf(out, n, "%s", p.usb ? "USB" : "battery"); return; }
  snprintf(out, n, "%d%%%s", p.pct, p.charging ? " charging" : (p.usb ? " USB" : ""));
}

void PowerPolicy::toggleWifiWindow(uint32_t ms) {
  if (wifiWindowOpen(ms)) { windowOpen_ = false; return; }
  windowOpen_ = true;
  windowUntil_ = ms + WIFI_WINDOW_MS;
}

void PowerPolicy::openWifiWindow(uint32_t ms) {
  windowOpen_ = true;
  windowUntil_ = ms + WIFI_WINDOW_MS;
}

bool PowerPolicy::wifiWindowOpen(uint32_t ms) const { return windowOpen_ && before(ms, windowUntil_); }

bool PowerPolicy::setupWindowOpen(uint32_t ms) const { return seen_ && before(ms, externalMs_ + SETUP_WINDOW_MS); }

WifiPlan PowerPolicy::tick(uint32_t ms, time_t now, const PowerState &p, bool hasSsid, bool timeValid, bool connected) {
  if (windowOpen_ && !before(ms, windowUntil_)) windowOpen_ = false;
  if (!seen_ || !onBattery(p)) { seen_ = true; externalMs_ = ms; lastTryMs_ = ms; }
  bool setup = setupWindowOpen(ms);
  if (setup) lastTryMs_ = ms;

  // Daily brief time sync while on battery
  if (onBattery(p) && hasSsid && timeValid) {
    if (!syncing_ && (lastSync_ == 0 || now - lastSync_ >= (time_t)NTP_SYNC_INTERVAL_SEC)) {
      syncing_ = true;
      syncStartMs_ = ms;
    }
    if (syncing_ && (uint32_t)(ms - syncStartMs_) > NTP_SYNC_TIMEOUT_MS) {
      syncing_ = false;
      lastSync_ = now;   // try again tomorrow
    }
  } else if (onBattery(p) && hasSsid && !timeValid && !setup) {
    // No valid time: a brief try once an hour instead of the radio on all night
    if (!syncing_ && (uint32_t)(ms - lastTryMs_) >= NO_TIME_RETRY_MS) {
      syncing_ = true;
      syncStartMs_ = ms;
    }
    if (syncing_ && (uint32_t)(ms - syncStartMs_) > NTP_SYNC_TIMEOUT_MS) {
      syncing_ = false;
      lastTryMs_ = ms;
    }
  } else {
    syncing_ = false;
  }

  WifiPlan plan;
  plan.syncing = syncing_;
  bool needSetup = !hasSsid || !timeValid;
  plan.wifi = !onBattery(p) || (needSetup && setup) || wifiWindowOpen(ms) || syncing_;
  if (plan.wifi) {
    if (!netActive_) { net_ = NetPolicy(); netActive_ = true; }
    bool ap = net_.wantAP(hasSsid, connected, ms);
    plan.ap = ap && !(syncing_ && hasSsid);
  } else {
    netActive_ = false;
    plan.ap = false;
  }
  return plan;
}

Blocker sleepBlocker(const SleepInputs &in) {
  if (!in.onBattery) return Blocker::NotOnBattery;
  if (in.wifiOn) return Blocker::Wifi;
  if (in.pressing) return Blocker::Pressing;
  if (in.moving) return Blocker::Moving;
  if (!in.presenterSettled) return Blocker::Fading;
  if (!in.screenIsScene) return Blocker::NotScene;
  if (in.previewOrDemo) return Blocker::Preview;
  return Blocker::None;
}

const char *blockerName(Blocker b) {
  static const char *names[] = {"work", "usb", "wifi", "press", "moving", "fade", "clock", "preview"};
  int i = (int)b;
  return i >= 0 && i < (int)Blocker::kCount ? names[i] : "?";
}

uint32_t SleepLedger::totalMs() const {
  uint32_t t = asleepMs;
  for (auto v : awakeMs) t += v;
  return t;
}

uint32_t planSleepMs(const SleepInputs &in) {
  if (sleepBlocker(in) != Blocker::None) return 0;
  return in.quietMs >= SLEEP_LONG_AFTER_MS ? SLEEP_SLICE_LONG_MS : SLEEP_SLICE_MS;
}

bool TouchWakeGuard::allowed(uint32_t ms) const { return !(mutedFlag_ && before(ms, muteUntil_)); }

void TouchWakeGuard::onWake(uint32_t ms, bool realTouch) {
  if (realTouch) { count_ = 0; return; }
  if (mutedFlag_ && !before(ms, muteUntil_)) mutedFlag_ = false;
  if (count_ == 0 || (uint32_t)(ms - first_) > GPIO_WAKE_FAULT_WINDOW_MS) { first_ = ms; count_ = 0; }
  if (++count_ >= GPIO_WAKE_FAULT_COUNT) {
    mutedFlag_ = true;
    muteUntil_ = ms + GPIO_WAKE_MUTE_MS;
    count_ = 0;
  }
}

bool ClockKeeper::due(uint32_t ms) const { return !checked_ || (uint32_t)(ms - lastMs_) >= RTC_RESYNC_MS; }

long ClockKeeper::check(uint32_t ms, time_t sys, time_t rtc, bool rtcOk) {
  checked_ = true;
  lastMs_ = ms;
  if (!rtcOk) return 0;
  lastDriftS = (long)(sys - rtc);
  if (lastDriftS >= RTC_RESYNC_MIN_DRIFT_S || lastDriftS <= -RTC_RESYNC_MIN_DRIFT_S) {
    corrections++;
    return -lastDriftS;
  }
  return 0;
}

}  // namespace okw
