// Ok-to-wake night light for the Waveshare ESP32-S3-Touch-AMOLED-1.8
//
//   red-amber moon  = stay in bed
//   yellow sun rise = almost time
//   green sun       = ok to get up (stays on a while, then the screen goes dark)
//
// Pick it up (or tap it) to see the time. Long-press 3 s to change wake times.
// During the day, pick it up or tap it to start a nap.
// Settings page: http://oktowake.local   (first-time setup: join "OkToWake-Setup")
//
// Pins and chips come from Waveshare's own examples
// (github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8). Both board versions
// are supported: original SH8601 + FT3168, and V2 CO5300 + CST820.

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>
#include <math.h>
#include "esp_sntp.h"
#include "esp_sleep.h"
#include "driver/gpio.h"

#include "Arduino_GFX_Library.h"
#include "Arduino_DriveBus_Library.h"
#include "SensorPCF85063.hpp"
#include "SensorQMI8658.hpp"

#include "config.h"
#include "web_page.h"
#include "types.h"
#include "pmu.h"

// 0 = detect automatically from the touch chip, 1 = original board, 2 = V2 board
#ifndef BOARD_VERSION
#define BOARD_VERSION 0
#endif

// ---- Pins (Waveshare pin_config.h) ----------------------------------------
#define LCD_SDIO0 4
#define LCD_SDIO1 5
#define LCD_SDIO2 6
#define LCD_SDIO3 7
#define LCD_SCLK  11
#define LCD_CS    12
#define LCD_W     368
#define LCD_H     448
#define IIC_SDA   15
#define IIC_SCL   14
#define TP_INT    21

#define TCA9554_ADDR  0x20
#define FT3168_ADDR   0x38
#define CST820_ADDR   0x15
#define QMI_ADDR      0x6B

// ---- Settings ---------------------------------------------------------------
struct Settings {
  int wakeWd, wakeWe, bed, almost, green, ring, nap, nightLvl, wakeLvl;
  String ssid, pass, tz;
} S;

Preferences prefs;

void loadSettings() {
  prefs.begin("oktowake", true);
  S.wakeWd   = prefs.getInt("wakeWd", DEFAULT_WAKE_WEEKDAY);
  S.wakeWe   = prefs.getInt("wakeWe", DEFAULT_WAKE_WEEKEND);
  S.bed      = prefs.getInt("bed", DEFAULT_BEDTIME);
  S.almost   = prefs.getInt("almost", DEFAULT_ALMOST_MIN);
  S.green    = prefs.getInt("green", DEFAULT_GREEN_MIN);
  S.ring     = prefs.getInt("ring", DEFAULT_RING_MIN);
  S.nap      = prefs.getInt("nap", DEFAULT_NAP_MIN);
  S.nightLvl = prefs.getInt("nightLvl", DEFAULT_NIGHT_LEVEL);
  S.wakeLvl  = prefs.getInt("wakeLvl", DEFAULT_WAKE_LEVEL);
  S.ssid     = prefs.getString("ssid", "");
  S.pass     = prefs.getString("pass", "");
  S.tz       = prefs.getString("tz", DEFAULT_TZ);
  prefs.end();
}

void saveSettings() {
  prefs.begin("oktowake", false);
  prefs.putInt("wakeWd", S.wakeWd);
  prefs.putInt("wakeWe", S.wakeWe);
  prefs.putInt("bed", S.bed);
  prefs.putInt("almost", S.almost);
  prefs.putInt("green", S.green);
  prefs.putInt("ring", S.ring);
  prefs.putInt("nap", S.nap);
  prefs.putInt("nightLvl", S.nightLvl);
  prefs.putInt("wakeLvl", S.wakeLvl);
  prefs.putString("ssid", S.ssid);
  prefs.putString("pass", S.pass);
  prefs.putString("tz", S.tz);
  prefs.end();
}

// ---- Hardware objects -------------------------------------------------------
Arduino_DataBus *bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_OLED *panel = nullptr;
Arduino_Canvas *cv = nullptr;     // full-screen frame buffer in PSRAM, flushed in one go
int boardVersion = 1;

std::shared_ptr<Arduino_IIC_DriveBus> iicBus = std::make_shared<Arduino_HWIIC>(IIC_SDA, IIC_SCL, &Wire);
std::unique_ptr<Arduino_IIC> touch;
volatile bool touchIrq = false;
void touchISR(void) { touchIrq = true; }

SensorPCF85063 rtc;
SensorQMI8658 imu;
AXP2101Reader pmu;
PowerStatus pwr;
bool rtcOk = false, imuOk = false, touchOk = false, pmuOk = false;
uint32_t lastPwrPoll = 0;

WebServer server(80);
DNSServer dns;
bool serverStarted = false;
bool wifiActive = false;
uint32_t wifiWindowUntil = 0;   // on-demand Wi-Fi window while on battery
time_t lastNtpSyncEpoch = 0;
bool ntpSyncInProgress = false;
uint32_t ntpSyncStartMs = 0;

// ---- Small helpers -----------------------------------------------------------
static bool i2cPing(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}
static uint8_t i2cRead(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr); Wire.write(reg); Wire.endTransmission(false);
  Wire.requestFrom(addr, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0xFF;
}
static void i2cWrite(uint8_t addr, uint8_t reg, uint8_t v) {
  Wire.beginTransmission(addr); Wire.write(reg); Wire.write(v); Wire.endTransmission();
}

// The TCA9554 expander's pins 0-2 hold the display/touch in reset. Waveshare's
// examples pulse them low then high before starting the display and touch.
void expanderResetPulse() {
  uint8_t cfg = i2cRead(TCA9554_ADDR, 0x03);
  uint8_t out = i2cRead(TCA9554_ADDR, 0x01);
  if (cfg == 0xFF && out == 0xFF && !i2cPing(TCA9554_ADDR)) {
    Serial.println("TCA9554 expander not found");
    return;
  }
  i2cWrite(TCA9554_ADDR, 0x03, cfg & ~0x07);   // pins 0-2 as outputs
  i2cWrite(TCA9554_ADDR, 0x01, out & ~0x07);   // low
  delay(20);
  i2cWrite(TCA9554_ADDR, 0x01, out | 0x07);    // high
  delay(50);
}

