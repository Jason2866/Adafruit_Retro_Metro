// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// mGBA's inline helpers, which do not compile as C++.

#include "mixer_guest.h"

#include <mgba/internal/arm/isa-inlines.h>

void guest_arm_mode(struct ARMCore* cpu) { _ARMSetMode(cpu, MODE_ARM); }

IRAM_ATTR void guest_write_pc(struct ARMCore* cpu, uint32_t pc) {
  cpu->gprs[ARM_PC] = (int32_t)pc;
  ARMWritePC(cpu);
}

IRAM_ATTR void guest_flags_sub(struct ARMCore* cpu, int32_t m, int32_t n) {
  int32_t d = (int32_t)((uint32_t)m - (uint32_t)n);
  cpu->cpsr.flags = 0;
  cpu->cpsr.n = ARM_SIGN(d);
  cpu->cpsr.z = !d;
  cpu->cpsr.c = ARM_BORROW_FROM(m, n, d);
  cpu->cpsr.v = ARM_V_SUBTRACTION(m, n, d);
}

IRAM_ATTR void guest_flags_add(struct ARMCore* cpu, int32_t m, int32_t n) {
  int32_t d = (int32_t)((uint32_t)m + (uint32_t)n);
  cpu->cpsr.flags = 0;
  cpu->cpsr.n = ARM_SIGN(d);
  cpu->cpsr.z = !d;
  cpu->cpsr.c = ARM_CARRY_FROM(m, n, d);
  cpu->cpsr.v = ARM_V_ADDITION(m, n, d);
}
