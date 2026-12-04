// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "launcher/launcher.h"

// Built with the launcher only (see launcher.cpp).
#if defined(__has_include)
#if __has_include("lvgl.h")
#define RM_LAUNCHER_HAS_LVGL 1
#endif
#endif

#ifdef RM_LAUNCHER_HAS_LVGL

#include "launcher/rm_fonts.h"

extern "C" const unsigned char rm_montserrat_medium_ttf[];
extern "C" const unsigned int rm_montserrat_medium_ttf_len;
extern "C" const unsigned char rm_hearts_ttf[];  // fonts/rm_hearts_ttf.c: ♥ ♡
extern "C" const unsigned int rm_hearts_ttf_len;

namespace {

struct Size {
  int px;
  const lv_font_t *builtin;
  lv_font_t *ttf;
  lv_font_t *hearts;
};

Size g_sizes[] = {
  {14, &lv_font_montserrat_14, nullptr, nullptr}, {16, &lv_font_montserrat_16, nullptr, nullptr},
  {20, &lv_font_montserrat_20, nullptr, nullptr}, {24, &lv_font_montserrat_24, nullptr, nullptr},
  {28, &lv_font_montserrat_28, nullptr, nullptr}, {40, &lv_font_montserrat_40, nullptr, nullptr},
  {48, &lv_font_montserrat_48, nullptr, nullptr},
};

// Glyphs kept rendered per size: a screen of game names reuses a few dozen.
const size_t GLYPH_CACHE = 192;

}  // namespace

const lv_font_t *rm_font(int size) {
  Size *s = nullptr;
  for (Size &z : g_sizes)
    if (z.px == size) s = &z;
  if (!s) return &lv_font_montserrat_20;
#if LV_USE_TINY_TTF
  if (!s->ttf) {
    s->ttf = lv_tiny_ttf_create_data_ex(rm_montserrat_medium_ttf, rm_montserrat_medium_ttf_len, size,
                                        // TinyTTF's kerning cache uses an rb-tree too; we've seen load
                                        // access faults in tiny_ttf_kerning_cache_compare_cb on ESP32-P4.
                                        // Disable kerning to avoid that cache/path.
                                        LV_FONT_KERNING_NONE, GLYPH_CACHE);
    // Glyphs Montserrat lacks: the hearts (favorites), then the LV_SYMBOL_*
    // icons in the built-in font.
    s->hearts = lv_tiny_ttf_create_data_ex(rm_hearts_ttf, rm_hearts_ttf_len, size, LV_FONT_KERNING_NONE, 4);
    if (s->hearts) s->hearts->fallback = s->builtin;
    if (s->ttf) s->ttf->fallback = s->hearts ? s->hearts : s->builtin;
  }
  if (s->ttf) return s->ttf;
#endif
  return s->builtin;
}

#endif  // RM_LAUNCHER_HAS_LVGL
