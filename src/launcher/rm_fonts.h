// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The launcher's text fonts: Montserrat Medium at any size, with all of
// Latin-1 and Latin Extended-A (accented game names: Pokémon, Astérix,
// Łódź...) and typographic quotes, dashes and ™, rendered by LVGL's TinyTTF
// from the embedded TTF (fonts/rm_montserrat_medium_ttf.c). Each size falls
// back to LVGL's built-in Montserrat of that size, which carries the
// LV_SYMBOL_* icons the menus use.
//
// Without LV_USE_TINY_TTF in lv_conf.h it returns the built-in fonts
// (ASCII only), so nothing breaks; it just can't draw accents.
//
// Internal to the launcher (C++, LVGL builds only).

#ifndef RM_LAUNCHER_RM_FONTS_H
#define RM_LAUNCHER_RM_FONTS_H

#include "lvgl.h"

// Sizes the launcher uses: 14, 16, 20, 24, 28, 40, 48 (each has a built-in
// font to fall back to). Created on first use, kept for the program's life.
const lv_font_t *rm_font(int size);

#endif  // RM_LAUNCHER_RM_FONTS_H
