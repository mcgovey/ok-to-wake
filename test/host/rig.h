#pragma once
// Simulates the board's main loop on a computer: same core code, fake sensors,
// fake panel, simulated clock. One step = 50 ms, like the firmware's IMU rate.
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <random>
#include "okw_app.h"
#include "okw_input.h"
#include "okw_render.h"
#include "okw_power.h"
#include "soft_canvas.h"

inline void useNewYorkTime() { setenv("TZ", DEFAULT_TZ, 1); tzset(); }

// Local New York time -> epoch
inline time_t nyc(int y, int mo, int d, int h, int mi, int s = 0) {
  useNewYorkTime();
  struct tm t = {};
  t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; t.tm_sec = s; t.tm_isdst = -1;
  return mktime(&t);
}

struct Accel { float x, y, z; };

struct Rig {
  okw::Settings s;
  okw::App app{s};
  okw::MotionDetector motion;
  okw::TouchTracker touch;
  SoftCanvas cv;
  PanelSim panel{cv};
  okw::Presenter pres{cv, panel};
  uint32_t ms = 1000;   // like millis() a second after boot
  time_t t0;
  std::mt19937 rng{42};
  float noise = 0.0f;   // accelerometer noise per axis (g)
  Accel rest{0, -1, 0}; // board standing upright on the nightstand: gravity along -Y
  int clockShowsSeen = 0;
  uint32_t msOnClock = 0, msLitWhileDark = 0;

  // Power: by default plugged in (USB). battery() switches to running on the LiPo.
  okw::PowerState power;
  okw::PowerPolicy policy;
  okw::TouchWakeGuard wakeGuard;
  okw::ClockKeeper clockKeeper;
  okw::WifiPlan plan;
  bool hasSsid = true, connected = true, intStuck = false, timeValid = true;
  uint32_t msAsleep = 0, gpioWakes = 0, timerWakes = 0;
  uint32_t lastBusy = 0;
  okw::SleepLedger ledger;
  // The ESP32's own clock keeps time from a rough internal oscillator while it
  // light-sleeps; the board's RTC chip has a crystal. sleepClockError is how far
  // off the internal clock runs during sleep (0.02 = 2% fast). The RTC is exact.
  double sleepClockError = 0.0;
  double sysErrMs = 0.0;   // how far the system clock is ahead of real time
  bool rtcResync = true;   // firmware corrects the system clock from the RTC
  void battery(int pct = 80) { power.pmuOk = true; power.usb = false; power.batteryPresent = true; power.charging = false; power.pct = pct; }
  void usb() { power.pmuOk = true; power.usb = true; power.batteryPresent = true; power.charging = true; }

  explicit Rig(time_t start) : t0(start) { useNewYorkTime(); app.setTimeValid(true); }
  time_t trueNow() const { return t0 + (time_t)((ms - 1000) / 1000); }
  time_t now() const { return t0 + (time_t)floor(((double)(ms - 1000) + sysErrMs) / 1000.0); }

  Accel sample(Accel a) {
    std::normal_distribution<float> n(0, noise > 0 ? noise : 1e-9f);
    return {a.x + n(rng), a.y + n(rng), a.z + n(rng)};
  }

  // one pass of the device loop: either a 50 ms tick, or a light-sleep slice on battery
  void step(Accel a, int fingers = 0, int tx = 0, int ty = 0) {
    okw::SleepInputs si;
    si.onBattery = okw::onBattery(power);
    si.wifiOn = plan.wifi;
    si.pressing = touch.pressing();
    si.moving = motion.moving();
    si.presenterSettled = pres.brightness() == pres.shown().brightness;
    si.screenIsScene = app.screen() == okw::Screen::Scene;
    si.previewOrDemo = app.previewActive(ms);
    if (si.pressing || si.moving || !si.presenterSettled || !si.screenIsScene || si.previewOrDemo) lastBusy = ms;
    si.quietMs = ms - lastBusy;
    uint32_t slice = okw::planSleepMs(si);
    if (!slice) ledger.awakeMs[(int)okw::sleepBlocker(si)] += 50;
    if (slice) {
      bool gpio = wakeGuard.allowed(ms) && (fingers > 0 || intStuck);
      uint32_t slept = gpio ? 1 : slice;   // a touch (or a stuck pin) ends the sleep at once
      ms += slept;
      msAsleep += slept;
      ledger.asleepMs += slept;
      ledger.awakeMs[0] += 3;
      sysErrMs += slept * sleepClockError;
      if (gpio) { gpioWakes++; wakeGuard.onWake(ms, fingers > 0 && !touch.stuck()); } else timerWakes++;
      ms += 3;   // awake for one loop pass after each wake (touch + IMU reads over I2C)
    } else {
      ms += 50;
    }
    if (rtcResync && clockKeeper.due(ms)) sysErrMs += 1000.0 * clockKeeper.check(ms, now(), trueNow(), true);
    plan = policy.tick(ms, now(), power, hasSsid, timeValid, connected && hasSsid && plan.wifi);
    app.setTimeValid(timeValid);
    app.setHasSsid(hasSsid);
    app.setPower(power);
    app.setWifiOn(plan.wifi);
    app.setApOn(plan.ap);
    // touch is polled every TOUCH_POLL_MS on the board; five polls per 50 ms tick here
    for (int k = 0; k < 5; k++) {
      auto ev = touch.feed(fingers, tx, ty, ms - 40 + 10 * k);
      if (ev == okw::TouchTracker::Event::Tap) app.tap(touch.x(), touch.y(), ms, now());
      else if (ev == okw::TouchTracker::Event::LongPress) app.longPress(ms, now());
    }
    Accel m = sample(a);
    if (motion.feed(m.x, m.y, m.z, ms)) app.pickedUp(ms);
    else if (motion.moving()) app.stillHandling(ms);
    if (app.takeWifiOpen()) policy.openWifiWindow(ms);
    if (app.takeWifiToggle()) policy.toggleWifiWindow(ms);
    app.update(ms, now());
    pres.tick(app.frame(ms, now()), ms);
    if (app.screen() == okw::Screen::Clock) msOnClock += 50;
  }
  void idle(uint32_t durMs) { for (uint32_t t = 0; t < durMs; t += 50) step(rest); }
  void hold(Accel a, uint32_t durMs, float shake = 0) {
    std::uniform_real_distribution<float> u(-shake, shake);
    for (uint32_t t = 0; t < durMs; t += 50) step({a.x + u(rng), a.y + u(rng), a.z + u(rng)});
  }
  void tapAt(int x, int y, uint32_t pressMs = 150) {
    for (uint32_t t = 0; t < pressMs; t += 50) step(rest, 1, x, y);
    for (int i = 0; i < 6; i++) step(rest);
  }
  void press(int x, int y, uint32_t durMs) { for (uint32_t t = 0; t < durMs; t += 50) step(rest, 1, x, y); for (int i = 0; i < 6; i++) step(rest); }
  // pick up: tilt from rest to `to` over 1 s, wiggle in hand, put back
  void pickUpAndLook(uint32_t lookMs = 4000) {
    Accel to{0, -0.5f, -0.866f};   // tilted ~60 degrees toward your face
    for (int i = 1; i <= 20; i++) { float k = i / 20.0f; step({rest.x + (to.x - rest.x) * k, rest.y + (to.y - rest.y) * k, rest.z + (to.z - rest.z) * k}); }
    hold(to, lookMs, 0.05f);
    for (int i = 1; i <= 20; i++) { float k = i / 20.0f; step({to.x + (rest.x - to.x) * k, to.y + (rest.y - to.y) * k, to.z + (rest.z - to.z) * k}); }
  }
};
