/* Translates the programs of the vector units into code of the SH-4.
 *
 * A program is translated as a whole, from where it starts over all its jumps. When an instruction of a vector unit gets to see the
 * results of earlier ones is counted while translating: registers wait for each other, but Q and the flags are old for some time.
 * Three vectors of the unit have a place in fv4, fv8 and fv12 and wander as they are needed; the rest is in memory. What goes over the
 * end of a block: Q, and the flags as they will be in this cycle and the three after it.
 *
 * r14, r13: registers 0 to 15 and 16 to 31; r12: struct X; r11: the data; r4-r10: integer registers that are used most; r1: an address
 * in the data. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#ifdef __linux__
#include <sys/mman.h>
#endif
#include "ps2.h"
void jit_flush_icache(void *at, u32 n); void vu_enter(const void *code, float *vf, void *x, u8 *data); extern u8 vu_leave[], vu_call[]; extern u32 vu_version[2];
static struct X { u32 clip[12]; float q[2]; u32 hold, cond; float acc[4], tmp[4]; float i; u32 pc, go_on, pad; u32 mac[12]; u32 vi[16]; } x_ __attribute__((aligned(32)));
#define XO(f) ((int)offsetof(struct X, f))
static u16 *o, *code, *code_end;
#define E(x) (*o++ = (u16)(x))
static int t_used; static int pass;
#define PASSES 3                                    /* the last one writes the code that stays */
#define T_() (t_used = 1)
#include "sh4.h"
#ifndef VU_CODE
#define VU_CODE (192 << 10)
#endif
#define PROGRAMS 128
static struct Prog { u8 n, big; u32 pc, lo, hi, sum, version; const void *code; } prog[PROGRAMS]; static int nprog;
struct { u32 programs, bytes, flushes, interpreted; } vujit_stats;
static jmp_buf give_up;
static Vu *v; static int unit; static u32 mask;

/* ---- constants, in pools between the code */
static struct { u16 *at; u32 v; u8 label; } lit[256]; static int nlit; static struct { u32 *at; u32 pc; } fix[512]; static int nfix; static const u16 *where[2048];
static void literal(u32 val, int n, int label) { if (nlit == 256) longjmp(give_up, 1); lit[nlit].at = o; lit[nlit].v = val; lit[nlit++].label = label; E(0xD000 | n << 8); }
static void constant(u32 val, int n) { if ((s32)val >= -128 && (s32)val < 128) MOVI(val, n); else literal(val, n, 0); }
static void pool(void) {
	if ((uintptr_t)o & 2) NOP(); u32 *place[256];
	for (int i = 0; i < nlit; i++) {
		int k = 0; while (k < i && (lit[k].v != lit[i].v || lit[k].label != lit[i].label)) k++;
		if (k < i) place[i] = place[k]; else { place[i] = (u32 *)o; if (lit[i].label) { if (nfix == 512) longjmp(give_up, 1); fix[nfix].at = place[i]; fix[nfix++].pc = lit[i].v; } o[0] = lit[i].v; o[1] = lit[i].v >> 16; o += 2; }
		const u32 d = ((uintptr_t)place[i] - (((uintptr_t)lit[i].at + 4) & ~3u)) >> 2; if (d > 255) longjmp(give_up, 2); *lit[i].at |= d;
	}
	nlit = 0;
}
static void room(void) { if (o + 4096 > code_end) longjmp(give_up, 3); if (nlit && (o - lit[0].at > 200 || nlit > 100)) { u16 *b = o; E(0xA000); NOP(); pool(); *b |= (o - b - 2) & 0xFFF; } }

/* ---- vectors: 0 to 31, the accumulator and one to keep something for a moment */
enum { ACC = 32, TMP = 33 };
static struct { s8 r; u8 valid, dirty, lock; u32 used; } vc[3]; static u32 clock_;
#define FR(k, i) (4 + (k) * 4 + (i))
static int base_of(int r, int *off) { if (r >= 32) { *off = (r - 32) * 16 + XO(acc); return 12; } *off = (r & 15) * 16 - 128; return r < 16 ? 14 : 13; }
static void lanes_move(int r, int k, int lanes, int store) {       /* memory and fv; uses r0, r2 */
	int n = __builtin_popcount(lanes), off, b = base_of(r, &off); if (!lanes) return;
	if (r == 0) { for (int i = 0; i < 4; i++) if (lanes >> i & 1) E((i == 3 ? 0xF09D : 0xF08D) | FR(k, i) << 8); return; }
	int lo = __builtin_ctz(lanes), hi = 31 - __builtin_clz(lanes);
	if (n < 3) { for (int i = lo; i <= hi; i++) if (lanes >> i & 1) { MOVI(off + i * 4, 0); if (store) E(0xF007 | b << 8 | FR(k, i) << 4); else E(0xF006 | FR(k, i) << 8 | b << 4); } return; }
	if (!store) { MOVI(off + lo * 4, 2); ADD(b, 2); for (int i = lo; i <= hi; i++) if (lanes >> i & 1) E(0xF009 | FR(k, i) << 8 | 2 << 4); else ADDI(4, 2); }
	else { const int at = off + hi * 4 + 4; if (at < 128) { MOVI(at, 2); ADD(b, 2); } else { MOV(b, 2); ADDI(at - 4, 2); ADDI(4, 2); } for (int i = hi; i >= lo; i--) if (lanes >> i & 1) E(0xF00B | 2 << 8 | FR(k, i) << 4); else ADDI(-4, 2); }
}
static void vput(int k) { if (vc[k].dirty) { lanes_move(vc[k].r, k, vc[k].dirty, 1); vc[k].dirty = 0; } }
static int vfind(int r) { for (int k = 0; k < 3; k++) if (vc[k].r == r) return k; return -1; }
static int vslot(int r) {                           /* a place for it, whatever is in there now */
	int k = vfind(r); if (k < 0) { for (int i = 0; i < 3; i++) if (!vc[i].lock && (k < 0 || vc[i].r < 0 || (vc[k].r >= 0 && vc[i].used < vc[k].used))) k = i; vput(k); vc[k].r = r; vc[k].valid = vc[k].dirty = 0; }
	vc[k].used = ++clock_; vc[k].lock = 1; return k;
}
static int vneed(int r, int lanes) { int k = vslot(r), m = lanes & ~vc[k].valid; lanes_move(r, k, m, 0); vc[k].valid |= m; return k; }
static void vdone(int k, int lanes) { if (!vc[k].r) { vc[k].r = -1; return; } vc[k].valid |= lanes; vc[k].dirty |= lanes; }
static void unlock(void) { vc[0].lock = vc[1].lock = vc[2].lock = 0; }
static void vflush(int forget) { for (int k = 0; k < 3; k++) { vput(k); if (forget) vc[k].r = -1; } }
static void lane_to(int r, int i, int f) {          /* one number to a register of the FPU; uses r0 */
	if (!r) { E((i == 3 ? 0xF09D : 0xF08D) | f << 8); return; }
	int k = vfind(r), off; if (k >= 0 && vc[k].valid >> i & 1) { FMOV(FR(k, i), f); return; } int b = base_of(r, &off); MOVI(off + i * 4, 0); E(0xF006 | f << 8 | b << 4);
}
static void xl(int off, int n) { if (off < 64) LDL(off, 12, n); else { if (off < 128) MOVI(off, 0); else { MOVI(off >> 2, 0); E(0x4008); } E(0x000E | n << 8 | 12 << 4); } }       /* uses r0 */
static void xs(int m, int off) { if (off < 64) STL(m, off, 12); else { if (off < 128) MOVI(off, 0); else { MOVI(off >> 2, 0); E(0x4008); } E(0x0006 | 12 << 8 | m << 4); } }       /* m: not r0 */
static void xat(int off) { if (off < 128) MOVI(off, 0); else { MOVI(off >> 2, 0); E(0x4008); } }
static void xfs(int f, int off) { xat(off); E(0xF007 | 12 << 8 | f << 4); }
static void xf(int off, int f) { xat(off); E(0xF006 | f << 8 | 12 << 4); }

