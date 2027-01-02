/* The sound chip of the Saturn, SCSP, with its 68000.
 *
 * Only what programs can see is computed here: registers, timers, interrupts, DMA and how far a voice has
 * played. The voices themselves are played by the AICA, which is the successor of the SCSP and shares its
 * envelopes, pitch and panning (sound.c). Part of the Saturn emulator, GPL v2 or later. */
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include "memory.h"
#include "scsp.h"
#include "scu.h"
#include "m68kcore.h"
#include "c68k/c68k.h"
#include "yabause.h"
#include "saturn.h"

u8 *SoundRam;
u8 scsp_dirty[512];             /* one flag for each KB of sound RAM, bits: 16 bit copy old, 8 bit copy old */
int use_new_scsp;

struct {
	u16 slot[32][16];
	u16 com[24];                 /* 0x400-0x42F as written */
	u16 stack[64], dsp[0x500 / 2];
	u32 timer[3];                /* 8.16 */
	u32 pos[32];                 /* position of a voice in samples, 20.12 */
	u8 on[32];                   /* 0 silent, 1 playing, 2 released */
	u32 rel[32];                 /* samples left until a released voice is silent */
	u16 scieb, scipd, mcieb, mcipd;
	u32 frac;
	u32 m68k_on, m68k_frac;
	s32 m68k_debt;
	u8 midi[4]; u8 midi_n;
} S;

/* ---- idle 68000: a driver that waits for the timer goes through the same few states again and again */
static struct { u32 regs[16 + 7]; pointer pc; int valid, idle, tries; u32 writes; s32 spent, length, credit; int counters; struct M68kChange count[8]; } nap;
u32 scsp_touch;                 /* counts everything that can end the waiting */
static u32 nap_touch;
u32 m68k_writes; struct M68kChange m68k_change[8];
/* Where the loop looks that was the last one to wait, 16 bytes a bit: what is written elsewhere ends nothing. Games stream their
 * music through the sound RAM, word for word (Burning Rangers) */
struct { int known; u8 looks[4096]; u32 regs[16]; pointer pc; s32 length; int tried; } scsp_rest;   /* known, looks: sh2jit_asm.S, too */
#define rest scsp_rest
u8 *m68k_looks;
#define HEARD(a) (!rest.known || rest.looks[(a) >> 7] >> ((a) >> 4 & 7) & 1)

static void sound_irq(void) {
	u16 act = S.scipd & S.scieb;
	int level = 0;
	for (int i = 0; i < 11; i++)
		if (act & (1 << i)) {
			int b = i > 7 ? 7 : i;
			int l = ((S.com[0x12] >> b) & 1) | ((S.com[0x13] >> b) & 1) << 1 | ((S.com[0x14] >> b) & 1) << 2;
			if (l > level) level = l;
		}
	M68K->SetIRQ(level);
}
static void raise_irq(u16 bits) {
	if ((S.scipd | bits) != S.scipd) scsp_touch++;
	S.scipd |= bits;
	if (S.scieb & bits) { scsp_touch++; sound_irq(); }
	u16 fresh = bits & S.mcieb & ~S.mcipd;
	S.mcipd |= bits;
	if (fresh) ScuSendSoundRequest();
}

static u32 step_of(int n) {      /* samples per output sample, 20.12 */
	u16 p = S.slot[n][8];
	int oct = (p >> 11) & 15; if (oct > 7) oct -= 16;
	u32 f = (1024 + (p & 1023)) << 2;
	return oct >= 0 ? f << oct : f >> -oct;
}
static u32 late;                 /* samples that have passed for the timers and not yet for the voices */
static void advance(void) {
	const u32 samples = late; late = 0;
	if (!samples) return;
	for (int n = 0; n < 32; n++) {
		if (!S.on[n]) continue;
		u16 *r = S.slot[n];
		u32 len = (r[3] ? r[3] : 1) << 12, lsa = r[2] << 12;
		S.pos[n] += step_of(n) * samples;
		if (S.on[n] == 2) { if (S.rel[n] <= samples) { S.on[n] = 0; continue; } S.rel[n] -= samples; }
		if (S.pos[n] >= len) {
			if (((r[0] >> 5) & 3) == 0) { S.on[n] = 0; voice_ended(n); }
			else { u32 l = len > lsa ? len - lsa : 1 << 12; S.pos[n] = lsa + (S.pos[n] - lsa) % l; }
		}
	}
}

