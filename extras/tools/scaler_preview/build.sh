#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# Build the scaler preview (src/video/rm_video_scale). See main.cpp.
#   ./build.sh && ./scaler_preview --test
#   ./scaler_preview out/        # every system x mode as 1280x720 PNGs
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
MINIZ="$HERE/../host_common/miniz"
OBJ="$HERE/build"
mkdir -p "$OBJ"

cc -O2 -g -w -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -I"$MINIZ" -c "$MINIZ/miniz.c" -o "$OBJ/miniz.o"
c++ -O2 -g -std=c++17 -Wall -Wextra -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -fsanitize=address,undefined \
    -I"$SRC" -I"$MINIZ" \
    "$SRC/video/rm_video_scale.cpp" "$HERE/main.cpp" "$OBJ/miniz.o" \
    -o "$HERE/scaler_preview"

echo "built: $HERE/scaler_preview"