/* ---- integers. A place holds 16 bits without a sign */
static s8 home[16]; static struct { int vi, at; } ad;        /* r1 = (register * 16) + at, in the data; vi = -1: nothing known */
static int iuse(int r, int tmp) { if (!r) { MOVI(0, tmp); return tmp; } if (home[r] >= 0) return home[r]; xl(XO(vi) + r * 4, tmp); return tmp; }
static int idef(int r, int tmp) { return home[r] >= 0 ? home[r] : tmp; }
static void idone(int r, int h, int moved) {        /* moved: what was added, or 0x10000 */
	if (!r) return; if (home[r] < 0) xs(h, XO(vi) + r * 4); else if (h != home[r]) MOV(h, home[r]);
	if (ad.vi == r) { if (moved == 0x10000) ad.vi = -1; else ad.at -= moved * 16; }
}
static void addr_(int vi, int at, int end) {                  /* r1 = address; at: in bytes, with the first four bits for the lane. Uses r0, r3 */
	if (ad.vi == vi && at - ad.at >= -128 && at - ad.at < 128) { if (at != ad.at) ADDI(at - ad.at, 1); ad.at = at; return; }
	const int q = (at - end) >> 4, l = at - q * 16;     /* end: of what is written backwards; it may be the end of the memory */
	if (!vi) { at = ((q * 16) & mask) + l; if (ad.vi == 0 && at - ad.at >= -128 && at - ad.at < 128) { if (at != ad.at) ADDI(at - ad.at, 1); ad.at = at; return; } constant((u32)(uintptr_t)v->data + at, 1); }
	else {
		int h = iuse(vi, 1); if (q >= -128 && q < 128) { if (h != 1) MOV(h, 1); if (q) ADDI(q, 1); } else { constant(q, 3); if (h != 1) MOV(h, 1); ADD(3, 1); }
		E(0x4108); E(0x4108); constant(mask, 3); AND(3, 1); ADD(11, 1); if (l) ADDI(l, 1);
	}
	ad.vi = vi; ad.at = at;
}
static void addr(int vi, int at) { addr_(vi, at, 0); }

/* ---- time */
typedef struct { u32 cycle; u8 slot; } Flag;
typedef struct { u32 cyc, ready[32][4], iready[16], qt; u8 q; Flag clip[8], mac[8]; u8 nc, nm, free_c, free_m; } Time;       /* q: which of the two is the one to be seen */
static Time t; 
#define BLOCKS 256
static struct Entry { u8 pending, ready[32][4], iready[16]; } entries[BLOCKS]; static u8 entry_of[2048];      /* what may be unfinished when a block begins */ static u8 uses_clip; u8 vujit_mac;
#define FD (op >> 6 & 31)
#define FS (op >> 11 & 31)
#define FT (op >> 16 & 31)
#define IT (op >> 16 & 15)
#define IS (op >> 11 & 15)
#define ID (op >> 6 & 15)
#define FSF (op >> 21 & 3)
#define FTF (op >> 23 & 3)
#define LANES(op) (((op) >> 24 & 1) | ((op) >> 22 & 2) | ((op) >> 20 & 4) | ((op) >> 18 & 8))
static int seen_at(const Flag *f, int n, u32 cyc) { for (int i = 0, k = n; i < 8; i++, k = (k + 7) & 7) if (f[k].cycle <= cyc) return f[k].slot; return f[(n + 1) & 7].slot; }
static u8 mac_wanted[12]; static u16 maker[12]; static u8 wanted[2048 * 2];        /* by instruction: somebody looks at its flags; found out in the first pass */
static void want(int slot) { mac_wanted[slot] = 1; if (slot > 3) wanted[maker[slot]] = 1; }

