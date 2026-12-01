// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Galaga (MAME "galaga") on src/machines/galaga: MAME ROT90; three Z80s.

#include "machines/arcade/rm_arcade.h"

#include <stdlib.h>

#include "hal/arcade_video_geom.h"
#include "machines/galaga/galaga_input.h"
#include "machines/galaga/galaga_machine.h"

namespace {

galaga_system *g_sys;  // allocated while the game runs

bool load() {
  g_sys = (galaga_system *)calloc(1, sizeof(galaga_system));
  if (!g_sys) return false;
  galaga_init(g_sys);
  uint16_t err_color;
  if (!galaga_load_assets(g_sys, &err_color)) return false;
  g_sys->rotation = 1;  // tate, top of the picture on the canvas's left
  g_sys->mirror_x = false;
  av_geom_set_stretch(false);
  return true;
}

void unload() {
  free(g_sys);
  g_sys = nullptr;
}

void input(uint32_t b) {
  galaga_input_update(g_sys, b & RM_ARCADE_COIN, b & RM_ARCADE_START1, b & RM_ARCADE_START2, b & RM_BTN_LEFT, b & RM_BTN_RIGHT, b & RM_ARCADE_ACTION,
                   false, false);
}

void run_frame() { galaga_run_frame(g_sys); }

}  // namespace

extern "C" const rm_arcade_game_t RM_ARCADE_GALAGA = {
  "galaga", nullptr, "Galaga", 60.606061, GALAGA_GAME_WIDTH, GALAGA_GAME_HEIGHT,
  load, unload, input, run_frame,
};
