// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_arcade.h. The ArcadeHAL on Retro_Metro, and the "arcade" machine.

#include "machines/arcade/rm_arcade.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <string>

#include "hal/arcade_hal_audio.h"
#include "hal/arcade_hal_input.h"
#include "hal/arcade_hal_storage.h"
#include "hal/arcade_hal_video.h"
#include "hal/arcade_video_geom.h"
#include "rom/rm_rom_loader.h"
#include "settings/rm_settings.h"

const rm_arcade_game_t *const RM_ARCADE_GAMES[] = {
  &RM_ARCADE_PACMAN, &RM_ARCADE_MSPACMAN, &RM_ARCADE_GALAGA, &RM_ARCADE_DKONG, &RM_ARCADE_BTIME, &RM_ARCADE_INVADERS,
};
const unsigned RM_ARCADE_GAME_COUNT = sizeof(RM_ARCADE_GAMES) / sizeof(RM_ARCADE_GAMES[0]);

const rm_arcade_game_t *rm_arcade_game(const char *set) {
  for (unsigned i = 0; i < RM_ARCADE_GAME_COUNT; i++)
    if (!strcasecmp(RM_ARCADE_GAMES[i]->set, set)) return RM_ARCADE_GAMES[i];
  return nullptr;
}

namespace {

const uint32_t CANVAS_W = 320, CANVAS_H = 240;
const uint32_t MACHINE_RATE = 22050;  // every machine's hal_audio_init() rate
const uint32_t MAX_FRAME_IN = 1024;   // machine samples a frame, at most

struct Run {
  const rm_arcade_game_t *game = nullptr;
  std::string dir, set;  // "/sdcard/roms/arcade", "pacman"
  char missing[64] = "";  // the first ROM file not found, for the error

  uint16_t *canvas = nullptr;  // CANVAS_W x CANVAS_H, on the heap (PSRAM on the board)
  uint32_t row = 0;
  uint16_t *frame = nullptr;  // short_px x long_px pixels, oriented per `rot`
  rm_video_format_t fmt{};
  int rot = 0;  // the "game.arcade_rotation" setting: ROT_*

  hal_audio_fill_cb fill = nullptr;
  uint32_t out_rate = 32000;
  double in_frac = 0;   // machine samples owed from earlier frames
  double phase = 0;     // resampler position past the last input sample
  int16_t prev = 0;     // last input sample
  // Heap (PSRAM on the board), allocated at start: internal RAM is scarce.
  int16_t *audio = nullptr;    // RM_MACHINE_AUDIO_MAX resampled samples
  int32_t *packed = nullptr;   // MAX_FRAME_IN from the machine
  int16_t *in = nullptr;       // MAX_FRAME_IN + 1: the previous last sample, then this frame's
  uint32_t audio_n = 0;
};
Run g;

// ---- Storage: zip members and sample files ----------------------------------

std::string zip_of(const char *set) { return g.dir + "/" + set + ".zip"; }

const char *leaf(const char *path) {
  const char *s = strrchr(path, '/');
  return s ? s + 1 : path;
}

}  // namespace

struct hal_file {
  uint8_t *data;
  uint32_t size, pos;
};

