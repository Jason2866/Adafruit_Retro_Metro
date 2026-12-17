/* Copyright (c) 2026
 * Block profiler for the ARM/Thumb block cache, see arm_blockprof.h.
 */
#include "arm_blockprof.h"

#ifdef MGBA_BLOCK_PROFILE

#include <esp_attr.h>
#include <mgba/core/flags.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <stdio.h>
#include <string.h>

#define BP_SLOTS   8192u  // blocks the table can hold, a power of two
#define BP_SETS    512u   // a power of two; block cache sets map onto it
#define BP_TOP     40u
#define BP_WINDOW  30000000LL  // us

struct ARMBlockProfState g_bp;

static ARMBlockProfEntry* s_table;     // PSRAM
static ARMBlockProfEntry s_overflow;   // takes everything once the table is full
static ARMBlockProfEntry* s_recent[BP_SETS];  // the last block of each group of cache sets: skips the hash
static uint32_t s_used, s_frames, s_window;
static int64_t s_started;

// Starts a window. The blocks and their opcodes stay: one that remains in the
// block cache is not decoded again, so they could not be recorded anew.
static void clear(void) {
	for (uint32_t i = 0; s_table && i < BP_SLOTS; ++i) {
		ARMBlockProfEntry* e = &s_table[i];
		if (e->used) {
			e->host = e->guest = e->handlers = 0;
			e->execs = e->builds = e->changed = 0;
		}
	}
	memset(&s_overflow, 0, sizeof(s_overflow));
	memset(&g_bp, 0, sizeof(g_bp));
	g_bp.cur = &s_overflow;
	s_frames = 0;
	s_started = esp_timer_get_time();
}

bool ARMBlockProfInit(void) {
	if (!s_table) {
		s_table = heap_caps_malloc(BP_SLOTS * sizeof(*s_table), MALLOC_CAP_SPIRAM);
	}
	if (s_table) {
		memset(s_table, 0, BP_SLOTS * sizeof(*s_table));
	}
	memset(s_recent, 0, sizeof(s_recent));
	s_used = 0;
	s_window = 0;
	clear();
	printf("blockprof: %s\n", s_table ? "on, a report every 30 s" : "NO MEMORY, nothing is recorded");
	return s_table != NULL;
}

MGBA_HOT_HIGH ARMBlockProfEntry* ARMBlockProfFind(uint32_t tag, uint32_t set) {
	set &= BP_SETS - 1u;
	ARMBlockProfEntry* e = s_recent[set];
	if (e && e->tag == tag) {
		return e;
	}
	if (!s_table) {
		return &s_overflow;
	}
	uint32_t i = (tag * 2654435761u) >> 19;  // 13 bits: BP_SLOTS
	while (s_table[i].used && s_table[i].tag != tag) {
		i = (i + 1) & (BP_SLOTS - 1u);
	}
	e = &s_table[i];
	if (!e->used) {
		if (s_used >= BP_SLOTS - BP_SLOTS / 8u) {
			return &s_overflow;
		}
		++s_used;
		e->used = 1;
		e->tag = tag;
	}
	s_recent[set] = e;
	return e;
}

void ARMBlockProfBuilt(uint32_t tag, uint32_t set) {
	ARMBlockProfEntry* e = ARMBlockProfFind(tag, set);
	++e->builds;
	if (e == &s_overflow) {
		return;  // many tags: no opcodes to compare
	}
	if (e->raw && (e->raw != g_bp.n_ops || memcmp(e->ops, g_bp.ops, g_bp.n_ops * sizeof(uint32_t)))) {
		++e->changed;
	}
	e->raw = (uint8_t) g_bp.n_ops;
	memcpy(e->ops, g_bp.ops, g_bp.n_ops * sizeof(uint32_t));
}

MGBA_HOT_HIGH void ARMBlockProfEvent(const char* name, uint32_t host) {
	for (uint32_t i = 0; i < BP_EVENT_KINDS; ++i) {
		if (!g_bp.events[i].calls) {
			g_bp.events[i].name = name;
		} else if (g_bp.events[i].name != name) {
			continue;
		}
		++g_bp.events[i].calls;
		g_bp.events[i].host += host;
		return;
	}
}

static double pct(uint64_t part, uint64_t whole) { return whole ? 100.0 * (double) part / (double) whole : 0.0; }

