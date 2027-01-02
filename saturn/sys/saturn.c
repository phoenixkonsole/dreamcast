/* The machine: memory, the order in which its parts run, and the start of a disc without a BIOS.
 *
 * The start-up code comes from Yabause (yabause.c), © Guillaume Duhamel, Theo Berkau, Andrew Church and others.
 * Part of the Saturn emulator, GPL v2 or later. */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdio.h>
#include "bios.h"
#include "cs0.h"
#include "cs2.h"
#include "memory.h"
#include "m68kcore.h"
#include "m68kc68k.h"
#include "peripheral.h"
#include "scsp.h"
#include "scu.h"
#include "sh2core.h"
#include "sh2int.h"
extern opcodefunc opcodes[0x10000]; extern fetchfunc fetchlist[0x100];
#include "smpc.h"
#include "vdp1.h"
#include "vdp2.h"
#include "yabause.h"
#include "saturn.h"
#include "disc.h"
#include "pack.h"
#ifdef PLATFORM_VIDEO
#include "video.h"
#endif

yabsys_struct yabsys;
int saturn_skip;
const char *saturn_error;

static int side_by_side, exact, long_ago = 300;       /* cycles for which both SH-2 take turns, see run_both; those after every instruction; pictures since the last time */
void YabauseStartSlave(void) {
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFFE0, 0xA55A03F1); // BCR1
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFFE4, 0xA55A00FC); // BCR2
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFFE8, 0xA55A5555); // WCR
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFFEC, 0xA55A0070); // MCR

      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFEE0, 0x0000); // ICR
      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFEE2, 0x0000); // IPRA
      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFE60, 0x0F00); // VCRWDT
      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFE62, 0x6061); // VCRA
      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFE64, 0x6263); // VCRB
      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFE66, 0x6465); // VCRC
      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFE68, 0x6600); // VCRD
      SSH2->MappedMemoryWriteWord(SSH2, 0xFFFFFEE4, 0x6869); // VCRWDT
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFFA8, 0x0000006C); // VCRDMA1
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFFA0, 0x0000006D); // VCRDMA0
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFF0C, 0x0000006E); // VCRDIV
      SSH2->MappedMemoryWriteLong(SSH2, 0xFFFFFE10, 0x00000081); // TIER

      SH2GetRegisters(SSH2, &SSH2->regs);
      SSH2->regs.R[15] = Cs2GetSlaveStackAdress();
      SSH2->regs.VBR = 0x06000400;
      SSH2->regs.PC = MSH2->MappedMemoryReadLong(MSH2, 0x06000250);
      if (MSH2->MappedMemoryReadLong(MSH2, 0x060002AC) != 0)
         SSH2->regs.R[15] = MSH2->MappedMemoryReadLong(MSH2, 0x060002AC);
      /* The menu of a demo disc leaves its own programme for this processor behind. If something else lies there by now, there is none */
      static u32 last, began[2]; const u32 at = SSH2->regs.PC & 0xFFFFC, w0 = T2ReadLong(HighWram, at), w1 = T2ReadLong(HighWram, (at + 4) & 0xFFFFC);
      if (SSH2->regs.PC && SSH2->regs.PC == last && (w0 != began[0] || w1 != began[1])) { SSH2->regs.PC = 0; MSH2->MappedMemoryWriteLong(MSH2, 0x06000250, 0); }
      last = SSH2->regs.PC; began[0] = w0; began[1] = w1;
      if (!SSH2->regs.PC) {                   /* no programme of its own: it waits, open for the first call of the other one (DonPachi) */
         SSH2->regs.SR.all = 0; SSH2->onchip.TIER = 0x81;
         SSH2->regs.PC = 0x0600060A;
      }
      SH2SetRegisters(SSH2, &SSH2->regs);

   yabsys.IsSSH2Running = 1;
   SSH2->cycles = MSH2->cycles + 400;         /* it comes through the ROM first: whoever starts it clears the word it answers in only now (World Series Baseball) */
   side_by_side = long_ago < 300 ? 4000 : 120000; exact = long_ago < 300 ? 4000 : 8000; long_ago = 0;      /* not that long for programs that do it all the time */
}

void YabauseStopSlave(void) {
   SH2Reset(SSH2);
   yabsys.IsSSH2Running = 0;
}

