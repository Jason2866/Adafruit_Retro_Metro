// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The Z80 interface SMS Plus was written against (MAME's Z80 core), provided
// by Retro_Metro on top of superzazu's MIT-licensed Z80 (zazu_z80.c). MAME's
// old core is "freeware for non-commercial purposes", so it isn't vendored;
// see VENDORED.md. The adapter is rm_sms_z80.c.
//
// Same names and fields as the header it replaces, so SMS Plus compiles
// unchanged: the Z80 struct holds the memory and port handlers SMS Plus
// installs, the interrupt line states, and a copy of the registers (kept in
// step at the end of every z80_execute(); state.c saves and loads them).

#ifndef Z80_H_
#define Z80_H_

#include <stdint.h>

typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef int8_t INT8;    // and the signed ones (MAME's osd_cpu.h had them; sn76489.h uses them)
typedef int16_t INT16;
typedef int32_t INT32;

// A register pair, as MAME's PAIR on a little-endian CPU (the P4 and the
// computers the host tools run on).
typedef union {
  struct { UINT8 l, h, h2, h3; } b;
  struct { UINT16 l, h; } w;
  UINT32 d;
} PAIR;

// Interrupt line states and lines.
enum { CLEAR_LINE = 0, ASSERT_LINE, HOLD_LINE, PULSE_LINE };
enum { INPUT_LINE_IRQ0 = 0, INPUT_LINE_NMI = 32 };

typedef struct {
  PAIR pc, sp, af, bc, de, hl, ix, iy, wz;
  PAIR af2, bc2, de2, hl2;
  UINT8 r, r2, iff1, iff2;
  UINT8 halt, im, i, nmi_state;
  UINT8 nmi_pending, irq_state, after_ei;
  const void *daisy;  // unused, kept for the layout
  int (*irq_callback)(int irqline);
  UINT8 (*mem_read)(UINT16 address);
  void (*mem_write)(UINT16 address, UINT8 data);
  void (*port_write)(UINT16 port, UINT8 data);
  UINT8 (*port_read)(UINT16 port);
} Z80_Regs;

extern int z80_cycle_count;  // cycles run this frame (SMS Plus subtracts a frame's worth at its end)
extern Z80_Regs Z80;

extern unsigned char *cpu_readmap[64];   // 1 KB pages, for SMS Plus's memory handlers
extern unsigned char *cpu_writemap[64];

void z80_init(int index, int clock, const void *config, int (*irq_callback)(int));
void z80_reset(void);
void z80_exit(void);
int z80_execute(int cycles);  // runs whole instructions until at least `cycles` have passed; returns those run
void z80_burn(int cycles);
void z80_set_irq_line(int irqline, int state);
void z80_reset_cycle_count(void);
int z80_get_elapsed_cycles(void);  // valid inside a handler during z80_execute() too

#endif  // Z80_H_
