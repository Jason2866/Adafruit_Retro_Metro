/* Copyright (c) 2026
 * Direct-threaded + Stage 2 IRAM-resident fast handlers & superinstructions
 * for mGBA ARM/Thumb core.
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
#include <esp_heap_caps.h>
#define BC_HOT IRAM_ATTR
#define BC_DATA DRAM_ATTR
#else
#include <stdlib.h>
#define BC_HOT
#define BC_DATA
#endif

#ifdef MGBA_ROM_CACHE
extern uint32_t g_rom_cache_pc_lo;
extern uint32_t g_rom_cache_pc_hi;
extern uint32_t g_rom_cache_check_mask;
#endif

#define BC_MAX_BLOCK_LEN 16u
#define BC_POOL_CAP      32768u
#define BC_SETS          2048u
#define BC_SET_MASK      (BC_SETS - 1u)
#define BC_WAYS          2u

typedef struct {
	void* fn;
	uint32_t arg;
} ARMBlockInsn;

typedef struct {
	uint32_t tag;     // start_pc | mode (bit 0 = MODE_THUMB)
	uint32_t epoch;   // s_wram_epoch for WRAM blocks, 0 for ROM/BIOS
	uint16_t offset;  // index in s_pool
	uint8_t count;    // number of instructions in block (0 = empty)
	uint8_t is_wram;  // 1 if EWRAM/IWRAM
} ARMBlockHeader;

// 4096 EWRAM 64B pages + 512 IWRAM 64B pages = 4608 bits = 144 uint32_t words (576 bytes).
// Kept in internal DRAM so GBAStore* never touches PSRAM on normal data writes.
uint32_t g_arm_bc_wram_pages[144];

// Group small globals into one struct (>8 bytes) so RISC-V doesn't place them in .sdata/.sbss.
static struct {
	ARMBlockInsn* pool;
	ARMBlockHeader* table;
	uint8_t* mru;
	uint32_t pool_used;
	uint32_t wram_epoch;
} s_bc;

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

static inline BC_HOT bool bc_check_cond(const struct ARMCore* cpu, uint8_t cond) {
	unsigned flags = cpu->cpsr.flags >> 4;
	return (s_condition_lut[cond] & (1u << flags)) != 0;
}

// --- Stage 2 IRAM-resident specialized Thumb handlers (8-byte direct-threaded) ---

// arg = target (28-bit halfword-aligned)
static BC_HOT void bc_thumb_b(struct ARMCore* cpu, unsigned arg) {
	uint32_t target = arg;
	uint32_t cur_region = (cpu->gprs[ARM_PC] - 4u) >> 24;
	if (__builtin_expect((target >> 24) != cur_region, 0)) {
		cpu->memory.setActiveRegion(cpu, target, false);
	}
	cpu->gprs[ARM_PC] = target + WORD_SIZE_THUMB;
	cpu->cycles += 3 + 2 * (int32_t) cpu->memory.activeSeqCycles16 + (int32_t) cpu->memory.activeNonseqCycles16;
}

// arg = (target & 0x0FFFFFFEu) | (cond << 28)
static BC_HOT void bc_thumb_bcc(struct ARMCore* cpu, unsigned arg) {
	uint8_t cond = (uint8_t) (arg >> 28);
	if (bc_check_cond(cpu, cond)) {
		uint32_t target = arg & 0x0FFFFFFEu;
		uint32_t cur_region = (cpu->gprs[ARM_PC] - 4u) >> 24;
		if (__builtin_expect((target >> 24) != cur_region, 0)) {
			cpu->memory.setActiveRegion(cpu, target, false);
		}
		cpu->gprs[ARM_PC] = target + WORD_SIZE_THUMB;
		cpu->cycles += 3 + 2 * (int32_t) cpu->memory.activeSeqCycles16 + (int32_t) cpu->memory.activeNonseqCycles16;
	} else {
		cpu->cycles += 1 + (int32_t) cpu->memory.activeSeqCycles16;
	}
}

// arg = rd[2:0] | cond[6:3] | imm8[14:7] | simm8[22:15]
static BC_HOT void bc_thumb_cmp_imm_bcc(struct ARMCore* cpu, unsigned arg) {
	uint8_t rd = arg & 7u;
	uint8_t cond = (arg >> 3) & 0xFu;
	int32_t n = (int32_t) ((arg >> 7) & 0xFFu);
	int32_t m = cpu->gprs[rd];
	int32_t d = m - n;
	cpu->cpsr.flags = 0;
	cpu->cpsr.n = ARM_SIGN(d);
	cpu->cpsr.z = !d;
	cpu->cpsr.c = ARM_BORROW_FROM(m, n, d);
	cpu->cpsr.v = ARM_V_SUBTRACTION(m, n, d);
	if (bc_check_cond(cpu, cond)) {
		int8_t simm8 = (int8_t) ((arg >> 15) & 0xFFu);
		uint32_t target = (cpu->gprs[ARM_PC] + WORD_SIZE_THUMB) + (uint32_t) ((int32_t) simm8 << 1);
		uint32_t cur_region = (cpu->gprs[ARM_PC] - 4u) >> 24;
		if (__builtin_expect((target >> 24) != cur_region, 0)) {
			cpu->memory.setActiveRegion(cpu, target, false);
		}
		cpu->gprs[ARM_PC] = target + WORD_SIZE_THUMB;
		cpu->cycles += 4 + 3 * (int32_t) cpu->memory.activeSeqCycles16 + (int32_t) cpu->memory.activeNonseqCycles16;
	} else {
		cpu->gprs[ARM_PC] += WORD_SIZE_THUMB;
		cpu->cycles += 2 * (1 + (int32_t) cpu->memory.activeSeqCycles16);
	}
}

// arg = rd[2:0] | rm[5:3] | cond[9:6] | simm8[17:10]
static BC_HOT void bc_thumb_cmp_reg_bcc(struct ARMCore* cpu, unsigned arg) {
	uint8_t rd = arg & 7u;
	uint8_t rm = (arg >> 3) & 7u;
	uint8_t cond = (arg >> 6) & 0xFu;
	int32_t m = cpu->gprs[rd];
	int32_t n = cpu->gprs[rm];
	int32_t d = m - n;
	cpu->cpsr.flags = 0;
	cpu->cpsr.n = ARM_SIGN(d);
	cpu->cpsr.z = !d;
	cpu->cpsr.c = ARM_BORROW_FROM(m, n, d);
	cpu->cpsr.v = ARM_V_SUBTRACTION(m, n, d);
	if (bc_check_cond(cpu, cond)) {
		int8_t simm8 = (int8_t) ((arg >> 10) & 0xFFu);
		uint32_t target = (cpu->gprs[ARM_PC] + WORD_SIZE_THUMB) + (uint32_t) ((int32_t) simm8 << 1);
		uint32_t cur_region = (cpu->gprs[ARM_PC] - 4u) >> 24;
		if (__builtin_expect((target >> 24) != cur_region, 0)) {
			cpu->memory.setActiveRegion(cpu, target, false);
		}
		cpu->gprs[ARM_PC] = target + WORD_SIZE_THUMB;
		cpu->cycles += 4 + 3 * (int32_t) cpu->memory.activeSeqCycles16 + (int32_t) cpu->memory.activeNonseqCycles16;
	} else {
		cpu->gprs[ARM_PC] += WORD_SIZE_THUMB;
		cpu->cycles += 2 * (1 + (int32_t) cpu->memory.activeSeqCycles16);
	}
}

// arg = rd[2:0] | rm_src[5:3] | is_signed[6] | is_byte[7]
static BC_HOT void bc_thumb_extend(struct ARMCore* cpu, unsigned arg) {
	cpu->gprs[ARM_PC] += WORD_SIZE_THUMB;
	uint8_t rd = arg & 7u;
	uint8_t rm = (arg >> 3) & 7u;
	int32_t src = cpu->gprs[rm];
	int32_t d;
	if (arg & 0x80u) {
		cpu->cpsr.c = ((uint32_t) src >> 7) & 1u;
		d = (arg & 0x40u) ? (int32_t) (int8_t) src : (int32_t) (uint8_t) src;
	} else {
		cpu->cpsr.c = ((uint32_t) src >> 15) & 1u;
		d = (arg & 0x40u) ? (int32_t) (int16_t) src : (int32_t) (uint16_t) src;
	}
	cpu->gprs[rd] = d;
	cpu->cpsr.n = ARM_SIGN(d);
	cpu->cpsr.z = !d;
	cpu->cycles += 2 * (1 + (int32_t) cpu->memory.activeSeqCycles16);
}

// arg = (literal_addr & 0x0FFFFFFCu) | (rd[2:0] << 28)
static BC_HOT void bc_thumb_ldr_pc(struct ARMCore* cpu, unsigned arg) {
	int cur = 1 + (int) cpu->memory.activeSeqCycles16;
	uint8_t rd = (uint8_t) (arg >> 28);
	uint32_t addr = arg & 0x0FFFFFFCu;
	cpu->gprs[rd] = (int32_t) cpu->memory.load32(cpu, addr, &cur);
	cur += (int) cpu->memory.activeNonseqCycles16 - (int) cpu->memory.activeSeqCycles16;
	cpu->cycles += cur;
}

static inline uint32_t bc_hash(uint32_t pc, enum ExecutionMode mode) {
	uint32_t x = (pc >> 1) ^ (pc >> 12) ^ ((uint32_t) mode << 9);
	return x & BC_SET_MASK;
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
	if ((op & 0xF000u) == 0xD000u) {
		return true;
	}
	if ((op & 0xF800u) == 0xE000u) {
		return true;
	}
	if ((op & 0xF800u) == 0xF800u) {
		return true;
	}
	if ((op & 0xFF00u) == 0x4700u) {
		return true;
	}
	if ((op & 0xFC00u) == 0x4400u && (op & 0x0087u) == 0x0087u) {
		return true;
	}
	if ((op & 0xFF00u) == 0xBD00u) {
		return true;
	}
	if ((op & 0xFF00u) == 0xBE00u) {
		return true;
	}
	return false;
}

static inline bool bc_arm_ends_block(uint32_t op) {
	if ((op & 0x0E000000u) == 0x0A000000u) {
		return true;
	}
	if ((op & 0x0FFFFFD0u) == 0x012FFF10u) {
		return true;
	}
	if ((op & 0x0F000000u) == 0x0F000000u) {
		return true;
	}
	if ((op & 0x0E108000u) == 0x08108000u) {
		return true;
	}
	if ((op & 0x0C10F000u) == 0x0410F000u) {
		return true;
	}
	if ((op & 0x0C00F000u) == 0x0000F000u) {
		return true;
	}
	if ((op & 0x0FB00000u) == 0x01200000u || (op & 0x0FB00000u) == 0x03200000u) {
		return true;
	}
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

static bool bc_ensure_alloc(void) {
	if (s_bc.pool && s_bc.table && s_bc.mru) {
		return true;
	}
#ifdef MGBA_STANDALONE
	s_bc.pool = (ARMBlockInsn*) heap_caps_calloc(BC_POOL_CAP, sizeof(ARMBlockInsn), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
	s_bc.table = (ARMBlockHeader*) heap_caps_calloc(BC_SETS * BC_WAYS, sizeof(ARMBlockHeader), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
	s_bc.mru = (uint8_t*) heap_caps_calloc(BC_SETS, sizeof(uint8_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
	s_bc.pool = (ARMBlockInsn*) calloc(BC_POOL_CAP, sizeof(ARMBlockInsn));
	s_bc.table = (ARMBlockHeader*) calloc(BC_SETS * BC_WAYS, sizeof(ARMBlockHeader));
	s_bc.mru = (uint8_t*) calloc(BC_SETS, sizeof(uint8_t));
#endif
	if (s_bc.wram_epoch == 0) {
		s_bc.wram_epoch = 1;
	}
	return s_bc.pool && s_bc.table && s_bc.mru;
}

void ARMBlockCacheFlush(void) {
	if (s_bc.table) {
		memset(s_bc.table, 0, BC_SETS * BC_WAYS * sizeof(ARMBlockHeader));
	}
	if (s_bc.mru) {
		memset(s_bc.mru, 0, BC_SETS * sizeof(uint8_t));
	}
	memset(g_arm_bc_wram_pages, 0, sizeof(g_arm_bc_wram_pages));
	s_bc.pool_used = 0;
	s_bc.wram_epoch = 1;
}

void ARMBlockCacheInvalidateWRAM(void) {
	++s_bc.wram_epoch;
	if (s_bc.wram_epoch == 0) {
		ARMBlockCacheFlush();
		return;
	}
	memset(g_arm_bc_wram_pages, 0, sizeof(g_arm_bc_wram_pages));
}

static inline void bc_encode_thumb(ARMBlockInsn* out, uint16_t op, uint32_t cur_pc) {
	if ((op & 0xF800u) == 0xE000u) {
		int16_t simm = (int16_t) ((op & 0x07FFu) << 5);
		uint32_t target = (cur_pc + 4u) + (uint32_t) ((int32_t) simm >> 4);
		out->fn = (void*) bc_thumb_b;
		out->arg = target & 0x0FFFFFFEu;
		return;
	}
	if ((op & 0xF000u) == 0xD000u) {
		uint8_t cond = (op >> 8) & 0xFu;
		if (cond < 14u) {
			int8_t simm = (int8_t) (op & 0xFFu);
			uint32_t target = (cur_pc + 4u) + (uint32_t) ((int32_t) simm << 1);
			out->fn = (void*) bc_thumb_bcc;
			out->arg = (target & 0x0FFFFFFEu) | ((uint32_t) cond << 28);
			return;
		}
	}
	if ((op & 0xF800u) == 0x4800u) {
		uint32_t addr = ((cur_pc + 4u) & ~3u) + ((uint32_t) (op & 0xFFu) << 2);
		out->fn = (void*) bc_thumb_ldr_pc;
		out->arg = (addr & 0x0FFFFFFCu) | (((uint32_t) ((op >> 8) & 7u)) << 28);
		return;
	}
	out->fn = (void*) _thumbTable[op >> 6];
	out->arg = op;
}

static inline bool bc_try_fuse_thumb(ARMBlockInsn* prev, uint16_t prev_op, uint16_t curr_op) {
	// Superinstruction 1: CMP Rd, #imm8 + B<cond>
	if ((prev_op & 0xF800u) == 0x2800u && (curr_op & 0xF000u) == 0xD000u) {
		uint8_t cond = (curr_op >> 8) & 0xFu;
		if (cond < 14u) {
			uint32_t rd = (prev_op >> 8) & 7u;
			uint32_t imm8 = prev_op & 0xFFu;
			uint32_t simm8 = curr_op & 0xFFu;
			prev->fn = (void*) bc_thumb_cmp_imm_bcc;
			prev->arg = rd | ((uint32_t) cond << 3) | (imm8 << 7) | (simm8 << 15);
			return true;
		}
	}
	// Superinstruction 2: CMP Rn, Rm + B<cond>
	if ((prev_op & 0xFFC0u) == 0x4280u && (curr_op & 0xF000u) == 0xD000u) {
		uint8_t cond = (curr_op >> 8) & 0xFu;
		if (cond < 14u) {
			uint32_t rd = prev_op & 7u;
			uint32_t rm = (prev_op >> 3) & 7u;
			uint32_t simm8 = curr_op & 0xFFu;
			prev->fn = (void*) bc_thumb_cmp_reg_bcc;
			prev->arg = rd | (rm << 3) | ((uint32_t) cond << 6) | (simm8 << 10);
			return true;
		}
	}
	// Superinstruction 3: LSL Rd, Rm, #16/#24 + ASR/LSR Rd, Rd, #16/#24
	if ((prev_op & 0xF800u) == 0x0000u &&
	    ((curr_op & 0xF800u) == 0x0800u || (curr_op & 0xF800u) == 0x1000u)) {
		uint32_t imm1 = (prev_op >> 6) & 0x1Fu;
		uint32_t imm2 = (curr_op >> 6) & 0x1Fu;
		uint32_t rd1 = prev_op & 7u;
		uint32_t rd2 = curr_op & 7u;
		uint32_t rn2 = (curr_op >> 3) & 7u;
		if (rd1 == rd2 && rd1 == rn2 && imm1 == imm2 && (imm1 == 16u || imm1 == 24u)) {
			uint32_t rm_src = (prev_op >> 3) & 7u;
			uint32_t is_signed = ((curr_op & 0xF800u) == 0x1000u) ? 1u : 0u;
			uint32_t is_byte = (imm1 == 24u) ? 1u : 0u;
			prev->fn = (void*) bc_thumb_extend;
			prev->arg = rd1 | (rm_src << 3) | (is_signed << 6) | (is_byte << 7);
			return true;
		}
	}
	return false;
}

static const ARMBlockHeader* bc_build_block(struct ARMCore* cpu, uint32_t start_pc, enum ExecutionMode mode) {
	uint32_t region = start_pc >> 24;
	if (!bc_is_cacheable_region(region)) {
		return NULL;
	}

	cpu->memory.setActiveRegion(cpu, start_pc, false);
	if (!cpu->memory.activeMask) {
		return NULL;
	}

	if (!bc_ensure_alloc()) {
		return NULL;
	}

	if (s_bc.pool_used + BC_MAX_BLOCK_LEN > BC_POOL_CAP) {
		memset(s_bc.table, 0, BC_SETS * BC_WAYS * sizeof(ARMBlockHeader));
		memset(s_bc.mru, 0, BC_SETS * sizeof(uint8_t));
		memset(g_arm_bc_wram_pages, 0, sizeof(g_arm_bc_wram_pages));
		s_bc.pool_used = 0;
	}

	uint16_t offset = (uint16_t) s_bc.pool_used;
	uint32_t step = (mode == MODE_THUMB) ? WORD_SIZE_THUMB : WORD_SIZE_ARM;
	uint32_t active_mask = cpu->memory.activeMask;
	uint32_t count = 0;
	uint32_t raw_insns = 0;
	uint16_t prev_op = 0;
	bool prev_fusible = false;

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
			++raw_insns;
			if (prev_fusible && bc_try_fuse_thumb(&s_bc.pool[offset + count - 1u], prev_op, op)) {
				prev_fusible = false;
				if (bc_thumb_ends_block(op)) {
					break;
				}
				continue;
			}
			bc_encode_thumb(&s_bc.pool[offset + count], op, cur_pc);
			++count;
			prev_op = op;
			prev_fusible = true;
			if (bc_thumb_ends_block(op)) {
				break;
			}
		} else {
			uint32_t op;
			LOAD_32(op, cur_pc & active_mask, cpu->memory.activeRegion);
			s_bc.pool[offset + count].fn = (void*) _armTable[((op >> 16) & 0xFF0u) | ((op >> 4) & 0x00Fu)];
			s_bc.pool[offset + count].arg = op;
			++count;
			++raw_insns;
			if (bc_arm_ends_block(op)) {
				break;
			}
		}
	}

	if (count == 0) {
		return NULL;
	}

	s_bc.pool_used += count;
	bool is_wram = bc_is_wram_region(region);
	if (is_wram) {
		bc_mark_wram_pages(start_pc, raw_insns * step);
	}

	uint32_t set = bc_hash(start_pc, mode);
	ARMBlockHeader* way0 = &s_bc.table[set * BC_WAYS];
	ARMBlockHeader* way1 = way0 + 1;
	uint32_t victim;
	if (way0->count == 0 || (way0->is_wram && way0->epoch != s_bc.wram_epoch)) {
		victim = 0;
	} else if (way1->count == 0 || (way1->is_wram && way1->epoch != s_bc.wram_epoch)) {
		victim = 1;
	} else {
		victim = s_bc.mru[set] ^ 1u;
	}
	s_bc.mru[set] = (uint8_t) victim;
	ARMBlockHeader* hdr = &way0[victim];
	hdr->tag = (start_pc & ~1u) | (uint32_t) mode;
	hdr->epoch = is_wram ? s_bc.wram_epoch : 0u;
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

		uint32_t set = bc_hash(start_pc, mode);
		const ARMBlockHeader* hdr = NULL;
		if (__builtin_expect(s_bc.table != NULL, 1)) {
			const ARMBlockHeader* way0 = &s_bc.table[set * BC_WAYS];
			if (way0->count != 0 && way0->tag == tag && (!way0->is_wram || way0->epoch == s_bc.wram_epoch)) {
				hdr = way0;
				s_bc.mru[set] = 0;
			} else {
				const ARMBlockHeader* way1 = way0 + 1;
				if (way1->count != 0 && way1->tag == tag && (!way1->is_wram || way1->epoch == s_bc.wram_epoch)) {
					hdr = way1;
					s_bc.mru[set] = 1;
				}
			}
		}

		if (__builtin_expect(!hdr, 0)) {
			hdr = bc_build_block(cpu, start_pc, mode);
			if (__builtin_expect(!hdr, 0)) {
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

		const ARMBlockInsn* insns = &s_bc.pool[hdr->offset];
		uint32_t count = hdr->count;

		if (mode == MODE_THUMB) {
			for (uint32_t i = 0; i < count; ++i) {
				cpu->gprs[ARM_PC] += WORD_SIZE_THUMB;
				((ThumbInstruction) insns[i].fn)(cpu, insns[i].arg);
				if (cpu->cycles >= cpu->nextEvent) {
					goto exit_loop;
				}
			}
		} else {
			for (uint32_t i = 0; i < count; ++i) {
				uint32_t op = insns[i].arg;
				cpu->gprs[ARM_PC] += WORD_SIZE_ARM;
				unsigned cond = op >> 28;
				if (cond != 0xEu) {
					if (!bc_check_cond(cpu, (uint8_t) cond)) {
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
