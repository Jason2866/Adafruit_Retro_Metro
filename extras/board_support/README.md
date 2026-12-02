<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Metro ESP32-P4 board files for esp32 3.3.11

esp32 4.0.0 and later have the Metro built in, and the ordinary build uses that. These files are for the fast build, on **esp32 3.3.11**. 3.3.11's prebuilt libraries give the P4 a 256 KB L2 cache with 128-byte lines, against 4.0.0's 128 KB with 64-byte lines, and the emulators run at full speed on it ([DEVNOTES #83](../DEVNOTES.md)). 3.3.11 came out before the Metro's board definition did, so it's here.

| File | What it is |
|---|---|
| `variants/adafruit_metro_esp32p4/pins_arduino.h` | Pin map. Arduino pin numbers are the raw GPIO numbers. It also declares the SDMMC slot, the LDO_VO4 rail for GPIO39-48, and the ESP32-C6 SDIO pins. It's the same file 4.0.0 ships. |
| `boards.local.txt` | The board's menu entry for 3.3.11: "Adafruit Metro ESP32-P4 (3.3.11)". |
| `install.sh` | Adds the two to a 3.3.11 core. |

## With arduino-cli (the `metro_p4_fast` profile)

From the repository's top folder:

```sh
arduino-cli compile --profile metro_p4_fast examples/RetroMetro   # downloads 3.3.11, then stops: "board not found"
extras/board_support/install.sh                                    # adds the Metro to that 3.3.11
arduino-cli compile --profile metro_p4_fast examples/RetroMetro
```

arduino-cli keeps a profile's core in a folder of its own (`internal/esp32_esp32_3.3.11_*` in its data folder), not where the Arduino IDE keeps its cores, so an IDE install of 4.0.0 is left as it is. With no arguments, `install.sh` finds that folder (through `arduino-cli config get directories.data`).

On Windows, run `install.sh` from Git Bash, or copy the two files by hand: `pins_arduino.h` to `<core>/variants/adafruit_metro_esp32p4/` and `boards.local.txt` to `<core>/`.

## In the Arduino IDE

1. Install **esp32 3.3.11** from the Boards Manager (the version menu next to Install).
2. Run `extras/board_support/install.sh`. It also finds `packages/esp32/hardware/esp32/3.3.11`.
3. Restart the IDE and choose **Adafruit Metro ESP32-P4 (3.3.11)**, with Chip Variant "Before v3.00", PSRAM Enabled and USB Mode "Hardware CDC and JTAG". The partition scheme is already the 6.25 MB one.

The IDE keeps one version of a core at a time, so this replaces its 4.0.0. A core update deletes the files again; run the script after any reinstall.

## What install.sh changes

It copies the variant folder and writes `boards.local.txt`, which arduino-cli and the IDE merge with the core's `boards.txt`. No file the core ships is changed. It leaves alone any core that already has the Metro (4.0.0 and later), and any core whose `boards.local.txt` has other boards in it.

## Why not "ESP32P4 Dev Module"?

The generic variant defines `BOARD_SDMMC_POWER_PIN 45` (active LOW), and the SD_MMC library drives it as an output. On the Metro, GPIO45 is the microSD card-detect switch. `board_config_metro_p4.h` refuses to build for any board other than the Metro for this reason.

## Why "Hardware CDC and JTAG" USB mode?

That mode puts uploads and Serial on the P4's built-in USB Serial/JTAG peripheral, on the USB-C port. The high-speed OTG controller behind the **USB-A** port then stays free for USB host, which is what the gamepads use.
