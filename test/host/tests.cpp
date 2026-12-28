// Host tests for the ok-to-wake night light.
// Build and run:  make -C test/host test
#include <cmath>
#include <cstring>
#include "minitest.h"
#include "rig.h"
#include "okw_schedule.h"
#include "legacy_main.h"

using okw::Scene;
using okw::Screen;

static Scene sceneAtLocal(okw::Settings &s, int y, int mo, int d, int h, int mi, float *ring = nullptr) {
  okw::Nap nap;
  auto si = okw::sceneAt(nyc(y, mo, d, h, mi), s, nap);
  if (ring) *ring = si.ring;
  return si.scene;
}

// ---------------------------------------------------------------------------
// Schedule
// ---------------------------------------------------------------------------
TEST("schedule: weekday night, yellow, green, dark at the right minutes") {
  okw::Settings s;   // 7:00 wake, 7 PM bed, 15 min yellow, 60 min green
  // Mon 21 Dec 2026 evening into Tue 22 Dec morning
  CHECK(sceneAtLocal(s, 2026, 12, 21, 18, 59) == Scene::Dark);
  CHECK(sceneAtLocal(s, 2026, 12, 21, 19, 0) == Scene::Night);
  CHECK(sceneAtLocal(s, 2026, 12, 21, 23, 59) == Scene::Night);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 3, 0) == Scene::Night);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 6, 44) == Scene::Night);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 6, 45) == Scene::Almost);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 6, 59) == Scene::Almost);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 7, 0) == Scene::Wake);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 7, 59) == Scene::Wake);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 8, 0) == Scene::Dark);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 13, 0) == Scene::Dark);
}

TEST("schedule: weekend wake time applies Sat and Sun mornings only") {
  okw::Settings s;
  s.wakeWe = 8 * 60;
  // Fri 25 Dec night -> Sat 26 Dec morning uses 8:00
  CHECK(sceneAtLocal(s, 2026, 12, 26, 7, 0) == Scene::Night);
  CHECK(sceneAtLocal(s, 2026, 12, 26, 7, 45) == Scene::Almost);
  CHECK(sceneAtLocal(s, 2026, 12, 26, 8, 0) == Scene::Wake);
  CHECK(sceneAtLocal(s, 2026, 12, 27, 8, 0) == Scene::Wake);    // Sunday
  CHECK(sceneAtLocal(s, 2026, 12, 28, 7, 0) == Scene::Wake);    // Monday back to 7:00
  CHECK(sceneAtLocal(s, 2026, 12, 28, 8, 0) == Scene::Dark);
}

TEST("schedule: shrinking ring covers the last hour and ends at wake") {
  okw::Settings s;
  float r;
  sceneAtLocal(s, 2026, 12, 22, 5, 59, &r); CHECK(r < 0);
  sceneAtLocal(s, 2026, 12, 22, 6, 0, &r);  CHECK(std::fabs(r - 1.0f) < 0.001f);
  sceneAtLocal(s, 2026, 12, 22, 6, 30, &r); CHECK(std::fabs(r - 0.5f) < 0.001f);
  sceneAtLocal(s, 2026, 12, 22, 6, 50, &r); CHECK(std::fabs(r - 10.0f / 60) < 0.001f);
  sceneAtLocal(s, 2026, 12, 22, 7, 0, &r);  CHECK(r < 0);
}

TEST("schedule: bedtime after midnight") {
  okw::Settings s;
  s.bed = 30;   // 12:30 AM
  CHECK(sceneAtLocal(s, 2026, 12, 21, 23, 0) == Scene::Dark);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 0, 29) == Scene::Dark);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 0, 30) == Scene::Night);
  CHECK(sceneAtLocal(s, 2026, 12, 22, 7, 0) == Scene::Wake);
}

// Walk every minute through a night and count scene changes: there must be no
// flicker to Dark in the middle of the night, even across a clock change.
static void checkNightIsSolid(int y, int mo, int d, const char *label) {
  okw::Settings s;
  okw::Nap nap;
  time_t start = nyc(y, mo, d, 19, 0), end = nyc(y, mo, d + 1, 6, 44);
  int bad = 0;
  for (time_t t = start; t <= end; t += 60)
    if (okw::sceneAt(t, s, nap).scene != Scene::Night) bad++;
  CHECK_MSG(bad == 0, "%s: %d minutes not showing the moon", label, bad);
}

TEST("daylight saving: spring forward night has no gaps, green at 7:00 EDT") {
  checkNightIsSolid(2027, 3, 13, "spring forward");
  okw::Settings s;
  okw::Nap nap;
  time_t green = okw::sceneAt(nyc(2027, 3, 14, 6, 59), s, nap).nextGreen;
  CHECK_EQ((long long)green, (long long)1805022000LL);   // 2027-03-14 11:00 UTC = 7:00 EDT
  CHECK(okw::sceneAt(green - 60, s, nap).scene == Scene::Almost);
  CHECK(okw::sceneAt(green, s, nap).scene == Scene::Wake);
}

TEST("daylight saving: fall back night has no gaps, green at 7:00 EST") {
  checkNightIsSolid(2026, 10, 31, "fall back");
  okw::Settings s;
  okw::Nap nap;
  time_t green = okw::sceneAt(nyc(2026, 11, 1, 6, 59), s, nap).nextGreen;
  CHECK_EQ((long long)green, (long long)1793534400LL);   // 2026-11-01 12:00 UTC = 7:00 EST
  CHECK(okw::sceneAt(green, s, nap).scene == Scene::Wake);
}

TEST("schedule: exactly four changes per day over two weeks") {
  okw::Settings s;
  okw::Nap nap;
  time_t start = nyc(2026, 12, 21, 12, 0);
  Scene last = okw::sceneAt(start, s, nap).scene;
  int changes = 0;
  for (time_t t = start; t < start + 14 * 86400; t += 60) {
    Scene sc = okw::sceneAt(t, s, nap).scene;
    if (sc != last) { changes++; last = sc; }
  }
  CHECK_EQ(changes, 14 * 4);
}

TEST("nap: moon with shrinking ring, green for 20 minutes, then dark") {
  okw::Settings s;
  okw::Nap nap;
  time_t t = nyc(2026, 12, 21, 13, 0);
  nap.start = t; nap.end = t + 90 * 60;
  auto a = okw::sceneAt(t, s, nap);
  CHECK(a.scene == Scene::Night); CHECK(std::fabs(a.ring - 1.0f) < 0.001f);
  auto b = okw::sceneAt(t + 45 * 60, s, nap);
  CHECK(b.scene == Scene::Night); CHECK(std::fabs(b.ring - 0.5f) < 0.001f);
  CHECK(okw::sceneAt(t + 90 * 60, s, nap).scene == Scene::Wake);
  CHECK(okw::sceneAt(t + 109 * 60, s, nap).scene == Scene::Wake);
  CHECK(okw::sceneAt(t + 110 * 60, s, nap).scene == Scene::Dark);
  CHECK(!nap.active());
}

