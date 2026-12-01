// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The Z80 the arcade machines (src/machines/pacman, ...) were written
// against: superzazu/z80, as Adafruit_Arcade_Machines' src/cpu/z80. Retro_Metro
// already carries that same core for SMS Plus, renamed zazu_z80_* so it can't
// meet SMS Plus's MAME-style z80_* names
// (src/machines/sms/core/zazu_z80.c). This header maps the arcade machines'
// calls onto it, so there is one copy of the core in the build. The two
// copies are the same code; ours adds zazu_z80_take_pending() and leaves
// out the RP2040 RAM placement.
//
// Never include this and SMS Plus's core/z80.h in the same file.

#ifndef RM_CPU_Z80_H
#define RM_CPU_Z80_H

#include "machines/sms/core/zazu_z80.h"

#define z80_init zazu_z80_init
#define z80_step zazu_z80_step
#define z80_debug_output zazu_z80_debug_output
#define z80_gen_nmi zazu_z80_gen_nmi
#define z80_gen_int zazu_z80_gen_int

#endif  // RM_CPU_Z80_H