static void report(double seconds) {
	static const char* const REGIONS[] = { "BIOS", "EWRAM", "IWRAM", "ROM" };
	uint64_t region_host[4][2] = { { 0 } };
	uint64_t region_builds[4] = { 0 };
	uint64_t host = s_overflow.host, guest = s_overflow.guest, execs = s_overflow.execs;
	uint64_t handlers = s_overflow.handlers, builds = s_overflow.builds, changed = 0;
	static uint16_t top[BP_TOP];
	uint32_t n_top = 0;

	for (uint32_t i = 0; i < BP_SLOTS; ++i) {
		const ARMBlockProfEntry* e = &s_table[i];
		if (!e->used) {
			continue;
		}
		host += e->host;
		guest += e->guest;
		execs += e->execs;
		handlers += e->handlers;
		builds += e->builds;
		changed += e->changed;
		uint32_t r = e->tag >> 24;
		region_host[r == 0 ? 0 : r == 2 ? 1 : r == 3 ? 2 : 3][e->tag & 1u] += e->host;
		region_builds[r == 0 ? 0 : r == 2 ? 1 : r == 3 ? 2 : 3] += e->builds;
		uint32_t at = n_top;
		while (at > 0 && s_table[top[at - 1u]].host < e->host) {
			--at;
		}
		if (at < BP_TOP) {
			if (n_top < BP_TOP) {
				++n_top;
			}
			for (uint32_t j = n_top - 1u; j > at; --j) {
				top[j] = top[j - 1u];
			}
			top[at] = (uint16_t) i;
		}
	}

	uint64_t all = host + g_bp.events_host + g_bp.build_host;
	printf("\nBP begin window %lu: %.1f s, %lu frames (%.1f/s)\n", (unsigned long) s_window, seconds,
	       (unsigned long) s_frames, s_frames / seconds);
	printf("BP time blocks %.1f%% events %.1f%% builds %.1f%% of %llu Mcycles\n", pct(host, all),
	       pct(g_bp.events_host, all), pct(g_bp.build_host, all), (unsigned long long) (all / 1000000u));
	printf("BP blocks %llu execs, %llu handlers, %.1f host cycles/handler, %.2f host/guest cycle, %lu known\n",
	       (unsigned long long) execs, (unsigned long long) handlers, handlers ? (double) host / handlers : 0.0,
	       guest ? (double) host / guest : 0.0, (unsigned long) s_used);
	printf("BP cache %llu builds (%.2f%% of execs), %llu changed, %lu wram invalidations, %lu pool flushes, %lu fallbacks, %.1f%% overflow\n",
	       (unsigned long long) builds, pct(builds, execs), (unsigned long long) changed,
	       (unsigned long) g_bp.wram_flushes, (unsigned long) g_bp.pool_flushes, (unsigned long) g_bp.fallbacks,
	       pct(s_overflow.host, host));
	printf("BP misses: %lu empty set, %lu other block in the set, %lu WRAM block invalidated\n",
	       (unsigned long) g_bp.miss_cold, (unsigned long) g_bp.miss_conflict, (unsigned long) g_bp.miss_stale);
	for (uint32_t i = 0; i < BP_EVENT_KINDS && g_bp.events[i].calls; ++i) {
		printf("BP event %-18s %5.2f%% of all, %lu calls (%.0f per frame), %.0f host cycles each\n",
		       g_bp.events[i].name ? g_bp.events[i].name : "?", pct(g_bp.events[i].host, all),
		       (unsigned long) g_bp.events[i].calls, (double) g_bp.events[i].calls / s_frames,
		       (double) g_bp.events[i].host / g_bp.events[i].calls);
	}
	for (int r = 0; r < 4; ++r) {
		// Blocks beyond the table's 7168 tags go to the overflow entry, which
		// has no region: these lines cover the known blocks only.
		printf("BP region %-5s known blocks: arm %5.1f%% thumb %5.1f%% builds %llu\n", REGIONS[r], pct(region_host[r][0], host),
		       pct(region_host[r][1], host), (unsigned long long) region_builds[r]);
	}
	uint64_t sum = 0;
	for (uint32_t i = 0; i < n_top; ++i) {
		const ARMBlockProfEntry* e = &s_table[top[i]];
		if (!e->execs) {
			continue;
		}
		sum += e->host;
		printf("BP %2lu %08lx %c %5.2f%% sum %5.1f%% execs %lu host/exec %.1f guest/exec %.1f handlers/exec %.1f builds %lu changed %lu ops",
		       (unsigned long) (i + 1u), (unsigned long) (e->tag & ~1u), (e->tag & 1u) ? 'T' : 'A', pct(e->host, host),
		       pct(sum, host), (unsigned long) e->execs, (double) e->host / e->execs, (double) e->guest / e->execs,
		       (double) e->handlers / e->execs, (unsigned long) e->builds, (unsigned long) e->changed);
		for (uint32_t k = 0; k < e->raw; ++k) {
			printf((e->tag & 1u) ? " %04lx" : " %08lx", (unsigned long) e->ops[k]);
		}
		printf("\n");
	}
	printf("BP end window %lu\n", (unsigned long) s_window);
}

void ARMBlockProfFrame(void) {
	++s_frames;
	int64_t dt = esp_timer_get_time() - s_started;
	if (!s_table || dt < BP_WINDOW) {
		return;
	}
	report(dt / 1e6);
	++s_window;
	clear();
}

#endif
