#include "okw_render.h"
#include "okw_config.h"
#include "okw_power.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace okw {

static const uint8_t MOON[3] = {255, 70, 0};    // red-amber
static const uint8_t SUNUP[3] = {255, 190, 0}; // yellow
static const uint8_t GO[3] = {0, 220, 80};      // green
static const uint16_t BLACK = 0;

static uint16_t col(const uint8_t c[3], float k = 1.0f) {
  return rgb565((uint8_t)(c[0] * k), (uint8_t)(c[1] * k), (uint8_t)(c[2] * k));
}

static void textCentered(Canvas &cv, const char *s, int cx, int y, int size, uint16_t c) {
  int w = (int)strlen(s) * 6 * size;
  cv.drawText(cx - w / 2, y, size, c, s);
}

// Ring segment from 12 o'clock, clockwise, as small quads.
static void ringSweep(Canvas &cv, int cx, int cy, int r1, int r2, float degrees, uint16_t c) {
  const float step = 2.0f;
  for (float a = 0; a < degrees; a += step) {
    float b = a + step + 0.5f;
    if (b > degrees) b = degrees;
    float ra = (a - 90.0f) * 0.0174533f, rb = (b - 90.0f) * 0.0174533f;
    int x1 = cx + (int)lroundf(r1 * cosf(ra)), y1 = cy + (int)lroundf(r1 * sinf(ra));
    int x2 = cx + (int)lroundf(r1 * cosf(rb)), y2 = cy + (int)lroundf(r1 * sinf(rb));
    int x3 = cx + (int)lroundf(r2 * cosf(rb)), y3 = cy + (int)lroundf(r2 * sinf(rb));
    int x4 = cx + (int)lroundf(r2 * cosf(ra)), y4 = cy + (int)lroundf(r2 * sinf(ra));
    cv.fillTriangle(x1, y1, x2, y2, x3, y3, c);
    cv.fillTriangle(x1, y1, x3, y3, x4, y4, c);
  }
}

static void drawRing(Canvas &cv, int cx, int cy, int permille, const uint8_t c[3]) {
  if (permille < 0) return;
  const int r1 = 160, r2 = 148;
  ringSweep(cv, cx, cy, r1, r2, 360.0f, col(c, 0.10f));
  if (permille > 3) ringSweep(cv, cx, cy, r1, r2, 360.0f * permille / 1000.0f, col(c));
}

static void drawMoon(Canvas &cv, int cx, int cy) {
  const int R = 92;
  cv.fillCircle(cx, cy, R, col(MOON));
  cv.fillCircle(cx + 42, cy - 30, R - 8, BLACK);
  const int st[4][2] = {{-118, -60}, {112, 45}, {-55, 118}, {60, -120}};
  for (auto &p : st) cv.fillCircle(cx + p[0], cy + p[1], 3, col(MOON, 0.5f));
}

static void drawRisingSun(Canvas &cv, int cx, int cy) {
  const int R = 88, horizon = cy + 40;
  cv.fillCircle(cx, horizon, R, col(SUNUP));
  cv.fillRect(0, horizon + 1, SCREEN_W, R + 2, BLACK);
  cv.fillRect(cx - 130, horizon + 6, 260, 5, col(SUNUP, 0.4f));
}

static void drawSun(Canvas &cv, int cx, int cy) {
  const int R = 92;
  for (int i = 3; i >= 1; i--) cv.fillCircle(cx, cy, R + i * 9, col(GO, 0.08f * (4 - i)));
  cv.fillCircle(cx, cy, R, col(GO));
  for (int i = 0; i < 12; i++) {
    float a = i * 3.14159265f / 6.0f;
    cv.fillCircle(cx + (int)(135 * cosf(a)), cy + (int)(135 * sinf(a)), 7, col(GO));
  }
}

// Seven-segment digits
static const uint8_t SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
static const int DW = 58, DH = 108, DT = 13;

static void drawDigit(Canvas &cv, int x, int y, int n, uint16_t c) {
  uint8_t s = SEG[n];
  int h2 = DH / 2;
  if (s & 0x01) cv.fillRoundRect(x + 4, y, DW - 8, DT, DT / 2, c);
  if (s & 0x02) cv.fillRoundRect(x + DW - DT, y + 4, DT, h2 - 6, DT / 2, c);
  if (s & 0x04) cv.fillRoundRect(x + DW - DT, y + h2 + 2, DT, h2 - 6, DT / 2, c);
  if (s & 0x08) cv.fillRoundRect(x + 4, y + DH - DT, DW - 8, DT, DT / 2, c);
  if (s & 0x10) cv.fillRoundRect(x, y + h2 + 2, DT, h2 - 6, DT / 2, c);
  if (s & 0x20) cv.fillRoundRect(x, y + 4, DT, h2 - 6, DT / 2, c);
  if (s & 0x40) cv.fillRoundRect(x + 4, y + h2 - DT / 2, DW - 8, DT, DT / 2, c);
}

