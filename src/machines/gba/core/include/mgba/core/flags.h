#ifndef FLAGS_H
#define FLAGS_H

#ifndef MINIMAL_CORE
#define MINIMAL_CORE 2
#endif

// Miscellaneous flags
#ifndef COLOR_16_BIT
#define COLOR_16_BIT 1
#endif

#ifndef COLOR_5_6_5
#define COLOR_5_6_5 1
#endif

#ifndef DISABLE_THREADING
#define DISABLE_THREADING 1
#endif

// M_CORE flags
#ifndef M_CORE_GBA
#define M_CORE_GBA 1
#endif

// ENABLE flags
#ifndef ENABLE_DIRECTORIES
#define ENABLE_DIRECTORIES 1
#endif

#ifndef ENABLE_VFS
#define ENABLE_VFS 1
#endif

#ifndef ENABLE_VFS_FILE
#define ENABLE_VFS_FILE 1
#endif

// Standalone / ESP32-P4 ROM streaming cache
#ifndef MGBA_STANDALONE
#define MGBA_STANDALONE 1
#endif

#ifndef MGBA_ROM_CACHE
#define MGBA_ROM_CACHE 1
#endif

// Code that runs too often to wait for the flash cache, but that does not fit
// below the bootloader with the rest of the code in internal RAM
// (RetroMetro/iram_limit.ld). ESP-IDF puts sections named .dram1.* in the
// internal RAM above it, before the data and the heap; with the PMP split off,
// that RAM is executable. Picked from the bench profile (MGBA_BENCH).
#ifndef MGBA_HOT_HIGH
#ifdef ESP_PLATFORM
#define MGBA_HOT_HIGH __attribute__((section(".dram1.gbahot")))
#else
#define MGBA_HOT_HIGH  // the desktop preview: plain code
#endif
#endif

// HAVE flags
#ifndef HAVE_LOCALTIME_R
#define HAVE_LOCALTIME_R 1
#endif

#ifndef HAVE_STRDUP
#define HAVE_STRDUP 1
#endif

#ifndef HAVE_STRLCPY
#define HAVE_STRLCPY 1
#endif

#ifndef PATH_MAX
#define PATH_MAX 256
#endif

#endif  // FLAGS_H
