// Ok-to-wake night light for the Waveshare ESP32-S3-Touch-AMOLED-1.8
//
//   red-amber moon  = stay in bed
//   yellow sun rise = almost time
//   green sun       = ok to get up (stays on a while, then the screen goes dark)
//
// On battery the radio stays off (a short daily time sync, plus a 5-minute
// window from the long-press screen) and the board light-sleeps in 200 ms
// slices between loop passes; the rules for both live in okw_power.
//
// This file is only the hardware glue: sensors in, pixels out, Wi-Fi, web page.
// Everything that decides what to show lives in lib/oktowake_core and is tested
// on a computer (test/host). Pins and chips come from Waveshare's examples
// (github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8); both board versions
// are supported: original SH8601 + FT3168, and V2 CO5300 + CST820.

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <time.h>
#include <sys/time.h>
#include "esp_sntp.h"
#include "esp_sleep.h"
#include "esp_task_wdt.h"
#include "driver/gpio.h"

#include "Arduino_GFX_Library.h"
#include "Arduino_DriveBus_Library.h"
#include "SensorPCF85063.hpp"
#include "SensorQMI8658.hpp"

#include "okw_config.h"
#include "okw_app.h"
#include "okw_input.h"
#include "okw_power.h"
#include "okw_render.h"
#include "pmu.h"
#include "web_page.h"
#include "olog.h"

// 0 = detect from the touch chip, 1 = original board, 2 = V2 board
#ifndef BOARD_VERSION
#define BOARD_VERSION 0
#endif

// ---- Pins (Waveshare pin_config.h) -----------------------------------------
#define LCD_SDIO0 4
#define LCD_SDIO1 5
#define LCD_SDIO2 6
#define LCD_SDIO3 7
#define LCD_SCLK 11
#define LCD_CS 12
#define IIC_SDA 15
#define IIC_SCL 14
#define TP_INT 21
#define TCA9554_ADDR 0x20
#define FT3168_ADDR 0x38
#define CST820_ADDR 0x15
#define QMI_ADDR 0x6B

using okw::SCREEN_H;
using okw::SCREEN_W;

// ---- Settings (kept on the board, never in source) --------------------------
okw::Settings S;
String wifiSsid, wifiPass, tzString;
Preferences prefs;

void loadSettings() {
  prefs.begin("oktowake", true);
  S.wakeWd = prefs.getInt("wakeWd", S.wakeWd);
  S.wakeWe = prefs.getInt("wakeWe", S.wakeWe);
  S.bed = prefs.getInt("bed", S.bed);
  S.almost = prefs.getInt("almost", S.almost);
  S.green = prefs.getInt("green", S.green);
  S.ring = prefs.getInt("ring", S.ring);
  S.nap = prefs.getInt("nap", S.nap);
  S.nightLvl = prefs.getInt("nightLvl", S.nightLvl);
  S.wakeLvl = prefs.getInt("wakeLvl", S.wakeLvl);
  S.nightBri = prefs.getInt("nightBri", S.nightBri);
  wifiSsid = prefs.getString("ssid", "");
  wifiPass = prefs.getString("pass", "");
  tzString = prefs.getString("tz", DEFAULT_TZ);
  prefs.end();
  S.sanitize();
}

void saveSettings() {
  S.sanitize();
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
  prefs.putInt("nightBri", S.nightBri);
  prefs.putString("ssid", wifiSsid);
  prefs.putString("pass", wifiPass);
  prefs.putString("tz", tzString);
  prefs.end();
}

// ---- Hardware ------------------------------------------------------------------
Arduino_DataBus *bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_OLED *panel = nullptr;
Arduino_Canvas *gfxCanvas = nullptr;
int boardVersion = 1;

std::shared_ptr<Arduino_IIC_DriveBus> iicBus = std::make_shared<Arduino_HWIIC>(IIC_SDA, IIC_SCL, &Wire);
std::unique_ptr<Arduino_IIC> touchChip;
void touchISR(void) {}

SensorPCF85063 rtc;
SensorQMI8658 imu;
bool rtcOk = false, imuOk = false, touchOk = false;

// okw::Canvas over Arduino_GFX's frame buffer
class GfxCanvas : public okw::Canvas {
 public:
  void fillScreen(uint16_t c) override { gfxCanvas->fillScreen(c); }
  void fillRect(int x, int y, int w, int h, uint16_t c) override { gfxCanvas->fillRect(x, y, w, h, c); }
  void fillCircle(int x, int y, int r, uint16_t c) override { gfxCanvas->fillCircle(x, y, r, c); }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) override { gfxCanvas->fillRoundRect(x, y, w, h, r, c); }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) override { gfxCanvas->drawRoundRect(x, y, w, h, r, c); }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) override {
    gfxCanvas->fillTriangle(x0, y0, x1, y1, x2, y2, c);
  }
  void drawText(int x, int y, int size, uint16_t c, const char *s) override {
    gfxCanvas->setTextSize(size);
    gfxCanvas->setTextColor(c);
    gfxCanvas->setCursor(x, y);
    gfxCanvas->print(s);
  }
};

class GfxPanel : public okw::PanelOps {
 public:
  void flush() override { gfxCanvas->flush(); }
  void setBrightness(uint8_t b) override { panel->setBrightness(b); }
  void setPower(bool on) override { if (on) panel->displayOn(); else panel->displayOff(); }
};

