<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Metro ESP32-P4 board support (temporary)

The Adafruit Metro ESP32-P4 isn't in a released arduino-esp32 core yet. Until it is, this folder holds the bring-up board definition:

| File | What it is |
|---|---|
| `variants/adafruit_metro_esp32p4/pins_arduino.h` | Pin map. Arduino pin numbers are the raw GPIO numbers. It also declares the SDMMC slot, the LDO_VO4 rail for GPIO39-48, and the ESP32-C6 SDIO pins. |
| `boards.local.txt` | The board's menu entry, written for core 3.3.11 (it also builds on 3.3.10). |
| `usb-full-speed.patch` | A core patch for TinyUSB *device* mode on the USB-C port. **Retro_Metro doesn't need it**: see below. |
| `install.sh` | Copies the variant and `boards.local.txt` into an installed core. |

## Install

```sh
extras/board_support/install.sh                    # newest core in ~/Library/Arduino15 (macOS)
extras/board_support/install.sh ~/.arduino15/packages/esp32/hardware/esp32/3.3.11   # Linux
```

The script adds the variant folder and `boards.local.txt` to the core. The Arduino IDE merges `boards.local.txt` with the core's own `boards.txt`, so no file the core ships is changed. Restart the IDE, then choose:

- **Board:** Adafruit Metro ESP32-P4 (Local)
- **Chip Variant:** Before v3.00. The Hydra uses v1 silicon (not the P4X) and runs at 360 MHz.
- **PSRAM:** Enabled
- **USB Mode:** Hardware CDC and JTAG (USB-C)

A core update deletes the variant folder, so run the script again after updating.

## Why not "ESP32P4 Dev Module"?

The generic variant defines `BOARD_SDMMC_POWER_PIN 45` (active LOW) and drives GPIO45 as an output. On the Metro, GPIO45 is the microSD card-detect switch. `board_config_metro_p4.h` refuses to build for any board other than the Metro for this reason.

## Why "Hardware CDC and JTAG" USB mode?

That mode puts uploads and Serial on the P4's built-in USB Serial/JTAG peripheral, on the USB-C port. The high-speed OTG controller behind the **USB-A** port then stays free for USB host, which is what the gamepads use. The TinyUSB-FS mode and its patch are only needed for USB-C *device* features (keyboard, MIDI, mass storage), which Retro_Metro doesn't use.
