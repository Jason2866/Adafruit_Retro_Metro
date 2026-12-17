// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The few RV32IM encodings the spike needs. No ESP-IDF dependency, so the
// encodings can be checked on the host with objdump.

#pragma once

#include <stddef.h>
#include <stdint.h>

enum RvReg : uint32_t { ZERO = 0, RA = 1, SP = 2, T0 = 5, T1 = 6, S0 = 8, A0 = 10, A1 = 11 };

class RvEmit {
 public:
  RvEmit(uint32_t *code, size_t words) : base_(code), cap_(words) {}

  size_t words() const { return n_; }
  size_t bytes() const { return n_ * 4; }
  bool overflow() const { return overflow_; }

  void addi(RvReg rd, RvReg rs, int32_t imm) { put(itype(imm, rs, 0, rd, 0x13)); }
  void slli(RvReg rd, RvReg rs, uint32_t sh) { put(itype((int32_t)(sh & 31), rs, 1, rd, 0x13)); }
  void srli(RvReg rd, RvReg rs, uint32_t sh) { put(itype((int32_t)(sh & 31), rs, 5, rd, 0x13)); }
  void add(RvReg rd, RvReg a, RvReg b) { put(rtype(b, a, 0, rd)); }
  void xor_(RvReg rd, RvReg a, RvReg b) { put(rtype(b, a, 4, rd)); }
  void lw(RvReg rd, RvReg rs, int32_t off) { put(itype(off, rs, 2, rd, 0x03)); }
  void sw(RvReg src, RvReg rs, int32_t off) {
    uint32_t o = (uint32_t)off;
    put(((o >> 5) & 0x7f) << 25 | src << 20 | rs << 15 | 2u << 12 | (o & 0x1f) << 7 | 0x23);
  }
  void lui(RvReg rd, uint32_t hi20) { put(hi20 << 12 | rd << 7 | 0x37); }
  void jalr(RvReg rd, RvReg rs, int32_t off) { put(itype(off, rs, 0, rd, 0x67)); }
  void ret() { jalr(ZERO, RA, 0); }

  // Any 32-bit constant. The low part is sign-extended, hence the rounding.
  void li(RvReg rd, uint32_t v) {
    lui(rd, ((v + 0x800u) >> 12) & 0xfffffu);
    addi(rd, rd, (int32_t)(v << 20) >> 20);
  }

  // Absolute call: flash (0x40000000) is out of jal's +-1 MiB from L2MEM.
  void call(uint32_t target) {
    li(T0, target);
    jalr(RA, T0, 0);
  }

  // Backward branch to the word index `target` (from words()).
  void bnez_back(RvReg rs, size_t target) {
    uint32_t o = (uint32_t)(((int32_t)target - (int32_t)n_) * 4);
    put(((o >> 12) & 1) << 31 | ((o >> 5) & 0x3f) << 25 | ZERO << 20 | rs << 15 | 1u << 12 |
        ((o >> 1) & 0xf) << 8 | ((o >> 11) & 1) << 7 | 0x63);
  }

 private:
  static uint32_t itype(int32_t imm, uint32_t rs, uint32_t f3, uint32_t rd, uint32_t op) {
    return ((uint32_t)imm & 0xfff) << 20 | rs << 15 | f3 << 12 | rd << 7 | op;
  }
  static uint32_t rtype(uint32_t rs2, uint32_t rs1, uint32_t f3, uint32_t rd) {
    return rs2 << 20 | rs1 << 15 | f3 << 12 | rd << 7 | 0x33;
  }
  void put(uint32_t w) {
    if (n_ < cap_) base_[n_++] = w;
    else overflow_ = true;
  }

  uint32_t *base_;
  size_t cap_;
  size_t n_ = 0;
  bool overflow_ = false;
};
