/* Random programs for the 68000 through C68k and through the recompiler, on the Dreamcast: make -C neogeo jit-test
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <kos.h>
#include <stdlib.h>
#include <string.h>
#include "neo.h"
#include "../sys/draw.h"
#include "c68k/c68k.h"
#include "m68kjit.h"
#define SoundRam neo.ram
#define SIZE RAM_SIZE
/* words anywhere may be written: put those back that have changed */
static void back(const u8 *was) { u32 *a = (u32 *)neo.ram; const u32 *b = (const u32 *)was; for (int i = 0; i < RAM_SIZE / 4; i++) if (a[i] != b[i]) a[i] = b[i]; }
static u32 seed;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
static u32 in(u32 n) { return (rnd() >> 7) % n; }
#define CODE 0x60000
static u16 prog[1024]; static int len;
static void w(u32 v) { prog[len++] = v; }
static u32 sum;                                    /* of the colours: writes outside of RAM go there */
static u16 pal[4096];
void gfx_spr_write(u32 a, const u8 *p, u32 n) { } void gfx_spr_read(u32 a, u8 *p, u32 n) { while (n--) *p++ = a++ * 0x9E3779B1u >> 24; } void gfx_fix_changed(u32 a, u32 n) { }
int gfx_keep_sprite(int i, int line) { return 1; } int gfx_keep_colours(int n, int line) { return 1; }
void gfx_begin(void) { } void gfx_end(void) { } void gfx_sprites(int a, int b) { } void gfx_fix(int a, int b) { }
int disc_read(u32 s, void *to, u32 n) { return 1; } void cdda_play(int t, int l) { } void cdda_pause(void) { } void cdda_resume(void) { }
const u8 *pcm_part(int w, u32 at) { return neo.pcm[0]; }
void neo_say(const char *f, ...) { } void sound_out(int n) { } void sound_catch_up(void) { }

