// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#ifndef LAUNCHER_HOST_ESP_ATTR_H
#define LAUNCHER_HOST_ESP_ATTR_H

// ESP-IDF places hot emulator code in instruction RAM; the desktop preview
// has no special code-memory section.
#define IRAM_ATTR
#define DRAM_ATTR
#define EXT_RAM_BSS_ATTR

#endif  // LAUNCHER_HOST_ESP_ATTR_H
