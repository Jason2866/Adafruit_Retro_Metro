// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// SMS Plus's Z80 interface (z80.h) on superzazu's Z80 (zazu_z80.c).
//
// Matching MAME's core where SMS Plus can tell the difference:
// - z80_execute(n) runs whole instructions until at least n cycles have
//   passed, and adds them to z80_cycle_count.
// - z80_get_elapsed_cycles() inside a slice counts the current instruction
//   (both cores add an instruction's cycles before running it), so the VDP's
//   H and V counters read the same.
// - The IRQ line is level-triggered: while it's asserted the CPU takes an
//   interrupt whenever IFF1 allows. NMI (the Master System's Pause button)
//   is edge-triggered.
// - Interrupts are checked before the first instruction of a slice, as well
//   as after each instruction.
// - The register copy in Z80 is refreshed after every slice, and loaded
//   into the CPU before every slice, so save states (state.c) work on it.

#include <string.h>

#include "z80.h"
#include "zazu_z80.h"

Z80_Regs Z80;
int z80_cycle_count;
unsigned char *cpu_readmap[64];
unsigned char *cpu_writemap[64];

static z80 cpu;
static uint32_t slice_start;
static int in_slice;

static uint8_t rd(void *u, uint16_t a) { (void)u; return Z80.mem_read(a); }
static void wr(void *u, uint16_t a, uint8_t v) { (void)u; Z80.mem_write(a, v); }
static uint8_t pin(z80 *z, uint8_t port) { (void)z; return Z80.port_read(port); }
static void pout(z80 *z, uint8_t port, uint8_t v) { (void)z; Z80.port_write(port, v); }

static UINT8 dummy_read(UINT16 a) { (void)a; return 0xFF; }
static void dummy_write(UINT16 a, UINT8 v) { (void)a; (void)v; }
static int dummy_irq(int line) { (void)line; return 0xFF; }

static uint8_t get_f(void) {
  return (uint8_t)(cpu.sf << 7 | cpu.zf << 6 | cpu.yf << 5 | cpu.hf << 4 | cpu.xf << 3 | cpu.pf << 2 | cpu.nf << 1 |
                   cpu.cf);
}

static void set_f(uint8_t f) {
  cpu.sf = f >> 7 & 1;
  cpu.zf = f >> 6 & 1;
  cpu.yf = f >> 5 & 1;
  cpu.hf = f >> 4 & 1;
  cpu.xf = f >> 3 & 1;
  cpu.pf = f >> 2 & 1;
  cpu.nf = f >> 1 & 1;
  cpu.cf = f & 1;
}

// CPU -> Z80 (after a slice).
static void export_regs(void) {
  Z80.pc.d = cpu.pc;
  Z80.sp.d = cpu.sp;
  Z80.af.d = (uint32_t)(cpu.a << 8 | get_f());
  Z80.bc.d = (uint32_t)(cpu.b << 8 | cpu.c);
  Z80.de.d = (uint32_t)(cpu.d << 8 | cpu.e);
  Z80.hl.d = (uint32_t)(cpu.h << 8 | cpu.l);
  Z80.ix.d = cpu.ix;
  Z80.iy.d = cpu.iy;
  Z80.wz.d = cpu.mem_ptr;
  Z80.af2.d = (uint32_t)(cpu.a_ << 8 | cpu.f_);
  Z80.bc2.d = (uint32_t)(cpu.b_ << 8 | cpu.c_);
  Z80.de2.d = (uint32_t)(cpu.d_ << 8 | cpu.e_);
  Z80.hl2.d = (uint32_t)(cpu.h_ << 8 | cpu.l_);
  Z80.r = cpu.r;
  Z80.r2 = cpu.r & 0x80;
  Z80.iff1 = cpu.iff1;
  Z80.iff2 = cpu.iff2;
  Z80.halt = cpu.halted;
  Z80.im = cpu.interrupt_mode;
  Z80.i = cpu.i;
  Z80.after_ei = cpu.iff_delay;
  Z80.nmi_pending = cpu.nmi_pending;
}