static int daysFromCivil(int y, unsigned m, unsigned d) {   // days since 1970-01-01
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

static bool timeValid() { return time(nullptr) > 1735689600; }  // after 2025-01-01

static String hhmm(int minutes, bool ampm = true) {
  minutes = ((minutes % 1440) + 1440) % 1440;
  int h = minutes / 60, m = minutes % 60;
  char buf[12];
  if (ampm) {
    int h12 = h % 12; if (h12 == 0) h12 = 12;
    snprintf(buf, sizeof buf, "%d:%02d %s", h12, m, h < 12 ? "AM" : "PM");
  } else {
    snprintf(buf, sizeof buf, "%02d:%02d", h, m);
  }
  return String(buf);
}

static int parseHHMM(const String &v, int fallback) {
  int c = v.indexOf(':');
  if (c < 1) return fallback;
  int h = v.substring(0, c).toInt(), m = v.substring(c + 1).toInt();
  if (h < 0 || h > 23 || m < 0 || m > 59) return fallback;
  return h * 60 + m;
}

// ---- Time: RTC <-> system clock <-> NTP --------------------------------------
volatile bool ntpJustSynced = false;
bool ntpEverSynced = false;
void onNtpSync(struct timeval *tv) { ntpJustSynced = true; }

void rtcToSystem() {
  if (!rtcOk) return;
  if (!rtc.isClockIntegrityGuaranteed()) { Serial.println("RTC lost power; waiting for Wi-Fi time"); return; }
  RTC_DateTime dt = rtc.getDateTime();          // the RTC holds UTC
  if (dt.getYear() < 2025) return;
  time_t t = (time_t)daysFromCivil(dt.getYear(), dt.getMonth(), dt.getDay()) * 86400 +
             dt.getHour() * 3600 + dt.getMinute() * 60 + dt.getSecond();
  struct timeval tv = { t, 0 };
  settimeofday(&tv, nullptr);
  Serial.printf("Time from RTC: %ld\n", (long)t);
}

void systemToRtc() {
  if (!rtcOk || !timeValid()) return;
  time_t t = time(nullptr);
  struct tm u; gmtime_r(&t, &u);
  rtc.setDateTime(RTC_DateTime(u));
  Serial.println("RTC updated");
}

void applyTimezone() {
  setenv("TZ", S.tz.c_str(), 1);
  tzset();
}

// ---- Schedule ------------------------------------------------------------------

time_t napStart = 0, napEnd = 0;      // 0 = no nap
Scene previewScene = SC_DARK;
uint32_t previewUntil = 0;

static bool isWeekend(int wday) { return wday == 0 || wday == 6; }
static int wakeFor(int wday) { return isWeekend(wday) ? S.wakeWe : S.wakeWd; }

// What to show right now, plus the ring fraction (0..1, or <0 for no ring).
Scene currentScene(float &ring) {
  ring = -1;
  if (previewUntil && (int32_t)(previewUntil - millis()) > 0) {
    if (previewScene != SC_WAKE) ring = 0.6f;
    return previewScene;
  }
  if (!timeValid()) return SC_SETUP;

  time_t now = time(nullptr);
  if (napEnd) {
    if (now < napEnd) {
      ring = (float)(napEnd - now) / (float)max<time_t>(1, napEnd - napStart);
      return SC_NIGHT;
    }
    if (now < napEnd + NAP_GREEN_MIN * 60) return SC_WAKE;
    napStart = napEnd = 0;
  }

  struct tm lt; localtime_r(&now, &lt);
  float t = lt.tm_hour * 60 + lt.tm_min + lt.tm_sec / 60.0f;
  int W = wakeFor(lt.tm_wday);

  // minutes until the next green
  float remaining;
  if (t < W) remaining = W - t;
  else remaining = (1440 - t) + wakeFor((lt.tm_wday + 1) % 7);
  if (S.ring > 0 && remaining <= S.ring) ring = remaining / S.ring;

  if (t >= W - S.almost && t < W) return SC_ALMOST;
  if (t >= W && t < W + S.green) return SC_WAKE;
  if (t >= S.bed || t < W - S.almost) {
    // between the end of green and bedtime it is daytime
    if (t >= W + S.green && t < S.bed) return SC_DARK;
    return SC_NIGHT;
  }
  return SC_DARK;
}

static const uint8_t NIGHT_BRI[10] = {1, 2, 3, 5, 8, 12, 18, 26, 38, 55};
static const uint8_t WAKE_BRI[10]  = {10, 18, 28, 40, 55, 75, 100, 130, 170, 220};
static uint8_t nightBri() { return NIGHT_BRI[constrain(S.nightLvl, 1, 10) - 1]; }
static uint8_t wakeBri()  { return WAKE_BRI[constrain(S.wakeLvl, 1, 10) - 1]; }

// ---- Drawing ---------------------------------------------------------------------
static uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return cv->color565(r, g, b); }
static uint16_t rgbScaled(uint8_t r, uint8_t g, uint8_t b, float k) {
  return cv->color565((uint8_t)(r * k), (uint8_t)(g * k), (uint8_t)(b * k));
}

const uint8_t MOON[3]  = {255, 70, 0};    // red-amber: easy on sleep
const uint8_t SUNUP[3] = {255, 190, 0};   // yellow
const uint8_t GO[3]    = {0, 220, 80};    // green

int dx = 0, dy = 0;   // burn-in drift offset

void updateDrift() {
  uint32_t k = millis() / DRIFT_STEP_MS;
  dx = (int)lroundf(DRIFT_PX * sinf(k * 0.37f));
  dy = (int)lroundf(DRIFT_PX * sinf(k * 0.23f + 1.0f));
}

// Ring segment from 12 o'clock, clockwise, drawn as small quads so the
// result doesn't depend on arc-drawing edge cases.
void ringSweep(int cx, int cy, int r1, int r2, float degrees, uint16_t col) {
  const float stepDeg = 2.0f;
  for (float a = 0; a < degrees; a += stepDeg) {
    float b = min(degrees, a + stepDeg + 0.5f);              // slight overlap, no gaps
    float ra = (a - 90.0f) * (float)DEG_TO_RAD, rb = (b - 90.0f) * (float)DEG_TO_RAD;
    int x1 = cx + (int)lroundf(r1 * cosf(ra)), y1 = cy + (int)lroundf(r1 * sinf(ra));
    int x2 = cx + (int)lroundf(r1 * cosf(rb)), y2 = cy + (int)lroundf(r1 * sinf(rb));
    int x3 = cx + (int)lroundf(r2 * cosf(rb)), y3 = cy + (int)lroundf(r2 * sinf(rb));
    int x4 = cx + (int)lroundf(r2 * cosf(ra)), y4 = cy + (int)lroundf(r2 * sinf(ra));
    cv->fillTriangle(x1, y1, x2, y2, x3, y3, col);
    cv->fillTriangle(x1, y1, x3, y3, x4, y4, col);
  }
}

