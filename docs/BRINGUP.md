# Board bring-up: what we assume about the hardware, and how the logs check it

Dec 22: main (a84abe8) passed 47 tests on a computer and still failed on the
board: a black screen, taps that took many tries, then no response. The
computer tests model the logic, not the chips. This page lists every place the
firmware touches hardware, compares it with Waveshare's own working examples
(github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8, examples/arduino and
examples/arduino-v2), and says which log line proves or disproves each
assumption.

## Where our firmware differed from Waveshare's examples

| # | What | Waveshare's examples | Main (a84abe8) | Now | Why it matters |
|---|---|---|---|---|---|
| 1 | USB serial | `setTxTimeoutMs(0)` "to prevent debug output from blocking the sketch" | default 100 ms timeout | 0 | With USB in a Mac that isn't reading the port, each print can stall the loop for up to 2 s (20 retries x 100 ms in the core's HWCDC.cpp). Every tap logs a line, so taps would register seconds late or not at all. |
| 2 | Turning the screen off | never; only `setBrightness` | `displayOff()` (sleep-in) by day, `displayOn()` to wake | black frame at brightness 0, no sleep commands | The library's `displayOn()` sends display-on *before* sleep-out, the reverse of the usual order, and the examples never use it. If the panel ignores display-on while asleep, it stays black after wake: matches "stays black". |
| 3 | Too many taps | no limit | more than 12 taps in 2 min muted touch for 10 min | 30 taps, 2 min | Tapping a screen that seems dead quickly locked touch out: matches "then it doesn't respond". |
| 4 | Touch polling | every 10 ms | every 25 ms, needs 2 reads in a row | every 10 ms, 2 reads (20 ms) | A quick tap gave too few reads, more so with #1 slowing the loop. |
| 5 | Init order | touch chip, then display | display, then touch | touch, then display | Matches the vendor; no known effect. |
| 6 | "Getting the time" brightness (main only) | n/a | as dim as the night light | 15, amber | At night-light level it looked black in daylight, and taps can't show a clock without the time. |

Same as the examples, so not suspects: pins (QSPI 4-7/11/12, I2C 15/14, TP_INT 21),
the TCA9554 reset pulse on pins 0-2, CO5300 offsets (16,0,0,0) on V2, touch
modes (FT3168 monitor, CST820 periodic interrupt), PMU rails left at their
defaults, QMI8658 at 4 g. The examples never light-sleep, so everything under
"light sleep" below is ours alone and only runs on battery.

## Assumptions the logs must confirm

| Assumption | Log line that shows it |
|---|---|
| Which board (V1 SH8601/FT3168 or V2 CO5300/CST820) | `[boot] board version` and `[boot] touch ok (FT3168 or CST820 ...)` |
| The time is valid at boot (RTC kept it) | `[boot] ready: ... time valid` |
| USB in = not on battery (so no light sleep) | `[boot] ready: ... power USB ...`, `[sleep] staying awake (battery 0 ...)` |
| A touch shows up as finger count 1 with sane x,y | `[touch-raw] fingers 1 at x,y` |
| A short tap becomes a tap | `[touch] press started`, `[touch] tap at ...: clock shown yes` |
| Brightness commands change what you see | `[panel] target brightness 80, now ..., lit` and what you see at that moment |
| Dark really is dark | `[panel] target brightness 0 ... dark (black frame, brightness 0)` |
| The loop never stalls | `[loop] slowest pass in the last 10 s: N ms` (should stay well under 100) |
| The motion sensor is quiet when untouched | `[imu] ... jitter 0.00x` |
| Light sleep (battery only) wakes on touch | `[sleep] woken by the touch pin` |

## Capturing a log (about 2 minutes)

On your Mac, in the repo folder, with the board plugged in by a data cable:

```bash
git fetch && git checkout board-bringup
python3 -m pip install --user esptool pyserial
python3 -m esptool --chip esp32s3 write-flash 0xe000 firmware/boot_app0.bin 0x10000 firmware/ok-to-wake-diag-update.bin
python3 tools/capture_log.py
```

If esptool can't connect: hold BOOT, tap RESET, release BOOT, run it again.

With `capture_log.py` running:
1. Tap RESET on the board. Leave it alone for 30 seconds.
2. Tap the middle of the screen once. Wait 15 seconds.
3. Tap once more. Wait 15 seconds.
4. Hold your finger on the screen for 4 seconds. Wait 25 seconds.
5. Pick the board up, look at it, put it down. Wait 15 seconds.
6. Ctrl-C, and send the `okw-log-....txt` file. Also say what you saw at each step.

(Dec 28: this used to flash the factory image at 0x0, which erased the saved Wi-Fi
and settings each time. The update image above leaves them alone; see README.)

For a battery test later: flash `firmware/ok-to-wake-diag-nosleep-update.bin`
the same way to see whether light sleep is the problem, then unplug. The log
then lives on the board: plug back in within a few minutes and open
http://oktowake.local/log while Wi-Fi is on, or capture over USB as above.

## Checklist before calling it ready (from Kev's logs, not from the computer)

- [ ] Boots to the red moon at night, or dark in the day, with no clock
- [ ] A tap shows the clock and it goes away 8 s later
- [ ] A 3 s hold opens the wake-time screen, which closes on Done or after 20 s
- [ ] Picking it up shows the clock once
- [ ] Goes dark on time and turns green at the wake time
- [ ] Works the same on battery
