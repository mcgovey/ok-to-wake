# Ok-to-wake night light

Firmware for the **Waveshare ESP32-S3-Touch-AMOLED-1.8** (1.8" 368x448 AMOLED, touch, IMU, RTC).

**In one line:** a dim red-amber moon means stay in bed, a yellow rising sun means almost time, and a green sun means ok to get up. Long-press the screen for 3 seconds (or use http://oktowake.local) to change the wake time.

![screens](preview/screens.png)

## What it does

| When | Screen | Brightness |
|---|---|---|
| Bedtime (7:00 PM) until 15 min before wake | Red-amber crescent moon | Very dim (level 3 of 10) |
| Last hour before wake | Same moon plus a ring that shrinks to nothing at wake time | Very dim |
| 15 min before wake | Yellow sun on the horizon (ring keeps shrinking) | A little brighter |
| Wake time (7:00 AM) for 60 min | Green sun | Moderate (level 5 of 10) |
| Daytime | Screen off | Off |

- **Pick it up** (or tap it): the time shows for 8 seconds, in the same dim color at night, then the screen goes back to what it was. It stays up while you're still moving it, but never more than 20 seconds. During the day it also offers **nap buttons** (1h, 1.5h, 2h).
- **Nap:** moon plus a ring that shrinks over the whole nap, then green for 20 minutes, then dark. Long-press 3 s during a nap to end it.
- **Long-press 3 s** (outside a nap): edit wake times, Mon-Fri and Sat-Sun, in 15-minute steps.
- **Burn-in protection:** the picture drifts up to 16 px, a little every 90 s. The screen is fully off in the daytime.

## How it's tested before it touches the board

All of the logic (schedule, nap, pick-up detection, touch gestures, timeouts, what's drawn, when the screen fades and turns off) lives in `lib/oktowake_core/`, which is plain C++ with no Arduino code. The board firmware (`ok_to_wake/ok_to_wake.ino`) is only glue: it reads the sensors, passes them in, and pushes the pixels out. The same core runs on your Mac in tests:

```bash
make -C test/host test      # a few seconds: 47 tests, ~600 checks
make -C test/host frames    # renders every screen and a simulated night to test/host/out/
```

It needs only a C++ compiler (Xcode's command line tools on a Mac). GitHub runs both, plus the firmware build, on every push (`.github/workflows/ci.yml`), and attaches the rendered screens and the firmware to each run.

What the tests drive, in simulated time:
- **Schedule:** exact minute boundaries on weekdays and weekends; the ring; bedtime after midnight; two weeks with exactly 4 changes a day; **both daylight-saving changes** (no dark gaps overnight, green at 7:00 local).
- **Pick-up:** 10 minutes untouched at several angles and sensor-noise levels shows the clock **zero** times; a real pick-up shows it once and the screen goes dark again; 30 knocks on the nightstand show nothing; setting it down at a new angle doesn't stick; a sensor stuck "on" can't keep the clock up (it's capped, then muted).
- **Touch:** tap shows the clock for 8 s; glitchy single reads aren't taps; a flickering touch chip can't keep the clock on; a stuck reading gives one long press and nothing else; edit screen, + and -, Done, timeout; nap buttons; ending a nap.
- **The panel:** a fake panel records what a person in the room would actually see. A full simulated day checks every minute that the daytime screen is dark and the night screen is lit.
- **Wi-Fi:** hotspot only after 3 minutes without Wi-Fi; a night without Wi-Fi doesn't change the light.
- **Battery:** Wi-Fi on when plugged in and off on battery; the daily time sync runs, times out and retries the next day; the 5-minute Wi-Fi window from the edit screen; no hotspot during a sync; a full night on battery spends ~99% of its time in light sleep and still changes scene on the minute; picking it up or tapping still works while it sleeps; a stuck touch-interrupt pin never shows the clock and gets ignored; unplugging and plugging in; the low-battery icon and battery text.

`make frames` writes these, using the firmware's real drawing code:

| File | What it shows |
|---|---|
| `screens.png` | every screen |
| `night-every-30min.png` | 6 PM to 9 AM as the panel shows it, with brightness |
| `pickup-2am.png` / `pickup-1pm.png` | picking it up and putting it back, second by second |
| `first-minutes-at-night.png` | power-on at 9 PM: old code, new code, and new code with no time yet |
| `battery-screens.png` | low battery at night, battery text on the clock, the edit screen's Wi-Fi button |
| `timeline.csv` | minute by minute: scene, brightness, panel power, ring, drift |

![a night](preview/night.png)
![pick-up at 2 AM](preview/pickup-2am.png)

### Last night's problems, on the old code and this one

`test/host/legacy_main.h` is the pick-up, touch and timeout code from main before this change, transcribed so it runs on a computer. The `last night:` tests run it next to the new code:

- **Clock instead of the red moon at power-on.** The old pick-up check started its "resting position" from a filter that assumed the board lies flat. Standing up, it saw a 67-degree tilt at boot and showed the clock: about 10 seconds with a quiet sensor, the whole two minutes with 0.012 g of vibration. Lying flat it was fine. The new code shows the moon from the first frame.
- **Screen never switching off in the day.** Same cause: with the clock stuck on, the old code kept the panel lit (600 of 600 seconds in the test). The new code: 0 seconds.
- **A tap doing nothing.** With the clock already stuck on, a tap just showed the same clock again.

![first minutes at night, old vs new](preview/first-minutes-at-night.png)

Which of these your board hit depends on how it was standing and how noisy its sensor is, which only the board can show (`/status` reports `accel_jitter_g` and `tilt_deg`).

The new detector lets the resting position drift slowly and must see the board settle before it can fire again. The clock has a hard 20-second cap, and an input that misbehaves gets muted for 10 minutes.

### Running on battery

![battery screens](preview/battery-screens.png)

When the board runs on its LiPo (USB unplugged, read from the AXP2101 battery chip):
- **Wi-Fi is off.** It comes on for a short time sync once a day (20 s timeout, then it tries again the next day), and for 5 minutes when you press **Wi-Fi 5m** on the long-press screen. Plugged in, Wi-Fi stays on as before. It also stays on until Wi-Fi is set up and the clock has the time.
- **The board light-sleeps in 200 ms slices** between loop passes, with the motion sensor still running, so picking it up shows the clock within a fraction of a second. A touch ends a slice at once through the touch chip's interrupt pin. If that pin stays low with no finger on the screen, the board stops using it for 10 minutes rather than waking nonstop.
- **CPU at 80 MHz.**
- **Clock kept on the RTC.** While it light-sleeps, the ESP32 keeps time on a rough internal oscillator. Once a minute the firmware compares it with the board's crystal RTC and corrects it if they're 2 s or more apart. A test runs a night with the internal clock 2% fast: without the correction green comes 14 minutes early; with it, within a second.
- **No time yet** (clock chip lost power, no Wi-Fi): the "Getting the time" and setup screens are amber, never white, and "Getting the time" is as dim as the night light.
- **Low battery (20% or less):** a small red battery icon in the corner of the night and wake screens; the clock screen shows the percentage, or "charging"/"USB power".
- `/status` adds `usb`, `charging`, `battery_pct`, `battery_mv`, `radio_on`, `sleep_wakes`, `touch_wakes`, `asleep_pct`, `touch_wake_muted`, `rtc_corrections` and `rtc_drift_s` (how far off the internal clock was at the last check), and `reset_reason` (8 or 6 would mean the watchdog rebooted it).

### Watchdog

If the main loop ever stops for 30 seconds (a hung sensor bus, a stuck driver), the board reboots. The time comes back from the RTC, so the right scene returns within a few seconds instead of a frozen moon staying up past wake time.

### What only the real board can show

The tests prove the logic and the pixels. They can't prove:
- that the panel's brightness and power commands do what the driver says (does level 1 show anything in a dark room, does "off" really go black),
- the real touch chip and motion sensor readings on your board,
- Wi-Fi, internet time and the RTC.
- the battery chip's readings (percent, USB, charging), the actual current draw in light sleep, and whether the touch chip pulls its interrupt pin low on a touch while the board sleeps.

For those there are two quick checks on the device:
1. **Play a whole day in 2 minutes:** a button on the settings page runs 6 PM to 6 PM on the real screen. This checks colors, brightness and fades in 2 minutes instead of a night.
2. **http://oktowake.local/status** shows live sensor readings: board version, touch/RTC/IMU found, accelerometer jitter and tilt, counts of taps, pick-ups and clock showings, the last trigger, and whether an input was muted. The serial log (`pio device monitor`) prints a line for every screen change and the reason for it, plus a health line every minute.

A full-board simulator isn't practical for this board. Wokwi (the usual ESP32 simulator) has no model of this AMOLED panel, its touch chip or its motion sensor. The host tests above cover the same logic and run in seconds.

## Flash it from your Mac

Plug the board in with a USB-C **data** cable.

**Update a board that's already set up (keeps your Wi-Fi, wake times, night brightness and battery log):**
```bash
python3 -m pip install --user esptool
python3 -m esptool --chip esp32s3 write-flash 0xe000 firmware/boot_app0.bin 0x10000 firmware/ok-to-wake-update.bin
```
This writes only the app (0x10000) and the boot selector (0xe000). Saved settings live at 0x9000 to 0xe000 and
the battery log at 0xc90000, and neither is touched. `python3 tools/check_flash_images.py` proves that from the files.

**Blank or brand-new board only (erases saved settings):**
```bash
python3 -m esptool --chip esp32s3 write-flash 0x0 firmware/ok-to-wake-factory.bin
```
The factory image includes an empty settings area, so writing it at 0x0 wipes the saved Wi-Fi, wake times and
night brightness. The clock chip keeps the time, so the light looks normal afterwards; only the clock screen's
"no Wi-Fi saved" line shows it. Use it once, then do First-time setup.

If esptool can't connect, hold **BOOT**, tap **RESET**, release BOOT, and run it again; tap RESET when it finishes.

**Build it yourself (PlatformIO):**
```bash
brew install platformio
make -C test/host test     # prove it first
pio run -t upload
pio device monitor         # watch the log
```

**Arduino IDE:** install "esp32 by Espressif Systems" 3.3.x, copy every folder in `lib/` (including `oktowake_core`) into `~/Documents/Arduino/libraries/`, open `ok_to_wake/ok_to_wake.ino`, and choose ESP32S3 Dev Module, Flash Size 16MB, PSRAM OPI, Partition Scheme 16M Flash (3MB APP/9.9MB FATFS), USB CDC On Boot Enabled.

## First-time setup

1. The screen says **Set me up**. On your phone, join **OkToWake-Setup** (password `oktowake`); the page opens (or go to http://192.168.4.1).
2. Enter your Wi-Fi and wake times, then **Save**. Saving also sets the clock from your phone.
3. The board joins your Wi-Fi, gets internet time, and turns the setup network off 2 minutes later. After that, settings are at **http://oktowake.local**.

Wi-Fi details are saved on the board, never in the source. If Wi-Fi is gone for 3 minutes, the setup network comes back so you can fix it; the light keeps working from its own clock.

On battery with no Wi-Fi saved (or no time), the setup network runs for 10 minutes after power-up or unplugging and then turns off, because the radio left on all night drains the battery in a few hours. To bring it back: plug in, tap the **Set me up** screen, or use the **Wi-Fi 5m** button on the long-press screen.

## Changing behaviour

Every default and threshold is in `lib/oktowake_core/src/okw_config.h`: schedule, brightness levels, clock timing, motion thresholds, touch timing, drift. Change one, run `make -C test/host test`, and the tests tell you what it broke before you flash.

## Layout

```
lib/oktowake_core/   all the logic and drawing, no hardware (tested on a computer)
ok_to_wake/          board glue: sensors, display, Wi-Fi, web page
test/host/           tests, fake panel, screen renderer (make test / make frames)
firmware/            ready-to-flash image
lib/*                Waveshare's bundled display, touch and sensor libraries
```

## Credits

Pins and drivers come from Waveshare's examples (github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8). `lib/` holds trimmed copies of the libraries Waveshare ships with them, each with its own license: GFX Library for Arduino (moononournation, BSD), Arduino_DriveBus (Xk_w, GPL-3.0), and SensorLib (Lewis He, MIT, with the unused Bosch sensor firmware removed).
