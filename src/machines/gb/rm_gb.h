// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Game Boy and Game Boy Color in Retro_Metro: a ROM in memory in, whole
// frames out. The same shape as rm_nes (src/machines/nes/rm_nes.h).
//
// Wraps gnuboy (core/VENDORED.md). Each rm_gb_run_frame() runs one frame
// (59.73 Hz) and leaves a 160x144 RGB565 picture (rm_gb_frame) and that
// frame's mono audio (rm_gb_audio). Original Game Boy games are colorized
// the way a Game Boy Color shows them. The caller scales the picture with
// src/video/rm_video_scale (rm_video_system_format("gb"/"gbc")).
//
// Battery saves (and the MBC3 clock) and save states, as rm_nes.
// Board-agnostic; runs in extras/tools/gb_host and the launcher preview.

#ifndef RM_GB_RM_GB_H
#define RM_GB_RM_GB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RM_GB_W 160
#define RM_GB_H 144
#define RM_GB_FPS 59.7275       // 4194304 Hz / 70224 cycles a frame
#define RM_GB_AUDIO_MAX 2048    // samples a frame, with room (about 536 at 32 kHz)

// Pad bits (gnuboy's order).
#define RM_GB_RIGHT  0x01
#define RM_GB_LEFT   0x02
#define RM_GB_UP     0x04
#define RM_GB_DOWN   0x08
#define RM_GB_A      0x10
#define RM_GB_B      0x20
#define RM_GB_SELECT 0x40
#define RM_GB_START  0x80

bool rm_gb_start(uint8_t *rom, size_t size, uint32_t sample_rate, const char *save_path, char *err, size_t err_cap);
void rm_gb_stop(void);  // saves, then frees the cart
bool rm_gb_running(void);
bool rm_gb_is_color(void);  // running as a Game Boy Color (a GBC or dual-mode cart)

void rm_gb_set_pad(uint8_t bits);
void rm_gb_run_frame(void);
const uint16_t *rm_gb_frame(void);              // RM_GB_W x RM_GB_H RGB565
uint32_t rm_gb_audio(int16_t *out, uint32_t cap);  // that frame's samples

bool rm_gb_has_battery(void);
bool rm_gb_save(void);  // battery RAM (and clock), if it changed

bool rm_gb_state_save(const char *path);
bool rm_gb_state_load(const char *path);
void rm_gb_reset(void);

const char *rm_gb_title(void);  // the cart header's title

// Colors for original Game Boy games (Game Boy Color games have their own):
// the "game.gb_palette" setting's choices, in its order. 0 = what a real
// Game Boy Color picks. Takes effect on the next frame; kept across games.
#define RM_GB_PALETTE_COUNT 15
void rm_gb_set_palette(int choice);

#ifdef __cplusplus
}
#endif

#endif  // RM_GB_RM_GB_H
