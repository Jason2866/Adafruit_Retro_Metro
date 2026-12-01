// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "arch/rm_psram.h"  // Retro_Metro
#include "machines/gb/rm_gb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

// gnuboy's headers are C without extern "C" guards.
extern "C" {
#include "machines/gb/core/gnuboy.h"
#include "machines/gb/core/hw.h"
}

namespace {

bool g_init, g_running;
std::string g_save_path;
uint16_t *g_frame;               // gnuboy draws straight into this
int16_t *g_sound;                // gnuboy's sound buffer
RM_PSRAM_ARRAY(int16_t, g_audio, RM_GB_AUDIO_MAX, );  // Retro_Metro: in PSRAM (src/arch/rm_psram.h)
uint32_t g_audio_n;              // this frame's samples, collected from the callback
uint32_t g_rate;                 // output sample rate
double g_due;                    // samples owed to the output, fractional

void audio_cb(void *buffer, size_t length) {
  // Called at the end of a frame (or when the sound buffer fills mid-frame).
  size_t room = RM_GB_AUDIO_MAX - g_audio_n;
  size_t n = length < room ? length : room;
  memcpy(g_audio + g_audio_n, buffer, n * sizeof(int16_t));
  g_audio_n += (uint32_t)n;
}

void mkdirs_for(const std::string &file) {
  for (size_t i = 1; (i = file.find('/', i)) != std::string::npos; i++) mkdir(file.substr(0, i).c_str(), 0755);
}

bool replace(const std::string &tmp, const std::string &path) {
  remove(path.c_str());  // FAT's rename won't overwrite
  return rename(tmp.c_str(), path.c_str()) == 0;
}

// Battery RAM (and the clock) into a temp file, then over the save.
bool save_now() {
  mkdirs_for(g_save_path);
  std::string tmp = g_save_path + ".tmp";
  if (gnuboy_save_sram(tmp.c_str(), false) != 0) return false;  // false: the whole file
  return replace(tmp, g_save_path);
}

}  // namespace

bool rm_gb_start(uint8_t *rom, size_t size, uint32_t rate, const char *save_path, char *err, size_t cap) {
  if (g_running) rm_gb_stop();
  if (!g_frame) g_frame = (uint16_t *)calloc(RM_GB_W * RM_GB_H, sizeof(uint16_t));
  if (!g_sound) g_sound = (int16_t *)calloc(RM_GB_AUDIO_MAX, sizeof(int16_t));
  if (!g_frame || !g_sound) {
    snprintf(err, cap, "out of memory");
    return false;
  }
  if (!g_init) {  // once: gnuboy keeps its hardware state in globals
    if (gnuboy_init((int)rate, GB_AUDIO_MONO_S16, GB_PIXEL_565_LE, nullptr, audio_cb) < 0) {
      snprintf(err, cap, "couldn't start the Game Boy core");
      return false;
    }
    g_init = true;
  }
  gnuboy_set_framebuffer(g_frame);
  gnuboy_set_soundbuffer(g_sound, RM_GB_AUDIO_MAX);
  int r = gnuboy_load_rom(rom, size);
  if (r < 0) {
    snprintf(err, cap, r == -3 ? "out of memory" : "not a Game Boy ROM gnuboy can read");
    return false;
  }
  memset(g_frame, 0, RM_GB_W * RM_GB_H * sizeof(uint16_t));
  // Reset first: a hard reset fills cartridge RAM with 0xFF, so the battery
  // save goes in after it.
  gnuboy_reset(true);
  g_rate = rate;
  g_due = 0;
  g_audio_n = 0;
  g_save_path = save_path ? save_path : "";
  if (!g_save_path.empty()) gnuboy_load_sram(g_save_path.c_str());  // fine if absent
  g_running = true;
  return true;
}

void rm_gb_stop(void) {
  if (!g_running) return;
  // The MBC3 clock moves without touching cartridge RAM: write it at exit.
  if (!rm_gb_save() && cart.has_rtc && !g_save_path.empty()) save_now();
  gnuboy_free_rom();  // frees gnuboy's tables, not the caller's ROM
  g_running = false;
}

