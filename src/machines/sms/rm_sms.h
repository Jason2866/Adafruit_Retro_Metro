// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Sega Master System and Game Gear in Retro_Metro: a ROM in memory in,
// whole frames out. The same shape as rm_gb (src/machines/gb/rm_gb.h).
//
// Wraps SMS Plus (core/VENDORED.md) with superzazu's Z80. Each
// rm_sms_run_frame() runs one NTSC frame (262 lines, 59.92 Hz) and leaves
// an RGB565 picture (rm_sms_frame: 256x192 on the Master System, the Game
// Gear's 160x144 window) and that frame's mono audio (rm_sms_audio). The
// caller scales the picture with src/video/rm_video_scale.
//
// Every game runs at NTSC timing (60 Hz), European-only ones included.
// Master System FM sound (the Japanese FM unit) isn't emulated.
//
// Battery saves: cartridge RAM is read from `save_path` at start and written
// back by rm_sms_save() when it changed (only games that use it get a file).
// Save states, as rm_gb.
//
// Board-agnostic; runs in extras/tools/game_host and the launcher preview.

#ifndef RM_SMS_RM_SMS_H
#define RM_SMS_RM_SMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RM_SMS_W 256
#define RM_SMS_H 192
#define RM_GG_W 160
#define RM_GG_H 144
#define RM_SMS_FPS 59.922743  // 3579545 Hz / (228 x 262) cycles a frame

// Pad bits.
#define RM_SMS_UP     0x01
#define RM_SMS_DOWN   0x02
#define RM_SMS_LEFT   0x04
#define RM_SMS_RIGHT  0x08
#define RM_SMS_1      0x10  // button 1 (left)
#define RM_SMS_2      0x20  // button 2 (right)
#define RM_SMS_START  0x40  // Game Gear START; on the Master System, the console's PAUSE button

// `game_gear`: run as a Game Gear (else a Master System). `rom` must stay
// valid until rm_sms_stop().
bool rm_sms_start(uint8_t *rom, size_t size, bool game_gear, uint32_t sample_rate, const char *save_path, char *err,
                  size_t err_cap);
void rm_sms_stop(void);  // saves, then frees what start allocated
bool rm_sms_running(void);

void rm_sms_set_pad(uint8_t bits);
void rm_sms_run_frame(void);
const uint16_t *rm_sms_frame(void);  // RGB565: RM_SMS_W x RM_SMS_H, or RM_GG_W x RM_GG_H on a Game Gear
uint32_t rm_sms_audio(int16_t *out, uint32_t cap);  // that frame's share at the sample rate

bool rm_sms_has_battery(void);  // the game has used cartridge RAM
bool rm_sms_save(void);

bool rm_sms_state_save(const char *path);
bool rm_sms_state_load(const char *path);
void rm_sms_reset(void);

const char *rm_sms_info(void);  // "mapper Sega"; "Master System mode, ..." for an SMS game on a Game Gear

#ifdef __cplusplus
}
#endif

#endif  // RM_SMS_RM_SMS_H