/* ---- upper instructions */
typedef struct { u8 d, s, t, lanes, rt; s8 bc; u8 how; } Up;       /* d: target, s and t: sources, bc: lane, -1: each its own, 4 Q, 5 I */
enum { U_ADD, U_SUB, U_MADD, U_MSUB, U_MAX, U_MINI, U_MUL, U_NOP, U_ITOF, U_FTOI, U_ABS, U_CLIP, U_OPMULA, U_OPMSUB };
static Up look(u32 op) {
	const int f = op & 63; Up u = { FD, FS, FT, LANES(op), 15, -1, U_NOP }; static const u8 how[7] = { U_ADD, U_SUB, U_MADD, U_MSUB, U_MAX, U_MINI, U_MUL };
	if (f < 0x1C) { u.how = how[f >> 2]; u.bc = f & 3; }
	else if (f < 0x30) {
		static const u8 h[20] = { U_MUL, U_MAX, U_MUL, U_MINI, U_ADD, U_MADD, U_ADD, U_MADD, U_SUB, U_MSUB, U_SUB, U_MSUB, U_ADD, U_MADD, U_MUL, U_MAX, U_SUB, U_MSUB, U_OPMSUB, U_MINI };
		static const s8 b[20] = { 4, 5, 5, 5, 4, 4, 5, 5, 4, 4, 5, 5, -1, -1, -1, -1, -1, -1, -1, -1 }; u.how = h[f - 0x1C]; u.bc = b[f - 0x1C];
	} else if (f >= 0x3C) {
		const int k = (op & 3) | (op >> 4 & 0x7C); u.d = ACC;
		if (k < 16) { u.how = how[k >> 2]; u.bc = k & 3; } else if (k < 0x14) { u.how = U_ITOF; u.d = FT; u.bc = k & 3; } else if (k < 0x18) { u.how = U_FTOI; u.d = FT; u.bc = k & 3; } else if (k < 0x1C) { u.how = U_MUL; u.bc = k & 3; }
		else switch (k) {
			case 0x1C: u.how = U_MUL; u.bc = 4; break; case 0x1D: u.how = U_ABS; u.d = FT; break; case 0x1E: u.how = U_MUL; u.bc = 5; break; case 0x1F: u.how = U_CLIP; u.lanes = 7; u.d = 0; break;
			case 0x20: u.how = U_ADD; u.bc = 4; break; case 0x21: u.how = U_MADD; u.bc = 4; break; case 0x22: u.how = U_ADD; u.bc = 5; break; case 0x23: u.how = U_MADD; u.bc = 5; break;
			case 0x24: u.how = U_SUB; u.bc = 4; break; case 0x25: u.how = U_MSUB; u.bc = 4; break; case 0x26: u.how = U_SUB; u.bc = 5; break; case 0x27: u.how = U_MSUB; u.bc = 5; break;
			case 0x28: u.how = U_ADD; break; case 0x29: u.how = U_MADD; break; case 0x2A: u.how = U_MUL; break; case 0x2C: u.how = U_SUB; break; case 0x2D: u.how = U_MSUB; break; case 0x2E: u.how = U_OPMULA; break;
			default: u.how = U_NOP;
		}
	}
	if (u.how == U_OPMULA || u.how == U_OPMSUB) u.lanes = 7; return u;
}
static int reads_s(const Up *u) { return u->how == U_NOP ? -1 : u->s; }
static int reads_t(const Up *u) { return u->how == U_NOP || u->how == U_ITOF || u->how == U_FTOI || u->how == U_ABS || u->bc > 3 ? -1 : u->t; }
static void flags_of(int k, int lanes, int slot) {  /* signs and zeros of the numbers in this place */
	MOVI(0, 2); MOVI(0, 3); for (int i = 0; i < 4; i++) { if (lanes >> i & 1) { FLDS(FR(k, i)); STS_FPUL(0); SHLL(0); E(0x4224); TST(0, 0); E(0x4324); } else { SHLL(2); SHLL(3); } }
	E(0x4208); E(0x4208); OR(3, 2); xs(2, XO(mac) + slot * 4);
}
static void upper(const Up *u, int index) {
	const int lanes = u->lanes; const int how = u->how; if (how == U_NOP || (!lanes && (how == U_ABS || how == U_MAX || how == U_MINI || how == U_ITOF || how == U_FTOI))) return; int bc = u->bc;
#define EACH for (int i = 0; i < 4; i++) if (lanes >> i & 1)
	if (how == U_CLIP) {
		const int from = t.clip[t.nc].slot, to = 4 + t.free_c; t.free_c = (t.free_c + 1) & 7; t.nc = (t.nc + 1) & 7; t.clip[t.nc] = (Flag){ t.cyc + 4, to };
		lane_to(u->t, 3, 0); FABS_(0); FMOV(0, 1); FNEG(1); int k = vneed(u->s, 7); xl(XO(clip) + from * 4, 2);
		for (int i = 2; i >= 0; i--) { FCMPGT(FR(k, i), 1); E(0x4224); FCMPGT(0, FR(k, i)); E(0x4224); } xs(2, XO(clip) + to * 4); return;
	}
	if (how == U_ITOF || how == U_FTOI) {
		static const u8 bits[4] = { 0, 4, 12, 15 }; const int b = bits[bc & 3]; if (!u->d) return; if (b) { literal(how == U_ITOF ? (127 - b) << 23 : (127 + b) << 23, 0, 0); LDS_FPUL(0); FSTS(0); }
		int s = vneed(u->s, lanes), d = vslot(u->d); EACH { if (how == U_ITOF) { FLDS(FR(s, i)); FLOAT(FR(d, i)); if (b) FMUL(0, FR(d, i)); } else { FMOV(FR(s, i), 1); if (b) FMUL(0, 1); FTRC(1); FSTS(FR(d, i)); } } vdone(d, lanes); return;
	}
	if (how == U_ABS) { if (!u->d) return; int s = vneed(u->s, lanes), d = vslot(u->d); EACH { if (s != d) FMOV(FR(s, i), FR(d, i)); FABS_(FR(d, i)); } vdone(d, lanes); return; }
	int d = 0;
	if (how == U_OPMULA) { int s = vneed(u->s, 7), b = vneed(u->t, 7); d = vslot(ACC); EACH { FMOV(FR(s, (i + 1) % 3), FR(d, i)); FMUL(FR(b, (i + 2) % 3), FR(d, i)); } }
	else if (how == U_OPMSUB) {
		int s = vneed(u->s, 7), a = vneed(ACC, 7); EACH { lane_to(u->t, (i + 2) % 3, 0); FNEG(0); FMOV(FR(a, i), 1 + i); FMAC(FR(s, (i + 1) % 3), 1 + i); } d = vslot(u->d); EACH FMOV(1 + i, FR(d, i));
	} else {
		if (!lanes) goto made; if (bc == 4) xf(XO(q) + t.q * 4, 0); else if (bc == 5) xf(XO(i), 0); else if (bc >= 0) lane_to(u->t, bc, 0);
		if (bc >= 0 && how == U_MSUB) FNEG(0);
		int s = vneed(u->s, lanes), a = how == U_MADD || how == U_MSUB ? vneed(ACC, lanes) : -1, b = -1; if (bc < 0 && a < 0) b = vneed(u->t, lanes); d = vslot(u->d);
		EACH {
			const int x = FR(s, i), z = FR(d, i), y = b >= 0 ? FR(b, i) : 0;
			switch (how) {
			case U_ADD: if (d == b) FADD(x, z); else { if (d != s) FMOV(x, z); FADD(y, z); } break;
			case U_MUL: if (d == b) FMUL(x, z); else { if (d != s) FMOV(x, z); FMUL(y, z); } break;
			case U_SUB: if (d == b && d != s) { FMOV(x, 1); FSUB(y, 1); FMOV(1, z); } else { if (d != s) FMOV(x, z); FSUB(y, z); } break;
			case U_MADD: case U_MSUB: if (bc < 0) { lane_to(u->t, i, 0); if (how == U_MSUB) FNEG(0); } if (d == a) FMAC(x, z); else if (d == s) { FMOV(FR(a, i), 1); FMAC(x, 1); FMOV(1, z); } else { FMOV(FR(a, i), z); FMAC(x, z); } break;
			case U_MAX: case U_MINI: FMOV(x, 1); if (how == U_MAX) FCMPGT(1, y); else FCMPGT(y, 1); E(0x8B00); FMOV(y, 1); FMOV(1, z); break;
			}
		}
	}
made:
	if (how != U_MAX && how != U_MINI) {
		const int to = 4 + t.free_m; t.free_m = (t.free_m + 1) & 7; t.nm = (t.nm + 1) & 7; t.mac[t.nm] = (Flag){ t.cyc + 4, to }; maker[to] = index;
		if (pass == PASSES - 1 && wanted[index]) flags_of(d, lanes, to); else if (pass < PASSES - 1) T_();
	}
	if (lanes) vdone(d, lanes);
}

