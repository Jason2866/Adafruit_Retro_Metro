// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// BurgerTime (MAME "btime") on src/machines/btime: MAME ROT270; two 6502s, two AY-3-8910s.

#include "machines/arcade/rm_arcade.h"

#include <stdlib.h>

#include "hal/arcade_video_geom.h"
#include "machines/btime/btime_input.h"
#include "machines/btime/btime_machine.h"

namespace {

btime_system *g_sys;  // allocated while the game runs

bool load() {
  g_sys = (btime_system *)calloc(1, sizeof(btime_system));
  if (!g_sys) return false;
  btime_init(g_sys);
  uint16_t err_color;
  if (!btime_load_assets(g_sys, &err_color)) return false;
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
  btime_input_update(g_sys, b & RM_ARCADE_COIN, b & RM_ARCADE_START1, b & RM_ARCADE_START2, b & RM_BTN_UP, b & RM_BTN_DOWN, b & RM_BTN_LEFT, b & RM_BTN_RIGHT, b & RM_ARCADE_ACTION,
                   false, false);
}

void run_frame() { btime_run_frame(g_sys); }

}  // namespace

extern "C" const rm_arcade_game_t RM_ARCADE_BTIME = {
  "btime", nullptr, "BurgerTime", 57.444853, BTIME_GAME_WIDTH, BTIME_GAME_HEIGHT,
  load, unload, input, run_frame,
};
