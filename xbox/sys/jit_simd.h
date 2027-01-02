/* MMX and SSE as code of the SH-4 (part of jit.c). Their registers stay in memory: the SH-4 has nothing that is 64 or 128 bits wide, and two or four
 * loads are cheap. Halves of an MMX register are calculated one after the other, mostly with two numbers of 16 bits at once. What needs many
 * steps (limits, comparisons) is a function in C with two addresses. (c) 2026 Pascal Papara. GPL v3 or later. */
typedef union { u64 q; u32 d[2]; s32 sd[2]; u16 w[4]; s16 sw[4]; u8 b[8]; s8 sb[8]; } M8;
extern char jit_two[];
enum { ID_MM = 20, ID_X0, ID_X4 };
static int near_ptr(int id) {                       /* r7 or r3 as pointer into cpu */
	static const u8 c[2] = { 7, 3 }; for (int k = 0; k < 2; k++) if (near_[k] == id) { near_last = k; return c[k]; }
	int k = !near_last, off = id == ID_MM ? offsetof(Cpu, mm) : id == ID_X0 ? 64 : 128; near_last = k; near_[k] = id;
	if (off < 128) { MOV(14, c[k]); ADDI(off, c[k]); } else { O(0xE000 | c[k] << 8 | off / 4); O(0x4008 | c[k] << 8); NM(0x300C, c[k], 14); } return c[k];
}
static int other(int r) { int k = r == 7; near_[k] = -1; return k ? 3 : 7; }       /* the other one of r7 and r3, for anything */
#define LD(to, d, r) O(0x5000 | (to) << 8 | (r) << 4 | (d) >> 2)        /* to = @(d, r) */
#define ST(from, d, r) O(0x1000 | (r) << 8 | (from) << 4 | (d) >> 2)
static void from_mem(const Ins *i, int n, int f) {  /* n words from memory into FR f and the following */
	if (careful) { Ins h = *i; for (int k = 0; k < n; k++, h.disp += 4) { Ad a = address(&h); load(&a, 4, 2); TO_FPUL(2); F1(0, f + k); } return; }
	Ad a = address(i); whole(&a); for (int k = 0; k < n; k++) F(k == n - 1 ? 8 : 9, 0, f + k);
}
static void to_mem(const Ins *i, int n, int f) {
	if (careful) { Ins h = *i; for (int k = 0; k < n; k++, h.disp += 4) { F1(1, f + k); FROM_FPUL(1); Ad a = address(&h); store(&a, 4, 1); } return; }
	Ad a = address(i); whole(&a); for (int k = 0; k < n; k++) { if (k) ADDI(4, 0); F(10, f + k, 0); }
}
static void spot(int off, int to) { if (off < 128) { MOV(14, to); ADDI(off, to); return; } imm(off, to); NM(0x300C, to, 14); }       /* an address in cpu; T stays */
static void from_cpu(int off, int n, int f) { spot(off, 0); for (int k = 0; k < n; k++) F(k == n - 1 ? 8 : 9, 0, f + k); }
static void to_cpu(int off, int n, int f) { spot(off + 4 * n, 0); for (int k = n; k--; ) F(11, f + k, 0); }
#define MMO(r) ((int)offsetof(Cpu, mm) + (r) * 8)
#define XO(r) (64 + (r) * 16)
#define TMP ((int)offsetof(Cpu, tmp))
static void two(void *f, int a, int b) { spot(a, 0); spot(b, 2); lit((u32)f, 1); lit((u32)jit_two, 3); O(0x430B); O(0x0009); forget_near(); }

