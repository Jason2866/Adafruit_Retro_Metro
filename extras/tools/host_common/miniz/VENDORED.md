<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# miniz (host harnesses only)

- Source: https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
  (sha256 `ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5`)
- Files: `miniz.c`, `miniz.h`, `LICENSE`, unmodified.
- Used by: `extras/tools/rom_loader_host`.

**Not built for the board.** `src/rom/rm_rom_loader.cpp` includes `"miniz.h"`. On the ESP32-P4 that resolves to the core's `esp_rom/include/miniz.h`, whose `tinfl_decompress` is in the chip's mask ROM (`esp32p4.rom.ld`: `tinfl_decompress = 0x4fc000f8`). So it costs no flash. Both define `MINIZ_NO_ZLIB_COMPATIBLE_NAMES`, because otherwise miniz `#define`s `crc32`.