void drawRing(int cx, int cy, float frac, const uint8_t c[3]) {
  if (frac < 0) return;
  frac = constrain(frac, 0.0f, 1.0f);
  const int r1 = 160, r2 = 148;
  ringSweep(cx, cy, r1, r2, 360.0f, rgbScaled(c[0], c[1], c[2], 0.10f));    // faint track
  if (frac > 0.003f) ringSweep(cx, cy, r1, r2, 360.0f * frac, rgb(c[0], c[1], c[2]));
}

void drawMoon(int cx, int cy) {
  const int R = 92;
  cv->fillCircle(cx, cy, R, rgb(MOON[0], MOON[1], MOON[2]));
  cv->fillCircle(cx + 42, cy - 30, R - 8, RGB565_BLACK);         // cut out a crescent
  // a few small stars
  const int st[4][2] = {{-118, -60}, {112, 45}, {-55, 118}, {60, -120}};
  for (auto &p : st) cv->fillCircle(cx + p[0], cy + p[1], 3, rgbScaled(MOON[0], MOON[1], MOON[2], 0.5f));
}

void drawRisingSun(int cx, int cy) {
  const int R = 88, horizon = cy + 40;
  cv->fillCircle(cx, horizon, R, rgb(SUNUP[0], SUNUP[1], SUNUP[2]));
  cv->fillRect(0, horizon + 1, LCD_W, R + 2, RGB565_BLACK);
  cv->fillRect(cx - 130, horizon + 6, 260, 5, rgbScaled(SUNUP[0], SUNUP[1], SUNUP[2], 0.4f));
}

void drawSun(int cx, int cy) {
  const int R = 92;
  for (int i = 3; i >= 1; i--)
    cv->fillCircle(cx, cy, R + i * 9, rgbScaled(GO[0], GO[1], GO[2], 0.08f * (4 - i)));
  cv->fillCircle(cx, cy, R, rgb(GO[0], GO[1], GO[2]));
  for (int i = 0; i < 12; i++) {
    float a = i * (float)M_PI / 6.0f;
    cv->fillCircle(cx + (int)(135 * cosf(a)), cy + (int)(135 * sinf(a)), 7, rgb(GO[0], GO[1], GO[2]));
  }
}

// Seven-segment style digits: clean at any size, no font files needed.
//  a: top, b: top right, c: bottom right, d: bottom, e: bottom left, f: top left, g: middle
static const uint8_t SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
const int DW = 58, DH = 108, DT = 13;

void drawDigit(int x, int y, int n, uint16_t c) {
  uint8_t s = SEG[n];
  int h2 = DH / 2;
  if (s & 0x01) cv->fillRoundRect(x + 4, y, DW - 8, DT, DT / 2, c);
  if (s & 0x02) cv->fillRoundRect(x + DW - DT, y + 4, DT, h2 - 6, DT / 2, c);
  if (s & 0x04) cv->fillRoundRect(x + DW - DT, y + h2 + 2, DT, h2 - 6, DT / 2, c);
  if (s & 0x08) cv->fillRoundRect(x + 4, y + DH - DT, DW - 8, DT, DT / 2, c);
  if (s & 0x10) cv->fillRoundRect(x, y + h2 + 2, DT, h2 - 6, DT / 2, c);
  if (s & 0x20) cv->fillRoundRect(x, y + 4, DT, h2 - 6, DT / 2, c);
  if (s & 0x40) cv->fillRoundRect(x + 4, y + h2 - DT / 2, DW - 8, DT, DT / 2, c);
}

void drawClock(int cx, int cy, int minutesOfDay, uint16_t c) {
  int h = (minutesOfDay / 60) % 12; if (h == 0) h = 12;
  int m = minutesOfDay % 60;
  int gap = 14, colon = 22;
  int nd = h >= 10 ? 4 : 3;
  int total = nd * DW + (nd - 1) * gap + colon;
  int x = cx - total / 2, y = cy - DH / 2;
  if (h >= 10) { drawDigit(x, y, h / 10, c); x += DW + gap; }
  drawDigit(x, y, h % 10, c); x += DW + gap / 2;
  cv->fillCircle(x + colon / 2, y + DH / 3, 6, c);
  cv->fillCircle(x + colon / 2, y + 2 * DH / 3, 6, c);
  x += colon + gap / 2;
  drawDigit(x, y, m / 10, c); x += DW + gap;
  drawDigit(x, y, m % 10, c);
}

void textCentered(const String &s, int cx, int y, uint8_t size, uint16_t c) {
  cv->setTextSize(size);
  cv->setTextColor(c);
  int w = s.length() * 6 * size;
  cv->setCursor(cx - w / 2, y);
  cv->print(s);
}

// ---- Screens ---------------------------------------------------------------------
UiMode ui = UI_SCENE;
uint32_t uiUntil = 0;          // when the clock / edit screen goes away
uint32_t motionCooldownUntil = 0;

// tap targets on the clock screen during the day (nap buttons)
Btn napBtns[3];
// tap targets on the edit screen
Btn editBtns[6];   // wd-, wd+, we-, we+, done, wifi

uint8_t targetBri = 0, curBri = 0;
bool panelOn = true;
Scene lastScene = SC_SETUP;
bool apOn = false;

static bool isLowBattery() {
  return pwr.pmuOk && pwr.batteryPresent && !pwr.usbPlugged &&
         pwr.batteryPct >= 0 && pwr.batteryPct <= LOW_BATTERY_PCT;
}

String batterySummary() {
  if (!pwr.pmuOk) return "USB power";
  if (!pwr.batteryPresent) return pwr.usbPlugged ? "USB (no battery)" : "no battery";
  String s = String(pwr.batteryPct) + "%";
  if (pwr.charging) s += " charging";
  else if (pwr.usbPlugged) s += " USB";
  return s;
}

