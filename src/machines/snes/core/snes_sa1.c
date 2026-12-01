#include "rm_snes_config.h"  /* Retro_Metro: build settings, see that file */
/* This file is part of Snes9x. See LICENSE file. */

#include <string.h>

#include "snes9x.h"
#include "ppu.h"
#include "cpuexec.h"

#include "sa1.h"

/* Pico port: dedicated 64 KB char-conversion scratch buffer (see sa1.h).
 * Allocated in SA1ROMMap (memmap.c). Replaces Memory.ROM[MAX_ROM_SIZE-0x10000]. */
uint8_t* SA1CharDMABuffer = NULL;

static void S9xSA1CharConv2(void);
static void S9xSA1DMA(void);
static void S9xSA1ReadVariableLengthData(bool inc, bool no_shift);

/* Retro_Metro: the SA-1 speed-up table from snes9x2005's ApplyROMFixes
 * (memmap.c), of which this port kept only Super Mario RPG. Each game's
 * SA-1 spends its idle time in a loop polling one or two bytes for the main
 * CPU; at WaitAddress (that loop's branch target) the SA-1 stops
 * (CPUShutdown in the SA-1 core) until the main CPU writes a WaitByteAddress
 * (snes_getset.c). Without it Kirby Super Star ran at 12 frames/s, the
 * SA-1 polling 58% of the time (DEVNOTES #67). */
typedef struct
{
   const char* id;     /* ROM ID, compared for its length */
   uint32_t    wait;   /* SA-1 address of the wait loop */
   char        area1;  /* 'F': FillRAM, 'S': SRAM, 0: none */
   uint16_t    off1;
   char        area2;
   uint16_t    off2;
} SA1SpeedHack;

static const SA1SpeedHack SA1_SPEED_HACKS[] =
{
   {"ZBPJ", 0x0093f1, 'F', 0x304a, 0, 0},       /* Itoi Shigesato no Bass Tsuri No.1 (J) */
   {"AEVJ", 0x0ed18d, 'F', 0x3000, 0, 0},       /* Daisenryaku Expert WWII (J) */
   {"A2DJ", 0x008b62, 0, 0, 0, 0},              /* Derby Jockey 2 (J) */
   {"AZIJ", 0x008083, 'F', 0x3020, 0, 0},       /* Dragon Ball Z - Hyper Dimension (J) */
   {"ZX3J", 0x0087f2, 'F', 0x30c4, 0, 0},       /* SD Gundam G NEXT (J) */
   {"AARJ", 0xc1f85a, 'S', 0x0c64, 'S', 0x0c66}, /* Shougi no Hanamichi (J) */
   {"A23J", 0xc25037, 'S', 0x0c06, 'S', 0x0c08}, /* Katou Hifumi Kudan Shougi Shingiryu (J) */
   {"AIIJ", 0xc100be, 'S', 0x1002, 'S', 0x1004}, /* Taikyoku Igo - Idaten (J) */
   {"AITJ", 0x0080b7, 0, 0, 0, 0},              /* Takemiya Masaki Kudan no Igo Taishou (J) */
   {"AJ6J", 0xc0f74a, 0, 0, 0, 0},              /* J. League '96 Dream Stadium (J) */
   {"AJUJ", 0x00d926, 0, 0, 0, 0},              /* Jumpin' Derby (J) */
   {"AKAJ", 0x00f070, 0, 0, 0, 0},              /* Kakinoki Shougi (J) */
   {"AFJJ", 0x0082d4, 'S', 0x72a4, 0, 0},       /* Hoshi no Kirby 3 (J) */
   {"AFJE", 0x0082d4, 'S', 0x72a4, 0, 0},       /* Kirby's Dream Land 3 (U) */
   {"AKFJ", 0x008c93, 'F', 0x300a, 'F', 0x300e}, /* Hoshi no Kirby - Super Deluxe (J) */
   {"AKFE", 0x008cb8, 'F', 0x300a, 'F', 0x300e}, /* Kirby Super Star (U) */
   {"ARWJ", 0xc0816f, 'F', 0x3000, 0, 0},       /* Super Mario RPG (J) */
   {"ARWE", 0xc0816f, 'F', 0x3000, 0, 0},       /* Super Mario RPG (U) */
   {"AVRJ", 0x0085f2, 'F', 0x3024, 0, 0},       /* Marvelous (J) */
   {"AO3J", 0x00dddb, 'F', 0x37b4, 0, 0},       /* Harukanaru Augusta 3 - Masters New (J) */
   {"AJOJ", 0x8084e5, 0, 0, 0, 0},              /* Jikkyou Oshaberi Parodius (J) */
   {"APBJ", 0x00857a, 0, 0, 0, 0},              /* Super Bomberman - Panic Bomber W (J) */
   {"AONJ", 0x00df33, 'F', 0x37b4, 0, 0},       /* Pebble Beach no Hatou New (J) */
   {"AEPE", 0x003700, 'F', 0x3102, 0, 0},       /* PGA European Tour (U) */
   {"A3GE", 0x003700, 'F', 0x3102, 0, 0},       /* PGA Tour 96 (U) */
   {"A4RE", 0x009899, 'F', 0x3000, 0, 0},       /* Power Rangers Zeo - Battle Racers (U) */
   {"AGFJ", 0x0181bc, 0, 0, 0, 0},              /* SD F-1 Grand Prix (J) */
   {"ASYJ", 0x00f2cc, 'S', 0x7ffe, 'S', 0x7ffc}, /* Saikousoku Shikou Shougi Mahjong (J) */
   {"AX2J", 0x00d675, 0, 0, 0, 0},              /* Shougi Saikyou II (J) */
   {"A4WJ", 0xc048be, 0, 0, 0, 0},              /* Mini Yonku Shining Scorpion (J) */
   {"AHJJ", 0xc1002a, 'S', 0x0806, 'S', 0x0808}, /* Shin Shougi Club (J) */
   {"AMSJ", 0x00cd6a, 0, 0, 0, 0},              /* Shougi Saikyou (J) */
   {"IL",   0x008549, 0, 0, 0, 0},              /* Habu Meijin no Omoshiro Shougi (J) */
   {"ALXJ", 0x00ec9c, 'F', 0x3072, 0, 0},       /* Masoukishin (J) */
   {"A3IJ", 0x00f669, 0, 0, 0, 0},              /* Super Shogi 3 (J) */
};

