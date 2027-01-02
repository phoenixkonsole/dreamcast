/* The main processor of the PS2, one instruction after the other. On the console jit.c does most of this, and calls ee_op() for the rest.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <math.h>
#ifdef TRACE
#include <stdio.h>
#include <stdlib.h>
#endif
#include "ps2.h"
Cpu cpu __attribute__((aligned(32)));
void (*cpu_go)(void) = ee_run;
static void nothing(void) {} void (*cpu_forget)(void) = nothing;
#define RS (op >> 21 & 31)
#define RT (op >> 16 & 31)
#define RD (op >> 11 & 31)
#define SA (op >> 6 & 31)
#define IMM ((s32)(s16)op)
#define LO(r) cpu.lo[r]
#define S32(r) ((s32)cpu.lo[r])

typedef union { u8 b[16]; s8 sb[16]; u16 h[8]; s16 sh[8]; u32 w[4]; s32 sw[4]; u64 d[2]; } Q;
static inline Q get(int r) { Q q; q.w[0] = cpu.lo[r]; q.w[1] = cpu.hi[r]; q.w[2] = cpu.up[r][0]; q.w[3] = cpu.up[r][1]; return q; }
static inline void put(int r, Q q) { if (r) { cpu.lo[r] = q.w[0]; cpu.hi[r] = q.w[1]; cpu.up[r][0] = q.w[2]; cpu.up[r][1] = q.w[3]; } }

/* ---- multimedia instructions: 128 bits in parts */
static s32 sat16(s32 v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static s32 sat8(s32 v) { return v > 127 ? 127 : v < -128 ? -128 : v; }
static s32 sat32(s64 v) { return v > 0x7FFFFFFF ? 0x7FFFFFFF : v < -0x80000000ll ? (s32)0x80000000 : (s32)v; }
#define EACHN(n) for (int i = 0; i < n; i++)
static void mmi0(u32 op) {
	Q s = get(RS), t = get(RT), d = { .d = { 0, 0 } };
	switch (SA) {
	case 0: EACHN(4) d.w[i] = s.w[i] + t.w[i]; break;
	case 1: EACHN(4) d.w[i] = s.w[i] - t.w[i]; break;
	case 2: EACHN(4) d.w[i] = s.sw[i] > t.sw[i] ? ~0u : 0; break;
	case 3: EACHN(4) d.w[i] = s.sw[i] > t.sw[i] ? s.w[i] : t.w[i]; break;
	case 4: EACHN(8) d.h[i] = s.h[i] + t.h[i]; break;
	case 5: EACHN(8) d.h[i] = s.h[i] - t.h[i]; break;
	case 6: EACHN(8) d.h[i] = s.sh[i] > t.sh[i] ? 0xFFFF : 0; break;
	case 7: EACHN(8) d.h[i] = s.sh[i] > t.sh[i] ? s.h[i] : t.h[i]; break;
	case 8: EACHN(16) d.b[i] = s.b[i] + t.b[i]; break;
	case 9: EACHN(16) d.b[i] = s.b[i] - t.b[i]; break;
	case 10: EACHN(16) d.b[i] = s.sb[i] > t.sb[i] ? 0xFF : 0; break;
	case 16: EACHN(4) d.sw[i] = sat32((s64)s.sw[i] + t.sw[i]); break;
	case 17: EACHN(4) d.sw[i] = sat32((s64)s.sw[i] - t.sw[i]); break;
	case 18: d.w[0] = t.w[0]; d.w[1] = s.w[0]; d.w[2] = t.w[1]; d.w[3] = s.w[1]; break;               /* PEXTLW */
	case 19: d.w[0] = t.w[0]; d.w[1] = t.w[2]; d.w[2] = s.w[0]; d.w[3] = s.w[2]; break;               /* PPACW */
	case 20: EACHN(8) d.sh[i] = sat16(s.sh[i] + t.sh[i]); break;
	case 21: EACHN(8) d.sh[i] = sat16(s.sh[i] - t.sh[i]); break;
	case 22: EACHN(4) { d.h[i * 2] = t.h[i]; d.h[i * 2 + 1] = s.h[i]; } break;
	case 23: EACHN(4) { d.h[i] = t.h[i * 2]; d.h[i + 4] = s.h[i * 2]; } break;
	case 24: EACHN(16) d.sb[i] = sat8(s.sb[i] + t.sb[i]); break;
	case 25: EACHN(16) d.sb[i] = sat8(s.sb[i] - t.sb[i]); break;
	case 26: EACHN(8) { d.b[i * 2] = t.b[i]; d.b[i * 2 + 1] = s.b[i]; } break;
	case 27: EACHN(8) { d.b[i] = t.b[i * 2]; d.b[i + 8] = s.b[i * 2]; } break;
	case 30: EACHN(4) { u32 v = t.w[i]; d.w[i] = (v & 31) << 3 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 19 | (v >> 15 & 1) << 31; } break;
	case 31: EACHN(4) { u32 v = t.w[i]; d.w[i] = (v >> 3 & 31) | (v >> 11 & 31) << 5 | (v >> 19 & 31) << 10 | (v >> 31) << 15; } break;
	default: if (talk) say("mmi0 %d", SA);
	}
	put(RD, d);
}
static void mmi1(u32 op) {
	Q s = get(RS), t = get(RT), d = { .d = { 0, 0 } };
	switch (SA) {
	case 1: EACHN(4) d.w[i] = t.w[i] == 0x80000000 ? 0x7FFFFFFF : t.sw[i] < 0 ? -t.w[i] : t.w[i]; break;
	case 2: EACHN(4) d.w[i] = s.w[i] == t.w[i] ? ~0u : 0; break;
	case 3: EACHN(4) d.w[i] = s.sw[i] < t.sw[i] ? s.w[i] : t.w[i]; break;
	case 4: EACHN(4) { d.h[i] = s.h[i] - t.h[i]; d.h[i + 4] = s.h[i + 4] + t.h[i + 4]; } break;
	case 5: EACHN(8) d.h[i] = t.h[i] == 0x8000 ? 0x7FFF : t.sh[i] < 0 ? -t.sh[i] : t.h[i]; break;
	case 6: EACHN(8) d.h[i] = s.h[i] == t.h[i] ? 0xFFFF : 0; break;
	case 7: EACHN(8) d.h[i] = s.sh[i] < t.sh[i] ? s.h[i] : t.h[i]; break;
	case 10: EACHN(16) d.b[i] = s.b[i] == t.b[i] ? 0xFF : 0; break;
	case 16: EACHN(4) { u32 r = s.w[i] + t.w[i]; d.w[i] = r < s.w[i] ? ~0u : r; } break;
	case 17: EACHN(4) d.w[i] = s.w[i] < t.w[i] ? 0 : s.w[i] - t.w[i]; break;
	case 18: d.w[0] = t.w[2]; d.w[1] = s.w[2]; d.w[2] = t.w[3]; d.w[3] = s.w[3]; break;
	case 20: EACHN(8) { u32 r = s.h[i] + t.h[i]; d.h[i] = r > 65535 ? 65535 : r; } break;
	case 21: EACHN(8) d.h[i] = s.h[i] < t.h[i] ? 0 : s.h[i] - t.h[i]; break;
	case 22: EACHN(4) { d.h[i * 2] = t.h[i + 4]; d.h[i * 2 + 1] = s.h[i + 4]; } break;
	case 24: EACHN(16) { u32 r = s.b[i] + t.b[i]; d.b[i] = r > 255 ? 255 : r; } break;
	case 25: EACHN(16) d.b[i] = s.b[i] < t.b[i] ? 0 : s.b[i] - t.b[i]; break;
	case 26: EACHN(8) { d.b[i * 2] = t.b[i + 8]; d.b[i * 2 + 1] = s.b[i + 8]; } break;
	case 27: { u32 n = cpu.sa & 15; EACHN(16) { u32 k = i + n; d.b[i] = k < 16 ? t.b[k] : s.b[k - 16]; } } break;     /* QFSRV */
	default: if (talk) say("mmi1 %d", SA);
	}
	put(RD, d);
}
static void lohi(Q l, Q h) { for (int i = 0; i < 4; i++) { cpu.mlo[i] = l.w[i]; cpu.mhi[i] = h.w[i]; } }
static void mmi2(u32 op) {
	Q s = get(RS), t = get(RT), d = { .d = { 0, 0 } }, l, h;
	memcpy(&l, cpu.mlo, 16); memcpy(&h, cpu.mhi, 16);
	switch (SA) {
	case 0: case 4: EACHN(2) { s64 r = (s64)s.sw[i * 2] * t.sw[i * 2], a = (s64)((u64)h.w[i * 2] << 32 | l.w[i * 2]); r = SA ? a - r : a + r; d.d[i] = r; l.d[i] = (s64)(s32)r; h.d[i] = (s64)(s32)(r >> 32); } lohi(l, h); break;
	case 2: d.w[0] = t.w[0] << (s.w[0] & 31); d.w[2] = t.w[2] << (s.w[2] & 31); d.w[1] = d.sw[0] >> 31; d.w[3] = d.sw[2] >> 31; break;
	case 3: d.w[0] = t.w[0] >> (s.w[0] & 31); d.w[2] = t.w[2] >> (s.w[2] & 31); d.w[1] = d.sw[0] >> 31; d.w[3] = d.sw[2] >> 31; break;
	case 8: d = h; break;
	case 9: d = l; break;
	case 10: EACHN(4) { d.h[i * 2] = t.h[i]; d.h[i * 2 + 1] = s.h[i + 4]; } break;                       /* PINTH */
	case 12: EACHN(2) { s64 r = (s64)s.sw[i * 2] * t.sw[i * 2]; d.d[i] = r; l.d[i] = (s64)(s32)r; h.d[i] = (s64)(s32)(r >> 32); } lohi(l, h); break;
	case 13: EACHN(2) { s32 a = s.sw[i * 2], b = t.sw[i * 2], q = b ? a == (s32)0x80000000 && b == -1 ? a : a / b : a < 0 ? 1 : -1, r = b ? b == -1 ? 0 : a % b : a; l.d[i] = (s64)q; h.d[i] = (s64)r; } lohi(l, h); return;
	case 14: d.d[0] = t.d[0]; d.d[1] = s.d[0]; break;                                                      /* PCPYLD */
	case 16: case 20: case 28: {                                                                         /* PMADDH PMSUBH PMULTH */
		static const u8 hi_[8] = { 0, 0, 1, 1, 0, 0, 1, 1 };
		EACHN(8) { s32 r = s.sh[i] * t.sh[i]; u32 *w = hi_[i] ? &h.w[(i & 4) / 2 + (i & 1)] : &l.w[(i & 4) / 2 + (i & 1)]; *w = SA == 28 ? r : SA == 16 ? *w + r : *w - r; }
		lohi(l, h); d.w[0] = l.w[0]; d.w[1] = h.w[0]; d.w[2] = l.w[2]; d.w[3] = h.w[2]; } break;
	case 17: case 21: {                                                                                 /* PHMADH PHMSBH */
		EACHN(4) { s32 r = s.sh[i * 2 + 1] * t.sh[i * 2 + 1], q = s.sh[i * 2] * t.sh[i * 2]; d.w[i] = SA == 17 ? r + q : r - q; }
		l.w[0] = d.w[0]; h.w[0] = d.w[1]; l.w[2] = d.w[2]; h.w[2] = d.w[3]; lohi(l, h); } break;
	case 18: d.d[0] = s.d[0] & t.d[0]; d.d[1] = s.d[1] & t.d[1]; break;
	case 19: d.d[0] = s.d[0] ^ t.d[0]; d.d[1] = s.d[1] ^ t.d[1]; break;
	case 26: EACHN(2) { d.h[i * 4] = t.h[i * 4 + 2]; d.h[i * 4 + 1] = t.h[i * 4 + 1]; d.h[i * 4 + 2] = t.h[i * 4]; d.h[i * 4 + 3] = t.h[i * 4 + 3]; } break;   /* PEXEH */
	case 27: EACHN(2) { d.h[i * 4] = t.h[i * 4 + 3]; d.h[i * 4 + 1] = t.h[i * 4 + 2]; d.h[i * 4 + 2] = t.h[i * 4 + 1]; d.h[i * 4 + 3] = t.h[i * 4]; } break;       /* PREVH */
	case 29: {                                /* PDIVBW */
		s32 b = t.sh[0]; EACHN(4) { s32 a = s.sw[i]; l.sw[i] = b ? a == (s32)0x80000000 && b == -1 ? a : a / b : a < 0 ? 1 : -1; h.sw[i] = b ? b == -1 ? 0 : a % b : a; } } lohi(l, h); return;
	case 30: d.w[0] = t.w[2]; d.w[1] = t.w[1]; d.w[2] = t.w[0]; d.w[3] = t.w[3]; break;                       /* PEXEW */
	case 31: d.w[0] = t.w[1]; d.w[1] = t.w[2]; d.w[2] = t.w[0]; d.w[3] = t.w[3]; break;                       /* PROT3W */
	default: if (talk) say("mmi2 %d", SA);
	}
	put(RD, d);
}
static void mmi3(u32 op) {
	Q s = get(RS), t = get(RT), d = { .d = { 0, 0 } }, l, h;
	memcpy(&l, cpu.mlo, 16); memcpy(&h, cpu.mhi, 16);
	switch (SA) {
	case 0: EACHN(2) { u64 r = (u64)s.w[i * 2] * t.w[i * 2] + ((u64)h.w[i * 2] << 32 | l.w[i * 2]); d.d[i] = r; l.d[i] = (s64)(s32)r; h.d[i] = (s64)(s32)(r >> 32); } lohi(l, h); break;
	case 3: d.w[0] = t.sw[0] >> (s.w[0] & 31); d.w[2] = t.sw[2] >> (s.w[2] & 31); d.w[1] = d.sw[0] >> 31; d.w[3] = d.sw[2] >> 31; break;
	case 8: h = s; lohi(l, h); return;
	case 9: l = s; lohi(l, h); return;
	case 10: EACHN(4) { d.h[i * 2] = t.h[i * 2]; d.h[i * 2 + 1] = s.h[i * 2]; } break;                    /* PINTEH */
	case 12: EACHN(2) { u64 r = (u64)s.w[i * 2] * t.w[i * 2]; d.d[i] = r; l.d[i] = (s64)(s32)r; h.d[i] = (s64)(s32)(r >> 32); } lohi(l, h); break;
	case 13: EACHN(2) { u32 a = s.w[i * 2], b = t.w[i * 2]; l.d[i] = (s64)(s32)(b ? a / b : ~0u); h.d[i] = (s64)(s32)(b ? a % b : a); } lohi(l, h); return;
	case 14: d.d[0] = s.d[1]; d.d[1] = t.d[1]; break;                                                      /* PCPYUD */
	case 18: d.d[0] = s.d[0] | t.d[0]; d.d[1] = s.d[1] | t.d[1]; break;
	case 19: d.d[0] = ~(s.d[0] | t.d[0]); d.d[1] = ~(s.d[1] | t.d[1]); break;
	case 26: EACHN(2) { d.h[i * 4] = t.h[i * 4]; d.h[i * 4 + 1] = t.h[i * 4 + 2]; d.h[i * 4 + 2] = t.h[i * 4 + 1]; d.h[i * 4 + 3] = t.h[i * 4 + 3]; } break;   /* PEXCH */
	case 27: EACHN(4) { d.h[i] = t.h[0]; d.h[i + 4] = t.h[4]; } break;                                       /* PCPYH */
	case 30: d.w[0] = t.w[0]; d.w[1] = t.w[2]; d.w[2] = t.w[1]; d.w[3] = t.w[3]; break;                       /* PEXCW */
	default: if (talk) say("mmi3 %d", SA);
	}
	put(RD, d);
}
static void mult(u32 op, int k, int sign) {         /* k: 0 the first unit, 2 the second */
	u64 r = sign ? (u64)((s64)S32(RS) * S32(RT)) : (u64)LO(RS) * LO(RT);
	cpu.mlo[k] = (u32)r; cpu.mlo[k + 1] = (s32)r >> 31; cpu.mhi[k] = (u32)(r >> 32); cpu.mhi[k + 1] = (s32)(r >> 32) >> 31; set32(RD, (s32)r);
}
static void div_(u32 op, int k, int sign) {
	s32 q, r, a = S32(RS), b = S32(RT);
	if (sign) { if (!b) { q = a < 0 ? 1 : -1; r = a; } else if (b == -1) { q = (s32)-(u32)a; r = 0; } else { q = a / b; r = a % b; } }
	else if (!b) { q = -1; r = a; } else { q = (s32)((u32)a / (u32)b); r = (s32)((u32)a % (u32)b); }
	cpu.mlo[k] = q; cpu.mlo[k + 1] = q >> 31; cpu.mhi[k] = r; cpu.mhi[k + 1] = r >> 31;
}
static void madd(u32 op, int k, int sign) {
	u64 a = (u64)cpu.mhi[k] << 32 | cpu.mlo[k], r = a + (sign ? (u64)((s64)S32(RS) * S32(RT)) : (u64)LO(RS) * LO(RT));
	cpu.mlo[k] = (u32)r; cpu.mlo[k + 1] = (s32)r >> 31; cpu.mhi[k] = (u32)(r >> 32); cpu.mhi[k + 1] = (s32)(r >> 32) >> 31; set32(RD, (s32)r);
}
static void mmi(u32 op) {
	switch (op & 63) {
	case 0: madd(op, 0, 1); break;
	case 1: madd(op, 0, 0); break;
	case 4: { u32 r = 0; for (int i = 0; i < 2; i++) { u32 v = i ? cpu.hi[RS] : LO(RS), x = (s32)v < 0 ? ~v : v; int n = x ? __builtin_clz(x) - 1 : 31; if (i) { if (RD) cpu.hi[RD] = n; } else r = n; } if (RD) cpu.lo[RD] = r; } break;   /* PLZCW */
	case 8: mmi0(op); break;
	case 9: mmi2(op); break;
	case 16: if (RD) { cpu.lo[RD] = cpu.mhi[2]; cpu.hi[RD] = cpu.mhi[3]; } break;
	case 17: cpu.mhi[2] = LO(RS); cpu.mhi[3] = cpu.hi[RS]; break;
	case 18: if (RD) { cpu.lo[RD] = cpu.mlo[2]; cpu.hi[RD] = cpu.mlo[3]; } break;
	case 19: cpu.mlo[2] = LO(RS); cpu.mlo[3] = cpu.hi[RS]; break;
	case 24: mult(op, 2, 1); break;
	case 25: mult(op, 2, 0); break;
	case 26: div_(op, 2, 1); break;
	case 27: div_(op, 2, 0); break;
	case 32: madd(op, 2, 1); break;
	case 33: madd(op, 2, 0); break;
	case 40: mmi1(op); break;
	case 41: mmi3(op); break;
	case 48: { Q d = { .d = { 0, 0 } }; const u32 *l = cpu.mlo, *h = cpu.mhi;                          /* PMFHL */
		switch (SA) {
		case 0: d.w[0] = l[0]; d.w[1] = h[0]; d.w[2] = l[2]; d.w[3] = h[2]; break;
		case 1: d.w[0] = l[1]; d.w[1] = h[1]; d.w[2] = l[3]; d.w[3] = h[3]; break;
		case 2: for (int i = 0; i < 2; i++) { s64 v = (s64)((u64)h[i * 2] << 32 | l[i * 2]); d.d[i] = (s64)sat32(v); } break;
		case 3: d.h[0] = l[0]; d.h[1] = l[1]; d.h[2] = h[0]; d.h[3] = h[1]; d.h[4] = l[2]; d.h[5] = l[3]; d.h[6] = h[2]; d.h[7] = h[3]; break;
		case 4: for (int i = 0; i < 2; i++) { d.sh[i] = sat16(l[i]); d.sh[i + 2] = sat16(h[i]); d.sh[i + 4] = sat16(l[i + 2]); d.sh[i + 6] = sat16(h[i + 2]); } break;
		} put(RD, d); } break;
	case 49: if (!SA) { Q s = get(RS); cpu.mlo[0] = s.w[0]; cpu.mhi[0] = s.w[1]; cpu.mlo[2] = s.w[2]; cpu.mhi[2] = s.w[3]; } break;
	case 52: { Q t = get(RT); EACHN(8) t.h[i] <<= SA & 15; put(RD, t); } break;
	case 54: { Q t = get(RT); EACHN(8) t.h[i] >>= SA & 15; put(RD, t); } break;
	case 55: { Q t = get(RT); EACHN(8) t.sh[i] >>= SA & 15; put(RD, t); } break;
	case 60: { Q t = get(RT); EACHN(4) t.w[i] <<= SA; put(RD, t); } break;
	case 62: { Q t = get(RT); EACHN(4) t.w[i] >>= SA; put(RD, t); } break;
	case 63: { Q t = get(RT); EACHN(4) t.sw[i] >>= SA; put(RD, t); } break;
	default: if (talk) say("mmi %d", op & 63);
	}
}

/* The ones that films and pictures are made of, without the way through Q: four words each. The recompiler calls these itself */
#define FOUR const u32 s0 = cpu.lo[RS], s1 = cpu.hi[RS], s2 = cpu.up[RS][0], s3 = cpu.up[RS][1], t0 = cpu.lo[RT], t1 = cpu.hi[RT], t2 = cpu.up[RT][0], t3 = cpu.up[RT][1]; const int d = RD; (void)s0; (void)s1; (void)s2; (void)s3; (void)t0; (void)t1; (void)t2; (void)t3
#define OUT4(a, b, c, e) { const u32 o0 = a, o1 = b, o2 = c, o3 = e; cpu.lo[d] = o0; cpu.hi[d] = o1; cpu.up[d][0] = o2; cpu.up[d][1] = o3; }
static inline u32 max_h(u32 a, u32 b) { return (((s32)a > (s32)b ? a : b) & 0xFFFF0000) | (((s16)a > (s16)b ? a : b) & 0xFFFF); }
static inline u32 min_h(u32 a, u32 b) { return (((s32)a < (s32)b ? a : b) & 0xFFFF0000) | (((s16)a < (s16)b ? a : b) & 0xFFFF); }
static inline u32 add_h(u32 a, u32 b) { return ((a & 0x7FFF7FFF) + (b & 0x7FFF7FFF)) ^ ((a ^ b) & 0x80008000); }
static inline u32 even(u32 a, u32 b) { return (a & 255) | (a >> 8 & 0xFF00) | (b & 255) << 16 | (b & 0xFF0000) << 8; }
static inline u32 mix(u32 t, u32 s) { return (t & 255) | (s & 255) << 8 | (t & 0xFF00) << 8 | (s & 0xFF00) << 16; }
static void f_maxh(u32 op) { FOUR; OUT4(max_h(s0, t0), max_h(s1, t1), max_h(s2, t2), max_h(s3, t3)) }
static void f_minh(u32 op) { FOUR; OUT4(min_h(s0, t0), min_h(s1, t1), min_h(s2, t2), min_h(s3, t3)) }
static void f_addh(u32 op) { FOUR; OUT4(add_h(s0, t0), add_h(s1, t1), add_h(s2, t2), add_h(s3, t3)) }
static void f_ppacb(u32 op) { FOUR; OUT4(even(t0, t1), even(t2, t3), even(s0, s1), even(s2, s3)) }
static void f_pextlb(u32 op) { FOUR; OUT4(mix(t0, s0), mix(t0 >> 16, s0 >> 16), mix(t1, s1), mix(t1 >> 16, s1 >> 16)) }
static void f_pextub(u32 op) { FOUR; OUT4(mix(t2, s2), mix(t2 >> 16, s2 >> 16), mix(t3, s3), mix(t3 >> 16, s3 >> 16)) }
static void f_qfsrv(u32 op) {
	FOUR; const u32 w[8] = { t0, t1, t2, t3, s0, s1, s2, s3 }, *p = w + (cpu.sa >> 2 & 3); const int k = (cpu.sa & 3) * 8;
	if (k) OUT4(p[0] >> k | p[1] << (32 - k), p[1] >> k | p[2] << (32 - k), p[2] >> k | p[3] << (32 - k), p[3] >> k | p[4] << (32 - k)) else OUT4(p[0], p[1], p[2], p[3])
}
static void f_srlh(u32 op) { FOUR; const int k = SA & 15; const u32 m = (0xFFFFu >> k) * 0x10001; OUT4(t0 >> k & m, t1 >> k & m, t2 >> k & m, t3 >> k & m) }
static void f_por(u32 op) { FOUR; OUT4(s0 | t0, s1 | t1, s2 | t2, s3 | t3) }
void (*ee_quick(u32 op))(u32) {
	if (op >> 26 != 28 || !RD) return ee_op;
	switch (op & 63) {
	case 8: switch (SA) { case 4: return f_addh; case 7: return f_maxh; case 26: return f_pextlb; case 27: return f_ppacb; } break;
	case 40: switch (SA) { case 7: return f_minh; case 26: return f_pextub; case 27: return f_qfsrv; } break;
	case 41: if (SA == 18) return f_por; break;
	case 54: return f_srlh;
	}
	return ee_op;
}

/* ---- FPU: there are no infinite numbers, and none that are no numbers */
typedef union { u32 u; float f; } Fl;
static inline float F(int r) { Fl x; x.u = cpu.f[r]; if (!(x.u & 0x7F800000)) x.u &= 0x80000000; else if ((x.u & 0x7F800000) == 0x7F800000) x.u = (x.u & 0x80000000) | 0x7F7FFFFF; return x.f; }
static inline u32 fix(float v) { Fl x; x.f = v; if ((x.u & 0x7F800000) == 0x7F800000) x.u = (x.u & 0x80000000) | 0x7F7FFFFF; else if (!(x.u & 0x7F800000)) x.u &= 0x80000000; return x.u; }
static void cop1(u32 op) {
	int fs = RD, ft = RT, fd = SA; Fl x;
	switch (RS) {
	case 0: set32(RT, cpu.f[fs]); return;
	case 2: set32(RT, fs == 31 ? (cpu.fcr31 & ~FC) | cpu.cc << 23 : fs ? 0 : 0x2E00); return;
	case 4: cpu.f[fs] = LO(RT); return;
	case 6: if (fs == 31) { cpu.fcr31 = (LO(RT) & 0x0083C078) | 0x01000001; cpu.cc = LO(RT) >> 23 & 1; } return;
	case 20: if ((op & 63) == 32) { x.f = (float)(s32)cpu.f[fs]; cpu.f[fd] = x.u; } return;
	case 16: break;
	default: if (talk) say("cop1 %d", RS); return;
	}
	switch (op & 63) {
	case 0: cpu.f[fd] = fix(F(fs) + F(ft)); break;
	case 1: cpu.f[fd] = fix(F(fs) - F(ft)); break;
	case 2: cpu.f[fd] = fix(F(fs) * F(ft)); break;
	case 3: { float b = F(ft); if (b == 0) cpu.f[fd] = ((cpu.f[fs] ^ cpu.f[ft]) & 0x80000000) | 0x7F7FFFFF; else cpu.f[fd] = fix(F(fs) / b); } break;
	case 4: x.u = cpu.f[ft] & 0x7FFFFFFF; cpu.f[fd] = x.u & 0x7F800000 ? fix(sqrtf(x.f)) : cpu.f[ft] & 0x80000000; break;
	case 5: cpu.f[fd] = cpu.f[fs] & 0x7FFFFFFF; break;
	case 6: cpu.f[fd] = cpu.f[fs]; break;
	case 7: cpu.f[fd] = cpu.f[fs] ^ 0x80000000; break;
	case 22: { float b = fabsf(F(ft)); cpu.f[fd] = b == 0 ? ((cpu.f[fs] ^ cpu.f[ft]) & 0x80000000) | 0x7F7FFFFF : fix(F(fs) / sqrtf(b)); } break;
	case 24: cpu.acc = fix(F(fs) + F(ft)); break;
	case 25: cpu.acc = fix(F(fs) - F(ft)); break;
	case 26: cpu.acc = fix(F(fs) * F(ft)); break;
	case 28: x.u = cpu.acc; cpu.f[fd] = fix(x.f + F(fs) * F(ft)); break;
	case 29: x.u = cpu.acc; cpu.f[fd] = fix(x.f - F(fs) * F(ft)); break;
	case 30: x.u = cpu.acc; cpu.acc = fix(x.f + F(fs) * F(ft)); break;
	case 31: x.u = cpu.acc; cpu.acc = fix(x.f - F(fs) * F(ft)); break;
	case 36: { float v = F(fs); cpu.f[fd] = v >= 2147483648.f ? 0x7FFFFFFF : v <= -2147483648.f ? 0x80000000 : (u32)(s32)v; } break;
	case 40: cpu.f[fd] = F(fs) > F(ft) ? cpu.f[fs] : cpu.f[ft]; break;
	case 41: cpu.f[fd] = F(fs) < F(ft) ? cpu.f[fs] : cpu.f[ft]; break;
	case 48: cpu.cc = 0; break;
	case 50: cpu.cc = F(fs) == F(ft); break;
	case 52: cpu.cc = F(fs) < F(ft); break;
	case 54: cpu.cc = F(fs) <= F(ft); break;
	default: if (talk) say("cop1.s %d", op & 63);
	}
}
static void cop0(u32 op) {
	switch (RS) {
	case 0: if (RD == C0_COUNT) cpu.cop0[C0_COUNT] = (u32)now(); else if (RD == 25) { set32(RT, 0); return; } set32(RT, cpu.cop0[RD]); break;
	case 4: cpu.cop0[RD] = LO(RT); break;
	case 16: if ((op & 63) == 56) cpu.cop0[C0_STATUS] |= 0x10000; else if ((op & 63) == 57) cpu.cop0[C0_STATUS] &= ~0x10000; break;       /* EI, DI */
	}
}

/* ---- memory */
static u32 load(u32 a, int size) {
	u8 *p = at(a);
	if (likely(p)) return size == 1 ? *p : size == 2 ? *(u16 *)p : *(u32 *)p;
	u32 v = io_read(a & ~3u) >> ((a & 3) * 8); return size == 1 ? v & 255 : size == 2 ? v & 65535 : v;
}
static void store(u32 a, u32 v, int size) {
	u8 *p = at(a);
	if (unlikely(!p)) { io_write(a, v); return; }
	if (size == 1) *p = (u8)v; else if (size == 2) *(u16 *)p = (u16)v; else *(u32 *)p = v;
}
static u64 load64(u32 a) { u8 *p = at(a); return p ? *(u32 *)p | (u64)*(u32 *)(p + 4) << 32 : io_read64(a); }
static void store64(u32 a, u64 v) { u8 *p = at(a); if (p) { *(u32 *)p = (u32)v; *(u32 *)(p + 4) = (u32)(v >> 32); } else io_write64(a, v); }

#ifdef PROFILE
u32 op_count[192];                                  /* how often each comes here: 64 and more are those of SPECIAL, 128 and more the ones with 128 bits */
#endif
void ee_op(u32 op) {
#ifdef PROFILE
	op_count[op >> 26 ? op >> 26 == 28 ? 128 + (op & 63) : op >> 26 : 64 + (op & 63)]++;
#endif
	const int c = op >> 26; u32 a = LO(RS) + IMM;
	switch (c) {
	case 0:
		switch (op & 63) {
		case 0: set32(RD, LO(RT) << SA); break;
		case 2: set32(RD, LO(RT) >> SA); break;
		case 3: set32(RD, S32(RT) >> SA); break;
		case 4: set32(RD, LO(RT) << (LO(RS) & 31)); break;
		case 6: set32(RD, LO(RT) >> (LO(RS) & 31)); break;
		case 7: set32(RD, S32(RT) >> (LO(RS) & 31)); break;
		case 10: if (!R64(RT)) set64(RD, R64(RS)); break;
		case 11: if (R64(RT)) set64(RD, R64(RS)); break;
		case 13: say("break at %08X", cpu.pc); break;
		case 15: break;
		case 16: set64(RD, (u64)cpu.mhi[1] << 32 | cpu.mhi[0]); break;
		case 17: cpu.mhi[0] = LO(RS); cpu.mhi[1] = cpu.hi[RS]; break;
		case 18: set64(RD, (u64)cpu.mlo[1] << 32 | cpu.mlo[0]); break;
		case 19: cpu.mlo[0] = LO(RS); cpu.mlo[1] = cpu.hi[RS]; break;
		case 20: set64(RD, R64(RT) << (LO(RS) & 63)); break;
		case 22: set64(RD, R64(RT) >> (LO(RS) & 63)); break;
		case 23: set64(RD, (s64)R64(RT) >> (LO(RS) & 63)); break;
		case 24: mult(op, 0, 1); break;
		case 25: mult(op, 0, 0); break;
		case 26: div_(op, 0, 1); break;
		case 27: div_(op, 0, 0); break;
		case 32: case 33: set32(RD, LO(RS) + LO(RT)); break;
		case 34: case 35: set32(RD, LO(RS) - LO(RT)); break;
		case 36: set64(RD, R64(RS) & R64(RT)); break;
		case 37: set64(RD, R64(RS) | R64(RT)); break;
		case 38: set64(RD, R64(RS) ^ R64(RT)); break;
		case 39: set64(RD, ~(R64(RS) | R64(RT))); break;
		case 40: set32(RD, cpu.sa); break;
		case 41: cpu.sa = LO(RS) & 15; break;
		case 42: set32(RD, (s64)R64(RS) < (s64)R64(RT)); break;
		case 43: set32(RD, R64(RS) < R64(RT)); break;
		case 44: case 45: set64(RD, R64(RS) + R64(RT)); break;
		case 46: case 47: set64(RD, R64(RS) - R64(RT)); break;
		case 48 ... 54: break;                      /* traps: compilers set them for a division by 0 */
		case 56: set64(RD, R64(RT) << SA); break;
		case 58: set64(RD, R64(RT) >> SA); break;
		case 59: set64(RD, (s64)R64(RT) >> SA); break;
		case 60: set64(RD, R64(RT) << (SA + 32)); break;
		case 62: set64(RD, R64(RT) >> (SA + 32)); break;
		case 63: set64(RD, (s64)R64(RT) >> (SA + 32)); break;
		default: if (talk) say("special %d at %08X", op & 63, cpu.pc);
		}
		break;
	case 1: if (RT == 24) cpu.sa = (LO(RS) ^ IMM) & 15; else if (RT == 25) cpu.sa = ((LO(RS) ^ IMM) & 7) * 2; break;      /* MTSAB, MTSAH */
	case 8: case 9: set32(RT, a); break;
	case 10: set32(RT, (s64)R64(RS) < IMM); break;
	case 11: set32(RT, R64(RS) < (u64)(s64)IMM); break;
	case 12: set64(RT, LO(RS) & (op & 65535)); break;
	case 13: set64(RT, R64(RS) | (op & 65535)); break;
	case 14: set64(RT, R64(RS) ^ (op & 65535)); break;
	case 15: set32(RT, op << 16); break;
	case 16: cop0(op); break;
	case 17: cop1(op); break;
	case 18: cop2_op(op); break;
	case 24: case 25: set64(RT, R64(RS) + (s64)IMM); break;
	case 26: case 27: { u64 m = load64(a & ~7u); int s = (a & 7) * 8; if (c == 26) set64(RT, s == 56 ? m : m << (56 - s) | (R64(RT) & (~0ull >> (s + 8)))); else set64(RT, s ? m >> s | (R64(RT) & (~0ull << (64 - s))) : m); } break;
	case 28: mmi(op); break;
	case 30: { a &= ~15u; const u32 *p = (const u32 *)at(a); if (p) { Q q; memcpy(&q, p, 16); put(RT, q); } else { Q q; q.d[0] = io_read64(a); q.d[1] = io_read64(a + 8); put(RT, q); } } break;
	case 31: { a &= ~15u; Q q = get(RT); u32 *p = (u32 *)at(a); if (p) memcpy(p, &q, 16); else io_write128(a, q.w); } break;
	case 32: set32(RT, (s8)load(a, 1)); break;
	case 33: set32(RT, (s16)load(a, 2)); break;
	case 34: { u32 m = load(a & ~3u, 4); int s = (a & 3) * 8; set32(RT, s == 24 ? m : m << (24 - s) | (LO(RT) & (0xFFFFFFu >> s))); } break;
	case 35: set32(RT, load(a, 4)); break;
	case 36: set32(RT, load(a, 1)); break;
	case 37: set32(RT, load(a, 2)); break;
	case 38: { u32 m = load(a & ~3u, 4); int s = (a & 3) * 8; if (!s) set32(RT, m); else if (RT) cpu.lo[RT] = m >> s | (LO(RT) & (~0u << (32 - s))); } break;
	case 39: set64(RT, load(a, 4)); break;
	case 40: store(a, LO(RT), 1); break;
	case 41: store(a, LO(RT), 2); break;
	case 42: { u32 *p = (u32 *)at(a & ~3u); int s = (a & 3) * 8; if (p) *p = s == 24 ? LO(RT) : (*p & (0xFFFFFF00u << s)) | LO(RT) >> (24 - s); } break;
	case 43: store(a, LO(RT), 4); break;
	case 44: case 45: { u32 b = a & ~7u; int s = (a & 7) * 8; u64 m = load64(b), v = R64(RT); store64(b, c == 44 ? s == 56 ? v : (m & (~0ull << (s + 8))) | v >> (56 - s) : s ? (m & (~0ull >> (64 - s))) | v << s : v); } break;
	case 46: { u32 *p = (u32 *)at(a & ~3u); int s = (a & 3) * 8; if (p) *p = s ? (*p & (~0u >> (32 - s))) | LO(RT) << s : LO(RT); } break;
	case 47: case 51: break;                            /* CACHE, PREF */
	case 49: cpu.f[RT] = load(a, 4); break;
	case 54: { const u32 *p = (const u32 *)at(a & ~15u); if (p && RT) memcpy(vu[0].vf[RT], p, 16); } break;      /* LQC2 */
	case 55: set64(RT, load64(a)); break;
	case 57: store(a, cpu.f[RT], 4); break;
	case 62: { u32 *p = (u32 *)at(a & ~15u); if (p) memcpy(p, vu[0].vf[RT], 16); else io_write128(a & ~15u, (u32 *)vu[0].vf[RT]); } break;
	case 63: store64(a, R64(RT)); break;
	default: if (talk) say("instruction %08X at %08X", op, cpu.pc);
	}
}
int ee_known(u32 op) { int c = op >> 26; return !(c == 19 || c == 29 || c == 48 || c == 50 || c == 52 || c == 53 || c == 56 || c == 58 || c == 59 || c == 60 || c == 61 || (c == 0 && ((op & 63) == 1 || (op & 63) == 5 || (op & 63) == 14))); }

#ifdef TRACE
/* WATCH=address,address...: the registers whenever the program gets there */
static void watch(void) {
	static u32 a[16]; static int n = -1, shown_; if (n < 0) { n = 0; const char *e = getenv("WATCH"); while (e && *e && n < 16) { a[n++] = strtoul(e, NULL, 16); e = strchr(e, ','); if (e) e++; } }
	for (int i = 0; i < n; i++) if (cpu.pc == a[i] && shown_++ < 3000) { fprintf(stderr, "AT %X %u %u: v0 %X a0 %X %X %X %X s0 %X %X %X %X ra %X", cpu.pc, frames, (u32)(now() / 295), cpu.lo[2], cpu.lo[4], cpu.lo[5], cpu.lo[6], cpu.lo[7], cpu.lo[16], cpu.lo[17], cpu.lo[18], cpu.lo[19], cpu.lo[31]); for (int k = 4; k < 7; k++) { const u32 v = cpu.lo[k]; if (v > 0x100000 && v < RAM_SIZE - 64) { const char *t = at(v); int l = 0; while (l < 40 && t[l] >= 32 && t[l] < 127) l++; if (l > 2) fprintf(stderr, " \"%.*s\"", l, t); } } if (getenv("PEEK")) { const char *e = getenv("PEEK"); while (e) { const u32 v = strtoul(e, NULL, 16); fprintf(stderr, " [%X]=%X", v, M32(v)); e = strchr(e, ','); if (e) e++; } } fputc('\n', stderr); }
}
#endif
void ee_run(void) {
	while (cpu.left > 0) {
#ifdef TRACE
		watch(); { static u32 lo_, hi_; static int got; if (!got) { const char *e = getenv("WAY"); got = 1; if (e) { lo_ = strtoul(e, NULL, 16); hi_ = strtoul(strchr(e, ',') + 1, NULL, 16); } } static u32 p_; static int m_; if (cpu.pc >= lo_ && cpu.pc < hi_) { if (cpu.pc != p_ + 4 && m_++ < 400000) fprintf(stderr, "WAY %X v0 %X a0 %X\n", cpu.pc, cpu.lo[2], cpu.lo[4]); p_ = cpu.pc; } }
#endif
		const u32 pc = cpu.pc; const u32 *code = (const u32 *)at(pc); if (unlikely(!code || pc & 3)) fatal("The program jumped to %08X (from %08X)", pc, cpu.lo[ra]);
		const u32 op = *code; int c = op >> 26, take = -1, likely_ = 0; u32 to = pc + 4 + ((u32)IMM << 2);
		cpu.left--; stats.instr++;
		if (c == 0 && (op & 62) == 8) { to = LO(RS); take = 1; if (op & 1) set32(RD, pc + 8); }
		else if (c == 0 && (op & 63) == 12) { cpu.pc = pc + 4; kernel_syscall(); continue; }
		else if (c == 1 && RT < 20 && (RT & 12) == 0) { s32 v = (s32)cpu.hi[RS]; take = (RT & 1) ? v >= 0 : v < 0; likely_ = RT & 2; if (RT & 16) set32(ra, pc + 8); }
		else if (c == 2 || c == 3) { to = ((pc + 4) & 0xF0000000) | (op << 6) >> 4; take = 1; if (c == 3) set32(ra, pc + 8); }
		else if (c == 4 || c == 20) { take = R64(RS) == R64(RT); likely_ = c & 16; }
		else if (c == 5 || c == 21) { take = R64(RS) != R64(RT); likely_ = c & 16; }
		else if (c == 6 || c == 22) { take = (s64)R64(RS) <= 0; likely_ = c & 16; }
		else if (c == 7 || c == 23) { take = (s64)R64(RS) > 0; likely_ = c & 16; }
		else if (c == 17 && RS == 8) { take = cpu.cc == (RT & 1); likely_ = RT & 2; }
		else if (c == 18 && RS == 8) { take = (vu[1].running != 0) == (RT & 1); likely_ = RT & 2; }
		else if (c == 16 && RS == 8) { take = 1 == (RT & 1); likely_ = RT & 2; }                  /* BC0T: a DMA is complete */
		else if (c == 16 && RS == 16 && (op & 63) == 24) { if (cpu.cop0[C0_STATUS] & 4) { cpu.cop0[C0_STATUS] &= ~4u; cpu.pc = cpu.cop0[30]; } else { cpu.cop0[C0_STATUS] &= ~2u; cpu.pc = cpu.cop0[C0_EPC]; } continue; }      /* 4: libraries come to the kernel's rights for a moment that way */
		if (take < 0) { ee_op(op); cpu.pc = pc + 4; continue; }
		if (take || !likely_) { cpu.left--; ee_op(code[1]); }
		cpu.pc = take ? to : pc + 8;
	}
}