void drawLowBatteryIcon(int x, int y, uint16_t col) {
  cv->drawRoundRect(x, y, 30, 16, 3, col);
  cv->fillRect(x + 30, y + 4, 3, 8, col);
  int fillW = pwr.batteryPct > 0 ? max(2, (pwr.batteryPct * 24) / 100) : 2;
  cv->fillRect(x + 3, y + 3, min(24, fillW), 10, col);
}

void renderScene(Scene sc, float ring) {
  int cx = LCD_W / 2 + dx, cy = LCD_H / 2 + dy;
  cv->fillScreen(RGB565_BLACK);
  switch (sc) {
    case SC_NIGHT:  drawRing(cx, cy, ring, MOON);  drawMoon(cx, cy);      targetBri = nightBri(); break;
    case SC_ALMOST: drawRisingSun(cx, cy); drawRing(cx, cy, ring, SUNUP); targetBri = min(255, nightBri() * 2 + 2); break;
    case SC_WAKE:   drawSun(cx, cy);                                      targetBri = wakeBri(); break;
    case SC_SETUP: {
      uint16_t c = rgb(150, 150, 150);
      if (apOn) {
        textCentered("Set me up", cx, cy - 110, 3, c);
        textCentered("Join Wi-Fi:", cx, cy - 50, 2, c);
        textCentered(SETUP_AP_NAME, cx, cy - 20, 2, rgb(255, 255, 255));
        textCentered(String("password ") + SETUP_AP_PASS, cx, cy + 10, 2, c);
        textCentered("then open", cx, cy + 50, 2, c);
        textCentered("192.168.4.1", cx, cy + 80, 2, rgb(255, 255, 255));
      } else {
        textCentered("Getting the time...", cx, cy - 8, 2, c);
      }
      targetBri = 15;
      break;
    }
    default: targetBri = 0; break;
  }
  if (sc != SC_DARK && isLowBattery()) {
    drawLowBatteryIcon(LCD_W - 48 + dx / 2, 16 + dy / 2, rgb(255, 60, 0));
  }
}

void renderClock(Scene sc) {
  int cx = LCD_W / 2 + dx, cy = LCD_H / 2 + dy;
  cv->fillScreen(RGB565_BLACK);
  time_t now = time(nullptr);
  struct tm lt; localtime_r(&now, &lt);
  int mins = lt.tm_hour * 60 + lt.tm_min;
  uint16_t c, c2;
  bool night = (sc == SC_NIGHT || sc == SC_ALMOST);
  if (night)              { c = rgb(MOON[0], MOON[1], MOON[2]); c2 = rgbScaled(MOON[0], MOON[1], MOON[2], 0.6f); targetBri = nightBri() + 1; }
  else if (sc == SC_WAKE) { c = rgb(GO[0], GO[1], GO[2]);       c2 = rgbScaled(GO[0], GO[1], GO[2], 0.6f);       targetBri = wakeBri(); }
  else                    { c = rgb(230, 230, 230);             c2 = rgb(140, 140, 140);                         targetBri = 80; }

  // Battery / power badge at the top of the clock screen
  if (pwr.pmuOk) {
    uint16_t bc = isLowBattery() ? rgb(255, 60, 0) : c2;
    textCentered(batterySummary(), cx, 18 + dy / 2, 2, bc);
  }

  drawClock(cx, cy - 60, mins, c);

  if (napEnd && now < napEnd) {
    struct tm e; localtime_r(&napEnd, &e);
    textCentered("nap ends " + hhmm(e.tm_hour * 60 + e.tm_min), cx, cy + 30, 3, c2);
  } else {
    int W = wakeFor(lt.tm_wday);
    int nextW = (mins < W + S.green) ? W : wakeFor((lt.tm_wday + 1) % 7);
    textCentered("green at " + hhmm(nextW), cx, cy + 30, 3, c2);
  }

  // During the day, offer nap buttons
  if (sc == SC_DARK && timeValid()) {
    const int vals[3] = {60, 90, 120};
    const char *labels[3] = {"1h", "1.5h", "2h"};
    textCentered("start a nap", cx, cy + 90, 2, c2);
    for (int i = 0; i < 3; i++) {
      Btn &b = napBtns[i];
      b.w = 96; b.h = 64; b.x = cx - 160 + i * 112; b.y = cy + 120; b.value = vals[i];
      cv->drawRoundRect(b.x, b.y, b.w, b.h, 14, c2);
      textCentered(labels[i], b.x + b.w / 2, b.y + 22, 3, c);
    }
  } else {
    for (auto &b : napBtns) b.w = 0;
  }
}

void renderEdit(Scene sc) {
  cv->fillScreen(RGB565_BLACK);
  uint16_t c = rgb(220, 220, 220), c2 = rgb(130, 130, 130);
  textCentered("Wake time", LCD_W / 2, 24, 3, c);
  const char *rows[2] = {"Mon - Fri", "Sat - Sun"};
  int vals[2] = {S.wakeWd, S.wakeWe};
  for (int r = 0; r < 2; r++) {
    int y = 84 + r * 124;
    cv->setTextSize(2); cv->setTextColor(c2); cv->setCursor(20, y); cv->print(rows[r]);
    cv->setTextSize(4); cv->setTextColor(c);  cv->setCursor(20, y + 34); cv->print(hhmm(vals[r]));
    Btn &mi = editBtns[r * 2], &pl = editBtns[r * 2 + 1];
    mi = {196, y + 10, 72, 72, -15};
    pl = {282, y + 10, 72, 72, +15};
    cv->drawRoundRect(mi.x, mi.y, mi.w, mi.h, 14, c2);
    cv->drawRoundRect(pl.x, pl.y, pl.w, pl.h, 14, c2);
    textCentered("-", mi.x + mi.w / 2, mi.y + 22, 4, c);
    textCentered("+", pl.x + pl.w / 2, pl.y + 22, 4, c);
  }
  Btn &w = editBtns[5];
  w = {20, 356, 156, 62, 0};
  cv->drawRoundRect(w.x, w.y, w.w, w.h, 14, wifiActive ? rgb(0, 200, 90) : c2);
  textCentered(wifiActive ? "Wi-Fi ON" : "Wi-Fi 5m", w.x + w.w / 2, w.y + 22, 2, c);

  Btn &d = editBtns[4];
  d = {192, 356, 156, 62, 0};
  cv->drawRoundRect(d.x, d.y, d.w, d.h, 14, c2);
  textCentered("Done", d.x + d.w / 2, d.y + 20, 3, c);
  targetBri = (sc == SC_NIGHT || sc == SC_ALMOST) ? 30 : 90;
}

