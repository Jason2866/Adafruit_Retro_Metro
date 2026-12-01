// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Pac-Man (MAME "pacman", Midway; parent "puckman") on src/machines/pacman.

#include "machines/arcade/rm_arcade.h"

#include <stdlib.h>

#include "hal/arcade_video_geom.h"
#include "machines/pacman/pacman_input.h"
#include "machines/pacman/pacman_machine.h"

namespace {

pacman_system *g_sys;  // ~20 KB, allocated while the game runs

bool load() {
  g_sys = (pacman_system *)calloc(1, sizeof(pacman_system));
  if (!g_sys) return false;
  pacman_init(g_sys);
  uint16_t err_color;
  if (!pacman_load_assets(g_sys, &err_color)) return false;
  g_sys->rotation = 1;  // MAME ROT90: tate, top of the picture on the canvas's left
  g_sys->mirror_x = false;
  av_geom_set_stretch(false);
  return true;
}

void unload() {
  free(g_sys);
  g_sys = nullptr;
}

void input(uint32_t b) {
  pacman_input_update(g_sys, b & RM_ARCADE_COIN, b & RM_ARCADE_START1, b & RM_ARCADE_START2, b & RM_BTN_UP,
                      b & RM_BTN_DOWN, b & RM_BTN_LEFT, b & RM_BTN_RIGHT, false, false);
}

void run_frame() { pacman_run_frame(g_sys); }

}  // namespace

extern "C" const rm_arcade_game_t RM_ARCADE_PACMAN = {
  "pacman", "puckman", "Pac-Man", 60.606061, PACMAN_GAME_WIDTH, PACMAN_GAME_HEIGHT,
  load, unload, input, run_frame,
};