static uint8_t* SA1HackByte(char area, uint16_t off)
{
   if (area == 'F') return Memory.FillRAM + off;
   if (area == 'S') return Memory.SRAM + off;
   return NULL;
}

static void SA1SpeedHacks(void)
{
   size_t i;
   for (i = 0; i < sizeof(SA1_SPEED_HACKS) / sizeof(SA1_SPEED_HACKS[0]); i++)
   {
      const SA1SpeedHack* h = &SA1_SPEED_HACKS[i];
      if (strncmp(Memory.ROMId, h->id, strlen(h->id)) != 0)
         continue;
      SA1.WaitAddress = SA1.Map[h->wait >> MEMMAP_SHIFT] + (h->wait & 0xffff);
      SA1.WaitByteAddress1 = SA1HackByte(h->area1, h->off1);
      SA1.WaitByteAddress2 = SA1HackByte(h->area2, h->off2);
      return;
   }
}

void S9xSA1Init()
{
   SA1.NMIActive = false;
   SA1.IRQActive = 0;
   SA1.WaitingForInterrupt = false;
   SA1.Waiting = false;
   SA1.Flags = 0;
   SA1.Executing = false;
   SA1.Cycles = CPU.Cycles * 3;
   SA1.MemSpeed = ONE_CYCLE;
   SA1.MemSpeedx2 = ONE_CYCLE * 2;
   SA1.WaitAddress = NULL;
   SA1.WaitByteAddress1 = NULL;
   SA1.WaitByteAddress2 = NULL;
   SA1.WaitCounter = 0;
   SA1SpeedHacks();
   memset(&Memory.FillRAM [0x2200], 0, 0x200);
   Memory.FillRAM [0x2200] = 0x20;
   Memory.FillRAM [0x2220] = 0x00;
   Memory.FillRAM [0x2221] = 0x01;
   Memory.FillRAM [0x2222] = 0x02;
   Memory.FillRAM [0x2223] = 0x03;
   Memory.FillRAM [0x2228] = 0xff;
   SA1.op1 = 0;
   SA1.op2 = 0;
   SA1.arithmetic_op = 0;
   SA1.sum = 0;
   SA1.overflow = false;
   SA1.S9xOpcodes = NULL;
}

