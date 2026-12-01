// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The "arcade" system: Adafruit_Arcade_Machines' games (src/machines/pacman,
// ...), vendored unchanged, run through Retro_Metro's machine interface.
//
// A game is a MAME ROM set in a zip on the card: /roms/arcade/pacman.zip.
// The zip's name picks the machine; its files are the machine's /rom and
// /prom files. Sample sets (Space Invaders' sounds) are WAVs in
// /roms/arcade/samples/<set>/.
//
// Those machines were written as whole programs for one board, talking to
// the ArcadeHAL (src/hal/arcade_hal_*.h, renamed arcade_*). rm_arcade.cpp
// implements that HAL here:
//   storage  "/rom/<file>" and "/prom/<file>" are members of the set's zip
//            (or its MAME parent's); "/samples/<file>" is samples/<set>/<file>
//   video    the machine streams 240 scanlines of a 320x240 canvas a frame;
//            it is set to its sideways (tate) rotation with aspect stretch
//            off, so the raster lands 1:1, and is turned upright here into
//            the frame the game loop scales (Pac-Man: 224x288)
//   audio    the machine's fill callback, pulled once a frame at 22050 Hz
//            and resampled to the game loop's 32 kHz
//   input    each game's own *_input_update(), called with the launcher's
//            buttons (Select = coin, Start = start, A = the action button)
//
// Each game is one rm_arcade_game_t, in its own file
// (rm_arcade_pacman.cpp, ...): Space Invaders and Lunar Rescue both name
// their state struct `arcade_system`, so no two games share a file.

#ifndef RM_ARCADE_H
#define RM_ARCADE_H

#include <stdbool.h>
#include <stdint.h>

#include "machines/rm_machine.h"

#ifdef __cplusplus
extern "C" {
#endif

// The buttons a game reads (the "arcade" controls table maps the controller).
#define RM_ARCADE_COIN   RM_BTN_SELECT
#define RM_ARCADE_START1 RM_BTN_START
#define RM_ARCADE_START2 RM_BTN_X
#define RM_ARCADE_ACTION RM_BTN_A

typedef struct {
  const char *set;     // MAME set name, the zip's: "pacman"
  const char *parent;  // MAME parent set, searched for files the zip lacks; NULL if none
  const char *title;   // "Pac-Man"
  double fps;
  uint16_t long_px, short_px;  // the raster: *_GAME_WIDTH, *_GAME_HEIGHT
  // Allocates the machine's state, runs its init and load_assets (which
  // read the ROMs through the storage HAL and set up its audio), and turns
  // it to its tate rotation (top of the picture on the canvas's left, the
  // Arcade Machines house convention) with aspect stretch off. False if the
  // ROMs are missing.
  bool (*load)(void);
  void (*unload)(void);
  void (*input)(uint32_t rm_btn);
  void (*run_frame)(void);  // one frame; streams the canvas through the video HAL
} rm_arcade_game_t;

// Every arcade game Retro_Metro runs, and how many.
extern const rm_arcade_game_t *const RM_ARCADE_GAMES[];
extern const unsigned RM_ARCADE_GAME_COUNT;

// The game for a set name ("pacman"; case ignored), or NULL.
const rm_arcade_game_t *rm_arcade_game(const char *set);

const rm_machine_t *rm_arcade_machine(void);

// The games' own descriptors.
extern const rm_arcade_game_t RM_ARCADE_PACMAN, RM_ARCADE_MSPACMAN, RM_ARCADE_GALAGA, RM_ARCADE_DKONG,
    RM_ARCADE_BTIME, RM_ARCADE_INVADERS;

#ifdef __cplusplus
}
#endif

#endif  // RM_ARCADE_H