void YabauseSpeedySetup(void)
{
   u32 data;
   int i;

   BiosInit();

   // Set the cpu's, etc. to sane states

   // Set CD block to a sane state
   Cs2Area->reg.HIRQ = 0xFC1;
   Cs2Area->isdiskchanged = 0;
   Cs2Area->reg.CR1 = (Cs2Area->status << 8) | ((Cs2Area->options & 0xF) << 4) | (Cs2Area->repcnt & 0xF);
   Cs2Area->reg.CR2 = (Cs2Area->ctrladdr << 8) | Cs2Area->track;
   Cs2Area->reg.CR3 = (Cs2Area->index << 8) | ((Cs2Area->FAD >> 16) & 0xFF);
   Cs2Area->reg.CR4 = (u16) Cs2Area->FAD; 
   Cs2Area->satauth = 4;

   // Set Master SH2 registers accordingly
   SH2GetRegisters(MSH2, &MSH2->regs);
   for (i = 0; i < 15; i++)
      MSH2->regs.R[i] = 0x00000000;
   MSH2->regs.R[15] = 0x06002000;
   MSH2->regs.SR.all = 0x00000000;
   MSH2->regs.GBR = 0x00000000;
   MSH2->regs.VBR = 0x06000000;
   MSH2->regs.MACH = 0x00000000;
   MSH2->regs.MACL = 0x00000000;
   MSH2->regs.PR = 0x00000000;
   SH2SetRegisters(MSH2, &MSH2->regs);
   /* The console leaves the signal from the other processor open, with a vector of its own. DonPachi only puts its routine there */
   MSH2->onchip.TIER = 0x81; MSH2->onchip.IPRB = 0x0F00; MSH2->onchip.VCRA = 0x6061; MSH2->onchip.VCRB = 0x6263; MSH2->onchip.VCRC = 0x6465; MSH2->onchip.VCRD = 0x6600;

   // Set SCU registers to sane states
   ScuRegs->D1AD = ScuRegs->D2AD = 0;
   ScuRegs->D0EN = 0x101;
   ScuRegs->IST = 0x2006;
   ScuRegs->AIACK = 0x1;
   ScuRegs->ASR0 = ScuRegs->ASR1 = 0x1FF01FF0;
   ScuRegs->AREF = 0x1F;
   ScuRegs->RSEL = 0x1;

   // Set SMPC registers to sane states
   SmpcRegs->COMREG = 0x10;
   SmpcInternalVars->resd = 0;

   // Set VDP1 registers to sane states
   Vdp1Regs->EDSR = 3;
   Vdp1Regs->localX = 160;
   Vdp1Regs->localY = 112;
   Vdp1Regs->systemclipX2 = 319;
   Vdp1Regs->systemclipY2 = 223;

   // Set VDP2 registers to sane states
   memset(Vdp2Regs, 0, sizeof(Vdp2));
   Vdp2Regs->TVMD = 0x8000;
   Vdp2Regs->TVSTAT = 0x020A;
   Vdp2Regs->CYCA0L = 0x0F44;
   Vdp2Regs->CYCA0U = 0xFFFF;
   Vdp2Regs->CYCA1L = 0xFFFF;
   Vdp2Regs->CYCA1U = 0xFFFF;
   Vdp2Regs->CYCB0L = 0xFFFF;
   Vdp2Regs->CYCB0U = 0xFFFF;
   Vdp2Regs->CYCB1L = 0xFFFF;
   Vdp2Regs->CYCB1U = 0xFFFF;
   Vdp2Regs->BGON = 0x0001;
   Vdp2Regs->PNCN0 = 0x8000;
   Vdp2Regs->MPABN0 = 0x0303;
   Vdp2Regs->MPCDN0 = 0x0303;
   Vdp2Regs->ZMXN0.all = 0x00010000;
   Vdp2Regs->ZMYN0.all = 0x00010000;
   Vdp2Regs->ZMXN1.all = 0x00010000;
   Vdp2Regs->ZMYN1.all = 0x00010000;
   Vdp2Regs->BKTAL = 0x4000;
   Vdp2Regs->SPCTL = 0x0020;
   Vdp2Regs->PRINA = 0x0007;
   Vdp2Regs->CLOFEN = 0x0001;
   Vdp2Regs->COAR = 0x0200;
   Vdp2Regs->COAG = 0x0200;
   Vdp2Regs->COAB = 0x0200;
}

/* from a sector into work RAM, where the bytes of each word are the other way round */
static void load(u32 to, const u8 *from, u32 n)
{
   u32 i = 0;
   if ((to & 0xDE000001) == 0x06000000 && !((size_t)from & 1) && (to & 0xFFFFF) + n <= 0x100000)
      for (u16 *t = (u16 *)(HighWram + (to & 0xFFFFF)); i + 1 < n; i += 2) *t++ = __builtin_bswap16(*(const u16 *)(from + i));
   for (; i < n; i++) MappedMemoryWriteByteNocache(MSH2, to + i, from[i]);
}
/* Zeros, a line of the cache at a time: what was there is not read first */
static void clear(u8 *p, u32 n)
{
#ifdef __sh__
   if (!(((size_t)p | n) & 31)) {
      for (; n; n -= 32, p += 32) {
         u32 *w = (u32 *)p; register u32 zero __asm__("r0") = 0;
         __asm__ volatile("movca.l %1,@%0" : : "r"(w), "z"(zero) : "memory");
         w[1] = w[2] = w[3] = w[4] = w[5] = w[6] = w[7] = 0;
      }
      return;
   }
#endif
   memset(p, 0, n);
}