// ---------------------------------------------------------------------------
// The reported bug: clock stays on forever
// ---------------------------------------------------------------------------

// The first firmware's pick-up check, copied from its pollMotion(). It only
// re-centred after 2 s of near-perfect stillness, and it kept the clock alive
// for as long as it saw "movement", with no limit.
// Seconds the old firmware would spend on the clock in 10 minutes on the nightstand.
static double legacySecondsOnClock(float noise) {
  std::mt19937 rng(7);
  std::normal_distribution<float> n(0, noise);
  LegacyMotion m;
  bool onClock = false;
  uint32_t until = 0, cooldown = 0, onMs = 0;
  for (uint32_t ms = 0; ms < 600000; ms += 50) {
    bool moved = m.moved(n(rng), -1 + n(rng), n(rng));   // upright, untouched
    if (moved) {
      if (onClock) until = ms + 8000;                    // old code: extend, no cap
      else if (ms >= cooldown) { onClock = true; until = ms + 8000; }
    }
    if (onClock && ms >= until) { onClock = false; cooldown = ms + 4000; }
    if (onClock) onMs += 50;
  }
  return onMs / 1000.0;
}

TEST("bug: old pick-up check kept the clock on when the board stands upright") {
  // Documents the cause: with ~0.01 g of sensor jitter the old check never
  // re-centred, so the untouched board showed the clock almost all the time.
  double quiet = legacySecondsOnClock(0.003f), jittery = legacySecondsOnClock(0.012f);
  std::printf("    old firmware, untouched 10 min: %.0f s on clock (0.003 g jitter), %.0f s (0.012 g jitter)\n", quiet, jittery);
  CHECK(jittery > 500);   // the bug reproduces
}

TEST("fix: untouched board never shows the clock, whatever the jitter or angle") {
  const float noises[] = {0.0f, 0.005f, 0.012f, 0.02f, 0.04f};
  const okw::Settings dflt;
  Accel angles[] = {{0, -1, 0}, {0, 0, 1}, {0.5f, -0.707f, 0.5f}};
  for (float nz : noises)
    for (auto a : angles) {
      Rig r(nyc(2026, 12, 22, 13, 0));
      r.noise = nz; r.rest = a;
      r.idle(10 * 60 * 1000);
      CHECK_MSG(r.app.clockShows == 0, "noise %.3f g, angle (%.2f,%.2f,%.2f): clock shown %u times",
                nz, a.x, a.y, a.z, r.app.clockShows);
      CHECK_MSG(r.panel.dark(), "screen not dark during the day (noise %.3f)", nz);
    }
}

TEST("fix: the clock always goes away, even if the motion sensor is stuck") {
  Rig r(nyc(2026, 12, 22, 13, 0));
  r.idle(5000);
  // Faulty sensor: says "picked up / still handling" every tick for 10 minutes.
  uint32_t onMs = 0;
  for (int i = 0; i < 12000; i++) {
    r.ms += 50;
    r.app.pickedUp(r.ms);
    r.app.stillHandling(r.ms);
    r.app.update(r.ms, r.now());
    r.pres.tick(r.app.frame(r.ms, r.now()), r.ms);
    if (r.app.screen() == Screen::Clock) onMs += 50;
  }
  std::printf("    stuck sensor for 10 min: clock on %.0f s, input muted: %s\n", onMs / 1000.0,
              r.app.muted(okw::Source::Motion, r.ms) ? "yes" : "no");
  CHECK(onMs <= FAULT_CAP_HITS * CLOCK_MAX_MS + 1000);   // muted after a few capped showings
  CHECK(r.app.screen() == Screen::Scene);
  CHECK(r.app.muted(okw::Source::Motion, r.ms));
}

// ---------------------------------------------------------------------------
// Pick-up behaviour
// ---------------------------------------------------------------------------
TEST("pick-up: shows the clock once, then the screen goes dark again (daytime)") {
  Rig r(nyc(2026, 12, 22, 13, 0));
  r.noise = 0.01f;
  r.idle(10000);
  CHECK(r.panel.dark());
  r.pickUpAndLook(4000);
  CHECK(r.app.screen() == Screen::Clock);
  CHECK_EQ(r.app.clockShows, 1u);
  CHECK(!r.panel.dark());
  r.idle(CLOCK_SHOW_MS + 5000);   // put down: clock times out, fade, power off
  CHECK(r.app.screen() == Screen::Scene);
  CHECK(r.panel.dark());
  CHECK(r.panel.power);            // never put to sleep: black frame at brightness 0
  CHECK(r.panel.brightness == 0);
  r.idle(60000);
  CHECK_EQ(r.app.clockShows, 1u);  // no re-trigger after setting it down
}

TEST("pick-up: at night the clock is dim and the moon comes back") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.idle(10000);
  uint8_t nightB = okw::nightBrightness(r.s);
  CHECK_EQ(r.pres.brightness(), nightB);
  r.pickUpAndLook(3000);
  CHECK(r.app.screen() == Screen::Clock);
  CHECK(r.pres.brightness() <= nightB + 1);
  r.idle(CLOCK_SHOW_MS + 3000);
  CHECK(r.app.screen() == Screen::Scene);
  CHECK(r.pres.shown().scene == Scene::Night);
  // moon colour visible in the middle of the screen
  CHECK(r.panel.visible[(okw::SCREEN_H / 2 + r.pres.shown().dy) * okw::SCREEN_W + okw::SCREEN_W / 2 + r.pres.shown().dx - 50] != 0);
}

TEST("pick-up: knocks on the nightstand don't show the clock") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.noise = 0.01f;
  r.idle(10000);
  for (int k = 0; k < 30; k++) {
    r.step({0.6f, -1.6f, 0.4f});   // single sharp spike
    r.idle(2000);
  }
  CHECK_EQ(r.app.clockShows, 0u);
}

TEST("pick-up: set down at a new angle, no stuck clock") {
  Rig r(nyc(2026, 12, 22, 13, 0));
  r.noise = 0.01f;
  r.idle(10000);
  r.pickUpAndLook(3000);
  r.rest = {0.5f, -0.707f, 0.5f};   // put back leaning ~45 degrees
  r.idle(120000);
  CHECK_EQ(r.app.clockShows, 1u);
  CHECK(r.msOnClock < 20000);
  CHECK(r.panel.dark());
}

TEST("pick-up: holding it a long time still ends the clock after the cap") {
  Rig r(nyc(2026, 12, 22, 13, 0));
  r.idle(10000);
  r.pickUpAndLook(60000);   // waving it around for a minute
  CHECK(r.msOnClock <= CLOCK_MAX_MS + 1000);
}

