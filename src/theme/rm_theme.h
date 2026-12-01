// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Launcher themes on the SD card, in Retro_Metro's board-ready form:
//
//   /themes/<name>/theme.xml               <retroMetroTheme>: name, credit, colors
//   /themes/<name>/<system>/logo.png       system logo (fits 380x130)
//   /themes/<name>/<system>/console.png    console photo (fits 420x260)
//   /themes/<name>/<system>/background.jpg 1280x720 baseline JPEG
//   /themes/<name>/<asset>.png|jpg         theme-wide fallback for any of those,
//                                          and brand.png (header logo)
//   /themes/<name>/panorama/layer<N>.png   optional parallax layers (see below)
//   /themes/<name>/mascot/<anim>_<n>.png   optional animated sprite
//   /themes/<name>/splash/frame_<n>.png    optional startup splash (or splash.png,
//                                          or base.png + patch_<n>.png)
//
// extras/tools/theme_convert.py makes these from an EmulationStation or
// Batocera theme (SVG rendered, art shrunk) on a computer. A raw ES theme
// copied to /themes is skipped, with a log line saying to convert it.
// Board-agnostic (POSIX dirent/stdio).

#ifndef RM_THEME_H
#define RM_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  char name[48];
  char dir[384];      // absolute path of the theme folder
  char credit[256];
  uint32_t base;        // 0xRRGGBB: selection and accent color
  uint32_t background;  // screen color behind the art
  uint32_t text;        // info text

  // Optional parallax panorama for the systems view:
  //   panorama/layer0.png (farthest) ... layer<N-1>.png (nearest), all the
  //   same size, drawn scaled by `panorama_scale` (nearest-neighbour, for
  //   pixel art) from the top-left. Layer i pans (i + 1) / N as fast as the
  //   nearest one: parallax.
  int panorama_layers;   // 0: none
  int panorama_scale;    // <panorama scale="3"/>, default 1
  // loop="true": the layers tile seamlessly; every move pans `step` px (near
  // layer) and the city wraps forever, however many systems there are.
  // Otherwise the panorama spans first..last system, at most `step` px per
  // move (so two systems don't fling across the whole city).
  bool panorama_loop;
  int panorama_step;     // default 300

  // Optional animated mascot (pixel-art sprite) on the systems view:
  //   mascot/<anim>_<n>.png for anim = idle, run, run_left, jump, frames
  //   numbered from 0. <mascot x="640" bottom="660" scale="3" fps="12"/>
  //   places the frame's bottom-center at (x, bottom) on screen.
  int mascot_frames_idle, mascot_frames_run, mascot_frames_run_left, mascot_frames_jump;
  int mascot_x, mascot_bottom, mascot_scale, mascot_fps;

  // Optional splash screen, shown while the board starts up:
  //   splash/frame_<n>.png (animated) or splash.png (still), centered,
  //   drawn at `splash_scale`. <splash fps="10" scale="1" min_ms="2500"/>
  int splash_frames;     // 0: none, -1: one still (splash.png), N: animation frames
  int splash_fps, splash_scale, splash_min_ms;
  // Or, cheaper on the board: splash/base.png drawn once, and each frame
  // only its changing rectangle, splash/patch_<n>.png, drawn over the base
  // at (patch_x, patch_y) <splash ... patch_x="323" patch_y="357"/>.
  // splash_frames then counts the patches.
  bool splash_patched;
  int splash_patch_x, splash_patch_y;

  // Interface sounds (rm_audio_ui.h): <sounds set="chip"/>, "retro" (the
  // built-in theme's) or "none" (the default).
  int ui_sounds;  // an rm_ui_sound_set_t, or -1: none
} rm_theme_t;

typedef void (*rm_theme_log_fn)(const char *line);

// Scans <root>/themes. Returns how many usable themes were found.
size_t rm_theme_scan(const char *root, rm_theme_log_fn log);
size_t rm_theme_count(void);
const rm_theme_t *rm_theme_at(size_t i);
const rm_theme_t *rm_theme_find(const char *name);  // case-insensitive; NULL if none

// Path of panorama layer `i`, or of mascot frame `n` of `anim` ("idle", ...).
void rm_theme_panorama_path(const rm_theme_t *theme, int i, char *out, size_t cap);
void rm_theme_splash_path(const rm_theme_t *theme, int n, char *out, size_t cap);  // frame or patch n
void rm_theme_splash_base_path(const rm_theme_t *theme, char *out, size_t cap);    // splash/base.png
void rm_theme_mascot_path(const rm_theme_t *theme, const char *anim, int n, char *out, size_t cap);

// {"Retro Metro" (the built-in look), each theme's name..., NULL}: the
// choices for the "ui.theme" setting. Valid until the next scan.
const char *const *rm_theme_choices(void);

// Path of a system's asset ("logo", "console", "background"): the first of
// <system>/<asset>.png|.jpg, then the theme-wide <asset>.png|.jpg (one
// console or background for every system). `system_id` NULL looks only at
// theme-wide files ("brand": a header logo that replaces the "RETRO METRO"
// text). False if the theme has none.
bool rm_theme_asset(const rm_theme_t *theme, const char *system_id, const char *asset, char *out,
                    size_t cap);

#ifdef __cplusplus
}
#endif

#endif  // RM_THEME_H
