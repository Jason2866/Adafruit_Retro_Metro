<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Retro_Metro plan

A retro gaming machine on the [Adafruit Metro ESP32-P4 Hydra](https://www.adafruit.com/product/6536), written up as an **Adafruit Learn Guide for makers**.

## Hardware

| Part | Connection |
|---|---|
| Metro ESP32-P4 Hydra | P4 v1 silicon (not P4X), 360 MHz, 16 MB PSRAM, 16 MB flash, ESP32-C6 for Wi-Fi |
| [Pi Touch Display 2](https://www.adafruit.com/product/6408), 5" or 7" ([7"](https://www.adafruit.com/product/6079)) | DSI connector, 2 lanes, 720x1280 portrait. Touch and backlight on I2C (see DEVNOTES #3). |
| or HDMI via [LT8912B DSI-to-DVI](https://www.adafruit.com/product/6539) | DSI connector. Plan for 720p or lower: 1080p60 needs 4 lanes and the Metro has 2. GPIO19 becomes HPD_N. |
| USB gamepads | USB-A high-speed host port, directly or through a hub |
| [MAX98357 stereo I2S amp](https://www.adafruit.com/product/6513) | BCLK D2, LRC D3, DIN D4 (our choice; the P4 routes I2S to any GPIO) |
| GPIO buttons/joysticks via [WingShield ScrewShield](https://www.adafruit.com/product/196) | D5-D12 plus A0-A2 as digital buttons, A3-A5 kept for an analog stick. D13 (LED) is the last resort. A seesaw/MCP23017 on STEMMA QT can add more players. |
| microSD | 4-bit SDMMC slot 0 (GPIO39-44), card detect GPIO45. ROMs, saves, settings, themes, scraped media. |

The pin map is in `src/boards/metro_p4/board_config_metro_p4.h`. The board itself is in arduino-esp32 from 4.0.0.

## Decisions (2026-11-13)

1. **Arduino from the start.** The arduino-esp32 3.3.x prebuilt P4 libraries (ESP-IDF 5.5.4) already include USB host with hubs, MIPI-DSI, the PPA, JPEG decode and C6 Wi-Fi (DEVNOTES #1). Learn Guide readers get "open the IDE, pick the board, upload." CircuitPython was ruled out because it's too slow for the emulator cores.
2. **Same layout as Adafruit_Arcade_Machines.** `src/hal/` holds contracts, `src/boards/metro_p4/` implements them, and `src/machines/<system>/` will hold the emulator cores. `examples/` contains the composition roots and `examples/SelfTest/` the bring-up sketches. All includes are src-root-relative, and every sketch includes `<Retro_Metro.h>` first.
3. **No sdkconfig changes, ever.** Anything that needs menuconfig is a blocker to work around, not a setting to flip.
4. **Vendor the dependencies.** No IDF component manager. Display init, emulator cores and (later) LVGL are vendored, or come from Library Manager libraries.
5. **No giltal `.papp` dynamic loading.** One monolithic firmware switches systems at runtime. [giltal/ESP32_P4_Launcher](https://github.com/giltal/ESP32_P4_Launcher) is a reference for its cores and P4 drivers. If flash gets tight, use a custom `partitions.csv` in the sketch folder.
6. **The display HAL is framebuffer-shaped**, unlike Arcade Machines' scanline HAL. Callers draw RGB565 in the panel's native orientation, and rotation to landscape is a PPA job.
7. **The SD card uses a RetroPie-style layout** (`/roms/<system>/` with RetroPie short names, optional `gamelist.xml` and `media/`), so RetroPie folders and Skyscraper output copy straight over. The full spec is in `extras/SD_CARD_LAYOUT.md`.
8. **Licensing is per component**, using REUSE like Arcade Machines. The library is MIT. The Pi Display 2 init tables are GPL-2.0-only (kernel-derived), and the emulator cores carry their own licenses (nofrendo GPL-2.0, snes9x non-commercial, gwenesis AGPL-3.0). That's fine for an open-source Learn Guide, but don't preinstall those cores on anything sold.

## Phases

### Phase 1: Bring-up self-tests (in progress)

- [x] Library scaffold, board config, board-support files, private repo
- [x] `display_selftest`: Pi Touch Display 2 over DSI (I2C scan, MCU detect, DSI color bars, solid colors, orientation chart, fill-rate timing, GT911 touch)
- [x] `sd_selftest`: card-detect polarity, 4-bit mount, listing, 4 MB write/verify at 20 and 40 MHz
- [x] display_selftest on hardware (5"): all stages pass, landscape = native rotated 90 (DEVNOTES #7)
- [x] sd_selftest on hardware: card detect active LOW, 4-bit at 40 MHz OK, reads ~2.7 MB/s (DEVNOTES #8)
- [ ] Speed up SD reads (raw read() vs File.read(); DEVNOTES #8)
- [ ] `audio_selftest`: I2S tone and sweep through the MAX98357 (written and compiles, DEVNOTES #46; needs a working board)
- [x] `usb_gamepad_selftest`: DualShock 4 plugged in directly, all buttons and sticks, 250 Hz, hot-plug works (DEVNOTES #11)
- [x] Retro-Bit Genesis 6-button pad, plugged in directly: all 8 buttons and the D-pad (DEVNOTES #12)
- Test with hubs, but be careful with current draw on unpowered hubs: one Metro had a failure that may have been caused by this, unsure (DEVNOTES #13). Use a powered hub.
- [ ] Gamepads through a hub, 2+ players; XInput (Xbox 360-style) pads
- [ ] Make sure serial logging can never block the game loop (`Serial.setTxTimeoutMs(0)`; DEVNOTES #12)
- [ ] Clean up the unplug teardown errors; set the DS4 light bar to the player color
- [ ] `hdmi_selftest`: LT8912B at 720p
- [ ] `gpio_input_selftest`: ScrewShield buttons and analog stick

### Phase 2: First system end to end

- [ ] Video scaler: emulator frame -> 1280x720 landscape (the portrait panel rotated), native aspect ratios, see "Video scaling" below
- [x] Scaler math + a Mac preview of every system in every mode (`src/video/rm_video_scale`, `extras/tools/scaler_preview`, DEVNOTES #28)
- [x] Shared game loop `src/game/rm_game`: pacing, hotkey, menu actions, battery saves every 5 s, save-state on exit / load on start; the preview uses it, `game_test` checks it (DEVNOTES #38)
- [x] Audio ring buffer `src/audio/rm_audio_ring` (the Arcade Machines `console_audio` pattern, lock-free across cores, pause/restart), preview plays through it; `audio_ring_test` (DEVNOTES #39)
- [x] Audio HAL: the I2S task on the board that pulls from the ring (`src/hal/rm_hal_audio.h`, `boards/metro_p4/audio_metro_p4.cpp`; compile-only until the replacement board, DEVNOTES #46)
- [x] NES core vendored from Arcade Machines (nofrendo), Retro_Metro glue `rm_nes` with battery saves, `nes_host` headless harness (screenshots, WAV, video), `nes_selftest` for the board (DEVNOTES #30)
- [x] NES playable in the launcher preview on the Mac: keyboard, sound, battery saves, SELECT+START quits (DEVNOTES #31)
- [ ] NES on the board: display path (PPA scale + rotate), I2S audio, USB pads, the game loop in its own task
- [x] The board sketch `examples/RetroMetro`: LVGL launcher through the PPA, double-buffered display, USB pads, scan task, game task with PPA present; compiles, not yet run (DEVNOTES #49)
- [x] RetroMetro running on a spare board: launcher, Mantapad, NES game (DEVNOTES #54)
- [x] Board: launcher speed (flat panorama, dirty-area blit, overlapped swap: idle 12 fps, panning 7 fps) and box art cached across boots (DEVNOTES #55)
- [x] Splash as a base and patches (`theme_splash_patches.py`), no more flashing; theme author's guide `extras/THEMES.md` (DEVNOTES #56)
- [x] `launcher_host --prepare`: box art, panoramas and bezels converted on a computer, cache names shared with the board; bezels on the board; one persistent screen buffer (DEVNOTES #57)
- [ ] Board: LVGL PPA draw unit; internal RAM across several games; flatten the DoLA city into the theme permanently (one strip or per-system backgrounds)
- [x] The game loop on a thread of its own: `rm_game_runner` hands the game between the game thread and the UI, the preview plays on a thread, `game_runner_test` under ThreadSanitizer; found and fixed an audio-ring race on resume (DEVNOTES #47)
- [x] In-game menu (Select+Start or hold Select): resume, save/load state in 4 slots, reset, this system's video settings, quit (DEVNOTES #32)
- [ ] Save-state thumbnails in the menu
- [x] Controller settings and remapping: each system's buttons in a table with defaults (`src/input/rm_controls`), remapped per system from the main menu, the in-game menu or View options (left/right, or A then press the button), saved in settings.json; the Button layout setting (Nintendo/Xbox) for USB pads; Home opens the in-game menu (DEVNOTES #45)
- [x] One machine interface for every core (`rm_machine`), `game_host` harness for any system (DEVNOTES #33)

#### Video scaling (decided 2026-11-17)

Games show at their native aspect ratio. The screen is 1280x720 landscape: the 720x1280 panel rotated 90°, by the P4's PPA (scale, rotate and mirror in one pass, separate X/Y scale factors, straight from the core's frame into the display buffer).

Modes (Game settings > Aspect ratio; the defaults are decided):

| Setting | Default | Meaning |
|---|---|---|
| Aspect ratio: **Original** | yes | Correct shape: 4:3 for TV consoles (their pixels weren't square), native for handhelds (square pixels), at the largest whole-number height that fits, so every row is equally tall. Width follows the aspect. Never stretched to fill the screen (decided 2026-11-17). |
| Aspect ratio: Pixel perfect | | Whole-number scaling only, identical pixels, small borders. |
| Aspect ratio: Stretch | | Fill 1280x720. |
| ~~Smooth pixels~~ | removed | Always nearest-neighbour (sharp). The setting was removed because nothing applied it (DEVNOTES #82). |
| Crop overscan | **on** | Hide the lines TVs hid: NES 8 top + 8 bottom (256x240 -> 256x224). |

Targets on 1280x720:

| System | Native | Shape | Original | Pixel perfect |
|---|---|---|---|---|
| NES | 256x240 (224 cropped) | 4:3 | 896x672 cropped (960x720 uncropped) | 768x672 cropped (768x720) |
| SNES, PC Engine | 256x224 | 4:3 | 896x672 | 768x672 (3x) |
| Genesis | 320x224 (or 256 wide) | 4:3 | 896x672 | 960x672 (3x) |
| Master System, ColecoVision, Atari 2600 (160x192) | 256x192 | 4:3 | 768x576 (3x tall) | 768x576 (3x) |
| Game Boy, GBC, Game Gear | 160x144 | 10:9 square | 800x720 (5x) | 800x720 (5x) |
| GBA | 240x160 | 3:2 square | 960x640 (4x) | 960x640 (4x) |
| Lynx | 160x102 | square | 1120x714 (7x) | 1120x714 (7x) |
| Doom | 320x200 | 4:3 | 800x600 (3x tall) | 960x600 (3x) |

Rules:
- **Recompute the target whenever the core's frame size changes**, not once per system. Genesis switches between 256 and 320 wide, SNES has hi-res modes, PC Engine widths vary.
- **Side space is black for now.** Later, a theme "bezel" image (Batocera-style decorations).
- **Global setting plus per-system overrides** in View options (SELECT in a game list), done (DEVNOTES #29). Per-game overrides later, if wanted.
- **Scaler math is plain code, tested on the Mac harness** (every system × mode), with a preview of a sample frame in each mode: `src/video/rm_video_scale`, `extras/tools/scaler_preview` (DEVNOTES #28).

### Phase 3: EmulationStation-style frontend

- [x] LVGL launcher prototype on the Mac: system carousel, game list with folders, detail view with art and metadata (`src/launcher/`, `extras/tools/launcher_host`, DEVNOTES #18)
- [x] Main menu on START (Batocera-style sections) with settings saved to `/retro_metro/settings.json` (`src/settings/`, DEVNOTES #19)
- [x] SELECT menus: Quick access on the carousel, View options in game lists (letter jump, sort, favorites, flat/folders, random) (DEVNOTES #20)
- [ ] Launcher on the board: LVGL display driver (landscape on the portrait panel), gamepad and GPIO input to the button mask, Arduino `lv_conf.h`
- [x] Latin-1 font so accented names draw (Montserrat from its TTF via TinyTTF, DEVNOTES #44)
- [ ] Launch into an emulator core
- [x] ROM scanner and `gamelist.xml` reader (`src/catalog/`): RetroPie folders and aliases, subfolders, hidden/favorite, Skyscraper media by gamelist path or by file name. 102 host checks pass, and the real card scans as 708 games in 7 systems (DEVNOTES #15). `catalog_selftest` compiles; **run it on the new board** for scan time and RAM.
- [x] Real Skyscraper output read correctly (nes on RETMET1), with a Retro_Metro `artwork.xml` and the recommended command (DEVNOTES #16)
- [x] ROM loader with in-memory unzip (`src/rom/`), using the inflate in the P4 mask ROM. 32 host checks pass, and all 708 games on RETMET1 load, including the 3 GB zips with verified CRCs (DEVNOTES #17).
- [x] Themes: `theme_convert.py` turns ES/Batocera themes (Carbon) into board-ready art; the launcher draws a themed carousel and game lists; theme picker in UI settings (DEVNOTES #21)
- [x] "Desk of Ladyada" theme built from the 2025 DoLA art (`make_dola_theme.py`, DEVNOTES #22). Art stays out of the repo until it is public.
- [x] DoLA theme part 2: parallax panorama from the layered PSD + animated pixel Ladyada (idle/run/jump) on the systems view (DEVNOTES #24)
- [x] Startup splash (theme splash frames or built-in); DoLA uses the animated end scene (DEVNOTES #25)
- [x] Board: run the catalog scan in its own task so the splash keeps animating (`rm_catalog_job`, DEVNOTES #47; started by `examples/RetroMetro`, #49)
- [ ] Board: measure the parallax pan frame rate; PPA scaling/blending if it drops frames
- [ ] Board: a P4 hardware-JPEG LVGL decoder for theme backgrounds (TJPGD fails on them)
- [x] Box art cache: converted once at the shown size into LVGL .bin files during the splash, rebuilt when the source changes (DEVNOTES #43)

### Phase 4: More systems and polish

- [x] Arcade: six games from Adafruit_Arcade_Machines (Pac-Man, Ms. Pac-Man, Galaga, Donkey Kong, BurgerTime, Space Invaders) as one "arcade" system, MAME ROM sets as zips in `/roms/arcade`; playable in the preview; board build links (DEVNOTES #48)
- [x] Arcade: screen rotation setting (0/90/180/270 Degrees, as Batocera), DoLA "ARCADE" logo (DEVNOTES #48)
- [ ] Arcade: save states, run on the board
- [ ] Genesis: Fire Shark and Hellfire place no sprites (core accuracy, DEVNOTES #53)
- [x] Bezels in Batocera's decorations layout (`/bezels/<set>`): per game, system or set default; one Bezel setting under Game settings; preview and board (DEVNOTES #51)
- [x] GB/GBC: gnuboy from retro-go (Peanut-GB has no Game Boy Color), playable in the launcher preview, all 451 card games pass the sweep, `gb_selftest` for the board (DEVNOTES #33)
- [x] Master System / Game Gear: SMS Plus from retro-go on superzazu's MIT Z80 (MAME's non-commercial Z80 replaced), all 119 SMS card games pass the sweep, `sms_selftest` for the board; Game Gear untested until GG ROMs are on the card (DEVNOTES #35)
- [x] PC Engine / TurboGrafx-16 (HuCards): PCE-GO from retro-go, all 96 card games pass the sweep, video modes that change size handled (`rm_machine` `video_format`), `pce_selftest` for the board (DEVNOTES #36)
- [x] Genesis / Mega Drive: GwENESIS (cleared for this non-commercial guide), `src/machines/md`, all 20 card games pass the sweep, `md_selftest` for board speed (DEVNOTES #37, #40)
- [x] SNES: pico-snesPlus's snes9x (Super FX, SA-1, DSP-1, S-DD1, SPC7110), save states from retro-go, all 19 card games pass the sweep, `snes_selftest` (DEVNOTES #41)
- [x] Atari 2600: Stella (libretro stella2014), joystick and console switches, save states, `a2600_selftest` (DEVNOTES #42)
- [ ] Game list as a grid of box art (future): a View options setting, List / Grid. Tiles use the 132x180 THUMB covers already prepared for every game (the system cards' size), 7 across and 3 rows; a name tile for games without art and a folder tile for folders; the selected game's name (and maybe year, genre, players) in a strip at the bottom in place of the detail panel. Same entry list as the list view, so sort, favorites, folders and jump to letter carry over. Left/right by tile, up/down by row, shoulders by page. To measure on the board: a row scroll reads 7 covers (about 330 KB) from the card; with themed backgrounds, prefetch the next row if it's slow. Open: one setting for all systems or per system (start global).
- [ ] GBA as a stretch goal
- [ ] Performance targets (giltal's figures):
  - 8-bit systems: full speed
  - Genesis: about 54 fps
  - SNES: about 35 fps
- [ ] In-game menu, save states, settings, Wi-Fi file transfer via the C6

## Open questions


- ~~Metro schematic: which LDO powers the D-PHY?~~ VO3 at 2.5 V works (DEVNOTES #7).
- **Card-detect polarity:** `sd_selftest` measures it.
- ~~Variant upstreaming~~: the Metro P4 is in arduino-esp32 4.0.0 (DEVNOTES #80).
- **Production boards' chip revision:** this board is v0.1 ("Before v3.00"). When the Metro P4 Hydra ships, check with `esptool chip-id`; v3 silicon needs a second release .bin (DEVNOTES #83).
- ~~Repo~~: github.com/adafruit/Adafruit_Retro_Metro.
