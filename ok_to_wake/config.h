#pragma once
// ---------------------------------------------------------------------------
// Ok-to-wake night light: defaults you might want to change.
// Most of these can also be changed later on the settings page
// (http://oktowake.local) without reflashing. Values saved there win.
// ---------------------------------------------------------------------------

// Wake times, in minutes after midnight (7 * 60 = 7:00 AM).
#define DEFAULT_WAKE_WEEKDAY   (7 * 60)        // Mon-Fri green at 7:00
#define DEFAULT_WAKE_WEEKEND   (7 * 60)        // Sat-Sun: same as weekdays unless you change it
#define DEFAULT_BEDTIME        (19 * 60)       // red-amber moon from 7:00 PM
#define DEFAULT_ALMOST_MIN     15              // yellow "almost time" this long before wake
#define DEFAULT_GREEN_MIN      60              // green stays on this long, then screen goes dark
#define DEFAULT_RING_MIN       60              // shrinking ring shows for the last hour before wake
#define DEFAULT_NAP_MIN        90              // default nap length
#define NAP_GREEN_MIN          20              // green after a nap, then back to dark
#define DEFAULT_NIGHT_LEVEL    3               // 1 (barely visible) .. 10
#define DEFAULT_WAKE_LEVEL     5               // 1 .. 10

// POSIX time zone for America/New_York (handles daylight saving).
#define DEFAULT_TZ             "EST5EDT,M3.2.0,M11.1.0"

// Setup hotspot the board makes when it has no Wi-Fi saved.
#define SETUP_AP_NAME          "OkToWake-Setup"
#define SETUP_AP_PASS          "oktowake"      // 8+ chars; only used during setup
#define MDNS_NAME              "oktowake"      // -> http://oktowake.local

// How long the clock stays up after a pick-up or a tap.
#define CLOCK_SHOW_MS          8000

// Motion: what counts as "picked up" (see README for why).
#define MOTION_TILT_DEG        20.0f           // board tilted this far from where it rested
#define MOTION_JOLT_G          0.35f           // or shaken this hard...
#define MOTION_JOLT_SAMPLES    4               // ...in at least 4 of the last 6 samples (~0.3 s at 20 Hz)
#define MOTION_COOLDOWN_MS     4000            // ignore motion briefly after the clock goes away

// Long press to edit wake times (or cancel a nap).
#define LONG_PRESS_MS          3000

// Burn-in protection: the whole picture drifts by up to this many pixels,
// moving a little every DRIFT_STEP_MS.
#define DRIFT_PX               16
#define DRIFT_STEP_MS          (90UL * 1000UL)