extern "C" {

bool arcade_storage_mount(void) { return true; }
void arcade_storage_unmount(void) {}

// A ROM file's bytes: from the game arena (rm_rom_loader.h), which is given
// back whole after the game, or malloc'd. free() on an arena address
// corrupted the heap (Burger Time crashed at start).
static void release_rom(uint8_t *p) {
  if (!rm_arena_owns(p)) free(p);
}

hal_file_t *arcade_storage_open(const char *path) {
  const char *name = leaf(path);
  hal_file_t *f = (hal_file_t *)calloc(1, sizeof(hal_file_t));
  if (!f) return nullptr;
  if (!strncmp(path, "/samples/", 9)) {
    std::string p = g.dir + "/samples/" + g.set + "/" + name;
    FILE *fp = fopen(p.c_str(), "rb");
    long n = -1;
    if (fp && fseek(fp, 0, SEEK_END) == 0) n = ftell(fp);
    if (n > 0 && (f->data = (uint8_t *)malloc((size_t)n)) && fseek(fp, 0, SEEK_SET) == 0 &&
        fread(f->data, 1, (size_t)n, fp) == (size_t)n) {
      f->size = (uint32_t)n;
    } else {
      release_rom(f->data);
      free(f);
      f = nullptr;
    }
    if (fp) fclose(fp);
    return f;
  }
  // A ROM: in the set's zip, else its parent's.
  rm_rom_t rom;
  rm_rom_status_t st = rm_rom_load_member(zip_of(g.set.c_str()).c_str(), name, 0, &rom);
  if (st != RM_ROM_OK && g.game->parent) st = rm_rom_load_member(zip_of(g.game->parent).c_str(), name, 0, &rom);
  if (st != RM_ROM_OK) {
    if (!g.missing[0]) snprintf(g.missing, sizeof(g.missing), "%s", name);
    free(f);
    return nullptr;
  }
  f->data = rom.data;  // ours now (rm_rom_free would free just this)
  f->size = (uint32_t)rom.size;
  return f;
}

uint32_t arcade_storage_read(hal_file_t *f, void *buf, uint32_t len) {
  if (!f) return 0;
  uint32_t n = f->size - f->pos < len ? f->size - f->pos : len;
  memcpy(buf, f->data + f->pos, n);
  f->pos += n;
  return n;
}

bool arcade_storage_seek(hal_file_t *f, uint32_t pos) {
  if (!f || pos > f->size) return false;
  f->pos = pos;
  return true;
}

uint32_t arcade_storage_size(hal_file_t *f) { return f ? f->size : 0; }

void arcade_storage_close(hal_file_t *f) {
  if (!f) return;
  release_rom(f->data);
  free(f);
}

// Space Invaders lists /rom and packs whatever it finds.
bool arcade_storage_list_dir(const char *dir, hal_storage_dirent_cb cb, void *ctx) {
  if (strcmp(dir, "/rom") && strcmp(dir, "/rom/")) return false;
  return rm_rom_list_zip(zip_of(g.set.c_str()).c_str(), cb, ctx) == RM_ROM_OK;
}

// Writing: no machine here writes to the card.
hal_file_t *arcade_storage_create(const char *) { return nullptr; }
uint32_t arcade_storage_write(hal_file_t *, const void *, uint32_t) { return 0; }
bool arcade_storage_remove(const char *) { return false; }
bool arcade_storage_rename(const char *, const char *) { return false; }

// ---- Video: the canvas, streamed a scanline at a time --------------------------

const uint32_t arcade_HAL_VIDEO_WIDTH = CANVAS_W;
const uint32_t arcade_HAL_VIDEO_HEIGHT = CANVAS_H;

bool arcade_video_init(void) { return true; }

// Before a game is loaded (a machine may draw an error frame), a scratch line.
uint16_t *arcade_video_acquire_scanline(void) {
  static uint16_t scratch[CANVAS_W];
  return g.canvas ? &g.canvas[g.row * CANVAS_W] : scratch;
}

void arcade_video_submit_scanline(uint16_t *) { g.row = (g.row + 1) % CANVAS_H; }

void arcade_video_run(void) {}
void arcade_video_probe_readback(void) {}
uint32_t arcade_video_take_blocked_us(void) { return 0; }
uint32_t arcade_video_take_starve_count(void) { return 0; }
uint32_t arcade_video_valid_level(void) { return 0; }
uint32_t arcade_video_take_min_valid_level(void) { return 0; }
uint32_t arcade_video_scanbuf_count(void) { return 1; }

// ---- Audio: the machine's fill callback, pulled a frame at a time ---------------

bool arcade_audio_init(uint32_t) { return true; }  // always MACHINE_RATE
void arcade_audio_set_fill_callback(hal_audio_fill_cb cb) { g.fill = cb; }
// The callback runs on the game thread, between frames: nothing to guard.
uint32_t arcade_audio_enter_critical(void) { return 0; }
void arcade_audio_exit_critical(uint32_t) {}

// ---- Input: the machines take their buttons through *_input_update ----------

const uint8_t arcade_HAL_INPUT_BUTTON_COUNT = 0;
void arcade_input_init(void) {}
bool arcade_input_read(uint8_t) { return false; }

}  // extern "C"

