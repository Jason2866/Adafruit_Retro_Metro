// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// LVGL configuration for the launcher host harness. Only the settings that
// differ from LVGL's defaults; lv_conf_internal.h fills in the rest.
// The board's lv_conf.h should keep the same colour depth and fonts so the
// prototype looks like the real thing.

#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565  // as on the board

// Plain malloc: the board's core puts big blocks in PSRAM.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_DEF_REFR_PERIOD 16

// Decoded cover art is cached so scrolling back is free.
#define LV_CACHE_DEF_SIZE (32 * 1024 * 1024)
#define LV_IMAGE_HEADER_CACHE_DEF_CNT 64

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

// Art comes from the card as PNG/JPEG through stdio ("A:/Volumes/<card>/roms/...").
#define LV_USE_FS_STDIO 1
#define LV_FS_STDIO_LETTER 'A'
#define LV_FS_STDIO_PATH ""
#define LV_FS_STDIO_CACHE_SIZE 0
#define LV_USE_LODEPNG 1
// Theme backgrounds are baseline JPEG. On the computer: libjpeg-turbo (LVGL's
// tile-by-tile TJPGD path fails on them); the board will use the P4's JPEG engine.
#define LV_USE_LIBJPEG_TURBO 1

#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_40 1
#define LV_FONT_MONTSERRAT_48 1

/* TinyTTF: the launcher's text fonts render Montserrat from an embedded TTF
 * (src/launcher/rm_fonts.cpp) for Latin-1 and Latin Extended names. */
#define LV_USE_TINY_TTF 1
#define LV_TINY_TTF_FILE_SUPPORT 0
#define LV_FONT_DEFAULT &lv_font_montserrat_20

// Interactive window.
#define LV_USE_SDL 1
#define LV_SDL_INCLUDE_PATH <SDL2/SDL.h>
#define LV_SDL_RENDER_MODE LV_DISPLAY_RENDER_MODE_DIRECT
#define LV_SDL_BUF_COUNT 1
#define LV_SDL_DIRECT_EXIT 1

#endif  // LV_CONF_H
