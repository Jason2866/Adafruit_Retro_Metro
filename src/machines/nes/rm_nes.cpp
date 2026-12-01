// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "machines/nes/rm_nes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <string>
#include <vector>

namespace {

bool g_running;
std::string g_save_path;
std::vector<uint8_t> g_saved;   // cartridge RAM as last written
uint16_t *g_frame;              // 256x240 RGB565, PSRAM is fine (written once a frame)
const uint16_t *g_pal;
uint32_t g_samples;             // this frame's audio, rendered lazily

void mkdirs_for(const std::string &file) {
  for (size_t i = 1; (i = file.find('/', i)) != std::string::npos; i++) mkdir(file.substr(0, i).c_str(), 0755);
}

}  // namespace

bool rm_nes_start(uint8_t *rom, size_t size, uint32_t rate, const char *save_path, char *err, size_t cap) {
  if (g_running) rm_nes_stop();
  if (!g_frame) g_frame = (uint16_t *)malloc(NES_LCD_W * NES_LCD_H * sizeof(uint16_t));
  if (!g_frame) {
    snprintf(err, cap, "out of memory");
    return false;
  }
  switch (nes_core_init(rom, (uint32_t)size, rate)) {
    case NES_CORE_OK: break;
    case NES_CORE_BAD_ROM: snprintf(err, cap, "not an NES ROM nofrendo can read"); return false;
    case NES_CORE_UNSUPPORTED: snprintf(err, cap, "mapper %d isn't supported", nes_core_mapper_number()); return false;
    default: snprintf(err, cap, "out of memory"); return false;
  }
  rm_nes_set_palette(0);
  memset(g_frame, 0, NES_LCD_W * NES_LCD_H * sizeof(uint16_t));
  g_save_path = save_path ? save_path : "";
  g_saved.clear();
  if (nes_core_has_battery() && !g_save_path.empty()) {
    uint8_t *ram = nes_core_save_ram();
    uint32_t n = nes_core_save_size();
    if (FILE *f = fopen(g_save_path.c_str(), "rb")) {
      size_t got = fread(ram, 1, n, f);
      fclose(f);
      if (got != n) memset(ram + got, 0, n - got);  // short file: rest stays blank
    }
    g_saved.assign(ram, ram + n);
  }
  g_running = true;
  return true;
}

void rm_nes_stop(void) {
  if (!g_running) return;
  rm_nes_save();
  nes_core_shutdown();
  g_running = false;
}

bool rm_nes_running(void) { return g_running; }

void rm_nes_set_pad(uint8_t bits) { nes_core_set_pad(bits); }

void rm_nes_run_frame(void) {
  if (!g_running) return;
  nes_core_frame_begin();
  while (!nes_core_step_line()) {
  }
  nes_core_swap();
  // Palette indices -> RGB565, the 256 visible columns of each row.
  const uint8_t *base = nes_core_front_base();
  for (int y = 0; y < NES_LCD_H; y++) {
    const uint8_t *src = base + y * NES_ROW_PITCH + NES_ROW_OFFSET;
    uint16_t *dst = g_frame + y * NES_LCD_W;
    for (int x = 0; x < NES_LCD_W; x++) dst[x] = g_pal[src[x]];
  }
  g_samples = nes_core_audio_samples_per_frame();
}

const uint16_t *rm_nes_frame(void) { return g_frame; }

uint32_t rm_nes_audio(int16_t *out, uint32_t cap) {
  uint32_t n = g_samples < cap ? g_samples : cap;
  if (n) nes_core_audio_render(out, n);
  g_samples = 0;
  return n;
}

bool rm_nes_has_battery(void) { return g_running && nes_core_has_battery(); }

bool rm_nes_save(void) {
  if (!g_running || !nes_core_has_battery() || g_save_path.empty()) return false;
  const uint8_t *ram = nes_core_save_ram();
  uint32_t n = nes_core_save_size();
  if (g_saved.size() == n && !memcmp(g_saved.data(), ram, n)) return false;  // unchanged
  mkdirs_for(g_save_path);
  std::string tmp = g_save_path + ".tmp";
  FILE *f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(ram, 1, n, f) == n;
  ok = (fclose(f) == 0) && ok;
  if (ok) {
    remove(g_save_path.c_str());  // FAT's rename won't overwrite
    ok = rename(tmp.c_str(), g_save_path.c_str()) == 0;
  }
  if (ok) g_saved.assign(ram, ram + n);
  return ok;
}

const char *rm_nes_mapper(void) { return nes_core_mapper_name(); }

void rm_nes_set_palette(uint32_t n) {
  if (n >= nes_core_palette_count()) n = 0;
  g_pal = nes_core_palette565(n);
}

bool rm_nes_state_save(const char *path) {
  if (!g_running || !path) return false;
  mkdirs_for(path);
  std::string tmp = std::string(path) + ".tmp";
  if (nes_core_state_save(tmp.c_str()) != 0) return false;
  remove(path);  // FAT's rename won't overwrite
  return rename(tmp.c_str(), path) == 0;
}

bool rm_nes_state_load(const char *path) {
  if (!g_running || !path) return false;
  struct stat st;
  if (stat(path, &st) != 0) return false;
  return nes_core_state_load(path) == 0;
}

void rm_nes_reset(void) {
  if (g_running) nes_core_reset();
}
