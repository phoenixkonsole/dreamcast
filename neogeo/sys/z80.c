/* The Z80 that plays the sound. Written for this program; a loop that only waits is left at once: when a jump back finds
 * every register as the last time and nothing was written since, nothing will happen until the next line of the picture.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include "neo.h"
typedef union { u16 w; struct { u8 l, h; } b; } Pair;    /* little endian, like both machines */
static struct { Pair af, bc, de, hl, ix, iy, af2, bc2, de2, hl2; u16 sp, pc; u8 i, r, iff1, iff2, im, halted, after_ei; int left; } z;
enum { CF = 1, NF = 2, PF = 4, HF = 16, ZF = 64, SF = 128 };
static const u8 *page[32]; static u8 nowhere[2048], ram[2048];
static u8 zs[256], zsp[256]; static int bank[4];
#define A z.af.b.h
#define F z.af.b.l
#define B z.bc.b.h
#define C z.bc.b.l
#define D z.de.b.h
#define E z.de.b.l
#define H z.hl.b.h
#define L z.hl.b.l
#define BC z.bc.w
#define DE z.de.w
#define HL z.hl.w
#define RD(a) (page[(u16)(a) >> 11][(a) & 2047])
static u16 seen_at; static u8 written; static Pair seen[6]; static u16 seen_sp;
static u8 *writable;                                /* the disc console: all is RAM */
static inline void WR(u16 a, u8 v) {
	if (writable) { if (writable[a] != v) { writable[a] = v; written = 1; } }
	else if (a >= 0xF800 && ram[a & 2047] != v) { ram[a & 2047] = v; written = 1; }
}
static inline u16 rd2(u16 a) { return RD(a) | RD((u16)(a + 1)) << 8; }
static inline void wr2(u16 a, u16 v) { WR(a, v); WR(a + 1, v >> 8); }
static inline void push(u16 v) { z.sp -= 2; wr2(z.sp, v); }
static inline u16 pop(void) { u16 v = rd2(z.sp); z.sp += 2; return v; }

static void map(int first, int pages, u32 at) {
	for (int i = 0; i < pages; i++, at += 2048) page[first + i] = at + 2048 <= neo.z80_size ? neo.z80 + at : neo.z80_size >= 2048 && !(neo.z80_size & (neo.z80_size - 1)) ? neo.z80 + (at & (neo.z80_size - 1)) : nowhere;
}
void z80_banks(void) {
	writable = NULL;
	if (neo.cd) { writable = neo.z80; for (int i = 0; i < 32; i++) page[i] = neo.z80 + i * 2048; return; }
	bank[0] = 2; bank[1] = 6; bank[2] = 14; bank[3] = 30;
	map(0, 16, 0); map(16, 8, 0x8000); map(24, 4, 0xC000); map(28, 2, 0xE000); map(30, 1, 0xF000); page[31] = ram;
}
void z80_reset(void) {
	memset(&z, 0, sizeof z); z.sp = 0xFFFF; z.af.w = 0xFFFF; neo.nmi_on = 0; written = 1;
	for (int i = 0; i < 256; i++) { int p = i ^ i >> 4; p ^= p >> 2; p ^= p >> 1; zs[i] = (i & SF) | (i ? 0 : ZF); zsp[i] = zs[i] | (p & 1 ? 0 : PF); }
}
static u8 in(u16 p) {
	switch (p & 0x1F) {
	case 0: case 1: case 2: case 3: if (neo.sound_code == 0 && 0) break; return neo.sound_code;
	case 4: case 5: case 6: case 7: return ym_read(p & 3);
	case 8: if (!neo.cd) { map(30, 1, (p >> 8 & 0x7F) << 11); } return 0;
	case 9: if (!neo.cd) { map(28, 2, (p >> 8 & 0x3F) << 12); } return 0;
	case 10: if (!neo.cd) { map(24, 4, (p >> 8 & 0x1F) << 13); } return 0;
	case 11: if (!neo.cd) { map(16, 8, (p >> 8 & 0x0F) << 14); } return 0;
	}
	return 0;
}
static void out(u16 p, u8 v) {
	written = 1;
	switch (p & 0x1F) {
	case 0: case 1: case 2: case 3: neo.sound_code = 0; break;
	case 4: case 5: case 6: case 7: ym_write(p & 3, v); break;
	case 8: case 9: case 10: case 11: neo.nmi_on = 1; break;
	case 12: neo.sound_reply = v; break;
	case 24: neo.nmi_on = 0; break;
	}
}

