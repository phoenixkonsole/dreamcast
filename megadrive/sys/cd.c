/* The Mega CD: the second 68000, its memory, the gate array and the chip that turns and scales pictures.
 * (c) 2026 Pascal Papara, GPL v2 or later */
#include <stdlib.h>
#include <string.h>
#include "cd.h"
#include "state.h"
#include "firmware.h"
struct Cd cd;
#define REG(a) cd.r[(a) >> 1 & 0xFF]

/* ---- memory */
static u8 *bank_of(int sub) { return cd.word + ((cd.ret ^ sub) & 1) * 0x20000; }
void cd_map(void) {
	int p = cd.bank * 2;
	m68k_map(&cpu_main, 0, 1, cd.boot, 1); m68k_map(&cpu_main, 0, 1, NULL, 2);
	m68k_map(&cpu_main, 2, 3, cd.prg + p * 0x10000, 3);
	for (int i = 4; i < 0x20; i++) m68k_map(&cpu_main, i, i, NULL, 3);
	if (cd.mode1m) { m68k_map(&cpu_main, 0x20, 0x21, bank_of(0), 3); m68k_map(&cpu_main, 0x22, 0x23, NULL, 3); m68k_map(&cpu_sub, 8, 0xB, NULL, 3); m68k_map(&cpu_sub, 0xC, 0xD, bank_of(1), 3); }
	else { m68k_map(&cpu_main, 0x20, 0x23, cd.word, 3); m68k_map(&cpu_sub, 8, 0xB, cd.word, 3); m68k_map(&cpu_sub, 0xC, 0xD, NULL, 3); }
}
static void word_mode(int one) {                  /* the words of one piece lie in both banks by turns */
	static u8 *t; u16 *w = (u16 *)cd.word;
	if (one == cd.mode1m) return;
	cd.mode1m = one;
	if (!t && !(t = malloc(0x40000))) return;
	u16 *s = (u16 *)t; memcpy(t, w, 0x40000); m68k_touch(cd.word, 0x40000);
	if (one) for (int i = 0; i < 0x10000; i++) { w[i] = s[i * 2]; w[0x10000 + i] = s[i * 2 + 1]; }
	else for (int i = 0; i < 0x10000; i++) { w[i * 2] = s[i]; w[i * 2 + 1] = s[0x10000 + i]; }
}
static u32 cell_address(u32 a) {                  /* 0x220000..: the same bitmap, its cells one below the other */
	u32 o = a & 0x1FFFF, base, v;
	if (o < 0x10000) base = 0, v = 256; else if (o < 0x18000) base = 0x10000, v = 128; else if (o < 0x1C000) base = 0x18000, v = 64;
	else if (o < 0x1E000) base = 0x1C000, v = 32; else base = 0x1E000, v = 32;
	o -= base; u32 line = o >> 2; return base + (line % v) * 256 + (line / v) * 4 + (o & 3);
}
static u8 *dot(u32 a) { return bank_of(1) + ((a >> 1 & 0x1FFFF) ^ 1); }
static void dot_write(u32 a, u32 v) {             /* a byte for each point, with rules what to keep */
	u8 *p = dot(a); int pm = REG(2) >> 3 & 3; u32 old = *p, now; v &= 15;
	u32 was = a & 1 ? old & 15 : old >> 4;
	if ((pm == 1 && was) || (pm == 2 && !v)) return;
	now = a & 1 ? (old & 0xF0) | v : (old & 15) | v << 4; *p = now;
}
/* ---- interrupts of the sub processor */
static void sub_irq(void) {
	int m = cd.irq & REG(0x32), l = 0; for (int i = 6; i; i--) if (m >> i & 1) { l = i; break; }
	if (cpu_sub.IRQLine != l) m68k_irq(&cpu_sub, l);
}
void cd_irq(int n) { if (REG(0x32) >> n & 1) { cd.irq |= 1 << n; sub_irq(); } }
static s32 sub_ack(s32 level) {
	cd.irq &= ~(1 << level); if (level == 2) REG(0) &= ~0x100;
	int m = cd.irq & REG(0x32), l = 0; for (int i = 6; i; i--) if (m >> i & 1) { l = i; break; }
	cpu_sub.IRQLine = l; return C68K_INT_ACK_AUTOVECTOR;
}
/* ---- turning and scaling. Where a pixel of a stamp lies is the sum of what its two coordinates say, whichever way the stamp is turned */
static s16 stamp_x[2][8][32], stamp_y[2][8][32];
static void stamp_places(int shift) {
	int m = (1 << shift) - 1;
	for (int t = 0; t < 8; t++) for (int i = 0; i <= m; i++) {
#define ACROSS(a) (((a) >> 3 << (shift - 3)) * 64 + ((a) & 7))      /* cells one below the other, then the next column */
#define DOWN(b) (((b) >> 3) * 64 + ((b) & 7) * 8)
		int a = t & 4 ? m - i : i; s16 *x = &stamp_x[shift - 4][t][i], *y = &stamp_y[shift - 4][t][i];
		switch (t & 3) { case 0: *x = ACROSS(a); *y = DOWN(i); break; case 1: *x = DOWN(m - a); *y = ACROSS(i); break; case 2: *x = ACROSS(m - a); *y = DOWN(m - i); break; case 3: *x = DOWN(a); *y = ACROSS(m - i); break; }
		*(t & 1 ? y : x) ^= 2;                    /* the bytes of a word are the other way round */
	}
}
/* pixels of one stamp, one byte for each, as long as the line stays in it. Inside of the loop the place is counted from the corner of the stamp */
typedef struct { u32 x, y, dx, dy, other; } Trace;
static u8 *__attribute__((noinline, optimize("O2"))) stamp_run(Trace *t, u8 *o, u8 *end, const u8 *cell, const s16 *tx, const s16 *ty) {
	const u32 other = t->other, cx = t->x & other, cy = t->y & other, dx = t->dx, dy = t->dy; u32 x = t->x - cx, y = t->y - cy; int n = end - o;
#ifdef __sh__
	__asm__ volatile (
		"1:	mov	%0, r0\n	shlr16	r0\n	add	r0, r0\n	mov.w	@(r0, %6), r1\n"
		"	mov	%1, r0\n	shlr16	r0\n	add	r0, r0\n	mov.w	@(r0, %7), r0\n"
		"	add	%4, %0\n	add	r1, r0\n	add	%5, %1\n	shlr	r0\n"
		"	mov.b	@(r0, %8), r0\n	mov	%0, r1\n	bt/s	2f\n	or	%1, r1\n"
		"	shlr2	r0\n	shlr2	r0\n"
		"2:	mov.b	r0, @%2\n	tst	%9, r1\n	bf/s	3f\n	add	#1, %2\n"
		"	dt	%3\n	bf	1b\n3:\n"
		: "+r"(x), "+r"(y), "+r"(o), "+r"(n) : "r"(dx), "r"(dy), "r"(tx), "r"(ty), "r"(cell), "r"(other) : "r0", "r1", "t", "memory");
#else
	do {
		u32 at = tx[x >> 16] + ty[y >> 16]; x += dx; y += dy; s32 c = (s8)cell[at >> 1]; if (!(at & 1)) c >>= 4; *o++ = c;      /* the upper half of the byte is for nobody */
		if ((x | y) & other) break;
	} while (--n);
#endif
	t->x = x + cx; t->y = y + cy; return o;
}
void __attribute__((optimize("O2"))) cd_scale(void) {
	static const u16 nothing[256]; static u8 room[540] __attribute__((aligned(4))); if (!stamp_x[0][0][2]) { stamp_places(4); stamp_places(5); }
	u32 v = (REG(0x66) << 2) & 0x3FFFE; int w = REG(0x62) & 0x1FF, h = (REG(0x64) - 1 & 0xFF) + 1, ctl = REG(0x58);
	int big = ctl & 2 ? 1 : 0, wide = ctl & 4, pm = REG(2) >> 3 & 3; u16 *ram = (u16 *)cd.word;
	const int shift = 4 + big, map_bits = (wide ? 12 : 8) - shift; const u32 most = wide ? 4095 : 255, keep = ctl & 1 ? most : 0x1FFF, m = (1 << shift) - 1;
	u32 map = ((REG(0x5A) << 2) & (wide ? big ? 0x38000 : 0x20000 : big ? 0x3FF80 : 0x3FE00)) >> 1; Trace r; r.other = ~(m << 16 | 0xFFFF);
	int cells = (REG(0x5C) & 31) + 1, off = REG(0x60), ox = off & 7; u32 start = (REG(0x5E) << 2) & 0x3FFE0;
	for (int y = 0; y < h && w; y++) {
		const u16 *t = ram + ((v + y * 8) >> 1 & 0x1FFFF); r.x = t[0] << 13; r.y = t[1] << 13; r.dx = (s16)t[2] * 32; r.dy = (s16)t[3] * 32;      /* whole pixels in bits 16 to 28 */
		for (u8 *o = room + ox, *end = o + w; o != end; ) {
			u32 a = r.x >> 16 & keep, b = r.y >> 16 & keep, s = (a | b) > most ? 0 : ram[map + (b >> shift << map_bits | a >> shift) & 0x1FFFF], turn = s >> 13; s &= big ? 0x7FC : 0x7FF;
			o = stamp_run(&r, o, end, (const u8 *)(s ? ram + (s << 6) : nothing), stamp_x[big][turn], stamp_y[big][turn]);
		}
		u32 out = (start >> 1) + ((off >> 3 & 7) + y) * 2; const u32 *f = (const u32 *)room + (ox >> 2);
		for (int p = ox & ~3; p < ox + w; p += 4) {
			u32 c = *f++ & 0x0F0F0F0F; c = c >> 8 & 0xFF00FF | (c & 0xFF00FF) << 8; c = c >> 16 | c << 16; c = (c | c >> 4) & 0xFF00FF; c = (c | c >> 8) & 0xFFFF;      /* four bytes to four times four bits */
			u16 *d = ram + (out + (p >> 3) * cells * 16 + (p >> 2 & 1) & 0x1FFFF); u32 mask = 0xFFFF; if (p < ox) mask >>= (ox - p) * 4; if (p + 4 > ox + w) mask &= 0xFFFF << (p + 4 - ox - w) * 4;
			if (pm == 1 || pm == 2) { u32 q = pm == 1 ? *d : c; q |= q >> 1; q |= q >> 2; q = (q & 0x1111) * 15; mask &= pm == 1 ? ~q : q; }
			if (mask == 0xFFFF) *d = c; else *d = (*d & ~mask) | (c & mask);
		}
	}
	cd.gfx_left = w * h * 4; REG(0x58) |= 0x8000; REG(0x64) = 0;
}
/* ---- registers. The main processor sees its own view of the first ones */
static void memory_write(u32 v, int sub) {
	int one = sub ? v >> 2 & 1 : cd.mode1m;
	if (sub) {
		REG(2) = (REG(2) & ~0x18) | (v & 0x18);
		if (one) { cd.ret = v & 1; cd.dmna = 0; }
		else if (cd.mode1m) { cd.ret = v & 1; if (cd.ret) cd.dmna = 0; }
		else if (v & 1) { cd.ret = 1; cd.dmna = 0; }
	} else {
		cd.bank = v >> 6 & 3;
		if (one) { if (!(v & 2)) cd.dmna = 1; }                     /* asks for the other bank */
		else if (v & 2) { cd.dmna = 1; cd.ret = 0; }
	}
	if (one != cd.mode1m) word_mode(one);
	cd_map();
}
static u32 memory_read(int main) { return (main ? cd.bank << 6 : REG(2) & 0x18) | cd.mode1m << 2 | cd.dmna << 1 | cd.ret; }
/* A loop that asks the same register again and again and gets the same answer: nobody knows here when that changes, so the
 * longer it waits the bigger the steps, up to an eighth of what it has waited */