static int modes(int mode, int reg, int size) {        /* the words behind an instruction */
	if (mode == 5 || (mode == 7 && reg == 2)) w((s16)(in(200) - 100));
	else if (mode == 6 || (mode == 7 && reg == 3)) w(rnd() & 0xF8FF);
	else if (mode == 7 && reg == 0) w(0x2000 + in(0x4000));
	else if (mode == 7 && reg == 1) { if (in(3)) { w(2); w(in(0x4000)); } else { w(0x40 - in(2) * 0x20); w(in(0x800) & ~1 | in(2)); } }
	else if (mode == 7 && reg == 4) { if (size == 2) w(rnd()); w(rnd()); }
	return 0;
}
static u16 ones[1024][2]; static int nones;
static void one_(void);
static void one(void) { int at = len; one_(); ones[nones][0] = at; ones[nones++][1] = len - at; }
static void one_(void) {
	for (;;) {
		u32 op = rnd() >> 11 & 0xFFFF; int g = op >> 12, sz = op >> 6 & 3, mode = op >> 3 & 7, reg = op & 7, opm = op >> 6 & 7;
		int size = sz, first = -1;
		if ((op & 0x3F) > 0x3C) continue;
		if (mode == 1 && g != 14 && in(3)) continue;
		switch (g) {
		case 0:
			if (op & 0x100) { if (mode == 1 || (op & 0x3F) > (sz ? 0x39 : 0x3B)) continue; size = 0; break; }
			if ((op >> 9 & 7) == 4) { first = rnd() & 255; size = 0; if (mode == 1 || (op & 0x3F) > (sz ? 0x39 : 0x3B)) continue; break; }
			if (sz == 3 || (op >> 9 & 7) == 7 || mode == 1 || (op & 0x3F) > 0x39) continue;
			first = -2; break;
		case 1: case 2: case 3: {
			int dm = op >> 6 & 7, dr = op >> 9 & 7; size = g == 1 ? 0 : g == 2 ? 2 : 1;
			if ((g == 1 && (dm == 1 || mode == 1)) || (dm == 7 && dr > 1)) continue;
			w(op); modes(mode, reg, size); modes(dm, dr, size); return; }
		case 4: {
			int k = op >> 6 & 63;
			if ((op & 0x1C0) == 0x1C0) { if (mode < 2 || mode == 3 || mode == 4 || (op & 0x3F) == 0x3C) continue; break; }
			if (k == 022 && 0) continue;
			if (k == 010 || k == 011 || k == 012 || k == 020 || k == 021 || k == 022 || k == 030 || k == 031 || k == 032 || k == 050 || k == 051 || k == 052 || k <= 2) { if (mode == 1 || (op & 0x3F) > 0x39) continue; break; }
			if (k == 041) { if (mode && (mode < 2 || mode == 3 || mode == 4 || (op & 0x3F) == 0x3C)) continue; break; }
			if (k == 042 || k == 043) { if (!mode) break; if (mode == 1 || mode == 3 || (op & 0x3F) > 0x39) continue; first = rnd() & rnd() & 0xFFFF; break; }
			if (k == 062 || k == 063) { if (mode < 2 || mode == 4 || (op & 0x3F) == 0x3C) continue; first = rnd() & rnd() & 0xFFFF; break; }
			if (op == 0x4E71 || (op & 0xFFF8) == 0x4E58) { w(op); return; }
			if ((op & 0xFFF8) == 0x4E50) { w(op); w((in(64) - 32) * 2); return; }
			continue; }
		case 5: if (sz == 3 ? mode != 0 : (mode == 1 && !sz) || (op & 0x3F) > 0x39) continue; break;
		case 7: if (op & 0x100) continue; w(op); return;
		case 14: if (sz == 3) { if (op & 0x800 || mode < 2 || (op & 0x3F) > 0x39) continue; } else { w(op); return; } break;
		case 8: case 9: case 11: case 12: case 13:
			if (opm == 3 || opm == 7) { if (g == 8) continue; size = opm == 3 ? 1 : 2; if (g == 12) { size = 1; if (mode == 1) continue; } break; }
			if (opm < 3) { if (mode == 1 && (!sz || g == 8 || g == 12)) continue; break; }
			if (mode < 2) { if (g == 12 && opm > 4 && !(opm == 6 && mode == 0)) break; if (g == 11) break; if (g == 9 || g == 13 || opm == 4) break; continue; }
			if ((op & 0x3F) > 0x39) continue; break;
		default: continue;
		}
		w(op);
		if (first == -2) { if (size == 2) w(rnd()); w(rnd()); } else if (first >= 0) w(first);
		if (g < 14 || sz == 3) { if ((g == 8 || g == 9 || g == 12 || g == 13 || g == 11) && mode < 2) return; modes(mode, reg, size); }
		return;
	}
}
static void program(int size) {
	len = nones = 0;
	while (len < size) switch (in(10)) {
	case 9: {                                      /* a loop that is written out: such blocks are copied */
		static const u8 sizes[] = { 1, 2, 4, 7 }; int at = len, ops = sizes[in(4)]; for (int i = ops; i--; ) one(); int n = len - at;
		for (int i = (60 + in(80)) / ops; i-- && len + n < 900; ) { ones[nones][0] = len; ones[nones++][1] = n; for (int k = 0; k < n; k++) w(prog[at + k]); }
		break; }
	case 0: case 1: {                              /* over a few */
		int cc = in(16), wide = in(2), at = len; if (cc == 1) cc = 0;
		w(0); if (wide) w(0); int from = len;
		for (int i = 1 + in(4); i--; ) one();
		if (wide) { prog[at] = 0x6000 | cc << 8; prog[at + 1] = (len - at - 1) * 2; } else prog[at] = 0x6000 | cc << 8 | (len - from) * 2;
		break; }
	case 2: {                                      /* a loop */
		int r = in(8); w(0x7000 | r << 9 | in(6)); int at = len;
		for (int i = 1 + in(4); i--; ) one();
		w(0x51C8 | r); w((at - len) * 2); break; }
	case 3: {                                      /* a function */
		int far = in(2), at = len; w(0); w(0); if (far) w(0);
		int over = len; w(0);
		if (far) { prog[at] = 0x4EB9; prog[at + 1] = CODE >> 16; prog[at + 2] = (CODE & 0xFFFF) + len * 2; } else { prog[at] = 0x6100; prog[at + 1] = (len - at - 1) * 2; }
		w(0x2E7C); w(0x0004); w(0x0000 + in(0x8000) * 2); w(0x4879); w(CODE >> 16); w((CODE & 0xFFFF) + over * 2);   /* the stack is somewhere */
		for (int i = in(4); i--; ) one();
		if (in(2)) { w(0x2E7C); w(0x0004); w(0x1000); w(0x4879); w(CODE >> 16); w((CODE & 0xFFFF) + over * 2); w(0x4E75); }
		else { w(0x207C); w(CODE >> 16); w((CODE & 0xFFFF) + over * 2); w(0x4ED0); }
		if (len - over - 1 > 60) { len = at; while (nones && ones[nones - 1][0] >= at) nones--; break; }
		prog[over] = 0x6000 | (len - over - 1) * 2; break; }
	default: one();
	}
	w(0x60FE);
}
typedef struct { u32 r[16], c, v, z, n, x, pc, sum; } Seen;
static void put(void) { memcpy(SoundRam + CODE, prog, len * 2); m68k_flush(); }
static struct Neo first_state;                     /* random addresses are registers now and then */
static void begin(const u32 *r, u32 f) {
	static u32 frame; neo = first_state; neo.frame = ++frame;      /* in each picture only some blocks are translated at once */
	memcpy(C68K.D, r, 64); C68K.flag_C = (f & 1) << 8; C68K.flag_V = (f & 2) << 6; C68K.flag_notZ = f & 4; C68K.flag_N = (f & 8) << 4; C68K.flag_X = (f & 16) << 4;
	C68K.flag_S = 0x2000; C68K.flag_I = 7; C68K.IRQLine = 0; C68K.Status = 0; sum = 1; memcpy(neo.pal[0], pal, sizeof pal); C68k_Set_PC(&C68K, CODE);
}
static void see(Seen *s, int flags) {
	memset(s, 0, sizeof *s); memcpy(s->r, C68K.D, 64);
	if (flags) { s->c = C68K.flag_C >> 8 & 1; s->v = C68K.flag_V >> 7 & 1; s->z = !C68K.flag_notZ; s->n = C68K.flag_N >> 7 & 1; }
	if (flags) s->x = C68K.flag_X >> 8 & 1;
	s->pc = C68K.PC - C68K.BasePC; for (int i = 0; i < 4096; i++) sum = (sum + neo.pal[0][i]) * 0x9E3779B1u; s->sum = sum;
}
static u8 *before, *after;
/* where do both begin to differ? */
static void first_difference(const u32 *r, u32 f) {
	Seen a, b; u32 last = 0;
	for (int n = 1; n < 3000; n += 2) {
		begin(r, f); int d = m68k_run(n); see(&a, 0); begin(r, f); int e = C68k_Exec(&C68K, d); see(&b, 0); a.sum = b.sum = 0;
		if (d != e || memcmp(&a, &b, sizeof a)) { printf("  after %d cycles (%d) at %lx, should be %lx, before %lx\n", d, e, (long)a.pc, (long)b.pc, (long)last); return; }
		last = a.pc;
	}
}
static int differs(const u32 *r, u32 f, u32 how, int say) {
	Seen a, b; int done = 0; u32 keep = seed;
	begin(r, f); seed = how | 1; int slices = in(2) ? 1 : 20;
	while (slices--) done += m68k_run(slices ? 1 + in(300) : 3000);
	seed = keep; see(&a, m68k_exact); memcpy(after, SoundRam, SIZE); back(before);
	begin(r, f); int n = C68k_Exec(&C68K, done); see(&b, m68k_exact);
	int touched = memcmp(SoundRam + CODE, prog, len * 2) != 0; if (touched || memcmp(after + CODE, before + CODE, 2048)) m68k_flush();     /* it is put back */
	int mem = memcmp(SoundRam, after, SIZE);
	if (say) {
		if (n != done) printf("  %d cycles, should be %d\n", done, n);
		for (int i = 0; i < (int)(sizeof a / 4); i++) if (((u32 *)&a)[i] != ((u32 *)&b)[i]) printf("  %d: %08lx, should be %08lx\n", i, (long)((u32 *)&a)[i], (long)((u32 *)&b)[i]);
		if (mem) for (int i = 0; i < SIZE; i++) if (after[i] != SoundRam[i]) { printf("  memory %x: %02x, should be %02x\n", i, after[i], SoundRam[i]); break; }
	}
	back(before);
	return !touched && (n != done || mem || memcmp(&a, &b, sizeof a));
}
int main(void) {
	const int first = FIRST, tests = TESTS; seed = 1;
	int bad = 0, runs = 0; 
	before = malloc(SIZE); after = malloc(SIZE);
	neo.cd = 1; neo.ram = memalign(32, RAM_SIZE); neo.prog = malloc(0x100000); neo.prog_size = 0x100000; memset(neo.ram, 0, RAM_SIZE);
	neo.z80 = calloc(1, neo.z80_size = 0x10000); neo.fix = calloc(1, neo.fix_size = 0x20000); neo.pcm[0] = neo.pcm[1] = calloc(1, 0x100000);
	neo_init(); m68k_flush(); first_state = neo;
	for (int i = 0; i < SIZE / 4; i++) ((u32 *)SoundRam)[i] = rnd();
	for (int i = 0; i < 4096; i++) pal[i] = rnd() >> 3; for (int i = 0; i < 0x80000; i++) ((u16 *)neo.prog)[i] = rnd() >> 3;
	for (int t = first; t < first + tests && bad < 4; t++) {
		if (t % 50 == 0) printf("68000: %d at %d ms, %d copied, %d interpreted\n", t, (int)timer_ms_gettime64(), m68k_stats.copied, m68k_stats.interpreted);
		seed = 7919 * (t + 1); for (int i = 0; i < 1024; i++) ((u16 *)(SoundRam + CODE))[i] = rnd();
		program(t < 200 ? 1 + in(4) : 4 + in(120)); put(); memcpy(before, SoundRam, SIZE);
		m68k_exact = t & 1;
		for (int k = 0; k < 3; k++) {
			u32 r[16], f = rnd() >> 9, how = rnd();
			for (int i = 0; i < 16; i++) r[i] = i < 8 ? in(3) ? rnd() : in(200) - 100 : (in(6) ? 0x20000 + in(0x8000) * 2 : (in(2) ? 0x400000 : 0x200100) + in(0x400) * 2) + !in(8);
			runs++;
			if (!differs(r, f, how, 0)) continue;
			bad++; printf("68000 test %d run %d wrong, %d words\n", t, k, len);
			for (int again = 1; again; ) for (int i = again = 0; i < nones; i++) {      /* what of it is needed? */
				u16 was[40]; int a = ones[i][0], n = ones[i][1], some = 0; memcpy(was, prog + a, sizeof was);
				for (int j = 0; j < n; j++) { some |= prog[a + j] != 0x4E71; prog[a + j] = 0x4E71; }
				if (!some) continue;
				put(); memcpy(before + CODE, prog, len * 2);
				if (differs(r, f, how, 0)) again = 1; else memcpy(prog + a, was, sizeof was);
			}
			put(); memcpy(before + CODE, prog, len * 2);
			differs(r, f, how, 1); first_difference(r, f); back(before);
			for (int i = 0; i < 16; i++) printf(" %08lx", (long)r[i]); printf(" flags %lx\n", (long)(f & 31));
			for (int i = 0; i < len; i++) if (prog[i] != 0x4E71) printf("%s%04x", i && prog[i - 1] == 0x4E71 ? "  " : " ", prog[i]); printf("\n"); break;
		}
	}
	printf("68000: %d runs, %d wrong. %d blocks, %d of them copied, %d -> %d instructions, %d interpreted\n", runs, bad, m68k_stats.blocks, m68k_stats.copied, m68k_stats.guest, m68k_stats.host, m68k_stats.interpreted);
	free(before); free(after); m68k_exact = 0; m68k_flush();
	printf(bad ? "JIT-TEST FAILED\n" : "JIT-TEST OK\n");
	return bad;
}