GfxCanvas canvasAdapter;
GfxPanel panelAdapter;
okw::Presenter presenter(canvasAdapter, panelAdapter);
okw::App app(S);
okw::MotionDetector motion;
okw::TouchTracker touchTracker;
okw::PowerPolicy policy;
okw::WifiPlan plan;
okw::TouchWakeGuard wakeGuard;
okw::ClockKeeper clockKeeper;
AXP2101Reader pmuReader;
okw::PowerState power;

WebServer server(80);
DNSServer dns;
bool apOn = false;
bool radioOn = false;        // Wi-Fi hardware running (station and/or hotspot)
bool serverStarted = false;  // web server only starts once Wi-Fi is up (lwIP asserts otherwise)
bool fsOk = false;               // flash file system for the battery log
const char *BATTERY_LOG = "/battery.csv";
const char *BATTERY_LOG_OLD = "/battery-old.csv";

// ---- Small helpers ----------------------------------------------------------------
static bool i2cPing(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}
static int i2cRead(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(addr, (uint8_t)1) != 1) return -1;
  return Wire.read();
}
static void i2cWrite(uint8_t addr, uint8_t reg, uint8_t v) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(v);
  Wire.endTransmission();
}

// TCA9554 pins 0-2 hold display/touch in reset; Waveshare's examples pulse them.
void expanderResetPulse() {
  int cfg = i2cRead(TCA9554_ADDR, 0x03), out = i2cRead(TCA9554_ADDR, 0x01);
  if (cfg < 0 || out < 0) { LOGLN("[boot] TCA9554 expander not found"); return; }
  i2cWrite(TCA9554_ADDR, 0x03, cfg & ~0x07);
  i2cWrite(TCA9554_ADDR, 0x01, out & ~0x07);
  delay(20);
  i2cWrite(TCA9554_ADDR, 0x01, out | 0x07);
  delay(50);
}

static int daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

static bool realTimeValid() { return time(nullptr) > 1735689600; }   // after 2025-01-01

// ---- Demo: plays a whole day on the real screen in two minutes -------------------
bool demoOn = false;
uint32_t demoStartMs = 0;
time_t demoT0 = 0;
const uint32_t DEMO_MS = 120000;      // 2 minutes
const time_t DEMO_SPAN = 24 * 3600;   // covers 24 hours, from 6 PM

time_t appNow() {
  if (demoOn) return demoT0 + (time_t)((uint64_t)(millis() - demoStartMs) * DEMO_SPAN / DEMO_MS);
  return time(nullptr);
}

void startDemo() {
  time_t t = realTimeValid() ? time(nullptr) : 1766300000;   // any valid date if no time yet
  demoT0 = okw::localTimeOnDay(t, 0, 18 * 60);
  demoStartMs = millis();
  demoOn = true;
  app.setTimeValid(true);
  LOGLN("[demo] playing 24 h in 2 min");
}

// ---- Time: RTC <-> system clock <-> NTP ----------------------------------------------
volatile bool ntpJustSynced = false;
bool ntpEverSynced = false, sntpStarted = false;
void onNtpSync(struct timeval *) { ntpJustSynced = true; }

// The RTC chip holds UTC and keeps time on a crystal.
bool readRtc(time_t &t) {
  if (!rtcOk || !rtc.isClockIntegrityGuaranteed()) return false;
  RTC_DateTime dt = rtc.getDateTime();
  if (dt.getYear() < 2025) return false;
  t = (time_t)daysFromCivil(dt.getYear(), dt.getMonth(), dt.getDay()) * 86400 + dt.getHour() * 3600 +
      dt.getMinute() * 60 + dt.getSecond();
  return true;
}

void rtcToSystem() {
  time_t t;
  if (!readRtc(t)) { if (rtcOk) LOGLN("[time] RTC lost power; waiting for Wi-Fi time"); return; }
  struct timeval tv = {t, 0};
  settimeofday(&tv, nullptr);
  LOGF("[time] from RTC: %ld\n", (long)t);
}

// Once a minute: pull the system clock back to the RTC if it has drifted
// (light sleep keeps time on a rough internal oscillator).
void keepClock(uint32_t ms) {
  // Skip while a fresh internet time is waiting to be written to the RTC.
  if (demoOn || ntpJustSynced || !realTimeValid() || !clockKeeper.due(ms)) return;
  time_t rt = 0;
  bool ok = readRtc(rt);
  long adj = clockKeeper.check(ms, time(nullptr), rt, ok);
  if (adj) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    tv.tv_sec += adj;
    settimeofday(&tv, nullptr);
    LOGF("[time] internal clock was %ld s off the RTC; corrected\n", -adj);
  }
}

void systemToRtc() {
  if (!rtcOk || !realTimeValid()) return;
  time_t t = time(nullptr);
  struct tm u;
  gmtime_r(&t, &u);
  rtc.setDateTime(RTC_DateTime(u));
  LOGLN("[time] RTC updated");
}

void applyTimezone() {
  setenv("TZ", tzString.c_str(), 1);
  tzset();
}

// ---- Logging: why did the screen change? ----------------------------------------------
okw::Screen lastLoggedScreen = okw::Screen::Scene;
okw::Scene lastLoggedScene = okw::Scene::Setup;
uint32_t tapCount = 0, longCount = 0, pickupCount = 0;

