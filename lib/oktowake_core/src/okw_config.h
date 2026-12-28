#pragma once
// ---------------------------------------------------------------------------
// Ok-to-wake night light: defaults and tuning. Values saved on the settings
// page (http://oktowake.local) override the schedule defaults here.
// This file is plain C++ and is shared by the board firmware and host tests.
// ---------------------------------------------------------------------------

// Schedule defaults (minutes after midnight, local time)
#define DEFAULT_WAKE_WEEKDAY   (7 * 60)   // Mon-Fri green at 7:00
#define DEFAULT_WAKE_WEEKEND   (7 * 60)   // Sat-Sun: same as weekdays unless changed
#define DEFAULT_BEDTIME        (19 * 60)  // moon from 7:00 PM
#define DEFAULT_ALMOST_MIN     15         // yellow this long before wake
#define DEFAULT_GREEN_MIN      60         // green stays on this long, then dark
#define DEFAULT_RING_MIN       60         // shrinking ring for the last hour
#define DEFAULT_NAP_MIN        90
#define NAP_GREEN_MIN          20         // green after a nap, then dark
#define DEFAULT_NIGHT_LEVEL    3          // 1..10
#define DEFAULT_WAKE_LEVEL     5          // 1..10

// POSIX time zone for America/New_York (daylight saving included)
#define DEFAULT_TZ             "EST5EDT,M3.2.0,M11.1.0"

// Setup hotspot and network name
#define SETUP_AP_NAME          "OkToWake-Setup"
#define SETUP_AP_PASS          "oktowake"
#define MDNS_NAME              "oktowake"

// Clock overlay (shown on pick-up or tap)
#define CLOCK_SHOW_MS          8000UL     // how long the clock stays after the last interaction
#define CLOCK_MAX_MS           20000UL    // hard cap per showing, even if motion keeps going
#define MOTION_COOLDOWN_MS     4000UL     // after the clock goes away, ignore motion this long

// Fault guard: if one input fires this often, it's treated as faulty and ignored for a while
#define FAULT_WINDOW_MS        120000UL   // 2 minutes
#define FAULT_MAX_EVENTS       12         // more than this many triggers in the window...
#define FAULT_MUTE_MS          600000UL   // ...mutes that input for 10 minutes
#define TOUCH_FAULT_MAX_EVENTS 30         // touch is held to a looser limit: a person tapping hard
#define TOUCH_FAULT_MUTE_MS    120000UL   // at a screen that seems dead must not get locked out for long
#define FAULT_CAP_HITS         3          // clock held to its time cap this many times...
#define FAULT_CAP_WINDOW_MS    300000UL   // ...within 5 minutes also mutes motion

// Motion ("picked up") detector
#define MOTION_TILT_DEG        20.0f      // tilt away from the resting position
#define MOTION_REARM_DEG       8.0f       // must settle back under this before it can fire again
#define MOTION_JOLT_G          0.30f      // sample-to-sample shake...
#define MOTION_JOLT_SAMPLES    5          // ...in at least 5 of the last 8 samples (~0.4 s at 20 Hz)
#define MOTION_MOVE_G          0.06f      // smaller movement that keeps the clock up while it's in hand
#define MOTION_FAST_TAU_MS     150.0f     // smoothing for "where is it pointing now"
#define MOTION_SLOW_TAU_MS     6000.0f    // resting position adapts over ~6 s
#define MOTION_QUIET_MS        1000UL     // must be quiet this long to re-arm
#define MOTION_BOOT_SETTLE_MS  3000UL     // ignore everything right after start

// Touch gestures
#define TOUCH_POLL_MS          10UL       // read the touch chip this often (Waveshare's examples: 10 ms)
#define TOUCH_CONFIRM_READS    2          // finger seen this many polls in a row before a press counts
#define TOUCH_RELEASE_MS       150UL      // no finger this long = released
#define TOUCH_TAP_MAX_MS       1000UL
#define LONG_PRESS_MS          3000UL
#define TOUCH_STUCK_MS         30000UL    // a "press" longer than this is a stuck sensor: ignore it

// Edit screen
#define EDIT_TIMEOUT_MS        20000UL
#define EDIT_STEP_MIN          15

// Burn-in protection: whole picture drifts up to this many pixels, one step per DRIFT_STEP_MS
#define DRIFT_PX               16
#define DRIFT_STEP_MS          (90UL * 1000UL)

// Brightness test (settings page): the night moon at each of these panel
// brightness values, BRIGHT_TEST_STEP_MS each, with the number on screen, so
// the lowest value the panel really shows can be read off in a dark room.
#define BRIGHT_TEST_STEP_MS    4000UL

// Preview (from the settings page)
#define PREVIEW_MS             15000UL

// Wi-Fi: offer the setup hotspot after this long without Wi-Fi; drop it this long after reconnecting
#define AP_AFTER_DOWN_MS       180000UL
#define AP_OFF_AFTER_UP_MS     120000UL

// Battery / power (from Kev's battery-first changes, 2026-12-22)
#define LOW_BATTERY_PCT        20              // low-battery icon below this %
#define WIFI_WINDOW_MS         (5UL * 60000UL) // on-demand Wi-Fi window on battery (edit screen button)
#define NTP_SYNC_INTERVAL_SEC  (24UL * 3600UL) // on battery: brief Wi-Fi time sync once a day
#define NTP_SYNC_TIMEOUT_MS    20000UL         // give up on the daily sync after this long
// On battery with no Wi-Fi saved or no valid time, the radio and setup hotspot
// run only this long after power-up or unplugging, then switch off (they used
// to stay on all night, which kept the board from ever sleeping). A tap on the
// "Set me up" screen, the edit screen's Wi-Fi button or plugging in opens it again.
#define SETUP_WINDOW_MS        (10UL * 60000UL)
#define NO_TIME_RETRY_MS       (60UL * 60000UL) // on battery, Wi-Fi saved but no time: try once an hour
#define BATTERY_POLL_MS        30000UL         // read the battery chip this often
#define CPU_MHZ                80              // plenty for this screen, saves power

// Light sleep on battery. The motion sensor has to keep being read for the
// pick-up clock to work, so the board sleeps in short slices instead of for
// minutes at a time. A touch wakes it immediately.
#define SLEEP_SLICE_MS         200UL
#define SLEEP_SLICE_LONG_MS    1000UL          // once nothing has happened for SLEEP_LONG_AFTER_MS:
#define SLEEP_LONG_AFTER_MS    10000UL         // a pick-up still shows the clock within about a second
#define BATTERY_LOG_EVERY_MS   (5UL * 60000UL) // battery log line in flash this often
#define GPIO_WAKE_FAULT_COUNT  20              // touch-pin wake-ups with no actual touch...
#define GPIO_WAKE_FAULT_WINDOW_MS 60000UL      // ...within a minute means the pin is stuck:
#define GPIO_WAKE_MUTE_MS      600000UL        // stop waking on it for 10 minutes

// Clock keeping. In light sleep the ESP32 keeps time from a rough internal
// oscillator; the RTC chip on the board has a crystal. Check against it this
// often, and correct the system clock when they differ by this much or more.
#define RTC_RESYNC_MS          60000UL          // one I2C read a minute
#define RTC_RESYNC_MIN_DRIFT_S 2