static void keys(void) {         /* KYONEX: all voices take over their key at once */
	advance();
	for (int n = 0; n < 32; n++) {
		int kb = S.slot[n][0] & 0x800;
		if (kb && S.on[n] != 1) { S.on[n] = 1; S.pos[n] = 0; voice_key_on(n, S.slot[n]); }
		else if (!kb && S.on[n] == 1) {
			int rr = S.slot[n][5] & 31;
			S.on[n] = 2; S.rel[n] = rr ? (u32)(44100 * 12) >> (rr / 2) : 0x7FFFFFFF;
			voice_key_off(n);
		}
	}
}

static void slot_w(int n, int r, u16 v, u16 mask) {
	u16 old = S.slot[n][r];
	v = (old & ~mask) | (v & mask);
	if (v == old && r) return;
	if (r == 8 && S.on[n]) advance();
	S.slot[n][r] = v & (r ? 0xFFFF : 0x0FFF);
	if (r == 0 && (v & 0x1000)) keys();
	else if (S.on[n] && S.slot[n][r] != old) voice_reg(n, r, S.slot[n]);
}

/* has the recompiler translated this word? */
#ifdef DREAMCAST
#include "m68kjit.h"
#define CODE(a) do { u32 a_ = (a) & 0x7FFFF; if (m68k_code[a_ >> 4] >> (a_ >> 1 & 7) & 1) m68k_code_written(a_); } while (0)
#define M68K_RUN(n) m68k_run(n)
#define M68K_STEP() m68k_step()
#else
#define CODE(a)
#define M68K_RUN(n) M68K->Exec(n)
#define M68K_STEP() M68K->Exec(1)
#define m68k_flush()
#endif
static void dma(void) {
	u32 mem = (S.com[9] & 0xFFFE) | (S.com[10] & 0x7000) << 4, reg = S.com[10] & 0xFFE, len = S.com[11] & 0xFFE;
	int gate = S.com[11] & 0x4000, to_ram = S.com[11] & 0x2000;
	for (u32 i = 0; i < len; i += 2, mem += 2, reg += 2) {
		if (to_ram) { *(u16 *)(SoundRam + (mem & 0x7FFFE)) = gate ? 0 : ScspReadWord(reg); scsp_dirty[(mem & 0x7FFFF) >> 10] = 3; CODE(mem); }
		else ScspWriteWord(reg, gate ? 0 : *(u16 *)(SoundRam + (mem & 0x7FFFE)));
	}
	S.com[11] &= ~0x1000;
	raise_irq(0x10);
}

/* A timer goes off somewhere in the lines that are done in one go. What it has counted beyond is not lost when the driver sets it
 * again: music would be slower by that */
static u32 beyond[3];
static void com_w(int r, u16 v, u16 mask) {
	u16 n = (S.com[r] & ~mask) | (v & mask);
	S.com[r] = n;
	switch (r) {
	case 0: voice_master(n & 15); break;
	case 11: if (n & 0x1000) dma(); break;
	case 12: case 13: case 14: if (mask & 0xFF) { S.timer[r - 12] = ((n & 0xFF) << 16) + beyond[r - 12]; beyond[r - 12] = 0; } break;
	case 15: S.scieb = n & 0x7FF; scsp_touch++; sound_irq(); break;
	case 16: if (v & mask & 0x20) raise_irq(0x20); break;
	case 17: S.scipd &= ~(v & mask); sound_irq(); break;
	case 18: case 19: case 20: sound_irq(); break;
	case 21: S.mcieb = n & 0x7FF; if (S.mcieb & S.mcipd) ScuSendSoundRequest(); break;
	case 22: if (v & mask & 0x20) {      /* the 68000 calls the SH-2 */
			S.mcipd |= 0x20;
			if (S.mcieb & 0x20) ScuSendSoundRequest();
		} break;
	case 23: S.mcipd &= ~(v & mask); break;
	}
}