void logChanges(const okw::Frame &f) {
  if (f.screen != lastLoggedScreen || f.scene != lastLoggedScene) {
    const char *scr = f.screen == okw::Screen::Clock ? "clock" : f.screen == okw::Screen::Edit ? "edit" : "scene";
    LOGF("[screen] %s / %s, brightness %u (last trigger: %s)\n", scr, okw::sceneName(f.scene), f.brightness,
                  app.lastReason);
    lastLoggedScreen = f.screen;
    lastLoggedScene = f.scene;
  }
}

// ---- Battery ------------------------------------------------------------------------------------
uint32_t lastPowerPoll = 0;
uint32_t sleepWakes = 0, gpioWakes = 0, uptimeAsleepMs = 0;

void pollPower(uint32_t ms, bool force = false) {
  if (!force && lastPowerPoll && ms - lastPowerPoll < BATTERY_POLL_MS) return;
  lastPowerPoll = ms;
  PowerStatus st = pmuReader.read();
  okw::PowerState p;
  p.pmuOk = st.pmuOk;
  p.usb = st.usbPlugged;
  p.batteryPresent = st.batteryPresent;
  p.charging = st.charging;
  p.pct = st.batteryPct;
  p.mv = st.batteryMv;
  bool changed = p.usb != power.usb || p.charging != power.charging || p.pct != power.pct;
  power = p;
  app.setPower(power);
  if (changed) {
    char b[40];
    okw::batterySummary(power, b, sizeof b);
    LOGF("[power] %s (%u mV)\n", b, power.mv);
  }
}

// ---- Sensors -------------------------------------------------------------------------------
uint32_t lastTouchPoll = 0, lastImu = 0;
float ax = 0, ay = 0, az = 0;
float jitter = 0, prevAx = 0, prevAy = 0, prevAz = 0;   // running sensor-jitter estimate (g)

void pollTouch(uint32_t ms) {
  if (!touchOk || ms - lastTouchPoll < TOUCH_POLL_MS) return;
  lastTouchPoll = ms;
  int fingers = (int)touchChip->IIC_Read_Device_Value(Arduino_IIC_Touch::Value_Information::TOUCH_FINGER_NUMBER);
  int x = -1, y = -1;
  if (fingers > 0) {
    x = (int)touchChip->IIC_Read_Device_Value(Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_X);
    y = (int)touchChip->IIC_Read_Device_Value(Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_Y);
  }
  // Raw reads: every change in finger count, and position changes while held.
  static int lastF = 0, lastX = -1, lastY = -1;
  if (fingers != lastF || (fingers > 0 && (abs(x - lastX) > 3 || abs(y - lastY) > 3))) {
    DLOGF("[touch-raw] fingers %d at %d,%d", fingers, x, y);
    lastF = fingers; lastX = x; lastY = y;
  }
  bool wasPressing = touchTracker.pressing();
  auto ev = touchTracker.feed(fingers, x, y, ms);
  if (touchTracker.pressing() != wasPressing)
    DLOGF("[touch] %s", touchTracker.pressing() ? "press started" : "released");
  if (ev == okw::TouchTracker::Event::Tap) {
    tapCount++;
    okw::Screen before = app.screen();
    unsigned shows = app.clockShows;
    app.tap(touchTracker.x(), touchTracker.y(), ms, appNow());
    LOGF("[touch] tap at %d,%d: screen %d -> %d, clock shown %s%s%s", touchTracker.x(), touchTracker.y(), (int)before,
         (int)app.screen(), app.clockShows > shows ? "yes" : "no",
         app.muted(okw::Source::Touch, ms) ? ", TOUCH MUTED (too many taps)" : "",
         realTimeValid() || demoOn ? "" : ", NO TIME YET so the clock can't show");
  } else if (ev == okw::TouchTracker::Event::LongPress) {
    longCount++;
    okw::Screen before = app.screen();
    app.longPress(ms, appNow());
    LOGF("[touch] long press: screen %d -> %d%s", (int)before, (int)app.screen(),
         realTimeValid() || demoOn ? "" : " (ignored: no time yet)");
  }
}

void pollMotion(uint32_t ms) {
  if (!imuOk || ms - lastImu < 50) return;   // 20 Hz
  lastImu = ms;
  float x, y, z;
  if (!imu.getAccelerometer(x, y, z)) return;
  ax = x; ay = y; az = z;
  float d = fabsf(x - prevAx) + fabsf(y - prevAy) + fabsf(z - prevAz);
  prevAx = x; prevAy = y; prevAz = z;
  jitter += 0.02f * (d / 3.0f - jitter);
  static uint32_t lastImuLog = 0;
  if (OKW_DIAG && ms - lastImuLog >= 1000) {
    lastImuLog = ms;
    DLOGF("[imu] %.3f,%.3f,%.3f tilt %.1f jolts %d moving %d armed %d jitter %.4f", x, y, z, motion.tilt(),
          motion.jolts(), motion.moving(), motion.armed(), jitter);
  }
  if (motion.feed(x, y, z, ms)) {
    pickupCount++;
    LOGF("[motion] picked up: tilt %.1f deg, jolts %d\n", motion.tilt(), motion.jolts());
    app.pickedUp(ms);
  } else if (motion.moving()) {
    app.stillHandling(ms);
  }
}

