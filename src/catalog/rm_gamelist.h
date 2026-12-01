// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Streaming reader for EmulationStation gamelist.xml files, as written by
// RetroPie, ES-DE and Skyscraper:
//
//   <gameList>
//     <game>
//       <path>./Super Mario Bros. (USA).nes</path>
//       <name>Super Mario Bros.</name>
//       <desc>...</desc>
//       <image>./media/screenshots/Super Mario Bros. (USA).png</image>
//       ...
//     </game>
//     <folder> <path>./Shooters</path> <name>...</name> ... </folder>
//   </gameList>
//
// The file is read in 4 KB pieces and never loaded whole: Skyscraper
// gamelists run to megabytes. The parser is deliberately forgiving. It
// ignores attributes, unknown tags, comments, the XML declaration and
// DOCTYPE, decodes the five XML entities and numeric character references,
// and honours CDATA. A malformed file yields whatever entries were complete.
//
// Board-agnostic (stdio only); builds in the host harness.

#ifndef RM_GAMELIST_H
#define RM_GAMELIST_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RM_GAMELIST_PATH_MAX 512
#define RM_GAMELIST_DESC_MAX 2048  // longer descriptions are cut at a UTF-8 boundary

// One <game> or <folder>. Every field is a NUL-terminated string, trimmed of
// surrounding whitespace, "" when the tag was absent. Values are raw text:
// paths are as written (often "./..."), rating is "0.8", releasedate is
// "19850913T000000", favorite/hidden are "true"/"false".
typedef struct {
  bool is_folder;
  bool truncated;  // some field was longer than its buffer
  char path[RM_GAMELIST_PATH_MAX];
  char name[256];
  char desc[RM_GAMELIST_DESC_MAX];
  char image[RM_GAMELIST_PATH_MAX];
  char thumbnail[RM_GAMELIST_PATH_MAX];
  char marquee[RM_GAMELIST_PATH_MAX];
  char video[RM_GAMELIST_PATH_MAX];
  char developer[128];
  char publisher[128];
  char genre[128];
  char players[16];
  char releasedate[32];
  char rating[16];
  char favorite[8];
  char hidden[8];
} rm_gamelist_entry_t;

// Called once per complete <game>/<folder>. The entry is only valid during
// the call. Return false to stop parsing early.
typedef bool (*rm_gamelist_cb)(const rm_gamelist_entry_t *entry, void *ctx);

// Parses `file`. Returns the number of entries delivered, or -1 if the file
// could not be opened (a missing gamelist.xml is normal) or memory ran out.
int rm_gamelist_parse(const char *file, rm_gamelist_cb cb, void *ctx);

// "true"/"yes"/"1" (any case) -> true.
bool rm_gamelist_bool(const char *value);

#ifdef __cplusplus
}
#endif

#endif  // RM_GAMELIST_H