static u16 com_r(int r) {
	switch (r) {
	case 0: return 0x0020;
	case 2: { u16 v = S.midi_n ? S.midi[0] | 0x200 : 0x900 & ~0x100;
			if (S.midi_n) { S.midi_n--; memmove(S.midi, S.midi + 1, 3); } return v; }
	case 4: {
		m68k_writes += 8;                     /* who looks at a position waits for time to pass */
		int n = S.com[4] >> 11; advance();
		u32 ca = (S.pos[n] >> 24) & 15;   /* in units of 4096 samples */
		u32 sgc = S.on[n] == 1 ? (S.slot[n][5] & 0x3E0 ? 2 : 1) : 3, eg = S.on[n] == 1 ? 0 : 0x1F;
		return (n << 11) | ca << 7 | sgc << 5 | eg;
	}
	case 15: return S.scieb;
	case 16: return S.scipd;
	case 21: return S.mcieb;
	case 22: return S.mcipd;
	case 11: return S.com[11] & 0xF000;
	default: return 0;
	}
}

u16 FASTCALL ScspReadWord(u32 a) {
	a &= 0xFFE;
	if (a < 0x400) return S.slot[a >> 5][(a >> 1) & 15];
	if (a < 0x430) return com_r((a - 0x400) >> 1);
	if (a >= 0x600 && a < 0x680) return S.stack[(a - 0x600) >> 1];
	if (a >= 0x700 && a < 0xC00) return S.dsp[(a - 0x700) >> 1];
	return 0;
}
static void reg_w(u32 a, u16 v, u16 mask) {
	a &= 0xFFE;
	if (a < 0x400) slot_w(a >> 5, (a >> 1) & 15, v, mask);
	else if (a < 0x430) com_w((a - 0x400) >> 1, v, mask);
	else if (a >= 0x600 && a < 0x680) S.stack[(a - 0x600) >> 1] = v;
	else if (a >= 0x700 && a < 0xC00) S.dsp[(a - 0x700) >> 1] = (S.dsp[(a - 0x700) >> 1] & ~mask) | (v & mask);
}
void FASTCALL ScspWriteWord(u32 a, u16 v) { reg_w(a, v, 0xFFFF); }
void FASTCALL ScspWriteByte(u32 a, u8 v) { reg_w(a, v * 0x101, a & 1 ? 0x00FF : 0xFF00); }
void FASTCALL ScspWriteLong(u32 a, u32 v) { reg_w(a, v >> 16, 0xFFFF); reg_w(a + 2, v, 0xFFFF); }
u8 FASTCALL ScspReadByte(u32 a) { u16 v = ScspReadWord(a); return a & 1 ? v : v >> 8; }
u32 FASTCALL ScspReadLong(u32 a) { return (u32)ScspReadWord(a) << 16 | ScspReadWord(a + 2); }

