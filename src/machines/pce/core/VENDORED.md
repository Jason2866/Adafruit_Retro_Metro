<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Vendored PC Engine / TurboGrafx-16 core: PCE-GO, from retro-go

Everything else in this directory is **PCE-GO**, the PC Engine emulator by Alex Duchesne (ducalex) and Macs75. It derives from HuExpress, which derives from Hu-Go!, which derives from Bero's PCE emulator; the authors are in `CREDITS`. It's copied from [retro-go](https://github.com/ducalex/retro-go) (`retro-core/components/pce-go`) at commit `4ced120669750ca7228fd0414211430c1d923166`, the same retro-go commit as the other cores.

It emulates HuCards only (no CD-ROM²).

Left out:
- `docs/`: third-party hardware notes (Charles MacDonald's `pctech.txt`, marked as an unpublished copyrighted work; Paul Clifford's `psg.txt`);
- `ports/example.c`: a stub;
- retro-go's `CMakeLists.txt`.

## Changes from upstream

Each change is marked `Retro_Metro:` in the source.

- **`pce-go.h`:** the CRC goes through `rm_crc32()`. Outside retro-go upstream stubbed it to 0, which turned off the ROM fix-up table in `pce-go.c` (Blazing Lazers' two-part ROM, Populous' card RAM, Legend of Hero Tonma's encoding).
- **`pce.h` / `pce.c`:** a `pce_line_hook`, called after each scanline if set. The host uses it to mix audio ten times a frame. The PSG guesses how long each sample-playback (DDA) value lasts from how often it's called, and retro-go calls it about that often from a separate task.
- **`pce.c` and `gfx.c`, picture size.** The picture size kept from the game's video registers, and the lines and width drawn, stay inside the 352x242 frame buffer. Upstream wrote past its end when a game set a taller or wider picture, or when the end-of-frame flush asked for line 242 (*Legend of Hero Tonma*, *Ninja Spirit*, found by AddressSanitizer).
- **`psg.c`, sample playback.** Each value is written three times, and upstream checked the buffer's end only between values, so up to five went past the end of the mixing buffer on the stack (*Bonk's Adventure*, *Blazing Lazers*, *Devil's Crush*).

Known upstream quirk, worked around in `../rm_pce.c` rather than patched: `psg_update()` in mono mode writes one past the buffer when asked for an odd number of samples, and applies the left and right master volumes to alternate samples. The glue runs the PSG in stereo and mixes down itself.

UndefinedBehaviorSanitizer also reports things PCE-GO does on purpose and that are harmless on the board: unaligned 16-bit reads (`pce.h`) and a left shift into the sign bit (`gfx.c`). Those are left as upstream has them.

## License

PCE-GO's `COPYING` is the GNU GPL version 2. Its lineage (HuExpress, Hu-Go!) is GPL as well. The files carry no headers of their own, so the directory is declared **GPL-2.0-only** in `REUSE.toml`, with the authors from `CREDITS`. As with every core, this is a finding for Adafruit's legal review, not a legal conclusion. With the library's `dot_a_linkage`, only sketches that use this core link these objects: through `rm_pce`, or through `rm_machine`, which brings in every core.

To re-vendor: fetch the commit above, copy `retro-core/components/pce-go` without what's listed as left out, re-apply the `Retro_Metro:` changes, and compare. Apart from this note and those changes, the result must equal this directory.