bool needRedraw = true;
uint32_t lastRedraw = 0;
int lastMinute = -1;
uint32_t lastDriftK = 0xFFFFFFFF;

void render() {
  float ring;
  Scene sc = currentScene(ring);
  if (ui == UI_EDIT)       renderEdit(sc);
  else if (ui == UI_CLOCK) renderClock(sc);
  else                     renderScene(sc, ring);

  if (targetBri == 0) return;   // going dark: keep the old picture while it fades out
  if (!panelOn) { panel->displayOn(); panelOn = true; }
  cv->flush();
}

// Brightness eases toward the target so changes are gentle, not a flash.
uint32_t lastFade = 0;
void fadeStep() {
  if (millis() - lastFade < 12) return;
  lastFade = millis();
  if (curBri == targetBri) return;
  if (curBri < targetBri) curBri++; else curBri--;
  panel->setBrightness(curBri);
  if (curBri == 0 && targetBri == 0 && panelOn) {
    cv->fillScreen(RGB565_BLACK); cv->flush();
    panel->displayOff();
    panelOn = false;
  }
}

// ---- Touch -------------------------------------------------------------------------
bool pressing = false, longFired = false;
uint32_t pressStart = 0, lastSeen = 0, lastTouchPoll = 0;
int pressX = 0, pressY = 0;

static bool hit(const Btn &b, int x, int y) {
  return b.w > 0 && x >= b.x - 8 && x <= b.x + b.w + 8 && y >= b.y - 8 && y <= b.y + b.h + 8;
}

void showClock() {
  ui = UI_CLOCK;
  uiUntil = millis() + CLOCK_SHOW_MS;
  needRedraw = true;
}

void startNap(int minutes) {
  if (!timeValid()) return;
  napStart = time(nullptr);
  napEnd = napStart + minutes * 60;
  ui = UI_SCENE;
  needRedraw = true;
  Serial.printf("Nap started: %d min\n", minutes);
}

void onTap(int x, int y) {
  if (ui == UI_EDIT) {
    uiUntil = millis() + 20000;
    for (int i = 0; i < 6; i++) {
      if (!hit(editBtns[i], x, y)) continue;
      if (i == 4) { saveSettings(); ui = UI_SCENE; }
      else if (i == 5) {
        // Toggle 5-minute on-demand Wi-Fi config window on battery
        if (wifiWindowUntil && (int32_t)(wifiWindowUntil - millis()) > 0) {
          wifiWindowUntil = 0;
        } else {
          wifiWindowUntil = millis() + WIFI_WINDOW_MS;
        }
      } else {
        int &v = (i < 2) ? S.wakeWd : S.wakeWe;
        v = ((v + editBtns[i].value) % 1440 + 1440) % 1440;
      }
      needRedraw = true;
      return;
    }
    return;
  }
  if (ui == UI_CLOCK) {
    for (auto &b : napBtns) if (hit(b, x, y)) { startNap(b.value); return; }
  }
  showClock();
}

void onLongPress() {
  if (napEnd && time(nullptr) < napEnd + NAP_GREEN_MIN * 60) {   // long press ends a nap
    napStart = napEnd = 0;
    showClock();
    Serial.println("Nap cancelled");
    return;
  }
  ui = UI_EDIT;
  uiUntil = millis() + 20000;
  needRedraw = true;
}

void pollTouch() {
  if (!touchOk) return;
  uint32_t now = millis();
  if (now - lastTouchPoll < 30) return;
  lastTouchPoll = now;
  touchIrq = false;   // Waveshare's examples poll both touch chips directly, so we do too

  int fingers = (int)touch->IIC_Read_Device_Value(Arduino_IIC_Touch::Value_Information::TOUCH_FINGER_NUMBER);
  if (fingers > 0) {
    int x = (int)touch->IIC_Read_Device_Value(Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_X);
    int y = (int)touch->IIC_Read_Device_Value(Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_Y);
    if (!pressing) { pressing = true; longFired = false; pressStart = now; pressX = x; pressY = y; }
    lastSeen = now;
    if (!longFired && now - pressStart >= LONG_PRESS_MS) { longFired = true; onLongPress(); }
  } else if (pressing && now - lastSeen > 150) {
    pressing = false;
    if (!longFired && lastSeen - pressStart < 1000) onTap(pressX, pressY);
  }
}

// ---- Motion: "picked up" detection ----------------------------------------------
// Picking the board up tilts it; a bump on the nightstand doesn't. So the main
// trigger is tilt away from the resting position, with a second trigger for a
// sustained shake. A single short knock (one or two samples) is ignored.
float fx = 0, fy = 0, fz = 1, bx = 0, by = 0, bz = 1, px = 0, py = 0, pz = 1;
bool baseInit = false;
uint8_t joltHist = 0;
int stillCount = 0;
uint32_t lastImu = 0;

void pollMotion() {
  if (!imuOk) return;
  uint32_t now = millis();
  if (now - lastImu < 50) return;   // 20 Hz
  lastImu = now;
  float x, y, z;
  if (!imu.getAccelerometer(x, y, z)) return;

  fx += 0.3f * (x - fx); fy += 0.3f * (y - fy); fz += 0.3f * (z - fz);
  if (!baseInit) { bx = fx; by = fy; bz = fz; px = x; py = y; pz = z; baseInit = true; return; }

  // settled (barely changing for ~2 s) -> this is the new resting position
  float step = sqrtf((x - px) * (x - px) + (y - py) * (y - py) + (z - pz) * (z - pz));
  px = x; py = y; pz = z;
  stillCount = (step < 0.03f) ? stillCount + 1 : 0;
  if (stillCount >= 40) { bx = fx; by = fy; bz = fz; stillCount = 40; }

  float nf = sqrtf(fx * fx + fy * fy + fz * fz), nb = sqrtf(bx * bx + by * by + bz * bz);
  float cosA = (fx * bx + fy * by + fz * bz) / max(1e-3f, nf * nb);
  float tilt = acosf(constrain(cosA, -1.0f, 1.0f)) * 57.2958f;

  float jolt = sqrtf((x - bx) * (x - bx) + (y - by) * (y - by) + (z - bz) * (z - bz));
  joltHist = (uint8_t)((joltHist << 1) | (jolt > MOTION_JOLT_G ? 1 : 0)) & 0x3F;   // last 6 samples
  int jolts = __builtin_popcount(joltHist);

  bool moved = tilt > MOTION_TILT_DEG || jolts >= MOTION_JOLT_SAMPLES;
  if (!moved || ui == UI_EDIT) return;
  if (ui == UI_CLOCK) { uiUntil = millis() + CLOCK_SHOW_MS; return; }   // still in hand: keep showing
  if ((int32_t)(motionCooldownUntil - now) > 0) return;
  showClock();
}