int YabauseQuickLoadGame(void)
{
   partition_struct * lgpartition;
   u8 *buffer;
   u32 addr;
   u32 size;
   u32 blocks;
   unsigned int i;
   dirrec_struct dirrec;

   Cs2Area->outconcddev = Cs2Area->filter + 0;
   Cs2Area->outconcddevnum = 0;

   // read in lba 0/FAD 150
   if ((lgpartition = Cs2ReadUnFilteredSector(150)) == NULL)
      return -1;

   // Make sure we're dealing with a saturn game
   buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

   YabauseSpeedySetup();

   if (memcmp(buffer, "SEGA SEGASATURN", 15) == 0)
   {
      // figure out how many more sectors we need to read
      size = (buffer[0xE0] << 24) |
             (buffer[0xE1] << 16) |
             (buffer[0xE2] << 8) |
              buffer[0xE3];
      blocks = size >> 11;
      if ((size % 2048) != 0) 
         blocks++;


      // Figure out where to load the first program
      addr = (buffer[0xF0] << 24) |
             (buffer[0xF1] << 16) |
             (buffer[0xF2] << 8) |
              buffer[0xF3];

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      // Copy over ip to 0x06002000
      for (i = 0; i < blocks; i++)
      {
         if ((lgpartition = Cs2ReadUnFilteredSector(150+i)) == NULL)
            return -1;

         buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

         load(0x06002000 + (i * 0x800), buffer, size >= 2048 ? 2048 : size);

         size -= 2048;

         // Free Block
         lgpartition->size = 0;
         Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
         lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
         lgpartition->numblocks = 0;
      }

      SH2WriteNotify(0x6002000, blocks<<11);

      // Ok, now that we've loaded the ip, now it's time to load the
      // First Program

      // Figure out where the first program is located
      if ((lgpartition = Cs2ReadUnFilteredSector(166)) == NULL)
         return -1;

      // Figure out root directory's location

      // Retrieve directory record's lba
      Cs2CopyDirRecord(lgpartition->block[lgpartition->numblocks - 1]->data + 0x9C, &dirrec);

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      // Now then, fetch the root directory's records
      if ((lgpartition = Cs2ReadUnFilteredSector(dirrec.lba+150)) == NULL)
         return -1;

      buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

      // Skip the first two records, read in the last one
      for (i = 0; i < 3; i++)
      {
         Cs2CopyDirRecord(buffer, &dirrec);
         buffer += dirrec.recordsize;
      }

      size = dirrec.size;
      blocks = size >> 11;
      if ((dirrec.size % 2048) != 0)
         blocks++;

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      // Copy over First Program to addr
      for (i = 0; i < blocks; i++)
      {
         if ((lgpartition = Cs2ReadUnFilteredSector(150+dirrec.lba+i)) == NULL)
            return -1;

         buffer = lgpartition->block[lgpartition->numblocks - 1]->data;

         load(addr + (i * 0x800), buffer, size >= 2048 ? 2048 : size);

         size -= 2048;

         // Free Block
         lgpartition->size = 0;
         Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
         lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
         lgpartition->numblocks = 0;
      }

      SH2WriteNotify(addr, blocks<<11);

      // Now setup SH2 registers to start executing at ip code
      SH2GetRegisters(MSH2, &MSH2->regs);
      MSH2->regs.PC = 0x06002E00;
      MSH2->regs.R[15] = Cs2GetMasterStackAdress();
      SH2SetRegisters(MSH2, &MSH2->regs);
   }
   else
   {
      // Ok, we're not. Time to bail!

      // Free Block
      lgpartition->size = 0;
      Cs2FreeBlock(lgpartition->block[lgpartition->numblocks - 1]);
      lgpartition->blocknum[lgpartition->numblocks - 1] = 0xFF;
      lgpartition->numblocks = 0;

      return -1;
   }

   return 0;
}