/* ---- in C: a = a op b */
#define MF(name, k, e) static void name(M8 *a, const M8 *bb) { M8 b = *bb, o = *a; for (int n = 0; n < k; n++) { e; } *a = o; }
static inline int lim(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
/* mixing sounds goes through these: no steps back mostly */
static inline u32 sat16(s32 v) { return (s16)v == v ? (u16)v : (v >> 31 ^ 0x7FFF) & 0xFFFF; }
static inline u32 satu8(s32 v) { return v & ~255 ? ~v >> 31 & 255 : v; } static inline u32 sats8(s32 v) { return (s8)v == v ? (u8)v : (v >> 31 ^ 0x7F) & 255; }
static void m6B(u32 *a, const s32 *b) { const s32 *q = (s32 *)a; u32 x = sat16(q[0]) | sat16(q[1]) << 16, y = sat16(b[0]) | sat16(b[1]) << 16; a[0] = x; a[1] = y; }
static void m67(u32 *a, const s16 *b) { const s16 *q = (s16 *)a; u32 x = satu8(q[0]) | satu8(q[1]) << 8 | satu8(q[2]) << 16 | satu8(q[3]) << 24, y = satu8(b[0]) | satu8(b[1]) << 8 | satu8(b[2]) << 16 | satu8(b[3]) << 24; a[0] = x; a[1] = y; }
static void m63(u32 *a, const s16 *b) { const s16 *q = (s16 *)a; u32 x = sats8(q[0]) | sats8(q[1]) << 8 | sats8(q[2]) << 16 | sats8(q[3]) << 24, y = sats8(b[0]) | sats8(b[1]) << 8 | sats8(b[2]) << 16 | sats8(b[3]) << 24; a[0] = x; a[1] = y; }
static void mED(u32 *a, const u32 *b) { for (int n = 0; n < 2; n++) { u32 x = a[n], y = b[n], h = 0x80008000, s = ((x & ~h) + (y & ~h)) ^ ((x ^ y) & h); if (~(x ^ y) & (x ^ s) & h) s = sat16((s16)x + (s16)y) | sat16(((s32)x >> 16) + ((s32)y >> 16)) << 16; a[n] = s; } }
static void mE9(u32 *a, const u32 *b) { for (int n = 0; n < 2; n++) { u32 x = a[n], y = b[n], h = 0x80008000, s = ((x | h) - (y & ~h)) ^ (~(x ^ y) & h); if ((x ^ y) & (x ^ s) & h) s = sat16((s16)x - (s16)y) | sat16(((s32)x >> 16) - ((s32)y >> 16)) << 16; a[n] = s; } }
static inline u32 wide(u32 v) { return (v & 255) | (v & 0xFF00) << 8; }
static void m60(u32 *a, const u32 *b) { u32 x = a[0], y = b[0]; a[0] = wide(x) | wide(y) << 8; a[1] = wide(x >> 16) | wide(y >> 16) << 8; } static void m68(u32 *a, const u32 *b) { u32 x = a[1], y = b[1]; a[0] = wide(x) | wide(y) << 8; a[1] = wide(x >> 16) | wide(y >> 16) << 8; }
static void m64(s8 *a, const s8 *b) { for (int n = 0; n < 8; n++) a[n] = -(a[n] > b[n]); }
MF(m65, 4, o.w[n] = a->sw[n] > b.sw[n] ? 65535 : 0) MF(m66, 2, o.d[n] = a->sd[n] > b.sd[n] ? ~0u : 0) MF(m74, 8, o.b[n] = a->b[n] == b.b[n] ? 255 : 0) MF(m75, 4, o.w[n] = a->w[n] == b.w[n] ? 65535 : 0) MF(m76, 2, o.d[n] = a->d[n] == b.d[n] ? ~0u : 0)
MF(mD1, 4, o.w[n] = b.q > 15 ? 0 : a->w[n] >> b.d[0]) MF(mD2, 2, o.d[n] = b.q > 31 ? 0 : a->d[n] >> b.d[0]) MF(mD3, 1, o.q = b.q > 63 ? 0 : a->q >> b.d[0]) MF(mE1, 4, o.sw[n] = a->sw[n] >> (b.q > 15 ? 15 : b.d[0])) MF(mE2, 2, o.sd[n] = a->sd[n] >> (b.q > 31 ? 31 : b.d[0]))
MF(mF1, 4, o.w[n] = b.q > 15 ? 0 : a->w[n] << b.d[0]) MF(mF2, 2, o.d[n] = b.q > 31 ? 0 : a->d[n] << b.d[0]) MF(mF3, 1, o.q = b.q > 63 ? 0 : a->q << b.d[0]) MF(mE4, 4, o.w[n] = (u32)a->w[n] * b.w[n] >> 16)
MF(mD8, 8, o.b[n] = lim(a->b[n] - b.b[n], 0, 255)) MF(mD9, 4, o.w[n] = lim(a->w[n] - b.w[n], 0, 65535)) MF(mDC, 8, o.b[n] = lim(a->b[n] + b.b[n], 0, 255)) MF(mDD, 4, o.w[n] = lim(a->w[n] + b.w[n], 0, 65535))
MF(mE8, 8, o.b[n] = lim(a->sb[n] - b.sb[n], -128, 127)) MF(mEC, 8, o.b[n] = lim(a->sb[n] + b.sb[n], -128, 127))
MF(mDA, 8, if (b.b[n] < o.b[n]) o.b[n] = b.b[n]) MF(mDE, 8, if (b.b[n] > o.b[n]) o.b[n] = b.b[n]) MF(mEA, 4, if (b.sw[n] < o.sw[n]) o.sw[n] = b.sw[n]) MF(mEE, 4, if (b.sw[n] > o.sw[n]) o.sw[n] = b.sw[n]) MF(mE0, 8, o.b[n] = (a->b[n] + b.b[n] + 1) >> 1) MF(mE3, 4, o.w[n] = (a->w[n] + b.w[n] + 1) >> 1)
#define CMP(name, k, e) static void name(Xmm *a, const Xmm *b) { for (int n = 0; n < k; n++) { float x = a->f[n], y = b->f[n]; a->u[n] = (e) ? ~0u : 0; } }
#define CMPS(e, t) CMP(c4##t, 4, e) CMP(c1##t, 1, e)
CMPS(x == y, 0) CMPS(x < y, 1) CMPS(x <= y, 2) CMPS(x != x || y != y, 3) CMPS(!(x == y), 4) CMPS(!(x < y), 5) CMPS(!(x <= y), 6) CMPS(!(x != x || y != y), 7)

static inline s32 near_whole(float x) { union { float f; s32 i; } u; if (!(cpu.mxcsr & 0x6000) && x > -4e6f && x < 4e6f) { u.f = x + 12582912.f; return u.i - 0x4B400000; } return x86_sint(x, 0); }
static void cvt1(s32 *o, const float *f) { *o = near_whole(*f); } static void cvt2(s32 *o, const float *f) { s32 a = near_whole(f[0]), b = near_whole(f[1]); o[0] = a; o[1] = b; }

static void shift(int c, int r, int arith) { if (!c) return; O(0xE000 | (c & 255)); NM(arith ? 0x400C : 0x400D, r, 0); }     /* by c to the left, or -c to the right; R0 is lost */
static int mmx_native(const Ins *i) {
	int o = i->op, g = i->reg, mem = i->mod != 3, M, t; void *f = NULL;
	switch (o) {
	case 0x77: return 1;
	case 0x6E: if (mem) { from_mem(i, 1, 13); F1(1, 13); FROM_FPUL(1); M = near_ptr(ID_MM); } else { M = near_ptr(ID_MM); MOV(G[i->rm], 1); } ST(1, g * 8, M); O(0xE000); ST(0, g * 8 + 4, M); return 1;
	case 0x7E: M = near_ptr(ID_MM); if (!mem) { LD(G[i->rm], g * 8, M); wrote(i->rm); return 1; } if (careful) { LD(1, g * 8, M); TO_FPUL(1); F1(0, 13); to_mem(i, 1, 13); } else { from_cpu(MMO(g), 1, 13); to_mem(i, 1, 13); } return 1;
	case 0x6F: if (mem) { from_mem(i, 2, 13); to_cpu(MMO(g), 2, 13); } else { M = near_ptr(ID_MM); LD(1, i->rm * 8, M); LD(2, i->rm * 8 + 4, M); ST(1, g * 8, M); ST(2, g * 8 + 4, M); } return 1;
	case 0x7F: case 0xE7: if (!mem) { if (o == 0xE7) return 0; M = near_ptr(ID_MM); LD(1, g * 8, M); LD(2, g * 8 + 4, M); ST(1, i->rm * 8, M); ST(2, i->rm * 8 + 4, M); return 1; } from_cpu(MMO(g), 2, 13); to_mem(i, 2, 13); return 1;
	case 0x71: case 0x72: case 0x73: {
		int r = i->rm * 8, c = i->imm & 255, k = i->reg; if (mem || (k != 2 && k != 4 && k != 6) || (o == 0x73 && k == 4)) return 0; M = near_ptr(ID_MM); int w = o == 0x71 ? 16 : o == 0x72 ? 32 : 64;
		if (c >= w) { if (k != 4) { O(0xE000); ST(0, r, M); ST(0, r + 4, M); return 1; } c = w - 1; } if (!c) return 1;
		if (w == 64) { int lo = r, hi = r + 4; if (k == 6) { lo = r + 4; hi = r; } int s = k == 6 ? 1 : -1;          /* hi: the half that the bits come from */
			if (c >= 32) { LD(1, hi, M); shift(s * (c - 32), 1, 0); ST(1, lo, M); O(0xE000); ST(0, hi, M); } else { LD(1, lo, M); LD(2, hi, M); shift(s * c, 1, 0); t = other(M); MOV(2, t); shift(-s * (32 - c), t, 0); NM(0x200B, 1, t); shift(s * c, 2, 0); ST(1, lo, M); ST(2, hi, M); }
			return 1; }
		for (int h = 0; h < 8; h += 4) {
			LD(1, r + h, M); if (w == 32) { shift(k == 6 ? c : -c, 1, k == 4); ST(1, r + h, M); continue; }
			if (k == 6) { NM(0x600D, 2, 1); O(0x4129); shift(c, 2, 0); shift(c, 1, 0); NM(0x600D, 2, 2); O(0x4128); } else { NM(k == 4 ? 0x600F : 0x600D, 2, 1); shift(-c, 2, k == 4); shift(-c, 1, k == 4); NM(0x600D, 2, 2); O(0x4129); O(0x4128); }
			NM(0x200B, 1, 2); ST(1, r + h, M);
		}
		return 1; }
	case 0x70: if (mem) { from_mem(i, 2, 13); to_cpu(TMP, 2, 13); spot(TMP, 2); M = near_ptr(ID_MM); } else { M = near_ptr(ID_MM); MOV(M, 2); ADDI(i->rm * 8, 2); } t = other(M);
		for (int h = 0; h < 2; h++) { int lo = i->imm >> h * 4 & 3, hi = i->imm >> (h * 4 + 2) & 3; O(0x8500 | 2 << 4 | lo); NM(0x600D, h ? t : 1, 0); O(0x8500 | 2 << 4 | hi); O(0x4028); NM(0x200B, h ? t : 1, 0); } ST(1, g * 8, M); ST(t, g * 8 + 4, M); return 1;
	case 0xC5: if (mem) return 0; M = near_ptr(ID_MM); MOV(M, 1); ADDI(i->rm * 8, 1); O(0x8500 | 1 << 4 | (i->imm & 3)); NM(0x600D, G[g], 0); wrote(g); return 1;
	case 0xC4: if (mem) return 0; M = near_ptr(ID_MM); MOV(M, 1); ADDI(g * 8, 1); MOV(G[i->rm], 0); O(0x8100 | 1 << 4 | (i->imm & 3)); return 1;
#define C_(n) case 0x##n: f = m##n; break;
	C_(60) C_(68) C_(63) C_(67) C_(6B) C_(64) C_(65) C_(66) C_(74) C_(75) C_(76) C_(D1) C_(D2) C_(D3) C_(E1) C_(E2) C_(F1) C_(F2) C_(F3) C_(E4) C_(D8) C_(D9) C_(DC) C_(DD) C_(E8) C_(E9) C_(EC) C_(ED) C_(DA) C_(DE) C_(EA) C_(EE) C_(E0) C_(E3)
	case 0x61: case 0x62: case 0x69: case 0x6A: case 0xD5: case 0xE5: case 0xF5: case 0xDB: case 0xDF: case 0xEB: case 0xEF: case 0xF8: case 0xF9: case 0xFA: case 0xFC: case 0xFD: case 0xFE: break;
	default: return 0;
	}
	if (f) { if (mem) { from_mem(i, 2, 13); to_cpu(TMP, 2, 13); } two(f, MMO(g), mem ? TMP : MMO(i->rm)); return 1; }
	if (o == 0xEF && !mem && g == i->rm) { M = near_ptr(ID_MM); O(0xE000); ST(0, g * 8, M); ST(0, g * 8 + 4, M); return 1; }
	if (mem) from_mem(i, 2, 13); M = near_ptr(ID_MM); t = other(M);
#define B(h, to) do { if (mem) { F1(1, 13 + (h)); FROM_FPUL(to); } else LD(to, i->rm * 8 + (h) * 4, M); } while (0)
	if (o == 0x62) { B(0, 2); ST(2, g * 8 + 4, M); return 1; }
	if (o == 0x6A) { LD(1, g * 8 + 4, M); B(1, 2); ST(1, g * 8, M); ST(2, g * 8 + 4, M); return 1; }
	if (o == 0x61 || o == 0x69) { int h = o == 0x69; LD(1, g * 8 + h * 4, M); B(h, 2); NM(0x600D, 0, 1); MOV(2, t); O(0x4028 | t << 8); NM(0x200B, 0, t); ST(0, g * 8, M); O(0x4129); O(0x4229); O(0x4228); NM(0x200B, 1, 2); ST(1, g * 8 + 4, M); return 1; }
	for (int h = 0; h < 2; h++) {
		LD(1, g * 8 + h * 4, M); B(h, 2);
		switch (o) {
		case 0xFE: NM(0x300C, 1, 2); break; case 0xFA: NM(0x3008, 1, 2); break; case 0xDB: NM(0x2009, 1, 2); break; case 0xDF: NM(0x6007, 1, 1); NM(0x2009, 1, 2); break; case 0xEB: NM(0x200B, 1, 2); break; case 0xEF: NM(0x200A, 1, 2); break;
		case 0xFD: case 0xF9: { int k = o == 0xFD ? 0x300C : 0x3008; MOV(1, 0); NM(k, 0, 2); O(0x4129); O(0x4229); NM(k, 1, 2); NM(0x600D, 0, 0); O(0x4128); NM(0x200B, 1, 0); break; }
		case 0xFC: lit(0x80808080, t); MOV(1, 0); NM(0x200A, 0, 2); NM(0x2009, 0, t); NM(0x6007, t, t); NM(0x2009, 1, t); NM(0x2009, 2, t); NM(0x300C, 1, 2); NM(0x200A, 1, 0); break;
		case 0xF8: lit(0x80808080, t); MOV(1, 0); NM(0x200A, 0, 2); NM(0x6007, 0, 0); NM(0x2009, 0, t); NM(0x200B, 1, t); NM(0x6007, t, t); NM(0x2009, 2, t); NM(0x3008, 1, 2); NM(0x200A, 1, 0); break;
		case 0xF5: case 0xD5: case 0xE5: NM(0x200F, 1, 2); O(0x001A); O(0x4129); O(0x4229); NM(0x200F, 1, 2); O(0x011A);
			if (o == 0xF5) NM(0x300C, 1, 0); else if (o == 0xD5) { O(0x4128); NM(0x600D, 0, 0); NM(0x200B, 1, 0); } else { O(0x4029); O(0x4129); O(0x4128); NM(0x200B, 1, 0); } break;
		}
		ST(1, g * 8 + h * 4, M);
	}
	return 1;
}
static int sse_native(const Ins *i) {
	int o = i->op, g = i->reg, mem = i->mod != 3, one_ = i->rep == 0xF3, n = one_ ? 1 : 4, P, Q, t; if (i->rep == 0xF2 || i->o16) return 0;
#define PTR(r) near_ptr((r) < 4 ? ID_X0 : ID_X4)
#define XD(r, n) (((r) & 3) * 16 + (n) * 4)
	fp_rest();
	switch (o) {
	case 0x10: case 0x28: if (one_ && mem) { from_mem(i, 1, 0); for (int k = 1; k < 4; k++) O(0xF08D | k << 8); to_cpu(XO(g), 4, 0); return 1; } if (mem) from_mem(i, n, 0); else from_cpu(XO(i->rm), n, 0); to_cpu(XO(g), n, 0); return 1;
	case 0x11: case 0x29: case 0x2B: from_cpu(XO(g), n, 0); if (mem) to_mem(i, n, 0); else to_cpu(XO(i->rm), n, 0); return 1;
	case 0x12: case 0x16: if (mem) from_mem(i, 2, 0); else from_cpu(XO(i->rm) + (o == 0x12 ? 8 : 0), 2, 0); to_cpu(XO(g) + (o == 0x16 ? 8 : 0), 2, 0); return 1;
	case 0x13: case 0x17: if (!mem) return 0; from_cpu(XO(g) + (o == 0x17 ? 8 : 0), 2, 0); to_mem(i, 2, 0); return 1;
	case 0x2A: if (!one_) return 0; if (mem) { Ad a = address(i); load(&a, 4, 1); TO_FPUL(1); } else TO_FPUL(G[i->rm]); F1(2, 0); to_cpu(XO(g), 1, 0); return 1;
	case 0x2C: if (!one_) return 0; if (mem) from_mem(i, 1, 0); else from_cpu(XO(i->rm), 1, 0); F1(3, 0); FROM_FPUL(G[g]); lit(0x7FFFFFFF, 1); NM(0x3000, G[g], 1); O(0x8B00); ADDI(1, G[g]); wrote(g); return 1;
	case 0x2D: if (mem) { from_mem(i, one_ ? 1 : 2, 0); to_cpu(TMP, one_ ? 1 : 2, 0); } two(one_ ? cvt1 : cvt2, one_ ? TMP : MMO(g), mem ? TMP : XO(i->rm)); if (one_) { spot(TMP, 0); NM(0x6002, G[g], 0); wrote(g); } return 1;
	case 0x2E: case 0x2F: if (mem) from_mem(i, 1, 4); else from_cpu(XO(i->rm), 1, 4); from_cpu(XO(g), 1, 0); if (keep[now_k]) {
		u16 *x, *y, *z; O(0xE200); F(5, 4, 0); x = p; O(0x8900); O(0xE201); F(5, 0, 4); y = p; O(0x8900); O(0xE240); F(4, 0, 4); z = p; O(0x8900); O(0xE245); *x |= p - x - 2; *y |= p - y - 2; *z |= p - z - 2;
		LD(1, 52, 14); lit(~0x8D5u, 0); NM(0x2009, 1, 0); NM(0x200B, 1, 2); ST(1, 52, 14); O(0xE000); ST(0, C_FL, 14); }
		if (fuse[now_k] >= 0) { F(5, 4, 0); if (fuse[now_k] == 1) { O(0x8900); F(4, 0, 4); } t_inverted = 1; } return 1;      /* above, or at least equal; the opposite is below (or equal), and that is also so when there is no order */
	case 0x50: if (mem) return 0; P = PTR(i->rm); O(0xE200); for (int k = 3; k >= 0; k--) { LD(1, XD(i->rm, k), P); O(0x4100); O(0x4224); } MOV(2, G[g]); wrote(g); return 1;
	case 0x54: case 0x55: case 0x56: case 0x57:
		if (o == 0x57 && !mem && g == i->rm) { for (int k = 0; k < 4; k++) O(0xF08D | k << 8); to_cpu(XO(g), 4, 0); return 1; }
		if (mem) from_mem(i, 4, 0); P = PTR(g); Q = mem ? 0 : PTR(i->rm); for (int k = 0; k < 4; k++) { LD(1, XD(g, k), P); if (mem) { F1(1, k); FROM_FPUL(2); } else LD(2, XD(i->rm, k), Q); if (o == 0x55) NM(0x6007, 1, 1); NM(o == 0x56 ? 0x200B : o == 0x57 ? 0x200A : 0x2009, 1, 2); ST(1, XD(g, k), P); } return 1;
	case 0x51: case 0x52: case 0x53: if (mem) from_mem(i, n, 0); else from_cpu(XO(i->rm), n, 0);
		for (int k = 0; k < n; k++) { if (o != 0x53) F1(6, k); if (o != 0x51) { O(0xF09D | 4 << 8); F(3, k, 4); F(12, 4, k); } } to_cpu(XO(g), n, 0); return 1;
	case 0x58: case 0x59: case 0x5C: case 0x5D: case 0x5E: case 0x5F: if (mem) from_mem(i, n, 4); else from_cpu(XO(i->rm), n, 4); from_cpu(XO(g), n, 0);
		for (int k = 0; k < n; k++) switch (o) { case 0x58: F(0, 4 + k, k); break; case 0x59: F(2, 4 + k, k); break; case 0x5C: F(1, 4 + k, k); break; case 0x5E: F(3, 4 + k, k); break; case 0x5D: F(5, k, 4 + k); O(0x8900); F(12, 4 + k, k); break; case 0x5F: F(5, 4 + k, k); O(0x8900); F(12, 4 + k, k); break; }
		to_cpu(XO(g), n, 0); return 1;
	case 0xC2: { static void *const c4[8] = { c40, c41, c42, c43, c44, c45, c46, c47 }, *const c1[8] = { c10, c11, c12, c13, c14, c15, c16, c17 }; if (mem) { from_mem(i, n, 0); to_cpu(TMP, n, 0); } two((one_ ? c1 : c4)[i->imm & 7], XO(g), mem ? TMP : XO(i->rm)); return 1; }
	case 0x14: case 0x15: case 0xC6: {
		int w[4]; if (o == 0xC6) for (int k = 0; k < 4; k++) w[k] = (i->imm >> 2 * k & 3) + (k > 1 ? 4 : 0); else for (int k = 0; k < 4; k++) w[k] = (o == 0x15 ? 2 : 0) + k / 2 + (k & 1 ? 4 : 0);      /* 4 and more: of the second one */
		if (mem) from_mem(i, 4, 4); else from_cpu(XO(i->rm), 4, 4); from_cpu(XO(g), 4, 0); spot(XO(g) + 16, 0); for (int k = 4; k--; ) F(11, w[k], 0); return 1; }
	}
	(void)t; return 0;
}
static int is_simd(const Ins *i) { int o = i->op; return i->map && ((o >= 0x10 && o < 0x18) || (o >= 0x28 && o < 0x30) || (o >= 0x50 && o < 0x78) || o == 0x7E || o == 0x7F || o == 0xC2 || (o >= 0xC4 && o < 0xC7) || o >= 0xD1); }
static int simd(const Ins *i) {
	int o = i->op;
	if (o == 0xAE) return i->mod == 3 && i->reg >= 5;                 /* fences */
	if ((o >= 0x10 && o < 0x18) || (o >= 0x28 && o < 0x30) || (o >= 0x50 && o < 0x60) || o == 0xC2 || o == 0xC6) return sse_native(i);
	if ((o >= 0x60 && o < 0x78) || o == 0x7E || o == 0x7F || o == 0xC4 || o == 0xC5 || (o >= 0xD1 && o <= 0xFE)) { if (i->rep || i->o16) return 0; fp_rest(); return mmx_native(i); }
	return 0;
}
