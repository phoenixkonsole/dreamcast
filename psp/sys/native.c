/* Functions of the program that this machine has itself. Compilers for the PSP put the same ones into every program, above all those that
 * calculate with doubles: the PSP has none, the SH-4 does. They are recognized by what they look like, and the recompiler puts a few
 * instructions in the place of each call. The interpreter knows nothing of it: it is there to compare.
 * tests/host -f finds them in a program by what they do and prints the lines for the table. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "psp.h"
#include "native.h"
#ifdef DREAMCAST
#include <dc/matrix.h>
#endif
static const struct { u32 sum; u8 what; } known_[] = {
#include "native_list.h"
};
#define PLACES 64
static struct { u32 at; int what; } found[PLACES];
static int founds;
/* how long it is: up to the last return, when no jump goes further. 0: no such function */
int native_length(u32 at) {
	u32 far = at; for (int n = 0; n < 1100; n++) {
		u32 pc = at + n * 4; if (!good(pc)) return 0; u32 op = M32(pc), h = op >> 26, to = 0;
		if (h == 2) to = ((pc + 4) & 0xF0000000) | (op & 0x3FFFFFF) << 2; else if ((h == 1 && (op >> 16 & 31) < 4) || (h >= 4 && h < 8) || (h >= 20 && h < 24) || (h == 17 && (op >> 21 & 31) == 8)) to = pc + 4 + (s16)op * 4;
		if (to > far && to < at + 4400) far = to; if ((op == 0x03E00008 || (h == 2 && to < at) || (op >> 15 == 0x2001)) && pc >= far) return n + 2;
	}
	return 0;
}
/* the same wherever it lies: without addresses */
u32 native_sum(u32 at, int n) {
	u32 h = n, high = 0; for (int i = 0; i < n; i++) {
		u32 op = M32(at + i * 4), k = op >> 26, s = op >> 21 & 31, t = op >> 16 & 31;
		if (k == 2 || k == 3) op &= 0xFC000000; else if (k == 15) { op &= 0xFFFF0000; high |= 1u << t; } else if ((k == 9 || k >= 32) && high >> s & 1) { op &= 0xFFFF0000; if (k == 9) high &= ~(1u << t); } h = ((h << 5 | h >> 27) ^ op) * 0x9E3779B1;
	}
	return h;
}
void native_copy(void) { u32 to = cpu.r[4], from = cpu.r[5], n = cpu.r[6]; cpu.r[2] = to; if (!n) return; if (to - from < n || from - to < n) memmove((void *)(uintptr_t)to, (void *)(uintptr_t)from, n); else plat_copy(to, from, n); }
void native_fill(void) { u32 n = cpu.r[6]; cpu.r[2] = cpu.r[4]; if (n) memset((void *)(uintptr_t)(cpu.r[4]), cpu.r[5], n); }
void native_matrix(void) {                          /* PSPGL has it as three loops */
	float *to = AT(cpu.r[4]); const float *a = AT(cpu.r[5]), *b = AT(cpu.r[6]); static float m[16] __attribute__((aligned(32)));
#ifdef DREAMCAST
	static float q[16] __attribute__((aligned(32))); if ((u32)a & 7) { memcpy(m, a, 64); a = m; } mat_load((matrix_t *)a);
	for (int i = 0; i < 16; i += 4) { float x = b[i], y = b[i + 1], z = b[i + 2], w = b[i + 3]; mat_trans_nodiv(x, y, z, w); q[i] = x; q[i + 1] = y; q[i + 2] = z; q[i + 3] = w; } memcpy(to, q, 64);
#else
	for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float x = 0; for (int k = 0; k < 4; k++) x += a[k * 4 + j] * b[i * 4 + k]; m[i * 4 + j] = x; } memcpy(to, m, 64);
#endif
}
/* glVertex3f of PSPGL. The library collects the corners and sends them to the GE after each 12, which costs more than drawing them. Here they go
 * to a place of their own in the memory of the program, 48 at a time. The function of the program does all that is rare: it is called when this one
 * gives 0. What a function has to have to be this one is in vertex_look() */