// ---- Wi-Fi, web page, power management -------------------------------------------
uint32_t wifiStartMs = 0;
bool mdnsOn = false, sntpStarted = false;
uint32_t connectedSince = 0, downSince = 0;

void ensureWebServer() {
  if (serverStarted) return;
  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/action", HTTP_POST, handleAction);
  server.on("/status", HTTP_GET, handleStatus);
  server.onNotFound(redirectHome);   // also makes the setup hotspot open the page on phones
  server.begin();
  serverStarted = true;
}

void startAP() {
  if (apOn) return;
  WiFi.mode(S.ssid.length() ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP(SETUP_AP_NAME, SETUP_AP_PASS);
  dns.start(53, "*", WiFi.softAPIP());
  apOn = true;
  wifiActive = true;
  ensureWebServer();
  needRedraw = true;
  Serial.printf("Setup hotspot on: %s\n", SETUP_AP_NAME);
}

void stopAP() {
  if (!apOn) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  if (wifiActive && S.ssid.length()) WiFi.mode(WIFI_STA);
  apOn = false;
  needRedraw = true;
}

void startSTA() {
  if (S.ssid.length() == 0) { startAP(); return; }
  WiFi.mode(apOn ? WIFI_AP_STA : WIFI_STA);
  WiFi.setSleep(WIFI_PS_MIN_MODEM);
  WiFi.setHostname(MDNS_NAME);
  WiFi.setAutoReconnect(true);
  WiFi.begin(S.ssid.c_str(), S.pass.c_str());
  wifiStartMs = millis();
  wifiActive = true;
  ensureWebServer();
}

void stopWiFi() {
  if (!wifiActive && !apOn) return;
  if (apOn) {
    dns.stop();
    WiFi.softAPdisconnect(true);
    apOn = false;
  }
  if (mdnsOn) { MDNS.end(); mdnsOn = false; }
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  wifiActive = false;
  connectedSince = 0;
  downSince = 0;
  Serial.println("Wi-Fi off (battery saver)");
}

void startTimeSync() {
  if (sntpStarted) return;
  sntp_set_time_sync_notification_cb(onNtpSync);
  configTzTime(S.tz.c_str(), "pool.ntp.org", "time.google.com", "time.nist.gov");
  sntpStarted = true;
}

static bool wifiDesired() {
  // Always keep Wi-Fi on when:
  //  - no Wi-Fi credentials saved yet (first-time setup),
  //  - clock isn't valid yet (need NTP or phone time),
  //  - plugged into USB-C power (Option A),
  //  - user opened the 5-minute Wi-Fi config window from the long-press menu,
  //  - brief daily NTP sync is running.
  if (S.ssid.length() == 0 || !timeValid()) return true;
  if (!pwr.pmuOk || pwr.usbPlugged) return true;
  if (wifiWindowUntil && (int32_t)(wifiWindowUntil - millis()) > 0) return true;
  if (ntpSyncInProgress) return true;
  return false;
}

void pollPower(bool force = false) {
  if (!pmuOk) return;
  uint32_t now = millis();
  if (!force && now - lastPwrPoll < BATTERY_POLL_MS) return;
  lastPwrPoll = now;
  PowerStatus next = pmu.read();
  bool changed = (next.usbPlugged != pwr.usbPlugged) ||
                 (next.charging != pwr.charging) ||
                 (next.batteryPct != pwr.batteryPct);
  pwr = next;
  if (changed && (ui == UI_CLOCK || isLowBattery())) needRedraw = true;
}

void powerPolicyTick() {
  uint32_t now = millis();
  if (wifiWindowUntil && (int32_t)(wifiWindowUntil - now) <= 0) wifiWindowUntil = 0;

  // On battery, trigger a brief daily NTP sync to keep the PCF85063 RTC accurate
  if (pwr.pmuOk && !pwr.usbPlugged && S.ssid.length() > 0 && timeValid()) {
    time_t epoch = time(nullptr);
    if (!ntpSyncInProgress && (lastNtpSyncEpoch == 0 || (epoch - lastNtpSyncEpoch) >= (time_t)NTP_SYNC_INTERVAL_SEC)) {
      ntpSyncInProgress = true;
      ntpSyncStartMs = now;
      Serial.println("Starting daily brief NTP sync");
    }
    if (ntpSyncInProgress && (now - ntpSyncStartMs > NTP_SYNC_TIMEOUT_MS)) {
      ntpSyncInProgress = false;
      lastNtpSyncEpoch = epoch;  // back off until tomorrow if Wi-Fi unavailable
      Serial.println("NTP sync timed out; returning to battery saver");
    }
  } else {
    ntpSyncInProgress = false;
  }

  bool want = wifiDesired();
  if (want && !wifiActive) {
    startSTA();
  } else if (!want && wifiActive) {
    stopWiFi();
  }
}

void wifiTick() {
  if (!wifiActive) return;
  bool up = WiFi.status() == WL_CONNECTED;
  if (up) {
    if (!connectedSince) {
      connectedSince = millis();
      Serial.printf("Wi-Fi up: %s\n", WiFi.localIP().toString().c_str());
      if (!mdnsOn && MDNS.begin(MDNS_NAME)) { MDNS.addService("http", "tcp", 80); mdnsOn = true; }
      startTimeSync();
    }
    if (apOn && millis() - connectedSince > 120000) stopAP();   // setup done
    downSince = 0;
  } else {
    connectedSince = 0;
    if (!downSince) downSince = millis();
    // Wi-Fi gone for 3 minutes (or never came up): offer the setup hotspot so the
    // network can be fixed. The clock keeps running meanwhile (RTC + system clock).
    if (!apOn && S.ssid.length() && !ntpSyncInProgress && millis() - downSince > 180000) startAP();
  }
  if (ntpJustSynced) {
    ntpJustSynced = false;
    ntpEverSynced = true;
    lastNtpSyncEpoch = time(nullptr);
    ntpSyncInProgress = false;
    systemToRtc();
    needRedraw = true;
  }
}

String sceneName(Scene sc) {
  switch (sc) {
    case SC_NIGHT:  return napEnd ? "nap (moon)" : "moon (stay in bed)";
    case SC_ALMOST: return "yellow (almost)";
    case SC_WAKE:   return "green (ok to get up)";
    case SC_SETUP:  return "waiting for time";
    default:        return "dark (daytime)";
  }
}

void handleRoot() {
  String p = FPSTR(PAGE_HTML);
  float ring;
  Scene sc = currentScene(ring);
  String now = "--:--";
  if (timeValid()) { time_t t = time(nullptr); struct tm lt; localtime_r(&t, &lt); now = hhmm(lt.tm_hour * 60 + lt.tm_min); }
  String esc = S.ssid; esc.replace("&", "&amp;"); esc.replace("\"", "&quot;"); esc.replace("<", "&lt;");
  String tz = S.tz;    tz.replace("&", "&amp;");  tz.replace("\"", "&quot;");  tz.replace("<", "&lt;");
  p.replace("%NOW%", now);
  p.replace("%STATE%", sceneName(sc));
  p.replace("%BATT%", batterySummary());
  p.replace("%WAKEWD%", hhmm(S.wakeWd, false));
  p.replace("%WAKEWE%", hhmm(S.wakeWe, false));
  p.replace("%BED%", hhmm(S.bed, false));
  p.replace("%ALMOST%", String(S.almost));
  p.replace("%GREEN%", String(S.green));
  p.replace("%RING%", String(S.ring));
  p.replace("%NAP%", String(S.nap));
  p.replace("%NIGHTLVL%", String(S.nightLvl));
  p.replace("%WAKELVL%", String(S.wakeLvl));
  p.replace("%SSID%", esc);
  p.replace("%TZ%", tz);
  p.replace("%WIFI%", WiFi.status() == WL_CONNECTED ? "connected (" + WiFi.localIP().toString() + ")" : String("not connected"));
  server.send(200, "text/html", p);
}

void redirectHome() {
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "");
}

