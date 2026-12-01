// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Bezels: artwork around the game picture, in Batocera's "decorations"
// layout, from <card>/bezels/:
//
//   bezels/<set>/default.png + default.info             the set's fallback
//   bezels/<set>/systems/<system>.png + <system>.info   one system's
//   bezels/<set>/games/<system>/<rom>.png + .info        one game's
//
// Each is a full-screen PNG (1920x1080, usually) whose transparent window
// is where the game goes; the .info (JSON) gives the window as margins:
// {"width":1920,"height":1080,"top":14,"left":250,"bottom":16,"right":265}.
// System names are Batocera's: ours where they agree, "mame" for arcade,
// "lynx", "colecovision". Vertical arcade games shown upright use
// "mame-90" (0 degrees) or "mame-270" (180) when the set has them.
//
// This picks the picture and the window; the launcher converts the picture
// for the screen (launcher_bezel_load()). Board-agnostic: stdio only.

#ifndef RM_BEZEL_H
#define RM_BEZEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Lists the sets in <card>/bezels (each a folder). Returns how many.
size_t rm_bezel_scan(const char *card);
// The "game.bezel" setting's choices: "Off", then the sets, NULL-terminated.
// Valid until the next scan.
const char *const *rm_bezel_choices(void);

typedef struct {
  char png[512];               // the picture
  uint16_t x, y, w, h;         // its window, in RM_SCREEN_W x RM_SCREEN_H screen pixels
} rm_bezel_t;

// The bezel for a game: `set` (a choice other than "Off"), the Retro_Metro
// system id, the ROM's file name (for a per-game bezel; may be NULL), and
// for arcade the "game.arcade_rotation" choice (0, 90, 180, 270 degrees as
// 0..3). Most specific first: the game's, the system's, the set's default.
// A file that can't be opened (a broken link from a copied set) counts as
// missing. False: no bezel.
bool rm_bezel_find(const char *card, const char *set, const char *system_id, const char *rom_file, int arcade_rotation,
                   rm_bezel_t *out);

// rm_bezel_find() with the settings: the "game.bezel" set (one for every
// system) and, for arcade, "game.arcade_rotation".
bool rm_bezel_for_game(const char *card, const char *system_id, const char *rom_file, rm_bezel_t *out);

#ifdef __cplusplus
}
#endif

#endif  // RM_BEZEL_H