void S9xSA1Reset()
{
   SA1.Registers.PB = 0;
   SA1.Registers.PC = Memory.FillRAM [0x2203] | (Memory.FillRAM [0x2204] << 8);
   SA1.Registers.D.W = 0;
   SA1.Registers.DB = 0;
   SA1.Registers.SH = 1;
   SA1.Registers.SL = 0xFF;
   SA1.Registers.XH = 0;
   SA1.Registers.YH = 0;
   SA1.Registers.P.W = 0;

   SA1.ShiftedPB = 0;
   SA1.ShiftedDB = 0;
   SA1SetFlags(MemoryFlag | IndexFlag | IRQ | Emulation);
   SA1ClearFlags(Decimal);

   SA1.WaitingForInterrupt = false;
   SA1.PC = NULL;
   SA1.PCBase = NULL;
   S9xSA1SetPCBase(SA1.Registers.PC);
   SA1.S9xOpcodes = S9xSA1OpcodesM1X1;

   S9xSA1UnpackStatus();
   S9xSA1FixCycles();
   SA1.Executing = true;
   SA1.BWRAM = Memory.SRAM;
   Memory.FillRAM [0x2225] = 0;
}

void S9xSA1SetBWRAMMemMap(uint8_t val)
{
   int32_t c;

   if (val & 0x80)
   {
      for (c = 0; c < 0x400; c += 16)
      {
         SA1.Map [c + 6] = SA1.Map [c + 0x806] = (uint8_t*) MAP_BWRAM_BITMAP2;
         SA1.Map [c + 7] = SA1.Map [c + 0x807] = (uint8_t*) MAP_BWRAM_BITMAP2;
         SA1.WriteMap [c + 6] = SA1.WriteMap [c + 0x806] = (uint8_t*) MAP_BWRAM_BITMAP2;
         SA1.WriteMap [c + 7] = SA1.WriteMap [c + 0x807] = (uint8_t*) MAP_BWRAM_BITMAP2;
      }
      SA1.BWRAM = Memory.SRAM + (val & 0x7f) * 0x2000 / 4;
   }
   else
   {
      for (c = 0; c < 0x400; c += 16)
      {
         SA1.Map [c + 6] = SA1.Map [c + 0x806] = (uint8_t*) MAP_BWRAM;
         SA1.Map [c + 7] = SA1.Map [c + 0x807] = (uint8_t*) MAP_BWRAM;
         SA1.WriteMap [c + 6] = SA1.WriteMap [c + 0x806] = (uint8_t*) MAP_BWRAM;
         SA1.WriteMap [c + 7] = SA1.WriteMap [c + 0x807] = (uint8_t*) MAP_BWRAM;
      }
      SA1.BWRAM = Memory.SRAM + (val & 7) * 0x2000;
   }
}

void S9xFixSA1AfterSnapshotLoad()
{
   SA1.ShiftedPB = (uint32_t) SA1.Registers.PB << 16;
   SA1.ShiftedDB = (uint32_t) SA1.Registers.DB << 16;

   S9xSA1SetPCBase(SA1.ShiftedPB + SA1.Registers.PC);
   S9xSA1UnpackStatus();
   S9xSA1FixCycles();
   SA1.VirtualBitmapFormat = (Memory.FillRAM [0x223f] & 0x80) ? 2 : 4;
   Memory.BWRAM = Memory.SRAM + (Memory.FillRAM [0x2224] & 7) * 0x2000;
   S9xSA1SetBWRAMMemMap(Memory.FillRAM [0x2225]);

   SA1.Waiting = (Memory.FillRAM [0x2200] & 0x60) != 0;
   SA1.Executing = !SA1.Waiting;
   SA1.Cycles = CPU.Cycles * 3;
}

