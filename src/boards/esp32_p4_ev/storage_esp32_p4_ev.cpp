// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "boards/board_config.h"
#ifdef RM_BOARD_ESP32_P4_EV

// hal_storage_* for the Espressif ESP32-P4-Function-EV-Board.
// 4-bit SDMMC on slot 0 (GPIO39-44), power pin GPIO45 (active LOW), and
// on-chip LDO channel 4 for UHS-I / IO voltage.

#include "hal/rm_hal_storage.h"

#include <stdio.h>

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"

#define EV_P4_SD_PWR_PIN     45
#define EV_P4_SD_PWR_LDO_CH  4

static sdmmc_card_t *s_card = nullptr;
static sd_pwr_ctrl_handle_t s_pwr_ctrl = nullptr;
static char s_err[64] = "not mounted";

int hal_storage_detect_raw(void) { return -1; }
int hal_storage_card_present(void) { return -1; }

bool hal_storage_mount(bool high_speed) {
  if (s_card) return true;

  // Power-cycle the card slot (GPIO45 active LOW).
  gpio_config_t pwr_cfg = {};
  pwr_cfg.pin_bit_mask = 1ULL << EV_P4_SD_PWR_PIN;
  pwr_cfg.mode = GPIO_MODE_OUTPUT;
  gpio_config(&pwr_cfg);
  gpio_set_level((gpio_num_t)EV_P4_SD_PWR_PIN, 1);
  vTaskDelay(pdMS_TO_TICKS(200));
  gpio_set_level((gpio_num_t)EV_P4_SD_PWR_PIN, 0);

  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.slot = SDMMC_HOST_SLOT_0;
  host.max_freq_khz = high_speed ? SDMMC_FREQ_HIGHSPEED : SDMMC_FREQ_DEFAULT;

  if (!s_pwr_ctrl) {
    sd_pwr_ctrl_ldo_config_t ldo_cfg = {.ldo_chan_id = EV_P4_SD_PWR_LDO_CH};
    if (sd_pwr_ctrl_new_on_chip_ldo(&ldo_cfg, &s_pwr_ctrl) != ESP_OK) {
      s_pwr_ctrl = nullptr;
    }
  }
  if (s_pwr_ctrl) host.pwr_ctrl_handle = s_pwr_ctrl;

  sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
  slot_cfg.width = 4;

  esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {};
  mount_cfg.format_if_mount_failed = false;
  mount_cfg.max_files = 16;
  mount_cfg.allocation_unit_size = 16 * 1024;

  esp_err_t err = esp_vfs_fat_sdmmc_mount(HAL_STORAGE_ROOT, &host, &slot_cfg, &mount_cfg, &s_card);
  if (err != ESP_OK) {
    s_card = nullptr;
    snprintf(s_err, sizeof(s_err), "SDMMC mount failed (%s)", esp_err_to_name(err));
    return false;
  }

  snprintf(s_err, sizeof(s_err), "ok");
  return true;
}

void hal_storage_unmount(void) {
  if (!s_card) return;
  esp_vfs_fat_sdcard_unmount(HAL_STORAGE_ROOT, s_card);
  s_card = nullptr;
  if (s_pwr_ctrl) {
    sd_pwr_ctrl_del_on_chip_ldo(s_pwr_ctrl);
    s_pwr_ctrl = nullptr;
  }
}

const char *hal_storage_last_error(void) { return s_err; }

#endif  // RM_BOARD_ESP32_P4_EV
