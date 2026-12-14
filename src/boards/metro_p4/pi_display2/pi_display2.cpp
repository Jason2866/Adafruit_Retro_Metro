// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT
//
// Note: this file includes pi_display2_init_tables.h, which is GPL-2.0-only
// (register values taken from the Linux kernel driver). A binary that links
// this display driver is therefore covered by the GPL -- see README.md.

#include "boards/board_config.h"
#ifdef RM_BOARD_METRO_P4

#include "boards/metro_p4/pi_display2/pi_display2.h"
#include "boards/metro_p4/pi_display2/pi_display2_init_tables.h"
#include "boards/rm_i2c.h"

#include <string.h>

#include "esp_attr.h"
#include "esp_lcd_panel_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define REG_ID      0x01
#define REG_POWERON 0x02
#define REG_PWM     0x03

#define POWERON_LCD_RUN  0x01  // bit0: 1 = LCD reset released
#define POWERON_CTP_ON   0x02  // bit1: 1 = touch controller powered
#define PWM_BL_ENABLE    0x80
#define PWM_MAX          31

static uint8_t s_poweron = 0;

// Timings from the kernel's rpi_5inch_default_mode / rpi_7inch_default_mode.
// The DRM mode lists sync_start/sync_end/total; these are the differences.
static const pd2_timing_t k_timing_5in = {
    720, 110, 2, 105,   // h: active, front porch, sync, back porch
    1280, 100, 2, 100,  // v
    83.333f,
};
static const pd2_timing_t k_timing_7in = {
    720, 239, 33, 50,
    1280, 20, 2, 30,
    83.330f,
};

static i2c_master_dev_handle_t s_mcu_dev = nullptr;
static i2c_master_dev_handle_t s_touch_dev = nullptr;

static i2c_master_dev_handle_t ensure_dev(i2c_master_dev_handle_t *slot, uint8_t addr) {
  if (*slot) return *slot;
  i2c_master_bus_handle_t bus = rm_i2c_bus(METRO_P4_I2C_SDA, METRO_P4_I2C_SCL);
  if (!bus) return nullptr;
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = addr;
  cfg.scl_speed_hz = 100000;
  if (i2c_master_bus_add_device(bus, &cfg, slot) != ESP_OK) *slot = nullptr;
  return *slot;
}

static bool mcu_write(uint8_t reg, uint8_t val) {
  i2c_master_dev_handle_t dev = ensure_dev(&s_mcu_dev, PD2_MCU_ADDR);
  if (!dev) return false;
  uint8_t buf[2] = {reg, val};
  return i2c_master_transmit(dev, buf, sizeof(buf), 20) == ESP_OK;
}

// The MCU does not support a repeated-start read: write the register number,
// stop, wait, then read. The kernel waits 5-10 ms between the two.
static bool mcu_read(uint8_t reg, uint8_t *val) {
  static DRAM_ATTR uint8_t s_rx;
  i2c_master_dev_handle_t dev = ensure_dev(&s_mcu_dev, PD2_MCU_ADDR);
  if (!dev) return false;
  if (i2c_master_transmit(dev, &reg, 1, 20) != ESP_OK) return false;
  vTaskDelay(pdMS_TO_TICKS(10));
  if (i2c_master_receive(dev, &s_rx, 1, 20) != ESP_OK) return false;
  *val = s_rx;
  return true;
}

pd2_model_t pd2_detect(uint8_t *raw_id) {
  uint8_t id = 0;
  if (!mcu_read(REG_ID, &id)) return PD2_NONE;
  if (raw_id) *raw_id = id;
  switch (id & 0x0F) {
    case 0x01:
    case 0x04:
      return PD2_7INCH;
    case 0x08:
    case 0x09:
      return PD2_5INCH;
    default:
      return PD2_UNSUPPORTED;
  }
}

const char *pd2_model_name(pd2_model_t model) {
  switch (model) {
    case PD2_5INCH: return "Pi Touch Display 2 (5\")";
    case PD2_7INCH: return "Pi Touch Display 2 (7\")";
    case PD2_UNSUPPORTED: return "Pi Touch Display 2 (unsupported size)";
    default: return "none";
  }
}

const pd2_timing_t *pd2_timing(pd2_model_t model) {
  if (model == PD2_5INCH) return &k_timing_5in;
  if (model == PD2_7INCH) return &k_timing_7in;
  return NULL;
}

bool pd2_power_off(void) {
  s_poweron = 0;
  return mcu_write(REG_POWERON, s_poweron);
}

static bool poweron_set(uint8_t bits, bool on) {
  if (on) s_poweron |= bits;
  else s_poweron &= ~bits;
  return mcu_write(REG_POWERON, s_poweron);
}

