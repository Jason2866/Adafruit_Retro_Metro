// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro: large static arrays of the vendored cores (the arcade
// machines, the Genesis) and the systems' glue, moved out of the P4's
// internal RAM.
//
// Every core is linked into one firmware, and their static arrays all sit
// in internal RAM at once; the arcade machines' decode caches and ROM copies
// (~205 KB) don't fit beside the console cores'. Arduino's sdkconfig keeps
// .bss internal (CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY is off, and
// Retro_Metro changes no sdkconfig), so each such array becomes a pointer
// to a zeroed PSRAM block allocated at startup, before setup() (see
// rm_psram_calloc() for how PSRAM is there that early):
//
//   static uint8_t tile_pixels[256][8][8];
//   ->  static RM_PSRAM_ARRAY(uint8_t, tile_pixels, 256, [8][8]);
//
// tile_pixels[t][x][y] reads and writes as before; only sizeof(tile_pixels)
// changes (a pointer's size), and no machine uses that except where
// noted. Lifetime and contents are as for the static array: the whole
// run, zeroed at start. On a computer it is plain calloc().

#ifndef RM_PSRAM_H
#define RM_PSRAM_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(ARDUINO_ARCH_ESP32)
#include <stdbool.h>  // esp32-hal-psram.h needs it in C files
#include <esp32-hal-psram.h>
#include <esp_heap_caps.h>
#include <esp_rom_sys.h>
#endif

// THE ALLOCATIONS RUN BEFORE ARDUINO ADDS PSRAM TO THE HEAP. The Arduino core
// brings the PSRAM chip up at system init (psramInit(), before the
// constructors) but adds it to the heap only in initArduino(), after them
// (psramAddToHeap()). So the first allocation here adds it: when the heap
// has no PSRAM yet and the chip is up. initArduino()'s own add then finds
// the region already there and is refused (its log_e is silent at the
// default core debug level). Found on the board: without this, every
// array fell back to internal RAM and the first big one aborted at boot.
static inline void *rm_psram_calloc(size_t size, const char *name) {
  void *p = NULL;
#if defined(ARDUINO_ARCH_ESP32)
  if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) == 0 && psramFound()) psramAddToHeap();
  p = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
  if (!p) p = calloc(1, size);
  if (!p) {
#if defined(ARDUINO_ARCH_ESP32)
    esp_rom_printf("rm_psram: no memory for %s (%u bytes)\n", name, (unsigned)size);  // before Serial exists
#else
    printf("rm_psram: no memory for %s (%u bytes)\n", name, (unsigned)size);
#endif
    abort();
  }
  return p;
}

// `count` elements of `type inner` ("inner" is the trailing dimensions,
// "[8][8]", or empty for a one-dimensional array). The allocation is a
// constructor function (GCC), so this works in C files too; it runs at
// startup, before setup() and before any C++ static initializer could use
// the array. A `static` in front applies to the pointer.
#define RM_PSRAM_ARRAY(type, name, count, inner)                                               \
  type(*name) inner;                                                                           \
  __attribute__((constructor)) static void rm_psram_alloc_##name(void) {                       \
    name = (type(*) inner)rm_psram_calloc((size_t)(count) * sizeof(type inner), #name);         \
  }                                                                                            \
  typedef int rm_psram_##name##_semicolon

#endif  // RM_PSRAM_H
