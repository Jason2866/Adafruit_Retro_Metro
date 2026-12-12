// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#ifndef RM_GBA_RM_GBA_H
#define RM_GBA_RM_GBA_H

#include "machines/rm_machine.h"

#ifdef __cplusplus
extern "C" {
#endif

const rm_machine_t *rm_gba_machine(void);

// Perf counters since the last call (the board's periodic game log): emulated
// frames, total and worst runFrame() duration in microseconds, the share of
// that spent drawing scanlines in the software renderer, and the ROM cache's
// hit/miss delta. All outputs reset on read; NULL tolerated.
void gba_perf_stats(uint64_t *frames, uint64_t *us_total, uint64_t *render_us_total, uint32_t *us_max,
                    uint64_t *cache_hits, uint64_t *cache_misses);

#ifdef __cplusplus
}
#endif

#endif  // RM_GBA_RM_GBA_H
