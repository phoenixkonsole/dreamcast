/* The signal processor of the N64, exactly: every program runs on it, whoever wrote it.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "rsp.h"

Rsp rsp;
static u16 rcp_table[512], rsq_table[512];
#define DB(a) (dmem[((a) & 4095) ^ 3])
#define VB(v, i) (((v)->u[(i) >> 1 & 7] >> ((i) & 1 ? 0 : 8)) & 255)
static inline void vb(Vec *v, int i, u8 b) { u16 *p = &v->u[i >> 1 & 7]; *p = i & 1 ? (*p & 0xFF00) | b : (*p & 255) | b << 8; }

__attribute__((cold)) void rsp_init(void) {
	rcp_table[0] = 0xFFFF;
	for (int i = 1; i < 512; i++) rcp_table[i] = (u16)(((1ull << 34) / (i + 512) + 1) >> 8);
	for (int i = 0; i < 512; i++) {
		u64 a = (u64)(i + 512) >> (i & 1), lo = 1 << 17, hi = 1 << 19;
		while (lo < hi) { u64 m = (lo + hi) / 2; if (a * (m + 1) * (m + 1) < 1ull << 44) lo = m + 1; else hi = m; }
		rsq_table[i] = (u16)(lo >> 1);
	}
	memset(&rsp, 0, sizeof rsp); rsp_new = 1;
}

/* ---- vector instructions */
#define VS (&rsp.v[op >> 11 & 31])
#define VT (&rsp.v[op >> 16 & 31])
#define VD (&rsp.v[op >> 6 & 31])
#define E (op >> 21 & 15)
static const u8 lane[16][8] = {
	{ 0, 1, 2, 3, 4, 5, 6, 7 }, { 0, 1, 2, 3, 4, 5, 6, 7 }, { 0, 0, 2, 2, 4, 4, 6, 6 }, { 1, 1, 3, 3, 5, 5, 7, 7 },
	{ 0, 0, 0, 0, 4, 4, 4, 4 }, { 1, 1, 1, 1, 5, 5, 5, 5 }, { 2, 2, 2, 2, 6, 6, 6, 6 }, { 3, 3, 3, 3, 7, 7, 7, 7 },
	{ 0, 0, 0, 0, 0, 0, 0, 0 }, { 1, 1, 1, 1, 1, 1, 1, 1 }, { 2, 2, 2, 2, 2, 2, 2, 2 }, { 3, 3, 3, 3, 3, 3, 3, 3 },
	{ 4, 4, 4, 4, 4, 4, 4, 4 }, { 5, 5, 5, 5, 5, 5, 5, 5 }, { 6, 6, 6, 6, 6, 6, 6, 6 }, { 7, 7, 7, 7, 7, 7, 7, 7 },
};
static inline s32 clamp(s32 v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
static inline u16 low(s32 h, u16 l) { return h < -32768 ? 0 : h > 32767 ? 0xFFFF : l; }
#define EACH for (int i = 0; i < 8; i++)
#define OP(name, ...) static void name(u32 op) { const Vec s = *VS, tt = *VT; const u8 *ln = lane[E]; Vec *d = VD; EACH { s32 a = s.s[i], b = tt.s[ln[i]]; (void)a; (void)b; __VA_ARGS__ } }
#define SETACC(x) do { s64 v_ = (x); rsp.al[i] = (u16)v_; rsp.ah[i] = (s32)(v_ >> 16); } while (0)
/* a 32-bit number is added to the lower part of the accumulator */
#define ADDACC(x) do { s32 x_ = (x); u32 l_ = rsp.al[i] + (u16)x_; rsp.al[i] = (u16)l_; rsp.ah[i] += (x_ >> 16) + (l_ >> 16); } while (0)
OP(vmulf, s64 p = (s64)a * b * 2 + 0x8000; SETACC(p); d->s[i] = clamp(rsp.ah[i]);)
OP(vmulu, s64 p = (s64)a * b * 2 + 0x8000; SETACC(p); d->u[i] = rsp.ah[i] < 0 ? 0 : rsp.ah[i] > 32767 ? 0xFFFF : rsp.ah[i];)
OP(vmulq, s32 p = a * b; if (p < 0) p += 31; rsp.ah[i] = p; rsp.al[i] = 0; d->s[i] = clamp(p >> 1) & ~15;)
OP(vmudl, rsp.al[i] = (u32)(u16)a * (u16)b >> 16; rsp.ah[i] = 0; d->u[i] = rsp.al[i];)
OP(vmudm, s32 p = a * (u16)b; rsp.al[i] = p; rsp.ah[i] = p >> 16; d->s[i] = p >> 16;)
OP(vmudn, s32 p = (u16)a * b; rsp.al[i] = p; rsp.ah[i] = p >> 16; d->u[i] = p;)
OP(vmudh, s32 p = a * b; rsp.al[i] = 0; rsp.ah[i] = p; d->s[i] = clamp(p);)
/* the upper part has 32 bits and turns over like the original */
OP(vmacf, s32 p = a * b; u32 l = rsp.al[i] + ((u32)p << 1 & 0xFFFF); rsp.al[i] = l; rsp.ah[i] += (p >> 15) + (l >> 16); d->s[i] = clamp(rsp.ah[i]);)
OP(vmacu, s32 p = a * b; u32 l = rsp.al[i] + ((u32)p << 1 & 0xFFFF); rsp.al[i] = l; rsp.ah[i] += (p >> 15) + (l >> 16); d->u[i] = rsp.ah[i] < 0 ? 0 : rsp.ah[i] > 32767 ? 0xFFFF : rsp.ah[i];)
OP(vmacq, s32 p = rsp.ah[i]; if (p < 0 && !(p & 32)) p += 32; else if (p >= 32 && !(p & 32)) p -= 32; rsp.ah[i] = p; d->s[i] = clamp(p >> 1) & ~15;)
OP(vmadl, u32 l = rsp.al[i] + ((u32)(u16)a * (u16)b >> 16); rsp.al[i] = l; rsp.ah[i] += l >> 16; d->u[i] = low(rsp.ah[i], rsp.al[i]);)
OP(vmadm, ADDACC(a * (u16)b); d->s[i] = clamp(rsp.ah[i]);)
OP(vmadn, ADDACC((u16)a * b); d->u[i] = low(rsp.ah[i], rsp.al[i]);)
OP(vmadh, rsp.ah[i] += a * b; d->s[i] = clamp(rsp.ah[i]);)
static void vrnd(u32 op, int neg) {
	const Vec tt = *VT; Vec *d = VD;
	EACH { s32 b = tt.s[lane[E][i]]; s64 p = op >> 11 & 1 ? (s64)b << 16 : b, acc = (s64)rsp.ah[i] << 16 | rsp.al[i]; if (neg ? acc < 0 : acc >= 0) acc += p; SETACC(acc); d->s[i] = clamp(rsp.ah[i]); }
}
static void vrndp(u32 op) { vrnd(op, 0); }
static void vrndn(u32 op) { vrnd(op, 1); }

OP(vadd, s32 r = a + b + rsp.co[i]; rsp.al[i] = r; d->s[i] = clamp(r); rsp.co[i] = rsp.ne[i] = 0;)
OP(vsub, s32 r = a - b - rsp.co[i]; rsp.al[i] = r; d->s[i] = clamp(r); rsp.co[i] = rsp.ne[i] = 0;)
OP(vabs, s32 r = a < 0 ? (b == -32768 ? 32767 : -b) : a > 0 ? b : 0; rsp.al[i] = a < 0 ? -b : r; d->s[i] = r;)
OP(vaddc, u32 r = (u16)a + (u16)b; rsp.al[i] = r; d->u[i] = r; rsp.co[i] = r >> 16; rsp.ne[i] = 0;)
OP(vsubc, s32 r = (u16)a - (u16)b; rsp.al[i] = r; d->u[i] = r; rsp.co[i] = r < 0; rsp.ne[i] = r != 0;)
OP(vzero, rsp.al[i] = a + b; d->u[i] = 0;)
static void vsar(u32 op) { Vec *d = VD; int e = E; EACH d->u[i] = e == 8 ? rsp.ah[i] >> 16 : e == 9 ? rsp.ah[i] : e == 10 ? rsp.al[i] : 0; }
#define COMPARE(cond) int c = (cond); rsp.cl[i] = c; rsp.ch[i] = 0; rsp.co[i] = rsp.ne[i] = 0; d->u[i] = rsp.al[i] = c ? a : b;
OP(vlt, COMPARE(a < b || (a == b && rsp.ne[i] && rsp.co[i])))
OP(veq, COMPARE(a == b && !rsp.ne[i]))
OP(vne, COMPARE(a != b || rsp.ne[i]))
OP(vge, COMPARE(a > b || (a == b && !(rsp.ne[i] && rsp.co[i]))))
OP(vcl,
	u16 r;
	if (rsp.co[i]) {
		if (!rsp.ne[i]) { u32 sum = (u16)a + (u16)b; int z = !(u16)sum, k = !(sum >> 16); rsp.cl[i] = rsp.ce[i] ? z || k : z && k; }
		r = rsp.cl[i] ? -b : a;
	} else { if (!rsp.ne[i]) rsp.ch[i] = (u16)a >= (u16)b; r = rsp.ch[i] ? b : a; }
	d->u[i] = rsp.al[i] = r; rsp.co[i] = rsp.ne[i] = rsp.ce[i] = 0;)
OP(vch,
	u16 r;
	if ((a ^ b) < 0) { s32 sum = a + b; rsp.cl[i] = sum <= 0; rsp.ch[i] = b < 0; r = sum <= 0 ? -b : a; rsp.co[i] = 1; rsp.ne[i] = sum != 0 && (u16)a != (u16)~b; rsp.ce[i] = sum == -1; }
	else { s32 dif = a - b; rsp.cl[i] = b < 0; rsp.ch[i] = dif >= 0; r = dif >= 0 ? b : a; rsp.co[i] = 0; rsp.ne[i] = dif != 0 && (u16)a != (u16)~b; rsp.ce[i] = 0; }
	d->u[i] = rsp.al[i] = r;)
OP(vcr,
	u16 r;
	if ((a ^ b) < 0) { rsp.ch[i] = b < 0; rsp.cl[i] = a + b + 1 <= 0; r = rsp.cl[i] ? ~b : a; } else { rsp.cl[i] = b < 0; rsp.ch[i] = a - b >= 0; r = rsp.ch[i] ? b : a; }
	d->u[i] = rsp.al[i] = r; rsp.co[i] = rsp.ne[i] = rsp.ce[i] = 0;)
OP(vmrg, d->u[i] = rsp.al[i] = rsp.cl[i] ? a : b; rsp.co[i] = rsp.ne[i] = 0;)
OP(vand, d->u[i] = rsp.al[i] = a & b;)
OP(vnand, d->u[i] = rsp.al[i] = ~(a & b);)
OP(vor, d->u[i] = rsp.al[i] = a | b;)
OP(vnor, d->u[i] = rsp.al[i] = ~(a | b);)
OP(vxor, d->u[i] = rsp.al[i] = a ^ b;)
OP(vnxor, d->u[i] = rsp.al[i] = ~(a ^ b);)
static void accl(u32 op) { const Vec *t = VT; const u8 *ln = lane[E]; EACH rsp.al[i] = t->u[ln[i]]; }
s32 rsp_reciprocal(s32 in) {
	const s32 mask = in >> 31; s32 data = in ^ mask; if (in > -32768) data -= mask;
	if (!data) return 0x7FFFFFFF; if (in == -32768) return (s32)0xFFFF0000;
	const int shift = __builtin_clz(data); return (s32)((0x10000u | rcp_table[((u32)data << shift & 0x7FC00000) >> 22]) << 14 >> (31 - shift)) ^ mask;
}
static void divide(u32 op, int root, int both) {
	s32 in = both && rsp.divdp ? (s32)((u32)(u16)rsp.divin << 16 | VT->u[E & 7]) : VT->s[E & 7], mask = in >> 31, data = in ^ mask, r;
	if (in > -32768) data -= mask;
	if (!data) r = 0x7FFFFFFF; else if (in == -32768) r = (s32)0xFFFF0000; else {
		int shift = __builtin_clz(data), at = ((u32)data << shift & 0x7FC00000) >> 22;
		if (root) { at = (at & 0x1FE) | (shift & 1); r = (s32)((0x10000u | rsq_table[at]) << 14 >> ((31 - shift) >> 1)) ^ mask; }
		else r = (s32)((0x10000u | rcp_table[at]) << 14 >> (31 - shift)) ^ mask;
	}
	rsp.divdp = 0; rsp.divout = r >> 16; accl(op); VD->u[op >> 11 & 7] = r;
}
static void vrcp(u32 op) { divide(op, 0, 0); }
static void vrcpl(u32 op) { divide(op, 0, 1); }
static void vrsq(u32 op) { divide(op, 1, 0); }
static void vrsql(u32 op) { divide(op, 1, 1); }
static void vrcph(u32 op) { s16 t = VT->s[E & 7]; accl(op); rsp.divdp = 1; rsp.divin = t; VD->s[op >> 11 & 7] = rsp.divout; }
static void vmov(u32 op) { u16 t = VT->u[lane[E][op >> 11 & 7]]; accl(op); VD->u[op >> 11 & 7] = t; }
static void vnop(u32 op) { (void)op; }
void (*const rsp_vector[64])(u32) = {
	vmulf, vmulu, vrndp, vmulq, vmudl, vmudm, vmudn, vmudh, vmacf, vmacu, vrndn, vmacq, vmadl, vmadm, vmadn, vmadh,
	vadd, vsub, vzero, vabs, vaddc, vsubc, vzero, vzero, vzero, vzero, vzero, vzero, vzero, vsar, vzero, vzero,
	vlt, veq, vne, vge, vcl, vch, vcr, vmrg, vand, vnand, vor, vnor, vxor, vnxor, vzero, vzero,
	vrcp, vrcpl, vrcph, vmov, vrsq, vrsql, vrcph, vnop, vzero, vzero, vzero, vzero, vzero, vzero, vzero, vnop,
};

/* ---- vector loads and stores */
static const u8 scale[12] = { 0, 1, 2, 3, 4, 4, 3, 3, 4, 4, 4, 4 };
void rsp_load(u32 op) {
	int k = op >> 11 & 31, e = op >> 7 & 15, n; Vec *v = VT;
	if (k > 11) return;
	u32 a = rsp.r[op >> 21 & 31] + ((s32)(op << 25) >> 25) * (1 << scale[k]);
	switch (k) {
	case 4: if (!(a & 15) && !e) { const u32 *p = &spmem[(a & 0xFFF) >> 2]; for (int i = 0; i < 4; i++) { v->u[i * 2] = p[i] >> 16; v->u[i * 2 + 1] = p[i]; } return; }
		n = 16 - (a & 15); goto bytes;
	case 1: if (!((a | e) & 1)) { v->u[e >> 1] = *(u16 *)(dmem + ((a & 0xFFF) ^ 2)); return; } n = 2; goto bytes;
	case 0: n = 1; goto bytes;
	case 2: n = 4; goto bytes;
	case 3: n = 8; if (!((a | e) & 1) && e <= 8) { u16 *d = &v->u[e >> 1]; for (int i = 0; i < 4; i++, a += 2) d[i] = *(const u16 *)(dmem + ((a & 0xFFE) ^ 2)); return; }
	bytes: for (; n-- && e < 16; e++, a++) vb(v, e, DB(a)); return;
	case 5: if (!((a | e) & 1) && !e) {             /* what sound programs do all the time: whole samples */
			const u8 *p = dmem + (a & 0xFF0); int n = a >> 1 & 7; u16 *d = &v->u[8 - n];
			for (int i = 0; i < n; i++) d[i] = *(const u16 *)(p + (i * 2 ^ 2)); return;
		}
		{ int at = 16 - ((a & 15) - e); a &= ~15u; for (; at < 16; at++, a++) if (at >= 0) vb(v, at, DB(a)); return; }
	case 6: case 7: { int x = (a & 7) - e; a &= ~7u; for (int i = 0; i < 8; i++) v->u[i] = DB(a + ((x + i) & 15)) << (k == 6 ? 8 : 7); return; }
	case 8: { int x = (a & 7) - e; a &= ~7u; for (int i = 0; i < 8; i++) v->u[i] = DB(a + ((x + i * 2) & 15)) << 7; return; }
	case 9: {
		int x = (a & 7) - e; Vec t; a &= ~7u;
		for (int i = 0; i < 4; i++) { t.u[i] = DB(a + ((x + i * 4) & 15)) << 7; t.u[i + 4] = DB(a + ((x + i * 4 + 8) & 15)) << 7; }
		for (int i = e; i < e + 8 && i < 16; i++) vb(v, i, VB(&t, i)); return;
	}
	case 11: {
		u32 from = a & ~7u, p = from + ((e + (a & 8)) & 15); int base = op >> 16 & 24, off = e >> 1;
		for (int i = 0; i < 16; i++) { vb(&rsp.v[base + off], i, DB(p)); if (++p == from + 16) p = from; if (i & 1) off = (off + 1) & 7; }
		return;
	}
	}
}
void rsp_store(u32 op) {
	int k = op >> 11 & 31, e = op >> 7 & 15, n; const Vec *v = VT;
	if (k > 11) return;
	u32 a = rsp.r[op >> 21 & 31] + ((s32)(op << 25) >> 25) * (1 << scale[k]);
	switch (k) {
	case 4: if (!(a & 15) && !e) { u32 *p = &spmem[(a & 0xFFF) >> 2]; for (int i = 0; i < 4; i++) p[i] = (u32)v->u[i * 2] << 16 | v->u[i * 2 + 1]; return; }
		n = 16 - (a & 15); goto bytes;
	case 1: if (!((a | e) & 1)) { *(u16 *)(dmem + ((a & 0xFFF) ^ 2)) = v->u[e >> 1]; return; } n = 2; goto bytes;
	case 0: n = 1; goto bytes;
	case 2: n = 4; goto bytes;
	case 3: n = 8;
	bytes: for (; n--; e++, a++) DB(a) = VB(v, e & 15); return;
	case 5: n = a & 15; e += 16 - n; a &= ~15u; goto bytes;
	case 6: case 7: for (int i = e; i < e + 8; i++, a++) DB(a) = ((i & 15) < 8) == (k == 6) ? v->u[i & 7] >> 8 : v->u[i & 7] >> 7; return;
	case 8: { int x = a & 7; a &= ~7u; for (int i = 0; i < 8; i++) DB(a + ((x + i * 2) & 15)) = VB(v, (e + i * 2) & 15) << 1 | VB(v, (e + i * 2 + 1) & 15) >> 7; return; }
	case 9: {
		static const s8 from[16][4] = { { 0, 1, 2, 3 }, { 6, 7, 4, 5 }, { -1 }, { -1 }, { 1, 2, 3, 0 }, { 7, 4, 5, 6 }, { -1 }, { -1 }, { 4, 5, 6, 7 }, { -1 }, { -1 }, { 3, 0, 1, 2 }, { 5, 6, 7, 4 }, { -1 }, { -1 }, { 0, 1, 2, 3 } };
		int x = a & 7; a &= ~7u; for (int i = 0; i < 4; i++) DB(a + ((x + i * 4) & 15)) = from[e][0] < 0 ? 0 : v->u[from[e][i]] >> 7; return;
	}
	case 10: { int x = a & 7; a &= ~7u; for (int i = e; i < e + 16; i++) DB(a + (x++ & 15)) = VB(v, i & 15); return; }
	case 11: { int base = op >> 16 & 24, el = 16 - (e & 14), x = (a & 7) - (e & 14); a &= ~7u; for (int r = base; r < base + 8; r++) for (int i = 0; i < 2; i++) { DB(a + (x++ & 15)) = VB(&rsp.v[r], el & 15); el++; } return; }
	}
}
static u32 bits(const u8 *lo, const u8 *hi) { u32 r = 0; EACH r |= lo[i] << i | (hi ? hi[i] << (i + 8) : 0); return r; }
void rsp_move(u32 op) {
	int rt = op >> 16 & 31, e = op >> 7 & 15, rd = op >> 11 & 31;
	switch (op >> 21 & 31) {
	case 0: if (rt) rsp.r[rt] = (s16)(VB(VS, e) << 8 | VB(VS, (e + 1) & 15)); break;
	case 2: if (rt) rsp.r[rt] = (rd & 3) == 0 ? (s16)bits(rsp.co, rsp.ne) : (rd & 3) == 1 ? (s16)bits(rsp.cl, rsp.ch) : bits(rsp.ce, 0); break;
	case 4: vb(&rsp.v[rd], e, rsp.r[rt] >> 8); if (e < 15) vb(&rsp.v[rd], e + 1, rsp.r[rt]); break;
	case 6: { u32 v = rsp.r[rt]; EACH { u8 l = v >> i & 1, h = v >> (i + 8) & 1; if ((rd & 3) == 0) rsp.co[i] = l, rsp.ne[i] = h; else if ((rd & 3) == 1) rsp.cl[i] = l, rsp.ch[i] = h; else rsp.ce[i] = l; } break; }
	}
}

/* ---- registers */
u32 rsp_mfc0(int r) {
	switch (r) {
	case 0: return sp.mem; case 1: return sp.dram; case 2: case 3: return 0xFF8; case 5: case 6: return 0;
	case 4: rsp.polls++; return sp.status;
	case 7: { u32 s = sp.sema; sp.sema = 1; if (s) rsp.polls++; return s; }
	case 8: return dp.start; case 9: return dp.end; case 10: return dp.cur; case 11: return dp.status; case 12: return (u32)now() * 2 / 3 & 0xFFFFFF;
	}
	return 0;
}
void rsp_mtc0(int r, u32 v) {
	rsp.polls = 0;
	switch (r) {
	case 0: sp.mem = v & 0x1FF8; break; case 1: sp.dram = v & 0xFFFFF8; break; case 2: sp_dma(0, v); break; case 3: sp_dma(1, v); break;
	case 4: sp_status_write(v); break; case 7: sp.sema = 0; break;
	case 8: case 9: case 10: case 11: dp_reg_write(r - 8, v); break;
	}
}

/* ---- the scalar part */
__attribute__((cold)) int rsp_interpret(int many) {
	u32 *const r = rsp.r;
	while (many-- > 0) {
		u32 pc = rsp.pc, op = spmem[1024 + (pc >> 2)];
		int rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31, sa = op >> 6 & 31; s32 imm = (s16)op; u32 at = r[rs] + imm;
		rsp.pc = rsp.npc; rsp.npc = (rsp.npc + 4) & 0xFFC; stats.rsp_ops++;
		if (op == 0x4b271094 || op == 0x4a05296c || op == 0x90c90000 || op == 0x48074000 || op == 0xc8190807 || op == 0x001b0c02 || op == 0x22e20c20 || op == 0xc8612001 || (op >> 25 == 0x25 && (op == 0x4be317d5 || op == 0x4be43fd5 || op == 0x4be647f2 || op == 0x4b00f58e || op == 0x4ba22a60 || op == 0x4a065ba7)) || op == 0x22f70008) {
			int (*f)(void) = rsp_known(pc); int to = f ? f() : 0; if (to) { rsp.pc = to & 0xFFC; rsp.npc = (to + 4) & 0xFFC; continue; } at = r[rs] + imm;
		}
#define GO(c) do { if (c) rsp.npc = (pc + 4 + imm * 4) & 0xFFC; } while (0)
		switch (op >> 26) {
		case 0:
			switch (op & 63) {
			case 0: r[rd] = r[rt] << sa; break; case 2: r[rd] = r[rt] >> sa; break; case 3: r[rd] = (s32)r[rt] >> sa; break;
			case 4: r[rd] = r[rt] << (r[rs] & 31); break; case 6: r[rd] = r[rt] >> (r[rs] & 31); break; case 7: r[rd] = (s32)r[rt] >> (r[rs] & 31); break;
			case 9: { u32 t = r[rs]; r[rd] = (pc + 8) & 0xFFC; rsp.npc = t & 0xFFC; break; }
			case 8: rsp.npc = r[rs] & 0xFFC; break;
			case 13: sp.status |= SPS_HALT | SPS_BROKE; if (sp.status & SPS_INTR) mi_raise(MI_SP); sp.pc = rsp.pc; return 0;
			case 32: case 33: r[rd] = r[rs] + r[rt]; break; case 34: case 35: r[rd] = r[rs] - r[rt]; break;
			case 36: r[rd] = r[rs] & r[rt]; break; case 37: r[rd] = r[rs] | r[rt]; break; case 38: r[rd] = r[rs] ^ r[rt]; break; case 39: r[rd] = ~(r[rs] | r[rt]); break;
			case 42: r[rd] = (s32)r[rs] < (s32)r[rt]; break; case 43: r[rd] = r[rs] < r[rt]; break;
			}
			break;
		case 1: if (rt & 16) r[31] = (pc + 8) & 0xFFC; GO(((s32)r[rs] >= 0) == (rt & 1)); break;
		case 3: r[31] = (pc + 8) & 0xFFC; /* fall through */
		case 2: rsp.npc = op << 2 & 0xFFC; break;
		case 4: GO(r[rs] == r[rt]); break; case 5: GO(r[rs] != r[rt]); break; case 6: GO((s32)r[rs] <= 0); break; case 7: GO((s32)r[rs] > 0); break;
		case 8: case 9: r[rt] = at; break; case 10: r[rt] = (s32)r[rs] < imm; break; case 11: r[rt] = r[rs] < (u32)imm; break;
		case 12: r[rt] = r[rs] & (u16)op; break; case 13: r[rt] = r[rs] | (u16)op; break; case 14: r[rt] = r[rs] ^ (u16)op; break; case 15: r[rt] = op << 16; break;
		case 16:
			if (rs == 0) { r[rt] = rsp_mfc0(rd & 15); if (rsp.polls > 100) { r[0] = 0; return 0; } }
			else if (rs == 4) { rsp_mtc0(rd & 15, r[rt]); if (sp.status & SPS_HALT) { sp.pc = rsp.pc; return 0; } }
			break;
		case 18: if (op & 1 << 25) rsp_vector[op & 63](op); else rsp_move(op); break;
		case 32: r[rt] = (s8)DB(at); break; case 36: r[rt] = DB(at); break;
		case 33: r[rt] = (s16)(DB(at) << 8 | DB(at + 1)); break; case 37: r[rt] = DB(at) << 8 | DB(at + 1); break;
		case 35: case 39: r[rt] = at & 3 ? (u32)DB(at) << 24 | DB(at + 1) << 16 | DB(at + 2) << 8 | DB(at + 3) : spmem[(at & 0xFFC) >> 2]; break;
		case 40: DB(at) = r[rt]; break; case 41: DB(at) = r[rt] >> 8; DB(at + 1) = r[rt]; break;
		case 43: if (at & 3) { DB(at) = r[rt] >> 24; DB(at + 1) = r[rt] >> 16; DB(at + 2) = r[rt] >> 8; DB(at + 3) = r[rt]; } else spmem[(at & 0xFFC) >> 2] = r[rt]; break;
		case 50: rsp_load(op); break; case 58: rsp_store(op); break;
		}
		r[0] = 0;
	}
	return 1;
}
#ifndef RSP_JIT
int rsp_new;
#define rsp_go rsp_interpret
#else
int rsp_go(int many);
#endif
void rsp_run(void) {
	if (!rsp.going) { rsp.pc = sp.pc; rsp.npc = (sp.pc + 4) & 0xFFC; }
	rsp.polls = 0; rsp.going = 1;
	int more = rsp_go(250000);                      /* longer ones go on later, the processor gets time in between */
	if (sp.status & SPS_HALT) rsp.going = 0; else { rsp.going = more ? 1 : 2; ev_in(EV_SP, more ? 200000 : 100000); }     /* 2: it waits for the processor, which wakes it when it writes to the registers */
}
