/* The vector units of the PS2, one instruction after the other, with the delays that programs count on.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <math.h>
#include "ps2.h"
Vu vu[2] __attribute__((aligned(32))); void (*vu_go)(int n) = vu_run;
typedef union { float f; u32 u; s32 s; } W;
#define MAXF 3.40282346638528859812e+38f
static inline float in(float x) { W w = { .f = x }; u32 e = w.u & 0x7F800000; if (e == 0x7F800000) w.u = (w.u & 0x80000000) | 0x7F7FFFFF; else if (!e) w.u &= 0x80000000; return w.f; }
static u32 mac_new; static int flags_new;            /* of the last instruction */
static inline float outf(float x, int lane, u32 *m) {  /* lane: 0 is x */
	W w = { .f = x }; u32 e = w.u & 0x7F800000; int b = 3 - lane;
	if (e == 0x7F800000) { w.u = (w.u & 0x80000000) | 0x7F7FFFFF; *m |= 0x1000u << b; } else if (!e) { if (w.u & 0x7FFFFF) *m |= 0x100u << b; w.u &= 0x80000000; *m |= 1u << b; }
	if (w.u >> 31) *m |= 0x10u << b; return w.f;
}
static u32 status_of(u32 mac, u32 old) { u32 s = (mac & 15 ? 1 : 0) | (mac & 0xF0 ? 2 : 0) | (mac & 0xF00 ? 4 : 0) | (mac & 0xF000 ? 8 : 0); return (old & 0xFF0) | s | s << 6; }
#define FD (op >> 6 & 31)
#define FS (op >> 11 & 31)
#define FT (op >> 16 & 31)
#define DEST(i) (op >> (24 - (i)) & 1)
#define EACH for (int i = 0; i < 4; i++) if (DEST(i))
static u32 clip_new; static int clip_made;
enum { O_ADD, O_SUB, O_MADD, O_MSUB, O_MAX, O_MINI, O_MUL };
static void arith(Vu *v, u32 op, int how, const float *b, int step, float *to) {       /* to: the accumulator, or a register */
	const float *a = v->vf[FS]; u32 m = 0; float r[4];
	if (how == O_MAX || how == O_MINI) {
		EACH { W x = { .f = a[i] }, y = { .f = b[i * step] }; s32 p = x.s < 0 ? (s32)0x80000000 - x.s : x.s, q = y.s < 0 ? (s32)0x80000000 - y.s : y.s; r[i] = (how == O_MAX) == (p >= q) ? a[i] : b[i * step]; }
		if (to != v->vf[0]) EACH to[i] = r[i]; return;
	}
	EACH { float x = in(a[i]), y = in(b[i * step]), z; switch (how) { case O_ADD: z = x + y; break; case O_SUB: z = x - y; break; case O_MADD: z = in(v->acc[i]) + in(x * y); break; case O_MSUB: z = in(v->acc[i]) - in(x * y); break; default: z = x * y; } r[i] = outf(z, i, &m); }
	if (to != v->vf[0]) EACH to[i] = r[i];
	mac_new = m; flags_new = 1;
}
void vu_upper(Vu *v, u32 op) {
	const int f = op & 63; float *d = v->vf[FD], *t = v->vf[FT], *s = v->vf[FS];
	if (f < 0x1C) { static const u8 how[7] = { O_ADD, O_SUB, O_MADD, O_MSUB, O_MAX, O_MINI, O_MUL }; arith(v, op, how[f >> 2], &t[f & 3], 0, d); return; }
	switch (f) {
	case 0x1C: arith(v, op, O_MUL, &v->q, 0, d); return; case 0x1D: arith(v, op, O_MAX, &v->i, 0, d); return; case 0x1E: arith(v, op, O_MUL, &v->i, 0, d); return; case 0x1F: arith(v, op, O_MINI, &v->i, 0, d); return;
	case 0x20: arith(v, op, O_ADD, &v->q, 0, d); return; case 0x21: arith(v, op, O_MADD, &v->q, 0, d); return; case 0x22: arith(v, op, O_ADD, &v->i, 0, d); return; case 0x23: arith(v, op, O_MADD, &v->i, 0, d); return;
	case 0x24: arith(v, op, O_SUB, &v->q, 0, d); return; case 0x25: arith(v, op, O_MSUB, &v->q, 0, d); return; case 0x26: arith(v, op, O_SUB, &v->i, 0, d); return; case 0x27: arith(v, op, O_MSUB, &v->i, 0, d); return;
	case 0x28: arith(v, op, O_ADD, t, 1, d); return; case 0x29: arith(v, op, O_MADD, t, 1, d); return; case 0x2A: arith(v, op, O_MUL, t, 1, d); return; case 0x2B: arith(v, op, O_MAX, t, 1, d); return;
	case 0x2C: arith(v, op, O_SUB, t, 1, d); return; case 0x2D: arith(v, op, O_MSUB, t, 1, d); return; case 0x2F: arith(v, op, O_MINI, t, 1, d); return;
	case 0x2E: { u32 m = 0; float r[3]; for (int i = 0; i < 3; i++) r[i] = outf(in(v->acc[i]) - in(in(s[(i + 1) % 3]) * in(t[(i + 2) % 3])), i, &m); if (d != v->vf[0]) for (int i = 0; i < 3; i++) d[i] = r[i]; mac_new = m; flags_new = 1; } return;
	}
	if (f < 0x3C) return;
	const int k = (op & 3) | (op >> 4 & 0x7C);
	switch (k) {
	case 0 ... 3: arith(v, op, O_ADD, &t[k & 3], 0, v->acc); return; case 4 ... 7: arith(v, op, O_SUB, &t[k & 3], 0, v->acc); return; case 8 ... 11: arith(v, op, O_MADD, &t[k & 3], 0, v->acc); return; case 12 ... 15: arith(v, op, O_MSUB, &t[k & 3], 0, v->acc); return;
	case 0x10 ... 0x13: if (FT) { static const float c[4] = { 1, 1 / 16.f, 1 / 4096.f, 1 / 32768.f }; EACH { W w = { .f = s[i] }; t[i] = (float)w.s * c[k & 3]; } } return;
	case 0x14 ... 0x17: if (FT) { static const float c[4] = { 1, 16, 4096, 32768 }; EACH { W w; double x = (double)in(s[i]) * c[k & 3]; w.s = x >= 2147483647.0 ? 0x7FFFFFFF : x <= -2147483648.0 ? (s32)0x80000000 : (s32)x; t[i] = w.f; } } return;
	case 0x18 ... 0x1B: arith(v, op, O_MUL, &t[k & 3], 0, v->acc); return;
	case 0x1C: arith(v, op, O_MUL, &v->q, 0, v->acc); return; case 0x1D: if (FT) EACH { W w = { .f = s[i] }; w.u &= 0x7FFFFFFF; t[i] = w.f; } return; case 0x1E: arith(v, op, O_MUL, &v->i, 0, v->acc); return;
	case 0x1F: { float w = fabsf(in(t[3])), x = in(s[0]), y = in(s[1]), z = in(s[2]); u32 c = (x > w) | (x < -w) << 1 | (y > w) << 2 | (y < -w) << 3 | (z > w) << 4 | (z < -w) << 5; clip_new = (clip_made ? clip_new : v->clip) << 6 | c; clip_new &= 0xFFFFFF; clip_made = 1; } return;
	case 0x20: arith(v, op, O_ADD, &v->q, 0, v->acc); return; case 0x21: arith(v, op, O_MADD, &v->q, 0, v->acc); return; case 0x22: arith(v, op, O_ADD, &v->i, 0, v->acc); return; case 0x23: arith(v, op, O_MADD, &v->i, 0, v->acc); return;
	case 0x24: arith(v, op, O_SUB, &v->q, 0, v->acc); return; case 0x25: arith(v, op, O_MSUB, &v->q, 0, v->acc); return; case 0x26: arith(v, op, O_SUB, &v->i, 0, v->acc); return; case 0x27: arith(v, op, O_MSUB, &v->i, 0, v->acc); return;
	case 0x28: arith(v, op, O_ADD, t, 1, v->acc); return; case 0x29: arith(v, op, O_MADD, t, 1, v->acc); return; case 0x2A: arith(v, op, O_MUL, t, 1, v->acc); return; case 0x2C: arith(v, op, O_SUB, t, 1, v->acc); return; case 0x2D: arith(v, op, O_MSUB, t, 1, v->acc); return;
	case 0x2E: { u32 m = 0; float r[3]; for (int i = 0; i < 3; i++) r[i] = outf(in(s[(i + 1) % 3]) * in(t[(i + 2) % 3]), i, &m); for (int i = 0; i < 3; i++) v->acc[i] = r[i]; mac_new = m; flags_new = 1; } return;
	}
}
static inline float *qword(Vu *v, u32 a) { return (float *)(v->data + (a * 16 & v->mask)); }
static inline void setvi(Vu *v, int r, u32 x) { if (r) v->vi[r] = x & 0xFFFF; }
#define IT (op >> 16 & 15)
#define IS (op >> 11 & 15)
#define ID (op >> 6 & 15)
#define FSF (op >> 21 & 3)
#define FTF (op >> 23 & 3)
static float div_by(Vu *v, float a, float b) { v->status &= ~0x30u; if (b == 0) { v->status |= a == 0 ? 0x410 : 0x820; W x = { .f = a }, y = { .f = b }; x.u = ((x.u ^ y.u) & 0x80000000) | 0x7F7FFFFF; return x.f; } u32 m = 0; return outf(a / b, 0, &m); }
void vu_lower(Vu *v, u32 op) {                      /* what both kinds of programs have: bit 31 is set, or it is a macro */
	const int f = op & 63; float *s = v->vf[FS], *t = v->vf[FT];
	switch (f) {
	case 0x30: setvi(v, ID, v->vi[IS] + v->vi[IT]); return; case 0x31: setvi(v, ID, v->vi[IS] - v->vi[IT]); return; case 0x32: setvi(v, IT, v->vi[IS] + ((s32)(op << 21) >> 27)); return;
	case 0x34: setvi(v, ID, v->vi[IS] & v->vi[IT]); return; case 0x35: setvi(v, ID, v->vi[IS] | v->vi[IT]); return;
	}
	if (f < 0x3C) return;
	switch ((op & 3) | (op >> 4 & 0x7C)) {
	case 0x30: if (FT) EACH t[i] = s[i]; return;
	case 0x31: if (FT) { float r[4] = { s[1], s[2], s[3], s[0] }; EACH t[i] = r[i]; } return;
	case 0x34: { const float *q = qword(v, v->vi[IS]); if (FT) EACH t[i] = q[i]; setvi(v, IS, v->vi[IS] + 1); } return;
	case 0x35: { float *q = qword(v, v->vi[IT]); EACH q[i] = s[i]; setvi(v, IT, v->vi[IT] + 1); } return;
	case 0x36: { setvi(v, IS, v->vi[IS] - 1); const float *q = qword(v, v->vi[IS]); if (FT) EACH t[i] = q[i]; } return;
	case 0x37: { setvi(v, IT, v->vi[IT] - 1); float *q = qword(v, v->vi[IT]); EACH q[i] = s[i]; } return;
	case 0x38: v->q = div_by(v, in(s[FSF]), in(t[FTF])); return;
	case 0x39: { float x = in(t[FTF]); v->status &= ~0x30u; if (x < 0) v->status |= 0x410; v->q = sqrtf(fabsf(x)); } return;
	case 0x3A: { float x = in(t[FTF]); float r = sqrtf(fabsf(x)); float q = div_by(v, in(s[FSF]), r); if (x < 0) v->status |= 0x410; v->q = q; } return;
	case 0x3C: { W w = { .f = s[FSF] }; setvi(v, IT, w.u); } return;
	case 0x3D: if (FT) { W w = { .s = (s16)v->vi[IS] }; EACH t[i] = w.f; } return;
	case 0x3E: { const u32 *q = (u32 *)qword(v, v->vi[IS]); EACH { setvi(v, IT, q[i]); break; } } return;
	case 0x3F: { u32 *q = (u32 *)qword(v, v->vi[IS]); EACH q[i] = v->vi[IT]; } return;
	case 0x40: case 0x41: { W w = { .f = v->r }; if ((op & 3) == 0) { u32 x = w.u & 0x7FFFFF; x = (x << 1 | ((x >> 4 ^ x >> 22) & 1)) & 0x7FFFFF; w.u = x | 0x3F800000; v->r = w.f; } if (FT) EACH t[i] = v->r; } return;
	case 0x42: { W w = { .f = s[FSF] }; w.u = 0x3F800000 | (w.u & 0x7FFFFF); v->r = w.f; } return;
	case 0x43: { W w = { .f = s[FSF] }, r = { .f = v->r }; w.u = 0x3F800000 | ((w.u ^ r.u) & 0x7FFFFF); v->r = w.f; } return;
	case 0x64: if (FT) EACH t[i] = v->p; return;
	case 0x68: setvi(v, IT, v->top); return; case 0x69: setvi(v, IT, v->itop); return;
	case 0x6C: if (v == &vu[1]) gif_kick(v->vi[IS]); return;
	case 0x70: v->p = s[0] * s[0] + s[1] * s[1] + s[2] * s[2]; return; case 0x71: v->p = 1 / (s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); return;
	case 0x72: v->p = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); return; case 0x73: v->p = 1 / sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); return;
	case 0x74: v->p = atan2f(s[1], s[0]); return; case 0x75: v->p = atan2f(s[2], s[0]); return; case 0x76: v->p = s[0] + s[1] + s[2] + s[3]; return;
	case 0x78: v->p = sqrtf(fabsf(s[FSF])); return; case 0x79: v->p = 1 / sqrtf(fabsf(s[FSF])); return; case 0x7A: v->p = 1 / s[FSF]; return;
	case 0x7C: v->p = sinf(s[FSF]); return; case 0x7D: v->p = atanf(s[FSF]); return; case 0x7E: v->p = expf(-s[FSF]); return;
	}
}