uint8_t S9xSA1GetByte(uint32_t address)
{
   uint8_t* GetAddress = SA1.Map [(address >> MEMMAP_SHIFT) & MEMMAP_MASK];
   if (GetAddress >= (uint8_t*) MAP_LAST)
   {
      SA1.Cycles += SA1.MemSpeed;
      return GetAddress[address & 0xffff];
   }

   switch ((intptr_t) GetAddress)
   {
   case MAP_PPU:
      SA1.Cycles += ONE_CYCLE;
      return S9xGetSA1(address & 0xffff);
   case MAP_LOROM_SRAM:
   case MAP_SA1RAM:
      SA1.Cycles += TWO_CYCLES;
      return Memory.SRAM[address & 0xffff];
   case MAP_BWRAM:
      SA1.Cycles += TWO_CYCLES;
      return SA1.BWRAM[(address & 0x7fff) - 0x6000];
   case MAP_BWRAM_BITMAP:
      SA1.Cycles += TWO_CYCLES;
      address -= 0x600000;
      if (SA1.VirtualBitmapFormat == 2)
         return (Memory.SRAM [(address >> 2) & 0xffff] >> ((address & 3) << 1)) & 3;
      else
         return (Memory.SRAM [(address >> 1) & 0xffff] >> ((address & 1) << 2)) & 15;
   case MAP_BWRAM_BITMAP2:
      SA1.Cycles += TWO_CYCLES;
      address = (address & 0xffff) - 0x6000;
      if (SA1.VirtualBitmapFormat == 2)
         return (SA1.BWRAM [(address >> 2) & 0xffff] >> ((address & 3) << 1)) & 3;
      else
         return (SA1.BWRAM [(address >> 1) & 0xffff] >> ((address & 1) << 2)) & 15;
   default:
      SA1.Cycles += ONE_CYCLE;
      return OpenBus;
   }
}

uint16_t S9xSA1GetWord(uint32_t address)
{
   OpenBus = S9xSA1GetByte(address);
   return OpenBus | (S9xSA1GetByte(address + 1) << 8);
}

void S9xSA1SetByte(uint8_t byte, uint32_t address)
{
   uint8_t* SetAddress = SA1.WriteMap [(address >> MEMMAP_SHIFT) & MEMMAP_MASK];

   if (SetAddress >= (uint8_t*) MAP_LAST)
   {
      SetAddress[address & 0xffff] = byte;
      return;
   }

   switch ((intptr_t) SetAddress)
   {
   case MAP_PPU:
      S9xSetSA1(byte, address & 0xffff);
      return;
   case MAP_SA1RAM:
   case MAP_LOROM_SRAM:
      Memory.SRAM[address & 0xffff] = byte;
      return;
   case MAP_BWRAM:
      SA1.BWRAM[(address & 0x7fff) - 0x6000] = byte;
      return;
   case MAP_BWRAM_BITMAP:
      address -= 0x600000;
      if (SA1.VirtualBitmapFormat == 2)
      {
         uint8_t* ptr = &Memory.SRAM [(address >> 2) & 0xffff];
         *ptr &= ~(3 << ((address & 3) << 1));
         *ptr |= (byte & 3) << ((address & 3) << 1);
      }
      else
      {
         uint8_t* ptr = &Memory.SRAM [(address >> 1) & 0xffff];
         *ptr &= ~(15 << ((address & 1) << 2));
         *ptr |= (byte & 15) << ((address & 1) << 2);
      }
      break;
   case MAP_BWRAM_BITMAP2:
      address = (address & 0xffff) - 0x6000;
      if (SA1.VirtualBitmapFormat == 2)
      {
         uint8_t* ptr = &SA1.BWRAM[(address >> 2) & 0xffff];
         *ptr &= ~(3 << ((address & 3) << 1));
         *ptr |= (byte & 3) << ((address & 3) << 1);
      }
      else
      {
         uint8_t* ptr = &SA1.BWRAM [(address >> 1) & 0xffff];
         *ptr &= ~(15 << ((address & 1) << 2));
         *ptr |= (byte & 15) << ((address & 1) << 2);
      }
   }
}

void S9xSA1SetWord(uint16_t Word, uint32_t address)
{
   S9xSA1SetByte((uint8_t) Word, address);
   S9xSA1SetByte((uint8_t)(Word >> 8), address + 1);
}

void S9xSA1SetPCBase(uint32_t address)
{
   SA1.MemSpeed = ONE_CYCLE;
   if ((address & 0xc00000) == 0x400000 ||
       (address & 0x40e000) == 0x6000)
      SA1.MemSpeed = TWO_CYCLES;
   SA1.MemSpeedx2 = SA1.MemSpeed << 1;

   uint8_t* GetAddress = SA1.Map [(address >> MEMMAP_SHIFT) & MEMMAP_MASK];
   if (GetAddress >= (uint8_t*) MAP_LAST)
   {
      SA1.PCBase = GetAddress;
      SA1.PC = GetAddress + (address & 0xffff);
      return;
   }

   switch ((intptr_t) GetAddress)
   {
   case MAP_PPU:
      SA1.PCBase = Memory.FillRAM - 0x2000;
      break;
   case MAP_CPU:
      SA1.PCBase = Memory.FillRAM - 0x4000;
      break;
   case MAP_DSP:
      SA1.PCBase = Memory.FillRAM - 0x6000;
      break;
   case MAP_SA1RAM:
   case MAP_LOROM_SRAM:
      SA1.PCBase = Memory.SRAM;
      break;
   case MAP_BWRAM:
      SA1.PCBase = SA1.BWRAM - 0x6000;
      break;
   case MAP_HIROM_SRAM:
      SA1.PCBase = Memory.SRAM - 0x6000;
      break;
   default:
      SA1.PCBase = Memory.RAM;
      break;
   }

   SA1.PC = SA1.PCBase + (address & 0xffff);
}

