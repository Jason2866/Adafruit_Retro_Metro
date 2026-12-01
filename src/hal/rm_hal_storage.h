// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Storage contract: the microSD card is where ROMs, saves, settings, themes
// and scraped media live. Mounted as a VFS path, so code above the HAL uses
// plain stdio (fopen/fread) or Arduino's FS API on SD_MMC.

#ifndef RM_HAL_STORAGE_H
#define RM_HAL_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HAL_STORAGE_ROOT "/sdcard"

// Mounts the card (4-bit SDMMC). high_speed = 40 MHz instead of 20 MHz.
bool hal_storage_mount(bool high_speed);
void hal_storage_unmount(void);
const char *hal_storage_last_error(void);

// Card-detect switch. Returns 1 = card in, 0 = no card, -1 = a board whose
// polarity is not known (no METRO_P4_SD_DETECT_INSERTED_LEVEL).
int hal_storage_card_present(void);
int hal_storage_detect_raw(void);  // the GPIO level itself, 0 or 1

#ifdef __cplusplus
}
#endif

#endif  // RM_HAL_STORAGE_H
