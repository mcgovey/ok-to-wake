// Renders the firmware's real screens to PNGs so you can look before flashing.
//   make -C test/host frames      -> test/host/out/*.png and timeline.csv
#include <cstdio>
#include <string>
#include <sys/stat.h>
#include "rig.h"
#include "legacy_main.h"

using okw::Scene;
using okw::Screen;

static std::string outDir = "out";

static void savePng(const std::vector<uint16_t> &px, const std::string &name) {
  std::vector<uint8_t> rgb;
  png::toRGB(px, rgb);
  png::write(outDir + "/" + name, okw::SCREEN_W, okw::SCREEN_H, rgb);
}

// A contact sheet: frames shrunk to half size with a caption under each.
struct Sheet {
  int cols, rows, cw = okw::SCREEN_W / 2 + 12, ch = okw::SCREEN_H / 2 + 40;
  int W, H;
  std::vector<uint8_t> rgb;
  Sheet(int c, int r) : cols(c), rows(r), W(c * (okw::SCREEN_W / 2 + 12) + 12), H(r * (okw::SCREEN_H / 2 + 40) + 12),
                        rgb((size_t)W * H * 3, 40) {}
  void put(int i, const std::vector<uint16_t> &px, const std::string &cap) {
    int ox = 12 + (i % cols) * cw, oy = 12 + (i / cols) * ch;
    std::vector<uint8_t> full;
    png::toRGB(px, full);
    for (int y = 0; y < okw::SCREEN_H / 2; y++)
      for (int x = 0; x < okw::SCREEN_W / 2; x++)
        for (int k = 0; k < 3; k++) {
          int sum = 0;
          for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++)
            sum += full[((y * 2 + dy) * okw::SCREEN_W + x * 2 + dx) * 3 + k];
          rgb[((oy + y) * W + ox + x) * 3 + k] = (uint8_t)(sum / 4);
        }
    SoftCanvas tmp;
    tmp.fillScreen(0);
    tmp.drawText(0, 0, 1, 0xFFFF, cap.c_str());
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < (int)cap.size() * 6 && x < cw - 12; x++)
        if (tmp.get(x, y))
          for (int k = 0; k < 3; k++) rgb[((oy + okw::SCREEN_H / 2 + 10 + y) * W + ox + x) * 3 + k] = 230;
  }
  void save(const std::string &name) { png::write(outDir + "/" + name, W, H, rgb); }
};

static std::vector<uint16_t> draw(const okw::Frame &f) {
  SoftCanvas cv;
  okw::render(f, cv);
  return cv.px;
}

static okw::Frame frameAt(okw::App &app, uint32_t ms, time_t t) { app.update(ms, t); return app.frame(ms, t); }

// What a person in the room sees: black if the panel is off or at zero brightness.
static std::vector<uint16_t> visible(const Rig &r) {
  if (!r.panel.power || r.panel.brightness == 0) return std::vector<uint16_t>(okw::SCREEN_W * okw::SCREEN_H, 0);
  return r.panel.visible;
}