void S9xSetSA1MemMap(uint32_t which1, uint8_t map)
{
   int32_t c;
   int32_t i;
   int32_t start = which1 * 0x100 + 0xc00;
   int32_t start2 = which1 * 0x200;
   uint8_t* block;

   if (which1 >= 2)
      start2 += 0x400;

   for (c = 0; c < 0x100; c += 16)
   {
      block = &Memory.ROM [(map & 7) * 0x100000 + (c << 12)];
      for (i = c; i < c + 16; i++)
         Memory.Map [start + i] = SA1.Map [start + i] = block;
   }

   for (c = 0; c < 0x200; c += 16)
   {
      /* Code from Snes9x 1.54.1 - This allows Super Mario World VLDC 9 hack to load.
         Conversion to int is needed here - map is promoted but which1 is not */
      int32_t offset = (((map & 0x80) ? map : which1) & 7) * 0x100000 + (c << 11) - 0x8000;
      block = &Memory.ROM [offset];
      for (i = c + 8; i < c + 16; i++)
         Memory.Map [start2 + i] = SA1.Map [start2 + i] = block;
   }
}

uint8_t S9xGetSA1(uint32_t address)
{
   switch (address)
   {
   case 0x2300:
      return (Memory.FillRAM[0x2209] & 0x5f) | (Memory.FillRAM[0x2300] & 0xa0);
   case 0x2301:
      return (Memory.FillRAM[0x2200] & 0x0f) | (Memory.FillRAM[0x2301] & 0xf0);
   case 0x2306:
      return (uint8_t) SA1.sum;
   case 0x2307:
      return (uint8_t) (SA1.sum >>  8);
   case 0x2308:
      return (uint8_t) (SA1.sum >> 16);
   case 0x2309:
      return (uint8_t) (SA1.sum >> 24);
   case 0x230a:
      return (uint8_t) (SA1.sum >> 32);
   case 0x230b:
      return SA1.overflow ? 0x80 : 0;
   case 0x230c:
      return Memory.FillRAM[0x230c];
   case 0x230d:
   {
      uint8_t byte = Memory.FillRAM[0x230d];

      if (Memory.FillRAM[0x2258] & 0x80)
         S9xSA1ReadVariableLengthData(true, false);
      return byte;
   }
   case 0x230e: /* version code register */
      return 0x01;
   default:
      break;
   }

   return Memory.FillRAM[address];
}