// ---- Wi-Fi and web page ------------------------------------------------------------------------
bool mdnsOn = false;
void handleRoot();
void handleSave();
void handleAction();
void handleStatus();
void redirectHome();

// Kev's fix: register routes and start the server only after WiFi.mode() is set.
void ensureWebServer() {
  if (serverStarted || WiFi.getMode() == WIFI_OFF) return;
  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/action", HTTP_POST, handleAction);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/battery", HTTP_GET, []() {
    String out;
    if (fsOk) {
      for (const char *name : {BATTERY_LOG_OLD, BATTERY_LOG}) {
        File f = LittleFS.open(name, FILE_READ);
        if (f) { out += f.readString(); f.close(); }
      }
    }
    server.send(200, "text/plain", out.length() ? out : String("no battery log yet"));
  });
  server.on("/log", HTTP_GET, []() { server.send(200, "text/plain", logDump()); });
  server.onNotFound(redirectHome);   // also makes the setup hotspot open the page on phones
  server.begin();
  serverStarted = true;
  LOGLN("[web] server started");
}

void setAP(bool on) {
  if (on == apOn) return;
  if (on) {
    WiFi.mode(wifiSsid.length() ? WIFI_AP_STA : WIFI_AP);
    WiFi.softAP(SETUP_AP_NAME, SETUP_AP_PASS);
    dns.start(53, "*", WiFi.softAPIP());
    LOGF("[wifi] setup hotspot on: %s\n", SETUP_AP_NAME);
  } else {
    dns.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    LOGLN("[wifi] setup hotspot off");
  }
  apOn = on;
  app.setApOn(on);
  ensureWebServer();
}

void startSTA() {
  if (!wifiSsid.length()) return;
  WiFi.mode(apOn ? WIFI_AP_STA : WIFI_STA);
  WiFi.setHostname(MDNS_NAME);
  WiFi.setAutoReconnect(true);
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
  ensureWebServer();
}

bool wasConnected = false;

void stopWiFi() {
  if (apOn) {
    dns.stop();
    WiFi.softAPdisconnect(true);
    apOn = false;
    app.setApOn(false);
  }
  if (mdnsOn) { MDNS.end(); mdnsOn = false; }
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  radioOn = false;
  wasConnected = false;
  LOGLN("[wifi] off (battery saver)");
}

// Turns the radio and hotspot on or off as okw::PowerPolicy says.
void applyPlan() {
  if (plan.wifi && !radioOn) {
    radioOn = true;
    LOGF("[wifi] on%s\n", plan.syncing ? " for the daily time sync" : "");
    if (plan.ap) setAP(true);
    startSTA();
  } else if (!plan.wifi && radioOn) {
    stopWiFi();
  }
  if (radioOn) setAP(plan.ap);
  app.setWifiOn(radioOn);
}

void wifiTick(uint32_t ms) {
  if (!radioOn) return;
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !wasConnected) {
    LOGF("[wifi] connected: %s\n", WiFi.localIP().toString().c_str());
    if (!mdnsOn && MDNS.begin(MDNS_NAME)) { MDNS.addService("http", "tcp", 80); mdnsOn = true; }
    if (!sntpStarted) {
      sntp_set_time_sync_notification_cb(onNtpSync);
      configTzTime(tzString.c_str(), "pool.ntp.org", "time.google.com", "time.nist.gov");
      sntpStarted = true;
    } else {
      esp_sntp_restart();   // Wi-Fi was off; ask for the time again now that it's back
    }
  }
  if (!up && wasConnected) LOGLN("[wifi] lost connection; clock keeps running");
  wasConnected = up;
  if (ntpJustSynced) {
    ntpJustSynced = false;
    ntpEverSynced = true;
    policy.ntpSynced(time(nullptr));
    systemToRtc();
    LOGLN("[time] synced from the internet");
  }
}

static String htmlEscape(const String &s) {
  String e = s;
  e.replace("&", "&amp;");
  e.replace("\"", "&quot;");
  e.replace("<", "&lt;");
  return e;
}

static String hhmm(int m, bool ampm) {
  char b[16];
  okw::formatHHMM(m, ampm, b, sizeof b);
  return String(b);
}

void handleRoot() {
  String p = FPSTR(PAGE_HTML);
  okw::SceneInfo si = app.sceneInfo(appNow());
  String now = "--:--";
  if (realTimeValid()) {
    struct tm lt;
    time_t rt = time(nullptr);
    localtime_r(&rt, &lt);
    now = hhmm(lt.tm_hour * 60 + lt.tm_min, true);
  }
  p.replace("%NOW%", now);
  p.replace("%STATE%", String(okw::sceneName(si.scene)) + (demoOn ? " (demo running)" : ""));
  p.replace("%WAKEWD%", hhmm(S.wakeWd, false));
  p.replace("%WAKEWE%", hhmm(S.wakeWe, false));
  p.replace("%BED%", hhmm(S.bed, false));
  p.replace("%ALMOST%", String(S.almost));
  p.replace("%GREEN%", String(S.green));
  p.replace("%RING%", String(S.ring));
  p.replace("%NAP%", String(S.nap));
  p.replace("%NIGHTBRI%", String(okw::nightBrightness(S)));
  p.replace("%WAKELVL%", String(S.wakeLvl));
  p.replace("%SSID%", htmlEscape(wifiSsid));
  p.replace("%TZ%", htmlEscape(tzString));
  char batt[40];
  okw::batterySummary(power, batt, sizeof batt);
  p.replace("%BATT%", batt);
  p.replace("%WIFI%", WiFi.status() == WL_CONNECTED ? "connected (" + WiFi.localIP().toString() + ")" : String("not connected"));
  server.send(200, "text/html", p);
}

