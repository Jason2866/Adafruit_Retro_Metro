// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "boards/board_config.h"
#ifdef RM_BOARD_ESP32_P4_EV

// hal_storage_* for the Espressif ESP32-P4-Function-EV-Board.
// SD_MMC takes the slot, pins and power pin (GPIO45, active LOW) from the
// esp32p4 board variant. There is no separate card-detect GPIO.

#include "hal/rm_hal_storage.h"

#include <Arduino.h>
#include <SD_MMC.h>

#if !defined(BOARD_HAS_SDMMC) || !defined(BOARD_SDMMC_SLOT) || (BOARD_SDMMC_SLOT != 0)
#error "The esp32p4 variant should define BOARD_HAS_SDMMC with BOARD_SDMMC_SLOT 0."
#endif

static bool s_mounted = false;
static char s_err[64] = "not mounted";

int hal_storage_detect_raw(void) { return -1; }
int hal_storage_card_present(void) { return -1; }

bool hal_storage_mount(bool high_speed) {
  if (s_mounted) return true;
  int freq = high_speed ? SDMMC_FREQ_HIGHSPEED : SDMMC_FREQ_DEFAULT;
  if (!SD_MMC.begin(HAL_STORAGE_ROOT, false, false, freq)) {
    snprintf(s_err, sizeof(s_err), "SD_MMC.begin failed (card in? FAT32/exFAT?)");
    return false;
  }
  if (SD_MMC.cardType() == CARD_NONE) {
    SD_MMC.end();
    snprintf(s_err, sizeof(s_err), "no card");
    return false;
  }
  s_mounted = true;
  snprintf(s_err, sizeof(s_err), "ok");
  return true;
}

void hal_storage_unmount(void) {
  if (!s_mounted) return;
  SD_MMC.end();
  s_mounted = false;
}

const char *hal_storage_last_error(void) { return s_err; }

#endif  // RM_BOARD_ESP32_P4_EV
