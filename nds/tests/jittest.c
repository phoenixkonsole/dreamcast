/* Random programs, once in C and once through the recompiler: both have to leave the same.     build/nds/sh4/jit-sh4 [how many] [first] [-v]
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "../sys/nds.h"
#include "../sys/draw.h"
#include "jitmem.h"
#include "../sys/hle.h"
u32 rom_size; int rom_read(u32 a, void *p, u32 n) { for (u32 k = 0; k < n; k++) ((u8 *)p)[k] = a ? (a + k) * 31 >> 3 : 0; return 0; } int disk_read(u32 s, void *p, int n) { return -1; } int disk_write(u32 s, const void *p, int n) { return -1; }
void say(const char *f, ...) { } void fatal(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); exit(3); } void clock_get(int t[7]) { memset(t, 0, 28); }
/* nothing is drawn here */
#include "nodraw.h"
static u32 seed; static u32 rnd(u32 n) { seed = seed * 1664525 + 1013904223; u32 v = seed >> 8 ^ seed << 11; return v % n; }
#define CODE 0x02000000u
#define DATA 0x02100000u
static int reg(void) { static const u8 t[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 14, 0, 1, 2, 3 }; return t[rnd(sizeof t)]; }
static u32 cond(void) { return rnd(4) ? 14u << 28 : rnd(14) << 28; }
static u32 prog[400]; static int n;
static void base(int b, int dev) { if (dev) prog[n++] = 0xE3A00000 | b << 12 | 4 << 8 | 5; else prog[n++] = 0xE3A00000 | b << 12 | 6 << 8 | 0x21; prog[n++] = 0xE2800000 | b << 16 | b << 12 | (rnd(60) * 4); }
static void arm_program(int nine, int len) {
	n = 0; int loop_at = -1, loop_end = 0;
	for (int i = 0; i < len; i++) {
		if (loop_at < 0 && !rnd(12)) { prog[n++] = 0xE3A0D000 | (1 + rnd(5)); loop_at = n; loop_end = i + 3 + rnd(8); }
		u32 c = cond(), k = rnd(20);
		if (k < 9) { u32 o = rnd(16), s = rnd(2), op; if (o >= 8 && o < 12) s = 1; op = c | o << 21 | s << 20 | reg() << 16 | reg() << 12; switch (rnd(4)) { case 0: op |= 0x2000000 | rnd(16) << 8 | rnd(256); break; case 1: op |= 0x2000000 | rnd(256); break; case 2: op |= (rnd(3) ? rnd(32) << 7 : 0) | rnd(4) << 5 | reg(); break; default: op |= reg() << 8 | rnd(4) << 5 | 16 | reg(); } prog[n++] = op; }
		else if (k < 10) { int d = reg(), m = reg(); prog[n++] = c | rnd(2) << 21 | rnd(2) << 20 | d << 16 | reg() << 12 | reg() << 8 | 0x90 | m; }
		else if (k < 11) { int a = reg(), b = reg(); if (a == b) continue; prog[n++] = c | 0x800000 | rnd(8) << 20 | a << 16 | b << 12 | reg() << 8 | 0x90 | reg(); }
		else if (k < 12 && nine) prog[n++] = rnd(2) ? c | 0x16F0F10 | reg() << 12 | reg() : c | 0x1600080 | reg() << 16 | reg() << 8 | rnd(4) << 5 | reg();
		else if (k < 16) { int b = 10 + rnd(2), dev = !rnd(5), half = rnd(2), load = rnd(2), r = reg(), pre = rnd(2), wb = pre ? rnd(2) : 0; base(b, dev); if (!half && !dev && !rnd(3)) prog[n++] = 0xE2800000 | b << 16 | b << 12 | rnd(4); u32 op = c | pre << 24 | rnd(2) << 23 | wb << 21 | load << 20 | b << 16 | r << 12; if (op >> 23 & 1 ? 0 : 1) prog[n++] = 0xE2800C02 | b << 16 | b << 12;
			if (half) { int t = load ? 1 + rnd(3) : 1; if (rnd(2)) { int o = rnd(256) & (t == 2 ? ~0 : ~1); op |= 0x400090 | t << 5 | (o & 0xF0) << 4 | (o & 15); } else { prog[n++] = 0xE3A09000 | rnd(128) * 2; op |= 0x90 | t << 5 | 9; } }
			else { int byte = rnd(2); op |= 0x4000000 | byte << 22; if (rnd(2)) op |= rnd(512) & (byte ? ~0 : ~3); else { prog[n++] = 0xE3A09000 | rnd(64) * 4; op |= 0x2000000 | rnd(3) << 7 | 9; } }
			prog[n++] = op; }
		else if (k < 18) { int b = 10 + rnd(2), load = rnd(2), l = (rnd(65536) & rnd(65536) & 0x51FF) | 1 << reg(); base(b, !rnd(10)); prog[n++] = 0xE2800C01 | b << 16 | b << 12 | (rnd(8) ? 0 : rnd(4)); if (!rnd(6) && load) l |= 1 << b; prog[n++] = c | 0x8000000 | rnd(4) << 23 | rnd(2) << 21 | load << 20 | b << 16 | l; }
		else if (k < 19) { int f = 1 + rnd(4); prog[n++] = c | 0xA000000 | (f - 1); for (int j = 0; j < f; j++) { prog[n++] = cond() | rnd(8) << 21 | rnd(2) << 20 | reg() << 16 | reg() << 12 | reg(); } }
		else if (!rnd(3)) { int b = 10 + rnd(2); base(b, 0); if (rnd(2)) prog[n++] = 0xE2800000 | b << 16 | b << 12 | rnd(4); prog[n++] = c | 0x1400090 | b << 16 | reg() << 12 | reg(); }
		else if (!rnd(4)) { prog[n++] = 0xE3A09000 | rnd(4); if (rnd(2)) { prog[n++] = c | 0x79F0109 | reg() << 12 | rnd(2) << 22; continue; } prog[n] = c | 0x79FF109; prog[n + 1] = 0xEA000003; for (int k = 0; k < 4; k++) prog[n + 2 + k] = CODE + 0x100 + (n + 6 + rnd(3)) * 4; n += 6; for (int k = 0; k < 3; k++) prog[n++] = 0xE0800000 | reg() << 16 | reg() << 12 | reg(); }      /* tables, and jumps by one */
		else if (!rnd(3)) { int to = rnd(3) * 8; if (to == 16) prog[n++] = 0xE3A00000 | rnd(2) << 7; prog[n] = 0xEB000000 | ((0x40 / 4 + to - (0x100 / 4 + n) - 2) & 0xFFFFFF); n++; prog[n++] = 0xE3A01000; prog[n++] = 0xE3A02000; prog[n++] = 0xE3500000; }      /* interrupts off and on, by the library */
		else if (rnd(2)) { int d = reg(), m = reg(); prog[n++] = 0xE10F0000 | d << 12; if (rnd(4)) prog[n++] = (rnd(2) ? 0xE3800080 : 0xE3C00080) | d << 16 | m << 12; else { m = reg(); prog[n++] = 0xE3A00010 | m << 12 | (rnd(2) ? 15 : 2 + rnd(2)) | rnd(2) << 7; } prog[n++] = 0xE121F000 | m; }
		else prog[n++] = rnd(2) ? 0xE10F0000 | reg() << 12 : 0xE51F0000 | rnd(8) * 4 | reg() << 12;
		if (loop_at >= 0 && i >= loop_end) { prog[n++] = 0xE25DD001; prog[n] = 0x1A000000 | ((loop_at - n - 2) & 0xFFFFFF); n++; loop_at = -1; }
	}
	if (loop_at >= 0) { prog[n++] = 0xE25DD001; prog[n] = 0x1A000000 | ((loop_at - n - 2) & 0xFFFFFF); n++; } prog[n++] = 0xEAFFFFFE;
}
static u16 *th; static int tn; static void t(u32 v) { th[tn++] = v; }
static void thumb_program(int nine, int len) {
	th = (u16 *)prog; tn = 0; int b;
#define L rnd(7)
#define BASE7(dev) (t(0x2700 | (dev ? 5 : 0x21)), t((dev ? 0x063F : 0x053F)), t(0x3700 | rnd(32) * 4))
	for (int i = 0; i < len; i++) switch (rnd(16)) {
	case 0: case 1: t(rnd(3) << 11 | rnd(32) << 6 | L << 3 | L); break; case 2: case 3: t(0x1800 | rnd(4) << 9 | L << 6 | L << 3 | L); break;
	case 4: case 5: t(0x2000 | rnd(4) << 11 | L << 8 | rnd(256)); break; case 6: case 7: case 8: t(0x4000 | rnd(16) << 6 | L << 3 | L); break;
	case 9: { int o = rnd(3), d = reg(), s = reg(); t(0x4400 | o << 8 | (d & 8) << 4 | s << 3 | (d & 7)); break; }
	case 10: case 11: b = !rnd(4); BASE7(b); if (!b && !rnd(3)) t(0x3700 | rnd(4)); t(0x6000 | rnd(4) << 11 | rnd(32) << 6 | 7 << 3 | L); break; case 12: BASE7(0); t(0x8000 | rnd(2) << 11 | rnd(32) << 6 | 7 << 3 | L); break;
	case 13: { BASE7(0); b = L; t(0x2000 | b << 8 | rnd(32) * 4); t(0x5000 | rnd(8) << 9 | b << 6 | 7 << 3 | L); break; }
	case 14: BASE7(0); t(0xC000 | rnd(2) << 11 | 7 << 8 | rnd(128) | 1); break;
	case 15: { int f = 1 + rnd(4); t(0xD000 | rnd(14) << 8 | (f - 1)); for (int j = 0; j < f; j++) t(0x4000 | rnd(16) << 6 | L << 3 | L); break; } }
	t(0xE7FE);
}
static u32 fresh[0x1000 / 4]; typedef struct { u32 r[15], f[4], mode, off, bank[12]; s32 left; } End; static u32 mem[2][0x1000 / 4], pal[2][512];
static void setup(Cpu *c, u32 s, int thumb) {
	c->mode = 31; for (int i = 0; i < 6; i++) c->r13[i] = i * 99, c->r14[i] = i * 77; c->q = 0;
	seed = s; for (int i = 0; i < 16; i++) c->r[i] = rnd(3) ? rnd(~0u) * 5 + rnd(99) : rnd(200) - 100; c->r[15] = CODE + 0x100; c->thumb = thumb; c->fn = rnd(2) << 31; c->fz = rnd(2); c->fc = rnd(2); c->fv = rnd(2); if (c->fn) c->fz = 1; c->halted = 0; c->ie = 0; c->irq_off = 1; c->ime = 0;
	memcpy(main_ram + (DATA & (MAIN_SIZE - 1)), fresh, sizeof fresh); memcpy(palette, fresh, 2048);
}
static void leave(Cpu *c, int k, End *e) { memset(e, 0, sizeof *e); memcpy(e->r, c->r, 60); e->f[0] = c->fn >> 31; e->f[1] = !c->fz; e->f[2] = c->fc; e->f[3] = c->fv; e->mode = c->mode; e->off = c->irq_off; c->r13[0] = c->r14[0] = 0; for (int i = 0; i < 6; i++) { int here = c->mode == 31 ? i == 0 : 0; e->bank[i] = here ? 0 : c->r13[i]; e->bank[i + 6] = here ? 0 : c->r14[i]; } memcpy(mem[k], main_ram + (DATA & (MAIN_SIZE - 1)), 0x1000); memcpy(pal[k], palette, 2048); }