bool rm_gb_running(void) { return g_running; }
bool rm_gb_is_color(void) { return g_running && gnuboy_get_hwtype() == GB_HW_CGB; }

void rm_gb_set_pad(uint8_t bits) { gnuboy_set_pad(bits); }

void rm_gb_run_frame(void) {
  if (!g_running) return;
  g_audio_n = 0;
  gnuboy_run(true);
}

const uint16_t *rm_gb_frame(void) { return g_frame; }

// gnuboy's sample count drifts below the rate: it rounds the cycles per
// sample (66 at 32 kHz, so 31775 Hz), and makes fewer while a game has the
// sound chip or the LCD off. The audio output wants a steady stream, so each
// frame gets exactly its share (535.76 a frame at 32 kHz, on average): what
// the core made, stretched or squeezed to fit (a 1-3% change, inaudible), or
// silence if it made next to nothing.
uint32_t rm_gb_audio(int16_t *out, uint32_t cap) {
  g_due += g_rate / RM_GB_FPS;
  uint32_t want = (uint32_t)g_due;
  g_due -= want;
  if (want > cap) want = cap;
  uint32_t n = g_audio_n;
  g_audio_n = 0;
  if (n < want / 4) {
    memset(out, 0, want * sizeof(int16_t));
  } else if (n == want) {
    memcpy(out, g_audio, n * sizeof(int16_t));
  } else {
    // Linear resample of n samples onto want, 16.16 fixed point.
    uint32_t step = (uint32_t)(((uint64_t)(n - 1) << 16) / (want > 1 ? want - 1 : 1));
    for (uint32_t i = 0, pos = 0; i < want; i++, pos += step) {
      uint32_t k = pos >> 16, f = pos & 0xFFFF;
      int32_t a = g_audio[k], b = g_audio[k + 1 < n ? k + 1 : k];
      out[i] = (int16_t)(a + (((b - a) * (int32_t)f) >> 16));
    }
  }
  return want;
}

bool rm_gb_has_battery(void) { return g_running && cart.has_battery && cart.ramsize; }

bool rm_gb_save(void) {
  if (!rm_gb_has_battery() || g_save_path.empty() || !gnuboy_sram_dirty()) return false;
  return save_now();
}

bool rm_gb_state_save(const char *path) {
  if (!g_running || !path) return false;
  mkdirs_for(path);
  std::string tmp = std::string(path) + ".tmp";
  if (gnuboy_save_state(tmp.c_str()) != 0) return false;
  return replace(tmp, path);
}

bool rm_gb_state_load(const char *path) {
  struct stat st;
  if (!g_running || !path || stat(path, &st) != 0) return false;
  return gnuboy_load_state(path) == 0;
}

void rm_gb_reset(void) {
  if (g_running) gnuboy_reset(false);
}

// "game.gb_palette" choice -> gnuboy palette. GBC palettes are its boot
// ROM's table entries: brown 0x12, dark brown 0x19, red 0x10, orange 0x07,
// yellow 0x1A, green 0x05, dark green 0x1C, blue 0x18, dark blue 0x0D,
// pastel 0x17, inverted 0x13.
void rm_gb_set_palette(int choice) {
  static const uint8_t PAL[RM_GB_PALETTE_COUNT] = {
    GB_PALETTE_CGB, GB_PALETTE_DMG, GB_PALETTE_MGB1, 0x16, 0x12, 0x19, 0x10, 0x07, 0x1A, 0x05, 0x1C, 0x18, 0x0D, 0x17, 0x13,
  };
  if (choice < 0 || choice >= RM_GB_PALETTE_COUNT) choice = 0;
  gnuboy_set_palette((gb_palette_t)PAL[choice]);
}

const char *rm_gb_title(void) {
  // The header's title is up to 16 bytes; on Game Boy Color carts the last
  // ones are the color flag and a maker code. Keep the printable start.
  static char t[17];
  size_t n = 0;
  if (g_running)
    while (n < 16 && cart.name[n] >= 0x20 && cart.name[n] < 0x7f) t[n] = cart.name[n], n++;
  while (n && t[n - 1] == ' ') n--;
  t[n] = 0;
  return t;
}
