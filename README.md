<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Retro_Metro

A multi-system retro game console with an EmulationStation-style launcher, for the Espressif ESP32-P4-Function-EV-Board and Adafruit Metro ESP32-P4 Hydra, in Arduino.

Games come from a microSD card laid out like RetroPie's, with box art, screenshots and game details, which the console can also scrape over Wi-Fi. USB gamepads plug into the USB-A port. The launcher has themes, favorites, sorting, folders, save states, bezels around the game, and a web page for copying files to the card from a computer.

**Systems:** NES, Super Nintendo, Game Boy, Game Boy Color, Sega Genesis / Mega Drive, Master System, Game Gear, PC Engine / TurboGrafx-16, Atari 2600, and six arcade games (Pac-Man, Ms. Pac-Man, Galaga, Donkey Kong, BurgerTime, Space Invaders) from MAME ROM sets.

## Hardware

Supported boards:
- **Espressif ESP32-P4-Function-EV-Board** (pioarduino environment `esp32_p4_ev`):
  - Bundled 7" 1024x600 MIPI-DSI display (EK79007, scaled from 1280x720 via PPA)
  - Onboard ES8311 audio codec + NS4150B speaker amplifier (MCLK 13, BCLK 12, LRC 10, DOUT 9, PA_CTRL 53)
  - Onboard microSD slot (4-bit SDMMC slot 0, power on GPIO 45)
  - Onboard ESP32-C6-MINI-1 Wi-Fi via ESP-Hosted (SDIO)
  - USB 2.0 High-Speed OTG port for USB gamepads
