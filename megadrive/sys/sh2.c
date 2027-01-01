/* The SH-2: all instructions one after the other, and what is on the chip beside the processor. The recompiler in sh2jit.c takes
 * over the work on the Dreamcast and leaves what is rare to this. (c) 2026 Pascal Papara, GPL v2 or later */
#include <stdlib.h>
#include <string.h>
#include "sh2.h"
#ifndef SH2_GHOST                                /* sh2spin.c takes only the instructions, with memory of its own */
Sh2 sh2[2];

/* ---- memory */
u8 *sh2_memory;
int sh2_init(void) {
	if (!sh2_memory && !(sh2_memory = aligned_alloc(4096, SH2_MEMORY))) return -1;
	memset(sh2_memory, 0, SH2_MEMORY);
	for (int i = 0; i < 2; i++) {
		Sh2 *s = &sh2[i]; if (!s->map && !(s->map = aligned_alloc(4096, 65536 * sizeof *s->map))) return -1;
		memset(s->map, 0, 65536 * sizeof *s->map); s->id = i; s->cache = (u16 *)(sh2_memory + SH2_SDRAM + i * 0x10000);
		sh2_map(s, 0xC0000000, s->cache, 0x10000, 3);
	}
	return 0;
}
void sh2_map(Sh2 *s, u32 at, void *mem, u32 size, int mode) {
	for (u32 i = 0; i < size; i += 0x10000) {
		uintptr_t d = mem ? (uintptr_t)mem - at : 0;
		if (mode & 1) s->map[(at + i) >> 16].rd = d; if (mode & 2) s->map[(at + i) >> 16].wr = d;
	}
}
static u32 chip_read(Sh2 *s, u32 a, int size); static void chip_write(Sh2 *s, u32 a, u32 v, int size);
static u32 slow_read(Sh2 *s, u32 a, int size) {
	if (a >= 0xFFFFFE00) return chip_read(s, a, size);
	if (a >> 29 > 1) return 0;
	s->left -= 4; return mars_sh_read(s, a & 0x1FFFFFFF, size);
}
static void slow_write(Sh2 *s, u32 a, u32 v, int size) {
	if (a >= 0xFFFFFE00) { chip_write(s, a, v, size); return; }
#ifdef SH2_JIT
	if (sh2_marked(s, a, v, size)) return;
#endif
	if (a >> 29 > 1) return;                      /* the cache is not there: nothing to clear */
	s->left -= 2; mars_sh_write(s, a & 0x1FFFFFFF, v, size);
}
#define MAPPED(t) uintptr_t d = s->map[a >> 16].t; if (d)
u32 sh2_r8(Sh2 *s, u32 a) { MAPPED(rd) return *(u8 *)(d + (a ^ 1)); return slow_read(s, a, 1) & 0xFF; }
u32 sh2_r16(Sh2 *s, u32 a) { a &= ~1; MAPPED(rd) return *(u16 *)(d + a); return slow_read(s, a, 2) & 0xFFFF; }
u32 sh2_r32(Sh2 *s, u32 a) { a &= ~3; MAPPED(rd) return (u32)*(u16 *)(d + a) << 16 | *(u16 *)(d + a + 2); return slow_read(s, a, 4); }
#ifdef SH2_JIT
#define WRITTEN(n) (void)0                       /* pages with programs are not mapped for writing */
void sh2_wrote(uintptr_t host, int n); int sh2_marked(Sh2 *s, u32 a, u32 v, int size);
#else
#define WRITTEN(n) (void)0
void sh2_touch(u32 at, u32 n) { }
void sh2_flush(void) { }
int sh2_run(Sh2 *s, int cycles) { return sh2_interpret(s, cycles); }
#endif
void sh2_w8(Sh2 *s, u32 a, u32 v) { if (!(v & 0xFF) && SH2_PICTURE(a)) return; MAPPED(wr) { *(u8 *)(d + (a ^ 1)) = v; WRITTEN(1); } else slow_write(s, a, v & 0xFF, 1); }
void sh2_w16(Sh2 *s, u32 a, u32 v) { a &= ~1; MAPPED(wr) { *(u16 *)(d + a) = v; WRITTEN(2); } else slow_write(s, a, v & 0xFFFF, 2); }
void sh2_w32(Sh2 *s, u32 a, u32 v) { a &= ~3; MAPPED(wr) { *(u16 *)(d + a) = v >> 16; *(u16 *)(d + a + 2) = v; WRITTEN(4); } else slow_write(s, a, v, 4); }