static void drawClock(Canvas &cv, int cx, int cy, int minutes, uint16_t c) {
  int h = (minutes / 60) % 12;
  if (h == 0) h = 12;
  int m = minutes % 60;
  const int gap = 14, colon = 22;
  int nd = h >= 10 ? 4 : 3;
  int total = nd * DW + (nd - 1) * gap + colon;
  int x = cx - total / 2, y = cy - DH / 2;
  if (h >= 10) { drawDigit(cv, x, y, h / 10, c); x += DW + gap; }
  drawDigit(cv, x, y, h % 10, c);
  x += DW + gap / 2;
  cv.fillCircle(x + colon / 2, y + DH / 3, 6, c);
  cv.fillCircle(x + colon / 2, y + 2 * DH / 3, 6, c);
  x += colon + gap / 2;
  drawDigit(cv, x, y, m / 10, c);
  x += DW + gap;
  drawDigit(cv, x, y, m % 10, c);
}

void render(const Frame &f, Canvas &cv) {
  const int cx = SCREEN_W / 2 + f.dx, cy = SCREEN_H / 2 + f.dy;
  char buf[48], t[16];
  cv.fillScreen(BLACK);

  if (f.screen == Screen::Edit) {
    uint16_t c = rgb565(220, 220, 220), c2 = rgb565(130, 130, 130);
    textCentered(cv, "Wake time", SCREEN_W / 2, 24, 3, c);
    const char *rows[2] = {"Mon - Fri", "Sat - Sun"};
    int vals[2] = {f.editWd, f.editWe};
    Rect r[kEditButtons];
    editButtonRects(r);
    for (int i = 0; i < 2; i++) {
      int y = 84 + i * 124;
      cv.drawText(20, y, 2, c2, rows[i]);
      formatHHMM(vals[i], true, t, sizeof t);
      cv.drawText(20, y + 34, 4, c, t);
      const Rect &mi = r[i * 2], &pl = r[i * 2 + 1];
      cv.drawRoundRect(mi.x, mi.y, mi.w, mi.h, 14, c2);
      cv.drawRoundRect(pl.x, pl.y, pl.w, pl.h, 14, c2);
      textCentered(cv, "-", mi.x + mi.w / 2, mi.y + 22, 4, c);
      textCentered(cv, "+", pl.x + pl.w / 2, pl.y + 22, 4, c);
    }
    cv.drawRoundRect(r[4].x, r[4].y, r[4].w, r[4].h, 14, c2);
    textCentered(cv, "Done", r[4].x + r[4].w / 2, r[4].y + 20, 3, c);
    cv.drawRoundRect(r[5].x, r[5].y, r[5].w, r[5].h, 14, f.editWifiOn ? rgb565(0, 200, 90) : c2);
    textCentered(cv, f.editWifiOn ? "Wi-Fi ON" : "Wi-Fi 5m", r[5].x + r[5].w / 2, r[5].y + 22, 2, c);
    return;
  }

  if (f.screen == Screen::Clock) {
    uint16_t c, c2;
    if (f.scene == Scene::Night || f.scene == Scene::Almost) { c = col(MOON); c2 = col(MOON, 0.6f); }
    else if (f.scene == Scene::Wake) { c = col(GO); c2 = col(GO, 0.6f); }
    else { c = rgb565(230, 230, 230); c2 = rgb565(140, 140, 140); }
    if (f.batteryFlags & 1) {   // battery badge
      PowerState p;
      p.pmuOk = true; p.usb = f.batteryFlags & 2; p.batteryPresent = f.batteryFlags & 4;
      p.charging = f.batteryFlags & 8; p.pct = f.batteryPct;
      batterySummary(p, buf, sizeof buf);
      textCentered(cv, buf, cx, 18 + f.dy / 2, 2, f.lowBattery ? rgb565(255, 60, 0) : c2);
    }
    if (f.noWifiSaved)   // after a flash that wiped settings this is the only hint
      textCentered(cv, f.apOn ? "no Wi-Fi: join OkToWake-Setup" : "no Wi-Fi saved", cx, 48 + f.dy / 2, 2,
                   rgb565(255, 140, 0));
    drawClock(cv, cx, cy - 60, f.clockMin < 0 ? 0 : f.clockMin, c);
    formatHHMM(f.greenMin, true, t, sizeof t);
    snprintf(buf, sizeof buf, "%s %s", f.napLine ? "nap ends" : "green at", t);
    textCentered(cv, buf, cx, cy + 30, 3, c2);
    if (f.napButtons) {
      Rect r[3]; int mins[3];
      napButtonRects(f, r, mins);
      const char *labels[3] = {"1h", "1.5h", "2h"};
      textCentered(cv, "start a nap", cx, cy + 90, 2, c2);
      for (int i = 0; i < 3; i++) {
        cv.drawRoundRect(r[i].x, r[i].y, r[i].w, r[i].h, 14, c2);
        textCentered(cv, labels[i], r[i].x + r[i].w / 2, r[i].y + 22, 3, c);
      }
    }
    return;
  }

  switch (f.scene) {
    case Scene::Night:  drawRing(cv, cx, cy, f.ringPermille, MOON); drawMoon(cv, cx, cy); break;
    case Scene::Almost: drawRisingSun(cv, cx, cy); drawRing(cv, cx, cy, f.ringPermille, SUNUP); break;
    case Scene::Wake:   drawSun(cv, cx, cy); break;
    case Scene::Setup: {
      // Amber, never white: this can show at night after a long power cut.
      uint16_t c = rgb565(170, 90, 0), w = rgb565(255, 140, 0);
      if (f.apOn) {
        textCentered(cv, "Set me up", cx, cy - 110, 3, c);
        textCentered(cv, "Join Wi-Fi:", cx, cy - 50, 2, c);
        textCentered(cv, SETUP_AP_NAME, cx, cy - 20, 2, w);
        snprintf(buf, sizeof buf, "password %s", SETUP_AP_PASS);
        textCentered(cv, buf, cx, cy + 10, 2, c);
        textCentered(cv, "then open", cx, cy + 50, 2, c);
        textCentered(cv, "192.168.4.1", cx, cy + 80, 2, w);
      } else if (f.radioOn) {
        textCentered(cv, "Getting the time...", cx, cy - 8, 2, c);
      } else {   // radio off on battery to save power
        textCentered(cv, "Set me up", cx, cy - 50, 3, c);
        textCentered(cv, "Tap for Wi-Fi setup", cx, cy + 10, 2, w);
        textCentered(cv, "or plug in", cx, cy + 40, 2, c);
      }
      break;
    }
    default: break;   // dark: nothing
  }
  if (f.testLevel >= 0) {   // brightness test: the panel value now on screen
    snprintf(buf, sizeof buf, "%d", f.testLevel);
    textCentered(cv, buf, cx, cy + 140, 5, rgb565(255, 70, 0));
  }
  if (f.lowBattery && f.scene != Scene::Dark) {   // low-battery icon, top right
    const int x = SCREEN_W - 48 + f.dx / 2, y = 16 + f.dy / 2;
    const uint16_t c = rgb565(255, 60, 0);
    cv.drawRoundRect(x, y, 30, 16, 3, c);
    cv.fillRect(x + 30, y + 4, 3, 8, c);
    int w = f.batteryPct > 0 ? (f.batteryPct * 24) / 100 : 2;
    if (w < 2) w = 2;
    if (w > 24) w = 24;
    cv.fillRect(x + 3, y + 3, w, 10, c);
  }
}

void Presenter::tick(const Frame &f, uint32_t ms) {
  if (first_ || f != shown_) {
    first_ = false;
    shown_ = f;
    target_ = f.brightness;
    // When going dark, keep the old picture on screen while it fades out.
    if (f.brightness > 0) {
      render(f, cv_);
      ops_.flush();
      redraws++;
      panelCommands++;
      dark_ = false;
    }
  }
  // Ease brightness by one step per 12 ms of real time, however often tick() runs.
  uint32_t steps = (uint32_t)(ms - lastFade_) / 12;
  if (steps == 0) return;
  lastFade_ += steps * 12;
  if (cur_ != target_) {
    int diff = (int)target_ - (int)cur_;
    int move = (int)(steps < 255 ? steps : 255);
    if (diff > 0) cur_ = (uint8_t)(cur_ + (diff < move ? diff : move));
    else cur_ = (uint8_t)(cur_ - (-diff < move ? -diff : move));
    ops_.setBrightness(cur_);
    panelCommands++;
  }
  if (cur_ == 0 && target_ == 0 && !dark_) {
    cv_.fillScreen(0);
    ops_.flush();
    panelCommands++;
    dark_ = true;
  }
}

}  // namespace okw