/* ---- programs in the memory of a unit */
typedef struct { u32 cycle, x; } Later;
void vu_run(int n) {
	Vu *v = &vu[n]; const u32 mask = v->mask; u32 pc = v->pc & mask, cyc = 16, go = 0, stop = 0; static u32 ready[32][4], iready[16]; memset(ready, 0, sizeof ready); memset(iready, 0, sizeof iready);
	Later mac[8] = { { 0, v->mac } }, sta[8] = { { 0, v->status } }, cli[8] = { { 0, v->clip } }; int nm = 0, nc = 0; float qn = v->q, pn = v->p; u32 qt = 0, pt = 0; int had_vi = -1; u32 had_x = 0, had_at = 0, step = 1, waits = 0;
	for (int i = 1; i < 8; i++) mac[i] = mac[0], sta[i] = sta[0], cli[i] = cli[0];
	clip_made = 0; stats.vu_runs++; u32 ops = 0;
	for (;; step++) {
		const u32 lo = *(u32 *)(v->code + pc), up = *(u32 *)(v->code + pc + 4); pc = (pc + 8) & mask; ops++;
		/* what it waits for: registers that are not ready */
		u32 op = up, w = cyc; { u32 *a = ready[FS], *b = ready[FT]; int bc = (op & 63) < 0x1C || ((op & 63) >= 0x3C && (op >> 4 & 0x7C) < 0x10) || ((op & 63) >= 0x3C && (op >> 4 & 0x7C) == 0x18) ? (int)(op & 3) : -1; const int uk = (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1, one = ((op & 63) >= 0x1C && (op & 63) < 0x28) || (uk >= 0x10 && uk < 0x18) || (uk >= 0x1C && uk < 0x1F) || (uk >= 0x20 && uk < 0x28); if (uk == 0x1F) bc = 3;
			if ((op & 0x7FF) != 0x2FF) { EACH { if (a[i] > w) w = a[i]; if (bc < 0 && !one && b[i] > w) w = b[i]; } if (bc >= 0 && b[bc] > w) w = b[bc]; } }
		const int li = up >> 31; op = lo; const int l7 = op >> 25, lk = l7 == 0x40 && (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1;
		if (!li) {
			u32 *a = ready[FS], *b = ready[FT];
			if (l7 == 1 || lk == 0x30 || lk == 0x35 || lk == 0x37) { EACH if (a[i] > w) w = a[i]; }
			else if (lk == 0x31) { for (int i = 0; i < 4; i++) if (a[i] > w) w = a[i]; }
			else if (lk == 0x38 || lk == 0x3A) { if (a[FSF] > w) w = a[FSF]; if (b[FTF] > w) w = b[FTF]; } else if (lk == 0x39) { if (b[FTF] > w) w = b[FTF]; } else if (lk == 0x3C || lk == 0x42 || lk == 0x43) { if (a[FSF] > w) w = a[FSF]; } else if (lk >= 0x70) { for (int i = 0; i < 4; i++) if (a[i] > w) w = a[i]; }
			if (l7 < 0x10 || l7 == 0x40 || l7 >= 0x24) { if (iready[IS] > w) w = iready[IS]; if ((l7 == 1 || l7 == 5 || l7 == 0x28 || l7 == 0x29 || (l7 == 0x40 && (op & 63) < 0x3C) || lk == 0x35 || lk == 0x37 || lk == 0x3F) && iready[IT] > w) w = iready[IT]; }
			if ((lk >= 0x38 && lk <= 0x3B) && qt > w) w = qt;
			if ((lk >= 0x70 || lk == 0x7B) && pt > w) w = pt;
		}
		cyc = w; if (qt && qt <= cyc) { v->q = qn; qt = 0; } if (pt && pt <= cyc) { v->p = pn; pt = 0; }
		/* the upper half; the lower one still sees the old register */
		op = up; const int uf = op & 63, uk = uf >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1; int ud = uf < 0x30 ? (int)FD : uk >= 0x10 && uk <= 0x17 ? (int)FT : uk == 0x1D ? (int)FT : 0; float was[4], got[4]; memcpy(was, v->vf[ud], 16); flags_new = 0; int clips = clip_made;
		if (li) v->i = v->i;
		if ((op & 0x7FF) != 0x2FF) vu_upper(v, op);
		memcpy(got, v->vf[ud], 16); if (ud) memcpy(v->vf[ud], was, 16);
		const u32 fc = cyc; if (flags_new) { nm = (nm + 1) & 7; u32 s = status_of(mac_new, sta[(nm + 7) & 7].x); mac[nm] = (Later){ cyc + 4, mac_new }; sta[nm] = (Later){ cyc + 4, s }; }
		if (clip_made != clips || (uk == 0x1F)) { nc = (nc + 1) & 7; cli[nc] = (Later){ cyc + 4, clip_new }; }
		u32 jump = ~0u;
		if (li) { W x = { .u = lo }; v->i = x.f; }
		else if (lo != 0x8000033C && lo) {
			op = lo; u32 vs = v->vi[IS], vt = v->vi[IT]; const s32 off = (s32)(op << 21) >> 21;
			if (l7 >= 0x28 && had_at == step - 1) { if (had_vi == (int)IS) vs = had_x; if (had_vi == (int)IT) vt = had_x; }
			int wr = -1; switch (l7) { case 4: case 8: case 9: case 0x12: case 0x13: case 0x14: case 0x16: case 0x17: case 0x18: case 0x1A: case 0x1B: case 0x1C: wr = IT; break; case 0x40: wr = (op & 63) == 0x32 ? (int)IT : (op & 63) < 0x3C ? (int)ID : lk == 0x34 || lk == 0x36 ? (int)IS : lk == 0x35 || lk == 0x37 || lk == 0x3C || lk == 0x3E || lk == 0x68 || lk == 0x69 ? (int)IT : -1; break; }
			if (l7 == 0x12 || l7 == 0x13 || l7 == 0x10) wr = 1;
			const u32 before = wr > 0 ? v->vi[wr] : 0;
			u32 cm = mac[nm].x, cs = sta[nm].x, cc = cli[nc].x;
			if (l7 >= 0x10 && l7 <= 0x1C) { for (int i = 0, k = nm; i < 8; i++, k = (k + 7) & 7) if (mac[k].cycle <= cyc) { cm = mac[k].x; cs = sta[k].x; break; } for (int i = 0, k = nc; i < 8; i++, k = (k + 7) & 7) if (cli[k].cycle <= cyc) { cc = cli[k].x; break; } cs = (cs & ~0xC30u) | (v->status & 0xC30); }
			switch (l7) {
			case 0: { const float *q = qword(v, vs + off); if (FT) EACH v->vf[FT][i] = q[i]; } break;
			case 1: { float *q = qword(v, vt + off); EACH q[i] = v->vf[FS][i]; } break;
			case 4: { const u32 *q = (u32 *)qword(v, vs + off); EACH { setvi(v, IT, q[i]); break; } } break;
			case 5: { u32 *q = (u32 *)qword(v, vs + off); EACH q[i] = vt; } break;
			case 8: setvi(v, IT, vs + ((op & 0x7FF) | (op >> 10 & 0x7800))); break; case 9: setvi(v, IT, vs - ((op & 0x7FF) | (op >> 10 & 0x7800))); break;
			case 0x10: v->vi[1] = (cc & 0xFFFFFF) == (op & 0xFFFFFF); break; case 0x11: nc = (nc + 1) & 7; cli[nc] = (Later){ cyc + 4, op & 0xFFFFFF }; clip_new = op & 0xFFFFFF; clip_made = 1; break;
			case 0x12: v->vi[1] = !!(cc & op & 0xFFFFFF); break; case 0x13: v->vi[1] = ((cc | op) & 0xFFFFFF) == 0xFFFFFF; break;
			case 0x14: setvi(v, IT, (cs & 0xFFF) == ((op & 0x7FF) | (op >> 10 & 0x800))); break; case 0x15: { u32 x = ((op & 0x7FF) | (op >> 10 & 0x800)) & 0xFC0; sta[nm].x = (sta[nm].x & 0x3F) | x; v->status = (v->status & 0x3F) | x; } break;
			case 0x16: setvi(v, IT, cs & ((op & 0x7FF) | (op >> 10 & 0x800))); break; case 0x17: setvi(v, IT, (cs & 0xFFF) | ((op & 0x7FF) | (op >> 10 & 0x800))); break;
			case 0x18: setvi(v, IT, (cm & 0xFFFF) == vs); break; case 0x1A: setvi(v, IT, cm & vs); break; case 0x1B: setvi(v, IT, cm | vs); break; case 0x1C: setvi(v, IT, cc & 0xFFF); break;
			case 0x21: setvi(v, IT, (pc + 8) >> 3); /* fall through */ case 0x20: jump = pc + off * 8; break;
			case 0x25: jump = vs * 8; setvi(v, IT, (pc + 8) >> 3); break; case 0x24: jump = vs * 8; break;
			case 0x28: if (vs == vt) jump = pc + off * 8; break; case 0x29: if (vs != vt) jump = pc + off * 8; break;
			case 0x2C: if ((s16)vs < 0) jump = pc + off * 8; break; case 0x2D: if ((s16)vs > 0) jump = pc + off * 8; break; case 0x2E: if ((s16)vs <= 0) jump = pc + off * 8; break; case 0x2F: if ((s16)vs >= 0) jump = pc + off * 8; break;
			case 0x40:
				if (lk == 0x3B) break; if (lk == 0x7B) break;
				if (lk >= 0x38 && lk <= 0x3A) { float q = v->q; vu_lower(v, op); qn = v->q; v->q = q; qt = cyc + (lk == 0x3A ? 13 : 7); }
				else if (lk >= 0x70) { static const u8 lat[16] = { 11, 18, 18, 24, 54, 54, 12, 12, 12, 18, 12, 1, 29, 54, 44, 1 }; float p = v->p; vu_lower(v, op); pn = v->p; v->p = p; pt = cyc + lat[lk & 15]; }
				else vu_lower(v, op);
				break;
			}
			if (wr > 0) { had_vi = wr; had_x = before; had_at = step; iready[wr] = cyc + (l7 == 4 || lk == 0x3E ? 4 : 1); }
			if (l7 == 0 || lk == 0x30 || lk == 0x31 || lk == 0x34 || lk == 0x36 || lk == 0x3D || lk == 0x41 || lk == 0x40 || lk == 0x64) if (FT) EACH ready[FT][i] = cyc + 4;
		}
		op = up; if (ud) { EACH { v->vf[ud][i] = got[i]; ready[ud][i] = fc + 4; } }
		cyc++;
		if (stop) break;
		if (go) { pc = go - 1; go = 0; if (waits && pc == waits - 1) { v->running = 1; break; } waits = 0; }
		if (jump != ~0u) { go = (jump & mask) + 1; if (!n && (jump & mask) == ((pc - 8) & mask)) waits = go; }
		if (up >> 30 & 1) stop = 1;
		if (ops > 4000000) { say("the program of VU%d does not end (at %X)", n, pc); break; }
	}
	if (qt) v->q = qn; if (pt) v->p = pn;
	v->mac = mac[nm].x; v->status = (sta[nm].x & ~0xC30u) | (v->status & 0xC30); v->clip = cli[nc].x; v->pc = pc; stats.vu_ops += ops;
}
/* A program of VU0 may wait in a loop until the main processor writes to a register: it stops there, and that wakes it */
void vu_start(int n, u32 pc) { vu[n].pc = pc; vu[n].running = 0; vu_go(n); }
u32 vu_version[2];
void vu_code_changed(int n) { vu_version[n]++; }
void vu_reset(void) {
	memset(vu, 0, sizeof vu); for (int i = 0; i < 2; i++) { vu[i].vf[0][3] = 1; vu[i].mask = i ? 0x3FFF : 0xFFF; vu[i].code = mem_base + VUMEM_AT + (i ? 0x8000 : 0); vu[i].data = mem_base + VUMEM_AT + (i ? 0xC000 : 0x4000); vu[i].r = 1; vu[i].q = 1; }
}

/* ---- VU0 as a part of the main processor */
void cop2_op(u32 op) {
	Vu *v = &vu[0]; const int rt = op >> 16 & 31, id = op >> 11 & 31;
	if (op >> 25 & 1) {
		const int f = op & 63;
		if (f == 0x38) { vu_start(0, (op >> 6 & 0x7FFF) * 8); return; } if (f == 0x39) { vu_start(0, v->cmsar * 8); return; }
		if (f >= 0x30 && f < 0x3C) { vu_lower(v, op); return; }
		if (f >= 0x3C && ((op & 3) | (op >> 4 & 0x7C)) >= 0x30) { vu_lower(v, op); return; }
		flags_new = clip_made = 0; vu_upper(v, op); if (flags_new) { v->mac = mac_new; v->status = status_of(mac_new, v->status); } if (clip_made) v->clip = clip_new; return;
	}
	switch (op >> 21 & 31) {
	case 1: if (rt) { const u32 *s = (const u32 *)v->vf[id]; cpu.lo[rt] = s[0]; cpu.hi[rt] = s[1]; cpu.up[rt][0] = s[2]; cpu.up[rt][1] = s[3]; } return;
	case 5: if (id) { u32 *d = (u32 *)v->vf[id]; d[0] = cpu.lo[rt]; d[1] = cpu.hi[rt]; d[2] = cpu.up[rt][0]; d[3] = cpu.up[rt][1]; } return;
	case 2: { u32 x = 0; W w; if (id < 16) x = v->vi[id]; else switch (id) { case 16: x = v->status; break; case 17: x = v->mac; break; case 18: x = v->clip; break; case 20: w.f = v->r; x = w.u & 0x7FFFFF; break; case 21: w.f = v->i; x = w.u; break; case 22: w.f = v->q; x = w.u; break; case 26: x = v->pc >> 3; break; case 27: x = v->cmsar; break; case 29: x = v->running; break; } set32(rt, x); } return;
	case 6: { u32 x = cpu.lo[rt]; W w = { .u = x }; if (id < 16) { setvi(v, id, x); if (v->running) vu_start(0, v->pc); } else switch (id) { case 16: v->status = (v->status & 0x3F) | (x & 0xFC0); break; case 18: v->clip = x & 0xFFFFFF; break; case 20: w.u = 0x3F800000 | (x & 0x7FFFFF); v->r = w.f; break; case 21: v->i = w.f; break; case 22: v->q = w.f; break; case 27: v->cmsar = x & 0xFFFF; break; case 28: break; case 31: vu_start(1, x * 8); break; } } return;
	}
}
