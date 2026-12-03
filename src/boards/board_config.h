// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Selects the active ESP32-P4 board configuration at compile time.
//   * Adafruit Metro ESP32-P4 Hydra: ARDUINO_ADAFRUIT_METRO_ESP32P4
//   * Espressif ESP32-P4-Function-EV-Board: any other ESP32-P4 target
//     (e.g. esp32:esp32:esp32p4 / ARDUINO_ESP32P4_DEV)

#ifndef RM_BOARD_CONFIG_H
#define RM_BOARD_CONFIG_H

#include "sdkconfig.h"

#if !defined(CONFIG_IDF_TARGET_ESP32P4)
#error "Retro_Metro targets the ESP32-P4 only."
#endif

#if defined(ARDUINO_ADAFRUIT_METRO_ESP32P4)
#define RM_BOARD_METRO_P4 1
#include "boards/metro_p4/board_config_metro_p4.h"
#define RM_I2C_SDA           METRO_P4_I2C_SDA
#define RM_I2C_SCL           METRO_P4_I2C_SCL
#define RM_DSI_RESET         METRO_P4_DSI_RESET
#define RM_DSI_LANES         METRO_P4_DSI_LANES
#define RM_USB_HOST_POWER_PIN METRO_P4_USB_HOST_POWER
#define RM_BOOT_BTN          METRO_P4_BOOT_BTN
#define RM_LED               METRO_P4_LED
#else
#define RM_BOARD_ESP32_P4_EV 1
#include "boards/esp32_p4_ev/board_config_esp32_p4_ev.h"
#define RM_I2C_SDA           EV_P4_I2C_SDA
#define RM_I2C_SCL           EV_P4_I2C_SCL
#define RM_DSI_RESET         EV_P4_DSI_RESET
#define RM_DSI_LANES         EV_P4_DSI_LANES
#define RM_BOOT_BTN          EV_P4_BOOT_BTN
#define RM_LED               EV_P4_LED
#endif

#endif  // RM_BOARD_CONFIG_H
