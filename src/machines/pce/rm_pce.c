// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "arch/rm_psram.h"  // Retro_Metro
#include "machines/pce/rm_pce.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "machines/pce/core/pce-go.h"
#include "machines/pce/core/pce.h"
#include "machines/pce/core/psg.h"

#define AUDIO_MAX 4096           // stereo samples (pairs) a frame, with room
#define CHUNK_LINES 26           // mix audio every 26 lines: 10 times a frame, as retro-go does

static bool g_running;
static uint8_t *g_xbuf;          // the core draws 8-bit indexes here (16 bytes of scratch around each line)
static uint16_t *g_frame;        // RGB565 out
static uint16_t g_pal[256];
static rm_video_format_t g_fmt;
static uint32_t g_rate;
static double g_due;             // stereo samples owed, fractional
static int g_last_line;          // the scanline the last audio chunk ended at
static RM_PSRAM_ARRAY(int16_t, g_audio, AUDIO_MAX * 2, );  // Retro_Metro: in PSRAM (src/arch/rm_psram.h)
static uint32_t g_audio_n;       // pairs this frame
static char g_info[32];

// ---- What the core asks of its host --------------------------------------

uint8_t *osd_gfx_framebuffer(int width, int height) {
  (void)width;
  (void)height;
  return g_xbuf ? g_xbuf + 16 : NULL;
}

void osd_input_read(uint8_t joypads[8]) { (void)joypads; }  // set by rm_pce_set_pad()
void osd_vsync(void) {}

// Every scanline: mix this part of the frame's audio every CHUNK_LINES.
// The PSG guesses how long each sample-playback (DDA) value lasts from how
// often it's called, so a few calls a frame sound better than one.
static void line_hook(int line) {
  if ((line + 1) % CHUNK_LINES && line != 262) return;
  g_due += (double)g_rate / RM_PCE_FPS * (line - g_last_line) / 263.0;
  g_last_line = line;
  uint32_t n = (uint32_t)g_due;
  if (n > AUDIO_MAX - g_audio_n) n = AUDIO_MAX - g_audio_n;
  g_due -= n;
  if (n) psg_update(g_audio + g_audio_n * 2, n, 0xFF);
  g_audio_n += n;
}

// ---- Size and shape ---------------------------------------------------------

static void update_format(void) {
  int w = PCE.VDC.screen_width, h = PCE.VDC.screen_height;
  if (w < 64 || w > RM_PCE_MAX_W) w = w < 64 ? 256 : RM_PCE_MAX_W;
  if (h < 64 || h > RM_PCE_MAX_H) h = h < 64 ? 224 : RM_PCE_MAX_H;
  // 256x224 at 4:3 makes a 5.37 MHz pixel 7:6. Wider modes run a faster
  // dot clock: 7.16 MHz (up to ~352 wide) has 3/4 the pixel width, 10.7
  // MHz half.
  int den = w <= 288 ? 6 : w <= 400 ? 8 : 12;
  g_fmt.w = (uint16_t)w;
  g_fmt.h = (uint16_t)h;
  g_fmt.dar_num = (uint16_t)(w * 7);
  g_fmt.dar_den = (uint16_t)(h * den);
  g_fmt.crop_top = g_fmt.crop_bottom = g_fmt.crop_left = g_fmt.crop_right = 0;
}

// ---- API ---------------------------------------------------------------------