static esp_err_t send_page(esp_lcd_panel_io_handle_t io, uint8_t page) {
  const uint8_t p[3] = {0x98, 0x81, page};
  return esp_lcd_panel_io_tx_param(io, 0xFF, p, sizeof(p));
}

bool pd2_panel_init(pd2_model_t model, esp_lcd_panel_io_handle_t io) {
  const pd2_instr_t *tbl;
  size_t n;
  if (model == PD2_5INCH) {
    tbl = pd2_5inch_init;
    n = sizeof(pd2_5inch_init) / sizeof(pd2_5inch_init[0]);
  } else if (model == PD2_7INCH) {
    tbl = pd2_7inch_init;
    n = sizeof(pd2_7inch_init) / sizeof(pd2_7inch_init[0]);
  } else {
    return false;
  }

  // Reset pulse, as ili9881c_prepare() does it: assert 20 ms, release 20 ms.
  // Touch power goes on with it; the kernel's touch regulator waits 50 ms.
  if (!poweron_set(POWERON_LCD_RUN, false)) return false;
  vTaskDelay(pdMS_TO_TICKS(20));
  if (!poweron_set(POWERON_LCD_RUN | POWERON_CTP_ON, true)) return false;
  vTaskDelay(pdMS_TO_TICKS(50));

  for (size_t i = 0; i < n; i++) {
    esp_err_t err;
    if (tbl[i].is_page) {
      err = send_page(io, tbl[i].reg);
    } else {
      err = esp_lcd_panel_io_tx_param(io, tbl[i].reg, &tbl[i].val, 1);
    }
    if (err != ESP_OK) return false;
  }

  if (send_page(io, 0) != ESP_OK) return false;
  const uint8_t tear_vblank = 0x00;
  if (esp_lcd_panel_io_tx_param(io, 0x35, &tear_vblank, 1) != ESP_OK) return false;  // TE on
  if (esp_lcd_panel_io_tx_param(io, 0x11, NULL, 0) != ESP_OK) return false;         // sleep out
  vTaskDelay(pdMS_TO_TICKS(120));
  if (esp_lcd_panel_io_tx_param(io, 0x29, NULL, 0) != ESP_OK) return false;         // display on
  return true;
}

bool pd2_set_backlight(uint8_t level) {
  if (level > PWM_MAX) level = PWM_MAX;
  return mcu_write(REG_PWM, level ? (PWM_BL_ENABLE | level) : 0);
}

// ---- GT911 ----------------------------------------------------------------
// 16-bit big-endian register addresses.
#define GT911_REG_PRODUCT_ID 0x8140
#define GT911_REG_STATUS     0x814E
#define GT911_REG_POINTS     0x814F

static bool gt_read(uint16_t reg, uint8_t *buf, uint8_t len) {
  static DRAM_ATTR uint8_t s_rx[16];
  if (len > sizeof(s_rx)) return false;
  i2c_master_dev_handle_t dev = ensure_dev(&s_touch_dev, PD2_TOUCH_ADDR);
  if (!dev) return false;
  uint8_t r[2] = {(uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF)};
  if (i2c_master_transmit_receive(dev, r, sizeof(r), s_rx, len, 20) != ESP_OK) return false;
  memcpy(buf, s_rx, len);
  return true;
}

static bool gt_write8(uint16_t reg, uint8_t val) {
  i2c_master_dev_handle_t dev = ensure_dev(&s_touch_dev, PD2_TOUCH_ADDR);
  if (!dev) return false;
  uint8_t buf[3] = {(uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF), val};
  return i2c_master_transmit(dev, buf, sizeof(buf), 20) == ESP_OK;
}

bool pd2_touch_begin(void) {
  uint8_t id[4];
  if (!gt_read(GT911_REG_PRODUCT_ID, id, sizeof(id))) return false;
  return id[0] == '9';  // "911" (or "9110") as ASCII
}

int pd2_touch_read(uint16_t *xs, uint16_t *ys, int max_points) {
  uint8_t status;
  if (!gt_read(GT911_REG_STATUS, &status, 1)) return -1;
  if (!(status & 0x80)) return 0;  // no new data yet
  int count = status & 0x0F;
  if (count > 5) count = 5;
  if (count > max_points) count = max_points;
  for (int i = 0; i < count; i++) {
    uint8_t p[8];  // track id, x lo, x hi, y lo, y hi, size lo, size hi, -
    if (!gt_read(GT911_REG_POINTS + i * 8, p, sizeof(p))) return -1;
    xs[i] = p[1] | (p[2] << 8);
    ys[i] = p[3] | (p[4] << 8);
  }
  gt_write8(GT911_REG_STATUS, 0);  // hand the buffer back to the GT911
  return count;
}

#endif  // RM_BOARD_METRO_P4