void S9xSetSA1(uint8_t byte, uint32_t address)
{
   if (address < 0x2200 || address > 0x22ff)
      return;

   switch (address)
   {
   case 0x2200:
      SA1.Waiting = (byte & 0x60) != 0;

      if (!(byte & 0x20) && (Memory.FillRAM[0x2200] & 0x20))
         S9xSA1Reset();
      if (byte & 0x80)
      {
         Memory.FillRAM[0x2301] |= 0x80;
         if (Memory.FillRAM[0x220a] & 0x80)
         {
            Memory.FillRAM[0x220b] &= ~0x80;
            SA1.Flags |= IRQ_PENDING_FLAG;
            SA1.IRQActive |= SNES_IRQ_SOURCE;
            SA1.Executing = !SA1.Waiting && SA1.S9xOpcodes;
         }
      }
      if (byte & 0x10)
      {
         Memory.FillRAM[0x2301] |= 0x10;
         if (Memory.FillRAM[0x220a] & 0x10)
            Memory.FillRAM[0x220b] &= ~0x10;
      }
      break;
   case 0x2201:
      if (((byte ^ Memory.FillRAM[0x2201]) & 0x80) && (Memory.FillRAM[0x2300] & byte & 0x80))
      {
         Memory.FillRAM[0x2202] &= ~0x80;
         S9xSetIRQ(SA1_IRQ_SOURCE);
      }
      if (((byte ^ Memory.FillRAM[0x2201]) & 0x20) && (Memory.FillRAM[0x2300] & byte & 0x20))
      {
         Memory.FillRAM[0x2202] &= ~0x20;
         S9xSetIRQ(SA1_DMA_IRQ_SOURCE);
      }
      break;
   case 0x2202:
      if (byte & 0x80)
      {
         Memory.FillRAM [0x2300] &= ~0x80;
         S9xClearIRQ(SA1_IRQ_SOURCE);
      }
      if (byte & 0x20)
      {
         Memory.FillRAM [0x2300] &= ~0x20;
         S9xClearIRQ(SA1_DMA_IRQ_SOURCE);
      }
      break;
   case 0x2209:
      if (byte & 0x80)
      {
         Memory.FillRAM[0x2300] |= 0x80;
         if (Memory.FillRAM[0x2201] & 0x80)
         {
            Memory.FillRAM[0x2202] &= ~0x80;
            S9xSetIRQ(SA1_IRQ_SOURCE);
         }
      }
      break;
   case 0x220a:
      if (((byte ^ Memory.FillRAM[0x220a]) & 0x80) && (Memory.FillRAM[0x2301] & byte & 0x80))
      {
         Memory.FillRAM[0x220b] &= ~0x80;
         SA1.Flags |= IRQ_PENDING_FLAG;
         SA1.IRQActive |= SNES_IRQ_SOURCE;
      }
      if (((byte ^ Memory.FillRAM[0x220a]) & 0x40) && (Memory.FillRAM[0x2301] & byte & 0x40))
      {
         Memory.FillRAM[0x220b] &= ~0x40;
         SA1.Flags |= IRQ_PENDING_FLAG;
         SA1.IRQActive |= TIMER_IRQ_SOURCE;
      }
      if (((byte ^ Memory.FillRAM[0x220a]) & 0x20) && (Memory.FillRAM[0x2301] & byte & 0x20))
      {
         Memory.FillRAM[0x220b] &= ~0x20;
         SA1.Flags |= IRQ_PENDING_FLAG;
         SA1.IRQActive |= DMA_IRQ_SOURCE;
      }
      if (((byte ^ Memory.FillRAM[0x220a]) & 0x10) && (Memory.FillRAM[0x2301] & byte & 0x10))
         Memory.FillRAM[0x220b] &= ~0x10;
      break;
   case 0x220b:
      if (byte & 0x80)
      {
         SA1.IRQActive &= ~SNES_IRQ_SOURCE;
         Memory.FillRAM [0x2301] &= ~0x80;
      }
      if (byte & 0x40)
      {
         SA1.IRQActive &= ~TIMER_IRQ_SOURCE;
         Memory.FillRAM [0x2301] &= ~0x40;
      }
      if (byte & 0x20)
      {
         SA1.IRQActive &= ~DMA_IRQ_SOURCE;
         Memory.FillRAM [0x2301] &= ~0x20;
      }
      if (byte & 0x10)
         Memory.FillRAM [0x2301] &= ~0x10;
      if (!SA1.IRQActive)
         SA1.Flags &= ~IRQ_PENDING_FLAG;
      break;
   case 0x2220:
   case 0x2221:
   case 0x2222:
   case 0x2223:
      S9xSetSA1MemMap(address - 0x2220, byte);
      break;
   case 0x2224:
      Memory.BWRAM = Memory.SRAM + (byte & 7) * 0x2000;
      break;
   case 0x2225:
      if (byte != Memory.FillRAM [address])
         S9xSA1SetBWRAMMemMap(byte);
      break;
   case 0x2231:
      if (byte & 0x80)
         SA1.in_char_dma = 0;
      break;
   case 0x2236: /* DMA destination start address (LH) */
      Memory.FillRAM[address] = byte;
      if ((Memory.FillRAM[0x2230] & 0xa4) == 0x80) /* Normal DMA to I-RAM */
         S9xSA1DMA(); /* Normal DMA to I-RAM */
      else if ((Memory.FillRAM[0x2230] & 0xb0) == 0xb0)
      {
         SA1.in_char_dma = 1;
         Memory.FillRAM[0x2300] |= 0x20;
         if (Memory.FillRAM[0x2201] & 0x20)
         {
            Memory.FillRAM[0x2202] &= ~0x20;
            S9xSetIRQ(SA1_DMA_IRQ_SOURCE);
         }
      }
      break;
   case 0x2237:
      Memory.FillRAM [address] = byte;
      if ((Memory.FillRAM [0x2230] & 0xa4) == 0x84)
         S9xSA1DMA(); /* Normal DMA to BW-RAM */
      break;
   case 0x223f:
      SA1.VirtualBitmapFormat = (byte & 0x80) ? 2 : 4;
      break;
   case 0x224f:
      Memory.FillRAM [address] = byte;
      if ((Memory.FillRAM [0x2230] & 0xb0) == 0xa0)
      {
         /* Char conversion 2 DMA enabled */
         /* memmove converted: Same malloc but constant non-overlapping addresses [Neb] */
         memcpy(SA1CharDMABuffer + (SA1.in_char_dma << 4), &Memory.FillRAM [0x2240], 16);
         SA1.in_char_dma = (SA1.in_char_dma + 1) & 7;
         if ((SA1.in_char_dma & 3) == 0)
            S9xSA1CharConv2();
      }
      break;
   case 0x2250:
      if (byte & 2)
         SA1.sum = 0;
      SA1.arithmetic_op = byte & 3;
      break;
   case 0x2251:
      SA1.op1 = (SA1.op1 & 0xff00) | byte;
      break;
   case 0x2252:
      SA1.op1 = (SA1.op1 & 0x00ff) | (byte << 8);
      break;
   case 0x2253:
      SA1.op2 = (SA1.op2 & 0xff00) | byte;
      break;
   case 0x2254:
      SA1.op2 = (SA1.op2 & 0x00ff) | (byte << 8);
      switch (SA1.arithmetic_op)
      {
      case 0: /* multiply */
         SA1.sum = (int16_t) SA1.op1 * (int16_t) SA1.op2;
         SA1.op2 = 0;
         break;
      case 1: /* divide */
         if (SA1.op2 == 0)
            SA1.sum = 0;
         else
         {
            int16_t quotient  = (int16_t) SA1.op1 / (uint16_t) SA1.op2;
            uint16_t remainder = (int16_t) SA1.op1 % (uint16_t) SA1.op2;
            SA1.sum = (remainder << 16) | quotient;
         }
         SA1.op1 = 0;
         SA1.op2 = 0;
         break;
      default: /* cumulative sum */
         SA1.sum += (int16_t) SA1.op1 * (int16_t) SA1.op2;
         SA1.overflow = (SA1.sum >= (((uint64_t) 1) << 40));
         SA1.sum &= (((uint64_t) 1) << 40) - 1;
         SA1.op2 = 0;
         break;
      }
      break;
   case 0x2258: /* Variable bit-field length/auto inc/start. */
      Memory.FillRAM[0x2258] = byte;
      S9xSA1ReadVariableLengthData(true, false);
      return;
   case 0x2259:
   case 0x225a:
   case 0x225b: /* Variable bit-field start address */
      Memory.FillRAM[address] = byte;
      SA1.variable_bit_pos = 0;
      S9xSA1ReadVariableLengthData(false, true);
      return;
   default:
      break;
   }

   Memory.FillRAM[address] = byte;
}

