#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT
#
# Installs the local Metro ESP32-P4 board definition into an installed
# arduino-esp32 core, until the board ships in the official core.
#   ./install.sh            -> newest installed core under ~/Library/Arduino15 (macOS)
#   ./install.sh <core dir> -> e.g. ~/.arduino15/packages/esp32/hardware/esp32/3.3.11
# It copies one variant folder and writes boards.local.txt (which the Arduino
# IDE merges with boards.txt); it does not modify any file the core ships.
# The USB-C TinyUSB patch is NOT applied: Retro_Metro uses "Hardware CDC and
# JTAG" mode and does not need it.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
CORE=${1:-$(ls -d "$HOME"/Library/Arduino15/packages/esp32/hardware/esp32/* 2>/dev/null | sort -V | tail -1)}
[ -f "$CORE/boards.txt" ] || { echo "no arduino-esp32 core found at '$CORE'"; exit 1; }
if [ -f "$CORE/boards.local.txt" ] && ! grep -q '^adafruit_metro_esp32p4\.' "$CORE/boards.local.txt"; then
  echo "$CORE/boards.local.txt already exists with other boards; merge by hand"; exit 1
fi
mkdir -p "$CORE/variants/adafruit_metro_esp32p4"
cp "$HERE/variants/adafruit_metro_esp32p4/pins_arduino.h" "$CORE/variants/adafruit_metro_esp32p4/"
cp "$HERE/boards.local.txt" "$CORE/boards.local.txt"
echo "Installed into $CORE -- restart the Arduino IDE, then pick"
echo "Tools > Board > esp32 > Adafruit Metro ESP32-P4 (Local)."
