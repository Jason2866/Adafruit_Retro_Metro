// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// rm_game_runner with real threads, as the board will run it: a game thread
// ticking a real NES game on the real clock, this ("UI") thread handing it
// back and forth through the in-game menu, and an audio thread pulling the
// game's sound from the ring (the I2S task's part). Built with
// ThreadSanitizer: any unsynchronized access between them is reported.
//
//   game_runner_test [rom]   (default: Balloon Fight from the test card)
//
// Plays 1 s, then 25 times: hotkey -> the UI takes the game (paused, no
// frames), every fifth time saves a state from this thread, then resumes and
// sees frames again. Then quits from the menu. Saves go to a temp folder.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include "audio/rm_audio_ring.h"
#include "game/rm_game.h"
#include "game/rm_game_runner.h"
#include "settings/rm_settings.h"

static int g_pass, g_fail;
#define CHECK(c)                                  \
  do {                                            \
    if (c) g_pass++;                              \
    else {                                        \
      g_fail++;                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
    }                                             \
  } while (0)

static std::atomic<uint32_t> g_presents{0};
static std::atomic<bool> g_quit{false};

static uint32_t now_ms() {
  using namespace std::chrono;
  static const auto t0 = steady_clock::now();
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now() - t0).count();
}

static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

static const rm_game_platform_t P = {
  [](void *) { return now_ms(); },
  [](const uint16_t *, const rm_video_format_t *, const rm_video_rect_t *, bool, void *) { g_presents++; },
  [](const int16_t *s, uint32_t n, void *) { rm_audio_ring_push(s, n); },
  [](void *) { rm_audio_ring_pause(); },
  [](void *) { rm_audio_ring_restart(); },
  nullptr,
};

// Waits up to `ms` for `cond`.
template <typename F>
static bool wait_for(F cond, int ms) {
  for (int t = 0; t < ms; t++) {
    if (cond()) return true;
    sleep_ms(1);
  }
  return cond();
}

int main(int argc, char **argv) {
  const char *rom = argc > 1 ? argv[1] : "/Volumes/RETMET1/roms/nes/Balloon Fight (USA).nes";
  std::string dir = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/rm_game_runner_test";
  std::string clean = "rm -rf '" + dir + "'";
  if (system(clean.c_str())) return 1;
  std::string stem = dir + "/saves/nes/Balloon Fight";
  rm_settings_reset();

  // Audio output first, then the game (DEVNOTES #39).
  rm_audio_ring_init(RM_AUDIO_RING_TARGET_DEFAULT);
  std::thread audio([] {
    int16_t buf[256];
    while (!g_quit) {
      rm_audio_ring_pull(buf, 256);
      sleep_ms(8);  // 256 samples at 32 kHz
    }
  });

  char err[128];
  if (!rm_game_start(&P, "nes", rom, stem.c_str(), "Balloon Fight", err, sizeof(err))) {
    printf("can't start %s: %s\n", rom, err);
    g_quit = true;
    audio.join();
    return 1;
  }
  CHECK(!rm_game_runner_playing());
  rm_game_runner_begin();
  CHECK(rm_game_runner_playing());
  std::thread game([] {
    while (!g_quit) sleep_ms(rm_game_runner_step() ? 1 : 5);
  });

  sleep_ms(1000);
  uint32_t p = g_presents;
  printf("1 s of play: %u frames presented\n", p);
  CHECK(p >= 50 && p <= 65);

  const int CYCLES = 25;
  int menus = 0, saves = 0, resumed = 0;
  for (int i = 0; i < CYCLES; i++) {
    rm_game_runner_set_input(RM_BTN_SELECT | RM_BTN_START);
    bool took = wait_for([] { return rm_game_runner_take_menu(); }, 1000);
    CHECK(took);
    if (!took) break;
    menus++;
    // Ours now: the game thread runs nothing.
    CHECK(!rm_game_runner_playing() && rm_game_paused());
    uint32_t before = g_presents;
    sleep_ms(50);
    CHECK(g_presents == before);
    if (i % 5 == 0) {
      char note[64];
      CHECK(rm_game_action("game.save", note, sizeof(note)) == RM_GAME_ACTION_DONE);
      saves++;
    }
    rm_game_runner_set_input(0);
    rm_game_runner_resume();
    bool ran = wait_for([&] { return g_presents > before + 3; }, 1000);
    CHECK(ran);
    resumed += ran;
    CHECK(rm_game_runner_playing());
  }
  printf("%d menus taken, %d states saved from the UI thread, %d resumes\n", menus, saves, resumed);

  // Quit from the menu, as the launcher does.
  rm_game_runner_set_input(RM_BTN_SELECT | RM_BTN_START);
  CHECK(wait_for([] { return rm_game_runner_take_menu(); }, 1000));
  rm_game_stop();
  rm_game_runner_end();
  CHECK(!rm_game_runner_playing() && !rm_game_active());
  uint32_t after = g_presents;
  sleep_ms(50);
  CHECK(g_presents == after);  // the game thread idles with no game

  g_quit = true;
  game.join();
  audio.join();
  rm_audio_ring_stats_t st;
  rm_audio_ring_take_stats(&st);
  printf("audio: %u samples produced, %u consumed\n", st.produced, st.consumed);
  CHECK(st.produced > 0 && st.consumed > 0);

  printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