void redirectHome() {
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "");
}

void handleSave() {
  S.wakeWd = okw::parseHHMM(server.arg("wakeWd").c_str(), S.wakeWd);
  S.wakeWe = okw::parseHHMM(server.arg("wakeWe").c_str(), S.wakeWe);
  S.bed = okw::parseHHMM(server.arg("bed").c_str(), S.bed);
  if (server.hasArg("almost")) S.almost = server.arg("almost").toInt();
  if (server.hasArg("green")) S.green = server.arg("green").toInt();
  if (server.hasArg("ring")) S.ring = server.arg("ring").toInt();
  if (server.hasArg("nap")) S.nap = server.arg("nap").toInt();
  if (server.hasArg("nightBri")) S.nightBri = server.arg("nightBri").toInt();
  if (server.hasArg("wakeLvl")) S.wakeLvl = server.arg("wakeLvl").toInt();
  S.sanitize();
  if (server.hasArg("tz") && server.arg("tz").length() > 2) { tzString = server.arg("tz"); applyTimezone(); }

  bool wifiChanged = false;
  String ssid = server.arg("ssid");
  ssid.trim();
  if (ssid.length() && ssid != wifiSsid) { wifiSsid = ssid; wifiChanged = true; }
  if (server.arg("pass").length()) { wifiPass = server.arg("pass"); wifiChanged = true; }
  saveSettings();

  // No internet time yet? Use the phone's clock from the page.
  long ep = server.arg("epoch").toInt();
  if (!ntpEverSynced && ep > 1735689600L) {
    struct timeval tv = {(time_t)ep, 0};
    settimeofday(&tv, nullptr);
    systemToRtc();
  }
  redirectHome();
  if (wifiChanged && radioOn) { WiFi.disconnect(); delay(100); startSTA(); }
}

void handleAction() {
  String a = server.arg("do");
  uint32_t ms = millis();
  if (a == "nap") app.startNap(S.nap, appNow());
  else if (a == "napoff") app.endNap();
  else if (a == "demo") startDemo();
  else if (a == "pv_night") app.preview(okw::Scene::Night, ms);
  else if (a == "pv_almost") app.preview(okw::Scene::Almost, ms);
  else if (a == "pv_wake") app.preview(okw::Scene::Wake, ms);
  else if (a == "brighttest") { app.startBrightnessTest(ms); LOGLN("[test] night brightness test started"); }
  redirectHome();
}

// Live sensor readout for debugging on the real board: http://oktowake.local/status
void handleStatus() {
  okw::SceneInfo si = app.sceneInfo(appNow());
  const okw::Frame &f = presenter.shown();
  uint32_t ms = millis();
  char j[1600];
  snprintf(j, sizeof j,
           "{\"board\":%d,\"touch_ok\":%s,\"rtc_ok\":%s,\"imu_ok\":%s,\"time_ok\":%s,\"epoch\":%ld,"
           "\"scene\":\"%s\",\"screen\":%d,\"brightness\":%u,\"panel_on\":%s,\"ring\":%.3f,\"demo\":%s,"
           "\"accel\":[%.3f,%.3f,%.3f],\"accel_jitter_g\":%.4f,\"tilt_deg\":%.1f,\"motion_armed\":%s,"
           "\"pickups\":%lu,\"taps\":%lu,\"long_presses\":%lu,\"clock_shows\":%lu,\"ignored_events\":%lu,"
           "\"motion_muted\":%s,\"touch_muted\":%s,\"last_trigger\":\"%s\",\"wifi\":%s,\"hotspot\":%s,\"radio_on\":%s,"
           "\"usb\":%s,\"charging\":%s,\"battery_pct\":%d,\"battery_mv\":%u,\"pmu_ok\":%s,"
           "\"sleep_wakes\":%lu,\"touch_wakes\":%lu,\"asleep_pct\":%.1f,\"touch_wake_muted\":%s,"
           "\"rtc_corrections\":%lu,\"rtc_drift_s\":%ld,\"reset_reason\":%d,\"free_heap\":%lu,"
           "\"wifi_saved\":%s,\"setup_window\":%s,\"night_bri\":%u}",
           boardVersion, touchOk ? "true" : "false", rtcOk ? "true" : "false", imuOk ? "true" : "false",
           realTimeValid() ? "true" : "false", (long)time(nullptr), okw::sceneName(si.scene), (int)f.screen,
           presenter.brightness(), presenter.powered() ? "true" : "false", si.ring, demoOn ? "true" : "false", ax, ay,
           az, jitter, motion.tilt(), motion.armed() ? "true" : "false", (unsigned long)pickupCount,
           (unsigned long)tapCount, (unsigned long)longCount, (unsigned long)app.clockShows,
           (unsigned long)app.mutedEvents, app.muted(okw::Source::Motion, ms) ? "true" : "false",
           app.muted(okw::Source::Touch, ms) ? "true" : "false", app.lastReason,
           WiFi.status() == WL_CONNECTED ? "true" : "false", apOn ? "true" : "false", radioOn ? "true" : "false",
           power.usb ? "true" : "false", power.charging ? "true" : "false", power.pct, power.mv,
           power.pmuOk ? "true" : "false", (unsigned long)sleepWakes, (unsigned long)gpioWakes,
           ms ? 100.0 * uptimeAsleepMs / ms : 0.0, wakeGuard.muted(ms) ? "true" : "false",
           (unsigned long)clockKeeper.corrections, clockKeeper.lastDriftS, (int)esp_reset_reason(),
           (unsigned long)ESP.getFreeHeap(), wifiSsid.length() ? "true" : "false",
           policy.setupWindowOpen(ms) ? "true" : "false", (unsigned)okw::nightBrightness(S));
  server.send(200, "application/json", j);
}

