// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The NES in Retro_Metro: a ROM in memory in, whole frames out.
//
// Wraps nes_core (the nofrendo wrapper shared with Adafruit_Arcade_Machines)
// for a board that has a full frame buffer: each rm_nes_run_frame() runs the
// 262 scanlines of one NTSC frame and leaves a 256x240 RGB565 picture
// (rm_nes_frame) and that frame's audio (rm_nes_audio). The caller scales
// the picture with src/video/rm_video_scale (rm_video_system_format("nes")
// knows the 8+8 overscan lines), plays the audio, and paces frames at
// RM_NES_FPS.
//
// Battery saves: rm_nes_start() reads `save_path` into cartridge RAM if the
// cart has a battery and the file exists; rm_nes_save() writes it back when
// it has changed (call it every few seconds and at exit).
//
// Board-agnostic; runs in extras/tools/nes_host and the launcher preview.

#ifndef RM_NES_H
#define RM_NES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "machines/nes/nes_core.h"  // NES_BTN_*, NES_LCD_W/H

#ifdef __cplusplus
extern "C" {
#endif

#define RM_NES_FPS 60.0988  // NTSC: 1789772.5 Hz CPU / (341 x 262 / 3) dots

// Starts a game. `rom` must stay valid (and writable) until rm_nes_stop().
// False with a message in `err` if the ROM isn't usable.
bool rm_nes_start(uint8_t *rom, size_t size, uint32_t sample_rate, const char *save_path, char *err,
                  size_t err_cap);
void rm_nes_stop(void);  // saves, then frees what start allocated
bool rm_nes_running(void);

void rm_nes_set_pad(uint8_t nes_buttons);  // NES_BTN_* bits, player 1

void rm_nes_run_frame(void);
const uint16_t *rm_nes_frame(void);        // NES_LCD_W x NES_LCD_H RGB565, the last frame
uint32_t rm_nes_audio(int16_t *out, uint32_t cap);  // that frame's mono samples, returns the count

bool rm_nes_has_battery(void);
bool rm_nes_save(void);                    // writes the save file if cartridge RAM changed

// Save states: the whole machine to/from a file (nofrendo's SNSS format).
// Load restores the picture on the next rm_nes_run_frame().
bool rm_nes_state_save(const char *path);
bool rm_nes_state_load(const char *path);
void rm_nes_reset(void);                   // the console's RESET button

const char *rm_nes_mapper(void);           // "MMC1", ...
void rm_nes_set_palette(uint32_t n);       // nes_core_palette_count() palettes

#ifdef __cplusplus
}
#endif

#endif  // RM_NES_H
