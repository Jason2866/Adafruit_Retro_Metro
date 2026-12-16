// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "gba_prof.h"

#include <string.h>

#ifdef ESP_PLATFORM
#include <esp_private/esp_clk.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#endif

volatile int g_gba_prof_on = 1;
uint64_t g_gba_prof_cycles[GBA_PROF_N];
uint64_t g_gba_frames_rendered;
uint64_t g_rom_cache_checks;
uint64_t g_rom_cache_remaps;
uint64_t g_rom_cache_validates;
uint64_t g_rom_cache_validate_fails;
uint64_t g_rom_cache_open_checks;
uint64_t g_dma_services[4];

double gba_prof_mhz(void) {
#ifdef ESP_PLATFORM
	return esp_clk_cpu_freq() / 1000000.0;
#else
	return 0;
#endif
}

#ifdef ESP_PLATFORM
// The game task fills these on core 1 while this runs on the launcher
// task: a spinlock keeps the 64-bit copies from tearing against its
// read-modify-writes (RV32 has no atomic 64-bit access).
static portMUX_TYPE g_prof_mux = portMUX_INITIALIZER_UNLOCKED;
#define GBA_PROF_LOCK()   portENTER_CRITICAL(&g_prof_mux)
#define GBA_PROF_UNLOCK() portEXIT_CRITICAL(&g_prof_mux)
#else
#define GBA_PROF_LOCK()
#define GBA_PROF_UNLOCK()
#endif

void gba_prof_take(uint64_t out[GBA_PROF_N], uint64_t *rendered_frames) {
	GBA_PROF_LOCK();
	if (out) {
		memcpy(out, g_gba_prof_cycles, sizeof(g_gba_prof_cycles));
	}
	if (rendered_frames) {
		*rendered_frames = g_gba_frames_rendered;
	}
	memset(g_gba_prof_cycles, 0, sizeof(g_gba_prof_cycles));
	g_gba_frames_rendered = 0;
	GBA_PROF_UNLOCK();
}

void gba_prof_take_romcache(uint64_t out[5]) {
	GBA_PROF_LOCK();
	if (out) {
		out[0] = g_rom_cache_checks;
		out[1] = g_rom_cache_remaps;
		out[2] = g_rom_cache_validates;
		out[3] = g_rom_cache_validate_fails;
		out[4] = g_rom_cache_open_checks;
	}
	g_rom_cache_checks = 0;
	g_rom_cache_remaps = 0;
	g_rom_cache_validates = 0;
	g_rom_cache_validate_fails = 0;
	g_rom_cache_open_checks = 0;
	GBA_PROF_UNLOCK();
}

void gba_prof_take_dma(uint64_t out[4]) {
	GBA_PROF_LOCK();
	if (out) {
		memcpy(out, g_dma_services, sizeof(g_dma_services));
	}
	memset(g_dma_services, 0, sizeof(g_dma_services));
	GBA_PROF_UNLOCK();
}

void gba_prof_set(int on) { g_gba_prof_on = on != 0; }