int main(int argc, char **argv) {
  if (argc > 1) outDir = argv[1];
  mkdir(outDir.c_str(), 0755);
  useNewYorkTime();

  // 1. Every screen, one PNG each, plus a sheet
  {
    okw::Settings s;
    Sheet sheet(4, 3);
    int i = 0;
    auto add = [&](const okw::Frame &f, const std::string &file, const std::string &cap) {
      auto px = draw(f);
      savePng(px, file);
      sheet.put(i++, px, cap);
    };
    okw::App app(s); app.setTimeValid(true);
    add(frameAt(app, 0, nyc(2026, 12, 22, 23, 0)), "night.png", "11:00 PM moon");
    add(frameAt(app, 0, nyc(2026, 12, 22, 6, 20)), "night-ring.png", "6:20 AM ring 2/3 left");
    add(frameAt(app, 0, nyc(2026, 12, 22, 6, 50)), "almost.png", "6:50 AM yellow");
    add(frameAt(app, 0, nyc(2026, 12, 22, 7, 5)), "wake.png", "7:05 AM green");
    add(frameAt(app, 0, nyc(2026, 12, 22, 13, 0)), "day.png", "1:00 PM dark");
    okw::App a1(s); a1.setTimeValid(true);
    a1.tap(10, 10, 1000, nyc(2026, 12, 22, 3, 0));
    add(frameAt(a1, 1000, nyc(2026, 12, 22, 3, 0)), "clock-night.png", "3:00 AM picked up");
    okw::App a2(s); a2.setTimeValid(true);
    a2.tap(10, 10, 1000, nyc(2026, 12, 22, 13, 0));
    add(frameAt(a2, 1000, nyc(2026, 12, 22, 13, 0)), "clock-day.png", "1:00 PM picked up");
    okw::App a3(s); a3.setTimeValid(true);
    a3.longPress(1000, nyc(2026, 12, 22, 20, 0));
    add(frameAt(a3, 1000, nyc(2026, 12, 22, 20, 0)), "edit.png", "long press: wake times");
    okw::App a4(s); a4.setTimeValid(true);
    a4.startNap(90, nyc(2026, 12, 22, 13, 0));
    add(frameAt(a4, 1000, nyc(2026, 12, 22, 13, 45)), "nap.png", "nap, half done");
    okw::App a5(s); a5.setApOn(true);
    add(frameAt(a5, 0, 0), "setup.png", "first boot: setup");
    okw::App a6(s);
    add(frameAt(a6, 0, 0), "no-time.png", "no time yet");
    sheet.save("screens.png");

    // Battery screens
    Sheet bsheet(4, 1);
    int bi = 0;
    auto addB = [&](const okw::Frame &f, const std::string &file, const std::string &cap) {
      auto px = draw(f);
      savePng(px, file);
      bsheet.put(bi++, px, cap);
    };
    okw::PowerState low; low.pmuOk = true; low.batteryPresent = true; low.pct = 12;
    okw::PowerState chg; chg.pmuOk = true; chg.batteryPresent = true; chg.usb = true; chg.charging = true; chg.pct = 64;
    okw::App b1(s); b1.setTimeValid(true); b1.setPower(low);
    addB(frameAt(b1, 0, nyc(2026, 12, 22, 23, 0)), "night-low-battery.png", "11 PM, battery 12%");
    okw::App b2(s); b2.setTimeValid(true); b2.setPower(low);
    b2.tap(10, 10, 1000, nyc(2026, 12, 22, 3, 0));
    addB(frameAt(b2, 1000, nyc(2026, 12, 22, 3, 0)), "clock-low-battery.png", "3 AM picked up, 12%");
    okw::App b3(s); b3.setTimeValid(true); b3.setPower(chg);
    b3.tap(10, 10, 1000, nyc(2026, 12, 22, 13, 0));
    addB(frameAt(b3, 1000, nyc(2026, 12, 22, 13, 0)), "clock-charging.png", "1 PM picked up, charging");
    okw::App b4(s); b4.setTimeValid(true); b4.setPower(low); b4.setWifiOn(true);
    b4.longPress(1000, nyc(2026, 12, 22, 20, 0));
    addB(frameAt(b4, 1000, nyc(2026, 12, 22, 20, 0)), "edit-wifi-on.png", "edit, Wi-Fi window on");
    bsheet.save("battery-screens.png");

    // Dec 28: no Wi-Fi saved, on battery
    Sheet wsheet(3, 1);
    int wi = 0;
    auto addW = [&](const okw::Frame &f, const std::string &file, const std::string &cap) {
      auto px = draw(f);
      savePng(px, file);
      wsheet.put(wi++, px, cap);
    };
    okw::App w1(s); w1.setTimeValid(true); w1.setPower(low); w1.setHasSsid(false); w1.setWifiOn(false);
    w1.tap(10, 10, 1000, nyc(2026, 12, 22, 3, 0));
    addW(frameAt(w1, 1000, nyc(2026, 12, 22, 3, 0)), "clock-no-wifi.png", "3 AM picked up, no Wi-Fi saved");
    okw::App w2(s); w2.setTimeValid(true); w2.setHasSsid(false); w2.setApOn(true);
    w2.tap(10, 10, 1000, nyc(2026, 12, 22, 13, 0));
    addW(frameAt(w2, 1000, nyc(2026, 12, 22, 13, 0)), "clock-no-wifi-hotspot.png", "1 PM, setup hotspot on");
    okw::App w3(s); w3.setHasSsid(false); w3.setWifiOn(false);
    addW(frameAt(w3, 0, 0), "setup-radio-off.png", "no time, radio off on battery");
    wsheet.save("wifi-screens.png");

    // First minutes after power-on at 9 PM, board standing up, 0.012 g jitter:
    // the old firmware (main before this PR) vs this one, and this one with no time yet.
    {
      const time_t nine = nyc(2026, 12, 21, 21, 0);
      const uint32_t at[6] = {500, 2000, 5000, 10000, 30000, 60000};
      Sheet fm(6, 3);
      std::mt19937 rng(11);
      std::normal_distribution<float> n(0, 0.012f);
      LegacyMain m;
      int k = 0;
      for (uint32_t ms = 0; ms <= 60000 && k < 6; ms += 10) {
        m.loop(ms, nine + ms / 1000, n(rng), -1 + n(rng), n(rng), 0);
        if (ms != at[k]) continue;
        okw::Frame f;
        f.scene = Scene::Night;
        f.ringPermille = -1;
        if (m.ui == LegacyMain::CLOCK) { f.screen = Screen::Clock; f.clockMin = 21 * 60; f.greenMin = 7 * 60; }
        f.brightness = m.brightness(nine + ms / 1000);
        char cap[48];
        snprintf(cap, sizeof cap, "old %.1fs: %s", ms / 1000.0, m.ui == LegacyMain::CLOCK ? "clock" : "moon");
        fm.put(k, draw(f), cap);
        k++;
      }
      Rig r(nine);
      r.noise = 0.012f;
      k = 0;
      for (uint32_t t = 0; t <= 60000 && k < 6; t += 50) {
        r.step(r.rest);
        if (t + 50 < at[k]) continue;
        char cap[48];
        snprintf(cap, sizeof cap, "new %.1fs: %s", at[k] / 1000.0, r.app.screen() == Screen::Clock ? "clock" : "moon");
        fm.put(6 + k, visible(r), cap);
        k++;
      }
      okw::App nt(s);
      for (int i = 0; i < 6; i++) {
        nt.setApOn(i >= 4);
        okw::Frame f = frameAt(nt, at[i], nine);
        char cap[48];
        snprintf(cap, sizeof cap, "no time: %s", i >= 4 ? "hotspot on" : "waiting");
        fm.put(12 + i, draw(f), cap);
      }
      fm.save("first-minutes-at-night.png");
    }
  }

  // 2. A whole night, every 30 minutes, as the panel shows it
  {
    Rig r(nyc(2026, 12, 21, 18, 0));
    Sheet sheet(6, 5);
    FILE *csv = fopen((outDir + "/timeline.csv").c_str(), "w");
    fprintf(csv, "local_time,scene,screen,brightness,panel_power,ring_permille,dx,dy\n");
    int i = 0;
    for (int m = 0; m <= 15 * 60; m++) {
      r.t0 += 60 - 2;   // the 40 ticks below add 2 s
      for (int k = 0; k < 40; k++) r.step(r.rest);
      time_t t = r.now();
      struct tm lt; localtime_r(&t, &lt);
      char hh[16]; strftime(hh, sizeof hh, "%H:%M", &lt);
      const okw::Frame &f = r.pres.shown();
      fprintf(csv, "%s,%s,%d,%u,%d,%d,%d,%d\n", hh, okw::sceneName(f.scene), (int)f.screen, r.panel.brightness,
              r.panel.power ? 1 : 0, f.ringPermille, f.dx, f.dy);
      if (m % 30 == 0 && i < 30) {
        char cap[48];
        snprintf(cap, sizeof cap, "%s bri %u%s", hh, r.panel.brightness, r.panel.power ? "" : " off");
        sheet.put(i++, visible(r), cap);
      }
    }
    fclose(csv);
    sheet.save("night-every-30min.png");
  }

  // 3. Picking it up at 2 AM, then putting it back
  {
    Rig r(nyc(2026, 12, 22, 2, 0));
    r.noise = 0.012f;
    r.idle(10000);
    Sheet sheet(6, 1);
    int i = 0;
    auto snap = [&](const char *what) {
      char cap[48];
      snprintf(cap, sizeof cap, "%s bri %u", what, r.panel.brightness);
      sheet.put(i++, visible(r), cap);
    };
    snap("before");
    r.pickUpAndLook(3000); snap("in hand");
    r.idle(4000);  snap("down +4s");
    r.idle(5000);  snap("down +9s");
    r.idle(10000); snap("down +19s");
    r.idle(60000); snap("down +79s");
    sheet.save("pickup-2am.png");
  }

  // 4. Same at 1 PM: the screen must go fully dark again
  {
    Rig r(nyc(2026, 12, 22, 13, 0));
    r.noise = 0.012f;
    r.idle(10000);
    Sheet sheet(5, 1);
    int i = 0;
    auto snap = [&](const char *what) {
      char cap[48];
      snprintf(cap, sizeof cap, "%s %s", what, r.panel.dark() ? "DARK" : "lit");
      sheet.put(i++, visible(r), cap);
    };
    snap("before");
    r.pickUpAndLook(3000); snap("in hand");
    r.idle(4000);  snap("down +4s");
    r.idle(6000);  snap("down +10s");
    r.idle(60000); snap("down +70s");
    sheet.save("pickup-1pm.png");
  }

  printf("wrote PNGs and timeline.csv to %s/\n", outDir.c_str());
  return 0;
}