void YabauseChangeTiming(int freqtype) {
   // Setup all the variables related to timing

   const double freq_base = yabsys.IsPal ? 28437500.0
      : (39375000.0 / 11.0) * 8.0;  // i.e. 8 * 3.579545... = 28.636363... MHz
   const double freq_mult = (freqtype == CLKTYPE_26MHZ) ? 15.0/16.0 : 1.0;
   const double freq_shifted = (freq_base * freq_mult) * (1 << YABSYS_TIMING_BITS);
   const double usec_shifted = 1.0e6 * (1 << YABSYS_TIMING_BITS);
   const double deciline_time = yabsys.IsPal ? 1.0 /  50        / 313 / 10
                                             : 1.0 / (60/1.001) / 263 / 10;

   yabsys.DecilineCount = 0;
   yabsys.LineCount = 0;
   yabsys.CurSH2FreqType = freqtype;
   yabsys.DecilineStop = (u32) (freq_shifted * deciline_time + 0.5);
   yabsys.SH2CycleFrac = 0;
   yabsys.DecilineUsec = (u32) (usec_shifted * deciline_time + 0.5);
   yabsys.UsecFrac = 0;
}


/* ---- the machine */
void YabauseSetVideoFormat(int pal);
extern u8 *saturn_ram(void);     /* 2 MB, aligned to 1 MB: high work RAM, then low work RAM */

int saturn_init(int region, int sh2core) {
	memset(&yabsys, 0, sizeof yabsys);
	yabsys.emulatebios = 1; yabsys.usequickload = 1;
	u8 *ram = saturn_ram();
	HighWram = ram; LowWram = ram + 0x100000;
	if (!ram || SH2Init(sh2core)) return -1;
	if (!(BiosRom = T2MemoryInit(0x80000)) || !(BupRam = T1MemoryInit(0x10000))) return -1;
	/* Shining Force III (Flash Sega Saturn 23) keeps 25 things in a list for 24; the last one's
	   model then points here. On a console with its own BIOS that must come out as a model with far too many points, which
	   the game leaves out; a model of nothing at all brings it down. */
	for (int i = 0; i < 0x40; i += 4) T2WriteLong(BiosRom, 0x10000 + i, 0x4E714E71);
	FormatBackupRam(BupRam, 0x10000);
	if (CartInit(NULL, CART_NONE) || VideoInit(-1) || PerInit(-1) || Cs2Init(CART_NONE, -1, "", NULL, NULL, NULL) || ScuInit() ||
	    M68KInit(1) || ScspInit(-1) || Vdp1Init() || Vdp2Init() || SmpcInit(region = region ? region : disc.region, 1, 0)) return -1;
	MappedMemoryInit(MSH2, SSH2, NULL);
	yabsys.IsPal = region == 10 || region >= 12; yabsys.MaxLineCount = yabsys.IsPal ? 313 : 263;
	YabauseChangeTiming(CLKTYPE_26MHZ);
	SH2Reset(MSH2); YabauseStopSlave();
	Cs2Reset(); ScuReset(); ScspReset(); Vdp1Reset(); Vdp2Reset(); SmpcReset(); SH2PowerOn(MSH2);
	return YabauseQuickLoadGame();
}
/* from the beginning, with the disc that is in the drive now */
int saturn_restart(void) {
	clear(HighWram, 0x100000); clear(LowWram, 0x100000); SH2WriteNotify(0x06000000, 0x100000); SH2WriteNotify(0x00200000, 0x100000);
	clear(Vdp1Ram, 0x80000); clear(Vdp2Ram, 0x80000); memset(Vdp2ColorRam, 0, 0x1000); clear(SoundRam, 0x80000);
	M68KStop(); saturn_error = NULL;
	SmpcInternalVars->regionid = disc.region;
	YabauseSetVideoFormat(disc.region == 10 || disc.region >= 12);
	YabauseChangeTiming(CLKTYPE_26MHZ);
	SH2Reset(MSH2); YabauseStopSlave();
	Cs2Reset(); ScuReset(); ScspReset(); Vdp1Reset(); Vdp2Reset(); SmpcReset(); SH2PowerOn(MSH2);
	return YabauseQuickLoadGame();
}
void YabauseSetVideoFormat(int pal) {
	yabsys.IsPal = pal; yabsys.MaxLineCount = pal ? 313 : 263;
	Vdp2Regs->TVSTAT = (Vdp2Regs->TVSTAT & ~1) | (pal & 1);
	YabauseChangeTiming(yabsys.CurSH2FreqType);
}
void YabauseResetNoLoad(void) { }
void YabauseReset(void) { }
int saturn_saved;                  /* counts what programs write to the backup memory */
void YabFlushBackups(void) { saturn_saved++; }
u64 YabauseGetTicks(void) { return (u64)clock(); }
void yabsys_sound_reset(void) { }
void SaturnError(const char *s) { static char keep[160]; strncpy(keep, s, sizeof keep - 1); saturn_error = keep; }

/* Both processors for some cycles, one after the other. When one signals the other, that one catches up to
 * this moment first: the libraries send two signals in a row and count on both being seen. */
