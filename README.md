# Ok-to-wake night light

Firmware for the **Waveshare ESP32-S3-Touch-AMOLED-1.8** (1.8" 368x448 AMOLED, touch, IMU, RTC).

**In one line:** a dim red-amber moon means stay in bed, a yellow rising sun means almost time, and a green sun means ok to get up; change the wake time by long-pressing the screen for 3 seconds, or at http://oktowake.local.

![screens](preview/screens.png)

## What it does

| When | Screen | Brightness |
|---|---|---|
| Bedtime (7:00 PM) until 15 min before wake | Red-amber crescent moon | Very dim (level 3 of 10) |
| Last hour before wake | Same moon plus a ring that shrinks to nothing at wake time | Very dim |
| 15 min before wake | Yellow sun on the horizon (ring keeps shrinking) | A little brighter |
| Wake time (7:00 AM) for 60 min | Green sun | Moderate (level 5 of 10) |
| Daytime | Screen off (AMOLED black = pixels off) | Off |

- **Pick it up** (or tap it): the time shows for 8 seconds, in the same dim color at night. During the day it also shows **nap buttons** (1h, 1.5h, 2h).
- **Nap:** moon plus a ring that shrinks over the whole nap, then green for 20 minutes, then dark. Long-press 3 s during a nap to end it. You can also start or end a nap from the web page.
- **Long-press 3 s** (outside a nap): edit wake times, Mon-Fri and Sat-Sun, in 15-minute steps. Tap Done, or it saves itself after 20 s.
- **Burn-in protection:** the whole picture drifts up to 16 px, moving a little every 90 s, so no pixel stays lit in one place all night. The screen is fully off in the daytime.
- Brightness changes fade in and out over about a second rather than snapping.

Weekend wake defaults to the same time as weekdays, so it does nothing unless you change Sat-Sun.

## Flash it from your Mac

Plug the board into the Mac with a USB-C **data** cable.

### Option A: flash the ready-made image (quickest, no build)

```bash
cd ok-to-wake/firmware
python3 -m pip install --user esptool        # or: brew install esptool
python3 -m esptool --chip esp32s3 write-flash 0x0 ok-to-wake-factory.bin
```

esptool finds the port by itself (it shows up as `/dev/cu.usbmodem...`). If it can't connect, hold **BOOT**, tap **RESET**, release BOOT, and run it again; then tap RESET once it finishes. Older esptool versions spell the command `write_flash`.

### Option B: build and flash with PlatformIO (to change the code)

```bash
brew install platformio
cd ok-to-wake
pio run -t upload          # first run downloads the ESP32 toolchain (a few hundred MB)
pio device monitor         # optional: see the startup log at 115200 baud
```

`platformio.ini` uses Arduino-ESP32 core 3.3.11 (the version Waveshare's own CI builds with) through the pioarduino platform, the 16 MB flash / 8 MB octal PSRAM board profile, and the bundled libraries in `lib/`.

### Option C: Arduino IDE

Install "esp32 by Espressif Systems" 3.3.x in Boards Manager, copy the folders in `lib/` into `~/Documents/Arduino/libraries/`, open `ok_to_wake/ok_to_wake.ino`, then set Board: ESP32S3 Dev Module, Flash Size: 16MB, PSRAM: OPI PSRAM, Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS), USB CDC On Boot: Enabled.

## First-time setup (Wi-Fi and wake time)

Wi-Fi details are never in the source code. They're saved on the board.

1. After flashing, the screen says **Set me up**.
2. On your phone, join the Wi-Fi network **OkToWake-Setup** (password `oktowake`). The settings page should pop up; if not, open http://192.168.4.1.
3. Enter your home Wi-Fi name and password, the wake times and bedtime, then **Save**. Saving also sets the clock from your phone, so it works right away.
4. The board joins your Wi-Fi, gets the exact time from the internet, and turns the setup network off about 2 minutes later. Rejoin your home Wi-Fi on the phone.
5. From then on the settings page is at **http://oktowake.local** on your home network. It also has **Preview** buttons that show each color for 15 seconds, which is the easiest way to pick brightness in her room at night.

If the board can't reach your Wi-Fi for 3 minutes, it turns the setup network back on so you can fix it. The night light keeps working the whole time.

## Time keeping

- Time comes from the internet (NTP) every hour, in New York time with daylight saving handled (`EST5EDT,M3.2.0,M11.1.0`, changeable on the page).
- Every successful sync is also written to the on-board PCF85063 clock chip (stored as UTC), and the board reads it at startup, so a Wi-Fi outage doesn't matter.
- Waveshare describes the clock chip as backed by the board's battery, so it should keep time through a power cut when a LiPo is plugged into the battery connector. Without one, after a power cut it shows "Getting the time..." (very dim) until Wi-Fi is back, which takes a few seconds.

## The "picked up" threshold

The motion sensor is read 20 times a second. The time shows when either:

- the board is **tilted more than 20 degrees** from how it was resting (lifting it to look at it always does this), or
- it's **shaken harder than 0.35 g in at least 4 of the last 6 readings** (about a third of a second of real handling).

A knock on the nightstand is a spike lasting one or two readings and doesn't tilt the board, so it's ignored. After the board sits still for 2 seconds in a new position, that becomes its new resting position, so setting it down at an angle won't keep the clock on. There's a 4-second pause after the clock goes away before motion can bring it back. All of these are in `ok_to_wake/config.h`.

## Changing defaults in code

`ok_to_wake/config.h` has every default: wake times, bedtime, how early yellow starts, how long green stays, ring length, nap length, brightness levels, the setup network name and password, the motion thresholds and the drift amount. Anything saved on the web page overrides these.

## Board versions

Waveshare sells two versions of this board: the original (SH8601 display, FT3168 touch) and V2 (CO5300 display, CST820 touch). The firmware tells them apart at startup from the touch chip's I2C address and uses the right display driver. If it ever guesses wrong, set `-DBOARD_VERSION=1` or `=2` in `platformio.ini`. The startup log prints which one it found.

## What has and hasn't been tested

- It **compiles** for this board with Arduino-ESP32 3.3.11 (about 1.1 MB, 17% of the app space), and the ready-made image comes from that build.
- The screens were drawn offline with the firmware's own drawing code (pictures above), and the schedule logic was checked minute by minute across a weekday, a weekend day and a nap.
- It has **not run on real hardware**. Things to check on first boot, in this order: the startup log shows the board version, `Touch ok`, `RTC ok` and `IMU ok`; taps land where you touch; the lowest night brightness is still visible in a dark room (if level 1 shows nothing, use 2 or 3); picking it up shows the time and a knock on the table doesn't.

## Credits

Pins and drivers come from Waveshare's examples (github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8). `lib/` holds trimmed copies of the libraries Waveshare ships with them, each with its own license: GFX Library for Arduino (moononournation, BSD), Arduino_DriveBus (Xk_w, GPL-3.0), and SensorLib (Lewis He, MIT, with the unused Bosch sensor firmware removed).
