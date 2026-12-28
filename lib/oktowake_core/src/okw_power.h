#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "okw_input.h"
#include "okw_types.h"

namespace okw {

// What the battery chip (AXP2101) reports.
struct PowerState {
  bool pmuOk = false;          // chip found (if not, assume USB power)
  bool usb = false;            // USB-C power present
  bool batteryPresent = false;
  bool charging = false;
  int pct = -1;                // 0..100, -1 unknown
  uint16_t mv = 0;
};

bool onBattery(const PowerState &p);     // running from the LiPo, no USB
bool lowBattery(const PowerState &p);
void batterySummary(const PowerState &p, char *out, size_t n);   // "82% charging", "USB power", ...

struct WifiPlan {
  bool wifi = true;      // radio on
  bool ap = false;       // setup hotspot on
  bool syncing = false;  // daily time sync in progress
};

// When the radio and hotspot should be on.
//  - Plugged in (or no battery chip): Wi-Fi on.
//  - On battery with Wi-Fi saved and a valid time: off, except a brief daily
//    time sync and a 5-minute window you open from the long-press screen.
//  - On battery with no Wi-Fi saved, or no valid time: on for SETUP_WINDOW_MS
//    after power-up or unplugging, then off. With Wi-Fi saved but no time, a
//    brief try once an hour. The 5-minute window still works.
//  - Hotspot: as NetPolicy says, but never during a time sync.
class PowerPolicy {
 public:
  WifiPlan tick(uint32_t ms, time_t now, const PowerState &p, bool hasSsid, bool timeValid, bool connected);
  void toggleWifiWindow(uint32_t ms);
  void openWifiWindow(uint32_t ms);
  bool wifiWindowOpen(uint32_t ms) const;
  bool setupWindowOpen(uint32_t ms) const;
  void ntpSynced(time_t now) { lastSync_ = now; syncing_ = false; }
  time_t lastSync() const { return lastSync_; }

 private:
  NetPolicy net_;
  bool netActive_ = false;
  uint32_t windowUntil_ = 0;
  bool windowOpen_ = false;
  bool syncing_ = false;
  uint32_t syncStartMs_ = 0;
  time_t lastSync_ = 0;
  bool seen_ = false;
  uint32_t externalMs_ = 0;    // last tick on USB power (or power-up)
  uint32_t lastTryMs_ = 0;     // last no-time sync attempt
};

// Decides whether the board may light-sleep right now, and for how long.
struct SleepInputs {
  bool onBattery = false;
  bool wifiOn = true;
  bool pressing = false;       // finger on the screen
  bool moving = false;         // board being handled
  bool presenterSettled = true;// no fade in progress
  bool screenIsScene = true;   // not showing the clock or edit screen
  bool previewOrDemo = false;
  uint32_t quietMs = 0;        // time since the last touch, movement, clock or fade
};
uint32_t planSleepMs(const SleepInputs &in);

// Why the board stayed awake instead of sleeping (for the battery log).
enum class Blocker : uint8_t { None = 0, NotOnBattery, Wifi, Pressing, Moving, Fading, NotScene, Preview, kCount };
Blocker sleepBlocker(const SleepInputs &in);
const char *blockerName(Blocker b);

// Adds up where the time went between battery log lines.
struct SleepLedger {
  uint32_t asleepMs = 0, timerWakes = 0, touchWakes = 0;
  uint32_t awakeMs[(int)Blocker::kCount] = {};   // [None] = awake doing a loop pass between sleeps
  void reset() { *this = SleepLedger(); }
  uint32_t totalMs() const;
};

// Guards against a touch interrupt pin that's stuck low: every sleep would
// end at once. Counts wake-ups that didn't come with a real touch.
class TouchWakeGuard {
 public:
  bool allowed(uint32_t ms) const;
  void onWake(uint32_t ms, bool realTouch);
  bool muted(uint32_t ms) const { return !allowed(ms); }
 private:
  uint32_t first_ = 0, muteUntil_ = 0;
  int count_ = 0;
  bool mutedFlag_ = false;
};

// Keeps the system clock in line with the board's crystal RTC (see config).
class ClockKeeper {
 public:
  bool due(uint32_t ms) const;
  // Seconds to add to the system clock (0 = leave it). Call when due().
  long check(uint32_t ms, time_t sys, time_t rtc, bool rtcOk);
  uint32_t corrections = 0;
  long lastDriftS = 0;   // system minus RTC at the last check
 private:
  bool checked_ = false;
  uint32_t lastMs_ = 0;
};

}  // namespace okw
