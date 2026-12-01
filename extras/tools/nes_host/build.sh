#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# Build the NES host harness (src/machines/nes on the computer). See main.cpp.
#   ./build.sh && ./nes_host "/Volumes/<card>/roms/nes/Balloon Fight (USA).nes" --shot 300:out.png
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
MINIZ="$HERE/../host_common/miniz"
OBJ="$HERE/build"
NC="$SRC/machines/nes/core"
mkdir -p "$OBJ/core"

# The vendored core is C, built as on the board, warnings off (it's upstream code).
(cd "$OBJ/core" && cc -O2 -g -std=gnu11 -w -I"$SRC" -c "$NC"/nofrendo.c "$NC"/nes/*.c "$NC"/mappers/*.c)
cc -O2 -g -std=gnu11 -Wall -I"$SRC" -c "$SRC/machines/nes/nes_core.c" -o "$OBJ/nes_core.o"
cc -O2 -g -w -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -I"$MINIZ" -c "$MINIZ/miniz.c" -o "$OBJ/miniz.o"

c++ -O2 -g -std=c++17 -Wall -Wextra -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -I"$SRC" -I"$MINIZ" \
    "$SRC/machines/nes/rm_nes.cpp" "$SRC/rom/rm_rom_loader.cpp" "$SRC/catalog/rm_systems.cpp" \
    "$SRC/video/rm_video_scale.cpp" "$HERE/main.cpp" \
    "$OBJ"/core/*.o "$OBJ/nes_core.o" "$OBJ/miniz.o" -o "$HERE/nes_host"

echo "built: $HERE/nes_host"