/* ---- sound RAM; the 68000 reaches it directly, see c68kmac.inc */
#define RAM(a) ((a) & 0x7FFFF)
#define TOUCH(a) do { scsp_dirty[(a) >> 10] = 3; if (HEARD(a)) scsp_touch++; CODE(a); } while (0)
u8 FASTCALL SoundRamReadByte(u32 a) { return (a & 0xFFFFF) > 0x7FFFF ? 0xFF : T2ReadByte(SoundRam, RAM(a)); }
u16 FASTCALL SoundRamReadWord(u32 a) { return (a & 0xFFFFF) > 0x7FFFF ? 0xFFFF : T2ReadWord(SoundRam, RAM(a)); }
u32 FASTCALL SoundRamReadLong(u32 a) { return (a & 0xFFFFF) > 0x7FFFF ? 0xFFFFFFFF : T2ReadLong(SoundRam, RAM(a)); }
void FASTCALL SoundRamWriteByte(u32 a, u8 v) { if ((a & 0xFFFFF) > 0x7FFFF) return; a = RAM(a); T2WriteByte(SoundRam, a, v); TOUCH(a); }
void FASTCALL SoundRamWriteWord(u32 a, u16 v) { if ((a & 0xFFFFF) > 0x7FFFF) return; a = RAM(a); T2WriteWord(SoundRam, a, v); TOUCH(a); }
void FASTCALL SoundRamWriteLong(u32 a, u32 v) { if ((a & 0xFFFFF) > 0x7FFFF) return; a = RAM(a); T2WriteLong(SoundRam, a, v); TOUCH(a); CODE(a + 2); }

/* The way to the sound chip is slow: 16 bits at a time over the B-bus. Virtua Fighter 2 asks 65536 times whether the 68000 has taken
 * an order. Without the time for that it gives up too early, and is without a sound from then on */
#define SH2R(T, n) T FASTCALL Sh2##n(SH2_struct *sh, u32 a) { sh->cycles += sizeof(T) == 4 ? 40 : 20; return n(a); }
#define SH2W(T, n) void FASTCALL Sh2##n(SH2_struct *sh, u32 a, T v) { n(a, v); }
SH2R(u8, SoundRamReadByte) SH2R(u16, SoundRamReadWord) SH2R(u32, SoundRamReadLong)
SH2W(u8, SoundRamWriteByte) SH2W(u16, SoundRamWriteWord) SH2W(u32, SoundRamWriteLong)
SH2R(u8, ScspReadByte) SH2R(u16, ScspReadWord) SH2R(u32, ScspReadLong)
u16 *const scsp_chosen = &S.com[4];
/* 0x408 only chooses the voice whose place is shown, and programs do that all the time */
#define SH2T(T, n) void FASTCALL Sh2##n(SH2_struct *sh, u32 a, T v) { if ((a & 0xFFE) == 0x408 && sizeof(T) == 2) { S.com[4] = v; return; } scsp_touch++; n(a, v); }
SH2T(u8, ScspWriteByte) SH2T(u16, ScspWriteWord) SH2T(u32, ScspWriteLong)

/* ---- 68000 */
static u32 FASTCALL rb(const u32 a) { return (a & 0xFFFFFF) < 0x100000 ? SoundRamReadByte(a) : ScspReadByte(a); }
static u32 FASTCALL rw(const u32 a) { return (a & 0xFFFFFF) < 0x100000 ? SoundRamReadWord(a) : ScspReadWord(a); }
static void FASTCALL wb(const u32 a, u32 v) { m68k_writes += 8; if ((a & 0xFFFFFF) >= 0x100000) ScspWriteByte(a, v); }
static void FASTCALL ww(const u32 a, u32 v) { m68k_writes += 8; if ((a & 0xFFFFFF) >= 0x100000) ScspWriteWord(a, v); }

static void snapshot(void) {
	memcpy(nap.regs, C68K.D, sizeof nap.regs); nap.pc = C68K.PC; nap.valid = 1; nap.writes = m68k_writes; nap.spent = 0;
}
/* The interpreter stops at long jumps back. Is everything as it was the last time there? Then this is what it will do
 * until something happens. Drivers count the rounds: up to eight writes may have changed something, and go on changing. */
