/* Copyright (c) 2026
 * Direct-threaded basic block cache (Stage 1) for mGBA ARM/Thumb core.
 */
#include "arm_blockcache.h"

#include <mgba/internal/arm/arm.h>
#include <mgba/internal/arm/isa-arm.h>
#include <mgba/internal/arm/isa-inlines.h>
#include <mgba/internal/arm/isa-thumb.h>
#include <mgba/internal/gba/memory.h>
#include <string.h>

#ifdef MGBA_STANDALONE
#include <esp_attr.h>
#define BC_HOT IRAM_ATTR
#define BC_DATA DRAM_ATTR
#else
#define BC_HOT
#define BC_DATA
#endif

#ifdef MGBA_ROM_CACHE
extern uint32_t g_rom_cache_pc_lo;
extern uint32_t g_rom_cache_pc_hi;
extern uint32_t g_rom_cache_check_mask;
#endif

#define BC_MAX_BLOCK_LEN 16u
#define BC_POOL_CAP      2048u
#define BC_TABLE_SIZE    512u
#define BC_TABLE_MASK    (BC_TABLE_SIZE - 1u)

// 4096 EWRAM 64B pages + 512 IWRAM 64B pages = 4608 bits = 144 uint32_t words (576 bytes).
// Mutable globals live in internal DRAM (.bss) automatically; only const tables
// use BC_DATA (DRAM_ATTR) to avoid flash .rodata without mixing const/non-const
// in the same .dram1.0 section under LTO.
uint32_t g_arm_bc_wram_pages[144];
static uint32_t s_wram_epoch = 1;

typedef struct {
	void* fn;
	uint32_t opcode;
} ARMBlockInsn;

typedef struct {
	uint32_t tag;     // start_pc | mode (bit 0 = MODE_THUMB)
	uint32_t epoch;   // s_wram_epoch for WRAM blocks, 0 for ROM/BIOS
	uint16_t offset;  // index in s_pool
	uint8_t count;    // number of instructions in block (0 = empty)
	uint8_t is_wram;  // 1 if EWRAM/IWRAM
} ARMBlockHeader;

static ARMBlockInsn s_pool[BC_POOL_CAP];
static ARMBlockHeader s_table[BC_TABLE_SIZE];
static uint32_t s_pool_used = 0;

static BC_DATA const uint16_t s_condition_lut[16] = {
	0xF0F0, // EQ
	0x0F0F, // NE
	0xCCCC, // CS
	0x3333, // CC
	0xFF00, // MI
	0x00FF, // PL
	0xAAAA, // VS
	0x5555, // VC
	0x0C0C, // HI
	0xF3F3, // LS
	0xAA55, // GE
	0x55AA, // LT
	0x0A05, // GT
	0xF5FA, // LE
	0xFFFF, // AL
	0x0000  // NV
};

static inline uint32_t bc_hash(uint32_t pc, enum ExecutionMode mode) {
	uint32_t x = (pc >> 1) ^ (pc >> 11) ^ ((uint32_t) mode << 8);
	return x & BC_TABLE_MASK;
}

static inline bool bc_is_cacheable_region(uint32_t region) {
	return region == GBA_REGION_BIOS ||
	       region == GBA_REGION_EWRAM ||
	       region == GBA_REGION_IWRAM ||
	       (region >= GBA_REGION_ROM0 && region <= GBA_REGION_ROM2_EX);
}

static inline bool bc_is_wram_region(uint32_t region) {
	return region == GBA_REGION_EWRAM || region == GBA_REGION_IWRAM;
}

static inline bool bc_thumb_ends_block(uint16_t op) {
	// B<cond>, UDF, SWI (0xD000..0xDFFF)
	if ((op & 0xF000u) == 0xD000u) {
		return true;
	}
	// Unconditional B (0xE000..0xE7FF)
	if ((op & 0xF800u) == 0xE000u) {
		return true;
	}
	// BL suffix (0xF800..0xFFFF) - prefix 0xF000..0xF7FF only sets LR
	if ((op & 0xF800u) == 0xF800u) {
		return true;
	}
	// BX / BLX (0x4700..0x47FF)
	if ((op & 0xFF00u) == 0x4700u) {
		return true;
	}
	// Hi-reg ops with Rd == PC (R15): 0x4400..0x46FF, D=1 (bit 7), Rd=7 (bits 2:0)
	if ((op & 0xFC00u) == 0x4400u && (op & 0x0087u) == 0x0087u) {
		return true;
	}
	// POP {..., PC} (0xBD00..0xBDFF)
	if ((op & 0xFF00u) == 0xBD00u) {
		return true;
	}
	// BKPT (0xBE00..0xBEFF)
	if ((op & 0xFF00u) == 0xBE00u) {
		return true;
	}
	return false;
}