void FRTExec(SH2_struct *sh, u32 cycles);
void WDTExec(SH2_struct *sh, u32 cycles);
void sh2_dma_exec(SH2_struct *sh, u32 cycles);
static int slice(SH2_struct *c, u32 n) {
	if (c->cycles < n || c->NumberOfInterrupts) c->core->Exec(c, n);
	if (c->cycles < SATURN_YIELD) return 0;
	c->cycles %= SATURN_YIELD;
	return 1;
}
/* One instruction, whatever is translated */
static void single(SH2_struct *c) {
	if (c->NumberOfInterrupts && c->interrupts[c->NumberOfInterrupts - 1].level > c->regs.SR.part.I) { c->core->Exec(c, c->cycles + 1); return; }
	c->instruction = fetchlist[c->regs.PC >> 20 & 0xFF](c, c->regs.PC);
	opcodes[c->instruction](c);
}
static void run_both(u32 n) {
	/* The second one has just been started: it may read a list the first one is only about to make. In a Saturn it is there in
	 * time, by some twenty cycles, so here they take turns, first after every instruction, then
	 * after every 32 cycles (Darius II never got the first entry) */
	while (side_by_side > 0 && yabsys.IsSSH2Running && MSH2->cycles < n) {
		const u32 before = MSH2->cycles, to = before + 32 < n ? before + 32 : n;
		if (exact > 0) { SH2_struct *c = (s32)(SSH2->cycles - before) < 0 ? SSH2 : MSH2; single(c); c->cycles %= SATURN_YIELD; }
		else {                            /* the second one is always behind: as below, only in short steps */
			while (slice(MSH2, to) && MSH2->cycles < to) while (slice(SSH2, MSH2->cycles)) ;
			while (slice(SSH2, MSH2->cycles)) ;
		}
		side_by_side -= MSH2->cycles - before; exact -= MSH2->cycles - before;
	}
	while (slice(MSH2, n) && MSH2->cycles < n)
		if (yabsys.IsSSH2Running) while (slice(SSH2, MSH2->cycles)) ;
	while (slice(MSH2, n)) ;
	MSH2->cycles -= n;
	if (!yabsys.IsSSH2Running) return;
	while (slice(SSH2, n)) ;
	SSH2->cycles -= n;
}
static void timers(SH2_struct *c, u32 n) {
	FRTExec(c, n);
	if (c->wdt.isenable) WDTExec(c, n);
	if (yabsys.use_sh2_dma_timing) sh2_dma_exec(c, n);
}

/* Does anybody notice when the beam goes back? Else a line is one step instead of two. 2: only something that is started by it,
 * which is so for the whole of the picture. 3: only what the timer starts in one of the next lines, those before it can go together */
extern int vdp2_watched;
int jit_quiet_lines(void); void jit_lines_gone(int n);
static int line_told;              /* the interrupt at the end of a line is on, but the program only counts in it */
static int beam_matters(void) {
	if (vdp2_watched) return 1;
	line_told = !(ScuRegs->IMS & 4);
	if ((line_told && !jit_quiet_lines()) || (yabsys.IsSSH2Running && SSH2->regs.SR.part.I < 2) || ((ScuRegs->D0MD & 7) | 1) == 3 || ((ScuRegs->D1MD & 7) | 1) == 3 || ((ScuRegs->D2MD & 7) | 1) == 3) return 2;
	/* the timer for the lines goes off in one of them, the others do not matter. This is asked every 8 lines */
	return (ScuRegs->T1MD & 1) && !(ScuRegs->IMS & 8) && (u32)(ScuRegs->T0C - ScuRegs->timer0) <= 12 ? 3 : 0;
}
/* How much of their speed both SH-2 have, of 256. In a Saturn they wait for their memory much of the time, which is not
 * counted here. When the console cannot keep up, less of it lets time, music and picture go on as they should. */
int saturn_clock = 256; extern int scu_dsp_share;
int saturn_coarse;                 /* the console was behind a moment ago: longer steps, before the SH-2 get less of their speed */
/* The voices play in real time whatever happens. So the sound processor and its timers get the time that has really
 * passed, of 256 for a picture: music keeps its speed when pictures take longer. */