// ---- Setup / loop ----------------------------------------------------------------------------------
void setup() {
  logInit();
  setCpuFrequencyMhz(CPU_MHZ);   // Kev's battery saver: plenty for a 1 fps screen
  delay(200);
  LOGF("[boot] Ok-to-wake starting (reset reason %d)\n", (int)esp_reset_reason());
  loadSettings();
  applyTimezone();
  batteryLogBoot();

  Wire.begin(IIC_SDA, IIC_SCL);
  expanderResetPulse();

  if (pmuReader.begin()) LOGLN("[boot] battery chip ok");
  else LOGLN("[boot] battery chip NOT FOUND; treating as USB power");
  pollPower(millis(), true);

  boardVersion = BOARD_VERSION;
  if (boardVersion == 0) {
    for (int i = 0; i < 20 && !boardVersion; i++) {
      if (i2cPing(FT3168_ADDR)) boardVersion = 1;
      else if (i2cPing(CST820_ADDR)) boardVersion = 2;
      else delay(25);
    }
    if (!boardVersion) {
      boardVersion = 1;
      LOGLN("[boot] touch chip not found; assuming original board (set BOARD_VERSION=2 if yours is V2)");
    }
  }
  LOGF("[boot] board version %d\n", boardVersion);

  if (boardVersion == 2) {
    panel = new Arduino_CO5300(bus, GFX_NOT_DEFINED, 0, SCREEN_W, SCREEN_H, 16, 0, 0, 0);
    touchChip.reset(new Arduino_CST816x(iicBus, CST820_ADDR, DRIVEBUS_DEFAULT_VALUE, TP_INT, touchISR));
  } else {
    panel = new Arduino_SH8601(bus, GFX_NOT_DEFINED, 0, SCREEN_W, SCREEN_H);
    touchChip.reset(new Arduino_FT3x68(iicBus, FT3168_ADDR, DRIVEBUS_DEFAULT_VALUE, TP_INT, touchISR));
  }

  // Same order as Waveshare's examples: touch chip first, then the display.
  for (int i = 0; i < 3 && !touchOk; i++) { touchOk = touchChip->begin(); if (!touchOk) delay(200); }
  if (touchOk) {
    if (boardVersion == 2)
      touchChip->IIC_Write_Device_State(Arduino_IIC_Touch::Device::TOUCH_DEVICE_INTERRUPT_MODE,
                                        Arduino_IIC_Touch::Device_Mode::TOUCH_DEVICE_INTERRUPT_PERIODIC);
    else
      touchChip->IIC_Write_Device_State(Arduino_IIC_Touch::Device::TOUCH_POWER_MODE,
                                        Arduino_IIC_Touch::Device_Mode::TOUCH_POWER_MONITOR);
  }
  LOGF("[boot] touch %s (%s, %s mode)", touchOk ? "ok" : "NOT FOUND", boardVersion == 2 ? "CST820" : "FT3168",
       boardVersion == 2 ? "periodic interrupt" : "monitor");

  gfxCanvas = new Arduino_Canvas(SCREEN_W, SCREEN_H, panel);
  if (!gfxCanvas->begin()) LOGLN("[boot] display start failed");
  panel->setBrightness(0);
  gfxCanvas->fillScreen(0);
  gfxCanvas->flush();


  rtcOk = rtc.begin(Wire, IIC_SDA, IIC_SCL);
  LOGF("[boot] RTC %s\n", rtcOk ? "ok" : "NOT FOUND");
  rtcToSystem();

  imuOk = imu.begin(Wire, QMI_ADDR, IIC_SDA, IIC_SCL);
  if (imuOk) {
    imu.configAccelerometer(SensorQMI8658::ACC_RANGE_4G, SensorQMI8658::ACC_ODR_62_5Hz, SensorQMI8658::LPF_MODE_0);
    imu.enableAccelerometer();
  }
  LOGF("[boot] IMU %s\n", imuOk ? "ok" : "NOT FOUND");

  // Wi-Fi and the web server start from loop(), when the power policy says so.
  WiFi.mode(WIFI_OFF);

  // Watchdog: if loop() ever stops coming round for 30 s (a hung I2C bus, a
  // stuck driver), reboot. The RTC brings the right scene straight back, so a
  // freeze can't leave the moon up past wake time.
  esp_task_wdt_config_t wdt = {};
  wdt.timeout_ms = 30000;
  wdt.idle_core_mask = 0;
  wdt.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  enableLoopWDT();

  char b[40];
  okw::batterySummary(power, b, sizeof b);
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  LOGF("[boot] ready: diag %d, sleep %s, time %s (%02d:%02d:%02d %s), power %s, wifi saved %s",
       OKW_DIAG,
#ifdef OKW_NO_SLEEP
       "OFF (test build)",
#else
       "on battery only",
#endif
       realTimeValid() ? "valid" : "NOT SET", lt.tm_hour, lt.tm_min, lt.tm_sec, tzString.c_str(), b,
       wifiSsid.length() ? "yes" : "no");
  LOGF("[boot] schedule: wake %02d:%02d weekdays, %02d:%02d weekends, bed %02d:%02d, night level %d",
       S.wakeWd / 60, S.wakeWd % 60, S.wakeWe / 60, S.wakeWe % 60, S.bed / 60, S.bed % 60, (int)okw::nightBrightness(S));
}

