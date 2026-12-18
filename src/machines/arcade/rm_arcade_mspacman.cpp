// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Ms. Pac-Man (MAME "mspacman") on src/machines/mspacman: MAME ROT90.

#include "machines/arcade/rm_arcade.h"

#include <stdlib.h>

#include "hal/arcade_video_geom.h"
#include "machines/mspacman/mspacman_input.h"
#include "machines/mspacman/mspacman_machine.h"

namespace {

mspacman_system* g_sys;  // allocated while the game runs
mspacman_rom_bank_t* g_banks;  // the two program ROM banks, caller-owned

bool load() {
	g_sys = (mspacman_system*)calloc(1, sizeof(mspacman_system));
	if (!g_sys) return false;
	g_banks = (mspacman_rom_bank_t*)calloc(2, sizeof(mspacman_rom_bank_t));
	if (!g_banks) return false;
	mspacman_init(g_sys, g_banks);
	uint16_t err_color;
	if (!mspacman_load_assets(g_sys, &err_color)) return false;
	g_sys->rotation = 1;  // tate, top of the picture on the canvas's left
	g_sys->mirror_x = false;
	av_geom_set_stretch(false);
	return true;
}

void unload() {
	free(g_sys);
	g_sys = nullptr;
	free(g_banks);
	g_banks = nullptr;
}

void input(uint32_t b) {
	mspacman_input_update(g_sys, b & RM_ARCADE_COIN, b & RM_ARCADE_START1, b & RM_ARCADE_START2, b & RM_BTN_UP,
	                      b & RM_BTN_DOWN, b & RM_BTN_LEFT, b & RM_BTN_RIGHT, false, false);
}

void run_frame() {
	mspacman_run_frame(g_sys);
}

}  // namespace

extern "C" const rm_arcade_game_t RM_ARCADE_MSPACMAN = {
	"mspacman",           nullptr, "Ms. Pac-Man", 60.606061, MSPACMAN_GAME_WIDTH,
	MSPACMAN_GAME_HEIGHT, load,    unload,        input,     run_frame,
};
