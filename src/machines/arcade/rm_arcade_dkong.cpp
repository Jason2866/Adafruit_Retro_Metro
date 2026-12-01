// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Donkey Kong (MAME "dkong") on src/machines/dkong: MAME ROT270; Z80 + MCS-48 sound CPU.

#include "machines/arcade/rm_arcade.h"

#include <stdlib.h>

#include "hal/arcade_video_geom.h"
#include "machines/dkong/dkong_input.h"
#include "machines/dkong/dkong_machine.h"

namespace {

dkong_system *g_sys;  // allocated while the game runs

bool load() {
  g_sys = (dkong_system *)calloc(1, sizeof(dkong_system));
  if (!g_sys) return false;
  dkong_init(g_sys);
  uint16_t err_color;
  if (!dkong_load_assets(g_sys, &err_color)) return false;
  g_sys->rotation = 3;  // tate, top of the picture on the canvas's left
  g_sys->mirror_x = false;
  av_geom_set_stretch(false);
  return true;
}

void unload() {
  free(g_sys);
  g_sys = nullptr;
}

void input(uint32_t b) {
  dkong_input_update(g_sys, b & RM_ARCADE_COIN, b & RM_ARCADE_START1, b & RM_ARCADE_START2, b & RM_BTN_UP, b & RM_BTN_DOWN, b & RM_BTN_LEFT, b & RM_BTN_RIGHT, b & RM_ARCADE_ACTION,
                   false, false);
}

void run_frame() { dkong_run_frame(g_sys); }

}  // namespace

extern "C" const rm_arcade_game_t RM_ARCADE_DKONG = {
  "dkong", nullptr, "Donkey Kong", 60.606061, DKONG_GAME_WIDTH, DKONG_GAME_HEIGHT,
  load, unload, input, run_frame,
};