#define CORNERS 48
#define ROOM (CORNERS * 36 + 36)
#define PLACE 32768
static u32 v_ctx, v_off, v_base, v_pos, v_mark, v_last, v_seen, v_used, v_four;       /* v_four: this version sends each rectangle on its own. From v_mark to v_pos lies what the GE may not have seen yet */
static u32 vertex_room(void) {
	if (!v_base) return 0; v_pos = v_last + v_used * 36; v_used = 0; if (v_seen != ge_turn) { v_seen = ge_turn; v_mark = v_last; } v_last = v_pos;
	if (v_pos >= v_mark) { if (v_pos + ROOM > PLACE) { if (ROOM >= v_mark) return 0; v_last = v_pos = 0; } } else if (v_pos + ROOM >= v_mark) return 0;
	return 0x40000000 | (v_base + v_pos);
}
int native_vertex(void) {
	u32 c = M32(v_ctx); if (!c) return 0; u32 *p = (u32 *)AT(c + v_off - 4), kind = p[0], n = p[1];
	if (!n) { if (kind > 9) return 0; u32 at = vertex_room(); if (!at) return 0; p[2] = at; }
	if ((p[2] & 0x0FFFFFFF) - v_base == v_last) v_used = n + 1 + (kind == 2);
	if (n + 1 >= CORNERS || (v_four && kind == 7 && (n & 3) == 3)) { return 0; }
	u32 *d = (u32 *)AT(p[2]) + n * 9; const u32 *f = (const u32 *)&cpu.f[12]; p[1] = n + 1;
	d[0] = p[12]; d[1] = p[13]; d[2] = p[16]; d[3] = p[17]; d[4] = p[18]; d[5] = p[19]; d[6] = f[0]; d[7] = f[1]; d[8] = f[2]; if (kind == 2 && !n) memcpy(p + 3, d, 36); return 1;      /* a line that ends where it began: the first corner comes again at the end */
}
static int vertex_look(u32 at, int n) {
	u32 base = 0, rb = 0, rl = 0, hi = 0, off = 0; int room = 0, most = 0, has = 0, four = 0; if (n < 120) return 0; if (n > 170) n = 170;      /* the next ones may hang on it */
	for (int i = 0; i < n; i++) { u32 op = M32(at + i * 4); room += (op & ~0x10000u) == (0x24040000 | 432); four |= (op & 0xFFE0FFFF) == 0x24000007; most += room < 2 && (op & 0xFFE0FFFF) == 0x2400000C; }
	if (room != 2 || !most) return 0;
	for (int i = 0; i < 48 && !off; i++) {
		u32 op = M32(at + i * 4), h = op >> 26, s = op >> 21 & 31, t = op >> 16 & 31; if (h == 15) { rl = t; hi = op << 16; }
		if (h == 35 && rl && s == rl && !base) { base = hi + (s16)op; rb = t; } else if (h == 35 && base && s == rb && (u16)op > 1000 && (u16)op < 1400) off = (u16)op;
	}
	if (!off) return 0; for (int i = 0; i < n; i++) { u32 op = M32(at + i * 4), h = op >> 26, o = (u16)op - off; if ((op >> 21 & 31) != rb) continue; if (h == 49) has |= o == 44 ? 1 : o == 48 ? 2 : o == 64 ? 4 : o == 68 ? 8 : o == 72 ? 16 : 0; else if (h == 35) has |= o == 60 ? 32 : o == (u32)-4 ? 64 : o == 4 ? 128 : 0; }
	if (has != 255 || !good(base)) return 0;
	room = 0; for (int i = 0; i < n && room < 2; i++) { u32 op = M32(at + i * 4); if ((op & ~0x10000u) == (0x24040000 | 432)) { M32(at + i * 4) = (op & 0xFFFF0000) | CORNERS * 36; room++; } else if ((op & 0xFFE0FFFF) == 0x2400000C) M32(at + i * 4) = (op & 0xFFFF0000) | CORNERS; }
	v_ctx = base; v_off = off; v_four = four; v_pos = v_mark = v_last = v_used = 0; v_seen = ge_turn; v_base = mem_alloc("corners", 1, PLACE, 0, NULL) & 0x0FFFFFFF; say("the corners of PSPGL are collected by this machine"); return 1;
}
int native_at(u32 at) { at &= 0x0FFFFFFF; for (int i = 0; i < founds; i++) if (found[i].at == at) return found[i].what; return 0; }
void native_add(u32 at, int what) { if (founds == PLACES) founds = 0; found[founds].at = at; found[founds++].what = what; }
void native_look(u32 from, u32 to) {
	static u32 seen[1024]; memset(seen, 0, sizeof seen); founds = 0;
	for (u32 pc = from; pc < to && founds < PLACES; pc += 4) {
		u32 op = M32(pc); if (op >> 26 != 3) continue; u32 at = ((pc + 4) & 0xF0000000) | (op & 0x3FFFFFF) << 2; if (at < from || at >= to) continue;
		u32 k = (at >> 2 ^ at >> 11) & 1023; if (seen[k] == at) continue; seen[k] = at; int n = native_length(at); if (!n || native_at(at)) continue; if (vertex_look(at, n)) { native_add(at, N_VERTEX); continue; } u32 s = native_sum(at, n);
		for (unsigned i = 0; i < sizeof known_ / sizeof *known_; i++) if (known_[i].sum == s) { native_add(at, known_[i].what); break; }
	}
	if (founds) say("%d functions of the program are done by this machine", founds);
}