static inline bool bc_arm_ends_block(uint32_t op) {
	// B / BL
	if ((op & 0x0E000000u) == 0x0A000000u) {
		return true;
	}
	// BX / BLX
	if ((op & 0x0FFFFFD0u) == 0x012FFF10u) {
		return true;
	}
	// SWI
	if ((op & 0x0F000000u) == 0x0F000000u) {
		return true;
	}
	// LDM with PC (bit 15) or CPSR restore (^ with PC)
	if ((op & 0x0E108000u) == 0x08108000u) {
		return true;
	}
	// Single data transfer LDR with Rd == PC
	if ((op & 0x0C10F000u) == 0x0410F000u) {
		return true;
	}
	// Data processing with Rd == PC (includes ALU writing PC)
	if ((op & 0x0C00F000u) == 0x0000F000u) {
		return true;
	}
	// MSR (can change CPSR mode / Thumb bit)
	if ((op & 0x0FB00000u) == 0x01200000u || (op & 0x0FB00000u) == 0x03200000u) {
		return true;
	}
	// Halfword/signed load with Rd == PC
	if ((op & 0x0E10F090u) == 0x0010F090u) {
		return true;
	}
	return false;
}

static inline void bc_mark_wram_pages(uint32_t start_pc, uint32_t bytes) {
	uint32_t region = start_pc >> 24;
	uint32_t end = start_pc + bytes - 1u;
	for (uint32_t a = start_pc & ~63u; a <= (end & ~63u); a += 64u) {
		uint32_t bit = (region == 2)
			? ((a & 0x3FFFFu) >> 6)
			: (4096u + ((a & 0x7FFFu) >> 6));
		g_arm_bc_wram_pages[bit >> 5] |= (1u << (bit & 31u));
	}
}

void ARMBlockCacheFlush(void) {
	memset(s_table, 0, sizeof(s_table));
	memset(g_arm_bc_wram_pages, 0, sizeof(g_arm_bc_wram_pages));
	s_pool_used = 0;
	s_wram_epoch = 1;
}

BC_HOT void ARMBlockCacheInvalidateWRAM(void) {
	++s_wram_epoch;
	if (s_wram_epoch == 0) {
		ARMBlockCacheFlush();
		return;
	}
	memset(g_arm_bc_wram_pages, 0, sizeof(g_arm_bc_wram_pages));
}

static BC_HOT const ARMBlockHeader* bc_build_block(struct ARMCore* cpu, uint32_t start_pc, enum ExecutionMode mode) {
	uint32_t region = start_pc >> 24;
	if (!bc_is_cacheable_region(region)) {
		return NULL;
	}

	// Ensure activeRegion is valid for start_pc before decoding.
	cpu->memory.setActiveRegion(cpu, start_pc, false);
	if (!cpu->memory.activeMask) {
		return NULL;
	}

	if (s_pool_used + BC_MAX_BLOCK_LEN > BC_POOL_CAP) {
		// Arena full: reset cache cleanly in O(1) amortized.
		memset(s_table, 0, sizeof(s_table));
		memset(g_arm_bc_wram_pages, 0, sizeof(g_arm_bc_wram_pages));
		s_pool_used = 0;
	}

	uint16_t offset = (uint16_t) s_pool_used;
	uint32_t step = (mode == MODE_THUMB) ? WORD_SIZE_THUMB : WORD_SIZE_ARM;
	uint32_t active_mask = cpu->memory.activeMask;
	uint32_t count = 0;

	for (uint32_t i = 0; i < BC_MAX_BLOCK_LEN; ++i) {
		uint32_t cur_pc = start_pc + i * step;
		if ((cur_pc >> 24) != region) {
			break;
		}
		if (((cur_pc ^ start_pc) & ~active_mask) != 0) {
			break;
		}
#ifdef MGBA_ROM_CACHE
		if (region >= GBA_REGION_ROM0 && g_rom_cache_check_mask) {
			if (cur_pc < g_rom_cache_pc_lo || cur_pc >= g_rom_cache_pc_hi) {
				break;
			}
		}
#endif
		if (mode == MODE_THUMB) {
			uint16_t op;
			LOAD_16(op, cur_pc & active_mask, cpu->memory.activeRegion);
			s_pool[offset + count].fn = (void*) _thumbTable[op >> 6];
			s_pool[offset + count].opcode = op;
			++count;
			if (bc_thumb_ends_block(op)) {
				break;
			}
		} else {
			uint32_t op;
			LOAD_32(op, cur_pc & active_mask, cpu->memory.activeRegion);
			s_pool[offset + count].fn = (void*) _armTable[((op >> 16) & 0xFF0u) | ((op >> 4) & 0x00Fu)];
			s_pool[offset + count].opcode = op;
			++count;
			if (bc_arm_ends_block(op)) {
				break;
			}
		}
	}

	if (count == 0) {
		return NULL;
	}

	s_pool_used += count;
	bool is_wram = bc_is_wram_region(region);
	if (is_wram) {
		bc_mark_wram_pages(start_pc, count * step);
	}

	uint32_t idx = bc_hash(start_pc, mode);
	ARMBlockHeader* hdr = &s_table[idx];
	hdr->tag = (start_pc & ~1u) | (uint32_t) mode;
	hdr->epoch = is_wram ? s_wram_epoch : 0u;
	hdr->offset = offset;
	hdr->count = (uint8_t) count;
	hdr->is_wram = is_wram ? 1u : 0u;
	return hdr;
}