// ---------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------
TEST("touch: tap shows the clock for 8 seconds") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.idle(5000);
  r.tapAt(180, 100);
  CHECK(r.app.screen() == Screen::Clock);
  r.idle(CLOCK_SHOW_MS - 1000);
  CHECK(r.app.screen() == Screen::Clock);
  r.idle(1500);
  CHECK(r.app.screen() == Screen::Scene);
}

TEST("touch: a single glitchy read is not a tap") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.idle(5000);
  okw::TouchTracker t;
  int taps = 0;
  for (int i = 0; i < 200; i++) {   // one stray read every 500 ms
    auto e = t.feed((i % 20 == 0) ? 1 : 0, 100, 100, 1000 + i * 25);
    if (e != okw::TouchTracker::Event::None) taps++;
  }
  CHECK_EQ(taps, 0);
}

TEST("touch: flickering touch chip can't keep the clock on") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.idle(5000);
  uint32_t on = 0;
  for (int k = 0; k < 600; k++) {          // 10 minutes of phantom taps every second
    for (int i = 0; i < 3; i++) r.step(r.rest, 1, 50, 50);
    for (int i = 0; i < 17; i++) r.step(r.rest, 0);
  }
  on = r.msOnClock;
  std::printf("    phantom taps every second for 10 min: clock on %.0f s\n", on / 1000.0);
  // Touch is muted for 2 minutes after 30 taps in 2 minutes, so a broken chip
  // keeps the clock up at most about a fifth of the time.
  CHECK(on < 180000);
}

TEST("touch: stuck finger reading gives one long press, no taps") {
  okw::TouchTracker t;
  int taps = 0, longs = 0;
  for (uint32_t ms = 0; ms < 120000; ms += 30) {
    auto e = t.feed(1, 100, 100, ms);
    if (e == okw::TouchTracker::Event::Tap) taps++;
    if (e == okw::TouchTracker::Event::LongPress) longs++;
  }
  CHECK_EQ(taps, 0);
  CHECK_EQ(longs, 1);
}

TEST("touch: long press edits wake times, + adds 15 minutes, Done saves") {
  Rig r(nyc(2026, 12, 22, 20, 0));
  r.idle(5000);
  r.press(100, 100, LONG_PRESS_MS + 200);
  CHECK(r.app.screen() == Screen::Edit);
  okw::Rect b[okw::kEditButtons];
  okw::editButtonRects(b);
  r.tapAt(b[1].x + 10, b[1].y + 10);   // weekday +
  CHECK_EQ(r.s.wakeWd, 7 * 60 + 15);
  r.tapAt(b[2].x + 10, b[2].y + 10);   // weekend -
  CHECK_EQ(r.s.wakeWe, 7 * 60 - 15);
  CHECK(r.app.takeSettingsChanged());
  r.tapAt(b[4].x + 10, b[4].y + 10);   // Done
  CHECK(r.app.screen() == Screen::Scene);
}

TEST("touch: edit screen times out after 20 seconds") {
  Rig r(nyc(2026, 12, 22, 20, 0));
  r.idle(5000);
  r.press(100, 100, LONG_PRESS_MS + 200);
  CHECK(r.app.screen() == Screen::Edit);
  r.idle(EDIT_TIMEOUT_MS + 1000);
  CHECK(r.app.screen() == Screen::Scene);
}

TEST("nap: daytime tap offers nap buttons; 1.5h button starts a nap") {
  Rig r(nyc(2026, 12, 22, 13, 0));
  r.idle(5000);
  r.tapAt(180, 100);
  okw::Frame f = r.app.frame(r.ms, r.now());
  CHECK(f.napButtons);
  okw::Rect b[3]; int mins[3];
  okw::napButtonRects(f, b, mins);
  r.tapAt(b[1].x + 20, b[1].y + 20);
  CHECK(r.app.nap().active());
  CHECK_EQ((long long)(r.app.nap().end - r.app.nap().start), 90LL * 60);
  r.idle(2000);
  CHECK(r.pres.shown().scene == Scene::Night);
  CHECK(r.pres.shown().ringPermille >= 995);
}

TEST("nap: long press ends a nap early") {
  Rig r(nyc(2026, 12, 22, 13, 0));
  r.idle(2000);
  r.app.startNap(60, r.now());
  r.idle(5000);
  CHECK(r.pres.shown().scene == Scene::Night);
  r.press(100, 100, LONG_PRESS_MS + 200);
  CHECK(!r.app.nap().active());
  r.idle(CLOCK_SHOW_MS + 5000);
  CHECK(r.panel.dark());
}

