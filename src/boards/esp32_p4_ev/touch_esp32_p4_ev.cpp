// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "boards/board_config.h"
#ifdef RM_BOARD_ESP32_P4_EV

// hal_touch_* for the Espressif ESP32-P4-Function-EV-Board:
// Goodix GT911 capacitive touch controller on the shared I2C bus (GPIO 7/8),
// probed at 0x5D and 0x14.

#include "hal/rm_hal_touch.h"

#include <Arduino.h>
#include <Wire.h>
#include <stdio.h>

#define GT911_REG_PRODUCT_ID 0x8140
#define GT911_REG_STATUS     0x814E
#define GT911_REG_POINTS     0x814F

namespace {

uint8_t s_addr = 0;
char s_err[64] = "not initialised";

bool gt_read(uint8_t addr, uint16_t reg, uint8_t *buf, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)(reg & 0xFF));
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, (uint8_t)len) != len) return false;
  for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

bool gt_write8(uint8_t addr, uint16_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)(reg & 0xFF));
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

}  // namespace

bool hal_touch_init(void) {
  if (s_addr) return true;
  Wire.begin(EV_P4_I2C_SDA, EV_P4_I2C_SCL, 100000);
  // If the I2C bus or the GT911 wedges, a long/blocking transaction can trip
  // the interrupt WDT. Keep I2C transactions bounded.
  Wire.setTimeOut(20);
  static const uint8_t addrs[] = {0x5D, 0x14};
  for (uint8_t addr : addrs) {
    uint8_t id[4] = {};
    if (gt_read(addr, GT911_REG_PRODUCT_ID, id, sizeof(id)) && id[0] == '9') {
      s_addr = addr;
      snprintf(s_err, sizeof(s_err), "ok: GT911 at 0x%02X", addr);
      return true;
    }
  }
  snprintf(s_err, sizeof(s_err), "GT911 did not answer at 0x5D or 0x14");
  return false;
}

const char *hal_touch_last_error(void) { return s_err; }

int hal_touch_read(uint16_t *xs, uint16_t *ys, int max_points) {
  if (!s_addr || !xs || !ys || max_points <= 0) return 0;
  uint8_t status = 0;
  if (!gt_read(s_addr, GT911_REG_STATUS, &status, 1)) return -1;
  if (!(status & 0x80)) return 0;
  int count = status & 0x0F;
  if (count > 5) count = 5;
  if (count > max_points) count = max_points;
  for (int i = 0; i < count; i++) {
    uint8_t p[8];
    if (!gt_read(s_addr, (uint16_t)(GT911_REG_POINTS + i * 8), p, sizeof(p))) return -1;
    xs[i] = (uint16_t)(p[1] | (p[2] << 8));
    ys[i] = (uint16_t)(p[3] | (p[4] << 8));
  }
  gt_write8(s_addr, GT911_REG_STATUS, 0);
  return count;
}

#endif  // RM_BOARD_ESP32_P4_EV
