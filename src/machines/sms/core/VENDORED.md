<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Vendored Master System / Game Gear core: SMS Plus, from retro-go, with superzazu's Z80

This directory holds three things:

- **SMS Plus**, the Master System / Game Gear emulator by Charles MacDonald, with SMS Plus GX changes by Eke-Eke (see `CREDITS`). It comes as maintained in [retro-go](https://github.com/ducalex/retro-go) (`retro-core/components/smsplus`), copied at commit `4ced120669750ca7228fd0414211430c1d923166`, the same retro-go commit as the NES and Game Boy cores.
- **superzazu's Z80** (`zazu_z80.c`, `zazu_z80.h`, `LICENSE.z80`), MIT, copied from Adafruit_Arcade_Machines (`src/cpu/z80`, commit `4e8d03d`). It replaces the Z80 that SMS Plus ships with (below).
- **Retro_Metro's adapter** between the two (`z80.h`, `rm_sms_z80.c`, MIT).

## Why the Z80 is replaced

SMS Plus's `cpu/z80.c` is MAME's old Z80 core by Juergen Buchmueller. Its header says "released as freeware for non-commercial purposes", and the author reserves the right to change the terms "including retroactively". Those terms aren't compatible with the GPL around it or with an Adafruit library, so it isn't vendored. superzazu's Z80 is MIT-licensed and already runs Pac-Man, Ms. Pac-Man, Galaga and Donkey Kong in Adafruit_Arcade_Machines.

The adapter (`z80.h`, `rm_sms_z80.c`) provides SMS Plus's MAME-style interface on top of it:
- the `Z80` register struct with the memory and port handlers;
- `z80_execute()` time slices, and cycle counts that include the current instruction (for the VDP's H/V counters);
- a level-triggered IRQ and an edge-triggered NMI, with interrupts also taken before a slice's first instruction.

SMS Plus compiles against it unchanged. The adapter's header comment covers the details.

Changes to superzazu's Z80 relative to the Arcade Machines copy, marked `Retro_Metro:`:
- the public functions are prefixed `zazu_` (SMS Plus calls its own `z80_init()` and so on);
- no `arch.h` section attribute;
- one added function, `zazu_z80_take_pending()`, which takes a pending interrupt before the next instruction.

## Left out

- **`cpu/`:** the MAME Z80 and its MAME headers (above).
- **`coleco_bios.h`:** an 8 KB ColecoVision BIOS ROM image, which is copyrighted firmware. ColecoVision isn't supported; `loadrom.c` no longer refers to it.
- **The YM2413 (FM sound) emulators:** `emu2413.c/.h`, `ym2413.c/.h`, `fmintf.c`, `2413tone.h`, `vrc7tone.h`. retro-go has them all disabled with `#if 0`, so Master System FM music (the Japanese FM unit) isn't emulated. `fmintf.h` is kept for its enum.
- **Docs and build files:** `PORTING` and retro-go's `CMakeLists.txt`.

## Changes from upstream

Each change is marked `Retro_Metro:` in the source.

- **One flat directory.** Arduino's build doesn't add subdirectories to the include path, so `cpu/` and `sound/` are gone and `shared.h` includes the files directly.
- **Two files renamed.** `state.c` is now `sms_state.c` and `sound/sound.c` is now `sms_sound.c`: the library is linked as one archive, where file names must be unique, and the Game Boy and NES cores have `sound.c` and `state.c`.
- **`shared.h`:**
  - exact-width integer types (upstream's `uint32` is `unsigned long`, 64 bits on a computer, so the host build behaved differently from the board's);
  - no `<malloc.h>` (not on macOS);
  - the game database's CRC through `rm_crc32()` (outside retro-go upstream stubbed it to 0, which turned the database off).
- **`loadrom.c`:** no ColecoVision BIOS.
- **`vdp.h`, the H/V counter read.** An instruction that runs past the end of a frame counted into a line one past the 262-entry table. That's memory corruption, found by AddressSanitizer in *Choplifter*, *Golden Axe Warrior* and *OutRun*. It now wraps into the next frame's first line, as on the hardware.

UndefinedBehaviorSanitizer also reports things SMS Plus does on purpose and that are harmless on the board: a left shift into the sign bit (`render.c`) and unaligned 32-bit stores into the line buffer (`render.c`). Those are left as upstream has them.

## License

- **SMS Plus** files say GPL version 2 or later (`COPYING`), and retro-go distributes the component under the GPL version 2. The directory is declared **GPL-2.0-or-later** in `REUSE.toml`, except the MIT files listed above, which carry their own headers.
- **`sn76489.c`** (the sound chip, by Maxim, adapted by Charles MacDonald) carries no license text. retro-go's `CREDITS` says Charles MacDonald confirmed his changes fall under "the same license as Maxim's" without naming it. This needs checking.

As with every core, this is a finding for Adafruit's legal review, not a legal conclusion. With the library's `dot_a_linkage`, only sketches that use this core link these objects: through `rm_sms`, or through `rm_machine`, which brings in every core.

## Re-vendoring

1. Fetch the retro-go commit above.
2. Copy `retro-core/components/smsplus`, leaving out what's listed under "Left out".
3. Flatten `sound/` into this directory, with the two renames.
4. Copy `zazu_z80.*` from Adafruit_Arcade_Machines and re-apply the `Retro_Metro:` changes.
5. Compare. Apart from this note, the adapter and the changes above, the result must equal this directory.
