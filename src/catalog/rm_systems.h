// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The systems Retro_Metro knows, keyed by RetroPie folder name
// (extras/SD_CARD_LAYOUT.md). Board-agnostic: no Arduino or IDF includes, so
// it builds unchanged in the host harness (extras/tools/catalog_host).

#ifndef RM_SYSTEMS_H
#define RM_SYSTEMS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  const char *id;          // RetroPie short name: "nes", "megadrive", "doom"
  const char *folder;      // where it lives under /roms: "nes", "ports/doom"
  const char *aliases;     // other frontends' folder names, space-separated
  const char *name;        // "Nintendo Entertainment System"
  const char *short_name;  // "NES"
  const char *exts;        // accepted file extensions, lowercase, space-separated
} rm_system_info_t;

extern const rm_system_info_t RM_SYSTEMS[];
extern const size_t RM_SYSTEM_COUNT;

// Look a system up by id (case-insensitive). NULL if unknown.
const rm_system_info_t *rm_system_by_id(const char *id);

// True if `filename`'s extension is one the system accepts (case-insensitive).
// Arcade: only the ROM sets Retro_Metro runs.
bool rm_system_accepts(const rm_system_info_t *sys, const char *filename);

// An arcade ROM set Retro_Metro runs, and what's known about it (fields as
// in a gamelist: release "19800101T000000", players "1-2").
typedef struct {
  const char *set, *title, *release, *developer, *publisher, *genre, *players, *desc;
} rm_arcade_set_t;

// By file name ("pacman.zip"); NULL if Retro_Metro doesn't run that set.
const rm_arcade_set_t *rm_arcade_set(const char *filename);

// Its title ("pacman.zip" -> "Pac-Man"), NULL if Retro_Metro doesn't run that set.
const char *rm_arcade_title(const char *filename);

#ifdef __cplusplus
}
#endif

#endif  // RM_SYSTEMS_H