static void S9xSA1CharConv2(void)
{
   uint32_t dest = Memory.FillRAM[0x2235] | (Memory.FillRAM[0x2236] << 8);
   uint32_t offset = (SA1.in_char_dma & 7) ? 0 : 1;
   int32_t depthX8 = (Memory.FillRAM[0x2231] & 3) == 0 ? 64 : (Memory.FillRAM[0x2231] & 3) == 1 ? 32 : 16;
   uint8_t* p = &Memory.FillRAM[0x3000] + (dest & 0x7ff) + offset * depthX8;
   uint8_t* q = SA1CharDMABuffer + offset * 64;
   int l, b;

   switch(depthX8)
   {
      case 16:
         for (l = 0; l < 8; l++, q += 8)
         {
            for (b = 0; b < 8; b++)
            {
               uint8_t r = q[b];
               p[0] = (p[0] << 1) | ((r >> 0) & 1);
               p[1] = (p[1] << 1) | ((r >> 1) & 1);
            }
            p += 2;
         }
         break;
      case 32:
         for (l = 0; l < 8; l++, q += 8)
         {
            for (b = 0; b < 8; b++)
            {
               uint8_t r = q[b];
               p[0]  = (p[0]  << 1) | ((r >> 0) & 1);
               p[1]  = (p[1]  << 1) | ((r >> 1) & 1);
               p[16] = (p[16] << 1) | ((r >> 2) & 1);
               p[17] = (p[17] << 1) | ((r >> 3) & 1);
            }
            p += 2;
         }
         break;
      case 64:
         for (l = 0; l < 8; l++, q += 8)
         {
            for (b = 0; b < 8; b++)
            {
               uint8_t r = q[b];
               p[0]  = (p[0]  << 1) | ((r >> 0) & 1);
               p[1]  = (p[1]  << 1) | ((r >> 1) & 1);
               p[16] = (p[16] << 1) | ((r >> 2) & 1);
               p[17] = (p[17] << 1) | ((r >> 3) & 1);
               p[32] = (p[32] << 1) | ((r >> 4) & 1);
               p[33] = (p[33] << 1) | ((r >> 5) & 1);
               p[48] = (p[48] << 1) | ((r >> 6) & 1);
               p[49] = (p[49] << 1) | ((r >> 7) & 1);
            }
            p += 2;
         }
         break;
   }
}