// ---------------------------------------------------------------------------
// A whole simulated day on the "panel"
// ---------------------------------------------------------------------------
TEST("full day: what's actually visible, minute by minute") {
  Rig r(nyc(2026, 12, 21, 12, 0));
  // Run 24 h at 50 ms ticks would be slow; jump the clock forward a minute at a
  // time and let the loop run a few ticks each minute.
  int litDay = 0, darkNight = 0;
  for (int m = 0; m < 24 * 60; m++) {
    r.t0 += 60 - 3;   // 64 ticks below add 3.2 s, so wall time advances ~1 minute per loop
    for (int i = 0; i < 64; i++) r.step(r.rest);   // run the loop until any fade settles
    okw::Nap nap;
    Scene want = okw::sceneAt(r.now(), r.s, nap).scene;
    if (want == Scene::Dark && !r.panel.dark()) litDay++;
    if (want != Scene::Dark && r.panel.dark()) {
      darkNight++;
      time_t t = r.now(); struct tm lt; localtime_r(&t, &lt);
      std::printf("    dark at %02d:%02d: want %s, shown %s bri %u power %d\n", lt.tm_hour, lt.tm_min, okw::sceneName(want),
                  okw::sceneName(r.pres.shown().scene), r.panel.brightness, r.panel.power);
    }
  }
  CHECK_MSG(litDay == 0, "%d daytime minutes with something lit", litDay);
  CHECK_MSG(darkNight == 0, "%d night/wake minutes with a dark screen", darkNight);
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
TEST("render: drift never pushes the picture off the screen") {
  okw::Settings s;
  okw::App app(s);
  app.setTimeValid(true);
  SoftCanvas cv;
  for (uint32_t k = 0; k < 200; k++) {
    uint32_t ms = k * DRIFT_STEP_MS;
    okw::Frame f = app.frame(ms, nyc(2026, 12, 22, 6, 30));
    okw::render(f, cv);
    int x0, y0, x1, y1;
    CHECK(cv.litBox(x0, y0, x1, y1));
    CHECK_MSG(x0 > 0 && y0 > 0 && x1 < okw::SCREEN_W - 1 && y1 < okw::SCREEN_H - 1,
              "drift step %u clipped: box %d,%d..%d,%d", k, x0, y0, x1, y1);
  }
}

TEST("render: the moon moves over time (burn-in protection)") {
  okw::Settings s;
  okw::App app(s);
  app.setTimeValid(true);
  int maxShift = 0;
  okw::Frame f0 = app.frame(0, nyc(2026, 12, 22, 2, 0));
  for (uint32_t k = 1; k < 100; k++) {
    okw::Frame f = app.frame(k * DRIFT_STEP_MS, nyc(2026, 12, 22, 2, 0));
    maxShift = std::max(maxShift, std::abs(f.dx - f0.dx) + std::abs(f.dy - f0.dy));
  }
  CHECK(maxShift >= DRIFT_PX);
}

TEST("render: daytime frame is completely black") {
  okw::Settings s;
  okw::App app(s);
  app.setTimeValid(true);
  SoftCanvas cv;
  okw::Frame f = app.frame(0, nyc(2026, 12, 22, 13, 0));
  CHECK(f.scene == Scene::Dark);
  CHECK_EQ(f.brightness, 0);
  okw::render(f, cv);
  CHECK_EQ(cv.litPixels(), 0);
}

// ---------------------------------------------------------------------------
// Wi-Fi and settings
// ---------------------------------------------------------------------------
TEST("wifi: hotspot only after 3 minutes down, off 2 minutes after reconnecting") {
  okw::NetPolicy p;
  CHECK(p.wantAP(false, false, 0));              // nothing saved: setup hotspot
  okw::NetPolicy q;
  uint32_t t = 0;
  CHECK(!q.wantAP(true, true, t));               // normal
  t += 1000; CHECK(!q.wantAP(true, false, t));   // router reboots
  t += 120000; CHECK(!q.wantAP(true, false, t)); // 2 min down: still no hotspot
  t += 61000; CHECK(q.wantAP(true, false, t));   // 3 min: hotspot on
  t += 1000; CHECK(q.wantAP(true, true, t));     // back: hotspot stays a bit
  t += 121000; CHECK(!q.wantAP(true, true, t));  // then off
}

TEST("wifi: losing Wi-Fi all night doesn't change the light") {
  // The schedule only needs the clock, which keeps running from the RTC.
  okw::Settings s;
  okw::App app(s);
  app.setTimeValid(true);
  okw::NetPolicy net;
  time_t t = nyc(2026, 12, 21, 19, 0);
  int wrong = 0;
  for (int m = 0; m < 13 * 60; m++, t += 60) {
    app.setApOn(net.wantAP(true, false, (uint32_t)m * 60000));
    app.update((uint32_t)m * 60000, t);
    okw::Nap nap;
    if (app.frame((uint32_t)m * 60000, t).scene != okw::sceneAt(t, s, nap).scene) wrong++;
  }
  CHECK_EQ(wrong, 0);
}

TEST("settings: time parsing and clamping") {
  CHECK_EQ(okw::parseHHMM("07:30", -1), 450);
  CHECK_EQ(okw::parseHHMM("7:05", -1), 425);
  CHECK_EQ(okw::parseHHMM("23:59:00", -1), 1439);
  CHECK_EQ(okw::parseHHMM("24:00", -1), -1);
  CHECK_EQ(okw::parseHHMM("7.30", -1), -1);
  CHECK_EQ(okw::parseHHMM("", -1), -1);
  CHECK_EQ(okw::parseHHMM("ab:cd", -1), -1);
  okw::Settings s;
  s.wakeWd = -15; s.nightLvl = 99; s.green = 0;
  s.sanitize();
  CHECK_EQ(s.wakeWd, 1425);
  CHECK_EQ(s.nightLvl, 10);
  CHECK_EQ(s.green, 5);
  char buf[16];
  okw::formatHHMM(0, true, buf, sizeof buf); CHECK(std::strcmp(buf, "12:00 AM") == 0);
  okw::formatHHMM(13 * 60 + 5, true, buf, sizeof buf); CHECK(std::strcmp(buf, "1:05 PM") == 0);
}

// ---------------------------------------------------------------------------
// Battery and power (Kev's battery-first changes, now in the tested core)
// ---------------------------------------------------------------------------
TEST("power: Wi-Fi on when plugged in, off on battery once time is set") {
  okw::PowerPolicy pol;
  okw::PowerState usb; usb.pmuOk = true; usb.usb = true; usb.batteryPresent = true;
  okw::PowerState bat; bat.pmuOk = true; bat.usb = false; bat.batteryPresent = true; bat.pct = 70;
  okw::PowerState nochip;   // battery chip not found: treated as USB
  time_t t = nyc(2026, 12, 22, 20, 0);
  CHECK(pol.tick(0, t, usb, true, true, true).wifi);
  CHECK(pol.tick(0, t, nochip, true, true, true).wifi);
  CHECK(pol.tick(1000, t, bat, true, true, false).wifi);             // first time on battery: daily sync runs
  okw::PowerPolicy p2;
  p2.ntpSynced(t);
  CHECK(!p2.tick(0, t + 60, bat, true, true, false).wifi);           // synced recently: radio off
  CHECK(p2.tick(0, t + 60, bat, false, true, false).wifi);           // no Wi-Fi saved yet: on (setup)
  CHECK(p2.tick(0, t + 60, bat, true, false, false).wifi);           // no valid time: on
}

TEST("power: daily time sync on battery runs once, gives up after 20 s, retries a day later") {
  okw::PowerPolicy pol;
  okw::PowerState bat; bat.pmuOk = true; bat.batteryPresent = true; bat.pct = 70;
  time_t t = nyc(2026, 12, 22, 20, 0);
  auto p = pol.tick(0, t, bat, true, true, false);
  CHECK(p.wifi && p.syncing && !p.ap);
  p = pol.tick(NTP_SYNC_TIMEOUT_MS + 1000, t + 21, bat, true, true, false);
  CHECK(!p.wifi && !p.syncing);
  p = pol.tick(3600000, t + 3600, bat, true, true, false);
  CHECK(!p.wifi);
  p = pol.tick(90000000, t + 86400 + 30, bat, true, true, false);
  CHECK(p.wifi && p.syncing);
  pol.ntpSynced(t + 86400 + 35);
  p = pol.tick(90005000, t + 86400 + 36, bat, true, true, true);
  CHECK(!p.wifi);
}

TEST("power: 5-minute Wi-Fi window from the edit screen") {
  Rig r(nyc(2026, 12, 22, 20, 0));
  r.battery();
  r.policy.ntpSynced(r.now());
  r.idle(2000);
  CHECK(!r.plan.wifi);
  r.press(100, 100, LONG_PRESS_MS + 200);
  CHECK(r.app.screen() == Screen::Edit);
  okw::Rect b[okw::kEditButtons];
  okw::editButtonRects(b);
  r.tapAt(b[5].x + 20, b[5].y + 20);
  r.step(r.rest);
  CHECK(r.plan.wifi);
  CHECK(r.pres.shown().editWifiOn);
  r.idle(WIFI_WINDOW_MS + 2000);
  CHECK(!r.plan.wifi);
}

TEST("power: the hotspot never comes up during the daily sync") {
  okw::PowerPolicy pol;
  okw::PowerState bat; bat.pmuOk = true; bat.batteryPresent = true; bat.pct = 70;
  time_t t = nyc(2026, 12, 22, 20, 0);
  bool anyAp = false;
  for (uint32_t ms = 0; ms < 25000; ms += 500) anyAp |= pol.tick(ms, t, bat, true, true, false).ap;
  CHECK(!anyAp);
}

TEST("battery: sleeps most of the night and the light still changes on time") {
  Rig r(nyc(2026, 12, 21, 18, 50));
  r.battery();
  r.policy.ntpSynced(r.now());
  r.idle(2000);
  // run to 7:01 AM, checking the shown scene each minute
  int late = 0;
  okw::Nap nap;
  time_t end = nyc(2026, 12, 22, 7, 1);
  while (r.now() < end) {
    r.step(r.rest);
    if (r.now() % 60 == 1 && r.pres.shown().scene != okw::sceneAt(r.now(), r.s, nap).scene) late++;
  }
  double asleep = 100.0 * r.msAsleep / (r.ms - 1000);
  std::printf("    asleep %.0f%% of the night, %u timer wake-ups\n", asleep, r.timerWakes);
  CHECK(asleep > 75);
  CHECK_EQ(late, 0);
  CHECK(r.pres.shown().scene == Scene::Wake);
}

TEST("battery: a drifting internal clock is pulled back to the RTC, so green is on time") {
  // Example drift: the internal clock runs 2% fast while asleep (the real figure
  // on this board is unknown; /status reports the corrections it makes).
  Rig r(nyc(2026, 12, 21, 18, 50));
  r.battery();
  r.sleepClockError = 0.02;
  r.policy.ntpSynced(r.now());
  r.idle(2000);
  time_t greenAt = 0, end = nyc(2026, 12, 22, 7, 5);
  while (r.trueNow() < end) {
    r.step(r.rest);
    if (!greenAt && r.pres.shown().scene == Scene::Wake) greenAt = r.trueNow();
  }
  long early = (long)(nyc(2026, 12, 22, 7, 0) - greenAt);
  std::printf("    green came %ld s early by the real clock (internal clock %+.0f s off at the end)\n",
              early, r.sysErrMs / 1000.0);
  CHECK(greenAt != 0);
  CHECK(early <= 2 && early >= -2);
}

TEST("battery: pick-up still shows the clock while the board sleeps") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.battery();
  r.noise = 0.012f;
  r.policy.ntpSynced(r.now());
  r.idle(30000);
  CHECK(r.msAsleep > 15000);
  CHECK_EQ(r.app.clockShows, 0u);
  r.pickUpAndLook(3000);
  CHECK_EQ(r.app.clockShows, 1u);
  r.idle(CLOCK_SHOW_MS + 4000);
  CHECK(r.app.screen() == Screen::Scene);
  r.idle(120000);
  CHECK_EQ(r.app.clockShows, 1u);
}

