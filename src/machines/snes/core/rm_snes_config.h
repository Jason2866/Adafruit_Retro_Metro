/* SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
 *
 * SPDX-License-Identifier: MIT
 *
 * Retro_Metro: the build settings pico-snesPlus passes on its compiler
 * command line (snes9x/CMakeLists.txt and tools/host-harness/build.sh).
 * An Arduino library can't set compiler flags, so every .c file in this
 * folder includes this first. */
#ifndef RM_SNES_CONFIG_H
#define RM_SNES_CONFIG_H

#include <stddef.h>  /* the harness forces these two in */
#include <stdint.h>

#ifndef RIGHTSHIFT_IS_SAR
#define RIGHTSHIFT_IS_SAR      /* >> on a negative number shifts in sign bits (GCC/Clang, RISC-V, ARM) */
#endif
#ifndef FAST_LSB_WORD_ACCESS
#define FAST_LSB_WORD_ACCESS   /* little-endian, unaligned 16-bit reads allowed */
#endif
#ifndef NO_ZERO_LUT
#define NO_ZERO_LUT            /* pico-snesPlus's color math without the 64 KB lookup tables */
#endif
/* The special chips pico-snesPlus builds with by default (its CMakeLists). */
#ifndef ENABLE_SDD1
#define ENABLE_SDD1 1          /* Street Fighter Alpha 2, Star Ocean */
#endif
#ifndef ENABLE_SPC7110
#define ENABLE_SPC7110 1       /* Tengai Makyou Zero */
#endif

/* Not defined: PICO_SNESPLUS_HSTX (RGB555 output; we want RGB565, port.h's
 * default), RENDER_TO_FB (the RP2350's strip renderer: we render whole
 * frames), ENABLE_MSU1. */

/* port.h tags start-up code to keep it in flash while the RP2350 copies the
 * rest to SRAM, through a linker-section name; not used here. */
#define S9X_COLD_INIT

/* The core is built with -fno-strict-aliasing upstream. And for speed: an
 * Arduino ESP32 build compiles everything for size (-Os), and the board
 * can't emulate SNES at full speed (SA-1 games least), so -O2 here (before
 * no-strict-aliasing, which -O2 would turn back on). */
#if defined(__GNUC__) && !defined(__clang__)
#if defined(ESP_PLATFORM)
#pragma GCC optimize("O2", "no-strict-aliasing")
#else
#pragma GCC optimize("no-strict-aliasing")
#endif
#endif

#endif /* RM_SNES_CONFIG_H */