/* ---- on the chip. Offsets from FFFFFE00: timer 10.., watchdog 80, DIVU 100.., DMAC 180.. */
#define C(x) s->chip[(x) - 0xFE00]
static int frt_shift(Sh2 *s) { static const u8 k[4] = { 3, 5, 7, 31 }; return k[C(0xFE16) & 3]; }
static u32 frt_count(Sh2 *s) { int k = frt_shift(s); return k == 31 ? s->frt_base : s->frt_base + (u32)((sh2_now(s) - s->frt_at) >> k); }
static void frt_look(Sh2 *s) {                    /* what has the counter passed? */
	u32 from = s->frt_base, to = frt_count(s); if (to == from) return;
	int k = frt_shift(s); if (k == 31) return;
	for (int i = 0; i < 2; i++) { u32 o = s->ocr[i]; if (o < from + 1) o += 0x10000; if (to >= o) { s->frt_flags |= i ? 4 : 8; if (!i && C(0xFE11) & 1) { u32 over = to - o; s->frt_at += (to - from) << k; s->frt_base = to = over & 0xFFFF; from = to; } } }
	if (to > 0xFFFF) s->frt_flags |= 2;
	if (to != from) { s->frt_at += (to - from) << k; s->frt_base = to & 0xFFFF; }
}
static void wdt_look(Sh2 *s) {
	static const u8 k[8] = { 1, 6, 7, 8, 9, 10, 12, 13 }; int c = C(0xFE80); if (!(c & 0x20)) { s->wdt_at = sh2_now(s); return; }
	u32 n = (sh2_now(s) - s->wdt_at) >> k[c & 7]; if (!n) return;
	s->wdt_at += n << k[c & 7]; n += s->wdt_count; if (n > 255 && !(c & 0x40)) s->wdt_flag = 0x80; s->wdt_count = n;
}
void sh2_timers(Sh2 *s) {
	if (C(0xFE10) & 0x8E) frt_look(s);
	if (C(0xFE80) & 0x20) wdt_look(s);
	if (s->frt_flags | s->wdt_flag) sh2_irq(s);
}
/* The serial lines of the two are tied together. A byte is over at once: the sender is always done. SSR keeps only what the receiver has */
static int serial_state(Sh2 *s) { return (C(0xFE04) & 0x78) | 0x84; }
static void serial_send(Sh2 *s) {
	Sh2 *to = &sh2[!s->id]; u8 *c = to->chip; if (!(C(0xFE02) & 0x20) || !(c[2] & 0x10)) return;
	if (c[4] & 0x40) c[4] |= 0x20; else { c[5] = C(0xFE03); c[4] |= 0x40; } sh2_irq(to);
}
void sh2_irq(Sh2 *s) {
	int l = s->ext, v = 64 + (l >> 1), k;
#define WANTS(level, vec) if ((k = (level)) > l) { l = k; v = (vec); }
	if (s->dvcr & 2 && s->dvcr & 1) WANTS(C(0xFEE2) >> 4, s->vcrdiv & 127)
	for (int c = 0; c < 2; c++) if ((s->dmac[c][3] & 6) == 6) WANTS(C(0xFEE2) & 15, s->vcrdma[c] & 127)
	if (s->wdt_flag) WANTS(C(0xFEE3) >> 4, C(0xFEE4) & 127)
	int f = s->frt_flags & C(0xFE10);
	if (f & 12) WANTS(C(0xFE60) & 15, C(0xFE67) & 127)
	if (f & 2) WANTS(C(0xFE60) & 15, C(0xFE68) & 127)
	if (C(0xFE02) & 0xC4) { int e = C(0xFE02), t = serial_state(s), p = C(0xFE60) >> 4; if (e & 0x40 && t & 0x38) WANTS(p, C(0xFE62) & 127) if (e & 0x40 && t & 0x40) WANTS(p, C(0xFE63) & 127) if (e & 0x80) WANTS(p, C(0xFE64) & 127) if (e & 4) WANTS(p, C(0xFE65) & 127) }
	s->level = l; s->vector = v; if (l > (int)SH2_LEVEL(s)) s->asleep = 0;
}
void sh2_take_irq(Sh2 *s) {
	int l = s->level, v = s->vector;
	s->r[15] -= 4; sh2_w32(s, s->r[15], s->sr | s->t); s->r[15] -= 4; sh2_w32(s, s->r[15], s->pc);
	s->sr = (s->sr & ~0xF0) | l << 4; s->pc = sh2_r32(s, s->vbr + v * 4); s->left -= 13; s->asleep = 0;
}
void sh2_dma(Sh2 *s, int c) {
	u32 *d = s->dmac[c], ctl = d[3]; if ((ctl & 3) != 1 || (s->dmaor & 7) != 1) return;
	u32 n = d[2] & 0xFFFFFF; if (!n) n = 0x1000000;
	int size = 1 << (ctl >> 10 & 3), sm = ctl >> 12 & 3, dm = ctl >> 14 & 3; u32 k = n;
	if (!(ctl & 0x200)) { k = mars_dreq(s, c); if (!k) return; if (k > n) k = n; }
	else if (n > 0x100000) return;
	n -= k; static const s8 way[4] = { 0, 1, -1, 0 };
	if (size == 8) {                              /* 16 bytes, counted as four */
		for (; k; k = k > 4 ? k - 4 : 0) { for (int i = 0; i < 4; i++) { sh2_w32(s, d[1], sh2_r32(s, d[0])); d[0] += 4; d[1] += way[dm] * 4; } s->left -= 8; }
	} else {
		int si = way[sm] * size, di = way[dm] * size; s->left -= k * 2;
		uintptr_t rd = s->map[d[0] >> 16].rd, wr = s->map[d[1] >> 16].wr;
		if (size == 4 && rd && wr && si == 4 && di == 4 && !((d[0] | d[1]) & 3) && (d[0] & 0xFFFF) + k * 4 <= 0x10000 && (d[1] & 0xFFFF) + k * 4 <= 0x10000 && (d[1] >> 16 & 0x1FFE) != 0x0402) {
			memmove((void *)(wr + d[1]), (void *)(rd + d[0]), k * 4);
			d[0] += k * 4; d[1] += k * 4; k = 0;
		}
		for (; k; k--) {
			if (size == 4) sh2_w32(s, d[1], sh2_r32(s, d[0])); else if (size == 2) sh2_w16(s, d[1], sh2_r16(s, d[0])); else sh2_w8(s, d[1], sh2_r8(s, d[0]));
			d[0] += si; d[1] += di;
		}
	}
	d[2] = n; if (!n) { d[3] |= 2; sh2_irq(s); }
}
static inline u32 part_of(u32 hi, u32 lo, u32 b) {      /* hi below b */
#ifdef __sh__
	__asm__("div0u\n .rept 32\n rotcl %0\n div1 %2,%1\n .endr\n rotcl %0" : "+r"(lo), "+r"(hi) : "r"(b) : "t"); return lo;
#else
	return ((u64)hi << 32 | lo) / b;
#endif
}
static void divide(Sh2 *s, u32 hi, u32 lo) {
	u32 b = s->dvsr, h = hi, l = lo; int minus = (s32)(hi ^ b) < 0; s->left -= 38;
	if ((s32)h < 0) { l = -l; h = ~h + !l; } if ((s32)b < 0) b = -b;
	if (h < b) {
		u32 q = h ? part_of(h, l, b) : l / b; if (minus) q = -q;
		if (!q || (s32)q < 0 == minus) { s->dvl = q; s->dvh = lo - q * s->dvsr; return; }
	}
	s->dvcr |= 1; s->dvl = minus ? 0x80000000 : 0x7FFFFFFF; s->dvh = hi; sh2_irq(s);
}
static u32 chip_long(Sh2 *s, u32 a) {
	switch (a & 0x1FC) {
	case 0x100: case 0x120: return s->dvsr; case 0x108: case 0x128: return s->dvcr; case 0x10C: case 0x12C: return s->vcrdiv;
	case 0x104: case 0x114: case 0x11C: case 0x124: case 0x134: case 0x13C: return s->dvl; case 0x110: case 0x118: case 0x130: case 0x138: return s->dvh;
	case 0x180: case 0x184: case 0x188: case 0x18C: case 0x190: case 0x194: case 0x198: case 0x19C: return s->dmac[a >> 4 & 1][a >> 2 & 3];
	case 0x1A0: return s->vcrdma[0]; case 0x1A8: return s->vcrdma[1]; case 0x1B0: return s->dmaor;
	case 0x1E0: return s->id ? 0x8000 : 0;
	}
	return s->chip[a & 0x1FC] << 24 | s->chip[(a & 0x1FC) + 1] << 16 | s->chip[(a & 0x1FC) + 2] << 8 | s->chip[(a & 0x1FC) + 3];
}
static u32 chip_byte(Sh2 *s, u32 a) {
	switch (a & 0xFFFF) {
	case 0xFE04: return serial_state(s);
	case 0xFE11: frt_look(s); return s->frt_flags | (C(0xFE11) & 1);
	case 0xFE12: frt_look(s); s->frt_tmp = frt_count(s); return s->frt_tmp >> 8 & 255; case 0xFE13: return s->frt_tmp & 255;
	case 0xFE14: case 0xFE15: return s->ocr[C(0xFE17) >> 4 & 1] >> (a & 1 ? 0 : 8) & 255;
	case 0xFE80: wdt_look(s); return (C(0xFE80) & 0x7F) | s->wdt_flag | 0x18; case 0xFE81: wdt_look(s); return s->wdt_count;
	case 0xFE92: return C(0xFE92) & 0xEF;
	}
	return (a & 0x1FF) >= 0x100 ? chip_long(s, a) >> (~a & 3) * 8 & 255 : s->chip[a & 0x1FF];
}
static u32 chip_read(Sh2 *s, u32 a, int size) {
	if ((a & 0x1C0) == 0x140) { const u8 *c = s->chip + (a & 0x1FF); u32 v = c[0]; for (; --size; ) v = v << 8 | *++c; return v; }      /* FF40: only memory here */
	if (size == 4) return (a & 0x1FF) >= 0x100 ? chip_long(s, a) : chip_byte(s, a) << 24 | chip_byte(s, a + 1) << 16 | chip_byte(s, a + 2) << 8 | chip_byte(s, a + 3);
	if (size == 2) return (a & 0x1FF) >= 0x100 ? chip_long(s, a) >> (a & 2 ? 0 : 16) : chip_byte(s, a) << 8 | chip_byte(s, a + 1);
	return chip_byte(s, a);
}
static void chip_write(Sh2 *s, u32 a, u32 v, int size) {
	u32 o = a & 0x1FF;
	if (o >= 0x100) {
		if (size == 1) return; if (size == 2 && o < 0x1E0 && o & 2) v &= 0xFFFF;
		switch (o & 0x1FC) {
		case 0x100: case 0x120: s->dvsr = v; return;
		case 0x104: case 0x124: divide(s, (s32)v >> 31, v); return;
		case 0x108: case 0x128: s->dvcr = v & 3; sh2_irq(s); return;
		case 0x10C: case 0x12C: s->vcrdiv = v; return;
		case 0x110: case 0x130: s->dvh = v; return; case 0x114: case 0x134: divide(s, s->dvh, v); return;
		case 0x118: case 0x138: s->dvh = v; return; case 0x11C: case 0x13C: s->dvl = v; return;
		case 0x180: case 0x184: case 0x188: case 0x190: case 0x194: case 0x198: s->dmac[o >> 4 & 1][o >> 2 & 3] = v; return;
		case 0x18C: case 0x19C: { u32 *c = &s->dmac[o >> 4 & 1][3]; *c = (v & ~2) | (*c & v & 2); sh2_irq(s); sh2_dma(s, o >> 4 & 1); return; }
		case 0x1A0: s->vcrdma[0] = v; return; case 0x1A8: s->vcrdma[1] = v; return;
		case 0x1B0: s->dmaor = v & 15; sh2_dma(s, 0); sh2_dma(s, 1); return;
		}
		return;
	}
	if (o == 0x80 && size == 2) {                 /* the watchdog: a key in the high byte says what is meant */
		wdt_look(s); if (v >> 8 == 0xA5) { C(0xFE80) = v; if (!(v & 0x80)) s->wdt_flag = 0; if (!(v & 0x20)) s->wdt_count = 0; s->wdt_at = sh2_now(s); } else if (v >> 8 == 0x5A) s->wdt_count = v;
		sh2_irq(s); return;
	}
	if (size == 4) { chip_write(s, a, v >> 16, 2); chip_write(s, a + 2, v & 0xFFFF, 2); return; }
	if (size == 2) { chip_write(s, a, v >> 8, 1); chip_write(s, a + 1, v & 0xFF, 1); return; }
	switch (a & 0xFFFF) {
	case 0xFE04: C(0xFE04) &= v; if (!(v & 0x80)) serial_send(s); sh2_irq(s); return; case 0xFE05: return;
	case 0xFE11: frt_look(s); s->frt_flags &= v | ~0x8E; C(0xFE11) = v & 1; sh2_irq(s); return;
	case 0xFE12: s->frt_tmp = v << 8; return; case 0xFE13: s->frt_base = (s->frt_tmp & 0xFF00) | v; s->frt_at = sh2_now(s); return;
	case 0xFE14: s->ocr[C(0xFE17) >> 4 & 1] = (s->ocr[C(0xFE17) >> 4 & 1] & 0xFF) | v << 8; return;
	case 0xFE15: s->ocr[C(0xFE17) >> 4 & 1] = (s->ocr[C(0xFE17) >> 4 & 1] & 0xFF00) | v; return;
	case 0xFE16: frt_look(s); C(0xFE16) = v; s->frt_at = sh2_now(s); return;
	}
	s->chip[o] = v; if (o == 2 || o == 0x10 || o == 0x60 || o >= 0xE0) sh2_irq(s);
}
void sh2_reset(Sh2 *s) {
	struct Sh2Page *map = s->map; u16 *cache = s->cache; void *hash = s->hash; int id = s->id; memset(s, 0, sizeof *s); s->map = map; s->cache = cache; s->hash = hash; s->id = id;
	s->sr = 0xF0; s->ocr[0] = s->ocr[1] = 0xFFFF; s->frt_flags = 0; C(0xFE17) = 0xE0;
}