TEST("battery: a tap wakes it and shows the clock, which then times out") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.battery();
  r.policy.ntpSynced(r.now());
  r.idle(10000);
  r.tapAt(180, 100);
  CHECK(r.app.screen() == Screen::Clock);
  CHECK(r.gpioWakes >= 1);
  r.idle(CLOCK_SHOW_MS + 2000);
  CHECK(r.app.screen() == Screen::Scene);
}

TEST("battery: stuck touch pin doesn't show the clock and gets ignored") {
  // The first battery version showed the clock on every touch-pin wake-up.
  // With the pin stuck low, that would put the clock on forever.
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.battery();
  r.policy.ntpSynced(r.now());
  r.idle(2000);
  r.intStuck = true;
  r.idle(10 * 60 * 1000);
  std::printf("    stuck pin for 10 min: %u touch wake-ups, clock shown %u times, asleep %.0f%%\n",
              r.gpioWakes, r.app.clockShows, 100.0 * r.msAsleep / (r.ms - 1000));
  CHECK_EQ(r.app.clockShows, 0u);
  CHECK(r.wakeGuard.muted(r.ms));
}

TEST("battery: unplugging and plugging in switches Wi-Fi without touching the light") {
  Rig r(nyc(2026, 12, 22, 21, 0));
  r.usb();
  r.idle(5000);
  CHECK(r.plan.wifi);
  CHECK_EQ(r.msAsleep, 0u);
  r.battery();
  r.policy.ntpSynced(r.now());
  r.idle(5000);
  CHECK(!r.plan.wifi);
  CHECK(r.msAsleep > 0);
  r.usb();
  r.idle(2000);
  CHECK(r.plan.wifi);
  CHECK(r.pres.shown().scene == Scene::Night);
  CHECK_EQ(r.app.clockShows, 0u);
}

TEST("battery: low-battery icon at night, badge on the clock, nothing in the day") {
  okw::Settings s;
  okw::App app(s);
  app.setTimeValid(true);
  okw::PowerState p; p.pmuOk = true; p.batteryPresent = true; p.pct = 12;
  app.setPower(p);
  okw::Frame night = app.frame(0, nyc(2026, 12, 22, 2, 0));
  CHECK(night.lowBattery);
  okw::Frame day = app.frame(0, nyc(2026, 12, 22, 13, 0));
  CHECK(!day.lowBattery);
  CHECK_EQ(day.brightness, 0);
  p.usb = true; p.charging = true;
  app.setPower(p);
  CHECK(!app.frame(0, nyc(2026, 12, 22, 2, 0)).lowBattery);   // charging: no warning
  char buf[32];
  okw::batterySummary(p, buf, sizeof buf);
  CHECK(std::strcmp(buf, "12% charging") == 0);
}

TEST("battery: no sleep while the clock, edit screen, a fade or a press is active") {
  okw::SleepInputs in;
  in.onBattery = true; in.wifiOn = false;
  CHECK(okw::planSleepMs(in) == SLEEP_SLICE_MS);
  okw::SleepInputs a = in; a.screenIsScene = false; CHECK_EQ(okw::planSleepMs(a), 0u);
  okw::SleepInputs b = in; b.pressing = true; CHECK_EQ(okw::planSleepMs(b), 0u);
  okw::SleepInputs c = in; c.presenterSettled = false; CHECK_EQ(okw::planSleepMs(c), 0u);
  okw::SleepInputs d = in; d.wifiOn = true; CHECK_EQ(okw::planSleepMs(d), 0u);
  okw::SleepInputs e = in; e.onBattery = false; CHECK_EQ(okw::planSleepMs(e), 0u);
  okw::SleepInputs f = in; f.moving = true; CHECK_EQ(okw::planSleepMs(f), 0u);
}

int main(int argc, char **argv) {
  useNewYorkTime();
  return mt::runAll(argc > 1 ? argv[1] : nullptr);
}