#ifndef POLL
#define POLL 1
#endif
static struct Poll { u32 a, v; int last, by, times; } polls[3][32], waits[16];      /* of the sub processor, of the main one */
static void polled(int who, c68k_struc *c, u32 a, u32 v, int now, int frame) {
	struct Poll *q = polls[who] + (a >> 1 & 31); int d = now - q->last; if (d < 0) d += frame;
	if (a == q->a && v == q->v && (d == q->by || d < 100 && q->times > 24) && d > 0 && d < 100) { if (++q->times > 24 && POLL) { int n = q->times >> 3; if (n > 40) n = 40; n *= d; m68k_take(c, n); now += n; } if (q->by != d && q->times < 24) q->by = d; }
	else { q->a = a; q->v = v; q->by = d; q->times = 0; }
	q->last = now;
}
static u32 main_value(u32 a) {
	switch (a & ~1) {
	case 0: return (REG(0x32) & 4 ? 0x8000 : 0) | (REG(0) & 0x100) | cd.sub_bus << 1 | !cd.sub_reset;
	case 2: return (REG(2) & 0xFF00) | memory_read(1);
	case 4: return REG(4) & 0xFF00;
	case 6: return REG(6);
	case 8: if (!(a & 1)) REG(8) = cdc_host(); return REG(8);
	case 0xC: return cd.stopwatch & 0xFFF;
	}
	return a < 0x30 ? REG(a & ~1) : 0;
}
/* the main processor waits: the other one goes on in small steps until there is another answer or the line is over */
static u32 main_waits(u32 a, u32 v) {
	struct Poll *q = waits + (a & 15); int now = md_now(), d = now - q->last; if (d < 0) d += md.cycles * vdp.total;
	if (a == q->a && v == q->v && d > 0 && d < 160 && (d == q->by || q->times > 8)) {
		if (++q->times > 8 && POLL && (a & ~1) != 8) for (int left = m68k_left(&cpu_main), n = 0, step = q->times < 40 ? 64 : 160; n < left && v == q->v; n += step) { m68k_take(&cpu_main, step); now += step; cd_sync(); v = main_value(a); }
		else q->by = d;
	} else { q->a = a; q->by = d; q->times = 0; }
	q->v = v; q->last = now; return v;
}
u32 cd_main_read(u32 a) {
	if (a < 0x800000) {
		if (a >= 0x220000 && a < 0x240000 && cd.mode1m) return bank_of(0)[cell_address(a) ^ 1];
		return 0xFF;
	}
	cd_sync(); a &= 0x3F; u32 v = main_waits(a, main_value(a));
	return a & 1 ? v & 255 : v >> 8;
}
void cd_main_write(u32 a, u32 v, int size) {
	if (a < 0x800000) {
		if (a >= 0x220000 && a < 0x240000 && cd.mode1m) { u8 *b = bank_of(0); if (size == 2) *(u16 *)(b + cell_address(a & ~1)) = v; else b[cell_address(a) ^ 1] = v; }
		return;
	}
	cd_sync(); a &= 0x3F;
	if (size == 2) {
		if (a >= 0x10 && a < 0x20) { REG(a) = v; return; }
		if (a == 6) { REG(6) = v; return; }
		cd_main_write(0xA12000 | a, v >> 8, 1); if (a != 0xE) cd_main_write(0xA12001 | a, v & 255, 1); return;
	}
	v &= 255;
	switch (a) {
	case 0: if (v & 1) { REG(0) |= 0x100; cd_irq(2); } break;
	case 1: {
		int reset = !(v & 1); cd.sub_bus = v >> 1 & 1;
		if (cd.sub_reset && !reset) m68k_reset(&cpu_sub);
		cd.sub_reset = reset; break; }
	case 2: REG(2) = (REG(2) & 255) | v << 8; break;
	case 3: memory_write(v, 0); break;
	case 6: REG(6) = (REG(6) & 255) | v << 8; break;
	case 7: REG(6) = (REG(6) & 0xFF00) | v; break;
	case 0xE: case 0xF: REG(0xE) = (REG(0xE) & 255) | v << 8; break;
	default: if (a >= 0x10 && a < 0x20) REG(a) = a & 1 ? (REG(a) & 0xFF00) | v : (REG(a) & 255) | v << 8;
	}
}
#define RATIO 104298                              /* the sub processor runs at 12.5 MHz: 12.5 / 7.670453, 16 bits behind the point */
static int sub_all;                              /* cycles before this slice */
static int sub_now(void) { return m68k_done(&cpu_sub); }
static u32 gate_read(u32 a) {
	a &= 0x1FE;
	switch (a) {
	case 0: return 1 | (REG(0) & 0x300) & 0x300;
	case 2: return (REG(2) & 0xFF00) | memory_read(0);
	case 8: return REG(8) = cdc_host();
	case 0xC: return (cd.stopwatch + sub_now() / 384) & 0xFFF;
	case 0x58: return REG(0x58);
	}
	if (a >= 0x50 && a < 0x58) {                  /* the letters in colour */
		int bits = REG(0x4E) >> (12 - (a - 0x50) * 2) & 15, c = REG(0x4C); u32 v = 0;
		for (int i = 0; i < 4; i++) v |= (bits >> i & 1 ? c >> 4 & 15 : c & 15) << i * 4;
		return v;
	}
	return a < 0x200 ? cd.r[a >> 1] : 0;
}
static void gate_write(u32 a, u32 v, u32 mask) {   /* mask: the bytes that are written */
	a &= 0x1FE; u32 n = (cd.r[a >> 1] & ~mask) | (v & mask);
	switch (a) {
	case 0: if (mask & 0xFF00) REG(0) = (REG(0) & 0xFF) | (REG(0) & 0x100) | (n & 0x200); return;
	case 2: if (mask & 255) memory_write(v & 255, 1); return;
	case 4: if (mask & 0xFF00) { REG(4) = v & 0x700; cd.dc.open = 0; } if (mask & 255) REG(4) = (REG(4) & 0xFF00) | (v & 255); return;
	case 0xC: cd.stopwatch = -(sub_now() / 384); return;
	case 0xE: REG(0xE) = (REG(0xE) & 0xFF00) | (mask == 0xFF00 ? v >> 8 : v & 255); return;
	case 0x30: REG(0x30) = n & 255; cd.timer = (n & 255) * 384; return;
	case 0x32: REG(0x32) = n & 0x7E; cd.irq &= n; sub_irq(); return;
	case 0x34: REG(0x34) = n & 0x7FFE; return;
	case 0x58: REG(0x58) = (REG(0x58) & 0x8000) | (n & 7); return;
	case 0x66: REG(0x66) = n & 0xFFFE; cd_scale(); return;
	}
	if (a >= 0x10 && a < 0x20) return;
	cd.r[a >> 1] = n;
}
static u32 sub_read16(u32 a) {
	if (a >= 0xFF8000) { u32 v = gate_read(a); polled(1, &cpu_sub, a, v, sub_all + sub_now(), 0); return v; }
	if (a >= 0xFF0000) { u32 v = pcm_read(a >> 1 & 0x1FFF); if (a < 0xFF0040) polled(2, &cpu_sub, a, v, sub_all + sub_now(), 0); return v << 8 | v; }
	if (a >= 0xFE0000) { u32 v = cd.bram[a >> 1 & 0x1FFF]; return v << 8 | v; }
	if (a >= 0x80000 && a < 0xC0000 && cd.mode1m) { u32 v = *dot(a); return v >> 4 << 8 | (v & 15); }
	return 0xFFFF;
}
static u32 sub_read8(u32 a) {
	if (a >= 0xFF8000 && (a & 0x1FE) == 8) { static u32 half; if (!(a & 1)) half = gate_read(a); return a & 1 ? half & 255 : half >> 8; }
	u32 v = sub_read16(a & ~1); return a & 1 ? v & 255 : v >> 8;
}
static void sub_write8(u32 a, u32 v) {
	if (a >= 0xFF8000) gate_write(a, v | v << 8, a & 1 ? 0xFF : 0xFF00);
	else if (a >= 0xFF0000) { if (a & 1) pcm_write(a >> 1 & 0x1FFF, v); }
	else if (a >= 0xFE0000) { if (a & 1 && cd.bram[a >> 1 & 0x1FFF] != v) { cd.bram[a >> 1 & 0x1FFF] = v; cd.bram_dirty = 1; } }
	else if (a >= 0x80000 && a < 0xC0000 && cd.mode1m) dot_write(a, v);
}
static void sub_write16(u32 a, u32 v) {
	if (a >= 0xFF8000) { gate_write(a, v, 0xFFFF); return; }
	if (a >= 0x80000 && a < 0xC0000 && cd.mode1m) { dot_write(a, v >> 8); dot_write(a + 1, v); return; }
	sub_write8(a + 1, v & 255);
}
/* ---- time */
static void run_sub(int n) {
	cd.over += n; if (cd.over <= 0) return;
	if (cd.sub_reset || cd.sub_bus) { cd.over = 0; return; }
	int d = m68k_run(&cpu_sub, cd.over); cd.over -= d; sub_all += d;
}
void cd_sync(void) {
	if (cpu_sub.Status & C68K_RUNNING) return;
	int now = md_now(), n = now - cd.sub_at; if (n < 24) return;
	cd.sub_at = now; run_sub((int)((s64)n * RATIO >> 16));
}
static int part;                                 /* of a step of the stopwatch */
void cd_line(int cycles) {
	if (md.line & 1 || md.line >= vdp.lines - 1) cd_sync();
	int s = (int)((s64)cycles * RATIO >> 16);
	part += s; cd.stopwatch = (cd.stopwatch + part / 384) & 0xFFF; part %= 384;
	if (REG(0x30)) { cd.timer -= s; if (cd.timer <= 0) { cd.timer += (REG(0x30) + 1) * 384; if (cd.timer <= 0) cd.timer = 1; cd_irq(3); } }
	if (cd.gfx_left > 0) { cd.gfx_left -= s; if (cd.gfx_left <= 0) { REG(0x58) &= 0x7FFF; cd_irq(1); } }
	cd.tick += s; if (cd.tick >= 166667) { cd.tick -= 166667; cdbios_tick(); if (REG(0x36) & 4) cd_irq(4); }
	if (md.line == vdp.total - 1) { cd.sub_at -= md.cycles * vdp.total; pcm_run(1 << 20); }
}
static void spread(u16 *to, const u16 *s, int n) {
	const u16 *e = s + n;
	while (s < e) { int k = *s++; if (k) { memcpy(to, s, k * 2); to += k; s += k; } else { k = *s++; while (k--) *to++ = *s; s++; } }
}
static void sub_reset_line(void) { }
int cd_init(void) {
	if (!cd.prg) {
		cd.prg = md_prg; cd.word = md_word; cd.bram = calloc(1, 0x2000); cd.boot = calloc(1, 0x20000);
		if (!cd.bram || !cd.boot) return -1;
		spread((u16 *)cd.boot, firmware_main, sizeof firmware_main / 2);
	}
	m68k_init(&cpu_sub);
	cpu_sub.Read_Byte = sub_read8; cpu_sub.Read_Word = sub_read16; cpu_sub.Write_Byte = sub_write8; cpu_sub.Write_Word = sub_write16;
	cpu_sub.Interrupt_CallBack = sub_ack; cpu_sub.Reset_CallBack = sub_reset_line; cpu_sub.hle = cdbios_sub; cpu_main.hle = cdbios_main;
	return cddisc.tracks ? 0 : -1;
}
void cd_reset(void) {
	u8 *keep[4] = { cd.prg, cd.word, cd.bram, cd.boot }; int volume = 1024;
	memset(&cd, 0, sizeof cd); cd.prg = keep[0]; cd.word = keep[1]; cd.bram = keep[2]; cd.boot = keep[3]; cd.da.volume = cd.da.fade_to = volume;
	memset(cd.prg, 0, 0x80000); memset(cd.word, 0, 0x40000); m68k_touch(cd.prg, 0xC0000);
	spread((u16 *)cd.prg, firmware_sub, sizeof firmware_sub / 2);
	m68k_map(&cpu_sub, 0, 7, cd.prg, 3); cd.sub_reset = 1; cd.ret = 1; pcm_reset(); cdbios_reset(); cd_map();
}
/* ---- saved states. The memory of the discs is not part of it: it belongs to all of them. A load needs the disc that was in */
void cd_state(State *s) {
	struct Cd *c = &cd; u8 *prg = cd.prg, *word = cd.word, *bram = cd.bram, *boot = cd.boot; int dirty = cd.bram_dirty, at = cdisc_music_at();
	STATE(s, cd); STATE(s, part); STATE(s, at); pcm_state(s); cdbios_state(s); cd.prg = prg; cd.word = word; cd.bram = bram; cd.boot = boot; cd.bram_dirty = dirty;
	if (s->mode != STATE_LOAD || s->bad) return;
	memset(polls, 0, sizeof polls); memset(waits, 0, sizeof waits); cd_map(); cdisc_music_stop(); cdisc_volume(cd.da.volume);
	if (cd.da.playing && at >= 0) { cd.da.fresh = 8; cdisc_music(at, cd.da.to, 0); if (cd.da.paused) cdisc_music_pause(1); }
	if (cd.dc.on) cdisc_ahead(cd.dc.lba);
}