/* 0: the same, 1: not, 2: it does not end */
static int compare(Cpu *c, int i, int thumb, u32 size, int talk) {
	static const u32 lib[] = { 0xE10F0000, 0xE3801080, 0xE121F001, 0xE2000080, 0xE12FFF1E, 0, 0, 0, 0xE10F0000, 0xE3C01080, 0xE121F001, 0xE2000080, 0xE12FFF1E, 0, 0, 0, 0xE10F1000, 0xE3C12080, 0xE1822000, 0xE121F002, 0xE2010080, 0xE12FFF1E };
	memcpy(main_ram + 0x40, lib, sizeof lib); memcpy(main_ram + 0x100, prog, size); icache_void(); End a, b;
	setup(c, i, thumb); c->budget = c->left = 1 << 20; u32 stop = CODE + 0x100 + size - (thumb ? 2 : 4), steps = 0; while (c->r[15] != stop && steps++ < 20000) arm_step(c); if (c->r[15] != stop) { if (talk) printf("%d: does not end, at %08x\n", i, c->r[15]); return 2; } int used = (1 << 20) - c->left; leave(c, 0, &a);
	for (int round = 0; round < 2; round++) { setup(c, i, thumb); c->budget = c->left = used + 40; cpu_run(c); leave(c, 1, &b);
		if (!memcmp(&a, &b, sizeof a) && !memcmp(mem[0], mem[1], 0x1000) && !memcmp(pal[0], pal[1], 2048)) continue; if (!talk) return 1;
		printf("%d (%s, %s, round %d):", i, c->nine ? "arm9" : "arm7", thumb ? "thumb" : "arm", round); for (int r = 0; r < 15; r++) if (a.r[r] != b.r[r]) printf(" r%d %08x not %08x", r, b.r[r], a.r[r]); for (int f = 0; f < 4; f++) if (a.f[f] != b.f[f]) printf(" %c=%d", "NZCV"[f], b.f[f]);
		for (int k = 0; k < 1024; k++) if (mem[0][k] != mem[1][k]) { printf(" mem %03x: %08x not %08x", k * 4, mem[1][k], mem[0][k]); break; } for (int k = 0; k < 512; k++) if (pal[0][k] != pal[1][k]) { printf(" pal %03x", k * 4); break; } puts(""); return 1; }
	return 0;
}
/* what hle.c does at once, against the same step by step */
/* an interrupt: the way through the BIOS and the library, until the function for it is reached */
static int irqs(int many, u32 first) {
	static const u32 up[] = { 0xE92D4000, 0xE3A0C301, 0xE28CCE21, 0xE51C1008, 0xE3510000, 0x08BD8000, 0xE89C0006, 0xE0111002, 0x08BD8000, 0xE3A03102, 0xE16F0F11, 0xE1D11033, 0x1AFFFFFC, 0xE1A01033, 0xE58C1004, 0xE270001F, 0xE59F1008, 0xE7910100, 0xE59FE004, 0xE12FFF10, DATA + 0x400, CODE + 0x900 },
		down[] = { 0xE92D4000, 0xE3A0C301, 0xE28CCE21, 0xE51C1008, 0xE3510000, 0x08BD8000, 0xE89C0006, 0xE0111002, 0x08BD8000, 0xE3A03001, 0xE3A00000, 0xE0112013, 0x02800001, 0x0AFFFFFC, 0xE58C2004, 0xE59F1008, 0xE7910100, 0xE59FE004, 0xE12FFF10, DATA + 0x400, CODE + 0x900 };
	int bad = 0; static Cpu was, a; void hle_irq(Cpu *); u32 *d = (u32 *)(main_ram + (DATA & (MAIN_SIZE - 1))); const u32 keep = arm9.dtcm_reg;
	for (u32 i = first; i < first + many; i++) {
		Cpu *c = i & 1 ? &arm9 : &arm7; seed = i * 6151; setup(c, i, 0); arm9.control |= 0x2000; arm9.dtcm_reg = (DATA & ~0xFFFu) - 0x3000; c->r13[2] = DATA + 0x200; c->r13[c->nine ? 3 : 3] = DATA + 0x300;
		const u32 to = CODE + 0x200 + (i & 64), at = c->nine ? arm9.dtcm_reg + 0x3FFC : 0x03FFFFFC; memcpy(main_ram + (to & (MAIN_SIZE - 1)), i & 2 ? up : down, i & 2 ? sizeof up : sizeof down); for (int k = 0; k < 32; k++) d[0x100 + k] = CODE + 0x1000 + k * 64;
		wr32(c, at, to); c->ie = rnd(~0u) | 1u << rnd(32); c->iff = 1u << rnd(32) | 1u << rnd(32); c->iff |= c->ie & -c->ie; c->ime = 1; c->irq_off = 0; const u32 iff = c->iff; memcpy(mem[0], d, 0x1000); was = *c;
		cpu_irq(c); int n = 0; while (!(c->r[15] >= CODE + 0x1000 && c->r[15] < CODE + 0x1800) && n++ < 300) arm_step(c); a = *c; memcpy(mem[1], d, 0x1000);
		*c = was; memcpy(d, mem[0], 0x1000); cpu_irq(c); hle_irq(c); a.left = c->left; a.ops = c->ops; a.fz = c->fz; a.fn = c->fn; a.fc = c->fc; a.fv = c->fv;
		if (n > 300 || memcmp(&a, c, sizeof a) || memcmp(mem[1], d, 0x1000)) { printf("interrupt, seed %u, after %d steps, %08x & %08x:", i, n, c->ie, iff); for (u32 k = 0; k < sizeof a / 4; k++) if (((u32 *)&a)[k] != ((u32 *)c)[k]) printf(" word %u is %08x not %08x", k, ((u32 *)c)[k], ((u32 *)&a)[k]); puts(memcmp(mem[1], d, 0x1000) ? " memory" : ""); if (++bad > 4) break; } }
	arm9.dtcm_reg = keep; arm9.control = 0; arm9.ie = arm7.ie = arm9.iff = arm7.iff = 0; arm9.mode = arm7.mode = 31; arm9.halted = arm7.halted = 0; return bad;
}
/* a page of the cartridge by way of its piece, and step by step */
static int page_test(int many, u32 first) {
	int bad = 0; static Cpu was, a; u8 *d = main_ram + (DATA & (MAIN_SIZE - 1)); for (u32 i = first; i < first + many; i++) {
		const struct Piece *p = &hle_pieces[8 + (i & 1)]; Cpu *c = &arm9; seed = i * 7919; setup(c, i, 0); memcpy(main_ram + 0x100, p->w, 36); c->mode = 31; c->r[i & 1 ? 5 : 6] = 0x040001A4; c->r[i & 1 ? 11 : 5] = 0x04100010; c->r[8] = DATA + 0x200 + rnd(8) * 4; c->r[0] = rnd(4) ? 0 : rnd(2) ? 500 + rnd(20) : rnd(40); const int big = 1 + rnd(2);
		for (int k = 0; k < 0x1000; k++) d[k] = k * 7; memcpy(mem[0], d, 0x1000); was = *c; const u32 page = rnd(64) * 512;
		for (int way = 0; way < 2; way++) {
			*c = was; memcpy(d, mem[0], 0x1000); wr32(c, 0x040001A8, 0xB7 | (page >> 16 & 255) << 16 | (page >> 8 & 255) << 24); wr32(c, 0x040001AC, page & 255); wr32(c, 0x040001A4, 0xA0406000 | big << 24); c->left = 0; int n = 0;
			while (c->r[15] != CODE + 0x124 && n++ < 9000) if (way && c->r[15] == CODE + 0x100) { c->r[15] += 36; p->does(c, *p->w, CODE + 0x100); } else arm_step(c);
			if (!way) { a = *c; memcpy(mem[1], d, 0x1000); } else { a.ops = c->ops; a.fz = !!a.fz; c->fz = !!c->fz; a.fn >>= 31; c->fn >>= 31; if (n > 9000 || memcmp(&a, c, sizeof a) || memcmp(mem[1], d, 0x1000)) { printf("page, seed %u, %d steps:", i, n); for (u32 k = 0; k < sizeof a / 4; k++) if (((u32 *)&a)[k] != ((u32 *)c)[k]) printf(" word %u is %08x not %08x", k, ((u32 *)c)[k], ((u32 *)&a)[k]); puts(memcmp(mem[1], d, 0x1000) ? " memory" : ""); bad++; } } }
		if (bad > 4) break; }
	return bad;
}
/* matrices to the geometry engine, to memory and back from it: registers, memory and the matrix that comes of it */
static int matrix_test(int many, u32 first) {
	int bad = 0; static Cpu was, a; static u32 m[2][25]; u8 *d = main_ram + (DATA & (MAIN_SIZE - 1)); gx_reset(); for (u32 i = first; i < first + many; i++) {
		const int which = 10 + (i & 3); const struct Piece *p = &hle_pieces[which]; Cpu *c = &arm9; seed = i * 7919; setup(c, i, 0); memcpy(main_ram + 0x100, p->w, p->n * 4); c->mode = 31; c->r[13] = DATA + 0x800; c->r[14] = CODE + 0x800 + rnd(2);
		c->r[0] = which == 13 && rnd(4) ? 0x04000640 : DATA + 0x100 + rnd(8) * 4; c->r[1] = which < 12 || (which == 12 && rnd(3)) ? 0x04000400 : DATA + (rnd(2) ? 0x400 : 0x100) + rnd(8) * 4; if (!rnd(16)) c->r[0] = DATA + 0x102;
		for (int k = 0; k < 0x400; k++) ((u32 *)d)[k] = (s32)(rnd(~0u) << 16) >> 19; memcpy(mem[0], d, 0x1000); was = *c; const u32 head = which == 11 ? 0x16 : which == 12 ? 0x1A : 0x17, mode = rnd(3);
		for (int way = 0; way < 2; way++) {
			*c = was; memcpy(d, mem[0], 0x1000); wr32(c, 0x04000440, mode); wr32(c, 0x04000454, 0); if (c->r[1] == 0x04000400) wr32(c, 0x04000400, head); c->left = 0;
			if (way) { c->r[15] = CODE + 0x100 + p->n * 4; p->does(c, *p->w, CODE + 0x100); } else for (int n = 0; n < p->n; n++) arm_step(c);
			for (int k = 0; k < 25; k++) m[way][k] = rd32(c, 0x04000640 + k * 4); if (!way) { a = *c; memcpy(mem[1], d, 0x1000); } }
		a.ops = c->ops; a.left = c->left; if (memcmp(&a, c, sizeof a) || memcmp(mem[1], d, 0x1000) || memcmp(m[0], m[1], sizeof m[0])) { printf("matrix, piece %d, seed %u:", which, i); for (u32 k = 0; k < sizeof a / 4; k++) if (((u32 *)&a)[k] != ((u32 *)c)[k]) printf(" word %u is %08x not %08x", k, ((u32 *)c)[k], ((u32 *)&a)[k]); printf("%s%s\n", memcmp(mem[1], d, 0x1000) ? " memory" : "", memcmp(m[0], m[1], sizeof m[0]) ? " matrix" : ""); if (++bad > 4) break; } }
	return bad;
}
static int pieces(int many, u32 first) {
	int bad = 0; static Cpu was, a; static u8 regs[2][64]; for (u32 i = first; i < first + many; i++) {
		const int which = i / 2 % 8; const struct Piece *p = &hle_pieces[which]; Cpu *c = i & 1 || which > 5 ? &arm9 : &arm7; seed = i * 7919; for (int k = 0; k < 1024; k++) fresh[k] = rnd(~0u) * 3; setup(c, i, 0); for (int k = 0; k < 6; k++) c->r13[k] = DATA + 0x400 + k * 0x100, c->r14[k] = rnd(~0u) & ~3u, c->spsr[k] = (rnd(16) << 28) | rnd(4) << 6 | (rnd(2) ? 0x1F : 0x12 + rnd(2)) | rnd(2) << 5;
		u32 *d = (u32 *)(main_ram + (DATA & (MAIN_SIZE - 1))); for (int k = 0; k < 1024; k++) if (rnd(8)) d[k] = (d[k] & 0xF00000E0) | (k & 1 ? 0x1F : 0x12); c->mode = which == 2 || (!which && rnd(2)) ? 0x13 : 0x12; c->r[13] = DATA + 0x200 + rnd(8) * 4; c->r[0] = DATA + 0x80 * 4 + rnd(8) * 4 + 0x600; c->r[1] = DATA + 0x80 * 4 + rnd(8) * 4 + 0x800; if (!rnd(16)) c->r[which ? 13 : 0] |= 2;
		memcpy(main_ram + 0x100, p->w, p->n * 4); memcpy(mem[0], d, 0x1000); was = *c; int n = p->n;
		if (which > 5) { c->r[14] = CODE + 0x800 + rnd(2); c->r[0] = DATA + 0x800 + rnd(8) * 4; c->r[13] &= ~3u; for (int k = 0x280; k < 0x2C0; k += 4) if (k < 0x2A0 || k >= 0x2B8) wr32(&arm9, 0x04000000 + k, rnd(~0u)); R16(io9 + 0x2B0) = rnd(2); was = *c; n = 40; memcpy(regs[0], io9 + 0x280, 64); }
		else if (which > 3) {                           /* the divisions: the rest of them, and numbers of all sizes */
			u32 *w = (u32 *)(main_ram + 0x100) + n; *w++ = 0xE1A00000; for (int k = 0; k < 32; k++) *w++ = 0xE0B13083, *w++ = 0x30433001, *w++ = 0xE0B00000; *w++ = 0xE1A01003; if (which == 5) *w++ = 0xE21C3102, *w++ = 0x12600000, *w++ = 0xE21C3001, *w++ = 0x12611000; *w = 0xE12FFF1E;
			for (int k = 0; k < 2; k++) { c->r[k] = rnd(~0u) >> rnd(32); if (rnd(3) == 0) c->r[k] = -c->r[k]; if (rnd(9) == 0) c->r[k] = 1u << rnd(32); } if (rnd(9) == 0) c->r[0] = c->r[1] * rnd(5); if (!c->r[1]) c->r[1] = 1; c->r[14] = CODE + 0x800 + rnd(2); was = *c; n = 400; }
		for (int k = 0; k < n && c->r[15] != CODE + 0x800; k++) arm_step(c); a = *c; if (which > 3) a.fv = was.fv; memcpy(regs[1], io9 + 0x280, 64); if (which > 5) memcpy(io9 + 0x280, regs[0], 64); memcpy(mem[1], d, 0x1000);
		*c = was; memcpy(d, mem[0], 0x1000); c->r[15] = CODE + 0x100 + p->n * 4; p->does(c, *p->w, CODE + 0x100); a.left = c->left; a.ops = c->ops; a.fz = !!a.fz; c->fz = !!c->fz; a.fn >>= 31; c->fn >>= 31; { const int b = c->mode == 0x12 ? 2 : c->mode == 0x13 ? 3 : 0; a.r13[b] = a.r14[b] = c->r13[b] = c->r14[b] = 0; }
		if (memcmp(&a, c, sizeof a) || memcmp(mem[1], d, 0x1000) || (which == 7 && (memcmp(regs[1], io9 + 0x280, 32) || memcmp(regs[1] + 56, io9 + 0x2B8, 8)))) { printf("piece %d, seed %u:", which, i); for (u32 k = 0; k < sizeof a / 4; k++) if (((u32 *)&a)[k] != ((u32 *)c)[k]) printf(" word %u is %08x not %08x", k, ((u32 *)c)[k], ((u32 *)&a)[k]); puts(memcmp(mem[1], d, 0x1000) ? " memory" : ""); if (++bad > 4) break; } }
	arm9.mode = arm7.mode = 31; arm9.halted = arm7.halted = 0; return bad;
}
int main(int argc, char **argv) {
	int many = argc > 1 ? atoi(argv[1]) : 2000, first = argc > 2 ? atoi(argv[2]) : 1, bad = 0; const char *to = argc > 3 ? argv[3] : NULL; setvbuf(stdout, NULL, _IOLBF, 0); nds_load(); arm9.control = 0; arm9.itcm_size = arm9.dtcm_size = 0; map_changed(); bad = pieces(many, first); printf("%d pieces, %d wrong\n", many, bad); if (bad) return 1; bad = page_test(many, first); printf("%d pages, %d wrong\n", many, bad); if (bad) return 1; bad = matrix_test(many, first); printf("%d matrices, %d wrong\n", many, bad); if (bad) return 1; bad = irqs(many, first); printf("%d interrupts, %d wrong\n", many, bad); if (bad) return 1;
	for (int i = first; i < first + many && bad < 5; i++) {
		int nine = i & 1, thumb = i >> 1 & 1, len = 3 + (i >> 2) % 40; Cpu *c = nine ? &arm9 : &arm7; seed = i * 7919; for (int k = 0; k < 1024; k++) fresh[k] = rnd(~0u) * 3; if (thumb) thumb_program(nine, len); else arm_program(nine, len);
		u32 size = thumb ? tn * 2 : n * 4; if (!compare(c, i, thumb, size, 0)) continue; bad++;
		/* what does it not take? */
		u16 *h = (u16 *)prog; for (int again = 1; again;) { again = 0; for (int k = 0; k < (int)size / (thumb ? 2 : 4) - 1; k++) { u32 was = thumb ? h[k] : prog[k], no = thumb ? 0x46C0 : 0xE1A00000; if (was == no || (!thumb && (was == 0xE3A01000 || was == 0xE3A02000 || was == 0xE3500000 || (was & 0xFFFFFF7F) == 0xE3A00000))) continue; if (thumb) h[k] = no; else prog[k] = no; if (compare(c, i, thumb, size, 0) == 1) again = 1; else if (thumb) h[k] = was; else prog[k] = was; } }
		compare(c, i, thumb, size, 1); if (to) { char s[200]; snprintf(s, sizeof s, "%s%d.%s", to, i, thumb ? "thumb" : "arm"); FILE *f = fopen(s, "wb"); fwrite(prog, 1, size, f); fclose(f); }
	}
	printf("%d programs, %d wrong; %u blocks, %u bytes, %u faults, %u in C, %u flushes\n", many, bad, jit_stats.blocks, jit_stats.bytes, jit_stats.faults, jit_stats.interp, jit_stats.flushes); return bad != 0;
}