// ---- Last night (Dec 21-22): the three problems, on the old code and the new ----
// Old = LegacyMain (main before this PR). New = the Rig running the real core.
// Sensor jitter: the QMI8658's datasheet noise works out to about 0.001 g per
// axis at this rate; 0.012 g stands in for a nightstand with some vibration.
// Neither is measured on Kev's board.

struct FirstMinutes { double clockS = 0, moonS = 0, litDayS = 0; double firstMoonS = -1; };

static FirstMinutes oldFirstMinutes(time_t start, Accel rest, float noise, uint32_t durMs) {
  std::mt19937 rng(11);
  std::normal_distribution<float> n(0, noise > 0 ? noise : 1e-9f);
  LegacyMain m;
  FirstMinutes r;
  for (uint32_t ms = 0; ms < durMs; ms += 10) {
    time_t now = start + ms / 1000;
    m.loop(ms, now, rest.x + n(rng), rest.y + n(rng), rest.z + n(rng), 0);
    if (ms % 50) continue;
    bool clock = m.ui == LegacyMain::CLOCK;
    if (clock) r.clockS += 0.05;
    if (!clock && m.scene(now) == Scene::Night) { r.moonS += 0.05; if (r.firstMoonS < 0) r.firstMoonS = ms / 1000.0; }
    if (m.scene(now) == Scene::Dark && m.brightness(now) > 0) r.litDayS += 0.05;
  }
  return r;
}

static FirstMinutes newFirstMinutes(time_t start, Accel rest, float noise, uint32_t durMs) {
  Rig r(start);   // starts a second after boot, like millis() on the board
  r.noise = noise;
  r.rest = rest;
  FirstMinutes f;
  for (uint32_t t = 0; t < durMs; t += 50) {
    r.step(rest);
    bool clock = r.app.screen() == Screen::Clock;
    if (clock) f.clockS += 0.05;
    if (!clock && r.pres.shown().scene == Scene::Night && !r.panel.dark()) {
      f.moonS += 0.05;
      if (f.firstMoonS < 0) f.firstMoonS = t / 1000.0;
    }
    if (r.pres.shown().scene == Scene::Dark && !r.panel.dark()) f.litDayS += 0.05;
  }
  return f;
}

TEST("last night: powered on at 9 PM standing up, old code showed the clock, not the red moon") {
  const time_t nine = nyc(2026, 12, 21, 21, 0);
  const Accel upright{0, -1, 0}, flat{0, 0, 1};
  const float noises[] = {0.001f, 0.012f};
  for (float nz : noises) {
    FirstMinutes o = oldFirstMinutes(nine, upright, nz, 120000), w = newFirstMinutes(nine, upright, nz, 120000);
    std::printf("    upright, %.3f g jitter, first 2 min: old showed the clock %.0f s | new clock %.0f s, red moon at %.2f s\n",
                nz, o.clockS, w.clockS, w.firstMoonS);
    CHECK(o.clockS >= 5);                       // old: boots into the clock
    CHECK(w.clockS == 0);                       // new: never
    CHECK(w.firstMoonS >= 0 && w.firstMoonS <= 0.1);   // red moon straight away
  }
  // Lying flat (gravity along the axis the old code assumed) the old code was fine at boot.
  FirstMinutes of = oldFirstMinutes(nine, flat, 0.001f, 120000);
  std::printf("    flat on its back, old code: clock %.0f s\n", of.clockS);
  CHECK(of.clockS == 0);
}

TEST("last night: in the day the old screen stayed lit; the new one switches off") {
  const time_t one = nyc(2026, 12, 22, 13, 0);
  const Accel upright{0, -1, 0};
  FirstMinutes o1 = oldFirstMinutes(one, upright, 0.001f, 600000), o2 = oldFirstMinutes(one, upright, 0.012f, 600000);
  FirstMinutes w2 = newFirstMinutes(one, upright, 0.012f, 600000);
  std::printf("    10 min after power-on at 1 PM, standing up: old lit %.0f s (0.001 g), %.0f s (0.012 g) | new lit %.0f s\n",
              o1.litDayS, o2.litDayS, w2.litDayS);
  CHECK(o2.litDayS > 500);    // old: clock never went away with some vibration
  CHECK(w2.litDayS == 0);
}

TEST("last night: a tap on the old code could do nothing visible") {
  // With the clock already stuck on, a tap just re-showed the same clock.
  std::mt19937 rng(3);
  std::normal_distribution<float> n(0, 0.012f);
  LegacyMain m;
  time_t nine = nyc(2026, 12, 21, 21, 0);
  uint32_t ms = 0;
  auto run = [&](uint32_t dur, int fingers) {
    for (uint32_t end = ms + dur; ms < end; ms += 10) m.loop(ms, nine + ms / 1000, n(rng), -1 + n(rng), n(rng), fingers);
  };
  run(60000, 0);
  bool clockBefore = m.ui == LegacyMain::CLOCK;
  run(150, 1); run(30000, 0);
  bool clockAfter30s = m.ui == LegacyMain::CLOCK;
  std::printf("    old code at 9 PM: clock up before the tap: %s, still up 30 s after it: %s\n",
              clockBefore ? "yes" : "no", clockAfter30s ? "yes" : "no");
  CHECK(clockBefore && clockAfter30s);

  Rig r(nine);
  r.noise = 0.012f;
  r.idle(60000);
  CHECK(r.app.screen() == Screen::Scene);
  r.tapAt(184, 224);
  CHECK(r.app.screen() == Screen::Clock);
  r.idle(10000);
  CHECK(r.app.screen() == Screen::Scene);
}

// ---- #3: setup and "Getting the time" screens are amber, never white ----------
static bool allAmber(const SoftCanvas &cv, int *lit) {
  *lit = 0;
  for (auto p : cv.px) {
    if (!p) continue;
    (*lit)++;
    int r = (p >> 11) & 0x1F, g = (p >> 5) & 0x3F, b = p & 0x1F;
    if (b != 0 || r * 2 < g) return false;   // no blue; red at least as strong as green
  }
  return true;
}

TEST("#3: setup and 'Getting the time' screens are amber and still readable in daylight") {
  okw::Settings s;
  for (bool ap : {true, false}) {
    okw::App a(s);
    a.setApOn(ap);   // time not valid yet
    okw::Frame f = a.frame(1000, nyc(2026, 12, 22, 2, 0));
    CHECK(f.scene == Scene::Setup);
    SoftCanvas cv;
    okw::render(f, cv);
    int lit = 0;
    bool amber = allAmber(cv, &lit);
    CHECK_MSG(amber && lit > 100, "%s screen: amber %d, lit pixels %d", ap ? "setup" : "getting-the-time", amber, lit);
    CHECK_MSG(f.brightness == 15, "setup brightness %u", f.brightness);   // visible in daylight, never black
  }
}

