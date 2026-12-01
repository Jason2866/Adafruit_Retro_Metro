#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# Build the ROM/zip loader host harness. See main.cpp.
#   ./build.sh && ./rom_loader_host --test
#   ./rom_loader_host --card /Volumes/<card>
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
MINIZ="$HERE/../host_common/miniz"
OUT="$HERE/rom_loader_host"
OBJ="$HERE/build"
mkdir -p "$OBJ"

# miniz is C; build it as C, then link (the board uses the P4 ROM's copy).
cc -O2 -g -w -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -fsanitize=address,undefined -I"$MINIZ" -c "$MINIZ/miniz.c" -o "$OBJ/miniz.o"

c++ -O1 -g -std=c++17 -Wall -Wextra -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -fsanitize=address,undefined \
    -I"$SRC" -I"$MINIZ" \
    "$SRC/rom/rm_rom_loader.cpp" \
    "$SRC/catalog"/*.cpp \
    "$HERE/main.cpp" \
    "$OBJ/miniz.o" \
    -o "$OUT"

echo "built: $OUT"