void handleSave() {
  S.wakeWd   = parseHHMM(server.arg("wakeWd"), S.wakeWd);
  S.wakeWe   = parseHHMM(server.arg("wakeWe"), S.wakeWe);
  S.bed      = parseHHMM(server.arg("bed"), S.bed);
  if (server.hasArg("almost"))   S.almost   = constrain(server.arg("almost").toInt(), 0, 60);
  if (server.hasArg("green"))    S.green    = constrain(server.arg("green").toInt(), 5, 240);
  if (server.hasArg("ring"))     S.ring     = constrain(server.arg("ring").toInt(), 0, 240);
  if (server.hasArg("nap"))      S.nap      = constrain(server.arg("nap").toInt(), 15, 240);
  if (server.hasArg("nightLvl")) S.nightLvl = constrain(server.arg("nightLvl").toInt(), 1, 10);
  if (server.hasArg("wakeLvl"))  S.wakeLvl  = constrain(server.arg("wakeLvl").toInt(), 1, 10);
  if (server.hasArg("tz") && server.arg("tz").length() > 2) { S.tz = server.arg("tz"); applyTimezone(); }

  bool wifiChanged = false;
  String ssid = server.arg("ssid"); ssid.trim();
  if (ssid.length() && ssid != S.ssid) { S.ssid = ssid; wifiChanged = true; }
  if (server.arg("pass").length())     { S.pass = server.arg("pass"); wifiChanged = true; }
  saveSettings();

  // No internet time yet? Use the phone's clock from the page.
  long ep = server.arg("epoch").toInt();
  if (!ntpEverSynced && ep > 1735689600L) {
    struct timeval tv = { (time_t)ep, 0 };
    settimeofday(&tv, nullptr);
    systemToRtc();
  }
  redirectHome();
  needRedraw = true;
  if (wifiChanged) { WiFi.disconnect(); delay(100); startSTA(); }
}

void handleAction() {
  String a = server.arg("do");
  if (a == "nap") startNap(S.nap);
  else if (a == "napoff") { napStart = napEnd = 0; }
  else if (a.startsWith("pv_")) {
    previewScene = a == "pv_night" ? SC_NIGHT : a == "pv_almost" ? SC_ALMOST : SC_WAKE;
    previewUntil = millis() + 15000;
    ui = UI_SCENE;
  }
  needRedraw = true;
  redirectHome();
}

void handleStatus() {
  float ring;
  Scene sc = currentScene(ring);
  String j = "{\"scene\":\"" + sceneName(sc) + "\",\"time_ok\":" + (timeValid() ? "true" : "false") +
             ",\"epoch\":" + String((long)time(nullptr)) + ",\"board\":" + String(boardVersion) +
             ",\"ring\":" + String(ring, 3) +
             ",\"usb\":" + (pwr.usbPlugged ? "true" : "false") +
             ",\"charging\":" + (pwr.charging ? "true" : "false") +
             ",\"battery_pct\":" + String(pwr.batteryPct) +
             ",\"battery_mv\":" + String(pwr.batteryMv) + "}";
  server.send(200, "application/json", j);
}

// Compute how long we can light-sleep while on battery and idle.
// Wakes immediately on TP_INT (touch), or at the next minute / drift / scene change.
static uint32_t nextIdleSleepMs(Scene sc) {
  if (sc == SC_DARK) {
    // Daytime, screen off: sleep up to DAY_SLEEP_MAX_SEC, or until bedtime if sooner.
    time_t now = time(nullptr);
    struct tm lt; localtime_r(&now, &lt);
    int secOfDay = lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
    int bedSec = S.bed * 60;
    int untilBed = (bedSec > secOfDay) ? (bedSec - secOfDay) : (86400 - secOfDay + bedSec);
    int s = min<int>(DAY_SLEEP_MAX_SEC, max<int>(5, untilBed));
    return (uint32_t)s * 1000UL;
  }
  // Night/almost/wake with screen on: wake in time for next minute or drift tick.
  time_t now = time(nullptr);
  uint32_t secToNextMin = (uint32_t)(60 - (now % 60));
  if (secToNextMin == 0) secToNextMin = 60;
  uint32_t ms = secToNextMin * 1000UL;
  if (ms > 60000UL) ms = 60000UL;
  return ms;
}

