// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Capacitive touch contract (GT911 over I2C).

#ifndef RM_HAL_TOUCH_H
#define RM_HAL_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Probes the touch controller on the shared I2C bus (call after hal_display_init()).
bool hal_touch_init(void);
const char *hal_touch_last_error(void);

// Reads up to `max_points` active touch points in NATIVE panel coordinates.
// Returns point count (0 if not touched, -1 on I2C error).
int hal_touch_read(uint16_t *xs, uint16_t *ys, int max_points);

#ifdef __cplusplus
}
#endif

#endif  // RM_HAL_TOUCH_H