// ---- Touch, after the Dec 22 afternoon flash ----------------------------------
TEST("touch: a frustrated parent tapping 25 times in 30 s gets the clock every time") {
  Rig r(nyc(2026, 12, 22, 15, 11));
  r.idle(5000);
  int shown = 0;
  for (int i = 0; i < 25; i++) {
    unsigned before = r.app.clockShows;
    r.tapAt(184, 100);
    if (r.app.clockShows > before) shown++;
    r.idle(900);
  }
  std::printf("    25 taps in ~30 s: clock shown %d times, touch muted: %s\n", shown,
              r.app.muted(okw::Source::Touch, r.ms) ? "yes" : "no");
  CHECK_EQ(shown, 25);
  CHECK(!r.app.muted(okw::Source::Touch, r.ms));
}

TEST("touch: a quick 40 ms tap counts") {
  Rig r(nyc(2026, 12, 22, 15, 11));
  r.idle(5000);
  // one 50 ms tick with the finger down = 5 polls at 10 ms; a 40 ms tap is 4 of them
  okw::TouchTracker t;
  int taps = 0;
  uint32_t ms = 1000;
  for (int i = 0; i < 4; i++, ms += 10) if (t.feed(1, 100, 100, ms) == okw::TouchTracker::Event::Tap) taps++;
  for (int i = 0; i < 30; i++, ms += 10) if (t.feed(0, -1, -1, ms) == okw::TouchTracker::Event::Tap) taps++;
  CHECK_EQ(taps, 1);
}

// ---- Brightness test (Dec 23: the night screen never showed on the board) ----
TEST("brightness test: steps the moon through panel values with the number on screen, then returns") {
  okw::Settings s;
  okw::App a(s);
  a.setTimeValid(true);
  time_t night = nyc(2026, 12, 23, 2, 0);
  a.startBrightnessTest(1000);
  int seen[64] = {}, n = 0;
  for (uint32_t ms = 1000; ms < 1000 + 16 * BRIGHT_TEST_STEP_MS; ms += 500) {
    okw::Frame f = a.frame(ms, night);
    CHECK(f.scene == Scene::Night && f.screen == Screen::Scene);
    CHECK(f.testLevel == f.brightness);
    if (n == 0 || seen[n - 1] != f.testLevel) seen[n++] = f.testLevel;
  }
  CHECK_EQ(n, 16);
  CHECK_EQ(seen[0], 1);
  CHECK_EQ(seen[15], 60);
  SoftCanvas cv;
  okw::render(a.frame(1000, night), cv);   // the number is drawn below the moon
  int lit = 0;
  for (int y = okw::SCREEN_H / 2 + 130; y < okw::SCREEN_H; y++)
    for (int x = 0; x < okw::SCREEN_W; x++) if (cv.get(x, y)) lit++;
  CHECK(lit > 50);
  okw::Frame after = a.frame(1000 + 16 * BRIGHT_TEST_STEP_MS, night);
  CHECK_EQ(after.testLevel, -1);
  CHECK_EQ(after.brightness, okw::nightBrightness(s));
  CHECK(a.previewActive(2000));   // keeps the board awake on battery during the test
}

// ---- Battery: longer sleep once quiet (Dec 28: "battery life still sucks") ----
TEST("battery: a quiet night wakes about once a second, and the light still changes on time") {
  Rig r(nyc(2026, 12, 21, 18, 50));
  r.battery();
  r.policy.ntpSynced(r.now());
  r.idle(2000);
  int late = 0;
  okw::Nap nap;
  time_t end = nyc(2026, 12, 22, 7, 1);
  while (r.now() < end) {
    r.step(r.rest);
    if (r.now() % 60 == 2 && r.pres.shown().scene != okw::sceneAt(r.now(), r.s, nap).scene) late++;
  }
  double hours = (r.ms - 1000) / 3600000.0;
  std::printf("    12 h night: %.0f timer wake-ups (%.2f a second), late scene changes: %d\n", (double)r.timerWakes,
              r.timerWakes / (hours * 3600), late);
  CHECK(r.timerWakes < 50000);   // was ~216,000 with 200 ms slices all night
  CHECK_EQ(late, 0);
  CHECK(r.pres.shown().scene == Scene::Wake);
}

TEST("battery: picked up after a quiet hour, the clock shows within about a second") {
  Rig r(nyc(2026, 12, 22, 2, 0));
  r.battery();
  r.noise = 0.002f;
  r.policy.ntpSynced(r.now());
  r.idle(3600 * 1000);
  CHECK_EQ(r.app.clockShows, 0u);
  // tilt it up and hold it, as a parent would
  Accel to{0, -0.5f, -0.866f};
  uint32_t start = r.ms, shownAt = 0;
  while (r.ms - start < 5000) {
    r.step(to);
    if (!shownAt && r.app.screen() == Screen::Clock) shownAt = r.ms;
  }
  std::printf("    clock showed %u ms after the pick-up\n", shownAt ? shownAt - start : 0);
  CHECK(shownAt != 0);
  CHECK(shownAt - start <= 1300);
}

TEST("battery: the sleep ledger says why the board stayed awake") {
  okw::SleepInputs in;
  in.onBattery = false;
  CHECK(okw::sleepBlocker(in) == okw::Blocker::NotOnBattery);
  in.onBattery = true; in.wifiOn = true;
  CHECK(okw::sleepBlocker(in) == okw::Blocker::Wifi);
  in.wifiOn = false; in.moving = true;
  CHECK(okw::sleepBlocker(in) == okw::Blocker::Moving);
  in.moving = false; in.screenIsScene = false;
  CHECK(okw::sleepBlocker(in) == okw::Blocker::NotScene);
  in.screenIsScene = true;
  CHECK(okw::sleepBlocker(in) == okw::Blocker::None);
  CHECK_EQ(okw::planSleepMs(in), SLEEP_SLICE_MS);
  in.quietMs = SLEEP_LONG_AFTER_MS;
  CHECK_EQ(okw::planSleepMs(in), SLEEP_SLICE_LONG_MS);
  CHECK(std::strcmp(okw::blockerName(okw::Blocker::Wifi), "wifi") == 0);

  Rig r(nyc(2026, 12, 22, 13, 0));   // plugged in: the whole time is "usb"
  r.idle(10000);
  CHECK(r.ledger.awakeMs[(int)okw::Blocker::NotOnBattery] >= 9000);
}

// ---- Dec 28: battery drained overnight. "write-flash 0x0" of the factory image
// erased the saved settings (Wi-Fi, wake times, night level), the RTC kept the
// time, so the light looked normal, but with no Wi-Fi saved the old policy kept
// the radio and setup hotspot on all night, so the board never slept. ----

struct NightStats { double asleepPct; double wifiMin; bool apEarly; int late; uint32_t wifiOffAtMs; };

