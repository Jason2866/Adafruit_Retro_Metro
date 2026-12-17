// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// An executable buffer in internal RAM (L2MEM), and what makes code written
// there visible to the instruction fetch.

#pragma once

#include <stddef.h>
#include <stdint.h>

// L1 I- and D-cache line size on the ESP32-P4.
static const size_t JIT_LINE = 64;

// Whole cache lines that belong to the buffer alone: jit_publish() invalidates
// them, which must never hit a neighbour's data. nullptr if out of memory.
uint32_t *jit_buffer_alloc(size_t bytes);
void jit_buffer_free(uint32_t *buf);

// Discards what this hart has already fetched. Only the hart it runs on.
static inline void jit_fence_i() { __asm__ volatile("fence.i" ::: "memory"); }

// D-cache -> L2MEM, then invalidate the range in the D-cache and both cores'
// I-caches. `code` must lie in a jit_buffer_alloc() buffer.
bool jit_cache_sync(void *code, size_t bytes);

// Both steps: after this, the calling core may run the code.
static inline bool jit_publish(void *code, size_t bytes) {
  bool ok = jit_cache_sync(code, bytes);
  jit_fence_i();
  return ok;
}
