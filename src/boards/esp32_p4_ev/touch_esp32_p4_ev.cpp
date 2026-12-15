// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "boards/board_config.h"
#ifdef RM_BOARD_ESP32_P4_EV

// hal_touch_* for the Espressif ESP32-P4-Function-EV-Board:
// Goodix GT911 capacitive touch controller on the shared I2C bus (GPIO 7/8),
// probed at 0x5D and 0x14.

#include "hal/rm_hal_touch.h"
#include "boards/rm_i2c.h"

#include <cstring>
#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define GT911_REG_PRODUCT_ID 0x8140
#define GT911_REG_STATUS     0x814E
#define GT911_REG_POINTS     0x814F

namespace {

i2c_master_dev_handle_t s_dev = nullptr;
uint8_t s_addr = 0;
char s_err[64] = "not initialised";
// The launcher task's stack is in PSRAM. Keep every buffer passed to the
// I2C driver in internal DRAM (the RX buffer is also required there when
// CONFIG_I2C_ISR_IRAM_SAFE is enabled).
static DRAM_ATTR uint8_t s_tx[3];
static DRAM_ATTR uint8_t s_rx[16];

bool gt_read(i2c_master_dev_handle_t dev, uint16_t reg, uint8_t *buf, size_t len) {
  if (len > sizeof(s_rx)) return false;
  s_tx[0] = (uint8_t)(reg >> 8);
  s_tx[1] = (uint8_t)reg;
  if (i2c_master_transmit_receive(dev, s_tx, 2, s_rx, len, 50) != ESP_OK) return false;
  std::memcpy(buf, s_rx, len);
  return true;
}

bool gt_write8(i2c_master_dev_handle_t dev, uint16_t reg, uint8_t val) {
  s_tx[0] = (uint8_t)(reg >> 8);
  s_tx[1] = (uint8_t)reg;
  s_tx[2] = val;
  return i2c_master_transmit(dev, s_tx, sizeof(s_tx), 20) == ESP_OK;
}

}  // namespace

bool hal_touch_init(void) {
  if (s_addr) return true;
  i2c_master_bus_handle_t bus = rm_i2c_bus(EV_P4_I2C_SDA, EV_P4_I2C_SCL);
  if (!bus) {
    snprintf(s_err, sizeof(s_err), "I2C bus init failed");
    return false;
  }

  static const uint8_t addrs[] = {0x5D, 0x14};
  for (int attempt = 0; attempt < 5; attempt++) {
    for (uint8_t addr : addrs) {
      i2c_device_config_t dev_cfg = {};
      dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
      dev_cfg.device_address = addr;
      dev_cfg.scl_speed_hz = 100000;
      i2c_master_dev_handle_t dev = nullptr;
      if (i2c_master_bus_add_device(bus, &dev_cfg, &dev) != ESP_OK) continue;

      uint8_t id[4] = {};
      if (gt_read(dev, GT911_REG_PRODUCT_ID, id, sizeof(id)) && id[0] == '9') {
        s_dev = dev;
        s_addr = addr;
        snprintf(s_err, sizeof(s_err), "ok: GT911 at 0x%02X", addr);
        return true;
      }
      i2c_master_bus_rm_device(dev);
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
  snprintf(s_err, sizeof(s_err), "GT911 did not answer at 0x5D or 0x14");
  return false;
}

const char *hal_touch_last_error(void) { return s_err; }

int hal_touch_read(uint16_t *xs, uint16_t *ys, int max_points) {
  if (!s_dev || !xs || !ys || max_points <= 0) return 0;
  uint8_t status = 0;
  if (!gt_read(s_dev, GT911_REG_STATUS, &status, 1)) return -1;
  if (!(status & 0x80)) return 0;
  int count = status & 0x0F;
  if (count > 5) count = 5;
  if (count > max_points) count = max_points;
  for (int i = 0; i < count; i++) {
    uint8_t p[8];
    if (!gt_read(s_dev, (uint16_t)(GT911_REG_POINTS + i * 8), p, sizeof(p))) return -1;
    xs[i] = (uint16_t)(p[1] | (p[2] << 8));
    ys[i] = (uint16_t)(p[3] | (p[4] << 8));
  }
  gt_write8(s_dev, GT911_REG_STATUS, 0);
  return count;
}

#endif  // RM_BOARD_ESP32_P4_EV
