#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT
#
# Builds the release firmware: build/release/RetroMetro-<version>.bin, one
# file holding the bootloader, partition table and console, to write at
# offset 0 (Adafruit WebSerial ESPTool, or esptool write-flash 0x0). The
# version comes from library.properties.
#
#   extras/tools/release_bin.sh [arduino-cli options, e.g. --config-file x.yaml]
#
# It builds the metro_p4_fast profile (examples/RetroMetro/sketch.yaml):
# esp32 3.3.11, whose larger L2 cache runs the emulators at full speed
# (extras/DEVNOTES.md #83). The first run downloads 3.3.11 and stops at
# "board not found"; run extras/board_support/install.sh, then this again.
#
# The build is for chips before revision 3.00 (Chip Variant "Before v3.00"),
# like the Metro ESP32-P4 Hydra boards so far.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
VERSION=$(sed -n 's/^version=//p' library.properties)
[ -n "$VERSION" ] || { echo "no version in library.properties"; exit 1; }
BUILD="$ROOT/build/release/sketch"
OUT="$ROOT/build/release/RetroMetro-$VERSION.bin"
mkdir -p "$BUILD"

arduino-cli "$@" compile --profile metro_p4_fast --build-path "$BUILD" examples/RetroMetro

# arduino-cli's merged image is padded with erased flash (0xFF) to 16 MB.
# Trim it to the last 4 KB sector in use: the flasher only writes what's there.
python3 - "$BUILD/RetroMetro.ino.merged.bin" "$OUT" << 'EOF'
import sys
data = open(sys.argv[1], "rb").read()
end = len(data.rstrip(b"\xff"))
end = (end + 4095) // 4096 * 4096
open(sys.argv[2], "wb").write(data[:end])
EOF

SIZE=$(wc -c < "$OUT" | tr -d ' ')
SUM=$(shasum -a 256 "$OUT" 2> /dev/null || sha256sum "$OUT")
echo "$OUT ($SIZE bytes)"
echo "sha256 ${SUM%% *}"
