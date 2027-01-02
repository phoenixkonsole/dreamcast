/* Programs for corners: the translated ones against those that are carried out step by step. Random programs in SH-4, under qemu.
 *   make -C xbox/tests vsh && qemu-sh4 build/xbox/vsh-sh4 [programs] [start]       (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "../sys/nv2a.h"
#include "../sys/vsh.h"
int verbose; static u32 seed; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
void die(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); exit(3); }
void jit_flush_icache(void *at, u32 n) { __builtin___clear_cache((char *)at, (char *)at + n); }
static float num(void) { return (s32)(rnd() % 4001 - 2000) / 500.f; }
static u32 src(int *kind) { int k = *kind = rnd() % 3 + 1; return k | (k == 1 ? rnd() % 5 == 0 ? 12 : rnd() % 5 : 0) << 2; }
int main(int n, char **v) {
	int many = n > 1 ? atoi(v[1]) : 3000, start = n > 2 ? atoi(v[2]) : 1, bad = 0, left = 0, zero = 0; extern int vsh_zero;
	for (int t = start; t < start + many && bad < 8; t++) {
		seed = t * 7919 + 1; for (int i = 0; i < 5; i++) rnd(); int len = 1 + rnd() % 24, plain = rnd() & 1, arl = rnd() % 4 == 0;
		for (int i = 0; i < 192; i++) for (int j = 0; j < 4; j++) vsh_c[i][j] = rnd() % 9 ? num() : rnd() & 1;
		for (int i = 0; i < len; i++) {
			u32 *w = vsh_code[i], f[3]; int k; for (int j = 0; j < 3; j++) f[j] = src(&k) | rnd() << 8; static const u8 mac[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0, 4, 7, 7, 7 }, ilu[] = { 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 1 }; u32 m = mac[rnd() % sizeof mac], l = plain ? 0 : ilu[rnd() % sizeof ilu], c = rnd() % 12; if (arl && i == 0) { m = I_ARL; l = 0; } if (!m && !l) m = 1; int rel = arl && i && rnd() & 1;
			u32 sw0 = rnd() & 1 ? 0x1B : rnd() & 255, sw1 = rnd() & 1 ? 0x1B : rnd() & 255, sw2 = rnd() & 1 ? 0x1B : rnd() & 255, neg = rnd() & rnd() & 7; if (m == 7 && i && (vsh_code[i - 1][1] >> 21 & 15) == 7) c = ((vsh_code[i - 1][1] >> 13) + 1) & 15;
			w[0] = 0; w[1] = l << 25 | m << 21 | c << 13 | (rnd() & 3) << 9 | (neg & 1) << 8 | sw0;
			u32 A = f[0] & 3, Ar = f[0] >> 2 & 15, B = f[1] & 3, Br = f[1] >> 2 & 15, C = f[2] & 3, Cr = f[2] >> 2 & 15; if (arl && !i) { A = 3; w[1] = (w[1] & ~0x1FE000) | 100 << 13; vsh_c[100][0] = vsh_c[100][1] = vsh_c[100][2] = vsh_c[100][3] = (rnd() & 7) ? rnd() % 9 - 4 + .3f : 300; w[1] &= ~256; }
			w[2] = Ar << 28 | A << 26 | (neg >> 1 & 1) << 25 | sw1 << 17 | Br << 13 | B << 11 | (neg >> 2 & 1) << 10 | sw2 << 2 | Cr >> 2;
			static const u8 outs[] = { 0, 3, 4, 5, 9, 10 }; int omux = l && (!m || rnd() & 1);
			w[3] = (Cr & 3) << 30 | C << 28 | (m && m != I_ARL ? rnd() & 15 : 0) << 24 | (rnd() % 8 ? rnd() % 5 : 12) << 20 | (l ? rnd() & 15 : 0) << 16 | (m == I_ARL ? 0 : rnd() & 1 ? 15 : rnd() & 15) << 12 | 1 << 11 | outs[rnd() % 6] << 3 | omux << 2 | rel << 1 | (i == len - 1);
			vsh_changed(i);
		}
		u8 need[16] = { 15 }; static const u8 o[] = { 3, 4, 5, 9, 10 }; for (int i = 0; i < 5; i++) need[o[i]] = rnd() & 1 ? 15 : rnd() & 15;
		void (*go)(void) = vsh_ready(0, need); if (!go) { left++; continue; }
		for (int again = 0; again < 3; again++) {
			static float in[16][4], right[16][4]; for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++) { in[i][j] = j == 3 && rnd() & 1 ? 1 : num(); right[i][j] = vsh_mem.out[i][j] = num(); } memcpy(vsh_mem.in, in, sizeof in);
			vsh_run(0, in, right); VSH_GO(go); int wrong = 0; static int reg, comp; for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++) if (need[i] >> j & 1) { float x = vsh_mem.out[i][j], y = right[i][j]; double d = fabs((double)x - y); if (d > .02 * (1 + fabs(y)) && fabs(y) < 1e4 && fabs(x) < 1e7 && !wrong) { wrong = 1; reg = i; comp = j; } }
			if (wrong && vsh_zero) { zero++; break; }         /* there the two only agree that it is something very big */
			if (wrong) { bad++; printf("program %d, %d steps: o%d.%c is %g, should be %g\n", t, len, reg, "xyzw"[comp], (double)vsh_mem.out[reg][comp], (double)right[reg][comp]); if (many == 1) for (int i = 0; i < len; i++) { const Op *o = vsh_op(i); printf("%2d mac %2d ilu %d c%d%s v%d  r%d.%x r%d.%x o%d.%x%s", i, o->mac, o->ilu, o->c, o->rel ? "+a" : "", o->v, o->r, o->rmask, o->ireg, o->imask, o->out, o->omask, o->omux ? " ilu" : ""); for (int k = 0; k < 3; k++) printf("  %s%c%d.%d%d%d%d", o->s[k].neg ? "-" : "", "?rvc"[o->s[k].kind], o->s[k].kind == 1 ? o->s[k].reg : 0, o->s[k].sw[0], o->s[k].sw[1], o->s[k].sw[2], o->s[k].sw[3]); printf("\n"); } break; }
		}
	}
	printf("%d programs, %d left to the other one, %d different behind a division by 0, %d wrong\n", many, left, zero, bad); return bad != 0;
}