bool rm_pce_start(uint8_t *rom, size_t size, uint32_t rate, const char *save_path, char *err, size_t cap) {
  (void)save_path;
  if (g_running) rm_pce_stop();
  if (size < 0x2000 || size > 0x1000000) return snprintf(err, cap, "not a PC Engine HuCard ROM"), false;
  if (!g_xbuf) g_xbuf = (uint8_t *)calloc(1, XBUF_WIDTH * XBUF_HEIGHT + 32);
  if (!g_frame) g_frame = (uint16_t *)calloc(RM_PCE_MAX_W * RM_PCE_MAX_H, sizeof(uint16_t));
  uint8_t *copy = (uint8_t *)malloc(size);  // LoadCard() takes ownership and may rewrite it
  if (!g_xbuf || !g_frame || !copy) {
    free(copy);
    return snprintf(err, cap, "out of memory"), false;
  }
  memcpy(copy, rom, size);
  if (InitPCE((int)rate, true) != 0) {
    free(copy);
    ShutdownPCE();
    return snprintf(err, cap, "couldn't start the PC Engine core"), false;
  }
  if (LoadCard(copy, size) != 0) {  // frees `copy` itself on ShutdownPCE()
    ShutdownPCE();
    return snprintf(err, cap, "not a PC Engine HuCard ROM"), false;
  }
  uint16_t *pal = (uint16_t *)PalettePCE(16);
  if (pal) {
    memcpy(g_pal, pal, sizeof(g_pal));
    free(pal);
  }
  pce_line_hook = line_hook;
  memset(g_frame, 0, RM_PCE_MAX_W * RM_PCE_MAX_H * sizeof(uint16_t));
  // The core's indexed picture too: lines it hasn't drawn yet showed the
  // last game's (game_host --restart-test).
  memset(g_xbuf, 0, XBUF_WIDTH * XBUF_HEIGHT + 32);
  g_rate = rate;
  g_due = 0;
  g_audio_n = 0;
  PCE.VDC.screen_width = 256;
  PCE.VDC.screen_height = 224;
  update_format();
  g_running = true;
  return true;
}

void rm_pce_stop(void) {
  if (!g_running) return;
  pce_line_hook = NULL;
  ShutdownPCE();  // frees the ROM copy too
  g_running = false;
}

bool rm_pce_running(void) { return g_running; }

void rm_pce_set_pad(uint8_t bits) { PCE.Joypad.regs[0] = bits; }

void rm_pce_run_frame(void) {
  if (!g_running) return;
  g_audio_n = 0;
  g_last_line = -1;
  pce_run();
  update_format();
  for (int y = 0; y < g_fmt.h; y++) {
    const uint8_t *in = g_xbuf + 16 + y * XBUF_WIDTH;
    uint16_t *out = g_frame + y * g_fmt.w;
    for (int x = 0; x < g_fmt.w; x++) out[x] = g_pal[in[x]];
  }
}

const uint16_t *rm_pce_frame(void) { return g_frame; }
const rm_video_format_t *rm_pce_frame_format(void) { return &g_fmt; }

// This frame's stereo pairs, mixed to mono (the line hook already made
// exactly the frame's share, 534.89 at 32 kHz, on average).
uint32_t rm_pce_audio(int16_t *out, uint32_t cap) {
  uint32_t n = g_audio_n < cap ? g_audio_n : cap;
  for (uint32_t i = 0; i < n; i++) {
    int32_t m = ((int32_t)g_audio[i * 2] + g_audio[i * 2 + 1]) / 2;
    out[i] = (int16_t)(m > 32767 ? 32767 : m < -32768 ? -32768 : m);
  }
  g_audio_n = 0;
  return n;
}

bool rm_pce_has_battery(void) { return false; }
bool rm_pce_save(void) { return false; }

static void mkdirs_for(const char *file) {
  char p[512];
  snprintf(p, sizeof(p), "%s", file);
  for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) {
    *s = 0;
    mkdir(p, 0755);
    *s = '/';
  }
}

bool rm_pce_state_save(const char *path) {
  if (!g_running || !path) return false;
  char tmp[520];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  mkdirs_for(path);
  if (SaveState(tmp) != 0) return remove(tmp), false;
  remove(path);  // FAT's rename won't overwrite
  return rename(tmp, path) == 0;
}

bool rm_pce_state_load(const char *path) {
  struct stat st;
  if (!g_running || !path || stat(path, &st) != 0) return false;
  return LoadState(path) == 0;
}

void rm_pce_reset(void) {
  if (g_running) ResetPCE(false);
}

const char *rm_pce_info(void) {
  snprintf(g_info, sizeof(g_info), "%ux%u", g_fmt.w, g_fmt.h);
  return g_info;
}