int saturn_sound = 256;
/* A line at a time, or two: both SH-2, then the rest. Shorter steps only cost time, no program relies on them. */
void saturn_frame(void) {
	extern int saturn_leave, vdp1_end_in; extern u32 vdp1_spin; void Vdp1Spin(void); static int since, caught;
	long_ago++;
	/* A program that jumps into the ROM of the console (the demo of Virtual-On does when it is over) is caught by the vectors
	 * at 06000600 and stays there. One that gets there right at the start would only do it again. */
	caught = (MSH2->regs.PC & ~0xFu) == 0x06000600 && MSH2->regs.SR.part.I == 15 ? caught + 1 : 0;
	if (++since > 900 && caught > 60) saturn_leave = 1;
	if (saturn_leave) since = caught = 0;
	if (saturn_leave) { saturn_leave = 0; if (!saturn_restart()) return; }      /* a demo has ended, back to the disc's menu */
	const u32 line = yabsys.DecilineStop / (1 << (YABSYS_TIMING_BITS - 10)) * 10;    /* cycles, 22.10 */
	const u32 usec = yabsys.DecilineUsec * 10;
	const u32 samples = yabsys.IsPal ? (u32)(44100.0 * 256 / 50 / 313) * saturn_sound : (u32)(44100.0 * 256 / 59.94 / 263) * saturn_sound;
	const u32 m68k = yabsys.IsPal ? (u32)(11289600.0 / 50 / 313 * 16) * saturn_sound >> 4 : (u32)(11289600.0 / 59.94 / 263 * 16) * saturn_sound >> 4;
	static u32 m68k_frac;
	int split = beam_matters(); if (vdp2_watched) vdp2_watched--;
	for (yabsys.LineCount = 0; yabsys.LineCount < yabsys.MaxLineCount; ) {
		/* behind and nobody looks at the beam: some lines in one go, the change between all the parts takes time too */
		const int next = yabsys.LineCount < yabsys.VBlankLineCount ? yabsys.VBlankLineCount : yabsys.MaxLineCount, behind = saturn_coarse || saturn_clock < 256;
		const int ahead = split == 3 && behind ? (int)(ScuRegs->T0C - ScuRegs->timer0) - 1 : 0;      /* so many before the one with the timer */
		int lines = 1; const int quiet = line_told && (split == 0 || split == 3) ? jit_quiet_lines() : 1000;
		if (quiet < 2) split = 2;                   /* now it does more: until the next time this is asked */
		if (behind && (!split || ahead > 0)) {
			lines = saturn_clock < 240 ? 8 : 4;
			while (lines > 1 && (yabsys.LineCount + lines > next || (split && lines > ahead) || lines > quiet)) lines >>= 1;
		}
		yabsys.SH2CycleFrac += line * lines;
		u32 all = (yabsys.SH2CycleFrac >> 11) << 1;
		yabsys.SH2CycleFrac &= 2047;
		const u32 done = all * saturn_clock >> 8;
		if (split >= 2 && behind && ahead <= 0) { Vdp2HBlankIN(); run_both(done); }      /* behind: what is started runs before the next line all the same */
		else if (split && ahead <= 0) { run_both(done - done / 10); Vdp2HBlankIN(); run_both(done / 10); }
		else {
			run_both(done); Vdp2HBlankIN();
			if (lines > 1) {                  /* nothing happens in the others: they are only counted, unless a timer waits for one */
				const int more = lines - 1, before = yabsys.LineCount;
				if ((ScuRegs->T1MD & 1) && (u32)(ScuRegs->T0C - ScuRegs->timer0 - 1) < (u32)more) for (int i = 0; i < more; i++) { Vdp2HBlankOUT(); yabsys.LineCount++; Vdp2HBlankIN(); }
				else { Vdp2HBlankOUT(); yabsys.LineCount += more; ScuRegs->timer0 += more; }
				if (line_told) jit_lines_gone(more);
				if ((before ^ yabsys.LineCount) & ~7) split = beam_matters();
			}
		}
		timers(MSH2, all); if (yabsys.IsSSH2Running) timers(SSH2, all);
		if (vdp1_spin) Vdp1Spin();
		if (vdp1_end_in && (vdp1_end_in -= vdp1_end_in > lines ? lines : vdp1_end_in) == 0) ScuSendDrawEnd();
		scu_dsp_share = 256 - (256 - saturn_clock) * 2;        /* down to 96: some keep the DSP busy all the time (Shining Force III) */
		ScuExec(all);
		Vdp2HBlankOUT();
		if (!(++yabsys.LineCount & 7)) split = beam_matters();
		if (yabsys.LineCount == yabsys.VBlankLineCount) { SmpcINTBACKEnd(); Vdp2VBlankIN(); }
		else if (yabsys.LineCount == yabsys.MaxLineCount) Vdp2VBlankOUT();
		yabsys.UsecFrac += usec * lines;
		SmpcExec(yabsys.UsecFrac >> YABSYS_TIMING_BITS);
		Cs2Exec(yabsys.UsecFrac >> YABSYS_TIMING_BITS);
		yabsys.UsecFrac &= YABSYS_TIMING_MASK;
		scsp_run(samples * lines);
		m68k_frac += m68k * lines;
		M68KExec(m68k_frac >> 8); m68k_frac &= 255;
	}
	voice_frame();
}

