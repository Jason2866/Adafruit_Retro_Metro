#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# Build the catalog host harness (src/catalog compiled natively). See main.cpp.
#   ./build.sh && ./catalog_host --test
#   ./catalog_host /Volumes/<card> [system]
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
OUT="$HERE/catalog_host"

c++ -O1 -g -std=c++17 -Wall -Wextra -fsanitize=address,undefined \
    -I"$SRC" \
    "$SRC/catalog"/*.cpp \
    "$HERE/main.cpp" \
    -o "$OUT"

echo "built: $OUT"
