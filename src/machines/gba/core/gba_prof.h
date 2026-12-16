// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Cycle-count profiler for the GBA core (ESP builds only). Attributes
// runFrame() time to the interpreter's fetch / dispatch / handler split,
// data-memory access, the event pump (timers, DMA, video, audio) and the
// ROM page cache's SD fills. Buckets nest: RENDER, DMA and AUDIO are parts
// of EVENTS (the remainder is timers/SIO/mTimingTick/video-event overhead),
// APB is part of AUDIO, ROMFILL is part of MEM — the top level is
// FETCH+DISPATCH+HANDLER+MEM (the instruction stream) plus EVENTS.
//
// Units are CPU cycles (esp_cpu_get_cycle_count(), the mcycle CSR): cheap
// enough to read inside the interpreter, but only collected while
// g_gba_prof_on is set — the timed step variants cost roughly a fifth on
// top of emulation, so it's a diagnostic, not a shipping configuration.

#pragma once

#include <stdint.h>

#ifdef ESP_PLATFORM
#include <esp_cpu.h>
#define GBA_PROF 1
#else
#define GBA_PROF 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum {
	GBA_PROF_FETCH = 0,   // instruction prefetch in the ARM/Thumb step
	GBA_PROF_DISPATCH,    // step bookkeeping: PC/prefetch advance, condition check, decode lookup
	GBA_PROF_HANDLER,     // instruction handler body, minus data-memory time
	GBA_PROF_MEM,         // data memory access: load/store/multiple (memory.c)
	GBA_PROF_EVENTS,      // irqh.processEvents: timers, DMA, video scanlines, audio events
	GBA_PROF_AUDIO,       // the audio sample event (_sample in audio.c)
	GBA_PROF_RENDER,      // software scanline drawing (subset of EVENTS)
	GBA_PROF_DMA,         // GBADMAService transfers (subset of EVENTS)
	GBA_PROF_DMAUPD,      // per-unit DMA tail: channel when-fixup + GBADMAUpdate (subset of DMA)
	GBA_PROF_ROMFILL,     // SD->PSRAM ROM page fills (subset of MEM)
	GBA_PROF_APB,         // audio_post_buffer() in rm_gba.cpp (subset of AUDIO)
	GBA_PROF_FETCHLOAD,   // the prefetch LOAD itself inside FETCH (PSRAM/internal-RAM read)
	GBA_PROF_N
};

extern volatile int g_gba_prof_on;
extern uint64_t g_gba_prof_cycles[GBA_PROF_N];

// Emulated frames whose scanlines were actually drawn (finishFrame ran,
// i.e. frameskipCounter <= 0 at vblank). Incremented in video.c; taken and
// reset by gba_prof_take(). Compared against emulated/shown fps this shows
// how many drawn frames are never presented and how often a presented frame
// is a stale (skipped) one.
extern uint64_t g_gba_frames_rendered;

// ROM-cache fetch-path counters (arm.c rom_cache_check_pc /
// rom_cache_validate_captured_instruction, memory.c GBASetActiveRegion),
// incremented only while g_gba_prof_on. checks = per-instruction page-window
// tests (sequential crossings only — branches go through ARMWritePC →
// setActiveRegion), remaps = full ROM fetch-region remaps inside
// setActiveRegion (region re-entries + page crossings), validates =
// per-instruction captured-opcode checks, validate_fails = times activeMask
// was 0 (speculative fetch past ROM end).
extern uint64_t g_rom_cache_checks;
extern uint64_t g_rom_cache_remaps;
extern uint64_t g_rom_cache_validates;
extern uint64_t g_rom_cache_validate_fails;
// Subset of checks where the PC window was wide open (lo=0, hi=~0) — i.e.
// the CPU was fetching from a non-ROM region (EWRAM/IWRAM/BIOS), where no
// page boundary can ever be crossed.
extern uint64_t g_rom_cache_open_checks;

// GBADMAService invocations per channel (0-3), incremented in dma.c while
// g_gba_prof_on — i.e., per-unit DMA transfers, not per DMA start.
extern uint64_t g_dma_services[4];

#ifdef ESP_PLATFORM
static inline uint32_t gba_prof_now(void) { return (uint32_t)esp_cpu_get_cycle_count(); }
#else
static inline uint32_t gba_prof_now(void) { return 0; }
#endif

// CPU frequency in MHz, for cycles -> microseconds. 0 when unknown.
double gba_prof_mhz(void);

// Copy the counters out and zero them (the board's periodic game log).
// rendered_frames receives the drawn-frame count, or NULL to skip it.
void gba_prof_take(uint64_t out[GBA_PROF_N], uint64_t *rendered_frames);

// Same for the ROM-cache fetch counters: out[0..4] = checks, remaps,
// validates, validate_fails, open_checks. NULL entries are skipped.
void gba_prof_take_romcache(uint64_t out[5]);

// Copy and zero the per-channel DMA service counts into out[0..3].
void gba_prof_take_dma(uint64_t out[4]);

void gba_prof_set(int on);

#ifdef __cplusplus
}
#endif