/* ---- save states: everything a program can see. Pictures and voices are made again from it. */
#define STATE_ID 0x31545353
static int state_io(STATE *f, int load) {
	struct { void *p; u32 n; } mem[] = {
		{ HighWram, 0x100000 }, { LowWram, 0x100000 }, { BupRam, 0x10000 }, { BiosRom, 0x1000 }, { &yabsys, sizeof yabsys },
	};
	u32 id = STATE_ID;
	if (load) { st_read(&id, 4, 1, f); if (id != STATE_ID) return -1; } else st_write(&id, 4, 1, f);
	for (int i = 0; i < 5; i++) if ((load ? st_read(mem[i].p, 1, mem[i].n, f) : st_write(mem[i].p, 1, mem[i].n, f)) != mem[i].n) return -1;
	int version, size;
#define PART(name, save, loadit) \
	if (load) { if (StateCheckRetrieveHeader(f, name, &version, &size) != 0) return -1; size_t at = f->pos; loadit; f->pos = at + size; } else save;
	PART("CART", CartSaveState(f), CartLoadState(f, version, size))
	PART("CS2 ", Cs2SaveState(f), Cs2LoadState(f, version, size))
	PART("MSH2", SH2SaveState(MSH2, f), SH2LoadState(MSH2, f, version, size))
	PART("SSH2", SH2SaveState(SSH2, f), SH2LoadState(SSH2, f, version, size))
	PART("SCU ", ScuSaveState(f), ScuLoadState(f, version, size))
	PART("SMPC", SmpcSaveState(f), SmpcLoadState(f, version, size))
	PART("VDP1", Vdp1SaveState(f), Vdp1LoadState(f, version, size))
	PART("VDP2", Vdp2SaveState(f), Vdp2LoadState(f, version, size))
	if (load ? SoundLoadState(f) : SoundSaveState(f)) return -1;
#ifdef PLATFORM_VIDEO
	return load ? video_load(f) : video_save(f);
#endif
	return 0;
}
static int state_load(STATE *f);
int saturn_save(void **data, size_t *size) {
	STATE f = { data ? *data : NULL, 0, 0, data ? *size : (size_t)-1 };
	int r = state_io(&f, 0);
	*size = f.size;
	return r;
}
int saturn_load(void *data, size_t size) {
	STATE f = { data, 0, size, size };
	return state_load(&f);
}
static int state_load(STATE *f) {
	int r = state_io(f, 1);
	if (!r) { SH2WriteNotify(0x06000000, 0x100000); SH2WriteNotify(0x00200000, 0x100000); }
	return r;
}

/* The same packed, in pages that may lie anywhere: big parts straight from and to their place, the rest through a small buffer
 * at the end. page: takes or brings one, not 0 when it cannot. */