// Z80 -> CPU (before a slice; a loaded state lands here).
static void import_regs(void) {
  cpu.pc = Z80.pc.w.l;
  cpu.sp = Z80.sp.w.l;
  cpu.a = Z80.af.b.h;
  set_f(Z80.af.b.l);
  cpu.b = Z80.bc.b.h;
  cpu.c = Z80.bc.b.l;
  cpu.d = Z80.de.b.h;
  cpu.e = Z80.de.b.l;
  cpu.h = Z80.hl.b.h;
  cpu.l = Z80.hl.b.l;
  cpu.ix = Z80.ix.w.l;
  cpu.iy = Z80.iy.w.l;
  cpu.mem_ptr = Z80.wz.w.l;
  cpu.a_ = Z80.af2.b.h;
  cpu.f_ = Z80.af2.b.l;
  cpu.b_ = Z80.bc2.b.h;
  cpu.c_ = Z80.bc2.b.l;
  cpu.d_ = Z80.de2.b.h;
  cpu.e_ = Z80.de2.b.l;
  cpu.h_ = Z80.hl2.b.h;
  cpu.l_ = Z80.hl2.b.l;
  cpu.r = (uint8_t)((Z80.r & 0x7F) | (Z80.r2 & 0x80));
  cpu.iff1 = Z80.iff1 != 0;
  cpu.iff2 = Z80.iff2 != 0;
  cpu.halted = Z80.halt != 0;
  cpu.interrupt_mode = Z80.im;
  cpu.i = Z80.i;
  cpu.iff_delay = Z80.after_ei;
  cpu.nmi_pending = Z80.nmi_pending != 0;
  cpu.int_pending = Z80.irq_state != CLEAR_LINE;
}

void z80_init(int index, int clock, const void *config, int (*irq_callback)(int)) {
  (void)index;
  (void)clock;
  zazu_z80_init(&cpu);
  cpu.read_byte = rd;
  cpu.write_byte = wr;
  cpu.port_in = pin;
  cpu.port_out = pout;
  memset(&Z80, 0, sizeof(Z80));
  Z80.ix.d = Z80.iy.d = 0xFFFF;  // as MAME's core: IX and IY are FFFF after reset
  Z80.af.d = 0x0040;             // the zero flag set
  Z80.sp.d = 0xDFF0;             // SMS Plus: fixes Shadow Dancer and Ace of Aces (normally the BIOS sets it)
  Z80.daisy = config;
  Z80.irq_callback = irq_callback ? irq_callback : dummy_irq;
  Z80.mem_read = dummy_read;
  Z80.mem_write = dummy_write;
  Z80.port_read = dummy_read;
  Z80.port_write = dummy_write;
  import_regs();
}

void z80_reset(void) {
  Z80.pc.d = 0;
  Z80.i = 0;
  Z80.r = Z80.r2 = 0;
  Z80.im = 0;
  Z80.iff1 = Z80.iff2 = 0;
  Z80.halt = 0;
  Z80.wz.d = 0;
  Z80.after_ei = 0;
  import_regs();
}

void z80_exit(void) {}

int z80_execute(int cycles) {
  import_regs();
  in_slice = 1;
  slice_start = cpu.cyc;
  cpu.int_data = (uint8_t)Z80.irq_callback(0);
  zazu_z80_take_pending(&cpu);
  while ((int)(cpu.cyc - slice_start) < cycles) {
    cpu.int_pending = Z80.irq_state != CLEAR_LINE;  // level-triggered: again after each one taken
    zazu_z80_step(&cpu);
  }
  int ran = (int)(cpu.cyc - slice_start);
  in_slice = 0;
  z80_cycle_count += ran;
  export_regs();
  return ran;
}

void z80_burn(int cycles) {
  if (cycles > 0) z80_cycle_count += cycles;
}

void z80_set_irq_line(int irqline, int state) {
  if (irqline == INPUT_LINE_NMI) {
    if (Z80.nmi_state == CLEAR_LINE && state != CLEAR_LINE) {  // rising edge
      Z80.nmi_pending = 1;
      cpu.nmi_pending = 1;
    }
    Z80.nmi_state = (UINT8)state;
  } else {
    Z80.irq_state = (UINT8)state;
    cpu.int_pending = state != CLEAR_LINE;
  }
}

void z80_reset_cycle_count(void) { z80_cycle_count = 0; }

int z80_get_elapsed_cycles(void) {
  return in_slice ? z80_cycle_count + (int)(cpu.cyc - slice_start) : z80_cycle_count;
}
