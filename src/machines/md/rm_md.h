// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: GPL-2.0-only

// Sega Genesis / Mega Drive in Retro_Metro, on the GwENESIS core
// (core/VENDORED.md): the same shape as the other machines.
//
// Each rm_md_run_frame() runs one NTSC frame (262 lines, 59.92 Hz) and
// leaves an RGB565 picture (320x224, or 256x224 in the H32 mode some games
// use; rm_md_frame_format()) and that frame's mono audio: the YM2612 and the
// SN76489 mixed, resampled from 53,267 Hz to the output rate.

#ifndef RM_MD_H
#define RM_MD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "video/rm_video_scale.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RM_MD_FPS 59.922743  // 53693175 Hz / (3420 x 262) master cycles a frame

// Pad bits (rm_md's own: the core takes button numbers).
#define RM_MD_UP    0x01
#define RM_MD_DOWN  0x02
#define RM_MD_LEFT  0x04
#define RM_MD_RIGHT 0x08
#define RM_MD_C     0x10
#define RM_MD_B     0x20
#define RM_MD_A     0x40
#define RM_MD_START 0x80

bool rm_md_start(uint8_t *rom, size_t size, uint32_t sample_rate, const char *save_path, char *err, size_t err_cap);
void rm_md_stop(void);
void rm_md_set_pad(uint8_t bits);
void rm_md_run_frame(void);
// True: the next rm_md_run_frame() emulates without drawing (rm_machine.h, skip_video).
void rm_md_skip_video(bool skip);
const uint16_t *rm_md_frame(void);
const rm_video_format_t *rm_md_frame_format(void);
uint32_t rm_md_audio(int16_t *out, uint32_t cap);
bool rm_md_has_battery(void);
bool rm_md_save(void);
bool rm_md_state_save(const char *path);
bool rm_md_state_load(const char *path);
void rm_md_reset(void);
const char *rm_md_info(void);

#ifdef __cplusplus
}
#endif

#endif  // RM_MD_H
