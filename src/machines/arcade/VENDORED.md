<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Vendored arcade machines: Adafruit_Arcade_Machines

The arcade system runs six games from [Adafruit_Arcade_Machines](https://github.com/adafruit/Adafruit_Arcade_Machines) at commit `4e8d03d` (2026-10-09). This directory (`rm_arcade*`) is Retro_Metro's bridge; the vendored code sits at the same `src/`-relative paths it has upstream, so its `#include`s work unchanged:

| Here | Upstream | What | License |
|---|---|---|---|
| `src/machines/{pacman,mspacman,galaga,dkong,btime,invaders}/` | same | the six machines | MIT |
| `src/hal/arcade_hal_{audio,input,storage,video}.h`, `arcade_video_geom.{h,cpp}` | `src/hal/` | the ArcadeHAL contracts and the shared screen geometry | MIT |
| `src/arch/arch.h`, `esp32/esp32.h`, `rp2040/rp2040.h` | `src/arch/` | per-chip attributes and clocks | MIT |
| `src/cpu/i8080/` | `src/cpu/i8080/` | Intel 8080 (Space Invaders) | MIT |
| `src/cpu/m6502/` | `src/cpu/m6502/` | superzazu/6502 (BurgerTime) | MIT |
| `src/cpu/mcs48/` | `src/cpu/mcs48/` | MCS-48, ported from MAME (Donkey Kong's sound CPU) | BSD-3-Clause |

Not vendored: Lunar Rescue (not planned), the consoles and SCUMM, the boards, settings and storage layers, and upstream's `src/cpu/z80` (see below).

## Changes from upstream

Each change is marked `Retro_Metro` in the source.

- **ArcadeHAL renamed `arcade_*`.** Each `src/hal/arcade_hal_*.h` `#define`s its functions and constants to `arcade_*` names (`hal_storage_mount` -> `arcade_storage_mount`, ...). Otherwise they would meet Retro_Metro's own board HAL: `hal_storage_mount(bool)` and `hal_audio_init()` (the I2S output) have the same C names. The machines still say `hal_*`; `rm_arcade.cpp` implements the `arcade_*` functions.
- **One Z80.** `src/cpu/z80/z80.h` is Retro_Metro's, not upstream's: it maps `z80_init`/`z80_step`/`z80_gen_int`/`z80_gen_nmi` onto SMS Plus's copy of the same superzazu core (`src/machines/sms/core/zazu_z80.c`). Two copies would clash (`exec_opcode` and friends are global).
- **i8080 names prefixed `i8080_`.** The core's functions are all global with names like `ADD`, `CALL`, `IN`, `interrupt` and `exec_opcode` (the Z80's has the same). `i8080.h` renames the four it exports; `i8080.c` renames its opcode helpers, after its `#include`s.
- **Large static arrays in PSRAM.** Every array of 2 KB or more in the machines (25: decode caches, ROM copies, sound FIFOs; ~205 KB) is declared with `RM_PSRAM_ARRAY` (`src/arch/rm_psram.h`): a pointer to a zeroed PSRAM block allocated at startup by a constructor function, used exactly as the array was. All the cores link into one firmware, and their static data shares the P4's internal RAM; the Arduino sdkconfig can't put `.bss` in PSRAM. The matching `extern` declarations in the headers became pointers. The one `sizeof` on such an array (`btime_audio.cpp`, `g_ring`) now uses the element count.

Checked after these changes: all six games, 1500 frames with the same input, give byte-identical screenshots and audio before and after the PSRAM change (`extras/tools/game_host`).

## How the bridge runs them

See `rm_arcade.h`. In short: the zip's name picks the machine; the machine's `/rom/<file>` and `/prom/<file>` reads are served from the zip (or its MAME parent's), `/samples/<file>` from `/roms/arcade/samples/<set>/`; the machine is set to its tate rotation with aspect stretch off so its raster lands 1:1 on the 320x240 canvas, which is turned upright into the frame the game loop scales; its 22,050 Hz fill callback is pulled once a frame and resampled to 32 kHz.