// ---- Light sleep on battery ---------------------------------------------------------------------
// Short slices (200 ms) with the IMU left running, so picking the board up still
// shows the clock within a fraction of a second. A touch ends a slice at once
// through TP_INT; if that pin is stuck low, TouchWakeGuard stops using it.
// ---- Battery log, kept in flash so it survives the night ------------------------
// One line every BATTERY_LOG_EVERY_MS: what the battery reads and where the time
// went (asleep, or awake and why). Read it at http://oktowake.local/battery
// once the board is plugged back in.
okw::SleepLedger ledger;
uint32_t lastBatteryLog = 0;

void batteryLogLine(const char *line) {
  if (!fsOk) return;
  File f = LittleFS.open(BATTERY_LOG, FILE_APPEND);
  if (!f) return;
  f.println(line);
  bool full = f.size() > 96 * 1024;
  f.close();
  if (full) {   // keep two files at most, so the log never fills the flash
    LittleFS.remove(BATTERY_LOG_OLD);
    LittleFS.rename(BATTERY_LOG, BATTERY_LOG_OLD);
  }
}

void batteryLogBoot() {
  fsOk = LittleFS.begin(true);
  if (!fsOk) { LOGLN("[battery-log] flash file system unavailable; no battery log"); return; }
  char line[96];
  snprintf(line, sizeof line, "# boot, reset reason %d", (int)esp_reset_reason());
  batteryLogLine(line);
  batteryLogLine("time,uptime_s,battery_mv,battery_pct,usb,charging,wifi,wifi_saved,time_ok,scene,brightness,asleep_pct,"
                   "timer_wakes,touch_wakes,awake_work_s,awake_usb_s,awake_wifi_s,awake_press_s,awake_moving_s,"
                   "awake_fade_s,awake_clock_s,awake_preview_s");
}

void batteryLogTick(uint32_t ms) {
  if (ms - lastBatteryLog < BATTERY_LOG_EVERY_MS) return;
  lastBatteryLog = ms;
  char t[24] = "--";
  if (realTimeValid()) {
    time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    strftime(t, sizeof t, "%Y-%m-%d %H:%M", &lt);
  }
  uint32_t total = ledger.totalMs();
  double asleep = total ? 100.0 * ledger.asleepMs / total : 0;
  char line[320];
  int n = snprintf(line, sizeof line, "%s,%lu,%u,%d,%d,%d,%d,%d,%d,%s,%u,%.1f,%lu,%lu", t, (unsigned long)(ms / 1000),
                   power.mv, power.pct, power.usb, power.charging, radioOn, wifiSsid.length() > 0, realTimeValid(),
                   okw::sceneName(presenter.shown().scene),
                   presenter.brightness(), asleep, (unsigned long)ledger.timerWakes, (unsigned long)ledger.touchWakes);
  for (int i = 0; i < (int)okw::Blocker::kCount && n < (int)sizeof line - 12; i++)
    n += snprintf(line + n, sizeof line - n, ",%.1f", ledger.awakeMs[i] / 1000.0);
  batteryLogLine(line);
  LOGF("[battery-log] %s", line);
  ledger.reset();
}

uint32_t lastBusyMs = 0, lastSleepMark = 0;