static NightStats runNight(Rig &r, time_t end, bool checkScenes = true) {
  NightStats st{0, 0, false, 0, 0};
  okw::Nap nap;
  uint32_t start = r.ms, prev = r.ms, wifiMs = 0;
  bool wasWifi = true;
  while (r.now() < end) {
    r.step(r.rest);
    uint32_t dt = r.ms - prev;
    prev = r.ms;
    if (r.plan.wifi) wifiMs += dt;
    if (r.plan.ap && r.ms - start < 60000) st.apEarly = true;
    if (wasWifi && !r.plan.wifi && !st.wifiOffAtMs) st.wifiOffAtMs = r.ms - start;
    wasWifi = r.plan.wifi;
    if (checkScenes && r.now() % 60 == 2 && r.pres.shown().scene != okw::sceneAt(r.now(), r.s, nap).scene) st.late++;
  }
  st.asleepPct = 100.0 * r.ledger.asleepMs / (double)(r.ms - start);
  st.wifiMin = wifiMs / 60000.0;
  return st;
}

TEST("Dec 28: no Wi-Fi saved (settings wiped by a flash), time from the RTC: radio off after 10 min, sleeps all night") {
  Rig r(nyc(2026, 12, 28, 19, 0));
  r.battery();
  r.hasSsid = false;
  r.connected = false;
  NightStats st = runNight(r, nyc(2026, 12, 29, 7, 1));
  std::printf("    asleep %.1f%%, radio on %.1f min, hotspot up at start: %s, late scene changes %d\n", st.asleepPct,
              st.wifiMin, st.apEarly ? "yes" : "no", st.late);
  CHECK(st.apEarly);                 // setup still reachable right after power-up
  CHECK(st.wifiMin <= 10.5);         // was all 12 hours
  CHECK(st.asleepPct > 95.0);        // was 0%
  CHECK_EQ(st.late, 0);
  CHECK(r.pres.shown().scene == Scene::Wake);
}

TEST("Dec 28: no Wi-Fi saved and no valid time: setup screen, radio off after 10 min, a tap brings the hotspot back") {
  Rig r(nyc(2026, 12, 28, 19, 0));
  r.battery();
  r.hasSsid = false;
  r.connected = false;
  r.timeValid = false;
  r.app.setTimeValid(false);
  NightStats st = runNight(r, nyc(2026, 12, 28, 23, 0), false);
  std::printf("    4 h: asleep %.1f%%, radio on %.1f min, hotspot up at start: %s\n", st.asleepPct, st.wifiMin,
              st.apEarly ? "yes" : "no");
  CHECK(st.apEarly);
  CHECK(st.wifiMin <= 10.5);
  CHECK(st.asleepPct > 95.0);
  okw::Frame f = r.app.frame(r.ms, r.now());
  CHECK(f.scene == Scene::Setup);
  CHECK(!f.radioOn);                 // screen says "Tap for Wi-Fi setup"
  CHECK(!r.plan.wifi);
  r.tapAt(184, 224);
  r.idle(500);
  CHECK(r.plan.wifi);
  CHECK(r.plan.ap);                  // OkToWake-Setup is back for 5 minutes
  r.idle(6 * 60000);
  CHECK(!r.plan.wifi);
}

TEST("Dec 28: Wi-Fi saved but no valid time on battery: one 20 s try an hour, not the radio all night") {
  Rig r(nyc(2026, 12, 28, 19, 0));
  r.battery();
  r.connected = false;               // e.g. the router is out of range
  r.timeValid = false;
  r.app.setTimeValid(false);
  NightStats st = runNight(r, nyc(2026, 12, 29, 7, 0), false);
  std::printf("    12 h: asleep %.1f%%, radio on %.1f min\n", st.asleepPct, st.wifiMin);
  CHECK(st.wifiMin <= 10.5 + 12 * 0.4);
  CHECK(st.wifiMin >= 10.0 + 10 * 0.3);   // it does keep trying
  CHECK(st.asleepPct > 90.0);
}

TEST("Dec 28: unplugging opens a fresh 10-minute setup window when no Wi-Fi is saved") {
  Rig r(nyc(2026, 12, 28, 12, 0));
  r.usb();
  r.hasSsid = false;
  r.connected = false;
  r.idle(30 * 60000);
  CHECK(r.plan.wifi);                // plugged in: always on
  r.battery();
  r.idle(9 * 60000);
  CHECK(r.plan.wifi);
  CHECK(r.plan.ap);
  r.idle(2 * 60000);
  CHECK(!r.plan.wifi);
}

TEST("Dec 28: no Wi-Fi saved shows on the clock screen") {
  Rig r(nyc(2026, 12, 28, 21, 0));
  r.battery();
  r.hasSsid = false;
  r.connected = false;
  r.idle(2000);
  r.tapAt(184, 224);
  okw::Frame f = r.app.frame(r.ms, r.now());
  CHECK(f.screen == Screen::Clock);
  CHECK(f.noWifiSaved);
  r.hasSsid = true;
  r.idle(100);
  CHECK(!r.app.frame(r.ms, r.now()).noWifiSaved);
}

TEST("Dec 28: a touch chip stuck reporting a finger no longer keeps the board awake all night") {
  Rig r(nyc(2026, 12, 28, 21, 0));
  r.battery();
  r.policy.ntpSynced(r.now());
  r.idle(2000);
  uint32_t start = r.ms, asleep0 = r.ledger.asleepMs;
  while (r.ms - start < 3600u * 1000u) r.step(r.rest, 1, 184, 224);   // the chip says "finger down" for an hour
  double pct = 100.0 * (r.ledger.asleepMs - asleep0) / (double)(r.ms - start);
  std::printf("    1 h with the touch reading stuck: asleep %.1f%%, touch pin wakes %u\n", pct, r.gpioWakes);
  CHECK(pct > 80.0);
  CHECK(r.app.screen() == Screen::Scene);
}

TEST("Dec 28: a noisy motion sensor (0.012 g) doesn't hold the board awake") {
  Rig r(nyc(2026, 12, 28, 21, 0));
  r.battery();
  r.noise = 0.012f;
  r.policy.ntpSynced(r.now());
  NightStats st = runNight(r, nyc(2026, 12, 29, 1, 0));
  std::printf("    4 h at 0.012 g jitter: asleep %.1f%%, awake for motion %.0f s, clock shows %u\n", st.asleepPct,
              r.ledger.awakeMs[(int)okw::Blocker::Moving] / 1000.0, r.app.clockShows);
  CHECK(st.asleepPct > 90.0);
  CHECK_EQ(r.app.clockShows, 0u);
}

TEST("night brightness: the setting takes the number from the brightness test") {
  okw::Settings s;
  CHECK_EQ((int)okw::nightBrightness(s), 3);   // default level 3 = panel value 3
  s.nightBri = 12;
  s.sanitize();
  CHECK_EQ((int)okw::nightBrightness(s), 12);
  s.nightBri = 500;
  s.sanitize();
  CHECK_EQ((int)okw::nightBrightness(s), 60);
}