#define FETCH(a) sh2_r16(s, a)
#else
#define sh2_r8 ghost_r8
#define sh2_r16 ghost_r16
#define sh2_r32 ghost_r32
#define sh2_w8 ghost_w8
#define sh2_w16 ghost_w16
#define sh2_w32 ghost_w32
#define FETCH(a) ghost_fetch(s, a)
#endif
/* ---- the instructions */
#define Rn s->r[op >> 8 & 15]
#define Rm s->r[op >> 4 & 15]
#define R0 s->r[0]
#define COST(n) s->left -= (n)
static void macl_(Sh2 *s, u32 op) {
	s64 a = (s32)sh2_r32(s, Rn); Rn += 4; s64 b = (s32)sh2_r32(s, Rm); Rm += 4;
	s64 v = (s64)((u64)s->mach << 32 | s->macl) + a * b;
	if (s->sr & SR_S) { v = (s64)((u64)(s64)(s16)s->mach << 32 | s->macl) + a * b; if (v > 0x7FFFFFFFFFFFLL) v = 0x7FFFFFFFFFFFLL; if (v < -0x800000000000LL) v = -0x800000000000LL; }
	s->mach = v >> 32; s->macl = v; COST(2);
}
static void macw_(Sh2 *s, u32 op) {
	s32 a = (s16)sh2_r16(s, Rn); Rn += 2; s32 b = (s16)sh2_r16(s, Rm); Rm += 2;
	if (s->sr & SR_S) { s64 v = (s64)(s32)s->macl + a * b; if (v > 0x7FFFFFFF) v = 0x7FFFFFFF, s->mach |= 1; if (v < -0x80000000LL) v = -0x80000000LL, s->mach |= 1; s->macl = v; }
	else { s64 v = (s64)((u64)s->mach << 32 | s->macl) + (s64)a * b; s->mach = v >> 32; s->macl = v; }
	COST(2);
}
static void div1(Sh2 *s, u32 op) {
	u32 q0 = !!(s->sr & SR_Q), m = !!(s->sr & SR_M), a = Rn, d = Rm, q = a >> 31, c; a = a << 1 | s->t;
	if (q0 == m) { c = a < d; a -= d; } else { u32 b = a; a += d; c = a < b; }
	q = q ^ c ^ m; Rn = a; s->sr = (s->sr & ~SR_Q) | (q ? SR_Q : 0); s->t = q == m;
}
static void bad(Sh2 *s, u32 op) { }
/* everything but jumps */
static void one(Sh2 *s, u32 op) {
	u32 a, b; COST(1);
	switch (op >> 12) {
	case 0:
		switch (op & 15) {
		case 2: Rn = (op & 0xF0) == 0 ? s->sr | s->t : (op & 0xF0) == 0x10 ? s->gbr : s->vbr; break;
		case 4: sh2_w8(s, Rn + R0, Rm); break; case 5: sh2_w16(s, Rn + R0, Rm); break; case 6: sh2_w32(s, Rn + R0, Rm); break;
		case 7: s->macl = Rn * Rm; COST(1); break;
		case 8: if (op == 0x0018) s->t = 1; else if (op == 0x0008) s->t = 0; else if (op == 0x0028) s->mach = s->macl = 0; else bad(s, op); break;
		case 9: if (op == 0x0019) s->t = 0, s->sr &= ~(SR_M | SR_Q); else if ((op & 0xF0) == 0x20) Rn = s->t; break;
		case 10: Rn = (op & 0xF0) == 0 ? s->mach : (op & 0xF0) == 0x10 ? s->macl : s->pr; break;
		case 11: if (op == 0x001B) { s->asleep = 1; if (s->left > 0) s->left = 0; } else bad(s, op); break;
		case 12: Rn = (s8)sh2_r8(s, Rm + R0); COST(1); break; case 13: Rn = (s16)sh2_r16(s, Rm + R0); COST(1); break; case 14: Rn = sh2_r32(s, Rm + R0); COST(1); break;
		case 15: macl_(s, op); break;
		default: bad(s, op);
		}
		break;
	case 1: sh2_w32(s, Rn + (op & 15) * 4, Rm); break;
	case 2:
		switch (op & 15) {
		case 0: sh2_w8(s, Rn, Rm); break; case 1: sh2_w16(s, Rn, Rm); break; case 2: sh2_w32(s, Rn, Rm); break;
		case 4: a = Rm; Rn -= 1; sh2_w8(s, Rn, a); break; case 5: a = Rm; Rn -= 2; sh2_w16(s, Rn, a); break; case 6: a = Rm; Rn -= 4; sh2_w32(s, Rn, a); break;
		case 7: a = Rn >> 31; b = Rm >> 31; s->sr = (s->sr & ~(SR_M | SR_Q)) | (a ? SR_Q : 0) | (b ? SR_M : 0); s->t = a != b; break;
		case 8: s->t = !(Rn & Rm); break; case 9: Rn &= Rm; break; case 10: Rn ^= Rm; break; case 11: Rn |= Rm; break;
		case 12: a = Rn ^ Rm; s->t = !(a & 0xFF) || !(a & 0xFF00) || !(a & 0xFF0000) || !(a & 0xFF000000); break;
		case 13: Rn = Rn >> 16 | Rm << 16; break;
		case 14: s->macl = (u32)(u16)Rn * (u16)Rm; break; case 15: s->macl = (s32)(s16)Rn * (s16)Rm; break;
		default: bad(s, op);
		}
		break;
	case 3:
		switch (op & 15) {
		case 0: s->t = Rn == Rm; break; case 2: s->t = Rn >= Rm; break; case 3: s->t = (s32)Rn >= (s32)Rm; break; case 6: s->t = Rn > Rm; break; case 7: s->t = (s32)Rn > (s32)Rm; break;
		case 4: div1(s, op); break;
		case 5: { u64 v = (u64)Rn * Rm; s->mach = v >> 32; s->macl = v; COST(1); break; } case 13: { s64 v = (s64)(s32)Rn * (s32)Rm; s->mach = v >> 32; s->macl = v; COST(1); break; }
		case 8: Rn -= Rm; break; case 12: Rn += Rm; break;
		case 10: a = Rn - Rm; b = a - s->t; s->t = Rn < a || a < b; Rn = b; break;
		case 11: a = Rn - Rm; s->t = ((Rn ^ Rm) & (Rn ^ a)) >> 31; Rn = a; break;
		case 14: a = Rn + Rm; b = a + s->t; s->t = a < Rn || b < a; Rn = b; break;
		case 15: a = Rn + Rm; s->t = (~(Rn ^ Rm) & (Rn ^ a)) >> 31; Rn = a; break;
		default: bad(s, op);
		}
		break;
	case 4:
		switch (op & 0xFF) {
		case 0x00: case 0x20: s->t = Rn >> 31; Rn <<= 1; break;
		case 0x01: s->t = Rn & 1; Rn >>= 1; break; case 0x21: s->t = Rn & 1; Rn = (s32)Rn >> 1; break;
		case 0x04: s->t = Rn >> 31; Rn = Rn << 1 | s->t; break; case 0x05: s->t = Rn & 1; Rn = Rn >> 1 | s->t << 31; break;
		case 0x24: a = Rn >> 31; Rn = Rn << 1 | s->t; s->t = a; break; case 0x25: a = Rn & 1; Rn = Rn >> 1 | s->t << 31; s->t = a; break;
		case 0x08: Rn <<= 2; break; case 0x18: Rn <<= 8; break; case 0x28: Rn <<= 16; break;
		case 0x09: Rn >>= 2; break; case 0x19: Rn >>= 8; break; case 0x29: Rn >>= 16; break;
		case 0x10: Rn--; s->t = !Rn; break; case 0x11: s->t = (s32)Rn >= 0; break; case 0x15: s->t = (s32)Rn > 0; break;
		case 0x02: Rn -= 4; sh2_w32(s, Rn, s->mach); break; case 0x12: Rn -= 4; sh2_w32(s, Rn, s->macl); break; case 0x22: Rn -= 4; sh2_w32(s, Rn, s->pr); break;
		case 0x03: Rn -= 4; sh2_w32(s, Rn, s->sr | s->t); COST(1); break; case 0x13: Rn -= 4; sh2_w32(s, Rn, s->gbr); COST(1); break; case 0x23: Rn -= 4; sh2_w32(s, Rn, s->vbr); COST(1); break;
		case 0x06: s->mach = sh2_r32(s, Rn); Rn += 4; break; case 0x16: s->macl = sh2_r32(s, Rn); Rn += 4; break; case 0x26: s->pr = sh2_r32(s, Rn); Rn += 4; break;
		case 0x07: a = sh2_r32(s, Rn) & 0x3F3; Rn += 4; s->sr = a & ~1; s->t = a & 1; COST(2); break; case 0x17: s->gbr = sh2_r32(s, Rn); Rn += 4; COST(2); break; case 0x27: s->vbr = sh2_r32(s, Rn); Rn += 4; COST(2); break;
		case 0x0A: s->mach = Rn; break; case 0x1A: s->macl = Rn; break; case 0x2A: s->pr = Rn; break;
		case 0x0E: s->sr = Rn & 0x3F2; s->t = Rn & 1; break; case 0x1E: s->gbr = Rn; break; case 0x2E: s->vbr = Rn; break;
		case 0x1B: a = sh2_r8(s, Rn); s->t = !a; sh2_w8(s, Rn, a | 0x80); COST(3); break;
		default: if ((op & 15) == 15) macw_(s, op); else bad(s, op);
		}
		break;
	case 5: Rn = sh2_r32(s, Rm + (op & 15) * 4); COST(1); break;
	case 6:
		switch (op & 15) {
		case 0: Rn = (s8)sh2_r8(s, Rm); COST(1); break; case 1: Rn = (s16)sh2_r16(s, Rm); COST(1); break; case 2: Rn = sh2_r32(s, Rm); COST(1); break;
		case 3: Rn = Rm; break;
		case 4: a = (s8)sh2_r8(s, Rm); Rm += 1; Rn = a; COST(1); break; case 5: a = (s16)sh2_r16(s, Rm); Rm += 2; Rn = a; COST(1); break; case 6: a = sh2_r32(s, Rm); Rm += 4; Rn = a; COST(1); break;
		case 7: Rn = ~Rm; break; case 8: a = Rm; Rn = (a & 0xFFFF0000) | (a >> 8 & 0xFF) | (a & 0xFF) << 8; break; case 9: a = Rm; Rn = a >> 16 | a << 16; break;
		case 10: a = Rm; b = 0 - a - s->t; s->t = a || s->t; Rn = b; break; case 11: Rn = -Rm; break;
		case 12: Rn = (u8)Rm; break; case 13: Rn = (u16)Rm; break; case 14: Rn = (s8)Rm; break; case 15: Rn = (s16)Rm; break;
		}
		break;
	case 7: Rn += (s8)op; break;
	case 8:
		switch (op >> 8 & 15) {
		case 0: sh2_w8(s, Rm + (op & 15), R0); break; case 1: sh2_w16(s, Rm + (op & 15) * 2, R0); break;
		case 4: R0 = (s8)sh2_r8(s, Rm + (op & 15)); COST(1); break; case 5: R0 = (s16)sh2_r16(s, Rm + (op & 15) * 2); COST(1); break;
		case 8: s->t = R0 == (u32)(s8)op; break;
		default: bad(s, op);
		}
		break;
	case 9: Rn = (s16)sh2_r16(s, s->pc + 4 + (op & 255) * 2); COST(1); break;
	case 12:
		switch (op >> 8 & 15) {
		case 0: sh2_w8(s, s->gbr + (op & 255), R0); break; case 1: sh2_w16(s, s->gbr + (op & 255) * 2, R0); break; case 2: sh2_w32(s, s->gbr + (op & 255) * 4, R0); break;
		case 4: R0 = (s8)sh2_r8(s, s->gbr + (op & 255)); COST(1); break; case 5: R0 = (s16)sh2_r16(s, s->gbr + (op & 255) * 2); COST(1); break; case 6: R0 = sh2_r32(s, s->gbr + (op & 255) * 4); COST(1); break;
		case 7: R0 = ((s->pc + 4) & ~3) + (op & 255) * 4; break;
		case 8: s->t = !(R0 & (op & 255)); break; case 9: R0 &= op & 255; break; case 10: R0 ^= op & 255; break; case 11: R0 |= op & 255; break;
		case 12: s->t = !(sh2_r8(s, s->gbr + R0) & (op & 255)); COST(2); break;
		case 13: a = s->gbr + R0; sh2_w8(s, a, sh2_r8(s, a) & op); COST(2); break; case 14: a = s->gbr + R0; sh2_w8(s, a, sh2_r8(s, a) ^ (op & 255)); COST(2); break; case 15: a = s->gbr + R0; sh2_w8(s, a, sh2_r8(s, a) | (op & 255)); COST(2); break;
		}
		break;
	case 13: Rn = sh2_r32(s, ((s->pc + 4) & ~3) + (op & 255) * 4); COST(1); break;
	case 14: Rn = (s32)(s8)op; break;
	default: bad(s, op);
	}
}
static void trap(Sh2 *s, u32 v, u32 pc) {
	s->r[15] -= 4; sh2_w32(s, s->r[15], s->sr | s->t); s->r[15] -= 4; sh2_w32(s, s->r[15], pc); s->pc = sh2_r32(s, s->vbr + v * 4); COST(8);
}
static void slot(Sh2 *s, u32 to) {
	u32 at = s->pc, op = FETCH(at + 2); s->pc = to - 2;   /* what the slot reads relative to the program counter */
	if (op >> 12 == 9 || op >> 12 == 13 || op >> 8 == 0xC7) { s->pc = to - 2; }
	one(s, op); s->pc = to;
}
#ifdef SH2_GHOST
static
#endif
void sh2_step(Sh2 *s) {
	u32 pc = s->pc, op = FETCH(pc), to;
	switch (op >> 12) {
	case 0:
		if ((op & 0xFF) == 0x03) { to = pc + 4 + Rn; s->pr = pc + 4; goto far; }      /* bsrf */
		if ((op & 0xFF) == 0x23) { to = pc + 4 + Rn; goto far; }
		if (op == 0x000B) { to = s->pr; goto far; }
		if (op == 0x002B) { to = sh2_r32(s, s->r[15]); u32 v = sh2_r32(s, s->r[15] + 4) & 0x3F3; s->r[15] += 8; s->sr = v & ~1; s->t = v & 1; COST(2); goto far; }
		break;
	case 4:
		if ((op & 0xFF) == 0x0B) { to = Rn; s->pr = pc + 4; goto far; }
		if ((op & 0xFF) == 0x2B) { to = Rn; goto far; }
		break;
	case 8:
		to = pc + 4 + (s8)op * 2;
		switch (op >> 8 & 15) {
		case 9: if (s->t) { s->pc = to; COST(3); } else { s->pc = pc + 2; COST(1); } return;
		case 11: if (!s->t) { s->pc = to; COST(3); } else { s->pc = pc + 2; COST(1); } return;
		case 13: if (s->t) goto far; s->pc = pc + 2; COST(1); return;
		case 15: if (!s->t) goto far; s->pc = pc + 2; COST(1); return;
		}
		break;
	case 10: to = pc + 4 + ((s32)(op << 20) >> 19); goto far;
	case 11: to = pc + 4 + ((s32)(op << 20) >> 19); s->pr = pc + 4; goto far;
	case 12: if (op >> 8 == 0xC3) { trap(s, op & 255, pc + 2); return; } break;
	}
	one(s, op); s->pc = pc + 2; return;
far:
	COST(1); slot(s, to);
}
#ifdef SH2_GHOST
#undef sh2_r16
#else
int sh2_interpret(Sh2 *s, int cycles) {
	if (cycles <= 0) return 0;
	s->left = s->slice = cycles;
	while (s->left > 0) {
		if (s->level > (int)SH2_LEVEL(s)) sh2_take_irq(s);
		if (s->asleep) { s->left = 0; break; }
		sh2_step(s);
	}
	int d = cycles - s->left; s->done += d; s->left = s->slice = 0; return d;
}
#endif
