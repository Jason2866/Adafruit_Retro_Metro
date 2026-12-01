// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: GPL-2.0-only

// Atari 2600 in Retro_Metro: a ROM in memory in, whole frames out. The same
// shape as the other machines.
//
// Wraps Stella's emulation core as packaged by libretro's stella2014
// (core/VENDORED.md). Each rm_a2600_run_frame() runs one frame and leaves an
// RGB565 picture 160 wide and as tall as the game draws (about 192-250
// lines; rm_a2600_frame_format()) and that frame's mono audio, from the
// TIA's 31,400 Hz resampled to the output rate. No battery saves (2600 carts
// have none); save states through Stella's serializer.

#ifndef RM_A2600_RM_A2600_H
#define RM_A2600_RM_A2600_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "video/rm_video_scale.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RM_A2600_FPS 59.922743  // NTSC: 3579545 Hz / (228 x 262)

// Pad bits.
#define RM_A2600_UP      0x01
#define RM_A2600_DOWN    0x02
#define RM_A2600_LEFT    0x04
#define RM_A2600_RIGHT   0x08
#define RM_A2600_FIRE    0x10
#define RM_A2600_RESET   0x20  // the console's GAME RESET switch
#define RM_A2600_SELECT  0x40  // GAME SELECT
#define RM_A2600_DIFF_L  0x80  // left difficulty to A (expert) while held
#define RM_A2600_DIFF_R  0x100 // right difficulty to A while held

bool rm_a2600_start(uint8_t *rom, size_t size, uint32_t sample_rate, const char *save_path, char *err, size_t err_cap);
void rm_a2600_stop(void);
void rm_a2600_set_pad(uint32_t bits);
void rm_a2600_run_frame(void);
const uint16_t *rm_a2600_frame(void);
const rm_video_format_t *rm_a2600_frame_format(void);
uint32_t rm_a2600_audio(int16_t *out, uint32_t cap);
bool rm_a2600_has_battery(void);
bool rm_a2600_save(void);
bool rm_a2600_state_save(const char *path);
bool rm_a2600_state_load(const char *path);
void rm_a2600_reset(void);
const char *rm_a2600_info(void);  // the cartridge type: "4K", "F8 (8K)", ...

#ifdef __cplusplus
}
#endif

#endif  // RM_A2600_RM_A2600_H
