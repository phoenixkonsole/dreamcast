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
int native_at(u32 at) { at &= 0x0FFFFFFF; for (int i = 0; i < founds; i++) if (found[i].at == at) return found[i].what; return 0; }
void native_add(u32 at, int what) { if (founds == PLACES) founds = 0; found[founds].at = at; found[founds++].what = what; }
void native_look(u32 from, u32 to) {
	static u32 seen[1024]; memset(seen, 0, sizeof seen); founds = 0;
	for (u32 pc = from; pc < to && founds < PLACES; pc += 4) {
		u32 op = M32(pc); if (op >> 26 != 3) continue; u32 at = ((pc + 4) & 0xF0000000) | (op & 0x3FFFFFF) << 2; if (at < from || at >= to) continue;
		u32 k = (at >> 2 ^ at >> 11) & 1023; if (seen[k] == at) continue; seen[k] = at; int n = native_length(at); if (!n || native_at(at)) continue; u32 s = native_sum(at, n);
		for (unsigned i = 0; i < sizeof known_ / sizeof *known_; i++) if (known_[i].sum == s) { native_add(at, known_[i].what); break; }
	}
	if (founds) say("%d functions of the program are done by this machine", founds);
}