static inline BC_HOT void bc_sync_prefetch(struct ARMCore* cpu) {
	if (cpu->executionMode == MODE_THUMB) {
		uint32_t pc = (cpu->gprs[ARM_PC] - WORD_SIZE_THUMB) & ~1u;
		cpu->memory.setActiveRegion(cpu, pc, false);
		LOAD_16(cpu->prefetch[0], pc & cpu->memory.activeMask, cpu->memory.activeRegion);
		LOAD_16(cpu->prefetch[1], (pc + WORD_SIZE_THUMB) & cpu->memory.activeMask, cpu->memory.activeRegion);
	} else {
		uint32_t pc = (cpu->gprs[ARM_PC] - WORD_SIZE_ARM) & ~3u;
		cpu->memory.setActiveRegion(cpu, pc, false);
		LOAD_32(cpu->prefetch[0], pc & cpu->memory.activeMask, cpu->memory.activeRegion);
		LOAD_32(cpu->prefetch[1], (pc + WORD_SIZE_ARM) & cpu->memory.activeMask, cpu->memory.activeRegion);
	}
}

BC_HOT void ARMBlockCacheRunLoop(struct ARMCore* cpu) {
	while (cpu->cycles < cpu->nextEvent) {
		enum ExecutionMode mode = cpu->executionMode;
		uint32_t step = (mode == MODE_THUMB) ? WORD_SIZE_THUMB : WORD_SIZE_ARM;
		uint32_t start_pc = (cpu->gprs[ARM_PC] - step) & ~(step - 1u);
		uint32_t tag = start_pc | (uint32_t) mode;

		uint32_t idx = bc_hash(start_pc, mode);
		const ARMBlockHeader* hdr = &s_table[idx];

		if (__builtin_expect(hdr->count == 0 || hdr->tag != tag || (hdr->is_wram && hdr->epoch != s_wram_epoch), 0)) {
			hdr = bc_build_block(cpu, start_pc, mode);
			if (__builtin_expect(!hdr, 0)) {
				// Uncacheable region: fall back to single interpreter step.
				bc_sync_prefetch(cpu);
				ARMRun(cpu);
				return;
			}
		} else {
#ifdef MGBA_ROM_CACHE
			if (__builtin_expect(start_pc >= 0x08000000u && g_rom_cache_check_mask &&
			                     (start_pc < g_rom_cache_pc_lo || start_pc >= g_rom_cache_pc_hi), 0)) {
				cpu->memory.setActiveRegion(cpu, start_pc, false);
			}
#endif
		}

		const ARMBlockInsn* insns = &s_pool[hdr->offset];
		uint32_t count = hdr->count;

		if (mode == MODE_THUMB) {
			for (uint32_t i = 0; i < count; ++i) {
				cpu->gprs[ARM_PC] += WORD_SIZE_THUMB;
				((ThumbInstruction) insns[i].fn)(cpu, insns[i].opcode);
				if (cpu->cycles >= cpu->nextEvent) {
					goto exit_loop;
				}
			}
		} else {
			for (uint32_t i = 0; i < count; ++i) {
				uint32_t op = insns[i].opcode;
				cpu->gprs[ARM_PC] += WORD_SIZE_ARM;
				unsigned cond = op >> 28;
				if (cond != 0xEu) {
					unsigned flags = cpu->cpsr.flags >> 4;
					if (!(s_condition_lut[cond] & (1u << flags))) {
						cpu->cycles += ARM_PREFETCH_CYCLES;
						if (cpu->cycles >= cpu->nextEvent) {
							goto exit_loop;
						}
						continue;
					}
				}
				((ARMInstruction) insns[i].fn)(cpu, op);
				if (cpu->cycles >= cpu->nextEvent) {
					goto exit_loop;
				}
			}
		}
	}

exit_loop:
	bc_sync_prefetch(cpu);
	cpu->irqh.processEvents(cpu);
}
