// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Space Invaders (MAME "invaders") on src/machines/invaders: MAME ROT270; i8080, sound from the samples in samples/invaders/.

#include "machines/arcade/rm_arcade.h"

#include <stdlib.h>

#include "hal/arcade_video_geom.h"
#include "machines/invaders/invaders_input.h"
#include "machines/invaders/invaders_machine.h"

namespace {

arcade_system* g_sys;  // allocated while the game runs

bool load() {
	g_sys = (arcade_system*)calloc(1, sizeof(arcade_system));
	if (!g_sys) return false;
	invaders_init(g_sys);
	uint16_t err_color;
	if (!invaders_load_assets(g_sys, &err_color)) return false;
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
	invaders_input_update(g_sys, b & RM_ARCADE_COIN, b & RM_ARCADE_START1, b & RM_ARCADE_START2, b & RM_BTN_LEFT,
	                      b & RM_BTN_RIGHT, b & RM_ARCADE_ACTION, false, false);
}

void run_frame() {
	invaders_run_frame(g_sys);
}

}  // namespace

extern "C" const rm_arcade_game_t RM_ARCADE_INVADERS = {
	"invaders",           nullptr, "Space Invaders", 59.541985, INVADERS_GAME_WIDTH,
	INVADERS_GAME_HEIGHT, load,    unload,           input,     run_frame,
};
