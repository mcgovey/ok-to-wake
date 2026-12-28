# Where the battery goes, and what "100x" can apply to

Dec 28: on battery the night light doesn't last the night. A friend of Kev's
found "a 100x optimization". This page puts numbers on each part of the board,
marks where each number comes from, and lists what the overnight log in this
build measures on the board itself. Nothing here is measured on Kev's board yet.

## Likely cause: flashing erased the saved Wi-Fi, so the radio stayed on all night

Found Dec 28 from the files and the code, not yet from Kev's board.

1. Every flash so far wrote `firmware/ok-to-wake-factory.bin` at 0x0. That image
   is one piece from 0x0 to the end of the app, and its settings area (NVS,
   0x9000 to 0xe000) is all 0xFF, so each flash erased the saved Wi-Fi, wake
   times and night brightness. `tools/check_flash_images.py` shows this from the
   bytes. True of every image since v1.
2. The clock chip (PCF85063) keeps the time through a flash, so the clock is
   valid and the light looks normal. Nothing on screen said Wi-Fi was missing.
3. With no Wi-Fi saved, main's power policy (`plan.wifi = !hasSsid || ...`)
   keeps the radio and the setup hotspot on, on battery too, for good. Radio on
   counts as "don't sleep", so the board never light-sleeps: 0% asleep over a
   simulated 12-hour night on main, against 98% in this build.
4. The radio receiving costs roughly 90 mA by Espressif's ESP32-S3 datasheet,
   plus the chip awake. At 400 mAh that's about 3 to 4 hours, which matches
   Waveshare's own "3 to 4 hours with the screen dark" figure and a battery that
   dies overnight. A flat battery would also explain the Dec 23 screen that
   wouldn't come on overnight, as well as the brightness idea.

Fixed in this build:
- **Update command that keeps settings:** `boot_app0.bin` at 0xe000 and
  `ok-to-wake-update.bin` (the app alone) at 0x10000. Neither write reaches NVS
  or the battery log. The factory image is now for a blank board only.
- **Radio on battery:** with no Wi-Fi saved or no valid time, the radio and
  hotspot run 10 minutes after power-up or unplugging, then switch off. With
  Wi-Fi saved but no time, a 20-second try once an hour. Setup stays reachable
  by plugging in, tapping the "Set me up" screen, or the Wi-Fi 5m button.
- **On screen:** the clock screen says "no Wi-Fi saved" when there's none.
- **Also found:** a touch chip stuck reporting a finger counted as a press for
  ever, which also blocked sleep (0% asleep on main in the same 12-hour test).
  It now stops counting after 30 seconds.
- **Night brightness setting** takes the panel number the brightness test
  shows (1 to 60), so the night level can be set straight from the test.

## What a night needs

| | Figure | Source |
|---|---|---|
| Battery Waveshare recommends for this board | 400 mAh (350 mAh shipped in China) | Waveshare wiki |
| Night, 7 PM to 7 AM | 12 h | schedule |
| Average current that lasts the night | about 33 mA at 400 mAh, about 25 mA with a margin | arithmetic |

Waveshare's own runtimes on that battery: about 1 hour at full brightness, 3 to
4 hours with the screen dark, about 6 hours "in full low-power scenarios"
(Waveshare wiki). That works out to roughly 400, 100 to 130, and 67 mA. So even
their low-power case is about twice what a night allows, and something besides
the chip itself is drawing tens of mA.

## By part

| Part | State | Current | Source |
|---|---|---|---|
| ESP32-S3 | awake (CPU running) | 20 to 40 mA | Espressif low-power guide |
| ESP32-S3 | light sleep | 0.24 mA | Espressif low-power guide |
| ESP32-S3 | deep sleep | 0.007 mA | Espressif low-power guide |
| ESP32-S3 Wi-Fi | radio on, receiving (hotspot running) | roughly 90 mA | Espressif ESP32-S3 datasheet; not measured on this board |
| Wake-ups, 200 ms slices (main) | 5 a second, ~4 ms awake each at ~25 mA | about 0.5 mA | estimate |
| Wake-ups, 1 s slices (this build) | 1 a second | about 0.1 mA | estimate |
| AMOLED panel and its driver chip | lit, very dim moon | unknown, likely several mA or more | estimate; the CO5300 datasheet's current table wasn't readable here |
| QMI8658 motion sensor, octal PSRAM, AXP2101, touch chip, RTC | always on | under a few mA together | estimate |
| ES8311 codec, speaker amp, SD card | not used by the firmware | unknown | not measured |

## What 100x can apply to

- **The ESP32 chip alone:** awake (about 25 mA) to light sleep (0.24 mA) is about 100x. That's very likely what a "100x" means. Main already light-sleeps on battery, but only when nothing blocks it.
- **The whole board with the moon lit:** not 100x. The panel, its driver and the always-on chips set a floor of several mA that sleeping the ESP32 can't remove.
- **The whole board with the screen off:** close to 100x is possible, but only with the display power switched off (TCA9554 pin EXIO1, `DSI_PWR_EN` on the schematic) and deep sleep. That means no lit moon at night.

The wake-up count (5 a second on main, versus once a minute in Kev's Dec 22
version) is about 300x, but by the estimate above it costs well under 1 mA.
Halving that won't save a night on its own. If the board is draining tens of mA,
something is stopping it from sleeping at all, or the panel draws more than expected.

## What would stop the board from sleeping on battery (main)

Each of these keeps the ESP32 awake (20 to 40 mA) instead of in light sleep:

1. **Wi-Fi stays on**: no Wi-Fi network saved, or the clock not valid yet. The radio and setup hotspot then stay on all night. (The likely cause above; limited to 10 minutes in this build.)
2. **USB misread**: the AXP2101 reports USB present, or the chip isn't found. Both count as plugged in.
3. **Motion, a press or a fade that never settles.** A touch reading stuck on "finger down" was one; fixed in this build. A 0.012 g noisy motion sensor holds it awake about 2 s in 4 h in the host test.
4. **The touch-interrupt pin held low**, so every sleep ends at once. The firmware stops using it after 20 such wake-ups in a minute.

## Can the motion sensor wake the board by itself?

The QMI8658 has a wake-on-motion mode. On the schematic its INT1 appears to go
to the TCA9554 expander (EXIO6), and INT2 to nothing. Neither goes directly to
an ESP32 pin that can wake it. Whether the expander's own interrupt line
reaches the ESP32 wasn't readable from the schematic text. So a motion wake
that lets the ESP32 sleep for minutes isn't available without checking that on
the board.

This build keeps pick-up working and sleeps longer once things are quiet:
200 ms slices for 10 s after any activity, then 1 s slices. A pick-up still
shows the clock within about a second. The host test measures 1.0 s.

## The overnight log (this build)

Every 5 minutes the board appends one line to `/battery.csv` in flash. It
keeps up to two files of about 96 KB each. Each line has:

- battery mV and percent, USB, charging, Wi-Fi
- scene and panel brightness
- percent of the time asleep
- timer and touch wake-ups
- seconds awake by reason: `work` (a loop pass between sleeps), `usb`, `wifi`,
  `press`, `moving`, `fade`, `clock`, `preview`

Read it at http://oktowake.local/battery once the board is plugged back in.

What the log settles:

- **Asleep under about 95% on battery:** the "awake" columns name what blocked sleep. That's the fix to make, and it's worth up to 100x on the chip.
- **Asleep above 99% and the battery still drops fast:** the panel or another always-on part is the drain. The next step is display power off in the day and a dimmer or shorter night screen, which is Kev's choice.
- **Battery mV and percent per hour:** the real average current, once we know the battery's size.