/* ---- lower instructions */
static void ints(int store, int all) { for (int r = 1; r < 16; r++) if (home[r] >= 0 && (all || home[r] < 8)) { if (store) xs(home[r], XO(vi) + r * 4); else xl(XO(vi) + r * 4, home[r]); } }
static void call(void *f) { constant((u32)(uintptr_t)f, 2); constant((u32)(uintptr_t)vu_call, 0); E(0x400B); NOP(); ad.vi = -1; T_(); }
static void kick(u32 at) { gif_kick(at); }
static void lower_in_c(u32 op) { memcpy(v->vi, x_.vi, sizeof x_.vi); vu_lower(v, op); memcpy(x_.vi, v->vi, sizeof x_.vi); }
static int lower_reads(u32 op, int r) {             /* a vector */
	const int l7 = op >> 25, k = l7 == 0x40 && (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1; if (l7 == 1) return (int)FS == r; if (k < 0) return 0;
	switch (k) { case 0x30: case 0x31: case 0x35: case 0x37: case 0x3C: case 0x42: case 0x43: return (int)FS == r; case 0x38: case 0x3A: return (int)FS == r || (int)FT == r; case 0x39: return (int)FT == r; } return k >= 0x70 && k != 0x7B && (int)FS == r;
}
static int lower_writes(u32 op) { const int l7 = op >> 25, k = l7 == 0x40 && (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1; if (l7 == 0) return FT; switch (k) { case 0x30: case 0x31: case 0x34: case 0x36: case 0x3D: case 0x40: case 0x41: case 0x64: return FT; } return 0; }
static int writes_int(u32 op) {
	const int l7 = op >> 25, k = (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1;
	switch (l7) { case 4: case 8: case 9: case 0x14: case 0x16: case 0x17: case 0x18: case 0x1A: case 0x1B: case 0x1C: case 0x21: case 0x25: return IT; case 0x10: case 0x12: case 0x13: return 1; }
	if (l7 != 0x40) return 0; if (k < 0) return (op & 63) == 0x32 ? IT : ID; switch (k) { case 0x34: case 0x36: return IS; case 0x35: case 0x37: case 0x3C: case 0x3E: case 0x68: case 0x69: return IT; } return 0;
}
static int branch_kind(u32 op) { const int l7 = op >> 25; return l7 == 0x20 || l7 == 0x21 ? 1 : l7 == 0x24 || l7 == 0x25 ? 2 : l7 == 0x28 || l7 == 0x29 || (l7 >= 0x2C && l7 <= 0x2F) ? 3 : 0; }
static int hold_for;                                /* the next instruction is a jump that still sees the old value of this register */
static void load_lanes(int k, int vi, int at, int lanes) { int lo = __builtin_ctz(lanes), hi = 31 - __builtin_clz(lanes); addr(vi, at + lo * 4); for (int i = lo; i <= hi; i++) if (lanes >> i & 1) { E(0xF009 | FR(k, i) << 8 | 1 << 4); ad.at += 4; } else { ADDI(4, 1); ad.at += 4; } }
static void store_lanes(int k, int vi, int at, int lanes) { int lo = __builtin_ctz(lanes), hi = 31 - __builtin_clz(lanes); addr_(vi, at + hi * 4 + 4, 1); for (int i = hi; i >= lo; i--) { if (lanes >> i & 1) E(0xF00B | 1 << 8 | FR(k, i) << 4); else ADDI(-4, 1); ad.at -= 4; } }
static void divide(u32 op, int k) {                 /* to the Q that nobody sees yet */
	const int to = XO(q) + (t.q ^ 1) * 4; if (k != 0x38) { lane_to(FT, FTF, 0); FABS_(0); FSQRT(0); } else lane_to(FT, FTF, 0);
	if (k != 0x39) {
		lane_to(FS, FSF, 1); FLDI0(2); FCMPEQ(2, 0); u16 *b = o; E(0x8900); FDIV(0, 1); u16 *e = o; E(0xA000); NOP(); *b |= (o - b - 2) & 255;
		FLDS(1); STS_FPUL(2); FLDS(0); STS_FPUL(3); XOR(3, 2); SHLL(2); constant(0xFEFFFFFE, 2); E(0x4225); LDS_FPUL(2); FSTS(1); *e |= (o - e - 2) & 0xFFF; FMOV(1, 0);
	}
	MOVI(to, 2); ADD(12, 2); E(0xF00A | 2 << 8 | 0 << 4);
}
static void flag_get(int mac, int slot, int n) { xl((mac ? XO(mac) : XO(clip)) + slot * 4, n); }
static void lower(u32 op, int index) {
	const int l7 = op >> 25, lanes = LANES(op), fs = FS, ft = FT, it = IT, is = IS, k = l7 == 0x40 && (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1; const s32 off = (s32)(op << 21) >> 21; const u32 im15 = (op & 0x7FF) | (op >> 10 & 0x7800), im12 = (op & 0x7FF) | (op >> 10 & 0x800), im24 = op & 0xFFFFFF;
	const int wi = writes_int(op); if (wi && wi == hold_for) { int h = iuse(wi, 2); xs(h, XO(hold)); }
	const int cs = seen_at(t.clip, t.nc, t.cyc), ms = seen_at(t.mac, t.nm, t.cyc);
	switch (l7) {
	case 0: if (ft && lanes) { int d = vslot(ft); load_lanes(d, is, off * 16, lanes); vdone(d, lanes); } return;
	case 1: if (lanes) { int s = vneed(fs, lanes); store_lanes(s, it, off * 16, lanes); } return;
	case 4: if (it && lanes) { addr(is, off * 16 + __builtin_ctz(lanes) * 4); int d = idef(it, 2); E(0x6002 | d << 8 | 1 << 4); EXTUW(d, d); idone(it, d, 0x10000); } return;
	case 5: if (lanes) { addr(is, off * 16 + __builtin_ctz(lanes) * 4); int h = iuse(it, 2); for (int i = __builtin_ctz(lanes); i < 4; i++) { if (lanes >> i & 1) E(0x2002 | 1 << 8 | h << 4); if (lanes >> (i + 1)) { ADDI(4, 1); ad.at += 4; } else break; } } return;
	case 8: case 9: { if (!it) return; int h = iuse(is, 2), d = idef(it, 2); const s32 a = l7 == 8 ? (s32)im15 : -(s32)im15; if (h != d) MOV(h, d); if (a) { if (a >= -128 && a < 128) ADDI(a, d); else { constant(a, 3); ADD(3, d); } EXTUW(d, d); } idone(it, d, is == it ? a : 0x10000); } return;
	case 0x10: flag_get(0, cs, 2); constant(0xFFFFFF, 3); AND(3, 2); constant(im24, 3); CMPEQ(3, 2); MOVT(2); idone(1, 2, 0x10000); return;
	case 0x11: { const int to = 4 + t.free_c; t.free_c = (t.free_c + 1) & 7; t.nc = (t.nc + 1) & 7; t.clip[t.nc] = (Flag){ t.cyc + 4, to }; constant(im24, 2); xs(2, XO(clip) + to * 4); } return;
	case 0x12: flag_get(0, cs, 2); constant(im24, 3); TST(3, 2); MOVT(2); MOVI(1, 3); XOR(3, 2); idone(1, 2, 0x10000); return;
	case 0x13: flag_get(0, cs, 2); constant(im24 | 0xFF000000, 3); OR(3, 2); NOT(2, 2); TST(2, 2); MOVT(2); idone(1, 2, 0x10000); return;
	case 0x14: case 0x16: case 0x17:                /* the status; without the bits that stay */
		want(ms); flag_get(1, ms, 2); MOVI(15, 3); TST(3, 2); MOVT(3); SHLR(2); SHLR(2); SHLR(2); SHLR(2); TST(2, 2); MOVT(2); ADD(2, 2); ADD(3, 2); MOVI(3, 3); XOR(3, 2);
		if (l7 == 0x14) { constant(im12, 3); CMPEQ(3, 2); MOVT(2); } else if (l7 == 0x16) { constant(im12, 3); AND(3, 2); } else { constant(im12, 3); OR(3, 2); } idone(it, 2, 0x10000); return;
	case 0x18: case 0x1A: case 0x1B: { want(ms); int h = iuse(is, 3); flag_get(1, ms, 2); if (l7 == 0x18) { CMPEQ(h, 2); MOVT(2); } else if (l7 == 0x1A) AND(h, 2); else OR(h, 2); idone(it, 2, 0x10000); } return;
	case 0x1C: flag_get(0, cs, 2); constant(0xFFF, 3); AND(3, 2); idone(it, 2, 0x10000); return;
	}
	if (l7 != 0x40) return; const int f = op & 63;
	if (k < 0) {
		if (f == 0x32) { s32 a = (s32)(op << 21) >> 27; if (!it) return; int h = iuse(is, 2), d = idef(it, 2); if (h != d) MOV(h, d); if (a) { ADDI(a, d); EXTUW(d, d); } idone(it, d, is == it ? a : 0x10000); return; }
		const int id = ID; if (!id || f < 0x30 || f == 0x33 || f > 0x35) return; int a = iuse(is, 2), b = iuse(it, 3); if (a != 2) MOV(a, 2); if (f == 0x30) ADD(b, 2); else if (f == 0x31) SUB(b, 2); else if (f == 0x34) AND(b, 2); else OR(b, 2); if (f < 0x32) EXTUW(2, 2); idone(id, 2, 0x10000); return;
	}
	switch (k) {
	case 0x30: if (ft && lanes) { int s = vneed(fs, lanes), d = vslot(ft); if (s != d) { EACH FMOV(FR(s, i), FR(d, i)); } vdone(d, lanes); } return;
	case 0x31: if (ft && lanes) { EACH lane_to(fs, (i + 1) & 3, i); int d = vslot(ft); EACH FMOV(i, FR(d, i)); vdone(d, lanes); } return;
	case 0x34: if (ft && lanes) { int d = vslot(ft); load_lanes(d, is, 0, lanes); vdone(d, lanes); } if (is) { int d = iuse(is, 2); ADDI(1, d); EXTUW(d, d); idone(is, d, 1); } return;
	case 0x35: if (lanes) { int s = vneed(fs, lanes); store_lanes(s, it, 0, lanes); } if (it) { int d = iuse(it, 2); ADDI(1, d); EXTUW(d, d); idone(it, d, 1); } return;
	case 0x36: if (is) { int d = iuse(is, 2); ADDI(-1, d); EXTUW(d, d); idone(is, d, -1); } if (ft && lanes) { int d = vslot(ft); load_lanes(d, is, 0, lanes); vdone(d, lanes); } return;
	case 0x37: if (it) { int d = iuse(it, 2); ADDI(-1, d); EXTUW(d, d); idone(it, d, -1); } if (lanes) { int s = vneed(fs, lanes); store_lanes(s, it, 0, lanes); } return;
	case 0x38: case 0x39: case 0x3A: divide(op, k); return;
	case 0x3B: case 0x7B: return;                   /* waiting was counted */
	case 0x3C: if (it) { lane_to(fs, FSF, 0); FLDS(0); STS_FPUL(2); EXTUW(2, 2); idone(it, 2, 0x10000); } return;
	case 0x3D: if (ft && lanes) { int h = iuse(is, 2); EXTSW(h, 2); LDS_FPUL(2); int d = vslot(ft); EACH FSTS(FR(d, i)); vdone(d, lanes); } return;
	case 0x3E: if (it && lanes) { addr(is, __builtin_ctz(lanes) * 4); E(0x6002 | 2 << 8 | 1 << 4); EXTUW(2, 2); idone(it, 2, 0x10000); } return;
	case 0x3F: if (lanes) { addr(is, 0); int h = iuse(it, 2); for (int i = 0; i < 4; i++) { if (lanes >> i & 1) E(0x2002 | 1 << 8 | h << 4); if (lanes >> (i + 1)) { ADDI(4, 1); ad.at += 4; } else break; } } return;
	case 0x68: case 0x69: if (it) { constant((u32)(uintptr_t)(k == 0x68 ? &v->top : &v->itop), 2); E(0x6222); EXTUW(2, 2); idone(it, 2, 0x10000); } return;
	case 0x6C: if (!unit) return; vput(0); vput(1); vc[0].r = vc[1].r = -1; { int h = iuse(is, 2); ints(1, 0); if (h != 4) MOV(h, 4); } call(kick); ints(0, 0); return;
	}
	vflush(1); ints(1, 1); constant(op, 4); call(lower_in_c); ints(0, 1);
}

/* ---- what an instruction waits for; as in vu.c */
static void wait(u32 up, u32 lo) {
	u32 w = t.cyc; const Up u = look(up); const int li = up >> 31; int s = reads_s(&u), b = reads_t(&u); const int lanes = u.lanes;
	if (s >= 0) EACH if (t.ready[s][i] > w) w = t.ready[s][i];
	if (b >= 0) { if (u.how == U_CLIP) { if (t.ready[b][3] > w) w = t.ready[b][3]; } else if (u.bc >= 0) { if (t.ready[b][u.bc] > w) w = t.ready[b][u.bc]; } else EACH if (t.ready[b][i] > w) w = t.ready[b][i]; }
	if (!li) {
		const u32 op = lo; const int l7 = op >> 25, k = l7 == 0x40 && (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1, lanes = LANES(op); const u32 *a = t.ready[FS], *b2 = t.ready[FT];
		if (l7 == 1 || k == 0x30 || k == 0x35 || k == 0x37) { EACH if (a[i] > w) w = a[i]; } else if (k == 0x31 || k >= 0x70) { for (int i = 0; i < 4; i++) if (a[i] > w) w = a[i]; }
		else if (k == 0x38 || k == 0x3A) { if (a[FSF] > w) w = a[FSF]; if (b2[FTF] > w) w = b2[FTF]; } else if (k == 0x39) { if (b2[FTF] > w) w = b2[FTF]; } else if (k == 0x3C || k == 0x42 || k == 0x43) { if (a[FSF] > w) w = a[FSF]; }
		if (l7 < 0x10 || l7 == 0x40 || l7 >= 0x24) { if (t.iready[IS] > w) w = t.iready[IS]; if ((l7 == 1 || l7 == 5 || l7 == 0x28 || l7 == 0x29 || (l7 == 0x40 && (op & 63) < 0x3C) || k == 0x35 || k == 0x37 || k == 0x3F) && t.iready[IT] > w) w = t.iready[IT]; }
		if (k >= 0x38 && k <= 0x3B && t.qt > w) w = t.qt;
	}
	t.cyc = w; if (t.qt && t.qt <= w) { t.q ^= 1; t.qt = 0; }
}
static void counted(u32 up, u32 lo) {               /* when the results are there */
	const Up u = look(up);
	if (!(up >> 31)) {
		const u32 op = lo; const int l7 = op >> 25, k = l7 == 0x40 && (op & 63) >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1, wi = writes_int(op), lanes = LANES(op), d = lower_writes(op);
		if (wi) t.iready[wi] = t.cyc + (l7 == 4 || k == 0x3E ? 4 : 1); if (d) EACH t.ready[d][i] = t.cyc + 4; if (k >= 0x38 && k <= 0x3A) t.qt = t.cyc + (k == 0x3A ? 13 : 7);
	}
	if (u.how != U_NOP && u.d && u.d < 32) { const int lanes = u.lanes; EACH t.ready[u.d][i] = t.cyc + 4; }
	t.cyc++;
}

/* ---- blocks */
static u8 head[2048];                               /* a block begins here */
static void time_zero(void) { memset(&t, 0, sizeof t); t.cyc = 16; for (int i = 0; i < 8; i++) { t.clip[i] = t.mac[i] = (Flag){ i > 3 ? 0 : 16 + i, i > 3 ? 0 : i }; } t.nc = t.nm = 3; }
static void edge(u32 pc) {                          /* Q on the way to this block */
	struct Entry *e = &entries[entry_of[pc >> 3]]; const u32 left = t.qt > t.cyc ? t.qt - t.cyc : t.qt ? 1 : 0;
	if (pass < PASSES - 1) {
		if (left > e->pending) e->pending = left;
		for (int i = 0; i < 128; i++) { const u32 x = t.ready[i >> 2][i & 3]; if (x > t.cyc && x - t.cyc > e->ready[i >> 2][i & 3]) e->ready[i >> 2][i & 3] = x - t.cyc; } for (int i = 0; i < 16; i++) if (t.iready[i] > t.cyc && t.iready[i] - t.cyc > e->iready[i]) e->iready[i] = t.iready[i] - t.cyc;
	}
	if (left && !e->pending) { xl(XO(q) + 4, 2); xs(2, XO(q)); } else if (!left && e->pending) { xl(XO(q), 2); xs(2, XO(q) + 4); }
}
static void tidy(int last) {                        /* the end of a block: Q is the first one, flags in order; does not change T. last: also if the program does not look at them */
	vflush(1);
	if (t.q) { if (t.qt) { xl(XO(q), 2); xl(XO(q) + 4, 3); xs(3, XO(q)); xs(2, XO(q) + 4); } else { xl(XO(q) + 4, 2); xs(2, XO(q)); } t.q = 0; }
	for (int m = 0; m < 2; m++) if (last || (m ? vujit_mac : uses_clip || t.clip[t.nc].slot > 3)) {
		const int b = m ? XO(mac) : XO(clip); int s[4], at_[4]; for (int i = last ? 3 : 0; i < 4; i++) { s[i] = m ? seen_at(t.mac, t.nm, t.cyc + i) : seen_at(t.clip, t.nc, t.cyc + i); if (last) s[i] = m ? t.mac[t.nm].slot : t.clip[t.nc].slot; if (m) want(s[i]); }
		/* through the FPU, which has four registers free and leaves the bits alone */
		for (int i = last ? 3 : 0; i < 4; i++) { at_[i] = -1; if (s[i] == i) continue; for (int k = last ? 3 : 0; k < i; k++) if (at_[k] >= 0 && s[k] == s[i]) at_[i] = at_[k]; if (at_[i] < 0) { at_[i] = i; xf(b + s[i] * 4, i); } }
		for (int i = last ? 3 : 0; i < 4; i++) if (at_[i] >= 0) xfs(at_[i], b + i * 4);
	}
}
static void jump_to(u32 pc) { literal(pc, 0, 1); E(0x402B); NOP(); }
static void leave(int go_on) {                      /* go_on: r2 has the address where it continues */
	if (go_on) { if (t.qt) { xl(XO(q) + 4, 3); xs(3, XO(q)); } xs(2, XO(pc)); MOVI(1, 2); xs(2, XO(go_on)); } ints(1, 1); constant((u32)(uintptr_t)vu_leave, 0); E(0x402B); NOP();
}
#define CODE(pc) ((const u32 *)(v->code + (pc)))
static void pair(u32 pc) {
	room(); unlock(); const u32 lo = CODE(pc)[0], up = CODE(pc)[1]; const int li = up >> 31, index = pc >> 3; Up u = look(up); wait(up, lo);
	const int nolow = li || lo == 0x8000033C || !lo, lw = nolow ? 0 : lower_writes(lo), br = nolow ? 0 : branch_kind(lo);
	if (nolow || br) { upper(&u, index); if (li) { constant(lo, 2); xs(2, XO(i)); } }
	else {
		const int ud = u.how == U_NOP || u.d > 31 ? 0 : u.d, clash = lw && (reads_s(&u) == lw || reads_t(&u) == lw), swap = (ud && (lower_reads(lo, ud) || lw == ud));
		if (!swap) { upper(&u, index); unlock(); lower(lo, index); }
		else if (!clash) { lower(lo, index); unlock(); upper(&u, index); }
		else {
			int s = vneed(lw, 15), d = vslot(TMP); for (int i = 0; i < 4; i++) FMOV(FR(s, i), FR(d, i)); vdone(d, 15); unlock(); lower(lo, index); unlock();
			if (u.s == lw) u.s = TMP; if (reads_t(&u) == lw) u.t = TMP; upper(&u, index); d = vfind(TMP); if (d >= 0) { vc[d].r = -1; vc[d].dirty = 0; }
		}
	}
	counted(up, lo);
}
static int block(u32 pc) {                          /* 1: it goes on with the next one */
	u32 end = pc; int kind = 0; u32 br = 0; ad.vi = -1; for (int k = 0; k < 3; k++) vc[k].r = -1, vc[k].dirty = vc[k].valid = vc[k].lock = 0;
	time_zero(); { const struct Entry *e = &entries[entry_of[pc >> 3]]; if (e->pending) t.qt = t.cyc + e->pending; for (int i = 0; i < 128; i++) t.ready[i >> 2][i & 3] = t.cyc + e->ready[i >> 2][i & 3]; for (int i = 0; i < 16; i++) t.iready[i] = t.cyc + e->iready[i]; }
	static u8 keep_cond[2048];
	for (u32 p = pc;; p = (p + 8) & mask) {
		if (p != pc && head[p >> 3]) { tidy(0); edge(p); return 1; }
		const u32 lo = CODE(p)[0], up = CODE(p)[1]; kind = up >> 31 ? 0 : branch_kind(lo); const u32 n = (p + 8) & mask, nlo = CODE(n)[0];
		hold_for = -1; if (!(CODE(n)[1] >> 31) && branch_kind(nlo) == 3 && !kind) { const u32 op = nlo; hold_for = -2; const int w = up >> 31 ? 0 : writes_int(lo); if (w && (w == (int)IS || (w == (int)IT && (op >> 25 == 0x28 || op >> 25 == 0x29)))) hold_for = w; }
		if (up >> 30 & 1) { pair(p); pair(n); if (t.qt) { t.q ^= 1; t.qt = 0; } tidy(1); end = (n + 8) & mask; constant(end, 2); xs(2, XO(pc)); leave(0); return 0; }
		if (!kind) { pair(p); continue; }
		/* a jump: what it depends on is known now, then comes one more instruction */
		br = lo; const u32 op = br; const int l7 = op >> 25; const s32 off = (s32)(op << 21) >> 21; const u32 to = (p + 8 + off * 8) & mask; const int before = p == pc ? 0 : 1;
		if (CODE(n)[1] >> 30 & 1 || (!(CODE(n)[1] >> 31) && branch_kind(nlo))) longjmp(give_up, 4);
		pair(p); int want_t = 1, h1 = -1, h2 = -1; u32 prev = (p - 8) & mask; int pw = before && !(CODE(prev)[1] >> 31) ? writes_int(CODE(prev)[0]) : 0;
#define OLD(r, tmp) (pw && pw == (int)(r) ? (xl(XO(hold), tmp), tmp) : iuse(r, tmp))
		if (kind == 2) { h1 = iuse(IS, 2); if (h1 != 2) MOV(h1, 2); E(0x4208); SHLL(2); xs(2, XO(cond)); }
		if (kind == 3) {
			h1 = OLD(IS, 2);
			if (l7 == 0x28 || l7 == 0x29) { if (!IT && h1 >= 0) TST(h1, h1); else { h2 = OLD(IT, 3); CMPEQ(h2, h1); } want_t = l7 == 0x28; }
			else { EXTSW(h1, 2); if (l7 == 0x2C || l7 == 0x2F) { CMPPZ(2); want_t = l7 == 0x2F; } else { CMPPL(2); want_t = l7 == 0x2D; } }
			if (pass < PASSES - 1 || keep_cond[p >> 3]) { MOVT(2); xs(2, XO(cond)); }
		}
		if (l7 == 0x21 || l7 == 0x25) { if (IT) { constant(((p + 16) & mask) >> 3, 2); idone(IT, 2, 0x10000); } }
		t_used = 0; hold_for = -1; pair(n); tidy(0); if (pass < PASSES - 1) keep_cond[p >> 3] = t_used;
		if (kind == 2) { xl(XO(cond), 2); leave(1); return 0; }
		if (kind == 1) { edge(to); jump_to(to); return 0; }
		if (keep_cond[p >> 3]) { xl(XO(cond), 2); TST(2, 2); want_t = !want_t; }
		u16 *b = o; E(want_t ? 0x8B00 : 0x8900); edge(to); jump_to(to); *b |= (o - b - 2) & 255; end = (n + 8) & mask; edge(end); if (head[n >> 3]) { jump_to(end); return 0; } return 1;
	}
}
static void find_blocks(u32 pc, u32 *lo, u32 *hi) {
	static u16 todo[2048]; static u8 been[2048]; int n = 0; int count[16] = { 0 }; memset(head, 0, sizeof head); memset(been, 0, sizeof been); todo[n++] = pc >> 3; head[pc >> 3] = 1; *lo = *hi = pc; uses_clip = vujit_mac = 0;
	while (n) {
		u32 p = todo[--n] * 8; int stop = 0;
		for (;;) {
			if (been[p >> 3]) { head[p >> 3] = 1; break; } been[p >> 3] = 1; if (p < *lo) *lo = p; if (p > *hi) *hi = p;
			const u32 op = CODE(p)[0], up = CODE(p)[1]; if (!(up >> 31)) {
				const int l7 = op >> 25, k = branch_kind(op); if (l7 == 0x10 || l7 == 0x12 || l7 == 0x13 || l7 == 0x1C) uses_clip = 1; if (l7 >= 0x14 && l7 <= 0x1B) vujit_mac = 1;
				if ((l7 == 0x14 || l7 == 0x16 || l7 == 0x17) && (((op & 0x7FF) | (op >> 10 & 0x800)) & 0xFFC)) longjmp(give_up, 5); if (l7 == 0x15) longjmp(give_up, 5);
				if (op != 0x8000033C && op) { count[IS]++; count[IT] += l7 != 0; }
				if (k) { if (stop) longjmp(give_up, 4); const u32 to = (p + 8 + ((s32)(op << 21) >> 21) * 8) & mask, after = (p + 16) & mask; if (!unit && k != 2 && to == p) longjmp(give_up, 7); if (k != 2) { head[to >> 3] = 1; if (!been[to >> 3]) todo[n++] = to >> 3; } if (k == 3) { head[after >> 3] = 1; if (!been[after >> 3]) todo[n++] = after >> 3; }
					if (n > 2000) longjmp(give_up, 6); p = (p + 8) & mask; if (p > *hi) *hi = p; { const u32 o2 = CODE(p)[0]; const int l = o2 >> 25; if (!(CODE(p)[1] >> 31)) { if (l == 0x10 || l == 0x12 || l == 0x13 || l == 0x1C) uses_clip = 1; if (l >= 0x14 && l <= 0x1B) vujit_mac = 1; if (l >= 0x14 && l <= 0x17) longjmp(give_up, 5); } } break; }
			}
			if (stop == 1) break; if (up >> 30 & 1) stop = 1; p = (p + 8) & mask;
		}
	}
	memset(home, -1, sizeof home); count[0] = 0; static const u8 order[7] = { 8, 9, 10, 4, 5, 6, 7 }; for (int i = 0; i < 7; i++) { int b = 0; for (int r = 1; r < 16; r++) if (count[r] > count[b]) b = r; if (!b) break; count[b] = 0; home[b] = order[i]; }
}
static u32 sum_of(const struct Prog *p) { const u32 *c = CODE(p->lo), n = (p->hi - p->lo) / 4 + 2; u32 s = n; for (u32 i = 0; i < n; i++) s = (s << 5 | s >> 27) + c[i]; return s; }
static const void *translate(u32 pc, struct Prog *p) {
	if ((uintptr_t)o & 2) NOP(); while ((uintptr_t)o & 31) NOP(); u16 *begin = o; int why = setjmp(give_up);
	if (why) { o = begin; nlit = 0; if (why == 3) return (void *)1; say("the program of VU%d at %X is interpreted (%d)", unit, (unsigned)pc, why); return NULL; }
	nlit = nfix = 0; find_blocks(pc, &p->lo, &p->hi); memset(entries, 0, sizeof entries); { int k = 0; for (u32 a = p->lo; a <= p->hi; a += 8) if (head[a >> 3]) { if (k == BLOCKS) longjmp(give_up, 9); entry_of[a >> 3] = k++; } } memset(wanted, 0, sizeof wanted);
	const void *start = NULL;
	for (pass = 0; pass < PASSES; pass++) {
		o = begin; nlit = nfix = 0; if (pass == PASSES - 1) memset(where, 0, sizeof where);
		ints(0, 1); jump_to(pc); pool();
		for (u32 a = p->lo; a <= p->hi; a += 8) if (head[a >> 3]) { where[a >> 3] = o; if (!block(a)) pool(); }
	}
	for (int i = 0; i < nfix; i++) { if (!where[fix[i].pc >> 3]) longjmp(give_up, 8); *fix[i].at = (u32)(uintptr_t)where[fix[i].pc >> 3]; }
	start = begin; jit_flush_icache(begin, (o - begin) * 2); vujit_stats.programs++; vujit_stats.bytes = (o - code) * 2; return start;
}
static void forget_all(void) { o = code; nprog = 0; vujit_stats.flushes++; }
static void go(int n) {
	v = &vu[n]; unit = n; mask = v->mask; stats.vu_runs++;
	memcpy(x_.acc, v->acc, 16); x_.q[0] = x_.q[1] = v->q; x_.i = v->i; memcpy(x_.vi, v->vi, sizeof x_.vi); for (int i = 0; i < 4; i++) { x_.clip[i] = v->clip; x_.mac[i] = v->mac; }
	for (int steps = 0;; steps++) {
		const u32 pc = v->pc & mask & ~7u; struct Prog *p = NULL;
		for (int i = 0; i < nprog; i++) if (prog[i].pc == pc && prog[i].n == n) {
			if (prog[i].version != vu_version[n]) { if (sum_of(&prog[i]) != prog[i].sum) continue; prog[i].version = vu_version[n]; } p = &prog[i]; if (i > 4) { struct Prog s = prog[i]; prog[i] = prog[i / 2]; prog[i / 2] = s; p = &prog[i / 2]; } break;
		}
		if (!p) {
			if (nprog == PROGRAMS) forget_all(); p = &prog[nprog]; *p = (struct Prog){ .n = n, .pc = pc }; const void *c = translate(pc, p); if (c == (void *)1) { forget_all(); p = &prog[0]; *p = (struct Prog){ .n = n, .pc = pc }; c = translate(pc, p); if (c == (void *)1) c = NULL; }
			p->code = c; if (!c) { p->lo = 0; p->hi = mask - 7; } p->sum = sum_of(p); p->version = vu_version[n]; nprog++;
		}
		if (!p->code) { vujit_stats.interpreted++; memcpy(v->acc, x_.acc, 16); v->q = x_.q[0]; v->i = x_.i; memcpy(v->vi, x_.vi, sizeof x_.vi); v->clip = x_.clip[3]; v->mac = x_.mac[3]; stats.vu_runs--; vu_run(n); return; }
		x_.go_on = 0; vu_enter(p->code, v->vf[0], &x_, v->data); v->pc = x_.pc & mask; if (!x_.go_on || steps > 100000) break;
	}
	memcpy(v->acc, x_.acc, 16); v->q = x_.q[0]; v->i = x_.i; memcpy(v->vi, x_.vi, sizeof x_.vi); v->clip = x_.clip[3] & 0xFFFFFF; v->mac = x_.mac[3];
	v->status = (v->status & 0xFF0) | (v->mac & 15 ? 1 : 0) | (v->mac & 0xF0 ? 2 : 0);
}
int vujit_start(void) { if (!code && !(code = aligned_alloc(4096, VU_CODE))) return 0;
#ifdef __linux__
	mprotect(code, VU_CODE, PROT_READ | PROT_WRITE | PROT_EXEC);
#endif
	 code_end = code + VU_CODE / 2; forget_all(); vujit_stats.flushes = 0; vu_go = go; return 1; }
const u16 *vujit_dump(int *n) { *n = (int)(o - code); return code; }
