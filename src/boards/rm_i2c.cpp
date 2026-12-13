// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "boards/rm_i2c.h"

#include "driver/gpio.h"

i2c_master_bus_handle_t rm_i2c_bus(int sda, int scl) {
  static i2c_master_bus_handle_t s_bus = nullptr;
  if (s_bus) return s_bus;

  i2c_master_bus_config_t cfg = {};
  cfg.clk_source = I2C_CLK_SRC_DEFAULT;
  cfg.i2c_port = I2C_NUM_0;
  cfg.sda_io_num = (gpio_num_t)sda;
  cfg.scl_io_num = (gpio_num_t)scl;
  cfg.glitch_ignore_cnt = 7;
  cfg.flags.enable_internal_pullup = true;

  if (i2c_new_master_bus(&cfg, &s_bus) != ESP_OK) {
    s_bus = nullptr;
  }
  return s_bus;
}
