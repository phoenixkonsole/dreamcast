/* For tools/natives.py: reads functions (words, kind, code) and looks which of sys/native.c does the same, with many arguments.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sys/native.h"
#include "../sys/draw.h"
#define AT 0x80100000u
#define DATA 0x200000u
#define ROOM 0x3000u
int voice_start(u32 a, u32 n, int k, int l, u32 h, int x, int y) { (void)a; (void)n; (void)k; (void)l; (void)h; (void)x; (void)y; return -1; } void voice_change(int v, u32 h, int l, int r) { (void)v; (void)h; (void)l; (void)r; } void voice_stop(int v) { (void)v; } void voice_on(int v) { (void)v; }
const u8 *font_glyph(int c) { (void)c; return 0; }
void gc_text(const char *t, int n) { fwrite(t, 1, n, stderr); } int ram_there(u32 a) { (void)a; return 1; } void audio_out(u32 m, u32 b, u32 r) { (void)m; (void)b; (void)r; }
void draw_look(const Look *l) { (void)l; } int draw_full(void) { return 0; } int draw_count(int l) { (void)l; return 0; } void draw_threshold(int a) { (void)a; } Corner *draw_room(int n) { static Corner c[1000]; (void)n; return c; } void draw_done(int n) { (void)n; }
void draw_rows(int t, int y, int n, const u16 *s) { (void)t; (void)y; (void)n; (void)s; } int draw_texture(int o, int w, int h, int f) { (void)o; (void)w; (void)h; (void)f; return 0; } void draw_free(int i) { (void)i; } void draw_drop(void) {} void draw_show(int s) { (void)s; }
int draw_shot(int o, int w, int h, float x, float y) { (void)o; (void)w; (void)h; (void)x; (void)y; return 0; } void draw_shot_size(int t, int *w, int *h) { (void)t; *w = *h = 8; } void draw_memory(const u32 *m, int w, int h, int s) { (void)m; (void)w; (void)h; (void)s; }
static u32 seed = 1; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static u8 before[ROOM], after[ROOM];
enum { MOVE, COPY, SET, LENGTH, TEXTS, COMPARE, FLUSH, FORGET };
static int once(int f, int kind) {                  /* 1: the same */
	static const int lengths[] = { 0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 31, 32, 33, 64, 100, 255, 1000, 3000 };
	int text = f == LENGTH || f == TEXTS || f == COMPARE; u32 n = rnd() & 1 ? (u32)lengths[rnd() % 19] : rnd() % 300, a = DATA + 64 + rnd() % 64, b = rnd() % 3 ? DATA + 0x1800 + rnd() % 64 : DATA + 64 + rnd() % 400;
	if (!(rnd() % 4)) a &= ~3u, b &= ~3u; if (f == COPY && b < DATA + 0x1000) { u32 t = b; b = DATA + 0x1800; if (rnd() & 1) b = a, a = t + 0x1800; }
	for (u32 i = 0; i < ROOM; i += 4) RAM32(DATA + i) = text ? 0x41424344 + (rnd() % 64 ? 0 : rnd() & 0x83838383) : rnd();
	if (text) { for (u32 i = 0; i < n + 8; i++) RAM8(b + i) = RAM8(a + i); if (rnd() % 3) RAM8(a + n) = 0; if (rnd() % 3) RAM8(b + n) = 0; if (rnd() % 2) RAM8(b + rnd() % (n + 1)) = rnd(); RAM8(a + 2000) = RAM8(b + 2000) = 0; }
	memcpy(before, ram + DATA, ROOM); u32 args[3] = { a | 0x80000000, f == SET ? rnd() : f == LENGTH ? rnd() % 40 : kind ? n : b | 0x80000000, n };
	cpu_reset(AT); cpu.msr = MSR_DR | MSR_FP; for (int i = 0; i < 32; i++) cpu.r[i] = rnd(); cpu.r[1] = 0x80180000; cpu.r[3] = args[0]; cpu.r[4] = args[1]; cpu.r[5] = args[2]; cpu.lr = 0x80000F00; u32 keep[32]; memcpy(keep, cpu.r, sizeof keep); cpu.left = 1 << 30; u32 low = ~0u, high = 0;
	for (int i = 0; cpu.pc != 0x80000F00; i++) { u32 p = PHYS(cpu.pc); if (i > 60000 || p < 0x100000 || p > 0x110000) return 0; u32 op = RAM32(p); if (op == 0x44000002) { cpu.pc += 4; continue; } if ((op & 0xFFE007FF) == (kind == 2 ? 0x7C0007AC : 0x7C0000AC) || (kind == 1 && ((op & 0xFFE007FF) == 0x7C00006C || (op & 0xFFE007FF) == 0x7C0003AC))) { u32 l = ((op >> 16 & 31 ? cpu.r[op >> 16 & 31] : 0) + cpu.r[op >> 11 & 31]) & ~31u; if (l < low) low = l; if (l > high) high = l; } cpu_step(op); cpu.pc = cpu.npc; }
	if (kind && (n ? low != (args[0] & ~31u) || high < ((args[0] + n - 1) & ~31u) || high > ((args[0] + n + 31) & ~31u) : high != 0 && high != (args[0] & ~31u))) return 0;
	u32 result = cpu.r[3]; for (int i = 13; i < 32; i++) if (cpu.r[i] != keep[i]) return 0; if (cpu.r[1] != keep[1]) return 0;
	memcpy(after, ram + DATA, ROOM); memcpy(ram + DATA, before, ROOM);
	memcpy(cpu.r, keep, sizeof keep); int done = natives[f].run(); cpu.r[1] = keep[1]; if (!done) return 0; if (memcmp(after, ram + DATA, ROOM)) return 0;
	return kind || cpu.r[3] == result;
}
static float much(void) { return (float)(s32)rnd() / 268435456.f; }
static int matrices(int f, int words) {             /* the same but for the last bits? */
	for (u32 i = 0; i < ROOM; i += 4) RAM32(DATA + i) = 0; u32 at[3]; for (int k = 0; k < 3; k++) { at[k] = DATA + (rnd() % 3 ? k : rnd() % 3) * 64; } for (u32 i = 0; i < 192; i += 4) { float x = much(); memcpy(&RAM32(DATA + i), &x, 4); }
	memcpy(before, ram + DATA, ROOM); cpu_reset(AT); cpu.msr = MSR_DR | MSR_FP; u32 far[32] = { 0 }; cpu.r[1] = 0x80180000; far[13] = cpu.r[13] = 0x80190000; for (int k = 0; k < 3; k++) cpu.r[3 + k] = at[k] | 0x80000000; cpu.lr = 0x80000F00; cpu.left = 1 << 30;
	for (int i = 0; i < words; i++) { u32 w = RAM32((AT & 0xFFFFFF) + i * 4), o = w >> 26, d = w >> 21 & 31, a = w >> 16 & 31; if (o == 15 && !a) far[d] = w << 16; else if (o == 14 && a == d && far[a]) far[a] += (s16)w; else if (o == 56 && a > 5 && far[a]) { u32 p = PHYS(far[a] + ((s32)(w << 20) >> 20)); if (p > RAM_SIZE - 8 || (p + 8 > (AT & 0xFFFFFF) && p < (AT & 0xFFFFFF) + words * 4) || (p + 8 > DATA && p < DATA + ROOM)) return 0; RAM32(p) = 0; RAM32(p + 4) = 0x3F800000; } }
	u32 keep[32]; memcpy(keep, cpu.r, sizeof keep); for (int i = 0; cpu.pc != 0x80000F00; i++) { u32 p = PHYS(cpu.pc); if (i > 1000 || p < 0x100000 || p > 0x110000) return 0; cpu_step(RAM32(p)); cpu.pc = cpu.npc; }
	memcpy(after, ram + DATA, ROOM); memcpy(ram + DATA, before, ROOM); memcpy(cpu.r, keep, sizeof keep); if (!natives[f].run()) return 0;
	for (u32 i = 0; i < ROOM; i += 4) { float x, y; memcpy(&x, after + i, 4); memcpy(&y, ram + DATA + i, 4); float d = x - y; if (!(d < 1e-3f && d > -1e-3f)) return 0; } return 1;
}
int main(void) {
	u32 h[2]; static u32 code[4096]; ram = malloc(RAM_SIZE + 64);  memset(ram, 0, RAM_SIZE);
	while (fread(h, 4, 2, stdin) == 2) {
		if (h[0] > 4096 || fread(code, 4, h[0], stdin) != h[0]) return 1; memcpy(ram + (AT & 0xFFFFFF), code, h[0] * 4); int is = -1;
		for (int f = 0; f < native_count && is < 0; f++) { if (h[1] != (f >= FLUSH ? (u32)f - FLUSH + 1 : 0)) continue; int ok = 1; memcpy(ram + (AT & 0xFFFFFF), code, h[0] * 4); seed = 12345 + f; for (int k = 0; k < 3000 && ok; k++) ok = h[1] == 3 ? matrices(f, h[0]) : once(f, h[1]); if (ok) is = f; }
		if (is < 0) printf("-- %u bytes, %08x %08x: unknown\n", h[0] * 4, code[0], code[1]); else printf("{ 0x%08X, 0x%08X, %u, %d }, /* %s\n", code[0], native_sum(AT & 0xFFFFFF, h[0]), h[0], is, natives[is].name);
	}
	return 0;
}
