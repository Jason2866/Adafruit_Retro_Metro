#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# Build the settings checks (src/settings). ./build.sh && ./settings_test
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
c++ -O1 -g -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I"$SRC" \
    "$SRC/settings/rm_settings.cpp" "$SRC/settings/rm_time.cpp" "$SRC/input/rm_controls.cpp" "$HERE/main.cpp" -o "$HERE/settings_test"
echo "built: $HERE/settings_test"
