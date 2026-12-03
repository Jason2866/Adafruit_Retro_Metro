<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Retro_Metro DEVNOTES

A numbered record of what we found and why, in the style of Adafruit_Arcade_Machines' DEVNOTES. Add an entry for each hardware finding. Don't renumber existing entries.

## #1 Arduino-ESP32's prebuilt P4 libraries already have what we need (2026-11-13)

arduino-esp32 3.3.10 ships two P4 builds: `esp32p4-libs` (v3 silicon) and `esp32p4_es-libs` (pre-v3 silicon, the Hydra's). Both are built on ESP-IDF v5.5.4. The `esp32p4_es` sdkconfig has:

- `CONFIG_USB_HOST_HUBS_SUPPORTED=y` and `CONFIG_USB_HOST_HUB_MULTI_LEVEL=y`
- `CONFIG_ESP_HOSTED_ENABLED=y` (C6 over SDIO)
- the esp_lcd MIPI-DSI driver, the PPA, the JPEG decoder
- PSRAM at 200 MHz, CPU at 360 MHz

So the project needs no sdkconfig changes. giltal/ESP32_P4_Launcher pins IDF v5.5.6, close enough that its drivers and cores port directly.

## #2 The generic P4 board drives the Metro's card-detect pin (2026-11-13)

`variants/esp32p4/pins_arduino.h` (ESP32P4 Dev Module, i.e. Espressif's Function EV board) defines `BOARD_SDMMC_POWER_PIN 45` / `BOARD_SDMMC_POWER_ON_LEVEL LOW`. `SD_MMC.begin()` therefore sets GPIO45 to OUTPUT LOW. On the Metro, GPIO45 is the card-detect switch. The library `#error`s on any board other than `ARDUINO_ADAFRUIT_METRO_ESP32P4`.

## #3 Raspberry Pi Touch Display 2: reset and backlight go through an MCU, not GPIOs (2026-11-13)

Source: raspberrypi/linux rpi-6.12.y, `drivers/regulator/rpi-panel-v2-regulator.c`, `drivers/gpu/drm/panel/panel-ilitek-ili9881c.c`, `overlays/vc4-kms-dsi-ili9881-{5,7}inch-overlay.dts`.

- Panel: ILI9881C, 720x1280, **2 lanes**, RGB888, video mode, non-burst (`MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_LPM`)
- Display MCU at I2C **0x45**. Registers: `REG_ID` 0x01, `REG_POWERON` 0x02 (bit0 = LCD reset released, bit1 = touch power), `REG_PWM` 0x03 (bit7 = enable, bits 4..0 = level)
  - `REG_ID` low nibble: 0x01/0x04 = 7", 0x08/0x09 = 5", 0x0A = 10.1"
  - Reads use a stop between the register write and the read, with a 5-10 ms wait
- Touch: GT911 at **0x5D**, powered through `REG_POWERON` bit1, with a 50 ms startup delay
- Linux power-up: reset asserted 20 ms, released 20 ms, page tables, page 0, TE on (0x35 0x00), sleep out (0x11), 120 ms, display on (0x29)
- Timings (front/sync/back):
  - 7": H 239/33/50, V 20/2/30
  - 5": H 110/2/105, V 100/2/100
  - Both 83.33 MHz

The Metro's DSI GPIOs (19 backlight, 20 reset) aren't used with this display.

The init tables are GPL-2.0 (from the kernel), so they live alone in `pi_display2_init_tables.h`. Regenerate them with `extras/tools/gen_pi_display2_tables.py`.

## #4 DSI clocking choices (2026-11-13), not yet confirmed on hardware

- **DPI pixel clock:** divided from PLL_F240M, so 83.33 MHz isn't reachable. We use 80 MHz, which gives about 57.6 Hz on the 7" and 56.5 Hz on the 5".
- **Lane rate:** 1000 Mbps (80 MHz x 16 bpp / 2 lanes = 640 Mbps of pixel data on the 5"; 960 at 24 bpp on the 7").
- **PHY PLL reference:** pre-v3 silicon must use `MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT_LEGACY` (PLL_F20M). This is selected on `CONFIG_ESP32P4_SELECTS_REV_LESS_V3`.
- **Framebuffer:** RGB565 in PSRAM (1.8 MB). On the wire: RGB565 for the 5", RGB888 for the 7" (see #6).
- **ASSUMPTION:** D-PHY power comes from LDO_VO3 at 2.5 V, as in Espressif's reference design. This needs checking against the Metro schematic. If the DSI bus creates fine but the screen stays black, suspect this first.

## #5 Card-detect polarity: unknown (2026-11-13)

GPIO45 is read with the internal pull-up. `sd_selftest` stage 1 prints the level live while you pull the card and re-insert it. Record the "inserted" level here and as `METRO_P4_SD_DETECT_INSERTED_LEVEL` in `board_config_metro_p4.h`.

## #6 A working CircuitPython driver confirms the display setup; output is 16-bit (2026-11-13)

The Metro arrived running CircuitPython 11.0.0-alpha.2 (board ID `adafruit_metro_esp32p4`), with ladyada's `raspberry_pi_touch_display_2.py` driving the display. That driver independently uses the same values we took from the kernel:

- MCU at 0x45, read with a STOP and a 5 ms wait
- `REG_PWM` 0 and `REG_POWERON` 0, wait 20 ms, create the DSI bus, then `REG_POWERON` 3 (LCD run + touch power), wait 20 ms, then the panel init and video
- 2 lanes at 1 Gbps, and the same 5"/7" timings at 83.33 MHz
- Its backlight setting is `REG_PWM` 0x88, which is enable plus level 8 of 31

Its demo uses `color_depth=16` with the comment that 16-bit color keeps the DSI link within its bandwidth. Per John's hardware testing, **that applies to the 5"; the 7" works at 24-bit.** So the output format depends on the panel: RGB565 for the 5" and RGB888 for the 7". The framebuffer is RGB565 for both. The 7" at 24-bit hasn't been tested in Arduino yet.

## #7 display_selftest passes on the 5" Pi Touch Display 2 (2026-11-13)

First Arduino flash of the Metro, with the 5" display attached:

- **I2C:** the scan found 0x45 (display MCU) and 0x5D (GT911)
- **Bring-up:** the 5" was detected from `REG_ID` and came up in 228 ms. The color bars, solid R/G/B/W, the full white border and the gray ramp all looked correct (confirmed by eye). So LDO_VO3 at 2.5 V for the D-PHY (the #4 assumption) is right, and RGB565 at 80 MHz / 1000 Mbps works.
- **Full-screen CPU fill plus cache flush:** 18.75 ms (53 per second) for 720x1280
- **Touch:** the GT911 reports native coordinates across the whole panel

**Landscape orientation:** with the display the way it will be used, the native **top-right** corner (green) is at the viewer's top-left. A landscape pixel (u, v), with u 0..1279 and v 0..719, therefore maps to native (x = 719 - v, y = u). That's a 90-degree rotation, the same as CircuitPython's `rotation=90` default in the reference driver. It sets the PPA rotation, and it is the transform that maps touch points into landscape.

**Flashing quirk:** esptool's "Hard resetting via RTS" leaves this board in the ROM bootloader. A `--before no-reset` connect afterwards still reaches the ROM. **Press RESET once after each upload.** The first upload from CircuitPython also needed BOOT+RESET by hand, because CircuitPython owns the USB-C port and doesn't expose the USB Serial/JTAG reset.

## #8 sd_selftest passes; card detect is active LOW; 40 MHz works (2026-11-13)

Card: 64 GB SDXC (60,350 MB, exFAT or FAT32 as formatted), run twice.

- **Card detect (GPIO45 with the internal pull-up):** LOW while the card is in, HIGH when removed (0 -> 1 at removal, 1 -> 0 at re-insertion). `METRO_P4_SD_DETECT_INSERTED_LEVEL` is 0.
- **4-bit mount:** works at both 20 MHz (the variant's default) and 40 MHz, and the 4 MB write/verify passes byte for byte at both

| Bus | Write | Read + verify |
|---|---|---|
| 20 MHz | 6.7-6.9 MB/s | 2.3 MB/s |
| 40 MHz | 10.4-10.6 MB/s | 2.7 MB/s |

- **Reads are much slower than writes**, and 40 MHz barely helps them. That suggests the read path, which is Arduino `File.read()` through VFS/stdio in 32 KB chunks, rather than the bus. It's worth timing a raw `read()` on the fd, or `fread` with `setvbuf(NULL, _IONBF)`, before ROM loading. As it stands, a 4 MB ROM takes about 1.5 s.
- **The card already holds another frontend's layout:**
  - `/roms/{NES,SNES,GB,Genesis,doom,...}`, plus split folders such as `GBC_A-L`, `GBC_M-Z`, `MS_1 US - A-Z` and `TurboGrafx-16 - A-Z`
  - `/emu`, `/SAVES`, `/firmware/flasher.json`, and `settings_<SYS>.dat` at the root
  - macOS `._*` AppleDouble files and `.DS_Store` everywhere

  The ROM scanner must skip `._*` and dotfiles, match system folders by name case-insensitively, and allow several folders per system.

## #10 The test card (RETMET1) is now in the RetroPie layout (2026-11-13)

The card was moved from a pico-InfoNES / pico-Boot setup to `extras/SD_CARD_LAYOUT.md`. All 709 game files were kept:

| Folder | Files |
|---|---|
| `nes` | 3 |
| `snes` | 8, plus the "Top 11 Shoot 'Em Ups" subfolder (19 `.sfc` total) |
| `gb` | 3 |
| `gbc` | 448 (A-L and M-Z merged, no name clashes) |
| `mastersystem` | 119 |
| `megadrive` | 1, plus the "Top 3" subfolder (20 `.md` total) |
| `pcengine` | 96 |
| `ports/doom` | 1 |

pico-InfoNES's own files (`emu/`, `SAVES/`, `firmware/`, `flasher.json`, `settings_*.dat`) are in `/_picoinfones_old`. The AppleDouble files were removed with `dot_clean`.

Two findings for the loaders:
- **The GB ROMs are `.zip`.** We need zip support (single-file archives, inflated into PSRAM), or the guide tells people to unzip.
- **`ports/doom/doom.whd`** is rp2040-doom's compressed WHD format, not a WAD. PrBoom needs `doom1.wad` (the shareware WAD).

On FAT32, changing only the case of a name (`NES` -> `nes`) needs a rename through a temporary name.

## #11 usb_gamepad_selftest passes with a DualShock 4, plugged in directly (2026-11-13)

- **USB-A power:** GPIO14 HIGH turns it on (the assumption in `gamepad_metro_p4.cpp` was right).
- **Enumeration:** `054C:05C4` "Sony Computer Entertainment" / "Wireless Controller", full speed, on the high-speed OTG controller with `peripheral_map = 0`. HID interface 0, interrupt IN EP 0x84, 64-byte packets.
- **Report descriptor:** read in full, 499 bytes, through our own GET_DESCRIPTOR control transfer. On the Fruit Jam, TinyUSB's 256-byte enumeration buffer couldn't do this. `CONFIG_USB_HOST_CONTROL_TRANSFER_MAX_SIZE=256` only limits the host library's internal enumeration transfers, not transfers a client allocates for itself.
- **Decoding:** the vendored Arcade Machines decoder maps every button correctly:
  - Cross/Circle/Square/Triangle = SOUTH/EAST/WEST/NORTH
  - all 8 D-pad directions, L1 R1 L2 R2, Share = SELECT, Options = START, PS = HOME, the touchpad click, L3, R3
  - the left stick also produces the 8 directions
- **Report rate:** 250 reports/s. At rest the sticks read about (127-129, 128-132), and L2/R2 analog is 0.
- **Hot-plug:** unplugging releases player 1. Plugging back in enumerates as addr 2 and takes player 1 again. ESP-IDF logs two errors at the unplug (`USB HOST: Enqueue URB error: ESP_ERR_INVALID_STATE`, `EP command error: ESP_ERR_INVALID_STATE`). They're harmless, but they come from our teardown: an IN transfer resubmitted after an error status, and halting the endpoint of a device that is already gone. To clean up later.
- **Light bar:** it pulses slowly because nothing sends the DS4 an output report. Report 0x05 sets the light bar color, which could show the player number.

## #12 Retro-Bit Genesis 6-button pad works through the existing table entry (2026-11-13)

- **Enumeration:** `0F0D:00C1` "SWITCH CO.,LTD." / "Pro Controller", full speed, HID interface 0, EP 0x81, 64-byte packets. It reports **the same VID:PID as the Retro-bit 8-button pad** already in the decoder's table (0F0D is HORI's vendor ID), so it's matched by ID, and its 80-byte report descriptor is parsed as generic HID.
- **Mapping:** every button lands on the table's mapping. The buttons were pressed in a fixed order, so each log line could be matched to the physical button:

| Pad button | Standard position |
|---|---|
| A, B, C | WEST, SOUTH, EAST |
| X, Y, Z | L1, NORTH, R1 |
| Start | START |
| Mode | SELECT |

  The D-pad (all 4 directions, plus the diagonal tested) comes through the X/Y axes. The hat field stays at 0x0F (centred), as the Arcade Machines DEVNOTES describe.
- **Report rate:** 100 reports/s. The 8-byte report reads `buttons-lo buttons-hi hat X Y Z Rz 00`.
- **For the Genesis core's input mapping:** WEST=A, SOUTH=B, EAST=C, L1=X, NORTH=Y, R1=Z, START=Start, SELECT=Mode. On this pad that puts each Genesis button on its own label.

**Serial output stalls the loop when no host is reading.** Between serial captures, one per-second line showed "4398 reports/s": the sketch's `loop()` had blocked in `Serial.printf` on the USB Serial/JTAG port, and the next delta covered about 17 s. The USB task kept receiving reports the whole time, so input itself wasn't affected. The real firmware must not print from the game loop, or should set `Serial.setTxTimeoutMs(0)`, so that an unread serial port can never stall a frame.

## #13 Hubs and current draw: one board failed during a hub test (2026-11-13)

Test with hubs, but be careful with current draw on unpowered hubs. One Metro failed during the first hub test, an **unpowered** hub ([Adafruit 2998](https://www.adafruit.com/product/2998)) on USB-A with a DualShock 4 charging its battery from it and a second pad, and afterwards drew too much current on USB-C. It may have been caused by the hub load; that's not certain. Since then, hub tests use a **powered** hub, and no battery-charging pads on an unpowered one.

Software side: before the failure, a Genesis pad unplugged mid-test logged `EP command error: ESP_ERR_INVALID_STATE` during our teardown, and nothing plugged in afterwards enumerated. ESP-IDF only frees a gone device, and only then lets its port enumerate the next one, once every client has closed it, so a stalled teardown leaves the port dead. The teardown now times out, logs each step, and tracks the device count (`gamepad_metro_p4.cpp`), and serial output can't stall the loop (`Serial.setTxTimeoutMs(0)`, #12).

## #15 Game catalog: scanner and gamelist.xml reader (2026-11-16)

`src/catalog/` is board-agnostic: POSIX `opendir`/`readdir` and stdio only, which ESP-IDF's FAT VFS provides under `/sdcard`. So the same code runs in `extras/tools/catalog_host`, against a fixture card it builds itself (`--test`) or a real card mounted on the Mac. The rules are in `extras/SD_CARD_LAYOUT.md`.

- **Memory:** strings and the final entry arrays live in a 32 KB-block arena. The prebuilt core's sdkconfig has `CONFIG_SPIRAM_USE_MALLOC=y` with `SPIRAM_MALLOC_ALWAYSINTERNAL=4096`, so any malloc over 4 KB goes to PSRAM first. The catalog therefore stays out of internal RAM without needing `heap_caps_*`, and the host build is unchanged.
- **gamelist.xml is streamed** (4 KB reads, about 6 KB of parser state on the heap), never loaded whole. Descriptions are capped at 2048 bytes and cut on a UTF-8 boundary.
- **No `stat()` per file.** `d_type` from `readdir` tells files from folders (the IDF FAT VFS fills it in). Calling `stat()` on FAT means a directory lookup for every file, which is quadratic in folder size. File sizes aren't needed until a game is loaded.
- **Host results:**
  - `--test`: 102/102 checks pass under ASan and UBSan.
  - RETMET1 (read-only): 708 games in 7 systems, 184 KB of catalog, 68 ms on the Mac.
  - `ports/doom/doom.whd` is reported as "0 games: none of its 1 files end in .wad", as expected.
- **Board:** `catalog_selftest` compiles cleanly (491 KB). It hasn't run yet because the board is down (#13). It will measure the first and second (cached) scan times and free internal RAM and PSRAM.

## #16 Real Skyscraper output on RETMET1/roms/nes (2026-11-16)

Built Gemba/skyscraper c253bfe on macOS against Homebrew `qtbase` 6.12. It was installed under a scratch prefix and run with a scratch `HOME`, so `~/.skyscraper` was not touched. ScreenScraper without an account found all 3 NES games, at 100% match (9990 requests/day remaining).

- **First pass, default flags:** the gamelist has absolute Mac paths (`/Volumes/RETMET1/roms/nes/...`), names keep "(USA)", self-closing `<thumbnail/>`, `<texture/>` and `<video/>`, `&apos;` in genres, and an extra `<kidgame>` tag. The default artwork.xml writes only a 640x480 *composite* screenshot plus a wheel-as-marquee, with no separate cover. Our reader matched 3/3 entries anyway and mapped the art through `/roms/`.
- **Second pass, the recommended command (SD_CARD_LAYOUT.md):**
  - `--flags relative,nobrackets` gives `./` paths and clean names.
  - `extras/skyscraper/artwork.xml` gives covers 263x360, screenshots 512x448/480, and logos 400 wide.
  - Total 608 KB of media for 3 games, roughly 200 KB per game. 708 games would be about 140 MB, which is fine on the card.
- PNGs are RGBA. The launcher still needs its first-scan resize/convert cache (plan, Phase 3), and the P4's hardware JPEG decoder argues for caching as JPEG or raw RGB565.

## #17 ROM loader: zips unpacked in memory with the P4's ROM inflate (2026-11-16)

`src/rom/rm_rom_loader` reads a plain ROM, or the right file out of a zip, into one malloc block (PSRAM), and checks the CRC-32 either way.

- **Inflate costs no flash.** The P4 mask ROM has miniz's `tinfl_decompress` (`esp32p4.rom.ld`: `0x4fc000f8`, in both the pre-v3 and eco5 scripts), and the core ships its header as `esp_rom/include/miniz.h`. The linked ELF shows `4fc000f8 A tinfl_decompress`. The host harness links vendored miniz 3.0.2 instead; the API is the same.
- **Gotcha:** miniz `#define`s `crc32` unless `MINIZ_NO_ZLIB_COMPATIBLE_NAMES` is set. The ROM header sets it; the loader sets it too.
- **Decoder state:** ~11 KB of Huffman tables, allocated with `MALLOC_CAP_INTERNAL` on the board so decoding doesn't run from PSRAM. Output goes straight into the final buffer (`TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF`), so there's no 32 KB window copy. Input is read in 32 KB freads.
- **Choosing the file in a zip:** the first entry the system accepts (not `.zip`), skipping folders, `__MACOSX/` and dotfiles. Otherwise the only file. Store and deflate only; encrypted, Zip64 and other methods get `RM_ROM_ZIP_UNSUPPORTED`. Sizes and CRC come from the central directory, so data-descriptor zips work.
- **Host results:**
  - `--test`: 32/32 pass under ASan and UBSan. Cases: stored, deflate, a 3 MB deflate (14 ms on the Mac), an archive comment, multiple files and subfolders, `__MACOSX`, encrypted, method 12, not-a-zip, damaged, truncated, and the max-size and empty-file limits.
  - `--card /Volumes/RETMET1`: all 708 games load. The 3 GB zips unpack; Tetris is CRC `46DF91AD`, which matches `unzip -p | zlib.crc32`.
- **Board:** `catalog_selftest` step 5 loads each system's first game and prints KB/s, which is the real-world SD read speed check (#8). It compiles; not yet run.

## #18 Launcher prototype on the Mac (LVGL 9.6 + SDL) (2026-11-16)

`src/launcher/` is the EmulationStation-style front end:
- **Systems view:** a carousel of systems, with a fan of covers when there's art and the game count when there isn't.
- **Games view:** a 14-row list on the left (folders first, breadcrumbs in the header, a scrollbar); on the right, the cover, logo, title, year and developer, genre, players, a 5-dot rating, and the description.

It draws 1280x720 on the default LVGL display and reads the catalog.

- **Input is a bitmask of held buttons** (`launcher_input(held, now_ms)`), polled every frame. Edges and auto-repeat are handled inside: 350 ms, then 80 ms, then 30 ms after 1.5 s. Up/down wrap only on a fresh press. This deliberately avoids LVGL groups and keypad indevs, which swallow `LV_KEY_NEXT`/`PREV` for focus changes. It also means USB pads, GPIO buttons and a keyboard all feed the same mask.
- **List is virtual:** 14 fixed rows are relabelled as you scroll, so 448 GBC games cost the same as 3.
- **Art is debounced:** text updates at once; cover and logo load 90 ms after the selection settles, so holding down doesn't decode a PNG per row. LVGL's image cache (16 MB on the host) makes going back free.
- **Only compiled when the sketch has LVGL** (`__has_include("lvgl.h")`). The self-tests still build with LVGL not installed (checked: catalog_selftest unchanged, 496 KB).
- **LVGL 9.6 changes we hit:**
  - Public headers moved to `include/lvgl/`.
  - `lv_obj_add_flag`/`remove_flag`/`has_flag` are deprecated in favor of `lv_obj_set_hidden()`/`set_scrollable()`/`is_hidden()`...
  - `LV_COLOR_DEPTH` is replaced by `LV_COLOR_FORMAT_DEFAULT`.
  - `lv_text_get_width` is private; use `lv_text_get_size`.
  - The guide must pin LVGL 9.6.x.
- **RGB565 bands any background gradient badly**, so backgrounds are flat.
- **Montserrat has ASCII only:** "é" and "★" in names won't draw. (Fixed in #44: the launcher now renders Montserrat from its TTF.)
- **Host harness:** `extras/tools/launcher_host`.
  - `./build.sh` fetches LVGL v9.6.0 into `build/`, about 7 s for the first compile.
  - `./launcher_host /Volumes/<card>` opens an interactive window: arrows, Enter/Z = A, Esc/X = B, Q/W = L/R.
  - `--script "right,a,down,shot:x.png"` runs headless on a simulated clock and writes PNG screenshots (used to review the layout).
  - Playing a game on the Mac runs the real ROM loader and reports size, CRC and load time.

## #19 Main menu (START) and settings (2026-11-16)

START in either launcher view opens the main menu. Its sections follow Batocera's, drawn in our own style: Game, Controller, User interface, Sound, Network, Scraper, Updates, System settings, Quit.

- **Row types:**

  | Type | Shown as | Input |
  |---|---|---|
  | submenu | › | A opens it |
  | on/off | a switch | A or left/right flips it |
  | choice | the value, with ‹ › when selected | left/right; A steps forward |
  | range | a bar plus the number | left/right, repeats while held |
  | info | live text | none |
  | action | the label | A runs it |

  B goes back one level, and START closes the whole menu.
- **`src/settings/rm_settings`:** a fixed table of 17 settings (key, type, default, choices or range), saved to `/retro_metro/settings.json` as readable JSON. Choices are saved as text, so reordering them later doesn't break old files. Loading is tolerant: unknown keys and bad values keep their defaults, out-of-range numbers are clamped, and a file with a missing closing brace still loads. Saves happen 800 ms after the last change (so a held volume slider writes once), go through a `.tmp` file, then remove and rename (FAT's rename won't overwrite).
- **Platform hooks:** `launcher_platform_t` has `play`, `action(id)`, `info(id)` and `setting_changed(key, value)`.
  - **Info rows** (`pad.N`, `net.ip`, `storage`, `version`, `hardware`) come from the platform.
  - **Actions** run *after* input handling, so `rescan` can call `launcher_reload()` safely. An action the platform declines shows the menu item's note, which says why it isn't available (Bluetooth via the C6 is BLE only; Wi-Fi setup; on-board scraping; OTA updates).
  - **Applied by the launcher itself:** `ui.hints` hides the hint bar, and `ui.card_art` rebuilds the carousel. The others are stored for the systems that will use them (emulator cores, audio, backlight, Wi-Fi).
- **Host:** settings load from and save to `<card>/retro_metro/settings.json`, as on the board, unless `--settings <file>` is given. M or Space is START. Rescan, Restart (re-exec) and Shut down (exit) work. Settings edge cases were checked with a one-off ASan/UBSan test (clamping, case-insensitive choices, a broken file, a missing file, save-creates-folder, round trip).

## #20 SELECT: Quick access (systems) and View options (game list) (2026-11-16)

SELECT opens a context menu, Batocera style. It uses the same menu engine as START, and either SELECT or START closes it.

- **Quick access** (on the systems carousel): volume and brightness sliders, jump to a random game (any system), start the screen saver, restart, shut down. The power actions go to the platform callbacks, as in Quit.
- **View options** (in a game list; the title shows the system):
  - **Jump to letter:** left/right moves to the next or previous letter that has games, live behind the dimmed menu.
  - **Sort games by:** Name A-Z, Name Z-A, Release year (undated last), Rating (unrated last), Developer (unknown last). Folders stay first, sorted by name.
  - **Favorites only:** uses gamelist.xml `<favorite>`. A folder stays if it contains any favorite.
  - **Show folders:** off lists every game in the system, flat.
  - **Jump to a random game:** in this system.

  Sort, favorites and folders are settings (`view.*`, saved with the rest) and apply to every system.
- **The game list is now computed** (`build_list`): the folder's children (or every game, flat), then filtered, then sorted. The catalog stays in its scan order. Changing a view option keeps the same game selected: `select_entry()` rebuilds the folder path down to it. Random jumps use the same path. An empty result (favorites only, with none) shows a hint instead of a blank list.

## #21 Themes: Carbon (Batocera's default) on the launcher (2026-11-16)

- **Converter (`extras/tools/theme_convert.py`):**
  - Reads an EmulationStation or Batocera theme and writes Retro_Metro's board-ready form to the card (layout in SD_CARD_LAYOUT.md). Per system it produces a logo (SVG rendered with `rsvg-convert`, trimmed, fit in 380x130), a console photo (fit in 420x260) and a background (1280x720 baseline JPEG, 4:2:0, q85). It also writes colors from the theme's `<variables>` (plus an optional colorset) and copies the theme's readme as LICENSE.txt.
  - System name mapping and asset search paths live in a profile table; the `carbon` profile covers Carbon's `art/logos|consoles|background` layout. `--region us` picks the Genesis and TurboGrafx-16 logos.
  - Carbon (fabricecaruso/es-theme-carbon c487626) converted to 13 systems and 2.5 MB in 1.7 s.
  - **Don't use ImageMagick's own SVG renderer (MSVG):** it drops parts of logos (Genesis came out nearly blank). librsvg renders them correctly.
- **Library:**
  - `src/theme/rm_theme`: scans `/themes/*/theme.xml` for `<retroMetroTheme>` and resolves `<system>/<asset>.png|jpg`. `rm_theme_choices()` feeds the `ui.theme` setting through the new `rm_settings_set_choices()`. Scan themes *before* loading settings, so a saved theme name resolves.
  - In the launcher, a theme replaces the per-system accent colors with its base color and adds a bottom bar in that color.
    - **Systems view:** the background art full screen, with a translucent strip holding a logo carousel and "N GAMES AVAILABLE".
    - **Game lists:** the system's background darkened 80% behind the list, the system logo in the header (breadcrumbs beside it), and the console photo standing in for missing box art.
    - **Changing the theme in the menu** rebuilds the launcher after input handling, keeping the selected system, game list and open menu.
- **JPEG on the Mac:** LVGL 9.6's TJPGD decoder fails on every background (`jd_mcu_load error 6`) whatever the sampling or Huffman settings, because its tile-by-tile `decoder_get_area` path breaks. The host uses `LV_USE_LIBJPEG_TURBO` instead (Homebrew jpeg-turbo). On the board, backgrounds should go through the P4's hardware JPEG decoder (`esp_driver_jpeg`, in the prebuilt core) as a custom LVGL decoder, so don't plan on TJPGD.
- **Licensing:** Carbon is CC BY-NC-SA. Following John's call (a Learn Guide is non-commercial), it's shown in the guide, but no Carbon file is in this repo: the converter runs on the reader's own download.

## #22 "Desk of Ladyada" theme from the 2025 DoLA art (2026-11-16)

`extras/tools/make_dola_theme.py <art folder> <card>` builds a theme from Adafruit's From the Desk of Ladyada 2025 art package. The package (logo .ai, city-run video, desk sprite GIF) is kept in `reference/DoLA_art/`, which is gitignored and unreleased. Only the script is in the repo. Output: 13 systems, 2.7 MB, about 7 s.

- **Backgrounds:** one frame per system from `desk_of_ladyada_2025_final.mp4` (1440x1080), at 1 s steps through the run (sunset with the Adafruit sign, robots, arches, LEDs, skyscrapers, the Nyan bot). Cropped to 16:9 (1440x810 from y=135) and scaled to 1280x720 as baseline JPEG. The video carries CRT scanlines and some softness. `desk_of_ladyada_pixel_art_test.mp4` (2120x1192) is crisper but covers fewer scenes.
- **System logos:** the system name in Impact with kerning, slanted 0.24, then built in layers: magenta gradient face, ink outline (Disk:6), a purple extrusion smeared 22 px down, and a cyan rim (Disk:5). This copies the DoLA logo's treatment. The extrusion has to be lighter than the background (#6A24B8) or it disappears.
- **Header logo:** the .ai is a PDF. macOS `sips` renders it; the page has the logo on white (top) and on black (bottom), so the script crops the top half, makes white transparent, and trims.
- **Missing box art:** the desk sprite (GIF frame 0 has transparency), scaled up with point sampling to keep the pixels sharp.
- **Colors:** base #F02CF0 (magenta), background #1C0838, text #6EF3F7 (cyan).

The library gained:
- **Theme-wide asset fallbacks:** `rm_theme_asset()` tries `<system>/<asset>`, then `<asset>` at the theme root.
- **`brand.png`:** a header logo for themed systems views.
- **White hint text** on themed bottom bars (gray was unreadable on magenta).
- **Symlinked folders in the catalog scan**, for the host tools (FAT has no links).

## #23 Theme converter reads theme.xml like EmulationStation (2026-11-16)

`extras/tools/es_theme.py` replaces guessing art paths per theme family. It evaluates the RetroPie/Batocera theme.xml dialect (formatVersion 3-7):
- **Theme structure:**
  - per-system `<system>/theme.xml` (RetroPie) or one root file using `${system.theme}` (Batocera)
  - `<include>`, `<variables>`
  - `<subset>`: the first option, or `--subset name=option`
- **Conditions:** `lang`, `region`, `ifSubset`, `tinyScreen`/`verticalScreen`, and `if="..."` (with `&&`, `||`, `!` and `${screen.*}` set to 1280x720).
- **`<view>` merging:** properties override; `<path>`s accumulate.
- **Pre-parse cleanup:** files are sanitized before parsing (bare `&&` in attributes, BOMs).

Lessons from real themes:
- **Batocera picks the LAST existing `<path>`:** Art Book lists `_default.png` before `${system.theme}.png`, and Carbon lists `consoles/default.png` before the system's console. A later definition's paths are appended, not replaced. Otherwise a `region="us"` logo entry with no file for that system wipes out the normal one (Carbon's NES).
- **Element names lie:** Art Book's `logo` is a tall per-system artwork panel, and its real logo is `system-logo`. So images are classified by what they are:
  - **logo:** a logo-named element that is wide (w >= 1.5h), or an SVG from a `logos/` folder
  - **background:** a raster at least 400 px wide and landscape, per-system preferred; a shared one is stored once at the theme root
  - **console:** another per-system raster that isn't the logo or a background of the same stem
  - bars, fades, patterns, icons and spacers never win.
- **Small pixel art** (Pixel's 125x81 consoles and 480x272 backdrop) is scaled with point filtering.
- **`--region us`** prefers the `genesis` and `tg16` system folders, giving US logos in themes that ship both.
- **Colors:** selection from the gamelist textlist's `selectorColor` (or `baseColor`-style variables), background from variables or the system view's background color. The launcher is dark with white text, so a selection color whose brightest channel is under 0.35 (or near white) becomes #58A6FF, and light backgrounds are darkened. Use the brightest channel, not luminance: luminance rejects Carbon's #8B0000, which looks fine.

Results (all converted, screenshot-reviewed in launcher_host):

| Theme | Systems | Size | Art |
|---|---|---|---|
| Batocera Carbon | 13 | 2.5 MB | logos and backgrounds from theme.xml; consoles from the art/ pattern |
| RetroPie Carbon | 12 | 0.2 MB | logos only |
| RetroPie Pixel | 12 | 0.2 MB | logos, consoles, shared pixel backdrop |
| Art Book Next | 13 | 0.4 MB | white logos, artwork panels |

ES-DE (`capabilities.xml`) is detected and refused. Test themes are cloned into the gitignored `build/themes_test/`.

## #24 Desk of Ladyada theme, part 2: parallax city and animated Ladyada (2026-11-16)

The DoLA2 asset package (`reference/DoLA2_assets/`, gitignored and unreleased) has the source pixel art:
- a 1004x200 layered panorama PSD with 17 named layers (sky, water, Blinka building, Adafruit sign, train, bridge, Adabot/MHO/Minerva/Cappy/Hans 555 buildings, foreground, run path)
- Ladyada sprite GIFs, 100x100: idle 6 frames, run 8, jump 9; with and without shadow
- a crisp robot close-up, and 1080 renders of Ladyada and the desk

`make_dola_theme.py --sprites <DoLA2>` now builds:
- **Three parallax layers** from the PSD by layer index: far = sky + water, middle = buildings, sign, train and bridge (3-13), near = foreground and run path (14-16). Each is flattened at native 1004x200 (ImageMagick reads PSD layers with their page offsets), then padded with 20 rows of sky (sampled from the layer's own top row, so no seam) and 20 of ground, to 1004x240. At ×3 that's 720 tall.
- **Per-system game-list backgrounds:** the ×3 panorama composited at that system's place in the city (13 systems spread 0-100%). These replace the soft video frames.
- **Mascot frames:** idle, run, a mirrored run_left, and jump, as 100x100 PNGs. Placement: the feet (row 78 of the frame) land on walkway row 188, so `bottom` = (20 + 188) × 3 + (100 − 78) × 3 = 690.

Theme format and launcher (generic, not DoLA-specific):
- **Discovery:** `rm_theme` finds `panorama/layer<N>.png` and `mascot/<anim>_<n>.png` by file and reads `<panorama scale>` and `<mascot x bottom scale fps>` from theme.xml.
- **Drawing:** layers and sprites are drawn with `lv_image_set_scale(256 × scale)`, `lv_image_set_antialias(false)` and pivot 0,0. That keeps native-size images in memory (~1 MB per 1004x240 layer decoded, against ~9 MB pre-scaled; the P4 has 16 MB of PSRAM) and the pixels crisp.
- **Panning:** layer i pans `frac × overflow × (i + 1) / N` with a 420 ms ease-in-out, where frac = selected system / (count − 1).
- **Mascot behavior:** a 12 fps frame timer. Run (or run_left) while the city scrolls, idle 520 ms after the last move, jump at double speed on A, then the system opens; input is ignored mid-jump.
- **Layout:** with a panorama, the logo strip moves up under the header (y 92) so the walkway and Ladyada stay clear.
- **Host harness:** `snap:<file>` captures mid-animation (`shot:` waits 400 ms first).
- **Board build:** the arduino-cli setup (a core copy as `esp32local` plus the board_support files and a library symlink) now lives in the gitignored `build/arduino/`, since the session scratch folder is gone. Compile with `arduino-cli --config-file build/arduino/cli.yaml compile --fqbn esp32local:esp32:adafruit_metro_esp32p4 ...`.

Open for the board: scaled, alpha-blended full-width layers are the most expensive thing the launcher draws. Three transformed layers plus a sprite during a 420 ms pan, in software, may drop frames on the P4. Options: the PPA (scale and blend in hardware), flattening to one layer while animating, or a "parallax" UI setting.

## #25 Startup splash (2026-11-16)

- **API:** `launcher_splash(prefix)` shows the selected theme's splash before the catalog scan, then `launcher_splash_status(text)` updates a status line under it. `launcher_splash_ready()` reports when the theme's `min_ms` has passed, and `launcher_create()` replaces the splash.
  - **Startup order** on the board, as in the host harness: load themes and settings, start LVGL, show the splash, scan the card (each system's line goes to the status), wait for `ready`, then create the launcher.
  - **The board's scan blocks LVGL**, so the splash animation pauses during it unless the scan runs in its own task. Do that when the board is back if the scan is long.
- **Theme files:** `splash/frame_<n>.png` (animated at `fps`) or `splash.png`, centered at `scale`, on black. Without a theme splash, a built-in letter-spaced "RETRO METRO" shows on the launcher background, with an 800 ms minimum.
- **Desk of Ladyada:** the end-scene GIF (800x600, 27 frames at 10 fps) is coalesced into whole frames, because the GIF stores only the changing rectangle per frame. It's shown 1:1, centered: the scene is on black, and its pixel blocks are already uneven from an earlier upscale, so scaling again would look worse. 2500 ms minimum, about one loop.
- **Host:** `--script "splash:<file>,..."` captures the splash (leading steps only, 700 ms in).

- **Splash title (follow-up):** the splash now says RETRO METRO above the desk instead of the DoLA logo. `make_dola_theme.py` renders the title with the same DoLA lettering as the system logos, pixelates it (shrink ÷3 with a box filter, threshold alpha, enlarge ×3 with point sampling) to match the scene's chunky pixels, blanks rows 0-290 of each frame, and centers the title at row 178. The logo spans rows 66-270 and Ladyada's headphones start at row 314, so her head is untouched. The logo's shimmer animation goes with the old logo; the typing remains. The systems view header keeps the DoLA logo (`brand.png`).

## #26 Panorama vs. how many systems the scan finds (2026-11-16)

Before, the panorama spanned first to last system, so its feel depended on the system count. The near layer moved 1732 px per step with 2 systems, 289 with 7, 144 with 13 and 60 with 30. The last-to-first wrap also panned the whole city backwards, and the baked per-system game-list backgrounds (fixed at k/12 for all 13 possible systems) didn't match the carousel.

Now:
- **Looping:** `<panorama loop="true" step="300">`. Every move pans the near layer `step` px (layer i: (i + 1)/N of that), counted in presses (`pano_steps`, which never wraps). The city repeats, so 2 systems and 30 feel the same, and wrapping past the last system just keeps running forward. Each layer is drawn as two tiles.
  - **Tile seam:** LVGL draws a scaled image's last column a little short, which left a 2-3 px gap showing the screen color, visible through the 80% bottom bar too. The tiles now overlap by one source pixel (period = w − scale).
- **Fallback (loop off):** first to last system as before, but at most `step` px per move, so with few systems it stops short of the far end rather than flinging across it.
- **Game lists draw the city live:** the same layers at the system's exact travel (`pano_target()`), under the 80% dim. That replaces the 13 baked JPEGs, and the DoLA theme dropped from 2.6 to 1.5 MB. Switching systems inside a game list moves the travel too.
- **Mascot direction** follows the pan direction (sign of the travel change), not the index. A wrap from last to first is a backwards pan without looping, but forward with it.
- **DoLA:** its layers tile (edge differences 0.2%, 2.4% and 0.8% for far, middle and near), so it ships `loop="true" step="300"`. The builder deletes per-system backgrounds left by older builds and keeps one theme-wide `background.jpg` fallback.

- **Header logo (follow-up):** `brand.png` is now RETRO METRO in the DoLA lettering (`dola_logo`, fit in 340x76), matching the splash. The .ai logo is no longer used, so the builder no longer needs `sips`. The launcher centers any brand image vertically in the 92 px header.

## #27 Recording the launcher (2026-11-17)

`launcher_host <card> --settings <file> --record out.mp4 --script "..."` records every frame at 30 fps of simulated time, from the splash on, by piping raw RGB24 to ffmpeg (x264, CRF 18). The script just paces the tour with `wait:` steps. Simulated time renders faster than real time: a 40 s tour takes about 4 s to record.

- **Holding a direction on the carousel (follow-up):** it steps at a steady 300 ms (`SYSTEMS_REPEAT_MS`, no acceleration), and each held step pans linearly for exactly 300 ms, so the city glides at constant speed (about 1000 px/s on the near layer) and the mascot runs without stopping. A single press still eases over 420 ms. Game lists keep the accelerating repeat for fast scrolling.

## #28 Video scaler math and Mac preview (2026-11-17)

`src/video/rm_video_scale` turns a frame's format (w, h, display aspect or square pixels, overscan) plus the mode and the crop setting into source and destination rectangles on 1280x720. It also has per-system default formats and a 16.16 fixed-point, pixel-center, nearest-neighbour RGB565 blitter, as a reference for (or stand-in for) the PPA.

- **Original mode** fills the height, *except* when a whole-number vertical scale gets within 10% of it. Found in the preview: with the overscan crop on, NES, SNES, PC Engine and Genesis show 224 lines, and filling 720 means 3.21x, so the rows come out unevenly thick (visible in Balloon Fight's checkered grass). Snapping to 3x (672) gives 896x672, still 4:3, with even rows and 24 px borders. The Lynx snaps to 7x (1120x714) the same way. 192- and 200-line systems (Master System, Coleco, Doom, 2600) would only reach 576 or 600 at 3x, so they keep filling 720. Horizontal scaling is still non-integer for 4:3 (3.5x NES, 2.8x Genesis), the usual trade; Smooth pixels softens it.
- **`extras/tools/scaler_preview`:**
  - `--test` makes 27 checks against the plan's table: every system's targets, centering, the NES crop rows, a Genesis H32 mid-game width change, and a blit block test. ASan and UBSan are clean.
  - `<out dir>` renders every system × mode (plus a bilinear "smooth" preview) as 1280x720 PNGs. The test pattern has a circle that is round only at the correct aspect, red-striped overscan bands that vanish when cropped, a 1 px checkerboard to show uneven pixels, and color bars.
  - `--frame nes=<raw rgb>` uses a real frame. The scraped Balloon Fight screenshot, 512x480 = 2x native, shrunk back with point filtering, was used for review.
- **Still open for the board:** which filters the PPA offers for Smooth pixels. The bilinear preview is only an approximation.

- **Decided (John, 2026-11-17): never fill the height at the cost of shape or even rows.** Original now always uses the largest whole-number vertical scale that fits, with the aspect-correct width (stepping the scale down if that width wouldn't fit). That replaces the "within 10%" snap. Results: 224-line systems 896x672, Master System and Coleco 768x576 (256x192 is already 4:3, so exactly 3x both ways), Atari 2600 768x576, Doom 800x600, GBA 960x640, Lynx 1120x714, the Game Boy family 800x720, NES uncropped 960x720. The only difference from Pixel perfect is the horizontal aspect correction. 30 checks.

## #29 Per-system video settings (2026-11-17)

Each system can override Aspect ratio, Smooth pixels and Crop overscan.
- **Where:** a "<system> settings" section at the bottom of View options (SELECT in a game list). Each row cycles Default → each value → Default. Default shows what it resolves to ("Default (Original)"); an override is shown brighter. The divider row is skipped by up/down.
- **Settings store:** `rm_settings_override()` / `get_for()` / `set_override()` / `step_override()`. Only `game.aspect`, `game.smooth` and `game.overscan` can be overridden. Overrides are saved after the globals as `"game.aspect@nes": "Pixel perfect"`, and only systems that differ are written. Loading is as tolerant as for the globals: bad values and non-overridable keys are ignored. Reset all settings clears overrides too.
- **Emulator hook:** when a game starts, its video settings are `rm_settings_get_for(key, system id)`. The Mac preview's "play" message already shows the result, for example "Pixel perfect, sharp pixels, overscan cropped: 256x224 shown at 768x672 (NES settings)".
- **Tests:** `extras/tools/settings_test` (new, committed): 44 checks under ASan and UBSan. They cover the decided defaults, the broken-file reader, override parsing and fallback, stepping with and without wrap, invalid overrides, a save/load round trip with valid JSON, and reset.

## #30 NES core: nofrendo from Arcade Machines, Retro_Metro glue, host harness (2026-11-17)

- **Vendored:** `src/machines/nes/core/` (nofrendo as in retro-go, with Arcade Machines' three bug-fix patches; GPL-2.0-only, in REUSE.toml) and its MIT wrapper `nes_core.c/.h`, copied from Adafruit_Arcade_Machines 4e8d03d. The core is unchanged. Wrapper changes:
  - its fast-RAM allocator: on-chip RAM on the P4, `malloc` on the host
  - `nes_core_shutdown()`, so one game can follow another (`nes_shutdown()` frees nofrendo's own state, and `rom_free()` leaves the caller's ROM buffer alone)
  - `NES_APU_MAX_SAMPLES` raised from 512 to 1024: at 32 kHz a frame needs 533 samples, so 512 cut every frame's audio short. 600 frames gave 512 × 600 samples instead of 10 s' worth.
- **`library.properties` `dot_a_linkage=true`:** the library is archived, so sketches only link what they use. catalog_selftest doesn't pull in nofrendo or its license.
- **`rm_nes` (MIT):** the whole-frame glue for a board with a full frame buffer.
  - **API:** start(rom, rate, save path) / run_frame / frame (256x240 RGB565 through the palette) / audio / save / stop.
  - **Battery saves:** read at start; written only when cartridge RAM changed, via a temp file, then remove and rename.
  - Video goes through `rm_video_fit(rm_video_system_format("nes"), ...)`.
- **`extras/tools/nes_host`:** runs a card ROM headless with scripted pad input (`start@120:6,right+a@300:20`) and makes 1280x720 screenshots through the scaler, a WAV, and a 60.0988 fps mp4 with AAC audio.
  - Balloon Fight (mapper 0), Bad Dudes and Space Invaders run correctly: title screens, gameplay, sound.
  - About 0.09 ms per frame on the Mac. The P4 figure comes from the board.
  - Audio and video durations match (21.99 s and 21.96 s).
- **`examples/SelfTest/nes_selftest`:** loads the card's first NES game and runs 600 frames with no display, reporting ms per frame (PASS under 12 ms, about 72% of a frame, to leave room for video, audio and input) plus proof it ran (colors in a row, audio peak). It compiles (609 KB) and hasn't run yet.
- nofrendo prints a few lines when a game loads (`printf`, via `LOG_PRINTF`). They're harmless; left as upstream.

## #31 NES games play inside the launcher preview (2026-11-17)

`launcher_host`'s play callback starts the game itself, the way the board's sketch will:
- **Loading:** `rm_rom_load` (4 MB cap), then `rm_nes_start` at 32 kHz with the battery save at `<card>/retro_metro/saves/<system>/<rom name>.sav`.
- **Display:** the frame goes through `rm_video_fit` with the system's resolved settings (`rm_settings_get_for`) into a 1280x720 RGB565 image on `lv_layer_top()`. A raw RGB565 `lv_image_dsc_t` is drawn straight from its buffer, so invalidating the widget each frame is enough (LVGL 9.6's `lv_image_cache_drop` is private).
- **Pacing:** frames due = elapsed × 60.0988 / 1000; if more than 6 behind, skip ahead instead of racing.
- **Input:** the launcher button mask maps to the NES pad: A/B, START/SELECT, D-pad. SELECT + START together quits: the game saves, the layer is deleted, and the launcher ignores keys until all are released, so the quitting buttons don't open a menu.
- **Audio:** an SDL queue in the window, kept under ~125 ms. In `--record` runs the game audio (silence elsewhere) is muxed into the video; the 32.1 s demo has matching audio and video.
- **Script steps** take combos (`select+start`, `hold:select+start:200`).
- **Hotkey:** fixed to SELECT + START for now. The "input.hotkey" setting's "Select" choice would collide with the NES Select button; resolve that with the in-game menu.
- **Not yet:** other systems still show the "loaded" message; Smooth pixels isn't applied (the blitter is nearest only); no in-game menu.

## #32 In-game menu and save states (2026-11-17)

- **Hotkey:** "input.hotkey" choices are now **Select + Start** (default) or **Hold Select** (0.8 s, so a tap still reaches the game). This settles the clash between "Select" and the NES's own Select button.
- **Menu:** `launcher_game_menu(title)` opens the menu over the paused game, on LVGL's top layer; the overlay and hint bar are re-parented there and back. Rows: Resume, Save state, Load state, State slot (1-4, the `game.slot` setting, shown "‹ 2 ›" since small ranges no longer draw as a slider), In this slot (platform info: "Empty" / "Saved Nov 17 14:47"), Reset game, this system's settings, and Quit game.
  - **Closing:** B, START or SELECT closes the menu. The platform resumes when `launcher_game_menu_is_open()` turns false. On resume the picture is re-fitted (video settings may have changed) and pacing restarts from the paused frame.
  - **Button bleed:** the buttons that opened the menu don't drive it, and the ones that closed it don't reach the game (wait-for-release on both sides).
  - **Actions:** Save, Load, Reset and Quit arrive as `game.*` platform actions. Save and Load close the menu and show a 1.5 s note in the corner (the side border at 4:3). Load with an empty slot is declined, and the menu explains.
- **Save states:** nofrendo's SNSS format through stdio (`nes_core_state_save/load`, `rm_nes_state_save/load`, via a temp file then rename) at `/retro_metro/saves/<system>/<rom>.state<N>`, about 7 KB each. Reset is the console's RESET button (`nes_reset(false)`, so battery RAM survives).
  - **`nes_host --state-test`:** save at frame 400, play to 600, load, replay 400-600 with the same input, compare every frame.
  - **Results:** Bad Dudes 200/200; Balloon Fight 199/200 (only the first frame after the load differs); Space Invaders 86/200 frames, but the final frame is identical.
  - **Cause:** SNSS stores the APU's registers but not its internal counters, so a game that times or randomizes off them runs a little differently right after a load, then lines up again. A loaded game is the saved game; it just isn't bit-identical to an uninterrupted run. Fixing that would mean extending the core's state format. Not worth it now.
- **Not yet:** state thumbnails (they need a PNG/JPEG encoder on the board), and per-game overrides.

- **Menu layout (follow-up):** rows are 44 px instead of 56, and up to 12 show instead of 9. The in-game menu's 11 items, Quit included, are all visible; it used to scroll, hiding Quit. Menus longer than 12 rows show a scroll bar on the panel's right edge.

## #33 Game Boy and Game Boy Color: gnuboy, one machine interface (2026-11-17)

- **Core: gnuboy from retro-go** (`src/machines/gb/core/`, GPL-2.0-only, the same retro-go commit as the NES core; see its VENDORED.md). The plan named Peanut-GB from Arcade Machines, but Peanut-GB emulates only the original Game Boy, and 448 of the card's 451 Game Boy games are Game Boy Color. gnuboy runs both. Original Game Boy games are colorized the way a Game Boy Color shows them (gnuboy's default palette).
- **`rm_gb`** (`src/machines/gb/rm_gb.{h,cpp}`), the same shape as `rm_nes`: start from a ROM in memory, run a frame, get a 160x144 RGB565 picture and the frame's audio, battery saves (with the MBC3 clock), save states, reset.
  - **Battery saves load after the reset.** gnuboy's hard reset fills cartridge RAM with 0xFF, so loading first lost every save. The check: *Link's Awakening DX* formats its save on a blank cart; on the second boot it now finds the save and writes nothing.
  - **Clock carts** (MBC3) write their save at exit even when RAM didn't change, since the clock moves without touching it.
  - **Audio is exactly the rate.** gnuboy rounds its cycles per sample (66 at 32 kHz, so 31,775 Hz) and makes fewer samples while a game has the sound chip or LCD off: 520-530 a frame instead of 535.76. `rm_gb_audio` gives each frame exactly its share, stretching what the core made (a 1-3% change), or silence when it made next to nothing. The board's audio output then gets a steady stream.
- **`rm_machine`** (`src/machines/rm_machine.h`): one table of functions per system (start, stop, buttons, run frame, frame, audio, saves, states, reset, info) and `rm_machine_for("nes" | "gb" | "gbc")`. Buttons are the launcher's bit mask for every system; each machine maps them to its own pad. The launcher preview and the new harness run every core through it, and the board's game loop will too.
- **`extras/tools/game_host`** runs any core (`nes_host` stays, but `game_host` does everything it does): any ROM with a core, system from `--system` or the ROM's folder; the same options as `nes_host` (`--input`, `--shot`, `--wav`, `--record` at the system's frame rate, `--state-test`). `SAN=1 ./build.sh` adds AddressSanitizer and UBSan. Its build also refuses two sources in `src/` with the same file name (below).
- **Launcher preview:** GB and GBC games play like NES games: Select + Start menu, save states, quit. The video is 5x, 800x720. "Crop overscan" is left out of the per-system rows for systems with no overscan (`row_applies()`; menus are re-fitted each time one opens).
- **Fixes to gnuboy found by the sweep** (every GB/GBC game on RETMET1 for 900 frames under AddressSanitizer, with a time limit). All 451 now pass.
  - **Window write before its buffer:** a window at WX 0-6 wrote up to 7 bytes before the line buffers (*Aladdin*).
  - **Freeze:** a game that turns the LCD off mid-frame left `gnuboy_run()` looping forever (*Kirby Tilt 'n' Tumble*). The frame now runs out its time and ends.
  - **Address wrap:** 16-bit accesses at 0xFFFF and GBC DMA indexed one past the memory map. Addresses now wrap at 16 bits.
  - **Not supported:** *Kirby Tilt 'n' Tumble* waits for its tilt sensor (MBC7), which gnuboy doesn't emulate: black screen, no freeze.
- **Board build: one archive, unique file names.** With `dot_a_linkage` the library is one `.a`, and `ar` keeps one member per file name. gnuboy's `cpu.c` and nofrendo's `nes/cpu.c` replaced each other, and the link failed with missing `gb_cpu_*`. gnuboy's is now `gb_cpu.c`, and `game_host/build.sh` fails if names repeat.
- **`gb_selftest`** (board): first game in /roms/gb and in /roms/gbc, 600 frames each through `rm_machine`, time per frame against 16.74 ms. It compiles: 648 KB, no warnings in the new code. On the computer a frame takes 0.04-0.09 ms.
- **Results:**
  - **State tests:** Tetris, Trip World and Aladdin all match 200/200 frames after a load (GB states are 28-60 KB).
  - **NES through `game_host`:** matches `nes_host`.
- **Board risk:** gnuboy reads 16-bit values from unaligned addresses (UBSan reports it; x86 and ARM don't mind). The P4's RISC-V core is expected to handle that in hardware; `gb_selftest` will show it at once if not.

- **Colorization fix (follow-up):** in GB *Space Invaders* the player's ship couldn't be seen. Its title checksum matches a Nintendo game's entry in the Game Boy Color boot ROM's palette table, so it was colored with that palette: ship black on black. The real boot ROM uses the table only for Nintendo-published carts (licensee 0x01, or 0x33 with "01"), and gnuboy skipped that check. With the check added, Space Invaders (Taito) gets the default palette, as on a real Game Boy Color, and the ship shows. Nintendo carts such as Tetris keep their palettes.

## #34 Game Boy palette setting (2026-11-17)

- **`game.gb_palette`**, a CHOICE that can be overridden per system like the video settings. It colors original Game Boy games; Game Boy Color games have their own colors. Choices:
  - **Game Boy Color** (default): what a real GBC does, a palette chosen by title for Nintendo carts and dark green for the rest.
  - **Console looks:** Original green (DMG), Pocket, Grayscale.
  - **The GBC's own palettes**, picked on a real GBC with a button combo at power-on: Brown, Dark brown, Red, Orange, Yellow, Green, Dark green, Blue, Dark blue, Pastel, Inverted. Each was named from swatches of gnuboy's table, not from memory. gnuboy's "SGB" entry is left out: it's a placeholder, not the real Super Game Boy colors.
- **Where:** "Game Boy palette" in Game settings (global), and "Palette" in the Game Boy system's View options and in-game menu (`row_applies()`: the system "gb" only). A change in the in-game menu applies when the game resumes.
- **Plumbing:**
  - `rm_gb_set_palette(choice)`; the order of the choices matches the table in rm_gb.cpp.
  - `rm_machine` has a new `configure(system_id)`, which applies the settings the core itself uses. The platform calls it after start and on resume. For the NES it does nothing yet.
  - `game_host --set "game.gb_palette=Original green"` (a number or a choice name).
- **Tests:** settings_test 49/49 (default, overridable, saved as `"game.gb_palette@gb": "Original green"`, loaded back). Each of the 15 palettes was rendered on Tetris gameplay; in the launcher, the palette was changed from the in-game menu and the setting was saved.

## #35 Master System and Game Gear: SMS Plus with superzazu's Z80 (2026-11-17)

- **Core: SMS Plus from retro-go** (`src/machines/sms/core/`), GPL-2.0-or-later, the same retro-go commit as the other cores. See its VENDORED.md.
- **Licensing:**
  - **The Z80 is replaced.** SMS Plus ships MAME's old Z80 core, which is "freeware for non-commercial purposes" with terms the author may change retroactively; that can't go in an Adafruit library. It now runs on superzazu's MIT Z80, the one Adafruit_Arcade_Machines uses for Pac-Man and Galaga, through an adapter (`z80.h`, `rm_sms_z80.c`). The adapter provides the MAME-style interface SMS Plus expects: time slices, cycle counts mid-instruction for the VDP's H/V counters, a level-triggered IRQ and an edge-triggered NMI. SMS Plus compiles against it unchanged.
  - **The ColecoVision BIOS is left out.** retro-go's copy includes it as a header (8 KB of copyrighted firmware), so ColecoVision isn't supported.
  - **Open question for legal review:** `sn76489.c` (Maxim) states no license.
- **No FM sound:** retro-go has the YM2413 emulators disabled, so Japanese FM music isn't emulated (the FM files aren't vendored).
- **`rm_sms`** (`src/machines/sms/rm_sms.{h,c}`, C because SMS Plus's headers define macros named `bitmap`, `cart`, `input`, `option`):
  - **Frames:** a 256x192 RGB565 picture, or the Game Gear's 160x144 window. The core keeps colors byte-swapped for retro-go's displays; the glue swaps them back.
  - **Timing:** every game runs at NTSC timing, 59.92 Hz. PAL-only games would need 50 Hz pacing; not done.
  - **Audio:** mixed to mono with a gain of 8 (peaks 6,600-15,000, level with the other systems), exactly 534.02 samples a frame at 32 kHz.
  - **Battery saves:** retro-go never saved cartridge RAM, so the glue does. It saves the 32 KB when a game has used it and its CRC changed, through a temp file. Check: *Phantasy Star* formats its save on the first boot; on the second it loads the save and writes nothing.
  - **Save states** use SMS Plus's format plus a small trailer holding the cycles the last instruction ran past the frame, which the format leaves out. Without it *Sonic* drifted 133 frames after a load (193/200); with it, 200/200. *Alex Kidd* and *After Burner* also match 200/200.
  - **ROMs:** a 512-byte copier header is skipped, and the ROM is padded to whole 16 KB pages.
  - **Buttons:** B is button 1 and A is button 2 (where they sit on the pad). START is the console's Pause on a Master System, START on a Game Gear.
- **Fixes to SMS Plus:**
  - **Out-of-bounds read:** reading the H/V counter just past the end of a frame read one past the 262-entry table (*Choplifter*, *Golden Axe Warrior*, *OutRun*, under AddressSanitizer). It now wraps into the next frame's first line.
  - **Host and board alike:** `uint32` was `unsigned long`, 64 bits on a computer; it's now `uint32_t`.
  - **Game database:** it was off outside retro-go (CRC stubbed to 0); it now uses `rm_crc32`.
- **Library hygiene:** `state.c` and `sound.c` are renamed `sms_state.c` and `sms_sound.c` (the archive needs unique names), and `cpu/` and `sound/` are flattened (Arduino's include path). `LICENSES/GPL-2.0-or-later.txt` is added. REUSE lint passes.
- **Sweep:** all 119 Master System games on the card pass, 900 frames each with presses under AddressSanitizer and a time limit.
- **Game Gear:** the card has no `/roms/gamegear` yet. The Game Gear path (`--system gamegear`) runs, showing a 160x144 window at 5x, but no real Game Gear game has been tried.
- **Launcher preview:** both systems play like the others. Master System is 768x576 (3x); no "Crop overscan" row.
- **Board:** `sms_selftest` (first game in /roms/mastersystem and /roms/gamegear, 600 frames each) compiles. On the computer a frame takes about 0.1 ms. superzazu's Z80 goes through two function pointers per memory access; if the board needs it, the next steps are IRAM placement and a direct path for plain ROM/RAM reads.
- **Not yet:**
  - Codemasters games that use 224-line modes show their first 192 lines;
  - SG-1000 (the core supports it; the catalog has no system for it);
  - PAL timing.

## #36 PC Engine / TurboGrafx-16: PCE-GO (2026-11-17)

- **Core: PCE-GO from retro-go** (`src/machines/pce/core/`), GPL-2.0-only, the same retro-go commit as the other cores. It descends from HuExpress, Hu-Go! and Bero's emulator, all GPL. Nothing non-commercial in it and no firmware: a clean vendor. It runs HuCards only (no CD-ROM²); HuCards have no battery saves.
- **`rm_pce`** (`src/machines/pce/rm_pce.{h,c}`):
  - **Frames:** PCE-GO's `RunPCE()` loops forever, so the glue calls `pce_run()` once a frame and supplies the three host hooks itself (frame buffer, input, vsync).
  - **Audio:** the PSG runs in stereo and is mixed down in the glue, because upstream's mono path has an odd-length overflow and mixes up the master volumes. It's mixed 10 times a frame from a new scanline hook, as retro-go does from its audio task; that matters for sample playback (DDA). The result is exactly 534.89 samples a frame at 32 kHz.
  - **Palette:** fixed at 256 colors (the core reduces the PC Engine's 512), so the RGB565 table is built once.
- **Pictures that change size.** Games pick their own size: most are 256x240, *Galaga '90* is 224x240, *Yo, Bro* switches to 352x208 for its title screen. `rm_machine` gained `video_format()`, the frame's size and shape (NULL for fixed-size cores), and `game_host` and the launcher refit the picture whenever it changes.
  - **Shape** comes from the dot clock. 256x224 shows at 4:3, which makes a 5.37 MHz pixel 7:6; widths up to 288 use it, the 7.16 MHz clock (up to ~352) has 3/4 the pixel width, and 10.7 MHz has half. Checked on *Yo, Bro*: its logo is the same size and shape in the 256- and 352-wide modes.
  - **On screen:** 256x240 shows at 896x720 (3x), 352x208 at 924x624.
- **Fixes to PCE-GO found by the sweep:**
  - **Picture past the frame buffer:** a game can set a taller or wider picture than the 352x242 buffer, and the end-of-frame flush could draw line 242 of 242. *Legend of Hero Tonma* and *Ninja Spirit* wrote past the buffer. The size and the lines drawn are now clamped.
  - **Sample playback past its buffer:** each value is written three times with the end checked only between values, so up to 5 values landed past the mixing buffer on the stack (*Bonk's Adventure*, *Blazing Lazers*, *Devil's Crush*). Now bounded.
  - **ROM fix-up table:** the CRC was stubbed to 0 outside retro-go, which disabled it (Blazing Lazers' two-part ROM, Populous, Tonma's encoding). It now uses `rm_crc32`.
- **Results:**
  - **Sweep:** all 96 PC Engine games on the card pass, 900 frames each under AddressSanitizer with presses and a time limit.
  - **State tests:** Bonk's Adventure, Blazing Lazers, Devil's Crush and Galaga '90 all match 200/200 (states are 77 KB).
  - **Speed:** about 0.12 ms a frame on the computer.
- **Launcher preview:** PC Engine games play like the others, with no "Crop overscan" row. `pce_selftest` (board) compiles: 743 KB.
- **Not yet:** CD-ROM² games; the SuperGrafx (`sgx`); the TurboGrafx's 6-button pad.

## #37 Genesis / Mega Drive: a do-not-ship prototype on GwENESIS (2026-11-17)

- **Licensing blocks a real Genesis core.** retro-go's GwENESIS is AGPL-3.0, and it bundles:
  - a Musashi 68000 copy that says non-commercial only (upstream Musashi has been MIT since 2013);
  - Marat Fayzullin's Z80, "not allowed to distribute this software commercially";
  - a YM2612 from MAME (GPL-2.0+ now) with Genesis Plus GX changes (that project is non-commercial).

  The other candidates are no better: ClownMDemu is listed as AGPL-3.0, and Genesis Plus GX and PicoDrive are non-commercial. AGPL-3.0 also can't share one firmware with the GPL-2.0-only NES, Game Boy and PC Engine cores.
- **Decided (John, 2026-11-17): prototype as is, privately, marked do-not-ship**, to see it run and measure speed before the license question is settled. See `prototypes/genesis/README.md`.
- **Kept out:**
  - The core is never committed: `prototypes/genesis/fetch_core.sh` downloads it at the pinned retro-go commit into a gitignored folder, plus a flattened copy for the board sketch.
  - Nothing is under `src/`, so the library can't build it.
  - The host tools build it only if it's fetched (`RM_WITH_GENESIS_PROTOTYPE`, which registers "megadrive" in `rm_machine`).
- **Glue (`prototypes/genesis/rm_md.{h,c}`):**
  - **Frame loop:** retro-go's, 262 lines of 68000 + Z80 + VDP per frame, run by the host.
  - **Audio:** the YM2612 and the SN76489 at 53,267 Hz, mixed and resampled to 32 kHz (exactly 533.8 a frame). retro-go doesn't mix the SN76489 at all.
  - **Picture:** 320x224 or 256x224 through `video_format()`, both shown 4:3: 896x672 on screen.
  - **States:** save states through the core's tagged format. No battery saves (GwENESIS has no cartridge SRAM).
  - **Buttons:** A is C, B is B, SELECT is A as in retro-go, plus L as A and R as C.
- **Bugs found:**
  - **Our side:** retro-go's frontend declares `gwenesis_vdp_status` as an `int` where the core has a `short`, so every vblank wrote 2 bytes past it. The glue declares it right.
  - **The core's window drawing:** it drew the window from where plane A ends, correct only for a window on the right. A left window went off screen, past the line buffer (*Raiden Trad*, *Truxton* and their hacks). It now draws each tile at its own column; the fetch script applies this, plus a missing `<stdlib.h>`.
- **Results:**
  - **Sweep:** all 20 Genesis games on the card pass 900 frames under AddressSanitizer.
  - **State tests:** Space Invaders '91, Thunder Force III and MUSHA all match 200/200 (states are 147 KB).
  - **Speed on the computer:** about 0.2 ms a frame, twice the Master System.
  - **Board:** `prototypes/genesis/md_selftest` compiles (1.06 MB, 170 KB of globals, half the internal RAM). Whether the P4 keeps up waits for the board.

## #38 The shared game loop: src/game/rm_game (2026-11-17)

- **Why:** the "play a game" logic lived in `launcher_host/main.cpp`. The board's sketch needs exactly the same logic, so it's now in the library as `rm_game`, and the preview is a thin platform around it. What the Mac tests is what the board will run.
- **What `rm_game` does:**
  - **Starting:** loads the ROM (`rm_rom_load`) and starts the system's core.
  - **Pacing:** runs frames at the system's own rate. After a stall of more than 6 frames it skips ahead instead of racing.
  - **Hotkey:** Select + Start, or Select held 0.8 s. The buttons that closed the menu don't reach the game until released.
  - **Pause and resume:** resume re-applies settings and refits the picture, and pacing restarts from the paused frame.
  - **Menu actions:** save, load (declined if the slot is empty), reset, quit, each with its note text.
  - **Video modes:** it refits the picture when the core changes video mode.
- **What the platform supplies** (`rm_game_platform_t`):
  - `now_ms`;
  - `present(frame, fmt, rect, refit)`: the core's frame plus where it goes on the 1280x720 screen. The preview blits it in software; the board will hand it to the PPA.
  - `audio(samples, n)` and `audio_flush`.

  The platform also draws the menu and the notes.
- **New behavior:**
  - **Battery saves every 5 s** of game time, and on pause. They used to be written only at quit, so a power cut lost them; `save()` writes only when something changed.
  - **"Save state on exit"** (`game.autosave`, on by default) writes `<rom>.auto` at quit.
  - **"Load state on start"** (`game.autoload`, off by default) resumes from it. Both settings were already in Game settings but did nothing.
- **Tests:**
  - **`extras/tools/game_test`:** 38 checks on a simulated clock with the real NES core (pacing, a 2 s stall running one frame then catching up, both hotkeys, menu-closing buttons, pause/resume, every action, the exit state, autoload on and off), clean under ASan/UBSan. It reuses game_host's compiled cores.
  - **Launcher regression:** Tetris (play, menu, "Saved to slot 1", quit back to the list), and "Load state on start" relaunching on the exact quit frame.
  - **Board:** the library compiles with `rm_game`, with no warnings.
- **Next on this path:** the audio ring buffer feeding I2S, and the board sketch's `present` through the PPA, with the game loop in its own task.

## #39 The audio ring: src/audio/rm_audio_ring (2026-11-17)

- **What:** the buffer between the game loop (producer: one frame of mono samples at a time from `rm_game`'s audio hook) and the audio output (consumer: the board's I2S task, the preview's SDL audio thread). One producer, one consumer, lock-free.
- **The Arcade Machines `console_audio` pattern:**
  - prefilled with silence to a target level (4096-sample ring, target 1024 = 32 ms at 32 kHz);
  - the level is nudged back by at most 3 samples a frame (dropping from a frame's end when high, repeating its last sample when low), with a 128-sample deadband;
  - the volume is applied on the producer side, so the consumer only copies.
- **Changes from console_audio:**
  - **Atomics, not `volatile`:** `head` and `tail` are acquire/release, which orders the samples between the P4's two cores.
  - **Pause:** the consumer plays silence and takes nothing.
  - **Restart, lock-free:** the producer marks where the old audio ends and prefills silence after it, and the consumer skips to that mark at its next pull. Until then the producer measures the level from the mark, so stale audio can't make it drop samples. The mark is retired once passed, because the signed index comparison would turn wrong again after 2³¹ samples (~18 hours).
- **Volume:** the "sound.volume" setting (0-100 %) maps to a squared curve; 70 % is about half the amplitude (-6 dB), 0 % is mute.
- **`rm_game` hooks:** `audio_flush` became `audio_pause` (pause, quit), and the new `audio_resume` is called at start and resume (ring restart and volume).
- **Launcher preview:** game audio now goes into the ring, and SDL's audio thread pulls from it in a callback (previously `SDL_QueueAudio`). The Mac exercises the same two-thread arrangement as the board. The audio device opens before the game starts.
- **Tests:**
  - **`extras/tools/audio_ring_test`:** 26 checks. Ten simulated minutes at ±0.2% and ±0.5% audio-clock error: no underruns or overruns, the level within ~1,100 of the target, and the drops and repeats equal the clock difference (34,560 over 9 minutes at 0.2%). Plus restart (no stale audio, exactly the prefill), pause, volume and overflow, and a real two-thread run checking a numbered ramp arrives in order (325,000 samples, none out of order). Built twice: ASan + UBSan, and ThreadSanitizer (no reports).
  - **Real-time check:** Tetris through `rm_game`, the ring, and CoreAudio pulling at its real 32,000 Hz, silent. 12 seconds with a 0.5 s pause and resume: 0 underruns, 0 overruns.
- **Found by the real-time check:** opening the audio device after starting the game lets the game run a burst of frames meanwhile, starting the ring ~2,000 samples over target, which the gentle correction takes 10+ seconds to work off. Fixed by order: output first, then the game. The board sketch must do the same.
- **Noted:** SDL's dummy audio driver consumes ~4.8% slow, far beyond the ±0.56% the correction can absorb; it isn't a model of real audio clocks.
- **Next:** the board's consumer, an I2S task (`i2s_channel_write` from DMA-sized pulls) on the MAX98357.

## #40 Licensing decision; Genesis becomes a real core (2026-11-17)

- **Decided (John, 2026-11-17):** Retro_Metro is non-commercial use (an educational Learn Guide, no purchase required), so cores with non-commercial terms are cleared: **Genesis (GwENESIS) and SNES (snes9x-derived)**. Earlier the same day: the project can be GPL-3. Recorded per core in each VENDORED.md and in `REUSE.toml`, with the non-commercial texts as `LICENSES/LicenseRef-Musashi-NonCommercial.txt` and `LicenseRef-Fayzullin-Z80.txt`.
- **Still open, separately:** whether gnuboy (Game Boy) and PCE-GO (PC Engine) are GPL-2.0-only or "or later". retro-go's README just says "GPLv2". It only matters for combining them with GPL-3/AGPL code in one firmware.
- **Genesis moves from `prototypes/genesis` to `src/machines/md`:**
  - **Core:** the flat copy with the fixes applied in place and marked (window tiles at their own column, `<stdlib.h>`, the GCC 14 pointer-type pragma).
  - **Glue:** `rm_md` in `src/machines/md/`.
  - **Registration:** "megadrive" in `rm_machine` unconditionally.
  - **Board sketch:** `examples/SelfTest/md_selftest`.
  - **Removed:** the fetch script, the gitignored core folder and the `RM_WITH_GENESIS_PROTOTYPE` flag.
- **Checks:**
  - **Sweep:** all 20 Genesis games pass the AddressSanitizer sweep on the vendored copy.
  - **Builds:** the host tools build it normally; `game_test` 39/39.
  - **Board:** `md_selftest` builds from the library (1.06 MB, 170 KB of globals). Every sketch that uses `rm_machine` now carries those 170 KB; if the launcher runs short of internal RAM, the core's big arrays can move to PSRAM.
- **Courtesy:** Marat Fayzullin's Z80 license asks to be told of changes to his files. The only change is the compiler pragma line.

## #41 Super Nintendo: pico-snesPlus's snes9x (2026-11-17)

- **Core:** the snes9x derivative from Frank Hoedemakers' pico-snesPlus (ndssfc/CATSFC lineage, forked from retro-go's snes9x, tuned for the RP2350 with PSRAM), in `src/machines/snes/core/`. See its VENDORED.md. Licensing was cleared with Genesis (#40).
- **Why this one and not retro-go's:** expansion chips. The card's *Kirby Super Star* (SA-1) and *Yoshi's Island* (Super FX 2) need them. Save states, which pico-snesPlus had dropped, are added back from retro-go's `snapshot.c`.
- **Porting:**
  - **Names:** the `.c` files are renamed `snes_*` (the library archive needs unique names).
  - **Build settings:** pico-snesPlus's compiler flags live in `rm_snes_config.h`, included first by every `.c` (an Arduino library can't set flags). The Pico linker-section attribute is defined empty.
  - **Port layer:** our own `rm_snes.c` replaces the RP2350 one: two-tier allocation through `heap_caps_malloc` on the board, a 512×480 full-frame renderer, the joypad, stubs.
  - **Boot order:** the same as pico-snesPlus: APU, memory, sound, playback rate, `LoadROM(NULL)`, reset, display, graphics.
- **Picture:** sizes change per game, 256×224 mostly, 512-wide in DKC's intro, up to 480 lines interlaced. `video_format()` anchors 256×224 at 4:3.
- **Audio:** `S9xMixSamples` mixes on demand, so each frame takes exactly its share (533 at 32 kHz) and mixes it to mono.
- **Buttons:** the SNES pad needs X and Y. The launcher's and machines' masks gain `X` (bit 10) and `Y` (bit 11). The preview keyboard has S = X and A = Y, and game_host takes `x y l r`.
- **The one memory bug:** the sweep's 7 failures (of 19) were a single cause, in our glue. A tile clipped at the left edge reads the depth buffer a few pixels before x = 0, which on line 0 is before the allocation. There's now a line of guard space before and after the buffers. All 19 pass.
- **Results:**
  - **Gameplay:** Super Mario World, Donkey Kong Country, Kirby Super Star (SA-1), Yoshi's Island (Super FX), Super Mario Kart (DSP-1, racing) and Mickey Mania all play.
  - **Speed on the computer:** 0.12-0.14 ms a frame for plain carts, 0.24 for Super FX, 0.47 for the SA-1.
  - **State tests:** Super Mario World, Space Invaders and Darius Twin 200/200; DKC 199/200 (only the first frame after the load differs). States are 431 KB. Carts with an expansion chip decline save states (the snapshot doesn't hold chip state).
  - **Battery saves:** in pico-snesPlus's `.SAV` format, with its SPC7110 clock trailer.
  - **Board:** `snes_selftest` compiles: 791 KB, 54 KB of globals (snes9x allocates at run time).
- **Not yet:** chip save states; PAL timing; the mouse, Super Scope and multitap; interpolated sound (off, as on the RP2350).

## #42 Atari 2600: Stella, from libretro's stella2014 (2026-11-17)

- **Core:** Stella's emulation core as packaged by libretro's stella2014 (Stella 3.9.x, maintained since: newer cartridge types, determinism, memory safety), in `src/machines/a2600/core/`. GPL v2; recorded as GPL-2.0-only. Frank's emulators have no 2600 port, and Stella is the standard.
- **Porting:** the core is flattened into one folder with `.cxx` renamed `.cpp` (Arduino compiles `.cpp` and has no subdirectory include paths). KidVid's libretro file streams are mapped to stdio, and libretro-common is left out.
- **Glue:** `rm_a2600` drives the core as stella2014's `libretro.cxx` does: settings, cartridge and console, one TIA update a frame. Audio is the TIA's 31,400 Hz stereo, mixed to mono, DC-blocked and resampled to 32 kHz. Save states go through `StateManager` (Stella throws on a corrupt state; the glue catches that as "can't load").
  - **Found bringing it up:** input did nothing until the glue called the controllers' and switches' `update()` after setting the events, as `libretro.cxx` does.
- **Buttons:** fire on A or B (the joystick has one button), START is the console's GAME RESET, SELECT is GAME SELECT, and L/R hold the left/right difficulty switch at A.
- **Picture:** 160 wide and as tall as the game draws (Halo 2600: 210). 160×192 shows at 4:3, and taller frames show taller.
- **Board RAM:** the first board build had 284 KB of globals (86% of internal RAM). 205 KB of it was one table, `TIATables::PxPosResetWhen`, now allocated on the heap (PSRAM on the board) with the same indexing; globals are now 80 KB. Flash is 1.5 MB, mostly Stella's game database.
- **Results:**
  - **Halo 2600** (Ed Fries's free homebrew, the card's only 2600 game): the title, then gameplay with the joystick moving Master Chief between screens.
  - **State test:** 200/200 (states are 521 bytes).
  - **Speed:** 0.14 ms a frame on the computer.
  - **Launcher:** plays, menu, "Saved to slot 1" once the glue creates the save folder (it didn't at first).
  - **Board:** `a2600_selftest` compiles.
- **Not yet:** paddles, driving controllers, keypads and other controllers (the joystick only); PAL timing.

## #43 Box art cache (2026-11-18)

- **Why:** scraped art is usually 500-1000 px PNG or JPEG. Decoding it from the SD card and scaling it each time a cover appears would be slow on the board (plan, Phase 3).
- **What:** each picture is converted once, at the exact size it's shown, into LVGL's own image format: a `.bin` of raw RGB565, or RGB565A8 when the picture has transparency (marquees). LVGL then draws it 1:1, a file read and a copy with no decode or scaling.
  - **Sizes:** cover 263×360 (games view), thumb 132×180 (the covers on a system card), marquee fitted to the logo box beside the cover.
  - **Resizing:** an area average when shrinking (every source pixel counts: no shimmer or lost detail), bilinear when growing, with colors weighted by alpha so transparent edges don't darken.
- **Where:** `/retro_metro/cache/art/<variant>/<crc32 of the source path>.bin` (SD_CARD_LAYOUT.md). A cached file is used while it's newer than its source; a replaced cover is rebuilt at the next start.
- **When:** after the catalog scan, while the splash shows, one picture per `launcher_art_step()` ("PREPARING BOX ART n / total" on the splash), so it keeps animating. It decodes through LVGL's own image decoders, so it stays on the LVGL thread (LVGL isn't thread-safe) and will use the P4's hardware JPEG decoder once that's registered. The rescan action also converts new art.
- **Code:** `src/launcher/launcher_art.{h,cpp}` (internal). `set_art(img, path, variant)` shows the cached file when it's fresh; theme pictures pass `NONE` and aren't cached. The public functions are `launcher_art_begin/step/built` in `launcher.h`.
- **Checked on a scratch test card** (`build/artcard`: 1000×1369 PNG and JPEG covers, transparent marquees):
  - **Conversion:** 9 pictures in 92 ms on the computer.
  - **The cache is what's drawn:** the originals replaced by solid red and backdated still showed the real covers.
  - **Freshness:** touching them rebuilt the 6 cover pictures, which then showed red.
  - **The real card:** its 9 NES pictures converted in 145 ms.
- **Board, to measure:** a first boot with a lot of art decodes every picture once with LVGL's PNG/JPEG decoders. That could take a while for a big collection, so it may want the hardware JPEG decoder, or a way to prepare the cache on a computer (the preview already builds the same files).

## #44 Accented names: Montserrat from its TTF (2026-11-18)

- **Why:** LVGL's built-in Montserrat fonts are ASCII plus a few icons, so "Pokémon", "Astérix" and the like drew with gaps.
- **What:** the launcher renders Montserrat Medium (the same TTF LVGL builds its built-in fonts from) at runtime with LVGL's TinyTTF (stb_truetype), so every character in the font draws: all of Latin-1, Latin Extended-A (Ł, ő, ...), curly quotes, dashes, …, €, ™.
  - **The font:** `src/launcher/fonts/rm_montserrat_medium_ttf.c`, the 243 KB TTF as a C array (`xxd -i`), SIL Open Font License 1.1 (`LICENSES/OFL-1.1.txt`). It's only linked into sketches that use the launcher.
  - **The code:** `rm_font(size)` (`src/launcher/rm_fonts.h`) replaces every `&lv_font_montserrat_NN`. One TinyTTF font per size (14, 16, 20, 24, 28, 40, 48), created on first use, each with a 192-glyph cache, and each falling back to the built-in font of that size for the `LV_SYMBOL_*` icons (which live in the built-in fonts' private-use area).
  - **Without TinyTTF** (`LV_USE_TINY_TTF 0`), `rm_font()` returns the built-in fonts, as before.
- **Why not lv_font_conv:** bitmap fonts with Latin-1 would mean a Node tool in the build and a regenerated file per size. Rendering the TTF needs only what LVGL already has. A glyph is rasterised once and then comes from the cache.
- **Checked** (preview, scratch card `build/fontcard` with an accented gamelist.xml): names, the description, developer and genre render correctly, layout and line heights are unchanged, and the menu icons still draw.
- **Board, when the launcher sketch exists:** its `lv_conf.h` needs `LV_USE_TINY_TTF 1` (`LV_TINY_TTF_FILE_SUPPORT 0`), as in `extras/tools/launcher_host/lv_conf.h`. To measure there: the first-draw cost of a screen full of new glyphs, and the RAM for the 7 glyph caches. If either is a problem, drop the cache size or pre-render the common sizes with lv_font_conv.

## #45 Controller settings and remapping, per-system layouts (2026-11-18)

- **Two steps from a controller to a game** (`src/input/rm_controls.{h,cpp}`):
  1. **Controller to launcher buttons.** A USB pad's buttons by position (`USB_PAD_SOUTH`, ...) become `RM_BTN_*` through `rm_controls_from_pad()` and the **Button layout** setting (`input.layout`):
     - Nintendo puts A on the right face button.
     - Xbox puts A on the bottom one.
     - L2/R2 also press L/R. Home becomes the new `RM_BTN_MENU`, which always opens the in-game menu.
     - The menus use the same buttons. The board's input code calls this function.
  2. **Launcher buttons to a system's buttons.** `rm_controls_apply(system, held)` runs in the shared game loop (`rm_game_tick`) and in `game_host`. Each system has a table of its buttons, named as on its controller, each with the controller buttons that press it by default.
- **Default layouts:**

  | System | Defaults |
  |---|---|
  | NES, Game Boy, GBC | A, B, Start, Select as named |
  | Master System | Button 1 = B, Button 2 = A, Pause = Start |
  | Game Gear | Button 1 = B, Button 2 = A, Start = Start |
  | PC Engine | I = A, II = B, Run = Start, Select |
  | Genesis | A = Y or L, B = B, C = A or R, Start |
  | SNES | all twelve as named |
  | Atari 2600 | Fire = A or B, Game Reset = Start, Game Select = Select, difficulty switches = L/R (A while held) |

  Every table also has the D-pad, so it can be remapped too.
- **The cores now read one bit per button.** The extra buttons that used to be wired inside two machines moved into the defaults above:
  - Genesis A no longer comes from Select. It now comes from Y or L.
  - The 2600's fire is the A bit. A and B both still press it by default.
- **Remapping:** any of a system's buttons can be given one controller button, or None. Default goes back to the table.
  - **Saved** per system in settings.json as text, for example `"map.megadrive.a": "L"`. These are new text-valued settings: `rm_settings_get_text`/`set_text` for `map.*` keys, cleared by Reset all settings.
  - **Ignored when invalid:** entries that aren't a button name.
  - **Cached:** the resolved table is rebuilt only when a remap changes (`rm_settings_text_generation()`), so the per-frame cost is a loop over at most 12 entries.
- **Where it's edited:**
  - Main menu > Controller settings > **Button mapping**, a page per system ("Genesis buttons").
  - The same page from the in-game menu's and View options' **Buttons** row, for the system you're in.
  - On a button row, left/right steps through Default, each controller button, then None. **A** then "Press a button..." takes the next controller button pressed. It waits for A to be let go first, and gives up after 5 s.
  - Rows that differ from the default show brighter. **Reset to defaults** clears that system's remaps.
- **The hotkey always uses the controller's own buttons** (Select+Start or hold Select, plus Home). Remapping Start or Select never locks you out of the menu.
- **Checked:**
  - `settings_test` (251 checks): every table, defaults, set/step/reset, save and load, junk entries, the USB layouts.
  - `game_test` 39/39.
  - Balloon Fight in `game_host` with `--set map.nes.start=Y`: physical Start no longer leaves the title screen (identical to no input), and Y starts the game (identical to plain Start).
  - In the launcher preview: menu, capture and left/right, the saved file, and the in-game Buttons page.
  - On the board: `md_selftest` and `usb_gamepad_selftest` compile.
- **Gamepads in the preview:** `launcher_host` reads any controller SDL knows (Xbox, PlayStation, Switch Pro, 8BitDo...; hot-plug). It turns SDL's buttons into `USB_PAD_*` positions, then calls `rm_controls_from_pad()` with the Button layout setting, the same path a USB pad takes on the board. The left stick moves the D-pad there when "Left stick moves the D-pad" is on.
- **Not yet:**
  - The "Left stick moves the D-pad" setting does nothing on the board yet; the USB decoder always merges the stick.
  - Per-player maps, for when there are 2+ pads.
  - Turbo buttons.
  - Per-game (rather than per-system) remaps.


## #46 The I2S audio task: the ring's consumer on the board (2026-11-18)

- **What:** `src/hal/rm_hal_audio.h` (contract) and `src/boards/metro_p4/audio_metro_p4.cpp` (Metro P4). `hal_audio_init(rate)` starts the I2S output on the MAX98357 (BCLK D2, LRC D3, DIN D4) and a task that plays the audio ring forever. `hal_audio_get_stats()` reports blocks written, write errors and the longest pull.
- **Transport:** ESP-IDF's `i2s_std` driver from arduino-esp32's prebuilt libraries (no sdkconfig changes), not the core's `ESP_I2S` wrapper. That gives direct control of the DMA sizes and `auto_clear`. Philips format, 16-bit, stereo, master, no MCLK (the MAX98357 makes its own from BCLK).
- **The task (`rm_audio`):**
  - Pinned to core 0, priority 6. That is above the USB host tasks (5, also on core 0) and away from the game loop, which goes on core 1.
  - Each pass pulls 256 mono samples from the ring, copies each into both stereo slots, and writes the block with `i2s_channel_write()`.
  - The write blocks until a DMA buffer is free, and that is the pacing; there is no timer.
  - The ring gives silence when it's empty or paused, so the clocks never stop. The MAX98357 mutes without clocks and pops when they return.
- **Sizes:** one block = one DMA buffer = 256 frames = 8 ms at 32 kHz (the Arcade Machines transport's block). There are three DMA buffers (24 ms) on top of the ring's 32 ms target.
- **auto_clear:** if the task ever falls behind, DMA sends zeros rather than replaying a stale buffer, which would buzz.
- **Why stereo, not mono slot mode:** the duplication is 256 copies per 8 ms. The driver's mono mode has differed between chips in which slot it fills, so the copy behaves the same on every chip and IDF version.
- **Order** (from #39): `rm_audio_ring_init()`, then `hal_audio_init()`, then start the game.
- **`examples/SelfTest/audio_selftest`:** stands in for a game.
  - Every 1/60 s (deadlines computed from a frame count, so there is no drift) it pushes a frame of 533/534 samples: 440 Hz sine, a 100 Hz-4 kHz exponential sweep, a 2 s pause (ring pause, then restart as a game resumes), and 440 Hz at 70/40/10 % volume.
  - Once a second it prints the I2S clock's measured rate, the ring depth and its minimum, underruns and overruns, the correction's drops and repeats, the longest pull, and write errors.
- **Checked:** `audio_selftest` compiles for the Metro P4 (`--warnings all`, none from the new files): 410 KB flash, 41.5 KB RAM. **Not run:** the board is dead (#13), so this awaits the replacement. On the board, check:
  - the measured rate is within ~0.5 % of 32000 (the ring's correction limit);
  - "under" stays 0;
  - there is no pop around the pause.
- **Next:** the NES on the board, with this as its audio. Start the output before the game loop task.

## #47 Threads: the catalog scan and the game loop off the UI thread (2026-11-18)

Both are board-agnostic modules. The preview runs them on real threads (`std::thread`), so the Mac tests the threading the board will use. The board launcher sketch doesn't exist yet; it will start them as FreeRTOS tasks.

- **Catalog scan: `src/catalog/rm_catalog_job`.**
  - The platform starts a worker that calls `rm_catalog_job_run(root)`. The UI thread polls `rm_catalog_job_status()` (the latest log line, for the splash) and `rm_catalog_job_done()`, running LVGL in between.
  - **Status:** a ~100-byte buffer under a mutex.
  - **Done:** a release/acquire flag, so the finished catalog is visible to the UI's core.
  - **The box art cache stays on the UI thread.** It uses LVGL's image decoder, and LVGL isn't thread-safe. It already converts one picture between redraws.
  - **Preview:** startup scans on a `std::thread` while the splash animates. The menu's Rescan is still synchronous.
  - **`extras/tools/catalog_job_test`** (ASan+UBSan, and ThreadSanitizer): 20 threaded scans of the test card, polled in a tight loop. Each is identical to a direct scan (a 57 KB fingerprint of every entry). A missing root also finishes. No TSan reports.
  - **`catalog_selftest` stage 3** now scans in a 16 KB task on core 0, as the launcher will. It polls every 5 ms (the splash's frame) and prints how much of the task's stack the scan used. The launcher sizes its scan task from that measurement.
- **Game loop: `src/game/rm_game_runner`.** `rm_game` is single-threaded, so it is handed between threads, never shared.
  - **Ownership:** one atomic state says who owns the game. UI: none, starting, in-game menu, stopping. RUN: the game thread ticks. MENU: the game thread saw the hotkey, paused, and gave it back. RESUME: the UI closed the menu.
  - **Hand-overs** are release/acquire pairs.
  - **Buttons** cross as one relaxed atomic.
  - **The game thread is the audio ring's producer** while it owns the game; `rm_game_resume` and `rm_game_pause` run on it.
  - **Preview:** a game thread for the life of the program. Frames cross through a back buffer under a mutex, which the UI copies into the LVGL image when there is a new one. Headless (`--script`) runs tick inline on the simulated clock, so scripts stay deterministic. The NES run, in-game menu, resume and quit match before and after.
  - **On the board:** a task on core 1 (USB host and audio are on core 0). It presents straight to the display through the PPA, and LVGL is idle while a game plays.
  - **`extras/tools/game_runner_test`** (ThreadSanitizer) runs three threads as on the board: a real NES game on the game thread with the real clock, the "UI" thread, and an audio thread pulling the ring.
    - The game plays 1 s (59-60 frames).
    - Then 25 hand-overs: hotkey; the UI owns the game, paused with no frames; every fifth hand-over saves a state from the UI thread; then resume and frames again.
    - Then quit from the menu, after which the game thread idles.
    - 137 checks, and five runs with no TSan reports.
- **Found by `game_runner_test`: a race in the audio ring (#39).**
  - **The bug:** the producer's writes checked for room from the restart floor, not from where the consumer had really read to. That applied to `rm_audio_ring_restart()`'s prefill (no check at all) and to `push`'s overflow guard.
  - **Why it matters:** after a resume, the producer could write over stale audio the consumer was still reading. In normal play the two are far apart, so it was never heard, but nothing in the code ensured that.
  - **The fix:** `room()` loads the real tail with acquire and is used for both writes. The floor still drives the level correction, as designed.
  - **Checked:** `audio_ring_test` 26/26 in ASan and TSan builds; `game_test` 39/39.
- **Board compile:** `rm_catalog_job` and `rm_game_runner` (std::mutex, std::atomic) build for the P4 with `--warnings all`. `catalog_selftest` compiles at 503 KB.

## #48 Arcade: six games from Adafruit_Arcade_Machines (2026-11-18)

- **What:** an "arcade" system (`/roms/arcade`) running Pac-Man, Ms. Pac-Man, Galaga, Donkey Kong, BurgerTime and Space Invaders. The machines are vendored from Adafruit_Arcade_Machines `4e8d03d`; the bridge is `src/machines/arcade/`. The source and every change to the vendored code are in `src/machines/arcade/VENDORED.md`, and the card layout is in `extras/SD_CARD_LAYOUT.md`.
- **A game is a MAME ROM set in a zip** (`pacman.zip`). The zip's name picks the machine.
  - **The catalog** lists only the sets Retro_Metro runs (`rm_arcade_title()` in `rm_systems.cpp`) under their titles. Other zips, and the `samples/` folder, stay hidden.
  - **ROM files** are read by name from the zip with the new `rm_rom_load_member()` (case ignored), else from the MAME parent's zip (`puckman` for `pacman`).
  - **`rm_rom_list_zip()`** serves Space Invaders, which lists its `/rom` folder.
  - **A missing file** is named in the error.
- **`rm_machine` gained `start_file`** (start from the game's path; `rm_game` then skips `rm_rom_load`) for systems whose game is several files. `game_host` uses it too.
- **The bridge implements the ArcadeHAL** (renamed `arcade_*`; see VENDORED.md):
  - **Storage:** zip members and sample files, in memory.
  - **Video:** the machine streams 240 scanlines of a 320x240 canvas. It is set to its tate rotation (top on the left) with aspect stretch off, so the raster lands 1:1, and is turned upright into a native frame (Pac-Man 224x288, Donkey Kong 224x256, BurgerTime 240x240) with a 3:4 display aspect.
  - **Audio:** the 22,050 Hz fill callback is pulled once a frame and linearly resampled to 32 kHz.
  - **Input:** each game's `*_input_update()`.
  - **Controls table "arcade":** Coin = Select, 1P Start = Start, Button 1 = A (and B), 2P Start = X. The frame rate is per game (Pac-Man 60.61, BurgerTime 57.44, Invaders 59.54).
- **Mac builds:** `extras/tools/host_common/build_arcade.sh` builds everything arcade into `libarcade.a` (vendored code with warnings off, the bridge with them on, the Arduino stand-in `shim/Arduino.h`). The launcher preview, `game_host`, `game_test` and `game_runner_test` link it.
- **Checked:**
  - In `game_host` and the preview: all six boot, take a coin, start and play, with sound. 1500 frames each in well under 1 ms a frame on the Mac.
  - Pac-Man shows no "HIGH SCORE" or "CREDIT" labels with this card's set. Arcade Machines' own `pacman_host` shows the same, and Ms. Pac-Man shows them.
  - Galaga's power-on test runs ~15 s and ignores coins until done, as on the real board.
  - `game_test` 39/39; `game_runner_test` 137 (TSan clean); `catalog_job_test`; `rom_loader_host --test` 32/32 plus every game on the card; `reuse lint` clean (BSD-3-Clause added for the MCS-48).
- **Board: internal RAM.** The first board link of every core together (a scratch sketch starting the arcade machine) failed, 350 KB over.
  - **Before the arcade games:** the console cores alone use 273 KB of the 320 KB of static data space (83%).
  - **Fixed:**
    - the bridge's 154 KB canvas and its audio buffers went to the heap;
    - the machines' 25 arrays of 2 KB or more (~205 KB) became `RM_PSRAM_ARRAY` pointers (`src/arch/rm_psram.h`), allocated zeroed in PSRAM at startup;
    - output is byte-identical before and after (all six, screenshots and audio).
  - **Now:** it links at 295 KB (90%, 32 KB free); the arcade system costs ~22 KB of internal RAM.
  - **Next squeeze, when the launcher sketch needs room:** the Genesis core's static tables (`gwenesis_bus` 73 KB, `ym2612` 51 KB).
- **Screen rotation** (`game.arcade_rotation`): a global "Arcade screen rotation" under Game settings, and a per-system "Screen rotation" row under Arcade settings in View options and the in-game menu, shown only for Arcade.
  - **Choices**, named as in Batocera (the picture turned clockwise by that much):
    - 0 Degrees: upright (yoko), the default;
    - 90 Degrees: tate, top on the right;
    - 180 Degrees: upside down, for a cocktail table;
    - 270 Degrees: tate, top on the left.

    Tate is for a display turned on its side: the picture is drawn sideways, its long axis across the screen, at 4:3.
  - **How:** the bridge builds the frame from the tate canvas per choice (270 Degrees is the canvas as it is). `configure()` re-reads the setting at start and when the in-game menu closes, and the game loop refits when the format changes.
  - **Checked:** Donkey Kong in all four; yoko byte-identical to before; the menu row changes the picture on resume.
- **DoLA theme:** an "ARCADE" system logo (`make_dola_theme.py`'s tables; written to the card on its own with `dola_logo()`, which needs no art package).
- **Not yet:**
  - Lunar Rescue: not planned;
  - save states (the menu's Save state declines);
  - running on the board.

## #49 The board sketch: examples/RetroMetro (2026-11-18)

- **What:** the console on the board, compiled but not yet run (the board is dead, #13). It does what the launcher preview does, on the board's HALs.
  - **Startup:** SD card, themes, settings; the display and the PPA; LVGL; the I2S output (before any game, #39); USB host.
  - **The game task** on core 1 (`rm_game_runner`, #47).
  - **The splash** while the card is scanned in a task on core 0 (`rm_catalog_job`) and the box art is cached between redraws.
  - **The launcher**, fed by every USB pad through the Button layout.
- **LVGL 9.6.0** from the Library Manager, configured by the sketch's own `build_opt.h` (`LV_CONF_SKIP` plus `-D` options, the preview's `lv_conf.h` settings). Nothing to copy into the libraries folder. TJPGD stands in for libjpeg-turbo; it is known to fail on the theme backgrounds (Phase 3: a P4 hardware-JPEG decoder).
  - **Why self-tests don't pull LVGL in:** Arduino adds LVGL to a sketch's include path only when the sketch includes it, and the launcher's files compile to nothing without it (`__has_include`).
- **Display HAL: double buffering.** Two framebuffers. `hal_display_back_buffer()` and `hal_display_swap()`: hand the driver its other framebuffer (no copy), then wait for the end of the next frame (`on_refresh_done`), so the old one is free. `hal_display_framebuffer()` is still the one on screen, so the self-tests are unchanged.
- **Blit HAL (`rm_hal_blit.h`, `blit_metro_p4.cpp`):** PPA scale-rotate and fill.
  - **Rectangles** are landscape (`RM_SCREEN_W` x `RM_SCREEN_H`). The board file turns each into the native block: landscape (u, v) is native (719 - v, u) (#7), so the PPA's rotation is 270, counter-clockwise.
  - **Source cache** is written back before each blit.
- **The screen:**
  - **Launcher:** LVGL draws the 1280x720 landscape into one PSRAM canvas, in direct mode. On the last area of each refresh the whole canvas goes through the PPA onto the back buffer, then the buffers swap.
  - **During a game:** LVGL is idle, and the game task presents each frame the same way, scaled to `rm_video_fit`'s rectangle, clearing the borders of both buffers after a refit.
  - **In-game menu:** LVGL again, over a still of the last frame scaled with `rm_video_blit_rgb565` into a PSRAM image on the top layer.
- **Internal RAM.** The first link of everything (every core, the arcade machines, LVGL) left 8.5 KB of internal RAM for static data, too little for the task stacks.
  - **Moved to PSRAM** with `RM_PSRAM_ARRAY`:
    - the Genesis core's 68000 RAM, Z80 RAM and FM tables (118 KB);
    - the glue's audio buffers (PC Engine, SNES, 2600, Game Boy, the game loop; 40 KB).
  - **The macro is now a GCC constructor function**, so it works in C files too.
  - **Result:** 157 KB of static internal RAM, 48%, 170 KB free.
  - **Checked:** Genesis, SNES, PC Engine, Game Boy and 2600 games give byte-identical screenshots and audio before and after (`game_host` built at HEAD in a worktree, 900 frames, same input). `game_test` 39/39, `game_runner_test` 137 (TSan), `audio_ring_test` 26/26, the self-tests compile.
  - **Found on the way:** the host build scripts compiled the Genesis core without `src/` on the include path; fixed.
  - **Found on the way:** two of the core's files are CRLF; the edits keep that.
- **Sizes:** 3.85 MB of flash, 157 KB of static internal RAM.
- **First things to check on a working board:**
  1. **Orientation:** the launcher right way up. If it's upside down, the PPA angle is 90 and the native block is at (dy, 1279 - dx - dw); see `blit_metro_p4.cpp`.
  2. **Swap:** no tearing, and `hal_display_swap()` returns within a frame. If the panel never reports `on_refresh_done`, the 50 ms timeout shows as a 20 fps launcher.
  3. **Launcher frame rate:** the full-canvas PPA blit per refresh, and the parallax pan (Phase 3).
  4. **Memory:** the "ready:" line's free internal RAM and PSRAM.
  5. **Stack:** the scan task's stack use (`catalog_selftest` prints it), and the game task's, 32 KB (`uxTaskGetStackHighWaterMark`).
  6. **Each system's speed** with the PPA present, Genesis especially (its RAM is in PSRAM now).
  7. **Sound:** the audio, and the in-game menu's still.

## #50 The Mantapad in the launcher preview (2026-11-18)

- **What:** SDL has no layout for the Mantapad (081F:E401, "USB gamepad"), so the preview skipped it.
- **Fix:** the preview now builds an SDL mapping from the board's own table, for any pad the USB decoder knows by VID:PID with numbered buttons (the Mantapad, the Retro-bit Genesis).
  - **The table:** `usb_pad_known_buttons()` in `src/input/usb_gamepad_decode`.
  - **Buttons:** SDL's button numbers run from 0 in report order; the table's from 1.
  - **D-pad:** the pad's hat, or else its first two axes. The Mantapad has 10 buttons, 2 axes and no hat.
  - **Build:** the preview now compiles the decoder.
- **Checked by hand:** D-pad, A/B, L/R, Start, Select, and the in-game menu (Select + Start). All work.

## #51 Bezels, in Batocera's decorations layout (2026-11-18)

- **What:** artwork around the game, from `/bezels/<set>/` on the card (`extras/SD_CARD_LAYOUT.md`).
  - **Setting:** "Bezel" under Game settings, one choice for every system (not per system or per game: the set already picks the right picture for each), with Off (the default) plus each set found.
  - **Arcade rotation:** changing it in the in-game menu picks the matching bezel (upright or on its side) when the game resumes.
- **`src/video/rm_bezel`** (board-agnostic):
  - **Finds the sets** in `/bezels`.
  - **Picks the picture:** the game's `games/<system>/<rom>.png`, else `systems/<system>.png`, else `default.png`, using Batocera's system names (`mame`, `lynx`, `colecovision`). Vertical arcade games upright (0 or 180 degrees) prefer `mame-90`/`mame-270`.
  - **Reads the window** from the `.info` JSON's margins, scaled to 1280x720.
  - **A file that won't open** counts as missing. The test card's `arcade_1980s` set is broken links to a `default` set that wasn't copied, so those systems fall back to its `default.png`.
- **`rm_game_set_viewport()`:** the game is fitted into the bezel's window instead of the screen, with the usual aspect modes.
- **Conversion:** `launcher_bezel_load()` converts the PNG once into the art cache (`ArtVariant::BEZEL`, 1280x720 RGB565, flattened over black: the sets' alpha is on or off), then reads the raw pixels.
- **Drawing:** the bezel takes the place of the black border fill.
  - **Preview:** copied into the frame buffer on each refit.
  - **Board:** blitted by the PPA into both framebuffers after a refit, so there's no per-frame cost. The in-game menu's still starts from it.
- **Checked:**
  - In the preview with the card's `default_unglazed` set: NES in the TV (936x700 window), Game Boy in the handheld (610x611, the game at 3x), Donkey Kong in the tall arcade cabinet (`mame-90`, 616x702).
  - `settings_test` 268, `game_test` 39, `game_runner_test` 137 (TSan), `catalog_job_test`.
  - The board sketch compiles (static internal RAM unchanged, 48%).

## #52 Starting a game twice: state the cores kept between games (2026-11-18)

- **Bug:** in the preview, starting Space Invaders '91 (Genesis) a second time in one session drew garbage, in bands with pieces of the playfield (`reference/screengrabs/secondSI.jpg`). The first start after boot was fine. `game_host` runs one game per process, so it never saw this.
- **`game_host --restart-test`:** runs 600 frames, stops the core, starts the same game again in the same process, runs 600 more with the same input, and compares every frame.
- **Finding the cause:** a temporary snapshot of the program's writable memory (data and bss) after each start, diffed and named with `nm`. It listed what survives a restart.
  - **The cause:** the Genesis I/O chip's registers (`io_reg` in `core/gwenesis_io.c`). They have power-on values in their initializer and no reset, so a game's writes carried into the next start.
  - **Fix:** `rm_md_start` keeps their values from the first start and restores them on every later one.
  - **Also cleared at each start,** as at power-on: the 68000 and Z80 work RAM, and the rendered line buffer. Neither caused this.
- **PC Engine:** the restart test also showed its first 3 frames after a restart differing. The core's indexed picture (`g_xbuf`) wasn't cleared, so the last game's picture showed until the new one was drawn. Now cleared at start.
- **Checked:** the restart test passes 600/600 for every system: NES, SNES, Game Boy, Game Boy Color, Genesis, Master System, PC Engine, 2600, and all six arcade games. In the preview, three starts of Space Invaders '91 in one session give byte-identical screens. `game_test` 39, `settings_test` 268, `game_runner_test` 137 (TSan); the board sketch compiles.

## #53 Known issue: Fire Shark and Hellfire (Genesis) show no sprites (2026-11-18)

- **Symptom:** the playfield scrolls and the HUD draws, but there's no player plane and no enemies. The same at the first start, and before the PSRAM change (game_host at 4cfe647 gives identical pictures).
- **What it is NOT:**
  - **Not drawing.** Every frame, in vertical blank, the game DMAs 320 words from 68000 RAM (0xFF2CCA) to the sprite table at 0x3400 (register 5 = 0x1A, H40). The DMA, the table address and the sprite cache all agree.
  - **What's copied is an empty list:** every entry has Y = 0, size 0, tile 0x3E0, X = 0, and links 1, 2, 3 and so on. The game's own logic never fills it.
- **So it's emulation accuracy in gwenesis,** something these Toaplan games depend on. Suspects:
  - TAS write-back (ignored on the real bus);
  - the 68000/Z80 bus request and reset handshake;
  - VDP status bits the game polls (the FIFO isn't emulated; H/V counter details).
- **Next step when we come back:** trace the game's reads of the VDP, Z80 and I/O during play to see what it waits on, and compare with Genesis Plus GX. Truxton, also Toaplan, works.

## #54 Spare board bring-up: the console runs on hardware (2026-11-19)

A second Metro ESP32-P4 (chip rev v0.1), with the 5" Pi Touch Display 2. Rules after #13: USB-C straight to the Mac through a USB power meter; nothing in USB-A except, later, the Mantapad directly; no hubs; no battery-charging pads.

- **Before flashing:** it ran CircuitPython 11.0.0-alpha.3 under TinyUF2. CIRCUITPY is backed up in `reference/circuitpy_backup_6055F9F99137/`. The first esptool upload needs the ROM bootloader: hold BOOT, tap RESET, release BOOT at once. (Holding until the LED is purple starts TinyUF2 instead.)
- **Idle draw:** 50 mA at 5.2 V.
- **Self-tests, one at a time:**
  - **`display_selftest`:** all stages pass on the double-buffered display HAL. 18.8 ms per full fill+flush (as #7). Touch works. Landscape orientation as #7: native green (top-right) at the viewer's top-left. Peak 0.38 A.
  - **`sd_selftest`:** card detect active LOW. 4-bit at 20 and 40 MHz, 11.0 MB/s write, 2.7 MB/s read+verify at 40 MHz.
  - **`catalog_selftest`:** 9 systems and 715 games in 365 ms. The scan in a task matches and uses 2,888 of 16,384 bytes of stack. Games load at ~2.2 MB/s (SNES 1 MB in 463 ms, GBC 2 MB in 930 ms). The arcade "FAILED" is the self-test using the single-ROM loader on a ROM set.
  - **`usb_gamepad_selftest`, Mantapad direct:** 081F:E401 low speed, decoded by the board's table, ~125 reports/s. Every button by position. **Unplug is clean:** every teardown step ESP_OK, device count back to 0. That's the teardown written after #13, first run on hardware. 0.36 A.
- **Capturing serial without pyserial:** `stty` + `cat`, reopening across resets. **A capture holding the port breaks esptool** ("Serial data stream stopped", "chip stopped responding"): stop it before every upload.
- **`examples/RetroMetro`: four problems, each found from the board's log.**
  1. **Abort at boot, in `do_global_ctors`.** `RM_PSRAM_ARRAY` (#49) allocates in constructors. Arduino brings the PSRAM chip up at system init but adds it to the heap only in `initArduino()`, after the constructors. So the allocations fell back to internal RAM and the first big one aborted. **Fix:** `rm_psram_calloc()` adds PSRAM to the heap itself when the heap has none and the chip is up; `initArduino()`'s second add is refused.
  2. **The launcher flickered.** PSRAM was down to 2.9 MB: the splash's 800x600 frames (1.9 MB each, ARGB) filled LVGL's 8 MB image cache, and the panorama's layers then failed to decode on alternate frames. **Fix:** the cache is 4 MB; `launcher_create()` drops the splash frames; the in-game still is allocated only during a game.
  3. **Crash on plugging in the pad:** a stack protection fault in `loopTask` (inside `printf`, under LVGL). Arduino's loop stack is 8 KB. **Fix:** `SET_LOOP_TASK_STACK_SIZE(24 * 1024)`.
  4. **Opening the NES list and pressing down reset the board** ("not enough mem" from `sdmmc_read_sectors`, then `fopen()` aborting in newlib's lock init).
     - **Measured** with a temporary walk of the internal heap. The large blocks never changed, but free internal RAM fell from 115 KB to 84 KB on opening the list and to 33 KB after one press, leaving the largest free DMA block at 8 bytes. So it was thousands of tiny allocations: LVGL objects, styles, list nodes and the TrueType glyph cache. Arduino's malloc keeps blocks under 4 KB internal, and a 64-byte limit didn't help.
     - **Fix:** `heap_caps_malloc_extmem_enable(0)` at the start of `setup()`. Every ordinary malloc prefers PSRAM; drivers that need internal or DMA memory ask by capability.
     - **Now:** internal RAM holds at 175 KB free through browsing (lowest 157 KB). PSRAM settles as the image cache fills (10.4 to 4.6 MB), with 2.5 MB free during a game.
- **Working on hardware:** the splash, box art caching (~9.5 s first time), the launcher with the DoLA theme (no flicker), the Mantapad hot-plugged, the NES list, and Balloon Fight played and quit back to the launcher.
- **The sketch logs a memory line every 10 s** (free and lowest internal, free PSRAM) for bring-up.
- **Still open:**
  - **Slow launcher navigation.** Every LVGL refresh draws in software into PSRAM, then the PPA turns the whole 1280x720 canvas; to measure.
  - **Splash stutter** while box art converts: decodes compete for PSRAM.
  - **Internal RAM after a game:** it settled at 111 KB rather than 175 KB. Check that it doesn't keep falling game after game.
  - **Not yet tried:** sound (no amp yet), other systems, the 7" display and the LT8912B.

## #55 Launcher speed on the board, and the box art cache's names (2026-11-19)

- **Box art rebuilt at every boot.**
  - **Why:** the cache counted a converted picture as fresh when it was newer than its source. The board has no clock, so everything it wrote was dated 1980, older than any cover copied from a computer.
  - **Fix:** the cached file's name hashes the source's path, size and modification time, so a changed cover gets a new name, and a cached file is fresh when it exists.
  - **Result:** the second boot skips the conversion.
- **Measured** with a timing line every 10 s: frames per second, and per frame the drawing (refresh start to last flush), the blit, the swap wait, and how much of the screen was redrawn.

| | Draw | Blit | Swap wait | Frame rate |
|---|---|---|---|---|
| Idle (Ladyada animating, 26% redrawn), at first | 116 ms | 42 ms | 14 ms | 5.8 fps |
| Panning (100% redrawn), at first | 388 ms | 43 ms | 8 ms | 2.3 fps |

- **Why it was slow:**
  - **Every pixel was expensive** (0.4-0.5 µs): LVGL scaled and alpha-blended the DoLA city's three 3x layers in software from PSRAM. Nothing was redrawn needlessly.
  - **The PPA turned the whole canvas** onto the panel every frame (42 ms).
  - **The swap waited** for the panel.
- **1. The panorama flattened** (`launcher_set_flat_panorama(true)`, board only; the preview keeps parallax).
  - **Built once:** `art_flat_panorama()` composites the layers at their own size, scales the result 3x nearest-neighbour, and writes it as one RGB565 picture (3012x720, 4.3 MB) to `cache/art/pano/`, named by the layers' paths, sizes and times.
  - **Drawn 1:1:** loaded into PSRAM and drawn as an LVGL image variable: no cache, no decoding, no scaling.
  - **Seams:** the looping tiles overlap by 0 instead of a scaled layer's one source pixel.
  - **Cost:** the city scrolls as one piece, without parallax depth.
  - **Result:** idle drawing 116 -> 31 ms.
  - **Future:** flatten into one long image, or a background per system, permanently in the theme folder (the way Carbon and other EmulationStation themes work), and the runtime flattening could go.
- **2. Only what changed goes to the panel.** The flush joins the refresh's areas; the back buffer gets this refresh's box plus the last one's (it holds the picture from two refreshes ago). The first refresh, and the one after a game, copy everything into both buffers.
- **3. The swap overlaps the next drawing.** `hal_display_swap_begin()` asks for the switch and returns; `hal_display_back_ready()` waits, if needed, before the next drawing into the back buffer. `hal_display_swap()` is both, which games still use. A game's present first waits for the launcher's last switch.
- **4. The launcher's cached pictures are dropped when a game starts**, giving the game their PSRAM back. With the flat city in memory, the launcher holds 4.3 MB more.

| Now | Draw | Blit | Swap wait | Frame rate |
|---|---|---|---|---|
| Idle | 31 ms | 12 ms | 0 ms | 12.1 fps (the mascot's own frame rate; nothing else changes) |
| Panning | 99 ms | 43 ms | 0 ms | 7 fps |

- **Your verdict on the board:** "very smooth", no leftovers. A GBC game started and quit cleanly.
- **Next, if wanted:**
  - **LVGL's PPA draw unit** (`LV_USE_PPA`, `LV_USE_PPA_IMG`) can draw the flat city (an unscaled RGB565 variable). It needs `CONFIG_LV_DRAW_BUF_ALIGN` equal to the cache line, and aligned sources.
  - **Splash flashes on boot:** its 800x600 frames decode as ARGB (1.9 MB each) through the 4 MB image cache. Converting them into the art cache as RGB565 would fix it.

## #56 The splash as a base and patches; the theme author's guide (2026-11-19)

- **Why the splash flashed on the board:** the Desk of Ladyada splash was 27 full 800x600 PNG frames. Each decodes to 1.9 MB (ARGB), and LVGL's 4 MB image cache holds two, so frames were decoded again and again, and some failed while the box art converted.
- **Measured:** the frames differ from the first only within one 138x96 rectangle at (323, 357), Ladyada's hands and screen.
- **New splash form:** `splash/base.png` (drawn once) and `splash/patch_<n>.png` (that rectangle from each frame), placed by `<splash ... patch_x="323" patch_y="357"/>`.
  - **Parser:** `rm_theme` reads it (`splash_patched`, `rm_theme_splash_base_path()`).
  - **Launcher:** draws the base, and a patch image over it whose source changes each frame. Full frames and a still splash work as before.
- **Making it:**
  - **Theme authors:** `extras/tools/theme_splash_patches.py <theme folder>` converts full frames and sets the attributes. It leaves the frames alone if they differ over more than half the picture.
  - **DoLA theme:** `make_dola_theme.py` does the same when it builds the theme (`splash_patches()`).
  - **The card:** converted with it; the original frames are backed up in `reference/dola_splash_frames_backup/`.
- **Checked:**
  - **Preview:** three splash moments, captured before and after the conversion, are byte-identical. They're different frames (50-55 pixels apart, all in the hands).
  - **Board:** smooth, no flashing, 0 decode failures over two boots (dozens before).
- **The preview can show the board's panorama:** `RM_FLAT_PANORAMA=1`.
- **`extras/THEMES.md`, the theme author's guide:**
  - **Reference:** every file and `theme.xml` attribute.
  - **Splash:** the three forms, and how to make patches.
  - **Panorama:** layers and loop, how the board flattens it, the ~5 MB size limit.
  - **Mascot:** the animations, when each plays, trimming the frames to keep the board fast.
  - **Art and testing:** logo, console and background sizes (with the JPEG background known issue), and testing in the preview and with the board's frame-timing log.
  - **Linked from** `SD_CARD_LAYOUT.md`.

## #57 Preparing the card on a computer; bezels on the board (2026-11-19)

- **Bezels failed on the board.** Converting a 1920x1080 bezel decodes it to 8.3 MB of ARGB, and the launcher leaves ~6 MB of PSRAM.
- **`launcher_host <card> --prepare`** converts on the computer what the board would: box art (the launcher's own list), each theme's flattened panorama, and every bezel the card's sets give its systems, games and arcade rotations. The card: 9 pictures, 1 panorama and 13 bezels in 2.6 s.
- **Cache names the computer and the board share** (`source_key()` in `launcher_art.cpp`). The name hashes:
  - the source's path within the card (not "/Volumes/RETMET1" vs "/sdcard");
  - its size;
  - its modification time modulo 900 s, in 2 s steps. FAT keeps local time without a zone, so the two read times hours apart, and zones differ by multiples of 15 minutes.
  - **Checked:** the board found everything the Mac made: no box-art step at boot, all bezels loaded.
- **Out of memory starting a game after a few games.** The game start allocated two 1.8 MB blocks (the bezel and the in-game menu's still) every time, and PSRAM fragmented (3.3 MB free, a start failed).
  - **Fix:** one 1.8 MB screen buffer, allocated at boot and kept. It holds the bezel; the still is drawn into it (the game's picture inside the bezel's window, which a prepared bezel has black). Before resuming, the still's picture area is wiped back to black.
  - **Saves** 1.8 MB too.
  - **Checked:** many starts across systems and bezel sets, and the in-game menu, with no failure.
  - **The memory line** now shows the largest free PSRAM block.
- **Links in bezel sets.**
  - **What happened:** Batocera's sets share pictures by symbolic links. macOS writes those onto FAT as small "XSym" text files: the Mac sees a link, the board a plain file. So the board chose `arcade_1980s/systems/gb.png` (an XSym file pointing to a set that isn't on the card) instead of falling back to `default.png`. And `default_unglazed/systems/mame-90.png` (an XSym file to `mame-270.png`) got a different cache name on each side.
  - **Fix:** `rm_bezel` follows both forms, real links on the computer and XSym files anywhere, to the same target path, and takes only files with a PNG signature.
  - **Checked:** a fake card with a broken XSym file, a good one and a real link; then on the board, a Game Boy game in the arcade frame (fallback) and BurgerTime through the link to `mame-270`.
- **The board says why a bezel is missing:** "isn't prepared: no <cache file>", or "couldn't read".

## #58 SNES on the board: memory, frame pacing, skipped drawing (2026-11-19)

- **"SNES: display init failed" (Super Mario World).**
  - **What happened:** in the SNES game list only 2.7 MB of PSRAM was free (largest block 2.3 MB). SNES needs about 3 MB, in blocks of up to 985 KB, and its 492 KB depth buffer didn't fit. Nothing leaked: the launcher just holds a lot (two framebuffers, LVGL's canvas, the bezel/still buffer, the 4.3 MB flattened city, the image cache).
  - **Measured at a start:** in the list, 2.7 MB free; with the image cache dropped, 4.1 MB; with the city freed too, 8.5 MB (largest block 6.7 MB).
  - **Fix:** `launcher_release_memory()` at a game start hides the flattened panorama and frees it; `launcher_restore_memory()` reads it back from the card when the game ends (or fails to start). The SNES allocator logs any failed allocation with free PSRAM and the largest block.
  - **The first restore crashed** (`std::bad_alloc` from a vector's 4.3 MB allocation, after SNES had fragmented PSRAM). The pixels are now plain `malloc`: no block, no city (the theme's color shows) and a log line, not an abort.
  - **"Quitting..."** shows over the game's still while the city loads back (a few seconds).
- **Games showed half their frames.** Every present waited for the panel to switch buffers (about 20 ms), so the NES showed 29 frames a second. The present now starts the switch and returns (`hal_display_swap_begin()`); the next present waits for it. NES: 60 emulated, 58 shown.
- **SNES emulated only ~37 frames a second** (the core, not the screen). `rm_machine_t::skip_video` (optional) lets the game loop ask a core not to draw a frame it won't show; when behind, it draws only the last frame of each catch-up. SNES sets `IPPU.RenderThisFrame` from it. Super Mario World: 60 emulated, 22-30 shown, plays at full speed.
- **The memory log** also prints the game's emulated and shown frames a second, and the time spent presenting.
- **Internal RAM** drops to 29 KB during SNES (Map, MapInfo, FillRAM and LocalState are put in internal RAM on purpose). Battery saves and state saves at quit still worked.

## #59 Big SNES ROMs, the game arena, -O2, state loading (2026-11-19)

- **Mickey Mania (2 MB) and Kirby Super Star (4 MB, SA-1) said "out of memory".** The game loop loaded the ROM and the SNES core copied it (the ROM's size twice). Now the core uses the loaded ROM in place: LoadROM skips a copier header by moving the pointer and patches a few games in place, but never grows the ROM. Callers keep the ROM until `rm_snes_stop()` (`snes_selftest` changed; `rm_game` and `game_host` already did).
- **The city didn't come back after a big game.** It was one 4.2 MB block, freed for the game and allocated again after; after Mickey Mania PSRAM had 7.5 MB free but no 4.2 MB block.
  - **Tried strips** (six ~700 KB): the city came back, but Kirby's 4 MB ROM then found no block (largest 2.9 MB).
  - **Tried lending the whole block to the ROM:** Kirby started, but Mickey Mania's 2 MB ROM wasted the rest and the SNES screen buffers didn't fit ("display init failed").
  - **The game arena** (`rm_arena_*` in `rm_rom_loader.h`): the city's block is allocated once and never freed. At a game start the launcher hides the city and lends the block (`launcher_release_memory()`); the ROM loader and the SNES core's PSRAM buffers take from it front to back (128-byte aligned), falling back to malloc; nothing in it is freed one by one; after the game the block goes back and the city is read into it again. Mickey Mania fits whole (ROM + screens + Z buffers + frame); Kirby's ROM fills it.
  - **Checked:** Mickey Mania, Kirby, Mickey Mania again: the same free memory at every start, the city back after each.
  - **The SNES core frees its picture buffer at stop** (it had stayed between games, in the middle of the space the city wanted).
- **"Loading..."** shows while a game starts (the same note as "Quitting...").
- **`-O2` for the whole sketch** (`build_opt.h`). Adafruit_Arcade_Machines found the core's default `-Os` too slow for any of its games and pins `-O3` per sketch in `build_opt.h` (its README and PORTING.md); vendoring the games lost that, so the console was all `-Os`. `rm_snes_config.h` also asks for `-O2` for the SNES core in any sketch. Firmware 3.97 → 4.43 MB. **A changed `build_opt.h` needs a clean build:** arduino-cli doesn't see it as a dependency, and the first build after the change recompiled nothing.
  - **Measured:** SNES +5% (Kirby 12.1 → 13 emulated frames a second); the launcher's frame draw 30.8 → 29.1 ms.
- **Kirby Super Star (SA-1) runs at about 13 of 60 frames a second.** The SA-1 is a second 65816 at 10 MHz; the board (360 MHz on this rev 0.1 chip, already its maximum) emulates it at a fifth of full speed. Known limit: SA-1 games (and likely Super FX) are too heavy for this board. Ideas not tried: the arcade library's biggest win, the CPU interpreter in internal RAM (`ARCADE_FAST_FUNC`), has no room here (29 KB internal free while SNES runs).
- **Loading a SNES state crashed the board.**
  - **Pointers in the state:** snes9x's state is the raw structs. After a load, `S9xFixCycles()` re-derives the opcode table and `S9xSetPCBase()` the CPU's PC, but each sound channel's `echo_buf_ptr` (into `LocalState`, allocated at every start) and `block` kept the saving run's addresses, and mixing wrote through them. Now re-derived in `S9xFixSoundAfterSnapshotLoad()`; `CPU.PCAtOpcodeStart`/`WaitAddress` (only compared) are reset too.
  - **The read itself:** the crash came before "Loaded chunks", with game data over a stack. The state was read with big `fread`s straight into emulator memory, `FillRAM` among it (internal RAM, beside the task stacks); the SD card's DMA lands in the destination. Now read through one 16 KB buffer aligned to the P4's 128-byte L2 cache line and copied into place. Saving (DMA out of memory) was always fine. Battery saves are small enough to go through FATFS's own buffer.
  - **Checked:** a new state saved, loaded after quitting and relaunching, loaded again after Kirby in between; then new states in slots 1 and 2 saved and loaded on the final build.
  - **Known issue: a SNES state from an earlier firmware build corrupts memory.** Mickey Mania's slot 2, saved by a build from earlier the same day, loaded ("Loaded chunks = 12") and played, then the game picture went black at the first level (the emulator still ran at 60) and quitting asserted in `S9xDeinitMemory()` on a corrupted heap header (an internal-RAM block). The state is snes9x's raw structs; every pointer field found is now re-derived, but something build-dependent still gets through. **Delete SNES states after a firmware update** (battery saves are fine). Options left open: stamp states with the build and refuse others, or write a portable format (each field by value).
- **Burger Time crashed at start** ("CORRUPT HEAP" in `arcade_storage_close`): the arcade bridge's ROM files now come from the game arena too, and it `free()`d them. It frees only what isn't the arena's.
- **Genesis showed ~15 of its frames a second.** Space Invaders '91 emulated 51-55 a second, just under 60, so the game loop was always catching up, several frames per present. Genesis now has `skip_video` (no `gwenesis_vdp_render_line()` or RGB conversion for a frame that won't be shown): 60 emulated, ~25 shown.
- **"Load state" on an empty slot looked like a hang.** The "Nothing saved in this slot yet" box went on the screen, under the game and the in-game menu on the top layer, waiting for an OK nobody could see. `launcher_message()` uses the top layer in a game.
- **The state slot follows the game.** The slot is one setting for every game (each game's files are its own: `<save stem>.state1`..`4`), so after picking slot 3 once every game showed slot 3. A game now starts on its highest-numbered saved slot, or slot 1.
- **The in-game menu was slow on the board:** 85-320 ms a redraw, 64-100% of the screen, for every system.
  - **Why:** `render_menu()` runs on every press and set every row's text, colors and visibility and the panel's border color; LVGL invalidates an object whenever a property is set, even to its current value, so each press redrew the whole panel, with the paused game's full-screen still and the 70% dim layer under it. The panel's `clip_corner` also drew it through a layer and mask on every redraw.
  - **Fix:** `render_menu()` sets only what differs (`m_text()`, `m_hidden()`, `m_bg_color()`... compare first), so moving the cursor redraws two rows; no `clip_corner` (nothing in the panel reaches the corners). The launcher's own menus share the code.
  - **Measured:** 26-74 ms a redraw, 10-45% of the screen. "Much snappier."

## #60 I2S audio on the board; Genesis resampling; arcade skipped frames (2026-11-19)

- **The Stereo I2S 3W breakout (dual MAX98357A, #6513) works** on BCLK D2, LRC D3, DIN D4, Vin 5V, GND (Arduino pin numbers are the GPIO numbers on this board). The breakout's "3V" solder jumper isn't logic level or power: the right amp's SD_MODE gets Vin through 370 kΩ against the chip's ~100 kΩ pull-down, about 1.06 V at 5V (right channel); at 3.3V Vin that's 0.70 V, the (L+R)/2 range, and closing "3V" adds 487 kΩ in parallel to bring it back. Leave it open at 5V. SJ1: gain, 9 dB as shipped. Loud at 70% volume and 5V.
  - **`audio_selftest`:** 31,999 Hz against 32,000, no underruns or overruns, the I2S task's longest pull 37 µs of 8 ms. Both channels play.
  - **In games:** NES, SNES, Game Boy, Genesis, PC Engine and arcade play with correct pitch and speed; the in-game menu pauses the sound and it resumes cleanly.
- **Genesis sound was "crispy".** `rm_md_audio()` took the nearest of the 53,267 Hz samples for each 32,000 Hz one: everything above 16 kHz aliased back down, with an uneven pick pattern. Now each output sample averages the input it spans, weighted by overlap (a box filter, ~1.7 inputs an output). "A bit better"; a proper low-pass would cost more of a core that's near its limit.
- **Galaga showed 15 frames a second in busy waves** (60.6 emulated). The arcade bridge now has `skip_video`: a frame that won't be shown skips `draw_frame()`, which for an upright game reads the canvas column by column. The machine's own scanline drawing still runs (it's interleaved with its CPU in the vendored code). Busy waves: 30-50 shown.

## #61 Xbox 360 wired controllers (XInput) on the board (2026-11-20)

- **An Xbox 360 wired controller did nothing, its ring flashing.** It isn't HID: its gamepad interface is vendor-specific (class 0xFF, subclass 0x5D, protocol 0x01) with a fixed 20-byte report and no report descriptor, and the ring flashes until a host sends a player LED command. The board's driver only looked for HID interfaces. (The Mac preview always worked: SDL speaks XInput.)
- **Decoder:** `USB_PAD_XINPUT` and `usb_pad_layout_xinput()`. Report: byte 2 Up Down Left Right Start Back L3 R3; byte 3 LB RB Guide - A B X Y; 4-5 triggers (L2/R2 past 64 of 255); 6-9 left stick, signed 16-bit, Y up positive (D-pad past half deflection, as the other pads). Only type 0x00 reports are input (LED and rumble status are ignored). Checked against made-up reports for each button, the triggers and the stick.
- **Driver (`gamepad_metro_p4.cpp`):** picks an XInput interface as well as HID, by class/subclass/protocol rather than VID:PID (third-party pads speak XInput under their own IDs); takes its interrupt OUT endpoint; skips the descriptor read; sends `01 03 06+slot` (ring quadrant 1-4, steady); polls the IN endpoint as for HID. Teardown flushes the OUT endpoint and frees its transfer too.
- **Checked:** 045E:028E "Controller" -> player 1, XInput interface 0, EP 0x81; the ring settles on quadrant 1; the launcher and games work; unplugging closes cleanly.
- **Also works (2026-11-30): the 8BitDo Pro 3's 2.4 GHz receiver** in the pad's S/X mode: 2DC8:310B "8BitDo Pro 3 Receiver", XInput interface 0, EP 0x81, 32-byte packets. Menus, a game, every button in the right place, replugging; no code change. In another mode it comes up as 2DC8:3109, HID, with a 37-byte report descriptor that isn't a gamepad (probably 8BitDo's settings interface; the driver only tries the first one), so it's rejected. Not looked into: S/X mode is enough.
- **Not covered:** the wireless receiver for Windows (protocol 0x81, four pads behind one interface) and Xbox One/Series controllers (class 0xFF subclass 0x47 protocol 0xD0, GIP: needs a start packet and a different report).

## #62 Carbon was very slow on the board (2026-11-20)

- **What happened:** frames took ~2 s (0.4 fps), worst in the game lists. The serial log was full of `decoder_get_area: jd_mcu_load error: 6` (TJPGD can't decode the converted theme's `background.jpg`: an unsupported format, likely progressive) at ~270 ms an attempt, and LVGL retries a picture that failed on every redraw. On top of that PSRAM was down to 1.1 MB (largest block 487 KB), so Carbon's PNG logos failed too (`decode_png_data: error 83: memory allocation`): the flattened city's 4.2 MB block (#59) stayed allocated after switching to a theme without a city.
- **Fix:**
  - `launcher_set_jpeg(false)` (the board sketch): JPEGs not converted into the art cache (a theme's backgrounds) are left out; the theme's color shows. The computer preview still shows them. Showing them on the board means converting them in `--prepare`, or the P4's hardware JPEG decoder.
  - The city's block is freed when the theme has no city (unless a game is borrowing it).
- **Measured:** Carbon frames 96-122 ms; 7.3 MB of PSRAM free; no decode errors.
- **Backgrounds on the board after all:** `ArtVariant::BACKGROUND` (1280x720, scaled to cover and cropped to the middle, flattened over black), converted by `launcher_host <card> --prepare` for every theme's background behind every system on the card ("backgrounds: N ready, M failed"). The board shows the converted file and never the JPEG.
  - **First try was slow** (0.4-1.3 s a frame moving): through LVGL's image cache, the systems view's and the game list's 1.8 MB backgrounds plus the covers overflowed its 4 MB, so frames read a background from the card again. Now `set_background()` reads the current system's into one buffer we keep and both views draw it as an image variable (as the flattened city is): the card is read only when the system changes.
  - **Measured:** 48-118 ms a frame; game lists fast; changing systems "a bit slow compared to DoLA, but not terrible" (a 1.8 MB read per move). Half-size backgrounds, scaled up when drawn, would quarter the read.
- **`lv_obj_has_flag()` is deprecated** in this LVGL and logs a warning: the menu's `m_hidden()` uses `lv_obj_is_hidden()`.

## #63 HDMI through the LT8912B (2026-11-20)

The LT8912B DSI-to-DVI adapter (#6539) on the Metro's DSI connector with a 22-pin 0.5 mm A-B flex cable (#6035), to an HDMI monitor. The adapter is powered from the cable.

- **Adafruit's library:** "Adafruit LT8912B" (Library Manager; from Espressif's esp_lcd_lt8912b, Apache-2.0) programs the bridge. Retro_Metro uses only its bridge class and now `depends` on it (`library.properties`).
- **Adafruit's `p4_colorbars` example stopped** at its I2C-conflict check, for two reasons:
  - **DDC switch ON:** the monitor's EDID was read (preferred mode 1080p, more than two lanes carry), but its I2C traffic shares the bus with the bridge.
  - **Reset doesn't reach the bridge:** with GPIO20 (`PIN_DSI_RESET`) held low, 0x48-0x4B still answer (`hdmi_selftest`). The bridge works unreset. Check the Metro's DSI connector pinout against the adapter's pin 17 (HOST_RST) sometime.
  - **HPD_N on GPIO19 works:** it reads low with a monitor connected.
- **`examples/SelfTest/hdmi_selftest`:** reports the reset line, HPD_N and EDID, then shows color bars at 1280x720 60 Hz (CEA-861, VIC 4: 74.25 MHz x 24 bits = 1782 Mb/s, under two lanes at 960). Clean bars on the first try.
- **What the bridge needs, found with a test sketch changing one thing at a time:**
  - **RGB888 framebuffers.** RGB565 framebuffers widened to RGB888 by the DSI bridge (as the 7" panel uses) gave a gray screen with a diagonal line, then solid blue.
  - **`disable_lp` and the DPI clock from `PLL_F160M`,** as Adafruit's driver has them. Without them, RGB888 bars came out as repeating diagonal bands (the line timing off).
  - **Double buffering and `use_dma2d` are fine.**
- **Retro_Metro on HDMI:**
  - `hal_display_init()` looks for the Pi display's MCU (0x45), else the LT8912B (0x48), and brings up 1280x720 RGB888 with the settings above.
  - `hal_display_rotated()` (false on HDMI: the blits copy straight across, no rotation) and `hal_display_bytes_per_pixel()` (3: the PPA scales RGB565 pictures into RGB888).
  - The backlight does nothing on HDMI (GPIO19 is HPD_N there: never driven).
- **Memory: Desk of Ladyada's city didn't fit at first.** Two RGB888 framebuffers are 5.5 MB, 1.9 MB more than the panel's. With LVGL's 1.8 MB RGB565 canvas on top, the city's 4.2 MB block missed by 12 KB, the layer fallback failed to decode too, and the failing decodes caused blue flashes (the bridge shows blue when its input breaks).
  - **Fix:** on HDMI, LVGL draws straight into the framebuffers in RGB888 (its two buffers are the display's two; it copies each refresh's changes into the other itself). The flush writes the changed rows back from the cache (`hal_display_flush_back_rows()`) and swaps. At each refresh's start the sketch checks LVGL's active buffer is the display's back buffer, and swaps once to line them up after a game (games swap too). The picture cache is 2 MB on HDMI.
  - **Result:** the city, the mascot and the lists all fast; no flashes in the launcher.
- **Blue (or black) flashes in games** (Balloon Fight, Super Mario World; not BurgerTime). The display reads 2.8 MB 60 times a second (166 MB/s from PSRAM); a game's full-screen blit and the emulator's own PSRAM traffic starved it now and then.
  - **PPA bursts, on HDMI only:** 128 bytes (default) flashed; 32: none in Balloon Fight, still some in Super Mario World; 16: very rare black flashes in Super Mario World (then 8 with background presenting, below).
  - **The cost:** a present takes longer, on the game task (Balloon Fight 9.6 -> 13.4 ms at 32; Super Mario World 12.8 -> 15.6 ms at 16), so fewer frames are shown (Super Mario World ~25 -> 17-20; still 60 emulated).
- **Presenting in the background** (the sketch's presenter task, core 0): the game copies its frame into a staging buffer (512x480x2, from the arena if it fits, else the heap; freed when the game stops) and hands it over; the presenter blits and swaps while the game emulates the next frame. A frame that comes while one is still being presented is skipped; the game never waits. The UI waits for the presenter to be idle before the in-game menu's still, at game stop and at each LVGL refresh.
  - **Super Mario World:** ~27 shown (from 17-20), no flashes.
  - **Balloon Fight flashed again:** the blits now overlap the emulator's own PSRAM traffic instead of taking turns with it, and its presenter was busy ~100% of the time. 8-byte PPA bursts on HDMI: no flashes in either game.
  - **Final, on HDMI:** Balloon Fight 30 shown (a steady every other frame, ~25 ms a present), Super Mario World 24-25 (~27 ms); both 60 emulated. "All smooth."
  - **Back on the 5" Pi display, same firmware:** launcher, games and the in-game menu all fine ("looks terrific"). Super Mario World 29-33 shown (from ~22-30 before background presenting), Balloon Fight ~58; both 60 emulated.
  - **Not wanted:** 720p at 50 Hz (less to read, but 60 Hz games judder).

## #64 The 7" Pi Touch Display 2 (2026-11-20)

- **First run on the 7": solid blue,** though the board found it (`Pi Touch Display 2 (7")`) and the launcher ran. The launcher's swap waited the full 50 ms timeout every frame (`swap wait 49.5 ms`): no frame-done signal, the video stream not running.
- **Why:** the 7" was sent RGB888 on the wire from an RGB565 framebuffer, widened by the DSI bridge, the same conversion that showed gray, then blue, with the LT8912B (#63). DEVNOTES #6's "the 7" works at 24-bit" was CircuitPython with a 24-bit framebuffer, which costs 1.9 MB here (and the 7" is turned, so LVGL can't draw into the framebuffers as on HDMI).
- **Fix:** the 7" gets RGB565 on the wire, as the 5" (the same ILI9881C, which takes the format from each packet; 80 MHz x 16 bits over two lanes is 640 Mb/s a lane). No memory change.
- **Checked:** swap wait 0.0 ms, the launcher at 12 fps as on the 5"; "looks and plays great".

## #65 White flashes from the 10-second memory line (2026-11-22)

- **What happened:** frequent full-screen white flashes on the 7" in Arcade Space Invaders, and rarely on the idle launcher (earlier: one in 80 minutes of webcam recording, a few-millisecond whole-screen brightening while the board drew normally; a frame diagnostic found nothing: commits 7e64fa0, reverted in 2cf976c).
- **Found with a webcam** (Logitech C920, ffmpeg from avfoundation, frames stamped with the Mac's wall clock; serial lines stamped to the millisecond): three white flashes in four minutes, each ~100 ms (three camera frames), each 0.16-0.22 s after one of the sketch's 10-second `mem:` lines.
- **Why:** that line called `heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)`, which walks the whole heap holding a lock that disables interrupts on the calling core. In a game PSRAM is fragmented and the walk is long; the DPI driver's interrupt, which starts each frame's DMA, runs on the same core, so the panel lost its video for a few frames and showed white. Only when a walk overlapped that moment, hence not every 10 s.
- **Fix:** the 10-second line no longer reports the largest block (free sizes are counters, instant). It's still logged at a game start, and by the SNES core when an allocation fails.
- **Checked:** the same game, 4.5 minutes on the webcam: no flashes (peak brightness 90, against 112-149 at each flash before).
- **Lesson:** heap-walking calls (`heap_caps_get_largest_free_block`, `heap_caps_check_integrity`, `heap_caps_print_heap_info`) disable interrupts long enough to starve the display; keep them out of anything periodic.

## #66 Sound over HDMI (2026-11-23)

- **Wiring:** Metro A0 -> the LT8912B adapter's BCK, A1 -> LRC, A2 -> DIN. The MAX98357 stays on D2/D3/D4.
- **Library:** `Adafruit_LT8912B::enableAudio(true)` (selects HDMI mode, turns on the bridge's I2S input) is on GitHub main (Mikey Sklar's PR #4), not yet in a release: 1.0.0 doesn't have it. Install the library from GitHub until the next release.
- **Format:** the bridge takes only 48 kHz stereo in 32-bit slots. The games make 32 kHz mono, so on HDMI the audio task resamples each 256-sample block to 384 frames (linear interpolation, an exact rational step, so no drift against the ring) and sends 32-bit slots.
- **One I2S controller, two pin sets:** the driver puts BCLK/WS/DOUT on D2-D4; the GPIO matrix also connects the same three output signals to A0-A2 (`i2s_periph_signal[port]`, `esp_rom_gpio_connect_out_signal()`), so the amp and the monitor play the same samples from the same clocks.
- **The amp went silent at 48 kHz / 32-bit** while the monitor played. Not the second pin set (silent without it too) and not the wiring (32 kHz / 16-bit played). Clocked from the **audio PLL** (`I2S_CLK_SRC_APLL`) instead of the default (the 40 MHz crystal through a fractional divider, which jitters), both play. Other displays keep the old format and clock.
- **Checked:** the test tone and games on the monitor and the amp together.

## #67 SNES: Super Mario Kart and Kirby Super Star at full speed (2026-11-23)

- **Measured, not guessed:** a sampling profiler (a 4 kHz timer interrupt on core 1 recording the interrupted PC into a PSRAM ring, dumped sorted as counts per 16-byte block when the in-game menu opened, mapped to functions with `riscv32-esp-elf-addr2line`). Temporary; not committed. The earlier per-section cycle counts (DSP-1, HDMA...) had pointed nowhere.
- **Super Mario Kart: `S9xSetupOBJ` was 38% of the game's core in a race.** It sorts all 128 sprites onto their lines, and runs whenever `IPPU.OBJChanged`; Mario Kart changes the sprites every line, and on frames that aren't drawn `RenderLine()` ran it each line only to keep the range/time-over flags (`$213E`) current.
  - **Fix:** not drawn, no per-line sort; a read of `$213E` sorts if needed and takes the current line's flags (each line's include the lines above). Drawn frames sort when they draw.
  - **Result:** races 34-36 -> 60 frames/s emulated, 13 -> 14-17 shown. What's left: the sort on drawn frames (15.6%), the sound CPU (8.5%), Mode 7 (11%), memcpy (5%: the frame copied twice, `g_frame` then the staging buffer).
- **Kirby Super Star: `S9xSA1GetByte` was 58%.** The SA-1 polls a byte for the main CPU in a loop; snes9x stops it there (`SA1.WaitAddress`, `CPUShutdown` in the SA-1 core) until the main CPU writes that byte (`WaitByteAddress1/2`, `snes_getset.c`), with per-game addresses in snes9x2005's `ApplyROMFixes`. This port kept only Super Mario RPG's.
  - **Fix:** the whole table (35 games) restored in `S9xSA1Init` (`snes_sa1.c`).
  - **Result:** 12 -> 59 frames/s emulated, 4 -> 14-23 shown.

## #68 Favorites; theme switching ran out of memory on HDMI (2026-11-23)

- **Favorites:** SELECT in a game list (and the in-game menu) has a Favorite row, ♡/♥. Changes go to `/retro_metro/favorites.txt` (`+nes/Foo.nes` / `-nes/Foo.nes`), applied over gamelist.xml's `<favorite>` after each scan; gamelist.xml is never written. The Favorites category is the last system (always there, so marking one never moves the systems): copies of the favorite entries, each resolving to its own system (`rm_catalog_resolve`) to play, and for the per-system rows (`game_sys()` in the launcher). Lists show ♥; Favorites shows each game's system instead.
- **The heart:** Montserrat has none, nor LVGL's symbols: two glyphs (U+2665, U+2661) cut from DejaVu Sans with pyftsubset (1.8 KB, `src/launcher/fonts/rm_hearts_ttf.c`, Bitstream Vera license), the launcher font's fallback before the symbols.
- **Desk of Ladyada:** a FAVORITES logo in its lettering (`make_dola_theme.py`, `favorites/logo.png`).
- **A crash switching themes:** the Favorite row asked `selected()`, which read `ui->stack.back()` with the stack empty after a rebuild. `selected()` is now nothing outside a game list.
- **Then the screen flashed, stuck,** after switching themes on HDMI; logos had been going missing too (PC Engine, Atari 2600, Arcade, earlier the same day). The serial log: PSRAM ~350 KB free in Desk of Ladyada once LVGL's picture cache (2 MB) filled, PNG decodes failing every frame (LVGL evicts at the cache's limit, not when malloc fails); after a theme switch 5.1 MB free but no 4.2 MB block for the flattened city, so the layers were drawn live at 0.6 s a frame.
  - The city's block was freed for a theme without a city, and Carbon's background picture kept its own 1.8 MB block for good: coming back, the city's block didn't fit.
  - **Fix:** the city's block is kept through theme changes; a theme without a city keeps its background picture in it (`BgPic` borrows the block; while a game borrows it, the picture is read back afterwards). No block: no city (the theme's color), never the live layers on the board. The picture cache is 1.5 MB on HDMI.
  - **Result:** ~2.4 MB of PSRAM free in the launcher (was ~350 KB), theme switches, games and back, the city and Carbon's backgrounds return.

## #69 A dark rectangle flickering over the main menu in Desk of Ladyada (2026-11-23)

- **Seen on HDMI:** with the main menu open, a rectangle over the left of the panel went darker for one frame every few seconds. The serial log was clean (no failed decodes, 2.5 MB free), so not memory.
- **Found with the C920** (10 frames/s in this light): brightness per cell of a 16x9 grid over the menu frames, one-frame dips at ~3 s intervals; in the steady frames a faint lighter box inside the panel where Ladyada stands behind it.
- **Why:** her idle animation kept redrawing her box under the menu at 12 fps; on the two direct-drawn framebuffers those partial refreshes now and then left one buffer's area darker for a frame (the exact slip in the buffer sync isn't pinned down).
- **Fix:** the mascot doesn't animate while a menu or a message box covers her (the jump into a system still plays). 19 s of open menu on the webcam afterwards: no dips.
- **Not a bug:** split frames when the menu opens or closes are the webcam's rolling shutter catching the switch.

## #70 Wi-Fi: AirLift firmware on the C6, not ESP-Hosted (2026-11-23)

- **ESP-Hosted first (the C6's factory firmware, arduino-esp32's `WiFi`):** joined fine (4.2 s) beside the SD card, but cost **~140 KB of the P4's internal RAM** (401 -> 261 KB free in a bare sketch: the SDIO transport's DMA buffer pools, lwIP and the RPC tasks, sized in the prebuilt sdkconfig). The console has ~132 KB free in the launcher, ~68 KB in a game. And `WiFi.mode(WIFI_OFF)` deinitialises the SDMMC host the SD card shares (the card on slot 0, the C6 on slot 1): the next card read asserted in `xQueueSemaphoreTake` (`sdmmc_host_do_transaction`), and the board crash-looped. Off gave back only 86 KB anyway.
- **So the Fruit Jam's way:** its C6 runs Adafruit's AirLift firmware (nina-fw; CircuitPython `adafruit_esp32spi`), the C6 doing Wi-Fi, TCP/IP and TLS, the host sending commands over SPI. nina-fw has per-board folders (`boards/<name>/board.h` + `sdkconfig`); the only C6 one was `fruitjam_c6`.
- **The Metro's C6 traces (schematic, `Adafruit Metro ESP32-P4 Hydra rev A.sch`):** SDIO CLK P4 34 -> C6 IO19, CMD 36 -> IO18, D0 31 -> IO20, D1 30 -> IO21, D2 29 -> IO22, D3 28 -> IO23; EN P4 47, BOOT (IO9) P4 46, WAKE (IO2) P4 48, the C6's TXD0/RXD0 on P4 26/27. 10K pull-ups on EN, IO8, IO9. Module ESP32-C6-MINI-1-N4.
- **nina-fw board `metro_p4_c6`** (branch `metro-p4-c6` of a nina-fw clone): SPI on those traces, SCK IO19, MOSI IO18, MISO IO20, CS IO23, BUSY/ready IO21 (= the BLE HCI UART's RTS; CTS must be IO9, BOOT, as on the Fruit Jam; HCI UART TX 16 / RX 17). The C6 only reads P4 GPIO34/36, which are P4 strapping pins. Built with ESP-IDF v5.5 (`idf.py -DBOARD=metro_p4_c6 build`): `NINA_ADAFRUIT-metro_p4_c6-3.3.0.bin`, flashed at 0x0.
- **Flashing the C6** (Adafruit's guide page "Update ESP32-C6 Wireless Coprocessor"): Adafruit's C6Programmer_MetroP4 sketch on the P4 (a USB-serial bridge driving BOOT and EN), then `esptool --chip esp32c6 --port <P4> -b 115200 --before no_reset --after no_reset write_flash 0x0 <bin>`: 86 s. **Back to stock:** the same with Adafruit's `c6_hosted_2.12.11_full.bin`.
- **The P4 side:** `src/hal/rm_hal_net.h`, `src/boards/metro_p4/net_metro_p4.cpp`: SPI2 at 8 MHz, CS and READY as GPIOs (wait READY low, CS low, wait READY high, transfer), the protocol of `adafruit_esp32spi`.
- **Measured (`examples/SelfTest/airlift_selftest`):** nina-fw 3.3.0 answers 762 ms after a reset; scan 5 s; joined in 1.4-2.6 s; NTP time within a second; the SD card fine throughout. **Internal RAM: ~3 KB** (the SPI DMA buffers), against ~140 KB.
- **Gotchas:** a scanned network's encryption is ESP-IDF's raw `wifi_auth_mode_t` on the C6 (open = 0; WPA2/WPA3 = 7, which the older Arduino codes call "none"). On a mesh (a TP-Link Deco: one SSID, several access points) it joined a far one (-84 dBm against -55 in the scan): ESP-IDF's default join takes the first access point it hears.
  - **Fixed in the board:** `AIRLIFT_JOIN_STRONGEST` in `metro_p4_c6/board.h` makes nina-fw scan every channel before joining (`WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN)`; the default sort is by signal): joined at -54 dBm, the near node. Joining takes ~4.6 s.
  - **NTP** can take ~30 s after joining (once under 1 s): the console mustn't wait on it.

## #71 Wi-Fi settings on screen; a second join reset the C6 (2026-11-23)

- **What:** Network settings (Wi-Fi on/off, status, network, signal, IP) and "Choose a Wi-Fi network": a scan, then an on-screen keyboard for the password; a network that joins is saved to `/retro_metro/wifi.txt` and rejoined at boot while Wi-Fi is on. `src/net/rm_net.cpp` does the work on its own task (scans and joins take ~5 s; the UI only posts requests and reads a snapshot). The launcher preview has a pretend AirLift (`extras/tools/launcher_host/fake_net.cpp`).
- **A second join got no answer** ("no reply start from the C6"), e.g. choosing a network after the boot's auto-join. nina-fw's `setNet`/`setPassPhrase` call `_setupNTP()` on every join, and `esp_sntp_setoperatingmode()` on a running SNTP client trips an lwIP assert: the C6 resets mid-command. **Worked around on the P4:** `hal_net_connect()` restarts the C6 (~1 s) before any join after the first. Fixed properly in the nina-fw clone (`_setupNTP` returns if `esp_sntp_enabled()`), flashed 2026-11-30, and the P4's restart removed. **Two things the restart had been hiding:** (1) the C6 keeps reporting how the last join ended (`WL_CONNECTION_LOST`/failed) until a new one gets going, so a right password after a wrong one read as "refused" though it joined; now `hal_net_connect()` sends DISCONNECT first and `rm_net` takes a failure seen before any other status as the old one's for up to 8 s. (2) The web manager listened again after every join, but nina-fw can't close its listening socket, so the new listen failed and the page went away; the socket now stays across joins (only a C6 restart resets it). Measured: wrong password refused, then the right one joined in 4.3 s, the web manager still answering; the clock came 4.3 s after a re-join (the NTP client already running).
- **The keyboard redrew the whole screen per key** (370 ms a frame: the panel sits over a dimmed screen, so each touched key redraws what's behind it). `kb_render()` now touches only the keys whose highlight or label changed: 2.5 ms.
- **Measured:** joined in 5.6 s; rejoined at boot; internal RAM unchanged (117 KB free in the launcher).

## #72 The clock, from the internet (2026-11-23)

- **Where the time comes from:** the C6's NTP client (nina-fw `GET_TIME`), read by `rm_net` while connected. The board has no clock of its own, so until Wi-Fi has joined there is no time: the header shows only the counts and "Date & time" says so.
- **What it sets:** `rm_net_set_clock()` hands the time to the platform when it first arrives after joining and hourly after that; the sketch calls `settimeofday()`, so `localtime()` and the SD card's file times are right. The launcher reads `rm_net_now()`.
- **Settings:** "Time zone" (System settings; POSIX TZ rules in `src/settings/rm_time.cpp`, so daylight saving changes over by itself; UTC by default), "Clock" (User interface settings: Off, 12-hour, 24-hour). The systems view's top-right shows the time after the counts; System settings has "Date & time".
- **Measured:** the time arrived 33 s after joining (NTP is slow from the C6, as in #70).

## #73 The web file manager; rescanning games (2026-11-24)

- **What:** "Web file manager" in Network settings (off by default) serves a page on port 80 (`src/net/rm_web.cpp`, page embedded): browse the card, upload (button or drag and drop, with progress), download, rename, delete, new folder. "Web address" shows the link. No password (a home network, on only while the setting is); paths stay inside the card, `..` is refused, and so is `/retro_metro/wifi.txt` (the Wi-Fi password).
- **How:** nina-fw's server sockets (`START_SERVER_TCP` 0x28, `AVAIL_DATA_TCP` 0x2B with accept = 1 returns the new client's slot or 255, `GET_CLIENT_STATE_TCP` 0x2F, `STOP_CLIENT_TCP` 0x2E, `SEND_DATA_TCP` 0x44 / `GET_DATABUF_TCP` 0x45 with 16-bit parameter lengths; GET_DATABUF's length parameter is read little-endian, its reply length is 16-bit). 2 KB per SPI transaction (the P4's DMA buffers went from 512 B to 2 KB each: ~3 KB more internal RAM). It runs on the Wi-Fi worker, one request at a time; uploads go to `<name>.part`, renamed when complete. nina-fw can't stop a listening socket, so turning the setting off turns requests away (503) rather than closing the port. The preview serves the same page on `http://localhost:8080` with real sockets (`fake_net.cpp`).
- **Measured on the board:** page, list and info in 0.1-0.2 s; a 3 MB file up at 233 KB/s, down at 259 KB/s, identical. Most of the time is SPI round trips (READY handshake, an `AVAIL_DATA` before each read) at 8 MHz, not the data: room to speed up.
- **Rescan games** (System settings) existed on the platform side but froze the screen and dropped the player on the first system. Now `launcher_rescan_prepare()` shows "Looking for games" and notes the system and game by id and path (indexes change in a rescan); `launcher_reload()` puts them back. Changes under `/roms` over the web rescan by themselves (`rescan.auto`) once uploads have been quiet for 3 s and nothing is open.

## #74 Faster web transfers (2026-11-24)

- **Before:** 233 KB/s up, 259 KB/s down (3 MB file, #73). `rm_web` now logs each transfer's time split (network, card, empty reads), which showed the AirLift link, not the data, taking most of it.
- **What helped, in order (3 MB, up / down KB/s):**
  - `wait_ready()` spins the first 2 ms instead of sleeping a 1 ms tick, and `hal_net_read()` goes straight to `GET_DATABUF` (an `AVAIL_DATA` only after an empty read): 254 / 282.
  - SPI 8 -> 20 MHz (the SDIO traces take it; data identical every run), and the card read and written 8 KB at a time instead of 2 KB: 288 / 374.
  - 4000-byte SPI chunks instead of 2048 (nina-fw's buffer is 4092; the P4's two DMA buffers cost ~4 KB more internal RAM, 109 KB free): **~340 / ~350**, run to run 310-355 (Wi-Fi).
  - 40 MHz: no change (network time the same), so it stays at 20.
- **Where the rest goes (upload):** ~4.4 s on the link for 1130 reads (avg ~2.7 KB: the C6 rarely has a full 4 KB waiting), ~2 s of empty reads waiting for the C6 to receive more, ~2.3 s writing the card. Download: ~6.8 s in `SEND_DATA_TCP` (the C6's `WiFiClient::write` waiting on its TCP send window), ~1.6 s reading the card. Left: overlapping card and network (a second task), and nina-fw's lwIP TCP window and Wi-Fi buffers (the C6's sdkconfig: a C6 reflash).

## #75 The scraper: box art and game details, on the board (2026-11-24)

- **What:** a Scraper menu (Status, Scrape this system, Scrape all systems, Stop scraping, Screenshot: in-game or title screen). For each game it gets box art, a screenshot, and name, year, developer, publisher, genre and players, with no account, from libretro's free sources: **libretro-database** (`rdb/<System>.rdb`, MessagePack, CRC32 to No-Intro name and metadata; NES is 5.7 MB, kept in `/retro_metro/scraper/`) and **libretro-thumbnails** on GitHub raw (`Named_Boxarts`, `Named_Snaps`, `Named_Titles`; `&*/:\`<>?\|` in a name become `_`). thumbnails.libretro.com is empty now. ScreenScraper and the like need an account (and a developer ID): not done.
- **Matching:** CRC32 of the ROM (zips: from the central directory; NES CRCs include the iNES header, SNES/PCE ones skip a 512-byte copier header), then by file name when the CRC isn't known (Bubble Bobble, a hack).
- **Where it writes:** beside the ROMs, never touching `gamelist.xml`: `<system>/media/covers/`, `media/screenshots/`, `media/scraped.xml` (gamelist format). The catalog reads scraped.xml after gamelist.xml and fills only empty fields. Deleting `media/` undoes it. Games already in scraped.xml with real box art are skipped.
- **How:** `src/net/rm_http.cpp` (GET over hal_net, TLS on the C6 with its root bundle: `START_CLIENT_TCP` mode 2; Content-Length, chunked, redirects), `src/net/rm_scrape.cpp` (small steps on the Wi-Fi worker between web requests; pauses while a game runs). When a system finishes, the game lists update by themselves once no menu is open (Status says "Leave the menu to see the art" meanwhile).
- **Gotchas:**
  - Some thumbnails are **symlinks** in the repo: GitHub raw serves the target's file name as the body (29 bytes, "Donkey Kong Country (USA).png"). Followed; anything not PNG/JPEG is dropped.
  - New covers are converted into the art cache during the update: **~6 s a game** (full-size PNG decode), 2 minutes for 18 SNES games, the screen frozen. The box now names each game and says "Please wait..." instead of "A OK" (which looked ignored), and closes by itself.
- **Also:** the theme's console photo no longer shows around a game's box art (only without art); settings can be grayed out with a reason ("Box art on system cards": not available on a theme).
- **Measured:** NES 6 of 6 found, Genesis 19 of 20; SNES all covers but one (a symlink, since followed).
- **Arcade (added after):** the arcade sets match by zip name (the rdb's `rom_name`) in libretro's `MAME 2003-Plus.rdb` (620 KB), with pictures from the `MAME` thumbnails (box art, snaps and titles for all six). That database has only a title and a developer, so the year, genre, players and a description for each set live beside its title in `src/catalog/rm_systems.cpp` (descriptions our own), merged after gamelist.xml and before scraped.xml; the scraper leaves arcade names alone. ArcadeDB (adb.arcadeitalia.net) has the rest, but answers gzip only, one game per request, and its history text is arcade-history.com's: for if the arcade list grows.

## #76 Super Mario Bros. 3: no box art, then blank box art (2026-11-30)

- **No art:** "Super Mario Bros. 3 (USA) (Rev 1).nes" is in the NES rdb twice: a TOSEC entry, "Super Mario Bros. 3 Rev PRG1 (USA)", by the whole file's CRC (0b742b33), and the No-Intro one, by the CRC without the iNES header (2e6301ed). The first one read won: TOSEC, whose name has no thumbnails. Now each match is ranked: No-Intro (its `rom_name` is its name plus an extension; TOSEC's isn't) over anything else, then the entry with the most details (No-Intro lists it twice too, `.nes` and `.unh`, and only the `.nes` has developer, genre and players).
- **Blank art after:** the cover downloaded (512x731), but the rescan couldn't convert it: decoding needs 1.5 MB in one block, and with the theme's flattened city and the background picture in PSRAM it wasn't there, even with LVGL's image cache emptied (#4990ac7's retry). The launcher then drew the PNG itself and failed the same way. At boot it converted fine (nothing loaded yet). Now `launcher_art_step()`, when a picture doesn't convert, frees the city's block and the background buffer (`free_big_pictures()`, what shows them hidden first) and tries once more; `launcher_reload()` after the rescan loads them again.
- **Checked on the board:** the rescan converted it, the city and background came back, and Mario 3 shows its cover.

## #77 Big covers over the C6: resuming, and sockets given back (2026-11-30)

- **What happened:** Super Mario Bros. 2's cover (659,719 bytes, the biggest yet) never arrived: the C6's TLS connection broke off partway, at a different place each time (245,760 bytes twice, then 97 KB, 277 KB, 261 KB...), "closed" or stalled 20 s. A try straight after often couldn't make a secure connection; after a few, "no reply from the C6", then "the C6 has no free socket". The scraper had no retry and didn't log failures.
- **The C6's console in our log:** its UART0 TX reaches P4 GPIO26 (the pin the C6 programmer sketch reads), so `net_metro_p4.cpp` reads it on UART2 (receive only) and prints each line as `C6> ...`. nina-fw logs warnings and up there. Boot text and Wi-Fi events show; the failures above printed nothing (no mbedTLS error).
- **What it showed:** mid-download, the C6 associated again with a **different BSSID** (the network is a mesh: 6c:4c:bc:e6:f2:f0 at boot, ...:c6:32 later). A roam breaks the connections open at the time. Not every stall lined up with one.
- **Fixes:**
  - **Resume** (`rm_http_get_from()`: `Range: bytes=N-`; GitHub raw answers 206). `download()` in the scraper keeps the `.part` and finishes it from where it stopped, for as long as tries get somewhere: 1 s after a try that got data, else 2 then 4 s; three empty tries in a row, or 12 in all, give up. A 200 to a range request starts over. Checked on the computer: stopped at 245,760, the rest from there, identical to the file. Every failure is logged (`scrape: <url>: <why>`), with bytes, of how many, and closed or stalled.
  - **Sockets given back:** `hal_net_open()` didn't stop the socket when the connect failed. With no reply (a handshake past 30 s), the C6 can finish connecting afterwards and keep the slot for good. Now it always sends `STOP_CLIENT_TCP` (it waits for the C6 to be ready, so it lands after).
  - `hal_net_read()` logs why it gave up (request or reply failed, or closed).
- **Checked on the board:** the cover arrived whole, 659,719 bytes.
- **Seen in nina-fw, not changed:** `getClientStateTcp` marks a dead socket free without stopping its client, so a later `STOP_CLIENT_TCP` doesn't stop it either (harmless when mbedTLS already stopped it on the error).

## #78 Scrape all: the names that didn't match (2026-12-01)

- **The test:** scrape all systems on the full card (about 700 games, 10 systems). Nothing stuck, memory steady, one cover broke off and resumed (#77). 21 games had no cover, none from the network: libretro's database and the thumbnails disagree on names. Punctuation ("Cyber-Core" / "Cyber Core", "Yo' Bro" / "Yo, Bro", "Super Breakout" / "Super Breakout!"), case ("You Are" / "You are", "Featuring" / "featuring"), and the thumbnails' combined names for the Master System ("Columns _ Shapes and Columns (USA, Europe, Brazil) (En)", "F-16 Fighting Falcon _ F-16 Fighter _ ...").
- **Fix:** when no box art is found by name (#77's tag dropping included), the scraper fetches the system's list of box art names once (GitHub's tree API, `git/trees/master:Named_Boxarts`, one request, 440 KB for the Game Boy Color, chunked) and picks the closest: title compared as lower-case letters and digits only, against the whole title and each part of a combined one, from both the database's name and the file's; then most tags in common, betas, protos, hacks and `[...]` last. Screenshots use the name it found. Not for the arcade (MAME's list is too long, and the sets' names come straight from the set). The API allows 60 requests an hour without an account; it's one per system with a miss.
- **Checked on the board:** every game has a cover except "Pokemon Jade Version" (a hack the thumbnails don't have).

## #79 Public release; Bezel Project packs convert (2026-12-01)

- **The repo:** github.com/adafruit/Adafruit_Retro_Metro, from here on the main repo, Arcade Machines style (branches and PRs). It starts from a single commit of the tree; earlier history stays in a private repo. Internal hardware notes were trimmed (#9 and #14 removed, #13 shortened).
- **Included:** the Desk of Ladyada theme, built, in `extras/themes/` (81 files, 1.1 MB; its source art packages are not in the repo). Not included: converted themes (Carbon and the like are CC BY-NC-SA; `theme_convert.py` converts one you download) and bezel art.
- **`extras/tools/bezel_convert.py`:** The Bezel Project's packs (RetroArch overlays: `overlay/GameBezels/<pack>/<game>.png`, `overlay/ArcadeBezels/<set>.png`, `overlay/<System-Name>.png`, no window recorded) into a Batocera-layout set (#51). The window is measured from the picture's alpha: the longest run of columns that are mostly transparent, then of rows within those. The bounding box of transparent pixels didn't do: the Game Boy pack's system bezel has stray transparent pixels at the right edge, which made the window run to it. Only the card's games are copied (a pack is thousands of 1920x1080 PNGs), matched like the scraper's list fallback (#78): exact name, else same title with punctuation and case ignored, most tags in common.
- **Checked:** NES, Game Boy and MAME samples from the packs; Super Mario Bros. 3 (USA) (Rev 1).nes took the pack's "(USA)" bezel, pacman.zip took `ArcadeBezels/pacman.png`, MAME-Vertical became `mame-90`. In the preview, Tetris on the converted Game Boy bezel: window 798x720 at 241,0, the game inside it.

## #80 arduino-esp32 4.0.0: the Metro in the official core (2026-12-01)

- **The core:** arduino-esp32 4.0.0 (2026-11-19, ESP-IDF 6.1.1) has the board as "Adafruit Metro ESP32-P4". Its variant covers what `extras/board_support/` was for (GPIO45 as card detect, not SD power; the SDMMC power channel; LDO_VO4 for GPIO39-48; the C6's SDIO pins), so that folder went. Builds before this used a 3.3.10 core copy (`esp32local`) with the bring-up files. (It's back for 3.3.11, the fast build: #83.)
- **Partition scheme:** the board's default is TinyUF2 16MB, a 4 MB app. The firmware is about 4.7 MB, so it needs "Default (6.25MB APP/3.43MB SPIFFS)" (`PartitionScheme=default_16MB`). That overwrites TinyUF2.
- **Code changes for ESP-IDF 6** (all still build on 3.3.10):
  - `soc/i2s_periph.h` moved to `hal/i2s_periph.h` (same struct); `audio_metro_p4.cpp` takes whichever exists.
  - The DPI panel's `flags.use_dma2d` is gone; `esp_lcd_dpi_panel_enable_dma2d()` after `esp_lcd_new_panel_dpi()` replaces it.
  - **USB enumeration filter:** the prebuilt libraries have `CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK=y` (from 3.3.11), and a NULL `enum_filter_cb` refuses every device. Nothing is logged (the libraries log errors only). The pad's light blinked, HPRT showed it connected and powered at full speed but the port was never enabled. `gamepad_metro_p4.cpp` now passes a filter that accepts all.
  - The USB host library is now the `espressif__usb` component (1.6.1), outside IDF; the API we use is the same.
- **Reset after upload:** on this board's P4 (esptool: revision v0.1), the RTS hard reset at the end of an upload leaves the chip in the ROM bootloader: no serial, dark screen. Pressing RESET, or `esptool --after watchdog-reset`, starts the sketch. A bare "hello" sketch does the same, so it's the core's tools, not the library.
- **USB Mode stays "Hardware CDC and JTAG":** uploads and Serial use the P4's USB Serial/JTAG on the USB-C port, which leaves the high-speed OTG controller behind the USB-A port free for USB host.
- **Checked on the board (HDMI):** display, both audio outputs, Wi-Fi through the C6 (no C6 change), SD card scan, an Xbox 360 wired pad and an 8BitDo Pro 3 on its 2.4 GHz adapter, games on several systems.
- **Memory (corrected):** PSRAM use is the same on both cores. An earlier reading here compared against an 8,229 KB "ready:" figure taken in a different launcher state; free PSRAM at "ready:" swings from about 3 to 10 MB with the display, theme and screen. Same sketch, card, HDMI screen and theme:

  | | 3.3.10 | 4.0.0 |
  |---|---|---|
  | Total PSRAM | 16,384 KB | 16,384 KB |
  | Free PSRAM at "ready:" | 3,934 KB | 3,958 KB |
  | Free internal RAM at "ready:" | 101 KB | 229 KB |

  On HDMI the PSRAM goes to the two RGB888 framebuffers (5.4 MB), the screen buffer (1.8 MB), the splash and catalog scan (2.7 MB) and the launcher (2.1 MB).
- **Speed: 4.0.0 is slower, mostly from a smaller L2 cache** (correction in #83: the cache is about 60% of it). The 128 KB of extra internal RAM is the cache's: 3.3.10's P4 libs were built with `CONFIG_CACHE_L2_CACHE_256KB` and `CONFIG_CACHE_L2_CACHE_LINE_128B`, set in esp32-arduino-lib-builder's P4 defconfigs for ESP-SR. [lib-builder #395](https://github.com/espressif/esp32-arduino-lib-builder/pull/395) (2026-09-02) removed them, so 3.3.12, 3.3.13 and 4.0.0 run at ESP-IDF's default, 128 KB with 64-byte lines. CPU clock, PSRAM speed and mode, and compiler optimization (`-Os` in both) are the same. Benchmarks, same card and screen (the self-test sketches run 600 frames flat out; the launcher idles with the theme's animation):

  | Test | 3.3.10 | 4.0.0 | Slower by |
  |---|---|---|---|
  | SNES (Axelay) | 13.2 ms/frame | 19.1 ms | 44% |
  | Genesis (Gley Lancer) | 17.4 ms | 23.7 ms | 37% |
  | PC Engine | 11.6 ms | 16.2 ms | 40% |
  | NES | 6.8 ms | 8.6 ms | 27% |
  | Game Boy | 5.8 ms | 6.4 ms | 11% |
  | Launcher draw (HDMI) | 51 ms | 80 ms | 57% |

  A frame lasts about 16.7 ms: on 4.0.0 SNES is over budget and PC Engine has no margin left. Games still play, with more frames skipped on the way to the screen ("Show frame rate", #81, shows it). The cache size is fixed when the libs are built, so a sketch can't change it. Asked upstream to restore it: [lib-builder #423](https://github.com/espressif/esp32-arduino-lib-builder/pull/423); the maintainers prefer the RAM. The release firmware is built on 3.3.11 instead (#83).
- **Open:**
  - **Pi Touch Display 2** not yet tried on 4.0.0.

## #81 Game settings: "Show frame rate" works; "Frame skip" removed (2026-12-01)

- **Before:** both were in Game settings and saved, but nothing read them.
- **Frame skip, removed:** skipping was always automatic, and still is. A core that falls behind runs the missed frames without drawing them (`skip_video`), more than 6 behind it skips ahead (`MAX_CATCH_UP` in `rm_game.cpp`), and on the board a frame that comes while the presenter is still blitting the last one isn't shown. So "Auto" was the only real choice. An old `game.frameskip` in settings.json is ignored like any unknown key.
- **Show frame rate:** `src/video/rm_fps_overlay` draws "GAME 60 DISPLAYED 52" over the picture's top-left corner (8 px in), refreshed once a second, in a built-in 5x7 font at 3x (405x33 px with DISPLAYED, white on black).
  - **GAME:** frames the core ran (counted where it hands over each frame's audio). Below the system's rate, the emulator can't keep up and the game runs slow.
  - **DISPLAYED:** frames that reached the screen (counted in `present_now()` on the board, in the present callback in `launcher_host`). Below GAME, frames were skipped on the way to the display; the game still runs at full speed.
  - It hides for the first second, and after the in-game menu, so it never shows a half-second count.
  - On the board it's one more `hal_blit_rgb565()` per presented frame, inside the game picture, so the game's own blit covers it again when the setting goes off.
- **Also:** `extras/tools/settings_test` didn't link (no `rm_time.cpp` since the time zone setting); fixed, 268 checks pass.
- **Checked:** `launcher_host` headless, an NES game with the setting on, the label read "GAME 60 SHOWN 60" (renamed DISPLAYED afterwards). The board builds and starts with it.

## #82 Menu items that did nothing, removed; Brightness only on the Pi display (2026-12-01)

- **Removed:**
  - **Smooth pixels** (`game.smooth`; Game settings, and the per-system rows in the system menu and the in-game menu). Games were always scaled nearest-neighbour; only `launcher_host`'s info text read it. Filtering would cost blit time we don't have to spare on 4.0.0 (#80). `extras/tools/scaler_preview` keeps its bilinear preview.
  - **Left stick moves the D-pad** (`input.stick_dpad`). The USB decoder always merges the left stick into the D-pad; now `launcher_host` always does too.
  - **Shut down** (the Quit menu and its copy on START). The Metro has no power switch software can turn off. Restart stays.
  - **Updates** (START), with its "Check for updates" placeholder. **Version** moved to System settings.
- **Old settings files:** `game.smooth`, `game.smooth@<system>` and `input.stick_dpad` are ignored like any unknown key.
- **Brightness:** it's the Pi Touch Display 2's backlight, and does nothing on HDMI (GPIO19 is the LT8912B's HPD_N there, so it's never driven). On HDMI the row is greyed out now: "Set it on the monitor".
- **Tests:** `settings_test`'s override checks used `game.smooth`; they use `game.overscan` and `game.aspect` now. 267 checks pass.

## #83 Full speed again: release firmware on 3.3.11, build profiles (2026-12-02)

- **Espressif's answer** on [lib-builder #423](https://github.com/espressif/esp32-arduino-lib-builder/pull/423): most users want the 128 KB of RAM more, so 4.x keeps the small cache. They pointed at pioarduino's "hybrid compile", which rebuilds the libraries with your own sdkconfig settings. That's for PlatformIO, not the Arduino IDE.
- **Working around it in our code doesn't help.** SNES self-test (Axelay), 4.0.0, ms/frame:

  | Change | ms/frame |
  |---|---|
  | none | 19.08 |
  | `Memory.RAM` and `VRAM` (192 KB) in internal RAM | 18.92 |
  | plus the SPC700 code (26 KB) in internal RAM | 18.46 |
  | the 65816 opcodes (59 KB) instead | 18.73 |

  The emulator's data was never the problem. Code is, but code can run from internal RAM only in `sram_low` (about 175 KB, mostly taken already); the 128 KB the smaller cache gave back is in `sram_high`, data only. The 26 KB already leaves little room on the console. Reverted.
- **The cache settings themselves**, measured by building the 4.0.0 libraries with pioarduino (61.04.00, hybrid compile). Same SNES test:

  | Libraries | ms/frame | Free internal RAM |
  |---|---|---|
  | 3.3.10 (256 KB cache, 128-byte lines) | 13.2 | |
  | 4.0.0 as shipped (128 KB, 64-byte lines) | 18.90 | 380 KB |
  | 4.0.0, 128 KB with 128-byte lines | 17.61 | 380 KB |
  | 4.0.0, 256 KB with 128-byte lines | 15.50 | 249 KB |
  | **3.3.11** (256 KB, 128-byte lines), arduino-cli | **13.23** | 250 KB |

  pioarduino's stock 4.0.0 build matches arduino-cli's (19.08), so the numbers compare. 128-byte lines alone are worth 7% at no RAM cost. Even with 3.3.10's cache, 4.0.0 is 2.3 ms/frame slower: the rest comes from elsewhere in 4.0.0 (ESP-IDF 6, GCC 15), not the cache. #80 blamed it all on the cache.
- **3.3.11 has the cache** (`CONFIG_CACHE_L2_CACHE_SIZE=0x40000`, line 128: it came out 2026-07-24, before lib-builder #395) and runs at 3.3.10's speed. It doesn't have the Metro, so `extras/board_support/` is back: the variant and `boards.local.txt` for 3.3.11 (the USB-C TinyUSB patch and its menu entry stay out: we use Hardware CDC and JTAG). `install.sh` now leaves alone any core that has the Metro built in.
- **Build profiles:** `examples/RetroMetro/sketch.yaml` ([arduino-cli build profiles](https://docs.arduino.cc/arduino-cli/sketch-project-file/)) pins the core and every library:
  - `metro_p4`: esp32 4.0.0. `arduino-cli compile --profile metro_p4 examples/RetroMetro` downloads everything and builds; nothing else to install.
  - `metro_p4_fast`: esp32 3.3.11. arduino-cli installs a profile's core in its own folder (`<data>/internal/esp32_esp32_3.3.11_<hash>`), apart from the Arduino IDE's, so the first compile stops at "board not found"; `install.sh` finds that folder and adds the board.
  - A profile has no field for compiler options; `build_opt.h` already carries them.
  - **Adafruit LT8912B is pinned at 1.1.0:** the Library Manager's 1.0.0 has no `enableAudio()`.
  - Both checked from an empty arduino-cli data folder.
- **Release firmware:** `extras/tools/release_bin.sh` builds `metro_p4_fast` and writes `build/release/RetroMetro-<library version>.bin`: arduino-cli's merged image (bootloader at 0x2000, partition table, `boot_app0`, the app), trimmed of its 0xFF padding from 16 MB to 4.7 MB. It goes at offset 0.
  - **Adafruit WebSerial ESPTool flashes it.** Its bundle knows the P4 and loads a different stub below revision 3.00. Tried on this board: hold BOOT, tap RESET, Connect, no Erase, the file at offset 0, Program, press RESET. The console started. The guide's factory reset page already uses the tool this way for the TinyUF2 bootloader.
  - **Not a UF2:** the Metro ships with TinyUF2 (METROP4BOOT), whose partition table gives the app 4,096 KB (`tinyuf2-partitions-16MB-ota4MB`). The firmware is 4.67 MB on either core.
  - Checked: the release .bin (LT8912B 1.1.0) starts with HDMI picture and sound and reaches the launcher.
- **Open:**
  - **The chip revision of production boards.** This board reports v0.1 and builds use "Before v3.00" (`esp32p4_es`). If boards ship with v3 silicon, the release needs a second .bin (ChipVariant `postv3` in `boards.local.txt`), or a flasher page that picks one.
  - GitHub Releases and a build Action for the .bin.


## #84 Start: the box-art check took 21 s; one read of each folder now (2026-12-03)

- **Symptom:** the splash showed "SCANNING arcade" for ~20 s at every start. The card scan took under 1 s (arcade is the last system, so its line stayed up); the time went to `launcher_art_step()`'s check that every picture is cached, which never changes the status line when nothing needs converting.
- **Measured** (725 pictures, all cached): 21.5 s. Each picture costs a `stat()` of the source (its size and time name the cached file) and one per cached size, and FatFS's `f_stat` searches the folder from the start: 7-15 ms each in a folder of ~450 pictures, ~2,900 of them.
- **Fix:** `art_cache_index_begin()` lists the picture folders and the cache's cover, thumb and marquee folders once each, and the check answers from that (sorted keys, 8 bytes a picture; freed when the check ends). A `stat()` straight after `readdir()` returns that entry costs nothing: ESP-IDF's FAT driver keeps what `readdir()` read and answers a `stat()` of that exact path from it, **once** (it forgets it then, so a second `stat()` searches again: the first try still took 6.3 s for gbc's 447 covers).
- **Now:** the check takes ~0.3 s (gbc's covers: 71 ms), and the launcher is ready 5.6 s after a reset (25.4 s before). Same cache names, so nothing was converted again. The splash says "CHECKING BOX ART" during it. Free internal RAM at ready is unchanged (72 KB).
- What's left: ~2.1 s to the end of the card scan, the splash's minimum time (~1.2 s), and `launcher_create()` (~1.9 s, the theme).