namespace {

// The "game.arcade_rotation" choices, in order: the picture turned clockwise
// by 0, 90 (tate, top on the right), 180, 270 (tate, top on the left) degrees.
enum { ROT_YOKO, ROT_TATE_RIGHT, ROT_YOKO_180, ROT_TATE_LEFT };

// The frame's size and shape for the rotation: yoko is the picture upright
// (short axis across, a 4:3 tube on its side: 3:4), tate is it on its side
// (long axis across, 4:3).
void set_format() {
  if (!g.game) return;
  uint16_t L = g.game->long_px, S = g.game->short_px;
  bool tate = g.rot == ROT_TATE_LEFT || g.rot == ROT_TATE_RIGHT;
  g.fmt = tate ? rm_video_format_t{L, S, 4, 3, 0, 0, 0, 0} : rm_video_format_t{S, L, 3, 4, 0, 0, 0, 0};
}

// The canvas's raster into g.frame. On the canvas it is tate, 1:1: column
// c is the picture's row c from the top, and canvas row r is the picture's
// column S-1-r from the left.
void draw_frame() {
  const av_map_t &m = av_tate;
  const uint32_t L = g.game->long_px, S = g.game->short_px;
  const uint16_t *raster = &g.canvas[m.y0 * CANVAS_W + m.x0];  // raster(c, r) = raster[r * CANVAS_W + c]
  uint16_t *f = g.frame;
  switch (g.rot) {
    case ROT_TATE_LEFT:  // the canvas as it is
      for (uint32_t y = 0; y < S; y++) memcpy(&f[y * L], &raster[y * CANVAS_W], L * sizeof(uint16_t));
      break;
    case ROT_TATE_RIGHT:  // turned 180
      for (uint32_t y = 0; y < S; y++) {
        const uint16_t *src = &raster[(S - 1 - y) * CANVAS_W];
        uint16_t *dst = &f[y * L];
        for (uint32_t x = 0; x < L; x++) dst[x] = src[L - 1 - x];
      }
      break;
    case ROT_YOKO_180:  // upright, then 180: row y is canvas column L-1-y, column x canvas row x
      for (uint32_t y = 0; y < L; y++) {
        const uint16_t *src = &raster[L - 1 - y];
        uint16_t *dst = &f[y * S];
        for (uint32_t x = 0; x < S; x++) dst[x] = src[x * CANVAS_W];
      }
      break;
    default:  // ROT_YOKO, upright: row y is canvas column y, column x canvas row S-1-x
      for (uint32_t y = 0; y < L; y++) {
        const uint16_t *src = &raster[y];
        uint16_t *dst = &f[y * S];
        for (uint32_t x = 0; x < S; x++) dst[x] = src[(S - 1 - x) * CANVAS_W];
      }
      break;
  }
}

// One frame's audio: MACHINE_RATE / fps samples from the machine, linearly
// resampled to out_rate into g.audio.
void pull_audio() {
  g.audio_n = 0;
  if (!g.fill) return;
  g.in_frac += MACHINE_RATE / g.game->fps;
  uint32_t n = (uint32_t)g.in_frac;
  if (n > MAX_FRAME_IN) n = MAX_FRAME_IN;
  g.in_frac -= n;
  if (!n) return;
  g.fill(g.packed, (int)n);
  // s[0] is the previous frame's last sample, s[1..n] this frame's.
  int16_t *s = g.in;
  s[0] = g.prev;
  for (uint32_t i = 0; i < n; i++) s[i + 1] = (int16_t)(g.packed[i] & 0xFFFF);
  const double step = (double)MACHINE_RATE / g.out_rate;
  double t = g.phase;
  while (t < n && g.audio_n < RM_MACHINE_AUDIO_MAX) {
    uint32_t i = (uint32_t)t;
    double fr = t - i;
    g.audio[g.audio_n++] = (int16_t)(s[i] + (s[i + 1] - s[i]) * fr);
    t += step;
  }
  g.phase = t - n;
  g.prev = s[n];
}

void stop() {
  if (g.game) g.game->unload();
  free(g.frame);
  free(g.canvas);
  free(g.audio);
  free(g.packed);
  free(g.in);
  g.frame = g.canvas = nullptr;
  g.audio = g.in = nullptr;
  g.packed = nullptr;
  g.audio_n = 0;
  g.game = nullptr;
  g.fill = nullptr;
}

bool start_file(const char *path, uint32_t sample_rate, const char *, char *err, size_t cap);

uint32_t g_buttons;
bool g_skip_video;  // rm_machine.h skip_video: the frame won't be shown

rm_machine_t g_machine = {
  "Arcade", 224, 288, 60.0,
  nullptr,  // start: start_file instead
  stop,
  [](uint32_t b) { g_buttons = b; },
  [] {
    if (!g.game) return;
    g.game->input(g_buttons);
    g.row = 0;
    g.game->run_frame();
    // Turning the canvas into the frame walks it column by column for an
    // upright game (cache-unfriendly in PSRAM); a frame that won't be shown
    // skips it. The machine still draws its own lines into the canvas.
    if (!g_skip_video) draw_frame();
    pull_audio();
  },
  [] { return (const uint16_t *)g.frame; },
  [](int16_t *out, uint32_t cap) {
    uint32_t n = g.audio && g.audio_n < cap ? g.audio_n : (g.audio ? cap : 0);
    if (n) memcpy(out, g.audio, n * sizeof(int16_t));
    g.audio_n = 0;
    return n;
  },
  [] { return false; },                    // has_battery
  [] { return true; },                     // save: nothing to save
  [](const char *) { return false; },      // state_save: not yet
  [](const char *) { return false; },      // state_load
  [] {                                     // reset: load the game afresh
    if (!g.game) return;
    const rm_arcade_game_t *game = g.game;
    game->unload();
    g.fill = nullptr;
    game->load();
  },
  [] { return g.game ? g.game->title : ""; },  // info
  [](const char *id) {                         // configure: the rotation setting
    g.rot = rm_settings_get_for("game.arcade_rotation", id);
    set_format();
  },
  [] { return (const rm_video_format_t *)&g.fmt; },
  start_file,
  [](bool skip) { g_skip_video = skip; },
};

bool start_file(const char *path, uint32_t sample_rate, const char *, char *err, size_t cap) {
  stop();
  std::string p(path);
  size_t slash = p.rfind('/');
  g.dir = slash == std::string::npos ? "." : p.substr(0, slash);
  std::string file = slash == std::string::npos ? p : p.substr(slash + 1);
  size_t dot = file.rfind('.');
  g.set = dot == std::string::npos ? file : file.substr(0, dot);
  const rm_arcade_game_t *game = rm_arcade_game(g.set.c_str());
  if (!game) return snprintf(err, cap, "Retro_Metro doesn't run the arcade set \"%s\"", g.set.c_str()), false;

  g.game = game;
  g.missing[0] = 0;
  g.out_rate = sample_rate;
  g.in_frac = g.phase = 0;
  g.prev = 0;
  g.audio_n = 0;
  g.row = 0;
  g.canvas = (uint16_t *)calloc(CANVAS_W * CANVAS_H, sizeof(uint16_t));
  g.audio = (int16_t *)calloc(RM_MACHINE_AUDIO_MAX, sizeof(int16_t));
  g.packed = (int32_t *)calloc(MAX_FRAME_IN, sizeof(int32_t));
  g.in = (int16_t *)calloc(MAX_FRAME_IN + 1, sizeof(int16_t));
  if (!g.canvas || !g.audio || !g.packed || !g.in) {
    stop();
    return snprintf(err, cap, "Out of memory"), false;
  }
  if (!game->load()) {
    if (g.missing[0]) snprintf(err, cap, "%s.zip is missing %s", g.set.c_str(), g.missing);
    else snprintf(err, cap, "Couldn't start %s", game->title);
    stop();
    return false;
  }
  // Tate with stretch off: the raster sits 1:1 on the canvas.
  if ((uint32_t)(av_tate.x1 - av_tate.x0) != game->long_px || (uint32_t)(av_tate.y1 - av_tate.y0) != game->short_px) {
    snprintf(err, cap, "%s: unexpected screen layout", game->title);
    stop();
    return false;
  }
  g.rot = rm_settings_get_for("game.arcade_rotation", "arcade");
  set_format();
  g.frame = (uint16_t *)calloc((size_t)game->short_px * game->long_px, sizeof(uint16_t));
  if (!g.frame) {
    stop();
    return snprintf(err, cap, "Out of memory"), false;
  }
  g_machine.fps = game->fps;  // read by the game loop after start
  g_machine.w = game->short_px;
  g_machine.h = game->long_px;
  return true;
}

}  // namespace

const rm_machine_t *rm_arcade_machine(void) { return &g_machine; }
