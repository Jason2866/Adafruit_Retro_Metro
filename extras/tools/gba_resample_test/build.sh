#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# Build the GBA resampler test. See main.cpp.
#   ./build.sh && ./gba_resample_test
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
c++ -O1 -g -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I"$HERE/../../../src" \
    "$HERE/main.cpp" -o "$HERE/gba_resample_test"
echo "built: $HERE/gba_resample_test"