static void sleepWhileIdle(Scene sc) {
  // Only light-sleep on battery when Wi-Fi is off, no UI/preview/fade/press is active.
  if (wifiActive || apOn || pwr.usbPlugged || !pwr.pmuOk) return;
  if (ui != UI_SCENE || pressing || previewUntil != 0 || curBri != targetBri || needRedraw) return;

  uint32_t sleepMs = nextIdleSleepMs(sc);
  if (sleepMs < 500) return;

  // Power down IMU during sleep on battery to save ~0.5-1 mA; tap wakes the screen via TP_INT.
  bool imuWasEnabled = imuOk;
  if (imuWasEnabled) imu.disableAccelerometer();

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_timer_wakeup((uint64_t)sleepMs * 1000ULL);
  if (touchOk) {
    gpio_wakeup_enable((gpio_num_t)TP_INT, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
  }

  esp_light_sleep_start();

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (imuWasEnabled) imu.enableAccelerometer();
  if (cause == ESP_SLEEP_WAKEUP_GPIO) {
    touchIrq = true;
    showClock();
  }
  // Refresh power state on wakeup (catches USB plug-in promptly)
  pollPower(true);
}

// ---- Setup / loop ------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  setCpuFrequencyMhz(80);   // 80 MHz is plenty for 1-fps AMOLED + saves ~20 mA
  delay(200);
  Serial.println("\nOk-to-wake starting (80 MHz)");
  loadSettings();
  applyTimezone();

  Wire.begin(IIC_SDA, IIC_SCL);
  expanderResetPulse();

  pmuOk = pmu.begin();
  if (pmuOk) {
    pwr = pmu.read();
    Serial.printf("PMU ok: %s (%dmV)\n", batterySummary().c_str(), pwr.batteryMv);
  } else {
    Serial.println("PMU not found (assuming USB power)");
  }

  // Which board? The touch chip's address tells the two versions apart.
  boardVersion = BOARD_VERSION;
  if (boardVersion == 0) {
    boardVersion = 1;
    for (int i = 0; i < 10; i++) {
      if (i2cPing(FT3168_ADDR)) { boardVersion = 1; break; }
      if (i2cPing(CST820_ADDR)) { boardVersion = 2; break; }
      delay(30);
    }
  }
  Serial.printf("Board version %d\n", boardVersion);

  if (boardVersion == 2) {
    panel = new Arduino_CO5300(bus, GFX_NOT_DEFINED, 0, LCD_W, LCD_H, 16, 0, 0, 0);
    touch.reset(new Arduino_CST816x(iicBus, CST820_ADDR, DRIVEBUS_DEFAULT_VALUE, TP_INT, touchISR));
  } else {
    panel = new Arduino_SH8601(bus, GFX_NOT_DEFINED, 0, LCD_W, LCD_H);
    touch.reset(new Arduino_FT3x68(iicBus, FT3168_ADDR, DRIVEBUS_DEFAULT_VALUE, TP_INT, touchISR));
  }

  cv = new Arduino_Canvas(LCD_W, LCD_H, panel);
  if (!cv->begin()) Serial.println("Display start failed");
  panel->setBrightness(0);
  cv->fillScreen(RGB565_BLACK);
  cv->flush();

  for (int i = 0; i < 3 && !touchOk; i++) { touchOk = touch->begin(); if (!touchOk) delay(200); }
  if (touchOk) {
    if (boardVersion == 2)
      touch->IIC_Write_Device_State(Arduino_IIC_Touch::Device::TOUCH_DEVICE_INTERRUPT_MODE,
                                    Arduino_IIC_Touch::Device_Mode::TOUCH_DEVICE_INTERRUPT_PERIODIC);
    else
      touch->IIC_Write_Device_State(Arduino_IIC_Touch::Device::TOUCH_POWER_MODE,
                                    Arduino_IIC_Touch::Device_Mode::TOUCH_POWER_MONITOR);
  }
  Serial.printf("Touch %s\n", touchOk ? "ok" : "not found");

  rtcOk = rtc.begin(Wire, IIC_SDA, IIC_SCL);
  Serial.printf("RTC %s\n", rtcOk ? "ok" : "not found");
  rtcToSystem();

  imuOk = imu.begin(Wire, QMI_ADDR, IIC_SDA, IIC_SCL);
  if (imuOk) {
    imu.configAccelerometer(SensorQMI8658::ACC_RANGE_4G, SensorQMI8658::ACC_ODR_62_5Hz, SensorQMI8658::LPF_MODE_0);
    imu.enableAccelerometer();
  }
  Serial.printf("IMU %s\n", imuOk ? "ok" : "not found");

  powerPolicyTick();
}

void loop() {
  uint32_t now = millis();
  pollPower();
  powerPolicyTick();

  if (wifiActive) {
    server.handleClient();
    if (apOn) dns.processNextRequest();
    wifiTick();
  }
  pollTouch();
  pollMotion();

  if (ui != UI_SCENE && (int32_t)(uiUntil - now) <= 0) {
    if (ui == UI_EDIT) saveSettings();
    ui = UI_SCENE;
    motionCooldownUntil = now + MOTION_COOLDOWN_MS;
    needRedraw = true;
  }
  if (previewUntil && (int32_t)(previewUntil - now) <= 0) { previewUntil = 0; needRedraw = true; }

  float ring;
  Scene sc = currentScene(ring);
  if (sc != lastScene) { lastScene = sc; needRedraw = true; }

  uint32_t k = now / DRIFT_STEP_MS;
  if (k != lastDriftK) { lastDriftK = k; updateDrift(); needRedraw = true; }

  int minute = timeValid() ? (int)(time(nullptr) / 60) : -1;
  if (minute != lastMinute) { lastMinute = minute; needRedraw = true; }   // ring and clock move each minute

  if (needRedraw && now - lastRedraw > 200) {
    needRedraw = false;
    lastRedraw = now;
    render();
  }
  fadeStep();

  sleepWhileIdle(sc);
  delay(wifiActive ? 2 : 10);
}