void maybeSleep(uint32_t ms) {
  okw::SleepInputs si;
  si.onBattery = okw::onBattery(power);
  si.wifiOn = radioOn;
  si.pressing = touchTracker.pressing();
  si.moving = motion.moving();
  si.presenterSettled = presenter.brightness() == presenter.shown().brightness;
  si.screenIsScene = app.screen() == okw::Screen::Scene;
  si.previewOrDemo = demoOn || app.previewActive(ms);
  if (si.pressing || si.moving || !si.presenterSettled || !si.screenIsScene || si.previewOrDemo) lastBusyMs = ms;
  si.quietMs = ms - lastBusyMs;
  uint32_t slice = okw::planSleepMs(si);
#ifdef OKW_NO_SLEEP
  slice = 0;
#endif
  // time since the last call: awake, either doing a loop pass between sleeps or held awake
  uint32_t nowMs = millis();
  okw::Blocker why = slice ? okw::Blocker::None : okw::sleepBlocker(si);
  ledger.awakeMs[(int)why] += nowMs - lastSleepMark;
  lastSleepMark = nowMs;
  static uint32_t lastSlice = 1;
  if ((slice > 0) != (lastSlice > 0)) {
    LOGF("[sleep] %s (battery %d wifi %d pressing %d moving %d fading %d screen %d preview %d)",
         slice ? "light sleep allowed" : "staying awake", si.onBattery, si.wifiOn, si.pressing, si.moving,
         !si.presenterSettled, (int)app.screen(), si.previewOrDemo);
    lastSlice = slice;
  }
  if (!slice) {
    delay(1);
    return;
  }

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_timer_wakeup((uint64_t)slice * 1000ULL);
  bool touchWake = touchOk && wakeGuard.allowed(ms);
  if (touchWake) {
    gpio_wakeup_enable((gpio_num_t)TP_INT, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
  }
  int64_t t0 = esp_timer_get_time();
  esp_light_sleep_start();
  uint32_t slept = (uint32_t)((esp_timer_get_time() - t0) / 1000);
  uptimeAsleepMs += slept;
  ledger.asleepMs += slept;
  lastSleepMark = millis();
  sleepWakes++;
  if (touchWake) {
    // Wake-up needs a level interrupt; awake, a held finger would fire it nonstop.
    // Put the pin back to the falling-edge interrupt the touch driver set up.
    gpio_wakeup_disable((gpio_num_t)TP_INT);
    gpio_set_intr_type((gpio_num_t)TP_INT, GPIO_INTR_NEGEDGE);
  }

  // Read the sensors right away instead of waiting for the next poll interval.
  lastTouchPoll = 0;
  lastImu = 0;
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_GPIO) ledger.timerWakes++;
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO) {
    gpioWakes++;
    ledger.touchWakes++;
    DLOGF("[sleep] woken by the touch pin");
    uint32_t now = millis();
    int fingers = touchOk ? (int)touchChip->IIC_Read_Device_Value(
                                Arduino_IIC_Touch::Value_Information::TOUCH_FINGER_NUMBER)
                          : 0;
    // A reading stuck on "finger down" isn't a real touch; count it so the guard can mute the pin.
    wakeGuard.onWake(now, fingers > 0 && !touchTracker.stuck());
    if (wakeGuard.muted(now)) LOGLN("[sleep] touch pin keeps waking the board with no touch; ignoring it for 10 min");
  }
}

uint32_t lastHealthLog = 0;

void loop() {
  uint32_t ms = millis();
  pollPower(ms);
  plan = policy.tick(ms, time(nullptr), power, wifiSsid.length() > 0, realTimeValid(),
                     radioOn && WiFi.status() == WL_CONNECTED);
  applyPlan();
  if (serverStarted && radioOn) server.handleClient();
  if (apOn) dns.processNextRequest();
  wifiTick(ms);

  if (demoOn && ms - demoStartMs >= DEMO_MS) {
    demoOn = false;
    LOGLN("[demo] done");
  }
  keepClock(ms);
  app.setTimeValid(demoOn || realTimeValid());
  app.setHasSsid(wifiSsid.length() > 0);

  pollTouch(ms);
  pollMotion(ms);
  time_t now = appNow();
  app.update(ms, now);
  if (app.takeSettingsChanged()) saveSettings();
  if (app.takeWifiOpen()) {
    policy.openWifiWindow(ms);
    LOGLN("[wifi] setup screen tapped: Wi-Fi and hotspot on for 5 minutes");
  }
  if (app.takeWifiToggle()) {
    policy.toggleWifiWindow(ms);
    LOGF("[wifi] 5-minute window %s from the screen\n", policy.wifiWindowOpen(ms) ? "opened" : "closed");
  }

  okw::Frame f = app.frame(ms, now);
  logChanges(f);
  static uint8_t lastTarget = 255;
  static bool lastLit = true;
  presenter.tick(f, ms);
  if (f.brightness != lastTarget || presenter.powered() != lastLit) {
    LOGF("[panel] target brightness %u, now %u, %s", f.brightness, presenter.brightness(),
         presenter.powered() ? "lit" : "dark (black frame, brightness 0)");
    lastTarget = f.brightness;
    lastLit = presenter.powered();
  }

  // loop timing: a slow loop means missed taps
  static uint32_t loopStart = 0, worst = 0, lastTimingLog = 0;
  if (loopStart) { uint32_t d = ms - loopStart; if (d > worst) worst = d; }
  loopStart = ms;
  if (OKW_DIAG && ms - lastTimingLog >= 10000) {
    DLOGF("[loop] slowest pass in the last 10 s: %lu ms", (unsigned long)worst);
    worst = 0;
    lastTimingLog = ms;
  }

  // once a minute: one line of sensor health on the serial monitor
  if (ms - lastHealthLog > 60000) {
    lastHealthLog = ms;
    char b[40];
    okw::batterySummary(power, b, sizeof b);
    LOGF("[health] accel %.2f,%.2f,%.2f jitter %.4f g tilt %.1f armed %d | taps %lu pickups %lu clock %lu"
                  " | %s, wifi %d, asleep %.0f%%\n",
                  ax, ay, az, jitter, motion.tilt(), motion.armed(), (unsigned long)tapCount,
                  (unsigned long)pickupCount, (unsigned long)app.clockShows, b, radioOn, 100.0 * uptimeAsleepMs / ms);
  }
  batteryLogTick(ms);
  maybeSleep(ms);
}
