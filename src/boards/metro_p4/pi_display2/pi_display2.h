// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Raspberry Pi Touch Display 2 (5" and 7", 720x1280, ILI9881C, 2 DSI lanes).
//
// The display is more than a panel: it has its own microcontroller at I2C
// 0x45 (Linux: rpi-panel-v2-regulator.c) that owns the LCD reset line, the
// touch controller's power, and the backlight PWM. So the host never toggles
// a reset or backlight GPIO for this display -- it writes MCU registers:
//
//   REG_ID      0x01  low nibble: 0x01/0x04 = 7", 0x08/0x09 = 5", 0x0A = 10.1"
//   REG_POWERON 0x02  bit0 = LCD out of reset, bit1 = touch (CTP) powered
//   REG_PWM     0x03  bit7 = backlight on, bits4..0 = brightness 0..31
//
// Touch is a Goodix GT911 at 0x5D on the same bus.

#ifndef PI_DISPLAY2_H
#define PI_DISPLAY2_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_lcd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PD2_MCU_ADDR   0x45
#define PD2_TOUCH_ADDR 0x5D

typedef enum {
  PD2_NONE = 0,
  PD2_5INCH,
  PD2_7INCH,
  PD2_UNSUPPORTED,  // answered, but a size we have no timings for (10.1")
} pd2_model_t;

typedef struct {
  uint16_t h_active, h_front, h_sync, h_back;
  uint16_t v_active, v_front, v_sync, v_back;
  float pixel_clock_mhz;  // the kernel's nominal clock
} pd2_timing_t;

// Wire must already be begun on the shared I2C bus.
// Reads REG_ID. raw_id (optional) receives the byte as read.
pd2_model_t pd2_detect(uint8_t *raw_id);
const char *pd2_model_name(pd2_model_t model);
const pd2_timing_t *pd2_timing(pd2_model_t model);

// Drop LCD reset and touch power (MCU REG_POWERON = 0), as Linux does at probe.
bool pd2_power_off(void);

// Full panel bring-up over the DBI (command) channel: reset pulse through
// the MCU, the ILI9881C register tables, then sleep-out and display-on.
// Must run BEFORE the DPI (video) panel is started.
bool pd2_panel_init(pd2_model_t model, esp_lcd_panel_io_handle_t io);

// 0..31; 0 turns the backlight off.
bool pd2_set_backlight(uint8_t level);

// GT911 touch. pd2_panel_init() powers it; call pd2_touch_begin() after.
bool pd2_touch_begin(void);
// Up to max_points points in NATIVE panel coordinates (x 0..719, y 0..1279).
// Returns the number of points (0 = none, -1 = read error).
int pd2_touch_read(uint16_t *xs, uint16_t *ys, int max_points);

#ifdef __cplusplus
}
#endif

#endif  // PI_DISPLAY2_H