static inline u8 inc8(u8 v) { v++; F = (F & CF) | zs[v] | (v == 0x80 ? PF : 0) | (v & 15 ? 0 : HF); return v; }
static inline u8 dec8(u8 v) { F = (F & CF) | NF | (v & 15 ? 0 : HF); v--; F |= zs[v] | (v == 0x7F ? PF : 0); return v; }
static inline void add8(u8 v, int c) { int r = A + v + c; F = zs[r & 255] | (r >> 8 & CF) | ((A ^ v ^ r) & HF) | ((~(A ^ v) & (A ^ r)) >> 5 & PF); A = r; }
static inline u8 sub8(u8 v, int c) { int r = A - v - c; F = NF | zs[r & 255] | (r >> 8 & CF) | ((A ^ v ^ r) & HF) | (((A ^ v) & (A ^ r)) >> 5 & PF); return r; }
static inline void and8(u8 v) { A &= v; F = zsp[A] | HF; }
static inline void xor8(u8 v) { A ^= v; F = zsp[A]; }
static inline void or8(u8 v) { A |= v; F = zsp[A]; }
static inline u16 add16(u16 a, u16 b) { u32 r = a + b; F = (F & (SF | ZF | PF)) | (r >> 16 & CF) | ((a ^ b ^ r) >> 8 & HF); return r; }
static u8 rot(int k, u8 v) {
	int c;
	switch (k) {
	case 0: c = v >> 7; v = v << 1 | c; break;
	case 1: c = v & 1; v = v >> 1 | c << 7; break;
	case 2: c = v >> 7; v = v << 1 | (F & 1); break;
	case 3: c = v & 1; v = v >> 1 | F << 7; break;
	case 4: c = v >> 7; v <<= 1; break;
	case 5: c = v & 1; v = (s8)v >> 1; break;
	case 6: c = v >> 7; v = v << 1 | 1; break;
	default: c = v & 1; v >>= 1; break;
	}
	F = zsp[v] | c; return v;
}
static u8 reg(int r) { switch (r) { case 0: return B; case 1: return C; case 2: return D; case 3: return E; case 4: return H; case 5: return L; case 7: return A; } return 0; }
static void set(int r, u8 v) { switch (r) { case 0: B = v; break; case 1: C = v; break; case 2: D = v; break; case 3: E = v; break; case 4: H = v; break; case 5: L = v; break; case 7: A = v; break; } }
static void cb(void) {
	u8 op = RD(z.pc); z.pc++; int r = op & 7, y = op >> 3 & 7, mem = r == 6; u8 v = mem ? RD(HL) : reg(r);
	z.left -= mem ? op >> 6 == 1 ? 12 : 15 : 8;
	switch (op >> 6) {
	case 0: v = rot(y, v); break;
	case 1: F = (F & CF) | HF | (v >> y & 1 ? y == 7 ? SF : 0 : ZF | PF); return;
	case 2: v &= ~(1 << y); break;
	case 3: v |= 1 << y; break;
	}
	if (mem) WR(HL, v); else set(r, v);
}
static void index_cb(u16 xy) {
	u16 a = xy + (s8)RD(z.pc); u8 op = RD(z.pc + 1), v = RD(a); z.pc += 2; int y = op >> 3 & 7;
	z.left -= op >> 6 == 1 ? 20 : 23;
	switch (op >> 6) {
	case 0: v = rot(y, v); break;
	case 1: F = (F & CF) | HF | (v >> y & 1 ? y == 7 ? SF : 0 : ZF | PF); return;
	case 2: v &= ~(1 << y); break;
	case 3: v |= 1 << y; break;
	}
	WR(a, v); if ((op & 7) != 6) set(op & 7, v);
}
static void ed(void) {
	u8 op = RD(z.pc); z.pc++; int y = op >> 3 & 7; u32 r; u16 v; u16 *const rp[4] = { &BC, &DE, &HL, &z.sp };
	switch (op) {
	case 0x40: case 0x48: case 0x50: case 0x58: case 0x60: case 0x68: case 0x70: case 0x78: { u8 b = in(BC); F = (F & CF) | zsp[b]; if (y != 6) set(y, b); z.left -= 12; break; }
	case 0x41: case 0x49: case 0x51: case 0x59: case 0x61: case 0x69: case 0x71: case 0x79: out(BC, y == 6 ? 0 : reg(y)); z.left -= 12; break;
	case 0x42: case 0x52: case 0x62: case 0x72: v = *rp[y >> 1]; r = HL - v - (F & CF);
		F = NF | (r >> 8 & SF) | ((u16)r ? 0 : ZF) | (r >> 16 & CF) | ((HL ^ v ^ r) >> 8 & HF) | (((HL ^ v) & (HL ^ r)) >> 13 & PF); HL = r; z.left -= 15; break;
	case 0x4A: case 0x5A: case 0x6A: case 0x7A: v = *rp[y >> 1]; r = HL + v + (F & CF);
		F = (r >> 8 & SF) | ((u16)r ? 0 : ZF) | (r >> 16 & CF) | ((HL ^ v ^ r) >> 8 & HF) | ((~(HL ^ v) & (HL ^ r)) >> 13 & PF); HL = r; z.left -= 15; break;
	case 0x43: case 0x53: case 0x63: case 0x73: wr2(rd2(z.pc), *rp[y >> 1]); z.pc += 2; z.left -= 20; break;
	case 0x4B: case 0x5B: case 0x6B: case 0x7B: *rp[y >> 1] = rd2(rd2(z.pc)); z.pc += 2; z.left -= 20; break;
	case 0x44: case 0x4C: case 0x54: case 0x5C: case 0x64: case 0x6C: case 0x74: case 0x7C: { u8 b = A; A = 0; A = sub8(b, 0); z.left -= 8; break; }
	case 0x45: case 0x4D: case 0x55: case 0x5D: case 0x65: case 0x6D: case 0x75: case 0x7D: z.pc = pop(); z.iff1 = z.iff2; z.left -= 14; break;
	case 0x46: case 0x4E: case 0x66: case 0x6E: z.im = 0; z.left -= 8; break;
	case 0x56: case 0x76: z.im = 1; z.left -= 8; break;
	case 0x5E: case 0x7E: z.im = 2; z.left -= 8; break;
	case 0x47: z.i = A; z.left -= 9; break;
	case 0x4F: z.r = A; z.left -= 9; break;
	case 0x57: A = z.i; F = (F & CF) | zs[A] | (z.iff2 ? PF : 0); z.left -= 9; break;
	case 0x5F: A = z.r = z.r * 5 + 17; F = (F & CF) | zs[A] | (z.iff2 ? PF : 0); z.left -= 9; break;
	case 0x67: { u8 m = RD(HL); WR(HL, A << 4 | m >> 4); A = (A & 0xF0) | (m & 15); F = (F & CF) | zsp[A]; z.left -= 18; break; }
	case 0x6F: { u8 m = RD(HL); WR(HL, m << 4 | (A & 15)); A = (A & 0xF0) | m >> 4; F = (F & CF) | zsp[A]; z.left -= 18; break; }
	case 0xA0: case 0xA8: case 0xB0: case 0xB8: {
		int d = op & 8 ? -1 : 1, many = op & 16;
		do { WR(DE, RD(HL)); DE += d; HL += d; BC--; z.left -= many && BC ? 21 : 16; } while (many && BC && z.left > 0);
		F = (F & (SF | ZF | CF)) | (BC ? PF : 0); if (many && BC) z.pc -= 2; break; }
	case 0xA1: case 0xA9: case 0xB1: case 0xB9: {
		u8 m = RD(HL), q = A - m; F = (F & CF) | NF | zs[q] | ((A ^ m ^ q) & HF); HL += op & 8 ? -1 : 1; BC--; if (BC) F |= PF;
		z.left -= 16; if (op & 16 && BC && q) { z.pc -= 2; z.left -= 5; } break; }
	case 0xA2: case 0xAA: case 0xB2: case 0xBA: WR(HL, in(BC)); HL += op & 8 ? -1 : 1; B--; F = NF | (B ? 0 : ZF); z.left -= 16; if (op & 16 && B) { z.pc -= 2; z.left -= 5; } break;
	case 0xA3: case 0xAB: case 0xB3: case 0xBB: B--; out(BC, RD(HL)); HL += op & 8 ? -1 : 1; F = NF | (B ? 0 : ZF); z.left -= 16; if (op & 16 && B) { z.pc -= 2; z.left -= 5; } break;
	default: z.left -= 8;
	}
}
static int index_op(Pair *x) {                     /* 0: nothing special, the prefix does not matter */
	u8 op = RD(z.pc); u16 a;
#define DISP (a = x->w + (s8)RD(z.pc), z.pc++)
	switch (op) {
	case 0x09: z.pc++; x->w = add16(x->w, BC); z.left -= 15; return 1;
	case 0x19: z.pc++; x->w = add16(x->w, DE); z.left -= 15; return 1;
	case 0x29: z.pc++; x->w = add16(x->w, x->w); z.left -= 15; return 1;
	case 0x39: z.pc++; x->w = add16(x->w, z.sp); z.left -= 15; return 1;
	case 0x21: x->w = rd2(z.pc + 1); z.pc += 3; z.left -= 14; return 1;
	case 0x22: wr2(rd2(z.pc + 1), x->w); z.pc += 3; z.left -= 20; return 1;
	case 0x2A: x->w = rd2(rd2(z.pc + 1)); z.pc += 3; z.left -= 20; return 1;
	case 0x23: z.pc++; x->w++; z.left -= 10; return 1;
	case 0x2B: z.pc++; x->w--; z.left -= 10; return 1;
	case 0x24: z.pc++; x->b.h = inc8(x->b.h); z.left -= 8; return 1;
	case 0x25: z.pc++; x->b.h = dec8(x->b.h); z.left -= 8; return 1;
	case 0x26: x->b.h = RD(z.pc + 1); z.pc += 2; z.left -= 11; return 1;
	case 0x2C: z.pc++; x->b.l = inc8(x->b.l); z.left -= 8; return 1;
	case 0x2D: z.pc++; x->b.l = dec8(x->b.l); z.left -= 8; return 1;
	case 0x2E: x->b.l = RD(z.pc + 1); z.pc += 2; z.left -= 11; return 1;
	case 0x34: z.pc++; DISP; WR(a, inc8(RD(a))); z.left -= 23; return 1;
	case 0x35: z.pc++; DISP; WR(a, dec8(RD(a))); z.left -= 23; return 1;
	case 0x36: z.pc++; DISP; WR(a, RD(z.pc)); z.pc++; z.left -= 19; return 1;
	case 0xCB: z.pc++; index_cb(x->w); return 1;
	case 0xE1: z.pc++; x->w = pop(); z.left -= 14; return 1;
	case 0xE3: { z.pc++; u16 t = rd2(z.sp); wr2(z.sp, x->w); x->w = t; z.left -= 23; return 1; }
	case 0xE5: z.pc++; push(x->w); z.left -= 15; return 1;
	case 0xE9: z.pc = x->w; z.left -= 8; return 1;
	case 0xF9: z.pc++; z.sp = x->w; z.left -= 10; return 1;
	}
	int d = op >> 3 & 7, s = op & 7;
	if (op >= 0x40 && op < 0x80 && op != 0x76) {
		if (s == 6) { z.pc++; DISP; set(d, RD(a)); z.left -= 19; return 1; }
		if (d == 6) { z.pc++; DISP; WR(a, reg(s)); z.left -= 19; return 1; }
		if ((s & 6) != 4 && (d & 6) != 4) return 0;
		z.pc++; u8 v = s == 4 ? x->b.h : s == 5 ? x->b.l : reg(s);
		if (d == 4) x->b.h = v; else if (d == 5) x->b.l = v; else set(d, v);
		z.left -= 8; return 1;
	}
	if (op >= 0x80 && op < 0xC0) {
		u8 v; if (s == 6) { z.pc++; DISP; v = RD(a); z.left -= 19; } else if ((s & 6) == 4) { z.pc++; v = s == 4 ? x->b.h : x->b.l; z.left -= 8; } else return 0;
		switch (d) { case 0: add8(v, 0); break; case 1: add8(v, F & CF); break; case 2: A = sub8(v, 0); break; case 3: A = sub8(v, F & CF); break; case 4: and8(v); break; case 5: xor8(v); break; case 6: or8(v); break; case 7: sub8(v, 0); break; }
		return 1;
	}
	return 0;
}
static void daa(void) {
	int a = A, d = 0, c = F & CF;
	if (F & HF || (a & 15) > 9) d = 6;
	if (c || a > 0x99) { d |= 0x60; c = CF; }
	int r = F & NF ? a - d : a + d;
	F = (F & NF) | c | ((a ^ r) & HF) | zsp[r & 255]; A = r;
}
/* a jump back. Nothing has changed since the last time we were here: wait */
static void back(u16 to) {
	if (to == seen_at && !written && seen[0].w == z.af.w && seen[1].w == BC && seen[2].w == HL && seen[3].w == DE && seen[4].w == z.ix.w && seen[5].w == z.iy.w && seen_sp == z.sp) { z.left = z.left > 0 ? 0 : z.left; return; }
	seen_at = to; written = 0; seen[0] = z.af; seen[1] = z.bc; seen[2] = z.hl; seen[3] = z.de; seen[4] = z.ix; seen[5] = z.iy; seen_sp = z.sp;
}
#define T(n) z.left -= (n); break
#define JR(c, n) if (c) { s8 d = RD(z.pc); z.pc += 1 + d; z.left -= 12; if (d < 0) back(z.pc); } else { z.pc++; z.left -= n; } break
#define JP(c) { u16 to = rd2(z.pc); if (c) { int b = to < z.pc; z.pc = to; if (b) back(to); } else z.pc += 2; } T(10)
#define CALLC(c) { u16 to = rd2(z.pc); z.pc += 2; if (c) { push(z.pc); z.pc = to; z.left -= 17; } else z.left -= 10; } break
#define RETC(c) if (c) { z.pc = pop(); z.left -= 11; } else z.left -= 5; break
#define RST(n) push(z.pc); z.pc = n; T(11)
#define LDR(o, r) case o: r = B; T(4); case o + 1: r = C; T(4); case o + 2: r = D; T(4); case o + 3: r = E; T(4); case o + 4: r = H; T(4); case o + 5: r = L; T(4); case o + 6: r = RD(HL); T(7); case o + 7: r = A; T(4);
#define ALU(o, f) case o: f(B); T(4); case o + 1: f(C); T(4); case o + 2: f(D); T(4); case o + 3: f(E); T(4); case o + 4: f(H); T(4); case o + 5: f(L); T(4); case o + 6: f(RD(HL)); T(7); case o + 7: f(A); T(4);
#define ADD(v) add8(v, 0)
#define ADC(v) add8(v, F & CF)
#define SUB(v) A = sub8(v, 0)
#define SBC(v) A = sub8(v, F & CF)
#define CP(v) sub8(v, 0)
#define SWAP(a, b) { u16 t = a; a = b; b = t; }
static void one(void) {
	u8 op = RD(z.pc); z.pc++;
	switch (op) {
	case 0x00: while (z.left > 4 && !RD(z.pc)) { z.pc++; z.left -= 4; } T(4);      /* discs without a sound program leave empty memory */
	case 0x01: BC = rd2(z.pc); z.pc += 2; T(10);
	case 0x02: WR(BC, A); T(7);
	case 0x03: BC++; T(6);
	case 0x04: B = inc8(B); T(4);
	case 0x05: B = dec8(B); T(4);
	case 0x06: B = RD(z.pc); z.pc++; T(7);
	case 0x07: A = A << 1 | A >> 7; F = (F & (SF | ZF | PF)) | (A & CF); T(4);
	case 0x08: SWAP(z.af.w, z.af2.w); T(4);
	case 0x09: HL = add16(HL, BC); T(11);
	case 0x0A: A = RD(BC); T(7);
	case 0x0B: BC--; T(6);
	case 0x0C: C = inc8(C); T(4);
	case 0x0D: C = dec8(C); T(4);
	case 0x0E: C = RD(z.pc); z.pc++; T(7);
	case 0x0F: F = (F & (SF | ZF | PF)) | (A & CF); A = A >> 1 | A << 7; T(4);
	case 0x10: {
		s8 d = RD(z.pc); z.pc++;
		if (d == -2) { int n = (u8)(B - 1), most = z.left / 13; if (n > most) n = most < 0 ? 0 : most; B -= n; z.left -= 13 * n; }      /* waits by counting */
		if (--B) { z.pc += d; T(13); } T(8); }
	case 0x11: DE = rd2(z.pc); z.pc += 2; T(10);
	case 0x12: WR(DE, A); T(7);
	case 0x13: DE++; T(6);
	case 0x14: D = inc8(D); T(4);
	case 0x15: D = dec8(D); T(4);
	case 0x16: D = RD(z.pc); z.pc++; T(7);
	case 0x17: { u8 c = A >> 7; A = A << 1 | (F & CF); F = (F & (SF | ZF | PF)) | c; T(4); }
	case 0x18: JR(1, 0);
	case 0x19: HL = add16(HL, DE); T(11);
	case 0x1A: A = RD(DE); T(7);
	case 0x1B: DE--; T(6);
	case 0x1C: E = inc8(E); T(4);
	case 0x1D: E = dec8(E); T(4);
	case 0x1E: E = RD(z.pc); z.pc++; T(7);
	case 0x1F: { u8 c = A & 1; A = A >> 1 | F << 7; F = (F & (SF | ZF | PF)) | c; T(4); }
	case 0x20: JR(!(F & ZF), 7);
	case 0x21: HL = rd2(z.pc); z.pc += 2; T(10);
	case 0x22: wr2(rd2(z.pc), HL); z.pc += 2; T(16);
	case 0x23: HL++; T(6);
	case 0x24: H = inc8(H); T(4);
	case 0x25: H = dec8(H); T(4);
	case 0x26: H = RD(z.pc); z.pc++; T(7);
	case 0x27: daa(); T(4);
	case 0x28: JR(F & ZF, 7);
	case 0x29: HL = add16(HL, HL); T(11);
	case 0x2A: HL = rd2(rd2(z.pc)); z.pc += 2; T(16);
	case 0x2B: HL--; T(6);
	case 0x2C: L = inc8(L); T(4);
	case 0x2D: L = dec8(L); T(4);
	case 0x2E: L = RD(z.pc); z.pc++; T(7);
	case 0x2F: A = ~A; F |= HF | NF; T(4);
	case 0x30: JR(!(F & CF), 7);
	case 0x31: z.sp = rd2(z.pc); z.pc += 2; T(10);
	case 0x32: WR(rd2(z.pc), A); z.pc += 2; T(13);
	case 0x33: z.sp++; T(6);
	case 0x34: WR(HL, inc8(RD(HL))); T(11);
	case 0x35: WR(HL, dec8(RD(HL))); T(11);
	case 0x36: WR(HL, RD(z.pc)); z.pc++; T(10);
	case 0x37: F = (F & (SF | ZF | PF)) | CF; T(4);
	case 0x38: JR(F & CF, 7);
	case 0x39: HL = add16(HL, z.sp); T(11);
	case 0x3A: A = RD(rd2(z.pc)); z.pc += 2; T(13);
	case 0x3B: z.sp--; T(6);
	case 0x3C: A = inc8(A); T(4);
	case 0x3D: A = dec8(A); T(4);
	case 0x3E: A = RD(z.pc); z.pc++; T(7);
	case 0x3F: F = (F & (SF | ZF | PF)) | (F & CF ? HF : CF); T(4);
	LDR(0x40, B) LDR(0x48, C) LDR(0x50, D) LDR(0x58, E) LDR(0x60, H) LDR(0x68, L) LDR(0x78, A)
	case 0x70: WR(HL, B); T(7); case 0x71: WR(HL, C); T(7); case 0x72: WR(HL, D); T(7); case 0x73: WR(HL, E); T(7);
	case 0x74: WR(HL, H); T(7); case 0x75: WR(HL, L); T(7); case 0x77: WR(HL, A); T(7);
	case 0x76: z.halted = 1; z.pc--; if (z.left > 0) z.left = 0; break;
	ALU(0x80, ADD) ALU(0x88, ADC) ALU(0x90, SUB) ALU(0x98, SBC) ALU(0xA0, and8) ALU(0xA8, xor8) ALU(0xB0, or8) ALU(0xB8, CP)
	case 0xC0: RETC(!(F & ZF)); case 0xC8: RETC(F & ZF); case 0xD0: RETC(!(F & CF)); case 0xD8: RETC(F & CF);
	case 0xE0: RETC(!(F & PF)); case 0xE8: RETC(F & PF); case 0xF0: RETC(!(F & SF)); case 0xF8: RETC(F & SF);
	case 0xC1: BC = pop(); T(10); case 0xD1: DE = pop(); T(10); case 0xE1: HL = pop(); T(10); case 0xF1: z.af.w = pop(); T(10);
	case 0xC5: push(BC); T(11); case 0xD5: push(DE); T(11); case 0xE5: push(HL); T(11); case 0xF5: push(z.af.w); T(11);
	case 0xC2: JP(!(F & ZF)); case 0xCA: JP(F & ZF); case 0xD2: JP(!(F & CF)); case 0xDA: JP(F & CF);
	case 0xE2: JP(!(F & PF)); case 0xEA: JP(F & PF); case 0xF2: JP(!(F & SF)); case 0xFA: JP(F & SF);
	case 0xC3: JP(1);
	case 0xC4: CALLC(!(F & ZF)); case 0xCC: CALLC(F & ZF); case 0xD4: CALLC(!(F & CF)); case 0xDC: CALLC(F & CF);
	case 0xE4: CALLC(!(F & PF)); case 0xEC: CALLC(F & PF); case 0xF4: CALLC(!(F & SF)); case 0xFC: CALLC(F & SF);
	case 0xCD: CALLC(1);
	case 0xC9: z.pc = pop(); T(10);
	case 0xC6: ADD(RD(z.pc)); z.pc++; T(7); case 0xCE: ADC(RD(z.pc)); z.pc++; T(7); case 0xD6: SUB(RD(z.pc)); z.pc++; T(7); case 0xDE: SBC(RD(z.pc)); z.pc++; T(7);
	case 0xE6: and8(RD(z.pc)); z.pc++; T(7); case 0xEE: xor8(RD(z.pc)); z.pc++; T(7); case 0xF6: or8(RD(z.pc)); z.pc++; T(7); case 0xFE: CP(RD(z.pc)); z.pc++; T(7);
	case 0xC7: RST(0); case 0xCF: RST(8); case 0xD7: RST(0x10); case 0xDF: RST(0x18); case 0xE7: RST(0x20); case 0xEF: RST(0x28); case 0xF7: RST(0x30); case 0xFF: RST(0x38);
	case 0xCB: cb(); break;
	case 0xD3: out(A << 8 | RD(z.pc), A); z.pc++; T(11);
	case 0xDB: A = in(A << 8 | RD(z.pc)); z.pc++; T(11);
	case 0xD9: SWAP(BC, z.bc2.w); SWAP(DE, z.de2.w); SWAP(HL, z.hl2.w); T(4);
	case 0xDD: if (!index_op(&z.ix)) z.left -= 4; break;
	case 0xFD: if (!index_op(&z.iy)) z.left -= 4; break;
	case 0xED: ed(); break;
	case 0xE3: { u16 t = rd2(z.sp); wr2(z.sp, HL); HL = t; T(19); }
	case 0xE9: z.pc = HL; T(4);
	case 0xEB: SWAP(DE, HL); T(4);
	case 0xF3: z.iff1 = z.iff2 = 0; T(4);
	case 0xFB: z.iff1 = z.iff2 = 1; z.after_ei = 1; T(4);
	case 0xF9: z.sp = HL; T(6);
	}
}
int z80_run(int cycles) {
	if (neo.z80_stop) return cycles;
	z.left += cycles;
	for (;;) {
		if (neo.nmi && neo.nmi_on) { neo.nmi = 0; if (z.halted) { z.halted = 0; z.pc++; } z.iff1 = 0; push(z.pc); z.pc = 0x66; z.left -= 11; written = 1; }
		else if (ym_irq && z.iff1 && !z.after_ei) {
			if (z.halted) { z.halted = 0; z.pc++; }
			z.iff1 = z.iff2 = 0; push(z.pc); written = 1; z.left -= 13;
			if (z.im == 2) z.pc = rd2(z.i << 8 | 0xFF); else z.pc = 0x38;
		}
		if (z.halted) { if (z.left > 0) z.left = 0; break; }
		if (z.left <= 0) break;
		if (z.after_ei) { z.after_ei = 0; one(); continue; }
		/* an interrupt can only come up through what the program itself does to its switches */
		int on = z.iff1, nmi = neo.nmi_on, irq = ym_irq;
		do one(); while (z.left > 0 && z.iff1 == on && neo.nmi_on == nmi && ym_irq == irq && !z.halted);
	}
	return cycles;
}