static int same_again(void) {
	u32 n = m68k_writes - nap.writes;
	if (!nap.valid || C68K.PC != nap.pc || n > 8 || nap.spent <= 0 || memcmp(nap.regs, C68K.D, sizeof nap.regs)) return 0;
	int c = 0;
	for (u32 i = 0; i < n; i++) {            /* what changes and changes back, like return addresses, does not count */
		struct M68kChange w = m68k_change[(nap.writes + i) & 7]; int k = 0;
		while (k < c && nap.count[k].at != w.at) k++;
		if (k == c) nap.count[c++] = w; else nap.count[k].by += w.by;
	}
	nap.counters = 0; nap.length = nap.spent; nap.credit = 0;
	for (int k = 0; k < c; k++) if (nap.count[k].by) {
		if (nap.count[k].by < 1 || nap.count[k].by > 4) return 0;
		nap.count[nap.counters++] = nap.count[k];
	}
	return 1;
}
static int is_rest(void) { return C68K.PC == rest.pc && !memcmp(rest.regs, C68K.D, sizeof rest.regs); }
/* One more round, an instruction at a time, to see where it looks. 0: this was something else */
static int learn(void) {
	const u32 writes = m68k_writes, n = writes - nap.writes; s32 spent = 0; int same = 0;
	const int known = rest.known; rest.known = 0;
	if (rest.tried > 400) return !known;       /* everything counts now: one more round, then it may wait as well */
	rest.tried += 100;
	memset(rest.looks, 0, sizeof rest.looks); m68k_looks = rest.looks;
	do {
		const u32 pc = C68K.PC - C68K.BasePC;
		for (u32 a = pc; a < pc + 10; a += 8) rest.looks[a >> 7 & 4095] |= 1 << (a >> 4 & 7);
		C68K.hunt = 0; spent += M68K_STEP();
		same = C68K.PC == nap.pc && !memcmp(nap.regs, C68K.D, 16 * 4);
	} while (!same && spent <= nap.length + 100);
	m68k_looks = NULL; S.m68k_debt -= spent;
	if (!same || m68k_writes - writes != n) { nap.valid = 0; return 0; }
	memcpy(rest.regs, nap.regs, sizeof rest.regs); rest.pc = nap.pc; rest.length = nap.length; rest.known = 1;
	return 1;
}
void M68KExec(s32 cycles) {
	if (rest.tried) rest.tried--;
	if (!S.m68k_on) return;
	S.m68k_debt += cycles;
	if (nap_touch != scsp_touch) { nap_touch = scsp_touch; nap.idle = nap.valid = nap.tries = 0; }
	while (S.m68k_debt > 0) {
		if (nap.idle) {
			nap.credit += S.m68k_debt; S.m68k_debt = 0;
			if (nap.counters && nap.credit >= nap.length) {
				int rounds = nap.credit / nap.length; nap.credit -= rounds * nap.length;
				for (int i = 0; i < nap.counters; i++) *(u16 *)(SoundRam + nap.count[i].at) += nap.count[i].by * rounds;
			}
			return;
		}
		u32 pc = C68K.PC - C68K.BasePC;         /* a lost program can run out of the RAM */
		if (pc >= 0x7FFC0) C68k_Set_PC(&C68K, pc & 0x7FFFF);
#ifdef NAP_TEST
		{ extern u32 nap_pc[]; nap_pc[(pc & 0x7FFFF) >> 1]++; }
#endif
		C68K.hunt = nap.tries < 80;
		int n = M68K_RUN(S.m68k_debt);
		S.m68k_debt -= n; nap.spent += n;
		if (nap_touch != scsp_touch) { nap_touch = scsp_touch; nap.valid = nap.tries = 0; }
		else if (C68K.hunt == 2) {
			/* a loop with others inside stops here many times in each round: the distance to what is compared grows, unless the place is known */
			nap.tries++;
			if (same_again()) { if ((rest.known && is_rest() && rest.length == nap.length) || learn()) nap.idle = 1; else snapshot(); }
			else if (rest.known && is_rest()) { snapshot(); nap.tries = 33; }
			else if (!nap.valid || !(nap.tries & (nap.tries - 1))) snapshot();
		}
	}
}
void M68KStart(void) {
	M68K->Reset(); m68k_flush(); S.m68k_on = 1; S.m68k_debt = 0; nap.idle = nap.valid = rest.known = 0;
	yabsys_sound_reset();
}
void M68KStop(void) { S.m68k_on = 0; nap.idle = nap.valid = 0; }
void M68KWriteNotify(u32 a, u32 n) {
	if (!n) return;
	for (u32 k = a >> 10; k <= (a + n - 1) >> 10 && k < 512; k++) scsp_dirty[k] = 3;
#ifdef DREAMCAST
	for (u32 k = a >> 4; k <= (a + n - 1) >> 4 && k < 0x8000; k++) if (m68k_code[k]) { m68k_code_written(k << 4); break; }
#endif
	for (u32 k = a >> 4; k <= (a + n - 1) >> 4 && k < 0x8000; k++) if (HEARD(k << 4)) { scsp_touch++; break; }
}
void M68KSync(void) { }

