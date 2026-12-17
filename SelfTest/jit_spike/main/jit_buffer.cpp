// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "jit_buffer.h"

#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include "soc/soc.h"

#if CONFIG_ESP_SYSTEM_MEMPROT
#error "CONFIG_ESP_SYSTEM_MEMPROT must be off: with it, the heap is not executable"
#endif
static_assert(CONFIG_CACHE_L1_CACHE_LINE_SIZE == JIT_LINE, "L1 cache line size differs");

uint32_t *jit_buffer_alloc(size_t bytes) {
  bytes = (bytes + JIT_LINE - 1) & ~(JIT_LINE - 1);
  // Not with MALLOC_CAP_DMA or _8BIT: the heap refuses EXEC combined with them,
  // although L2MEM has all three.
  void *p = heap_caps_aligned_alloc(JIT_LINE, bytes, MALLOC_CAP_EXEC | MALLOC_CAP_INTERNAL);
  // Once L2MEM is full, the heap falls back to the slow LP RAM.
  if (p && ((uintptr_t)p < SOC_IRAM_LOW || (uintptr_t)p >= SOC_IRAM_HIGH)) {
    heap_caps_free(p);
    p = nullptr;
  }
  return (uint32_t *)p;
}

void jit_buffer_free(uint32_t *buf) { heap_caps_free(buf); }

bool jit_cache_sync(void *code, size_t bytes) {
  uintptr_t from = (uintptr_t)code & ~(uintptr_t)(JIT_LINE - 1);
  uintptr_t to = ((uintptr_t)code + bytes + JIT_LINE - 1) & ~(uintptr_t)(JIT_LINE - 1);
  __asm__ volatile("fence rw, rw" ::: "memory");  // the stores are in the cache before it is written back
  // Not FLAG_TYPE_INST: IDF refuses that with C2M. Its INVALIDATE covers the
  // I-caches as well (cache_hal_invalidate_addr, CACHE_TYPE_ALL).
  return esp_cache_msync((void *)from, to - from,
                         ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE) == ESP_OK;
}
