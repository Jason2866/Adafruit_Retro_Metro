// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Checks src/game/rm_game (the shared game loop) on a simulated clock, with
// a real core and ROM:
//   game_test [rom]   (default: Balloon Fight from the test card's /roms/nes)
// Pacing, catching up after a stall, both hotkeys, pause/resume, the
// buttons that close the menu not reaching the game, the menu's actions,
// the exit state and loading it on start. Saves go to a temp folder.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

#include "game/rm_game.h"
#include "settings/rm_settings.h"

static int g_pass, g_fail;
#define CHECK(c)                                                       \
  do {                                                                 \
    if (c) g_pass++;                                                   \
    else {                                                             \
      g_fail++;                                                        \
      printf("FAIL line %d: %s\n", __LINE__, #c);                      \
    }                                                                  \
  } while (0)

static uint32_t g_now = 1000;
static int g_presents, g_refits, g_flushes, g_resumes;
static uint64_t g_samples;

static const rm_game_platform_t P = {
  [](void *) { return g_now; },
  [](const uint16_t *f, const rm_video_format_t *fmt, const rm_video_rect_t *r, bool refit, void *) {
    (void)f;
    (void)fmt;
    (void)r;
    g_presents++;
    g_refits += refit;
  },
  [](const int16_t *s, uint32_t n, void *) {
    (void)s;
    g_samples += n;
  },
  [](void *) { g_flushes++; },
  [](void *) { g_resumes++; },
  nullptr,
};

static bool exists(const std::string &p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0;
}

// Ticks every `step` ms for `ms` ms with `held`; returns the last event.
static rm_game_event_t run(uint32_t ms, uint32_t held = 0, uint32_t step = 5) {
  rm_game_event_t e = RM_GAME_RUNNING;
  for (uint32_t t = 0; t < ms; t += step) {
    g_now += step;
    e = rm_game_tick(held);
    if (e == RM_GAME_MENU) break;
  }
  return e;
}

int main(int argc, char **argv) {
  const char *rom = argc > 1 ? argv[1] : "/Volumes/RETMET1/roms/nes/Balloon Fight (USA).nes";
  std::string dir = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/rm_game_test";
  std::string clean = "rm -rf '" + dir + "'";
  if (system(clean.c_str())) return 1;
  std::string stem = dir + "/saves/nes/Balloon Fight";
  rm_settings_reset();

  // ---- Start, pacing ----
  char err[128];
  CHECK(!rm_game_start(&P, "nosuch", rom, stem.c_str(), "x", err, sizeof(err)));
  CHECK(!rm_game_start(&P, "nes", "/no/such.nes", stem.c_str(), "x", err, sizeof(err)));
  if (!rm_game_start(&P, "nes", rom, stem.c_str(), "Balloon Fight", err, sizeof(err))) {
    printf("can't start %s: %s\n", rom, err);
    return 1;
  }
  CHECK(rm_game_active() && !rm_game_paused() && g_resumes == 1);
  CHECK(!strcmp(rm_game_title(), "Balloon Fight") && !strcmp(rm_game_system(), "nes"));
  run(10000);  // 10 s at 60.0988 Hz
  CHECK(rm_game_frames() >= 600 && rm_game_frames() <= 601);
  CHECK(g_refits == 1 && g_presents > 500);
  // About rate/fps samples a frame (NES: 532.5).
  CHECK(g_samples > 600 * 525 && g_samples < 601 * 540);

  // A stall (window dragged, slow SD...) skips ahead instead of racing: the
  // frame count jumps, but only one frame runs (measured by its audio).
  uint64_t f0 = rm_game_frames(), s0 = g_samples;
  g_now += 2000;
  rm_game_tick(0);
  CHECK(rm_game_frames() - f0 >= 118 && rm_game_frames() - f0 <= 122);
  CHECK(g_samples - s0 < 2 * 540);
  s0 = g_samples;
  run(1000);
  CHECK(g_samples - s0 >= 59 * 525 && g_samples - s0 <= 62 * 540);  // then on at the normal rate

  // ---- Hotkey: Select + Start ----
  CHECK(run(100, RM_BTN_SELECT) == RM_GAME_RUNNING);  // Select alone goes to the game
  CHECK(run(100, RM_BTN_SELECT | RM_BTN_START) == RM_GAME_MENU);
  int flushes = g_flushes;
  rm_game_pause();
  CHECK(rm_game_paused() && g_flushes == flushes + 1);
  f0 = rm_game_frames();
  CHECK(run(3000) == RM_GAME_IDLE);  // paused: no frames
  CHECK(rm_game_frames() == f0);
  int refits = g_refits;
  rm_game_resume();
  CHECK(!rm_game_paused() && g_refits == refits + 1);  // the picture shows again at once
  CHECK(g_resumes == 2);
  // Pacing restarts from the paused frame: one second later, ~60 frames, not 240.
  run(1000, 0);
  CHECK(rm_game_frames() - f0 >= 59 && rm_game_frames() - f0 <= 62);

  // The buttons still held when the menu closed don't reach the game, and
  // can't reopen the menu until released.
  rm_game_pause();
  rm_game_resume();
  CHECK(run(500, RM_BTN_SELECT | RM_BTN_START) == RM_GAME_RUNNING);
  run(50, 0);
  CHECK(run(100, RM_BTN_SELECT | RM_BTN_START) == RM_GAME_MENU);
  rm_game_pause();
  rm_game_resume();
  run(50, 0);

  // ---- Hotkey: Hold Select ----
  rm_settings_set("input.hotkey", 1);
  CHECK(run(100, RM_BTN_SELECT | RM_BTN_START) == RM_GAME_RUNNING);  // the combo no longer counts
  run(50, 0);
  CHECK(run(500, RM_BTN_SELECT) == RM_GAME_RUNNING);  // a tap reaches the game
  run(50, 0);
  CHECK(run(1000, RM_BTN_SELECT) == RM_GAME_MENU);    // held 0.8 s
  rm_game_pause();
  rm_settings_set("input.hotkey", 0);

  // ---- Menu actions ----
  char note[64];
  rm_game_slot_info(note, sizeof(note));
  CHECK(!strcmp(note, "Empty"));
  CHECK(rm_game_action("game.load", note, sizeof(note)) == RM_GAME_ACTION_DECLINED);  // nothing saved
  rm_settings_set("game.slot", 2);
  CHECK(rm_game_action("game.save", note, sizeof(note)) == RM_GAME_ACTION_DONE);
  CHECK(!strcmp(note, "Saved to slot 2"));
  CHECK(exists(stem + ".state2"));
  rm_game_slot_info(note, sizeof(note));
  CHECK(!strncmp(note, "Saved ", 6));
  CHECK(rm_game_action("game.load", note, sizeof(note)) == RM_GAME_ACTION_DONE);
  CHECK(!strcmp(note, "Loaded slot 2"));
  CHECK(rm_game_action("game.reset", note, sizeof(note)) == RM_GAME_ACTION_DONE);
  CHECK(rm_game_action("game.quit", note, sizeof(note)) == RM_GAME_ACTION_QUIT);
  CHECK(rm_game_action("view.sort", note, sizeof(note)) == RM_GAME_ACTION_UNKNOWN);
  rm_game_resume();

  // ---- Exit state, and loading it on start ----
  run(2000);
  rm_game_stop();
  CHECK(!rm_game_active() && exists(stem + ".auto"));  // "Save state on exit" is on by default
  CHECK(rm_game_tick(0) == RM_GAME_IDLE);
  rm_settings_set("game.autoload", 1);
  CHECK(rm_game_start(&P, "nes", rom, stem.c_str(), "Balloon Fight", err, sizeof(err)));
  rm_game_stop();
  rm_settings_set("game.autosave", 0);
  remove((stem + ".auto").c_str());
  CHECK(rm_game_start(&P, "nes", rom, stem.c_str(), "Balloon Fight", err, sizeof(err)));
  rm_game_stop();
  CHECK(!exists(stem + ".auto"));  // off: nothing written

  if (system(clean.c_str())) printf("(could not remove %s)\n", dir.c_str());
  printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