- **Adafruit Metro ESP32-P4 Hydra** (supported by the release firmware from Adafruit):
  - Raspberry Pi Touch Display 2 on the DSI connector
  - A microSD card (FAT32)
  - USB gamepads: DualShock 4, Xbox-style (XInput, including 8BitDo's 2.4 GHz receivers in X mode), Retro-Bit and many generic USB pads
  - Sound: a MAX98357 I2S amplifier and speaker on D2/D3/D4

## Installing

Two ways, from simplest:

| Method | You need |
|---|---|
| [Flash the release](#flash-the-release) | Chrome or Firefox |
| [Build with pioarduino](#build-it) | pioarduino |

### Flash the release

1. Download `RetroMetro-<version>.bin` from the [Releases](https://github.com/adafruit/Adafruit_Retro_Metro/releases) page.
2. Plug the Metro into your computer by its USB-C port, with a data cable.
3. Put it in its ROM bootloader: hold **BOOT**, press and release **RESET**, then let go of BOOT. No drive appears; that's normal.
4. Open [Adafruit WebSerial ESPTool](https://adafruit.github.io/Adafruit_WebSerial_ESPTool/) in Chrome or Firefox, click **Connect** and pick the Metro's port.
5. Choose the `.bin` file, leave its offset at **0**, and click **Program**. You don't need to Erase first.
6. When it's done, press **RESET**. Then set up [the SD card](#the-sd-card).

This replaces the TinyUF2 bootloader the Metro ships with (the firmware is too big for it). The guide's [Factory Reset](https://learn.adafruit.com/adafruit-metro-esp32-p4-hydra/factory-reset) page puts it back.

The release is for the Metro ESP32-P4 Hydra boards so far, whose chips are older than revision 3.00.

### Build it

The pioarduino configuration targets the Espressif ESP32-P4-Function-EV-Board by default. Build and upload with:

```sh
pio run -e esp32_p4_ev
pio run -e esp32_p4_ev -t upload
```

The alternate `esp32_p4` environment selects the generic Espressif P4 board:

```sh
pio run -e esp32_p4
```

## The SD card

See [`extras/SD_CARD_LAYOUT.md`](extras/SD_CARD_LAYOUT.md): one folder per system under `/roms` (`nes`, `snes`, `gb`, `megadrive`, `arcade`, ...) with RetroPie's names and `gamelist.xml`, so RetroPie and Skyscraper folders copy straight over. The console keeps its settings, saves and a cache in `/retro_metro`.

After adding games, art, themes or bezels, **prepare the card on a computer**. It converts pictures in seconds that the board would convert slowly, or not at all:

```sh
extras/tools/launcher_host/build.sh
extras/tools/launcher_host/launcher_host /Volumes/<card> --prepare
```

`launcher_host` is also a preview of the console on a computer (macOS, SDL2): the same launcher and emulators, played with the keyboard or a gamepad.

## Themes

The launcher has a built-in look. More themes go in `/themes` on the card; pick one under START > User interface settings > Theme.

- **Desk of Ladyada** is included, in [`extras/themes/`](extras/themes). Copy its folder to `/themes/` on the card. It has an animated splash, a panning city and a mascot.
- **EmulationStation and Batocera themes** (Carbon, Pixel, Art Book Next, ...) convert with `extras/tools/theme_convert.py`. See [Themes](extras/SD_CARD_LAYOUT.md#themes) in `SD_CARD_LAYOUT.md`.
- **Making your own:** [`extras/THEMES.md`](extras/THEMES.md) covers every file and setting, and how to keep a theme fast on the board.

## Bezels

Artwork around the game, in Batocera's "decorations" layout, in `/bezels` on the card. None are included. Batocera sets copy straight over, and [The Bezel Project](https://github.com/thebezelproject)'s RetroPie packs convert with `extras/tools/bezel_convert.py`, which picks the bezels for the games on your card. See [Bezels](extras/SD_CARD_LAYOUT.md#bezels) in `SD_CARD_LAYOUT.md`.

## Layout

```
src/Retro_Metro.h              umbrella header; every sketch includes it first
src/hal/                       board-agnostic contracts (display, storage, input, audio, network)
src/boards/metro_p4/           the Metro ESP32-P4's implementation
src/machines/<system>/         each system; core/ holds its vendored emulator (see its VENDORED.md)
src/cpu/                       CPU cores for the arcade machines
src/launcher/                  the launcher (LVGL)
src/catalog/ src/net/ ...      the card scan, Wi-Fi, scraper, web page, settings
examples/RetroMetro/           the console
examples/SelfTest/             one sketch per part
extras/tools/                  computer tools: preview, card preparation, theme and bezel converters, release_bin.sh
extras/themes/                 themes to copy to the card
extras/DEVNOTES.md             numbered notes on what we found and why things are the way they are
retro_metro_plan.md            the plan: what's done and what's next
```

## Licenses

The library's own code is MIT. Licensing is per file, recorded with [REUSE](https://reuse.software) in [`REUSE.toml`](REUSE.toml) and file headers, with the license texts in [`LICENSES/`](LICENSES). The exceptions:

- **The emulators keep their own licenses.** NES (nofrendo), Game Boy (gnuboy), PC Engine (PCE-GO) and Atari 2600 (Stella): GPL-2.0-only. Master System / Game Gear (SMS Plus): GPL-2.0-or-later, with an MIT Z80. Genesis (GwENESIS): GPL-3.0-or-later, with the Musashi 68000 and Marat Fayzullin's Z80 under **non-commercial** terms. SNES (snes9x): the **non-commercial** Snes9x license. Each core's `VENDORED.md` says where it came from and what was changed. Because of the non-commercial parts, don't sell anything with this firmware on it.
- `src/boards/metro_p4/pi_display2/pi_display2_init_tables.h` is GPL-2.0-only: panel register values from the Raspberry Pi Linux driver.
- The launcher's fonts are OFL-1.1 and Bitstream-Vera.
- The board files in `extras/board_support/` (the variant and `boards.local.txt`) are LGPL-2.1-or-later, like arduino-esp32 they belong to.

Games, BIOS files, scraped art, converted themes and bezel art are not included and keep their own terms.
