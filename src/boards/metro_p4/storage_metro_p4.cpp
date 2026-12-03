// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// hal_storage_* for the Metro ESP32-P4. SD_MMC takes the slot, pins and the
// LDO power channel (VO4 feeds GPIO39-48) from the board variant, so this
// file only picks a bus speed and reads card detect.

#include "boards/board_config.h"
#ifdef RM_BOARD_METRO_P4

#include "hal/rm_hal_storage.h"

#include <Arduino.h>
#include <SD_MMC.h>

#if !defined(BOARD_HAS_SDMMC) || !defined(BOARD_SDMMC_SLOT) || (BOARD_SDMMC_SLOT != 0)
#error "The Metro variant should define BOARD_HAS_SDMMC with BOARD_SDMMC_SLOT 0 -- is the right board selected?"
#endif

static bool s_mounted = false;
static bool s_detect_ready = false;
static char s_err[64] = "not mounted";

static void detect_begin(void) {
  if (s_detect_ready) return;
  // Pull-up so an open switch reads as a clean 1 whichever way the switch
  // is wired; the self-test reports which level means "inserted".
  pinMode(METRO_P4_SD_DETECT, INPUT_PULLUP);
  s_detect_ready = true;
}

int hal_storage_detect_raw(void) {
  detect_begin();
  return digitalRead(METRO_P4_SD_DETECT);
}

int hal_storage_card_present(void) {
#if defined(METRO_P4_SD_DETECT_INSERTED_LEVEL)
  return hal_storage_detect_raw() == METRO_P4_SD_DETECT_INSERTED_LEVEL;
#else
  return -1;
#endif
}

bool hal_storage_mount(bool high_speed) {
  if (s_mounted) return true;
  // mode1bit = false (4-bit), never format a card that fails to mount.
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

#endif  // RM_BOARD_METRO_P4
