/* Programs for corners (vertex shaders) of the NV2A. They are taken apart once and then carried out.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include "nv2a.h"
#include "vsh.h"
u32 vsh_code[136][4]; float vsh_c[192][4] __attribute__((aligned(16)));
static Op op[136]; static u8 known[136];
int vsh_generation;
void vsh_changed(int slot) { known[slot] = 0; vsh_generation++; }
static void decode(int n) {
	const u32 *w = vsh_code[n]; Op *o = &op[n]; u32 a = w[1], b = w[2], c = w[3];
	o->ilu = a >> 25 & 7; o->mac = a >> 21 & 15; o->c = a >> 13; o->v = a >> 9 & 15;
	o->s[0] = (Src){ b >> 26 & 3, b >> 28, a >> 8 & 1, { a >> 6 & 3, a >> 4 & 3, a >> 2 & 3, a & 3 } };
	o->s[1] = (Src){ b >> 11 & 3, b >> 13 & 15, b >> 25 & 1, { b >> 23 & 3, b >> 21 & 3, b >> 19 & 3, b >> 17 & 3 } };
	o->s[2] = (Src){ c >> 28 & 3, (b & 3) << 2 | c >> 30, b >> 10 & 1, { b >> 8 & 3, b >> 6 & 3, b >> 4 & 3, b >> 2 & 3 } };
	o->rmask = c >> 24 & 15; o->r = c >> 20 & 15; o->imask = c >> 16 & 15; o->ireg = o->mac ? 1 : o->r; o->omask = c >> 12 & 15; o->orb = c >> 11 & 1; o->out = c >> 3 & 255; o->omux = c >> 2 & 1; o->rel = c >> 1 & 1; o->last = c & 1;
	known[n] = 1;
}
const Op *vsh_op(int n) { if (!known[n]) decode(n); return &op[n]; }
static inline void put(float *d, const float *s, int m) { if (m & 8) d[0] = s[0]; if (m & 4) d[1] = s[1]; if (m & 2) d[2] = s[2]; if (m & 1) d[3] = s[3]; }
static inline float rcc(float x) { float r = x == 0 ? 1.884467e19f : 1 / x; if (r >= 0) return r < 5.42101e-20f ? 5.42101e-20f : r > 1.884467e19f ? 1.884467e19f : r; return r > -5.42101e-20f ? -5.42101e-20f : r < -1.884467e19f ? -1.884467e19f : r; }
int vsh_zero;                                       /* for the test: something was divided by 0, or the logarithm of 0 or of infinity was wanted */
void vsh_run(int start, float in[16][4], float out[16][4]) {
	vsh_zero = 0;
	static float r[16][4]; int a0 = 0; static const float none[4];
	memset(r, 0, sizeof r);
	for (int n = start; n < 136; n++) {
		if (!known[n]) decode(n);
		const Op *o = &op[n]; float s[3][4], m[4] = { 0 }, i[4] = { 0 }; int use = (o->mac ? o->mac == I_ADD ? 5 : o->mac == I_MAD ? 7 : o->mac == I_MOV || o->mac == I_ARL ? 1 : 3 : 0) | (o->ilu ? 4 : 0);
		for (int k = 0; k < 3; k++) if (use >> k & 1) {
			const Src *q = &o->s[k]; int ci = o->c + (o->rel ? a0 : 0); const float *f = q->kind == 1 ? q->reg == 12 ? out[0] : r[q->reg] : q->kind == 2 ? in[o->v] : q->kind == 3 && (unsigned)ci < 192 ? vsh_c[ci] : none;
			for (int j = 0; j < 4; j++) s[k][j] = q->neg ? -f[q->sw[j]] : f[q->sw[j]];
		}
		const float *a = s[0], *b = s[1], *c = s[2];
#define EACH(x) for (int j = 0; j < 4; j++) m[j] = (x)
		switch (o->mac) {
		case I_MOV: EACH(a[j]); break; case I_MUL: EACH(a[j] * b[j]); break; case I_ADD: EACH(a[j] + c[j]); break; case I_MAD: EACH(a[j] * b[j] + c[j]); break;
		case I_DP3: { float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; EACH(d); break; } case I_DPH: { float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + b[3]; EACH(d); break; } case I_DP4: { float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; EACH(d); break; }
		case I_DST: m[0] = 1; m[1] = a[1] * b[1]; m[2] = a[2]; m[3] = b[3]; break; case I_MIN: EACH(a[j] < b[j] ? a[j] : b[j]); break; case I_MAX: EACH(a[j] >= b[j] ? a[j] : b[j]); break;
		case I_SLT: EACH(a[j] < b[j]); break; case I_SGE: EACH(a[j] >= b[j]); break; case I_ARL: a0 = (int)floorf(a[0] + .001f); break;
		}
		if (o->ilu > 1 && o->ilu != 5 && o->ilu != 7 && (!(fabsf(c[0]) > 1e-18f) || fabsf(c[0]) > 1e18f)) vsh_zero = 1;
		switch (o->ilu) {
		case 1: memcpy(i, c, 16); break; case 2: i[0] = i[1] = i[2] = i[3] = c[0] == 0 ? INFINITY : 1 / c[0]; break; case 3: i[0] = i[1] = i[2] = i[3] = rcc(c[0]); break;
		case 4: { float x = fabsf(c[0]); i[0] = i[1] = i[2] = i[3] = x == 0 ? 1.884467e19f : 1 / sqrtf(x); break; }
		case 5: { float f = floorf(c[0]); i[0] = exp2f(f); i[1] = c[0] - f; i[2] = exp2f(c[0]); i[3] = 1; break; }
		case 6: { float x = fabsf(c[0]); int e = 0; if (x == 0) { i[0] = i[2] = -INFINITY; i[1] = 1; } else { float f = frexpf(x, &e); i[0] = e - 1; i[1] = f * 2; i[2] = log2f(x); } i[3] = 1; break; }
		case 7: { float p = c[3] < -127.9961f ? -127.9961f : c[3] > 127.9961f ? 127.9961f : c[3]; i[0] = i[3] = 1; i[1] = c[0] > 0 ? c[0] : 0; i[2] = c[0] > 0 && c[1] > 0 ? powf(c[1], p) : 0; break; }
		}
		if (o->rmask) { if (o->r == 12) put(out[0], m, o->rmask); else put(r[o->r], m, o->rmask); }
		if (o->imask) { if (o->ireg == 12) put(out[0], i, o->imask); else put(r[o->ireg], i, o->imask); }
		if (o->omask) { const float *q = o->omux ? i : m; if (o->orb) put(out[o->out & 15], q, o->omask); else if (o->out < 192) put(vsh_c[o->out], q, o->omask); }
		if (o->last) break;
	}
}
