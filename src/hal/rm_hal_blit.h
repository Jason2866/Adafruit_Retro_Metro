// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Blit contract: pictures onto the display, turned to landscape, by
// hardware (the P4's PPA).
//
// Everything above this is landscape: the launcher draws 1280x720, the
// video scaler (src/video/rm_video_scale) fits a game's frame into a
// landscape rectangle. The panel is mounted portrait (the Pi Touch Display
// 2 is 720x1280 native), so every picture is rotated on its way to a
// framebuffer. Rectangles here are in LANDSCAPE screen coordinates
// (RM_SCREEN_W x RM_SCREEN_H); `dst` is a whole native framebuffer
// (hal_display_back_buffer()).
//
// The source must be in memory the DMA can read: caller-owned PSRAM or
// internal RAM. The blits write the source's cache back first; the
// destination is written by DMA only, so the CPU must not have dirty cache
// lines over it (don't draw into a framebuffer with the CPU and blit into it
// without hal_display_flush()).

#ifndef RM_HAL_BLIT_H
#define RM_HAL_BLIT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool hal_blit_init(void);
const char *hal_blit_last_error(void);

// The part (sx, sy, sw, sh) of an RGB565 picture `src_w` x `src_h` pixels
// (stride src_w) onto the landscape rectangle (dx, dy, dw, dh) of `dst`,
// scaled to fit (nearest neighbour, in steps of 1/16) and rotated to the
// panel. Blocks until done.
bool hal_blit_rgb565(const uint16_t *src, uint16_t src_w, uint16_t src_h, uint16_t sx, uint16_t sy, uint16_t sw,
                     uint16_t sh, uint16_t *dst, uint16_t dx, uint16_t dy, uint16_t dw, uint16_t dh);

// The landscape rectangle (x, y, w, h) of `dst` filled with one RGB565 color.
bool hal_blit_fill(uint16_t *dst, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);

#ifdef __cplusplus
}
#endif

#endif  // RM_HAL_BLIT_H
