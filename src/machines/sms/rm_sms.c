// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// C, not C++: SMS Plus's headers define macros named bitmap, cart, input and
// option, so only C files that are part of the core's world include them.

#include "machines/sms/rm_sms.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "machines/sms/core/shared.h"

#define FRAME_PITCH 256
#define FRAME_LINES 240  // the VDP's tallest mode
#define SRAM_SIZE 0x8000

static bool g_running, g_gg;
static uint8_t *g_rom;          // the ROM padded to whole 16 KB pages, if it needed it
static uint8_t *g_index;        // the core draws 8-bit palette indexes here
static uint16_t *g_frame;       // RGB565 out
static uint16_t g_pal[256];
static char g_save[512];
static uint32_t g_saved_crc;    // cartridge RAM as last read or written
static uint32_t g_rate;
static double g_due;

static void mkdirs_for(const char *file) {
  char p[512];
  snprintf(p, sizeof(p), "%s", file);
  for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) {
    *s = 0;
    mkdir(p, 0755);
    *s = '/';
  }
}

static bool write_atomic(const char *path, const void *data, size_t n, bool (*fn)(FILE *)) {
  char tmp[520];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  mkdirs_for(path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return false;
  bool ok = fn ? fn(f) : fwrite(data, 1, n, f) == n;
  ok = (fclose(f) == 0) && ok;
  if (!ok) return remove(tmp), false;
  remove(path);  // FAT's rename won't overwrite
  return rename(tmp, path) == 0;
}

bool rm_sms_start(uint8_t *rom, size_t size, bool game_gear, uint32_t rate, const char *save_path, char *err,
                  size_t cap) {
  if (g_running) rm_sms_stop();
  // A 512-byte copier header (an odd number of 512-byte blocks) isn't ROM.
  if (size > 0x4000 && ((size / 512) & 1)) {
    rom += 512;
    size -= 512;
  }
  if (size < 1024 || size > 4 * 1024 * 1024) {
    snprintf(err, cap, "not a Master System or Game Gear ROM");
    return false;
  }
  // SMS Plus maps 16 KB pages: pad to whole pages (at least one).
  size_t padded = (size + 0x3FFF) & ~(size_t)0x3FFF;
  uint8_t *data = rom;
  if (padded != size) {
    g_rom = (uint8_t *)calloc(1, padded);
    if (!g_rom) return snprintf(err, cap, "out of memory"), false;
    memcpy(g_rom, rom, size);
    data = g_rom;
  }
  if (!g_index) g_index = (uint8_t *)calloc(FRAME_PITCH, FRAME_LINES);
  if (!g_frame) g_frame = (uint16_t *)calloc(RM_SMS_W * RM_SMS_H, sizeof(uint16_t));
  if (!g_index || !g_frame) return snprintf(err, cap, "out of memory"), false;

  system_reset_config();
  option.sndrate = (int)rate;
  option.overscan = 0;
  option.extra_gg = 0;
  option.console = game_gear ? 3 : 0;  // Game Gear, or as the game database says (Master System by default)
  if (!load_rom(data, (int)padded, (int)size)) {
    free(g_rom);
    g_rom = NULL;
    return snprintf(err, cap, "not a Master System or Game Gear ROM"), false;
  }
  sms.display = DISPLAY_NTSC;  // see rm_sms.h: one frame rate for every game
  g_gg = IS_GG && sms.console != CONSOLE_GGMS;

  bitmap.width = FRAME_PITCH;
  bitmap.height = FRAME_LINES;
  bitmap.pitch = FRAME_PITCH;
  bitmap.data = g_index;
  memset(g_index, 0, FRAME_PITCH * FRAME_LINES);
  memset(g_frame, 0, RM_SMS_W * RM_SMS_H * sizeof(uint16_t));
  memset(g_pal, 0, sizeof(g_pal));
  system_poweron();

  // Battery save: the core cleared cartridge RAM in load_rom().
  snprintf(g_save, sizeof(g_save), "%s", save_path ? save_path : "");
  if (g_save[0]) {
    FILE *f = fopen(g_save, "rb");
    if (f) {
      if (fread(cart.sram, 1, SRAM_SIZE, f) > 0) sms.save = 1;
      fclose(f);
    }
  }
  g_saved_crc = rm_crc32(0, cart.sram, SRAM_SIZE);
  g_rate = rate;
  g_due = 0;
  g_running = true;
  return true;
}

void rm_sms_stop(void) {
  if (!g_running) return;
  rm_sms_save();
  system_poweroff();
  system_shutdown();
  free(cart.sram);
  cart.sram = NULL;
  cart.rom = NULL;
  cart.loaded = 0;
  free(g_rom);
  g_rom = NULL;
  g_running = false;
}

bool rm_sms_running(void) { return g_running; }

void rm_sms_set_pad(uint8_t b) {
  input.pad[0] = b & 0x3F;  // directions and buttons 1, 2: the core's bits
  input.pad[1] = 0;
  input.system = 0;
  if (b & RM_SMS_START) input.system = g_gg ? INPUT_START : INPUT_PAUSE;
}

void rm_sms_run_frame(void) {
  if (!g_running) return;
  system_frame(0);
  // The core keeps colors byte-swapped (retro-go's displays take big-endian
  // RGB565); swap them back when the palette changed.
  if (render_copy_palette(g_pal))
    for (int i = 0; i < 256; i++) g_pal[i] = (uint16_t)(g_pal[i] << 8 | g_pal[i] >> 8);
  // The visible window, indexes to RGB565. Taller-than-192 modes (a few
  // Codemasters games) show their first 192 lines for now.
  int w = g_gg ? RM_GG_W : RM_SMS_W, h = g_gg ? RM_GG_H : RM_SMS_H;
  int vx = bitmap.viewport.x, vy = bitmap.viewport.y, vh = bitmap.viewport.h;
  for (int y = 0; y < h; y++) {
    uint16_t *out = g_frame + y * w;
    if (y >= vh) {
      memset(out, 0, (size_t)w * 2);
      continue;
    }
    const uint8_t *in = g_index + (vy + y) * FRAME_PITCH + vx;
    for (int x = 0; x < w; x++) out[x] = g_pal[in[x]];
  }
}

const uint16_t *rm_sms_frame(void) { return g_frame; }

// The core makes rate/60 + 1 samples a frame in two streams (left, right);
// the frame lasts 1/59.92 s. Mix to mono, x8: the PSG's four channels at
// full volume reach about 3,600, so this brings it to the other systems'
// level (Game Boy, NES peaks around 12,000) without clipping. Then give each
// frame exactly its share, as rm_gb_audio does.
uint32_t rm_sms_audio(int16_t *out, uint32_t cap) {
  g_due += g_rate / RM_SMS_FPS;
  uint32_t want = (uint32_t)g_due;
  g_due -= want;
  if (want > cap) want = cap;
  uint32_t n = (uint32_t)snd.sample_count;
  if (!g_running || !snd.enabled || n < 2) {
    memset(out, 0, want * sizeof(int16_t));
    return want;
  }
  const int16_t *l = snd.stream[0], *r = snd.stream[1];
  uint32_t step = (uint32_t)(((uint64_t)(n - 1) << 16) / (want > 1 ? want - 1 : 1));
  for (uint32_t i = 0, pos = 0; i < want; i++, pos += step) {
    uint32_t k = pos >> 16;
    int32_t m = ((int32_t)l[k] + r[k]) * 4;  // (l + r) / 2 x 8
    out[i] = (int16_t)(m > 32767 ? 32767 : m < -32768 ? -32768 : m);
  }
  return want;
}

bool rm_sms_has_battery(void) { return g_running && sms.save; }

bool rm_sms_save(void) {
  if (!g_running || !sms.save || !g_save[0]) return false;
  uint32_t crc = rm_crc32(0, cart.sram, SRAM_SIZE);
  if (crc == g_saved_crc) return false;
  if (!write_atomic(g_save, cart.sram, SRAM_SIZE, NULL)) return false;
  g_saved_crc = crc;
  return true;
}

// After the core's own state: the cycles the last instruction ran past the
// end of the frame, which SMS Plus's format leaves out. Without them a
// loaded game runs a few cycles off and drifts from where it was (Sonic:
// different from frame 133 after the load).
static const char TRAILER[4] = {'R', 'M', 'Z', '1'};

static bool save_state_to(FILE *f) {
  system_save_state(f);
  int32_t carry = z80_cycle_count;
  fwrite(TRAILER, 1, 4, f);
  fwrite(&carry, 4, 1, f);
  return !ferror(f);
}

bool rm_sms_state_save(const char *path) {
  if (!g_running || !path) return false;
  return write_atomic(path, NULL, 0, save_state_to);
}

bool rm_sms_state_load(const char *path) {
  if (!g_running || !path) return false;
  FILE *f = fopen(path, "rb");
  if (!f) return false;
  system_load_state(f);
  char tag[4];
  int32_t carry;
  if (fread(tag, 1, 4, f) == 4 && !memcmp(tag, TRAILER, 4) && fread(&carry, 4, 1, f) == 1) z80_cycle_count = carry;
  fclose(f);
  return true;
}

void rm_sms_reset(void) {
  if (g_running) system_reset();
}

const char *rm_sms_info(void) {
  static const char *const MAPPERS[] = {"none", "Sega", "Codemasters", "Korean", "Korean MSX"};
  static char s[64];
  int m = slot.mapper <= 4 ? slot.mapper : 1;
  snprintf(s, sizeof(s), "%smapper %s", !g_gg && IS_GG ? "Master System mode, " : "", MAPPERS[m]);
  return s;
}
