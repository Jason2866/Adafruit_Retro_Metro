// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdint.h>

#include "esp_attr.h"
#include <mgba/internal/arm/arm.h>

#ifdef __cplusplus
extern "C" {
#endif

void guest_arm_mode(struct ARMCore* cpu);
// Jumps there: maps the region and refills the prefetch.
void guest_write_pc(struct ARMCore* cpu, uint32_t pc);
// The flags of m - n and m + n.
void guest_flags_sub(struct ARMCore* cpu, int32_t m, int32_t n);
void guest_flags_add(struct ARMCore* cpu, int32_t m, int32_t n);

#ifdef __cplusplus
}
#endif
