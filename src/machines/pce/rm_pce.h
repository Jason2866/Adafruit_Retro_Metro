// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// PC Engine / TurboGrafx-16 (HuCards) in Retro_Metro: a ROM in memory in,
// whole frames out. The same shape as rm_sms (src/machines/sms/rm_sms.h).
//
// Wraps PCE-GO (core/VENDORED.md). Each rm_pce_run_frame() runs one frame
// (263 lines, 59.83 Hz) and leaves an RGB565 picture whose size the game
// picks: 256 wide for most, 320/336/352 for some, 224-242 tall
// (rm_pce_frame_format() gives the size and the shape to show it at), and
// that frame's mono audio.
//
// HuCards have no battery saves; save states as the other cores.
// Board-agnostic; runs in extras/tools/game_host and the launcher preview.

#ifndef RM_PCE_RM_PCE_H
#define RM_PCE_RM_PCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "video/rm_video_scale.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RM_PCE_MAX_W 352
#define RM_PCE_MAX_H 242
#define RM_PCE_FPS 59.826105  // 7159090 Hz / (455 x 263) cycles a frame

// Pad bits (PCE-GO's).
#define RM_PCE_I      0x01  // button I (right)
#define RM_PCE_II     0x02  // button II (left)
#define RM_PCE_SELECT 0x04
#define RM_PCE_RUN    0x08
#define RM_PCE_UP     0x10
#define RM_PCE_RIGHT  0x20
#define RM_PCE_DOWN   0x40
#define RM_PCE_LEFT   0x80

// `rom` is copied (the core takes ownership of its copy).
bool rm_pce_start(uint8_t *rom, size_t size, uint32_t sample_rate, const char *save_path, char *err, size_t err_cap);
void rm_pce_stop(void);
bool rm_pce_running(void);

void rm_pce_set_pad(uint8_t bits);
void rm_pce_run_frame(void);
const uint16_t *rm_pce_frame(void);  // RGB565, rm_pce_frame_format()->w x h
// The picture's size and display aspect this frame: 256x224 shows at 4:3,
// and a wider mode (a faster dot clock, narrower pixels) or a taller one at
// the matching shape.
const rm_video_format_t *rm_pce_frame_format(void);
uint32_t rm_pce_audio(int16_t *out, uint32_t cap);

bool rm_pce_has_battery(void);  // false: HuCards don't have one
bool rm_pce_save(void);

bool rm_pce_state_save(const char *path);
bool rm_pce_state_load(const char *path);
void rm_pce_reset(void);

const char *rm_pce_info(void);  // "256x224"

#ifdef __cplusplus
}
#endif

#endif  // RM_PCE_RM_PCE_H