static void S9xSA1DMA()
{
   uint32_t src = Memory.FillRAM[0x2232] | (Memory.FillRAM[0x2233] << 8) | (Memory.FillRAM[0x2234] << 16);
   uint32_t dst = Memory.FillRAM[0x2235] | (Memory.FillRAM[0x2236] << 8) | (Memory.FillRAM[0x2237] << 16);
   uint32_t len = Memory.FillRAM[0x2238] | (Memory.FillRAM[0x2239] << 8);
   uint8_t* s;
   uint8_t* d;

   switch (Memory.FillRAM [0x2230] & 3)
   {
   case 0: /* ROM */
      s = SA1.Map [(src >> MEMMAP_SHIFT) & MEMMAP_MASK];
      if (s >= (uint8_t*) MAP_LAST)
         s += (src & 0xffff);
      else
         s = Memory.ROM + (src & 0xffff);
      break;
   case 1: /* BW-RAM */
      src &= Memory.SRAMMask;
      len &= Memory.SRAMMask;
      s = Memory.SRAM + src;
      break;
   default:
      src &= 0x3ff;
      len &= 0x3ff;
      s = &Memory.FillRAM [0x3000] + src;
      break;
   }

   if (Memory.FillRAM [0x2230] & 4)
   {
      dst &= Memory.SRAMMask;
      len &= Memory.SRAMMask;
      d = Memory.SRAM + dst;
   }
   else
   {
      dst &= 0x3ff;
      len &= 0x3ff;
      d = &Memory.FillRAM [0x3000] + dst;
   }
   /* memmove required: Can overlap arbitrarily [Neb] */
   memmove(d, s, len);
   Memory.FillRAM [0x2301] |= 0x20;

   if (Memory.FillRAM [0x220a] & 0x20)
   {
      SA1.Flags |= IRQ_PENDING_FLAG;
      SA1.IRQActive |= DMA_IRQ_SOURCE;
   }
}

void S9xSA1ReadVariableLengthData(bool inc, bool no_shift)
{
   uint8_t s;
   uint32_t data;
   uint32_t addr = Memory.FillRAM[0x2259] | (Memory.FillRAM[0x225a] << 8) | (Memory.FillRAM[0x225b] << 16);
   uint8_t shift = Memory.FillRAM [0x2258] & 15;

   if (no_shift)
      shift = 0;
   else if (shift == 0)
      shift = 16;

   s = shift + SA1.variable_bit_pos;

   if (s >= 16)
   {
      addr += (s >> 4) << 1;
      s &= 15;
   }
   data = S9xSA1GetWord(addr) | (S9xSA1GetWord(addr + 2) << 16);

   data >>= s;
   Memory.FillRAM [0x230c] = (uint8_t) data;
   Memory.FillRAM [0x230d] = (uint8_t)(data >> 8);
   if (inc)
   {
      SA1.variable_bit_pos = (SA1.variable_bit_pos + shift) & 15;
      Memory.FillRAM [0x2259] = (uint8_t) addr;
      Memory.FillRAM [0x225a] = (uint8_t)(addr >> 8);
      Memory.FillRAM [0x225b] = (uint8_t)(addr >> 16);
   }
}
