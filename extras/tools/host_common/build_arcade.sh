#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# Builds the arcade system for the host harnesses into <out>/libarcade.a:
# the Arcade Machines games (src/machines/{pacman,...}, vendored, warnings
# off), their CPU cores (src/cpu), the ArcadeHAL geometry, and Retro_Metro's
# bridge (src/machines/arcade, warnings on). The Z80 is SMS Plus's
# zazu_z80, which every harness already links with the SMS core.
#   build_arcade.sh <out dir> [extra compiler flags, e.g. -fsanitize=thread]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
OUT="$1"
shift
EXTRA="$*"
OBJ="$OUT/arcade_obj"
rm -rf "$OBJ" && mkdir -p "$OBJ"
INC="-I$SRC -I$HERE/shim"
GAMES="pacman mspacman galaga dkong btime invaders"

for c in i8080 m6502 mcs48; do
  cc -O2 -g -std=gnu11 -w $EXTRA $INC -c "$SRC/cpu/$c/$c.c" -o "$OBJ/cpu_$c.o"
done
for g in $GAMES; do
  for f in "$SRC/machines/$g"/*.cpp; do
    c++ -O2 -g -std=c++17 -w $EXTRA $INC -c "$f" -o "$OBJ/$(basename "$f" .cpp).o"
  done
done
c++ -O2 -g -std=c++17 -w $EXTRA $INC -c "$SRC/hal/arcade_video_geom.cpp" -o "$OBJ/arcade_video_geom.o"
c++ -O2 -g -std=c++17 -w $EXTRA $INC -c "$HERE/shim/arduino_shim.cpp" -o "$OBJ/arduino_shim.o"
for f in "$SRC/machines/arcade"/*.cpp; do
  c++ -O1 -g -std=c++17 -Wall -Wextra $EXTRA $INC -c "$f" -o "$OBJ/$(basename "$f" .cpp).o"
done
rm -f "$OUT/libarcade.a"
ar rcs "$OUT/libarcade.a" "$OBJ"/*.o
