#ifndef _SHARED_H_
#define _SHARED_H_

// Retro_Metro: exact-width types. Upstream's `long` is 64 bits on a 64-bit
// computer, so the host build would differ from the board's.
#include <stdint.h>
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;

typedef int8_t int8;
typedef int16_t int16;
typedef int32_t int32;

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
// Retro_Metro: <malloc.h> left out (not on macOS; <stdlib.h> has malloc).
#include <limits.h>
#include <math.h>

#ifdef RETRO_GO
#include <rg_system.h>
#define LOG_PRINTF(level, x...) rg_system_log(RG_LOG_PRINTF, NULL, x)
#define crc32_le(a, b, c) rg_crc32(a, b, c)
#else
#define LOG_PRINTF(level, x...) printf(x)
#define IRAM_ATTR
// Retro_Metro: the game database (loadrom.c) is looked up by CRC; upstream
// stubbed this to 0 outside retro-go, which skipped it.
uint32_t rm_crc32(uint32_t crc, const void *buf, size_t n);
#define crc32_le(a, b, c) rm_crc32(a, b, c)
#endif

#define MESSAGE_ERROR(x, ...) LOG_PRINTF(1, "!! %s: " x, __func__, ## __VA_ARGS__)
#define MESSAGE_WARN(x, ...)  LOG_PRINTF(2, "** %s: " x, __func__, ## __VA_ARGS__)
#define MESSAGE_INFO(x, ...)  LOG_PRINTF(3, " * %s: " x, __func__, ## __VA_ARGS__)
#define MESSAGE_DEBUG(x, ...) LOG_PRINTF(4, ">> %s: " x, __func__, ## __VA_ARGS__)

// #include "config.h"
#include "z80.h"  // Retro_Metro: the adapter to superzazu's Z80 (z80.h, rm_sms_z80.c)
#include "memz80.h"
#include "loadrom.h"
#include "pio.h"
#include "render.h"
#include "sms.h"
#include "state.h"
#include "system.h"
#include "tms.h"
#include "vdp.h"
// Retro_Metro: flattened into one directory; the YM2413 (FM) emulators are
// left out (retro-go has them disabled).
#include "sn76489.h"
#include "fmintf.h"
#include "sound.h"

#endif /* _SHARED_H_ */
