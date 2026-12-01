<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Vendored Game Boy / Game Boy Color core: gnuboy, from retro-go

Everything else in this directory is **gnuboy**, the GB/GBC emulator by Laguna, Gilgamesh and others (see `CREDITS`), as maintained in [retro-go](https://github.com/ducalex/retro-go) (`retro-core/components/gnuboy`). It's copied at commit `4ced120669750ca7228fd0414211430c1d923166` (2026-01-19), the same retro-go commit as the NES core (`../../nes/core/VENDORED.md`), with one fix (below).

Left out: `docs/` (third-party PDFs), `tests/` (a zip of blargg's test ROMs) and retro-go's `CMakeLists.txt`.

## Changes from upstream

- **`cpu.c` is renamed `gb_cpu.c`.** The library is built with `dot_a_linkage`, so every object goes into one archive, and `ar` keeps one member per file name: gnuboy's `cpu.c` and the NES core's `nes/cpu.c` replaced each other and the link failed. No source in `src/` may share a file name with another.
- **`lcd.c`, marked `Retro_Metro:`.** When a game puts the window at WX 0-6 its first pixels start left of the screen (`WX - 7` is negative), and upstream wrote them before the `BUF` line buffer and the `PRI` priority buffer: memory corruption, found by AddressSanitizer in *Aladdin* (GBC). Both buffers now have 8 bytes of headroom in front, where those off-screen pixels land and are never drawn.

- **`gnuboy.c`, `gnuboy_run()`, marked `Retro_Metro:`.** Upstream checks only at the start of a frame whether the LCD is on. A game that switches the LCD off mid-frame leaves LY at 0, and the frame loop never ends: the console freezes (*Kirby Tilt 'n' Tumble*). The frame now ends when the LCD goes off, and never runs more than two frames' worth of lines.
- **`hw.h`, `readb()`/`writeb()`, marked `Retro_Metro:`.** Addresses wrap at 16 bits, as on the hardware. Upstream let `a + 1` past 0xFFFF (16-bit reads and writes, GBC DMA) index one past the 16-entry memory map.

- **`gnuboy.c`, colorization, marked `Retro_Metro:`.** The Game Boy Color boot ROM picks a per-title palette for original Game Boy games only when Nintendo published the cart; other carts get the default palette. Upstream skipped the publisher check, so a title whose checksum collides with a Nintendo game's got that game's palette: in *Space Invaders* (Taito) the player's ship was drawn black on a black background.

The library sweep (`extras/tools/game_host`, AddressSanitizer, every GB/GBC game on the test card) found the three before this one.

UndefinedBehaviorSanitizer also reports things gnuboy does on purpose and that are harmless on the board: memory-map pointers offset below their buffers (`hw.c`), unaligned 16-bit reads of ROM (`hw.h`), and left shifts of negative audio values (`sound.c`). Those are left as upstream has them.

## License

gnuboy's `COPYING` is the GNU GPL version 2, and retro-go distributes the component under the GPL version 2. The files carry no headers of their own, so the directory is declared **GPL-2.0-only** in `REUSE.toml`, with the authors from `CREDITS`. As with every core, this is a finding for Adafruit's legal review, not a legal conclusion. With the library's `dot_a_linkage`, only sketches that use this core link these objects: through `rm_gb`, or through `rm_machine`, which brings in every core.

## How Retro_Metro drives it

Only `../rm_gb.cpp` includes gnuboy's headers. It initializes the core once, then loads each game from memory (gnuboy points its ROM banks at the caller's buffer and doesn't copy or free it). Each `gnuboy_run()` draws one 160x144 frame straight into an RGB565 buffer, and audio is collected from gnuboy's callback.

DMG (original Game Boy) games are colorized the way a Game Boy Color colors them (`GB_PALETTE_CGB`, gnuboy's default). Battery RAM (and the MBC3 real-time clock) use gnuboy's SRAM functions; save states use its state functions.

To re-vendor: fetch the commit above, copy `retro-core/components/gnuboy` without `docs/`, `tests/` and `CMakeLists.txt`, and compare. Apart from this note and the changes above, the result must equal this directory.
