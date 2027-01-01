/* And for the DSP in the SCU: random programs through dsp_interpret() and through the recompiler. */
#include <kos.h>
#include <stdlib.h>
#include <string.h>
#include "yabause.h"
#include "scu.h"
#include "vdp1.h"
#include "memory.h"
#include "dspjit.h"
extern scudspregs_struct *ScuDsp;
void dsp_interpret(u32 timing);
static u32 seed;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
static u32 in(u32 n) { return (rnd() >> 7) % n; }
static int rows;                                /* like those that multiply matrices */
static u32 row(void) {
	static const u8 to[] = { 0, 1, 2, 3, 4, 3, 3, 2 };
	if (!in(24)) return 3u << 30 | 1 << 15 | in(2) << 12 | in(4) << 8 | in(18);
	u32 v = (in(5) ? 6u : 0) << 26 | (in(5) ? in(2) * 4 + (in(4) ? 2 : 0) : in(8)) << 23 | in(8) << 20 | (in(5) ? in(2) * 4 + in(3) : in(8)) << 17 | in(8) << 14;
	switch (in(6)) {
	case 0: return v | 3 << 12 | to[in(8)] << 8 | 10;
	case 1: return v | 3 << 12 | to[in(8)] << 8 | in(8);
	case 2: return v | 1 << 12 | to[in(8)] << 8 | (rnd() >> 9 & 255);
	case 3: return v | 1 << 12 | (12 + in(4)) << 8 | in(64);
	}
	return v;
}
static u32 plain(void) {
	if (rows && in(rows)) return row();
	static const u8 alu[] = { 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 15 }, cond[] = { 1, 2, 3, 4, 8, 0x21, 0x22, 0x23, 0x24, 0x28 };
	static const u8 to[] = { 0, 1, 2, 3, 4, 5, 6, 7, 10 }, from[] = { 0, 1, 2, 3, 4, 5, 6, 7, 9, 10 };
	if (!in(6)) { const u32 d = to[in(9)] << 26 | 2u << 30; if (d << 2 >> 28 == 6) return d | 0x1800000 | in(4000); return in(3) ? d | (rnd() >> 7) : d | 1 << 25 | cond[in(10)] << 19 | rnd() >> 13; }
	if (!in(20)) return 3u << 30 | in(4) << 8 | in(8) << 15 | in(5) | in(2) << 14;      /* from memory */
	if (!in(20)) return 3u << 30 | 1 << 12 | in(4) << 8 | in(8) << 15 | in(30) | in(2) << 14;     /* to memory */
	u32 v = alu[in(12)] << 26 | (rnd() >> 6 & 0x3F << 20) | (rnd() >> 6 & 0x3F << 14);
	const int bus = in(3); if (!bus) return v;
	const int d = in(16); v |= (d == 8 || d == 9 || d == 6 ? 4 : d) << 8;
	return bus == 1 ? v | 1 << 12 | (rnd() >> 9 & 255) : v | 3 << 12 | from[in(10)];
}
static int links;                               /* left of a sum of products, one after the other */
static u32 chained(int first, int last) {
	static const u8 to[] = { 10, 11, 12, 13, 14, 15 }; static int x, y;
	if (first) x = in(4), y = in(4);
	u32 v = (first ? 0 : 6u << 26) | 6 << 23 | (x | (in(8) ? 4 : 0)) << 20 | (first ? 5 : 6) << 17 | (y | (in(8) ? 4 : 0)) << 14;
	if (last) return in(4) ? 6u << 26 | 3 << 23 | in(8) << 20 | 2 << 17 | in(8) << 14 | in(4) << 12 | (in(2) ? in(5) : 12 + in(4)) << 8 | (in(2) ? 10 : in(8)) : plain();
	if (!in(4)) { const int d = to[in(6)]; v |= 1 << 12 | d << 8 | (d == 11 ? in(100) : rnd() >> 9 & 255); }
	return v;
}
static scudspregs_struct a, b, r;
#define AREA (4000 * 4 + 60 * 30 * 32 * 4)      /* what the transfers reach */
static u8 *before, *after;
static const char *differs(void) {
	int n = 0; b = a; ScuDsp = &b; dsp_dirty = 1; memcpy(HighWram, before, AREA);
	while (b.ProgControlPort.part.EX && n < 60) dsp_run(20 + (n++ & 7));
	if (n == 60) return NULL;                       /* a loop without an end */
	memcpy(after, HighWram, AREA); memcpy(HighWram, before, AREA);
	r = a; ScuDsp = &r; n = 0; while (r.ProgControlPort.part.EX && n++ < 100000) dsp_interpret(1);
	const u64 m48 = 0xFFFFFFFFFFFFull;
	if (memcmp(after, HighWram, AREA)) return "memory";
	for (int i = 0; i < 4; i++) if (r.CT[i] != b.CT[i]) return "CT";
	if (r.PC != b.PC) return "PC";
	if (memcmp(r.MD, b.MD, sizeof r.MD)) return "MD";
	if (r.RX != b.RX || r.RY != b.RY) return "RX RY";
	if ((r.AC.all ^ b.AC.all) & m48) return "A";
	if ((r.P.all ^ b.P.all) & m48) return "P";
	if (r.LOP != b.LOP || r.TOP != b.TOP) return "LOP TOP";
	if (r.RA0 != b.RA0 || r.WA0 != b.WA0) return "RA0 WA0";
	return r.ProgControlPort.all != b.ProgControlPort.all ? "flags" : NULL;
}
int dsp_test(int first, int tests) {
	int bad = 0;
	if (!ScuDsp) ScuInit();
	scudspregs_struct *const real = ScuDsp;
	u8 *const keep = malloc(AREA); before = malloc(AREA); after = malloc(AREA); if (!keep || !before || !after) return 1;
	memcpy(keep, HighWram, AREA); seed = 5; for (int i = 0; i < AREA; i += 4) *(u32 *)(before + i) = rnd();
	for (int t = first; t < first + tests && bad < 5; t++) {
		if (t % 500 == 0) printf("DSP %d\n", t);
		seed = t * 0x9E3779B1u + 77; for (int i = 0; i < 8; i++) rnd();
		memset(&a, 0, sizeof a);
		static const u8 cond[] = { 0, 0x41, 0x42, 0x43, 0x44, 0x48, 0x61, 0x62, 0x63, 0x64, 0x68 };
		links = 0; const int len = 10 + in(180); int slot = 0; rows = in(2) ? 5 + in(40) : 0; const int jumps = rows ? 40 : 9;
		for (int i = 0; i < 256; i++) {
			static int first; if (!links && !in(40)) links = 4 + in(4), first = 1;
			u32 v = links ? chained(first, links == 1) : plain(); first = 0;
			if (i >= len) v = 0xF0000000 | in(2) << 27;
			else if (!slot && !in(jumps)) {
				const int k = in(6), fwd = i + 2 + in(12);
				v = k < 4 ? 0xD0000000 | cond[in(11)] << 19 | (fwd & 255) : k == 4 ? 0xE0000000 | in(2) << 27 : 2u << 30 | 12 << 26 | (fwd & 255);
				if (k == 5 && in(2)) v |= 1 << 25 | (in(2) ? 0x21 : 4) << 19;
				slot = in(4) != 0;                   /* now and then a jump behind the jump */
			} else slot = 0;
			if (links) links--;
			a.ProgramRam[i] = v;
		}
		for (int i = 0; i < 256; i++) a.MD[i >> 6][i & 63] = in(3) ? rnd() : in(4) - 1;
		for (int i = 0; i < 4; i++) a.CT[i] = in(64);
		a.RX = rnd(); a.RY = rnd(); a.MUL.all = (s64)a.RX * a.RY; a.AC.all = (s64)(s32)rnd() * in(9000); a.P.all = (s32)rnd(); a.LOP = in(9); a.TOP = in(len);
		a.RA0 = 0x1800000 + in(4000); a.WA0 = 0x1800000 + in(4000); a.jmpaddr = -1; a.ProgControlPort.part.EX = 1; a.ALU.all = 0;
		const char *what = differs();
		if (!what) { for (int i = 0; i < 4; i++) if (in(2)) a.CT[i] = in(64); what = differs(); }      /* the same program from other places */
		if (!what) continue;
		bad++;
		for (int again = 1; again; ) for (int i = again = 0; i < 256; i++) if (a.ProgramRam[i] && a.ProgramRam[i] >> 28 != 15) {      /* what of it is needed for the mistake? */
			const u32 was = a.ProgramRam[i]; a.ProgramRam[i] = 0;
			const char *w = differs(); if (w) { again = 1; what = w; } else a.ProgramRam[i] = was;
		}
		what = differs(); printf("DSP %d: %s wrong\n", t, what ? what : "?");
		printf(" pc %x %x a %llx %llx p %llx %llx lop %x %x top %x %x flags %lx %lx ct %02x%02x%02x%02x %02x%02x%02x%02x\n", r.PC, b.PC, r.AC.all, b.AC.all, r.P.all, b.P.all, r.LOP, b.LOP, r.TOP, b.TOP,
			r.ProgControlPort.all, b.ProgControlPort.all, r.CT[0], r.CT[1], r.CT[2], r.CT[3], b.CT[0], b.CT[1], b.CT[2], b.CT[3]);
		for (int i = 0; i < len; i++) if (a.ProgramRam[i]) printf(" %02x:%08lx", i, a.ProgramRam[i]);
		printf("\n");
	}
	/* transfers alone, the number of longs from a bank and the memory of the VDP1, too */
	u8 *const v0 = malloc(0x18000), *const v1 = malloc(0x18000);
	u8 *const v2 = malloc(0x18000); if (v2) memcpy(v2, Vdp1Ram, 0x18000);
	for (int i = 0; i < AREA; i += 4) T2WriteLong(before, i, in(70));      /* small: what is read may be the next number */
	for (int i = 0; i < 0x18000; i += 4) T1WriteLong(Vdp1Ram, i, in(70));
	for (int t = 0; v0 && v1 && t < 1500 && bad < 5; t++) {
		seed = t * 0x9E3779B1u + 99; for (int i = 0; i < 8; i++) rnd();
		memset(&a, 0, sizeof a); for (int i = 0; i < 256; i++) a.MD[i >> 6][i & 63] = in(70), a.ProgramRam[i] = 0xF0000000;
		for (int k = 0; k < 4; k++) a.ProgramRam[k] = 3u << 30 | in(4) << 8 | in(8) << 15 | (in(2) ? 1 << 13 | in(8) : in(66)) | in(2) << 14 | in(2) << 12;
		for (int i = 0; i < 4; i++) a.CT[i] = in(64);
		a.RA0 = (in(2) ? 0x1800000 : 0x1700000) + in(4000); a.WA0 = (in(2) ? 0x1800000 : 0x1700000) + in(4000); a.jmpaddr = -1; a.ProgControlPort.part.EX = 1;
		memcpy(v0, Vdp1Ram, 0x18000); video_now = 7; memset(vdp1_time, 0, sizeof vdp1_time); static u16 marks[4096];
		b = a; ScuDsp = &b; dsp_dirty = 1; memcpy(HighWram, before, AREA); dsp_run(50); memcpy(after, HighWram, AREA); memcpy(v1, Vdp1Ram, 0x18000); memcpy(marks, vdp1_time, sizeof marks);
		memset(vdp1_time, 0, sizeof vdp1_time); memcpy(Vdp1Ram, v0, 0x18000); memcpy(HighWram, before, AREA); r = a; ScuDsp = &r; dsp_interpret(50);
		const char *w = memcmp(after, HighWram, AREA) ? "memory" : memcmp(v1, Vdp1Ram, 0x18000) ? "VDP1" : memcmp(marks, vdp1_time, sizeof marks) ? "marks" : memcmp(r.MD, b.MD, sizeof r.MD) ? "MD" : r.RA0 != b.RA0 || r.WA0 != b.WA0 ? "RA0 WA0" : r.PC != b.PC ? "PC" : NULL;
		for (int i = 0; i < 4; i++) if ((r.CT[i] ^ b.CT[i]) & 63) w = "CT";
		if (w) { bad++; printf("transfer %d: %s wrong: %08lx %08lx %08lx %08lx\n", t, w, (long)a.ProgramRam[0], (long)a.ProgramRam[1], (long)a.ProgramRam[2], (long)a.ProgramRam[3]); }
	}
	if (v2) memcpy(Vdp1Ram, v2, 0x18000); free(v0); free(v1); free(v2); printf("transfers: %d wrong\n", bad);
	memcpy(HighWram, keep, AREA); free(keep); free(before); free(after); ScuDsp = real; dsp_dirty = 1;
	return bad;
}