/* ---- time; called once a line */
void scsp_run(u32 samples_fp) {  /* output samples, 16.16 */
	S.frac += samples_fp;
	u32 n = S.frac >> 16; S.frac &= 0xFFFF;
	if (!n) return;
	if ((late += n) >= 32) advance();         /* a thousandth of a second later is soon enough */
	u16 irq = 0;
	for (int t = 0; t < 3; t++) {
		S.timer[t] += (n << 16) >> ((S.com[12 + t] >> 8) & 7);
		if (S.timer[t] >= 0xFF0000) { irq |= 0x40 << t; beyond[t] = S.timer[t] - 0xFF0000; S.timer[t] = (S.com[12 + t] & 0xFF) << 16; }
		else beyond[t] = 0;
	}
	/* a sample has passed: drivers also look at that without asking for an interrupt */
	if (irq || ((S.scieb | S.mcieb) & 0x400) || (S.scipd & S.mcipd & 0x400) == 0) raise_irq(irq | 0x400);
}

int ScspInit(int core) {
	if (!(SoundRam = T2MemoryInit(0x80000 + 32))) return -1;
	M68K->Init();
	M68K->SetReadB(rb); M68K->SetReadW(rw); M68K->SetWriteB(wb); M68K->SetWriteW(ww);
	for (int i = 0; i < 0x10; i++) M68K->SetFetch(i << 16, (i << 16) + 0xFFFF, (pointer)SoundRam + ((i & 7) << 16));
	voice_init();
	ScspReset();
	return 0;
}
void ScspDeInit(void) { voice_exit(); M68K->DeInit(); T2MemoryDeInit(SoundRam); SoundRam = NULL; }
void ScspReset(void) {
	memset(&S, 0, sizeof S); late = 0; m68k_flush(); memset(scsp_dirty, 3, sizeof scsp_dirty); nap.idle = nap.valid = rest.known = 0;
	for (int n = 0; n < 32; n++) voice_stop(n);
}
int ScspChangeVideoFormat(int type) { return 0; }
void ScspReceiveCDDA(const u8 *sector) { }

int SoundSaveState(STATE *f) {
	u16 id = 0x5343;
	st_write(&id, 2, 1, f); st_write(&S, sizeof S, 1, f); st_write(SoundRam, 0x80000, 1, f);
	M68K->SaveState(f);
	return 0;
}
int SoundLoadState(STATE *f) {
	u16 id = 0;
	st_read(&id, 2, 1, f); if (id != 0x5343) return -1;
	st_read(&S, sizeof S, 1, f); st_read(SoundRam, 0x80000, 1, f);
	M68K->LoadState(f); m68k_flush();
	memset(scsp_dirty, 3, sizeof scsp_dirty); nap.idle = nap.valid = rest.known = 0; scsp_touch++;
	voice_master(S.com[0] & 15);
	for (int n = 0; n < 32; n++) { voice_stop(n); if (S.on[n] == 1 && ((S.slot[n][0] >> 5) & 3)) voice_key_on(n, S.slot[n]); }
	return 0;
}
/* for the AICA side: which voices need their sound RAM kept up to date */
const u16 *scsp_voice(int n) { return S.on[n] ? S.slot[n] : NULL; }
const u16 *scsp_slot(int n) { return S.slot[n]; }
