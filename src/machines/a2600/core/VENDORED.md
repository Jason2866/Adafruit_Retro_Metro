<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Vendored Atari 2600 core: Stella, from libretro's stella2014

Everything else in this directory is **Stella**'s emulation core (Bradford W. Mott, Stephen Anthony and the Stella Team) as packaged by [libretro's stella2014](https://github.com/libretro/stella2014-libretro): Stella 3.9.x's `src/common`, `src/emucore` and the libretro `stubs` (a minimal `OSystem`), at commit `7d1361e407e63f29e52892655069e5fb4096e691` (2026-09-04). That repository has kept fixing the core since 2014: newer cartridge types (CDF, BUS, the ARM cartridges through `Thumbulator.c`), determinism and memory safety.

The glue (`../rm_a2600.{h,cpp}`) does what the repository's `libretro.cxx` frontend does, and is GPL-2.0 for that reason:
- Settings, cartridge and console creation;
- the events, then each controller's and the switches' `update()`;
- one TIA update a frame;
- the sound fragment at 31,400 Hz, with a DC-blocking filter;
- `StateManager` for save states.

## License

`LICENSE.stella` is the GNU GPL version 2, which the file headers point to. I found no "or later" statement, so it's recorded as **GPL-2.0-only**, the same open question as the Game Boy and PC Engine cores, which only matters for combining with GPL-3/AGPL code.

## Changes from upstream

Each change is marked `Retro_Metro` in the source.

- **One flat directory, `.cxx` renamed `.cpp`.** Arduino compiles `.cpp` and doesn't add subdirectories to the include path. `M6502.ins` and `Thumbulator_execute.ci` are `#include`d, so their names stay.
- **`KidVid.hxx`:** includes `rm_a2600_stream.h` instead of libretro's `streams/file_stream.h`, mapping `RFILE` to stdio. The four functions KidVid declares are in the glue.
- **`TIATables.hxx/.cpp`:** `PxPosResetWhen` (200 KB) is allocated on the heap instead of being a static array. On the board that puts it in PSRAM; as a static it took 205 of the 328 KB of internal RAM a sketch gets (globals went from 284 KB to 80 KB). The indexing is unchanged.
- **Left out:** `libretro.cxx` and libretro-common (replaced by the glue), `src/cheat` (not built upstream either), `M6502.m4` and `stella.pro`.

## Notes

- **UndefinedBehaviorSanitizer** reports one harmless thing: a cartridge computes an address from the debugger's null code-access table, which is never read.
- **Flash:** about 1.5 MB, mostly Stella's built-in game properties database (cartridge types and controllers by MD5).
