#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT
#
# Adds the Metro ESP32-P4 board to arduino-esp32 3.3.11, for the fast build
# (examples/RetroMetro/sketch.yaml, profile metro_p4_fast; see README.md here).
#
#   ./install.sh             every 3.3.11 core in the Arduino data folder: the
#                            copy the metro_p4_fast profile downloads
#                            (internal/esp32_esp32_3.3.11_*) and an Arduino IDE
#                            install (packages/esp32/hardware/esp32/3.3.11)
#   ./install.sh <core dir>  just that core (the folder holding boards.txt)
#
# It copies one variant folder and writes boards.local.txt, which arduino-cli
# and the Arduino IDE merge with the core's boards.txt; no file the core ships
# is changed. Cores that already have the Metro (4.0.0 and later) are left
# alone.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)

install_into() {
  CORE=$1
  if [ ! -f "$CORE/boards.txt" ]; then
    echo "no arduino-esp32 core at '$CORE'"; return 1
  fi
  if grep -q '^adafruit_metro_esp32p4\.' "$CORE/boards.txt"; then
    echo "left alone $CORE: this core has the Metro built in"; return 0
  fi
  if [ -f "$CORE/boards.local.txt" ] && ! grep -q '^adafruit_metro_esp32p4\.' "$CORE/boards.local.txt"; then
    echo "left alone $CORE: its boards.local.txt has other boards; merge by hand"; return 1
  fi
  mkdir -p "$CORE/variants/adafruit_metro_esp32p4"
  cp "$HERE/variants/adafruit_metro_esp32p4/pins_arduino.h" "$CORE/variants/adafruit_metro_esp32p4/"
  cp "$HERE/boards.local.txt" "$CORE/boards.local.txt"
  echo "installed into $CORE"
}

if [ -n "$1" ]; then
  install_into "$1"
  exit $?
fi

# The Arduino data folder: arduino-cli's setting, else the usual place.
DATA=""
if command -v arduino-cli > /dev/null 2>&1; then
  DATA=$(arduino-cli config get directories.data 2> /dev/null || true)
fi
if [ -z "$DATA" ] || [ ! -d "$DATA" ]; then
  case "$(uname -s)" in
    Darwin) DATA="$HOME/Library/Arduino15" ;;
    *) DATA="$HOME/.arduino15" ;;
  esac
fi

FOUND=0
for CORE in "$DATA"/internal/esp32_esp32_3.3.11_* "$DATA"/packages/esp32/hardware/esp32/3.3.11; do
  [ -f "$CORE/boards.txt" ] || continue
  FOUND=1
  install_into "$CORE"
done
if [ $FOUND = 0 ]; then
  echo "no arduino-esp32 3.3.11 under $DATA."
  echo "Run this first, so arduino-cli downloads it (it stops at 'board not found'):"
  echo "  arduino-cli compile --profile metro_p4_fast examples/RetroMetro"
  echo "or name the core folder: $0 <core dir>"
  exit 1
fi