u8 saturn_page[SATURN_PAGE + 32] __attribute__((aligned(32)));
static int (*pk_page)(u32 n, void *p, int load); static u32 pk_n, pk_size, pk_a, pk_b;
static Flow pk;
static void adler(const u8 *p, size_t n) { while (n) { size_t k = n < 4096 ? n : 4096; n -= k; while (k--) pk_b += pk_a += *p++; pk_a %= 65521; pk_b %= 65521; } }
static int pk_out(Flow *f) {                   /* a page is full */
	if (f->p != saturn_page + SATURN_PAGE) { f->end = saturn_page + SATURN_PAGE + 32; if (f->p < saturn_page + SATURN_PAGE) return 0; }
	const u32 over = f->p - (saturn_page + SATURN_PAGE);
	adler(saturn_page + (pk_n ? 0 : 16), SATURN_PAGE - (pk_n ? 0 : 16));
	if (pk_page(pk_n++, saturn_page, 0)) return -1;
	memcpy(saturn_page, saturn_page + SATURN_PAGE, over);
	f->p = saturn_page + over;
	return 0;
}
static int pk_in(Flow *f) {
	if (pk_n * SATURN_PAGE >= pk_size || pk_page(pk_n, saturn_page, 1)) return -1;
	const u32 left = pk_size - pk_n++ * SATURN_PAGE;
	f->p = saturn_page; f->end = saturn_page + (left < SATURN_PAGE ? left : SATURN_PAGE);
	return 0;
}
static int pk_seek(u32 at) { pk_n = at / SATURN_PAGE; if (pk_in(&pk)) return -1; pk.p += at % SATURN_PAGE; return pk.p > pk.end ? -1 : 0; }
static u32 pk_tell(void) { return pk_n * SATURN_PAGE + (pk.p - saturn_page); }
static int pk_put(void *mem, size_t n, int load) {
	if (load) {                                 /* four bytes that say nothing any more */
		for (int i = 0; i < 4; i++) { if (pk.p == pk.end && pk_in(&pk)) return -1; pk.p++; }
		return unpack_flow(&pk, mem, n);
	}
	for (int i = 0; i < 4; i++) { if (pk.p == pk.end && pk_out(&pk)) return -1; *pk.p++ = 0; }
	return pack_flow(mem, n, &pk);
}
static u8 pk_small[160 << 10];
size_t saturn_pack_pages(int (*page)(u32 n, void *p, int load)) {      /* bytes, 0: no room */
	u32 h[4] = { 0x32505353 };                     /* id, size, checksum, bytes in the small part */
	STATE f = { pk_small, 0, 0, sizeof pk_small, pk_put };
	pk_page = page; pk_n = 0; pk_a = 1; pk_b = 0;
	pk = (Flow){ saturn_page + 16, saturn_page + SATURN_PAGE + 32, pk_out };
	if (state_io(&f, 0)) return 0;
	const u32 at = pk_tell(); h[3] = f.size;
	if (pk_put(pk_small, f.size, 0)) return 0;
	for (int i = 0; i < 4; i++) { if (pk.p == pk.end && pk_out(&pk)) return 0; *pk.p++ = at >> i * 8; }
	while (pk.p >= saturn_page + SATURN_PAGE) if (pk_out(&pk)) return 0;
	h[1] = pk_tell(); adler(saturn_page + (pk_n ? 0 : 16), pk.p - saturn_page - (pk_n ? 0 : 16)); h[2] = pk_b << 16 | pk_a;
	if (pk.p > saturn_page && page(pk_n, saturn_page, 0)) return 0;
	if (page(0, saturn_page, 1)) return 0;
	memcpy(saturn_page, h, 16);
	return page(0, saturn_page, 0) ? 0 : h[1];
}
int saturn_unpack_pages(int (*page)(u32 n, void *p, int load), size_t n) {
	u32 h[4], at = 0;
	pk_page = page; pk_size = n; pk = (Flow){ NULL, NULL, pk_in };
	if (n < 32 || pk_seek(0)) return -1;
	memcpy(h, saturn_page, 16);
	if (h[0] != 0x32505353 || h[1] > n || h[1] < 32 || h[3] > sizeof pk_small) return -1;
	pk_size = h[1]; pk_a = 1; pk_b = 0;
	for (int first = 1; ; first = 0) {             /* nothing is changed before all of it is known to be right */
		if (first) pk.end = saturn_page + (pk_size < SATURN_PAGE ? pk_size : SATURN_PAGE);
		adler(saturn_page + (first ? 16 : 0), pk.end - saturn_page - (first ? 16 : 0));
		if (pk_n * SATURN_PAGE >= pk_size) break;
		if (pk_in(&pk)) return -1;
	}
	if ((pk_b << 16 | pk_a) != h[2] || pk_seek(h[1] - 4)) return -1;
	for (int i = 0; i < 4; i++) { if (pk.p == pk.end && pk_in(&pk)) return -1; at |= (u32)*pk.p++ << i * 8; }
	if (at > h[1] - 8 || pk_seek(at) || pk_put(pk_small, h[3], 1) || pk_seek(16)) return -1;
	STATE f = { pk_small, 0, h[3], h[3], pk_put };
	return state_load(&f);
}
/* in one piece */
static u8 *flat; static size_t flat_room;
static int flat_page(u32 n, void *p, int load) {
	size_t at = n * SATURN_PAGE, k = SATURN_PAGE;
	if (at >= flat_room) return -1;
	if (at + k > flat_room) k = flat_room - at;
	if (load) memcpy(p, flat + at, k); else memcpy(flat + at, p, k);
	return 0;
}
size_t saturn_pack(void *to, size_t room) { flat = to; flat_room = room; return saturn_pack_pages(flat_page); }
int saturn_unpack(const void *from, size_t n) { flat = (u8 *)from; flat_room = n; return saturn_unpack_pages(flat_page, n); }

#if defined STATS || !defined DREAMCAST
/* checksums of the memories, to compare two builds */
void saturn_sums(void) {
	static struct { const char *name; u8 *at; int size, swap; } m[5]; m[0].name = "vdp1"; m[0].at = Vdp1Ram; m[1].name = "vdp2"; m[1].at = Vdp2Ram; m[2].name = "low"; m[2].at = LowWram; m[3].name = "high"; m[3].at = HighWram;
	m[0].size = m[1].size = 0x80000; m[2].size = m[3].size = 0x100000;
	for (int k = 0; k < 4; k++) for (int i = 0; i < m[k].size; i += 0x8000) {
		printf("SUM %s %05x", m[k].name, i);
		for (int j = 0; j < 0x8000; j += 0x1000) { u32 h = 0; for (int b = 0; b < 0x1000; b++) h = h * 31 + m[k].at[i + j + b]; printf(" %08lx", (unsigned long)h); }
		printf("\n");
	}
}
#endif
