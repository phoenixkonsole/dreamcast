/* The Z80 of the Mega Drive: an interpreter. (c) 2026 Pascal Papara, GPL v2 or later */
#include <stddef.h>
#include <string.h>
#include "z80.h"
Z80 z80; u8 z80_ram[0x2000 + 32];
enum { CF = 1, NF = 2, PF = 4, XF = 8, HF = 16, YF = 32, ZF = 64, SF = 128 };
static u8 sz[256], szp[256];
static const u8 cyc[256] = {
	4,10,7,6,4,4,7,4,4,11,7,6,4,4,7,4, 8,10,7,6,4,4,7,4,12,11,7,6,4,4,7,4, 7,10,16,6,4,4,7,4,7,11,16,6,4,4,7,4, 7,10,13,6,11,11,10,4,7,11,13,6,4,4,7,4,
	4,4,4,4,4,4,7,4,4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,4,4,4,4,4,4,7,4, 7,7,7,7,7,7,4,7,4,4,4,4,4,4,7,4,
	4,4,4,4,4,4,7,4,4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,4,4,4,4,4,4,7,4,
	5,10,10,10,10,11,7,11,5,10,10,0,10,17,7,11, 5,10,10,11,10,11,7,11,5,4,10,11,10,0,7,11, 5,10,10,19,10,11,7,11,5,4,10,4,10,0,7,11, 5,10,10,4,10,11,7,11,5,6,10,4,10,0,7,11 };
static inline u32 rd(u32 a) { a &= 0xFFFF; return a < 0x4000 ? z80_ram[a & 0x1FFF] : z80_read(a); }
static inline void wr(u32 a, u32 v) { a &= 0xFFFF; if (a < 0x4000) z80_ram[a & 0x1FFF] = v; else z80_write(a, v & 255); }
static inline u32 rd16(u32 a) { return rd(a) | rd(a + 1) << 8; }
static inline void wr16(u32 a, u32 v) { wr(a, v); wr(a + 1, v >> 8); }
#define Z z80
#define A Z.a
#define F Z.f
#define B Z.bc.b.h
#define C Z.bc.b.l
#define D Z.de.b.h
#define E Z.de.b.l
#define H Z.hl.b.h
#define L Z.hl.b.l
#define BC Z.bc.w
#define DE Z.de.w
#define HL Z.hl.w
void z80_reset(void) {
	for (int i = 0; i < 256; i++) {
		int p = i ^ i >> 4; p ^= p >> 2; p ^= p >> 1;
		sz[i] = (i & (SF | XF | YF)) | (i ? 0 : ZF); szp[i] = sz[i] | (p & 1 ? 0 : PF);
	}
	u8 irq = Z.irq; int left = Z.left; memset(&Z, 0, sizeof Z); Z.irq = irq; Z.left = left; A = F = 0xFF; Z.sp = 0xFFFF;
}
static inline void push(u32 v) { Z.sp -= 2; wr16(Z.sp, v); }
static inline u32 pop(void) { u32 v = rd16(Z.sp); Z.sp += 2; return v; }
static void add8(u32 v, u32 c) { u32 r = A + v + c; F = sz[r & 255] | (r >> 8 & 1) | ((A ^ v ^ r) & HF) | (((A ^ r) & (v ^ r)) >> 5 & PF); A = r; }
static u32 sub8(u32 v, u32 c) { u32 r = A - v - c; F = sz[r & 255] | (r >> 8 & 1) | NF | ((A ^ v ^ r) & HF) | (((A ^ v) & (A ^ r)) >> 5 & PF); return r & 255; }
static void cp8(u32 v) { sub8(v, 0); F = (F & ~(XF | YF)) | (v & (XF | YF)); }
static u32 inc8(u32 v) { v = (v + 1) & 255; F = (F & CF) | sz[v] | (v == 0x80 ? PF : 0) | (v & 15 ? 0 : HF); return v; }
static u32 dec8(u32 v) { v = (v - 1) & 255; F = (F & CF) | sz[v] | NF | (v == 0x7F ? PF : 0) | ((v & 15) == 15 ? HF : 0); return v; }
static u32 add16(u32 a, u32 b) { u32 r = a + b; F = (F & (SF | ZF | PF)) | (r >> 16 & 1) | ((a ^ b ^ r) >> 8 & HF) | (r >> 8 & (XF | YF)); return r; }
static void adc16(u32 b) { u32 a = HL, r = a + b + (F & 1); F = (r >> 16 & 1) | ((a ^ b ^ r) >> 8 & HF) | (r >> 8 & (SF | XF | YF)) | (r & 0xFFFF ? 0 : ZF) | (((a ^ r) & (b ^ r)) >> 13 & PF); HL = r; }
static void sbc16(u32 b) { u32 a = HL, r = a - b - (F & 1); F = (r >> 16 & 1) | NF | ((a ^ b ^ r) >> 8 & HF) | (r >> 8 & (SF | XF | YF)) | (r & 0xFFFF ? 0 : ZF) | (((a ^ b) & (a ^ r)) >> 13 & PF); HL = r; }
static u32 rot(int k, u32 v) {
	u32 c;
	switch (k) {
	case 0: c = v >> 7; v = v << 1 | c; break;
	case 1: c = v & 1; v = v >> 1 | c << 7; break;
	case 2: c = v >> 7; v = v << 1 | (F & 1); break;
	case 3: c = v & 1; v = v >> 1 | (F & 1) << 7; break;
	case 4: c = v >> 7; v <<= 1; break;
	case 5: c = v & 1; v = v >> 1 | (v & 0x80); break;
	case 6: c = v >> 7; v = v << 1 | 1; break;
	default: c = v & 1; v >>= 1;
	}
	v &= 255; F = szp[v] | c; return v;
}
static void alu(int k, u32 v) {
	switch (k) {
	case 0: add8(v, 0); break;          case 1: add8(v, F & 1); break;
	case 2: A = sub8(v, 0); break;      case 3: A = sub8(v, F & 1); break;
	case 4: A &= v; F = szp[A] | HF; break;  case 5: A ^= v; F = szp[A]; break;
	case 6: A |= v; F = szp[A]; break;  case 7: cp8(v); break;
	}
}
static inline u32 get(int r) { switch (r) { case 0: return B; case 1: return C; case 2: return D; case 3: return E; case 4: return H; case 5: return L; case 7: return A; } return rd(HL); }
static inline void put(int r, u32 v) { switch (r) { case 0: B = v; break; case 1: C = v; break; case 2: D = v; break; case 3: E = v; break; case 4: H = v; break; case 5: L = v; break; case 7: A = v; break; default: wr(HL, v); } }
static inline int cond(int k) { static const u8 m[4] = { ZF, CF, PF, SF }; return !(F & m[k >> 1]) == !(k & 1); }
static void bits(u32 op, u32 at, int index) {       /* CB; at: address when index */
	int r = op & 7, n = op >> 3 & 7; u32 v = index ? rd(at) : get(r);
	switch (op >> 6) {
	case 0: v = rot(n, v); break;
	case 1: { u32 t = v & 1 << n; F = (F & CF) | HF | (t ? t & SF : ZF | PF) | ((index ? at >> 8 : v) & (XF | YF)); return; }
	case 2: v &= ~(1 << n); break;
	case 3: v |= 1 << n;
	}
	if (index) { wr(at, v); if (r != 6) put(r, v); } else put(r, v);
}
static int ed(void) {
	u32 op = rd(Z.pc++), v; int n = op >> 3 & 7; Z.r++;
	if (op >= 0xA0 && op < 0xC0 && !(op & 4)) {
		int d = op & 8 ? -1 : 1, again = op & 16;
		switch (op & 3) {
		case 0: v = rd(HL); wr(DE, v); HL += d; DE += d; BC--; v += A; F = (F & (SF | ZF | CF)) | (BC ? PF : 0) | (v & XF) | (v << 4 & YF);
			if (again && BC) { Z.pc -= 2; return 21; } return 16;
		case 1: { u32 c = F & CF, m = rd(HL), r = (A - m) & 255; HL += d; BC--; F = (sz[r] & ~(XF | YF)) | NF | c | ((A ^ m ^ r) & HF) | (BC ? PF : 0);
			if (again && BC && r) { Z.pc -= 2; return 21; } return 16; }
		case 2: HL += d; wr(HL - d, 0xFF); B--; F = sz[B] | NF; if (again && B) { Z.pc -= 2; return 21; } return 16;
		default: HL += d; B--; F = sz[B] | NF; if (again && B) { Z.pc -= 2; return 21; } return 16;
		}
	}
	if (op < 0x40 || op >= 0x80) return 8;
	u16 *rp = n >> 1 == 0 ? &BC : n >> 1 == 1 ? &DE : n >> 1 == 2 ? &HL : &Z.sp;
	switch (op & 7) {
	case 0: if (n != 6) put(n, 0xFF); F = (F & CF) | szp[0xFF]; return 12;
	case 1: return 12;
	case 2: if (n & 1) adc16(*rp); else sbc16(*rp); return 15;
	case 3: v = rd16(Z.pc); Z.pc += 2; if (n & 1) *rp = rd16(v); else wr16(v, *rp); return 20;
	case 4: v = A; A = 0; A = sub8(v, 0); return 8;
	case 5: Z.pc = pop(); Z.iff1 = Z.iff2; return 14;
	case 6: Z.im = (n & 3) < 2 ? 0 : (n & 3) - 1; return 8;
	}
	switch (n) {
	case 0: Z.i = A; return 9;
	case 1: Z.r = A; Z.r7 = A & 0x80; return 9;
	case 2: A = Z.i; F = (F & CF) | sz[A] | (Z.iff2 ? PF : 0); return 9;
	case 3: A = (Z.r & 0x7F) | Z.r7; F = (F & CF) | sz[A] | (Z.iff2 ? PF : 0); return 9;
	case 4: v = rd(HL); wr(HL, (v >> 4 | A << 4) & 255); A = (A & 0xF0) | (v & 15); F = (F & CF) | szp[A]; return 18;
	case 5: v = rd(HL); wr(HL, (v << 4 | (A & 15)) & 255); A = (A & 0xF0) | v >> 4; F = (F & CF) | szp[A]; return 18;
	}
	return 8;
}
static void daa(void) {
	u32 a = A, k = 0, c = F & CF;
	if ((F & HF) || (a & 15) > 9) k = 6;
	if (c || a > 0x99) { k |= 0x60; c = CF; }
	u32 r = (F & NF ? a - k : a + k) & 255;
	F = szp[r] | (F & NF) | c | ((a ^ r) & HF); A = r;
}
static int step(void);
static int indexed(u16 *ix) {                /* DD, FD */
	u32 op = rd(Z.pc++), v, at; Z.r++;
#define AT (at = (*ix + (s8)rd(Z.pc++)) & 0xFFFF)
	if (op == 0xCB) { AT; op = rd(Z.pc++); bits(op, at, 1); return op >> 6 == 1 ? 20 : 23; }
	if (op == 0x36) { AT; v = rd(Z.pc++); wr(at, v); return 19; }
	if (op == 0x34) { AT; wr(at, inc8(rd(at))); return 23; }
	if (op == 0x35) { AT; wr(at, dec8(rd(at))); return 23; }
	if (op != 0x76 && (op & 0xC7) == 0x46) { AT; put(op >> 3 & 7, rd(at)); return 19; }
	if (op != 0x76 && (op & 0xF8) == 0x70) { AT; wr(at, get(op & 7)); return 19; }
	if ((op & 0xC7) == 0x86) { AT; alu(op >> 3 & 7, rd(at)); return 19; }
	if (op == 0xDD || op == 0xFD || op == 0xED || op == 0xEB || op == 0xD9) { Z.pc--; Z.r--; return 4; }
	Z.pc--; Z.r--;                          /* HL is IX in all the others */
	u16 h = HL; HL = *ix; int n = step(); *ix = HL; HL = h;
	return n + 4;
}
static int step(void) {
	u32 op = rd(Z.pc++), v; int n = cyc[op]; Z.r++;
	switch (op) {
	case 0x00: break;
	case 0x01: BC = rd16(Z.pc); Z.pc += 2; break;   case 0x11: DE = rd16(Z.pc); Z.pc += 2; break;
	case 0x21: HL = rd16(Z.pc); Z.pc += 2; break;   case 0x31: Z.sp = rd16(Z.pc); Z.pc += 2; break;
	case 0x02: wr(BC, A); break;    case 0x12: wr(DE, A); break;
	case 0x0A: A = rd(BC); break;   case 0x1A: A = rd(DE); break;
	case 0x22: v = rd16(Z.pc); Z.pc += 2; wr16(v, HL); break;
	case 0x2A: v = rd16(Z.pc); Z.pc += 2; HL = rd16(v); break;
	case 0x32: v = rd16(Z.pc); Z.pc += 2; wr(v, A); break;
	case 0x3A: v = rd16(Z.pc); Z.pc += 2; A = rd(v); break;
	case 0x03: BC++; break; case 0x13: DE++; break; case 0x23: HL++; break; case 0x33: Z.sp++; break;
	case 0x0B: BC--; break; case 0x1B: DE--; break; case 0x2B: HL--; break; case 0x3B: Z.sp--; break;
	case 0x09: HL = add16(HL, BC); break;   case 0x19: HL = add16(HL, DE); break;
	case 0x29: HL = add16(HL, HL); break;   case 0x39: HL = add16(HL, Z.sp); break;
	case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C: put(op >> 3, inc8(get(op >> 3))); break;
	case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D: put(op >> 3, dec8(get(op >> 3))); break;
	case 0x06: case 0x0E: case 0x16: case 0x1E: case 0x26: case 0x2E: case 0x36: case 0x3E: v = rd(Z.pc++); put(op >> 3, v); break;
	case 0x07: v = A >> 7; A = A << 1 | v; F = (F & (SF | ZF | PF)) | (A & (XF | YF)) | v; break;
	case 0x0F: v = A & 1; A = A >> 1 | v << 7; F = (F & (SF | ZF | PF)) | (A & (XF | YF)) | v; break;
	case 0x17: v = A >> 7; A = A << 1 | (F & 1); F = (F & (SF | ZF | PF)) | (A & (XF | YF)) | v; break;
	case 0x1F: v = A & 1; A = A >> 1 | (F & 1) << 7; F = (F & (SF | ZF | PF)) | (A & (XF | YF)) | v; break;
	case 0x27: daa(); break;
	case 0x2F: A = ~A; F = (F & (SF | ZF | PF | CF)) | HF | NF | (A & (XF | YF)); break;
	case 0x37: F = (F & (SF | ZF | PF)) | CF | (A & (XF | YF)); break;
	case 0x3F: F = (F & (SF | ZF | PF)) | (F & CF ? HF : CF) | (A & (XF | YF)); break;
	case 0x08: v = A << 8 | F; A = Z.af2 >> 8; F = Z.af2; Z.af2 = v; break;
	case 0x10: v = rd(Z.pc++); if (--B) { Z.pc += (s8)v; n = 13; } break;
	case 0x18: v = rd(Z.pc++); Z.pc += (s8)v; break;
	case 0x20: case 0x28: case 0x30: case 0x38: v = rd(Z.pc++); if (cond(op >> 3 & 3)) { Z.pc += (s8)v; n = 12; } break;
	case 0x76: Z.halted = 1; break;
	case 0x40 ... 0x75: case 0x77 ... 0x7F: put(op >> 3 & 7, get(op & 7)); break;
	case 0x80 ... 0xBF: alu(op >> 3 & 7, get(op & 7)); break;
	case 0xC6: case 0xCE: case 0xD6: case 0xDE: case 0xE6: case 0xEE: case 0xF6: case 0xFE: v = rd(Z.pc++); alu(op >> 3 & 7, v); break;
	case 0xC0: case 0xC8: case 0xD0: case 0xD8: case 0xE0: case 0xE8: case 0xF0: case 0xF8: if (cond(op >> 3 & 7)) { Z.pc = pop(); n = 11; } break;
	case 0xC2: case 0xCA: case 0xD2: case 0xDA: case 0xE2: case 0xEA: case 0xF2: case 0xFA: v = rd16(Z.pc); Z.pc += 2; if (cond(op >> 3 & 7)) Z.pc = v; break;
	case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xE4: case 0xEC: case 0xF4: case 0xFC: v = rd16(Z.pc); Z.pc += 2; if (cond(op >> 3 & 7)) { push(Z.pc); Z.pc = v; n = 17; } break;
	case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF: push(Z.pc); Z.pc = op & 0x38; break;
	case 0xC1: BC = pop(); break; case 0xD1: DE = pop(); break; case 0xE1: HL = pop(); break; case 0xF1: v = pop(); A = v >> 8; F = v; break;
	case 0xC5: push(BC); break;   case 0xD5: push(DE); break;   case 0xE5: push(HL); break;   case 0xF5: push(A << 8 | F); break;
	case 0xC3: Z.pc = rd16(Z.pc); break;
	case 0xC9: Z.pc = pop(); break;
	case 0xCD: v = rd16(Z.pc); Z.pc += 2; push(Z.pc); Z.pc = v; break;
	case 0xCB: op = rd(Z.pc++); Z.r++; bits(op, 0, 0); n = (op & 7) == 6 ? op >> 6 == 1 ? 12 : 15 : 8; break;
	case 0xD3: Z.pc++; break;     case 0xDB: Z.pc++; A = 0xFF; break;
	case 0xD9: v = BC; BC = Z.bc2; Z.bc2 = v; v = DE; DE = Z.de2; Z.de2 = v; v = HL; HL = Z.hl2; Z.hl2 = v; break;
	case 0xE3: v = rd16(Z.sp); wr16(Z.sp, HL); HL = v; break;
	case 0xE9: Z.pc = HL; break;
	case 0xEB: v = DE; DE = HL; HL = v; break;
	case 0xF3: Z.iff1 = Z.iff2 = 0; break;
	case 0xFB: Z.iff1 = Z.iff2 = 1; Z.after_ei = 1; break;
	case 0xF9: Z.sp = HL; break;
	case 0xED: return ed();
	case 0xDD: return indexed(&Z.ix.w);
	case 0xFD: return indexed(&Z.iy.w);
	}
	return n;
}
/* The same once more for speed: the registers used most are local here, and rare instructions are left to step(). Loops
 * that find everything as it was the time before wait for something: their time is taken at once. */
#undef A
#undef F
#define A a
#define F f
#define PC (u32)(ip - ram)
#define SPILL (Z.a = a, Z.f = f, Z.pc = PC, Z.r += (rl - left) >> 2, rl = left, Z.left = left)      /* R counts roughly */
#define FILL (a = Z.a, f = Z.f, left = rl = Z.left, ip = ram + (Z.pc & 0x1FFF))
#define RD(at) ({ u32 t_ = (at) & 0xFFFF; t_ < 0x4000 ? ram[t_ & 0x1FFF] : ({ Z.left = left; u32 r_ = z80_read(t_); left = Z.left; r_; }); })
#define WR(at, x) do { u32 t_ = (at) & 0xFFFF, x_ = (x) & 255; events++; if (t_ < 0x4000) ram[t_ & 0x1FFF] = x_; else { Z.left = left; z80_write(t_, x_); left = Z.left; } } while (0)
#define NEXT (*ip++)
#define NEXT16(v) (v = ip[0] | ip[1] << 8, ip += 2)
#define PUSH(x) do { u32 y_ = (x); Z.sp -= 2; WR(Z.sp, y_); WR(Z.sp + 1, y_ >> 8); } while (0)
#define POP(v) do { v = RD(Z.sp); v |= RD(Z.sp + 1) << 8; Z.sp += 2; } while (0)
#define ADD(x, c) do { u32 x_ = (x), r_ = a + x_ + (c); f = sz[r_ & 255] | (r_ >> 8 & 1) | ((a ^ x_ ^ r_) & HF) | (((a ^ r_) & (x_ ^ r_)) >> 5 & PF); a = r_ & 255; } while (0)
#define SUB(x, c) do { u32 x_ = (x), r_ = a - x_ - (c); f = sz[r_ & 255] | (r_ >> 8 & 1) | NF | ((a ^ x_ ^ r_) & HF) | (((a ^ x_) & (a ^ r_)) >> 5 & PF); a = r_ & 255; } while (0)
#define CP(x) do { u32 x_ = (x), r_ = a - x_; f = (sz[r_ & 255] & (SF | ZF)) | (x_ & (XF | YF)) | (r_ >> 8 & 1) | NF | ((a ^ x_ ^ r_) & HF) | (((a ^ x_) & (a ^ r_)) >> 5 & PF); } while (0)
#define AND(x) (a &= (x), f = szp[a] | HF)
#define OR(x) (a |= (x), f = szp[a])
#define XOR(x) (a ^= (x), f = szp[a])
#define INC(v) do { v = (v + 1) & 255; f = (f & CF) | sz[v] | (v == 0x80 ? PF : 0) | (v & 15 ? 0 : HF); } while (0)
#define DEC(v) do { v = (v - 1) & 255; f = (f & CF) | sz[v] | NF | (v == 0x7F ? PF : 0) | ((v & 15) == 15 ? HF : 0); } while (0)
#define GO(to) do { u32 g_ = (to); if (g_ >= 0x4000) { far = g_; goto away; } ip = ram + (g_ & 0x1FFF); } while (0)
#define JUMP(to) do { u32 j_ = (to), h_ = PC - j_; GO(j_); if (h_ < 32) goto again; } while (0)
#define JR(v) do { s32 d_ = (s8)(v); ip += d_; if (PC >= 0x2000) GO(PC & 0xFFFF); if ((u32)-d_ < 32) goto again; } while (0)
static const u8 place[8] = { offsetof(Z80, bc.b.h), offsetof(Z80, bc.b.l), offsetof(Z80, de.b.h), offsetof(Z80, de.b.l), offsetof(Z80, hl.b.h), offsetof(Z80, hl.b.l), 0, 0 };
#define REG(r) ((u8 *)&Z)[place[r]]
int z80_run(int cycles) {
	u8 *const ram = z80_ram; const u8 *ip; u32 a, f, far; int left, rl, v0;
	u32 events = 0, seen = ~0u, wpc = 0, waf = 0, wbc = 0, wde = 0, whl = 0, wsp = 0, wxy = 0; int wleft = 0;
	Z.left += cycles; Z.quiet = 0x7FFFFFFF;
	ram[0x2000] = ram[0x2001] = ram[0x2002] = 0x76; if ((far = Z.pc) >= 0x4000) { a = Z.a; f = Z.f; left = rl = Z.left; goto away; }      /* the end of the memory: see HALT */
	FILL;
loop:
	while (left > 0) {
		if (Z.irq && Z.iff1 && !Z.after_ei) {
			Z.halted = 0; Z.iff1 = Z.iff2 = 0; PUSH(PC); Z.irq = 0;
			left -= 13; SPILL; GO(Z.im == 2 ? rd16(Z.i << 8 | 0xFF) : 0x38);
		}
		if (Z.after_ei) { Z.after_ei = 0; SPILL; v0 = step(); a = Z.a; f = Z.f; left = rl = Z.left - v0; events++; GO(Z.pc); continue; }      /* one more before an interrupt */
		if (Z.halted) { left = 0; break; }
	more:;
		u32 op = NEXT, v;
		switch (op) {
		case 0x00: left -= 4; break;
		case 0x40: left -= 4;  break;
		case 0x41: left -= 4; B = C; break;
		case 0x42: left -= 4; B = D; break;
		case 0x43: left -= 4; B = E; break;
		case 0x44: left -= 4; B = H; break;
		case 0x45: left -= 4; B = L; break;
		case 0x46: left -= 7; v = RD(HL); B = v; break;
		case 0x47: left -= 4; B = A; break;
		case 0x48: left -= 4; C = B; break;
		case 0x49: left -= 4;  break;
		case 0x4A: left -= 4; C = D; break;
		case 0x4B: left -= 4; C = E; break;
		case 0x4C: left -= 4; C = H; break;
		case 0x4D: left -= 4; C = L; break;
		case 0x4E: left -= 7; v = RD(HL); C = v; break;
		case 0x4F: left -= 4; C = A; break;
		case 0x50: left -= 4; D = B; break;
		case 0x51: left -= 4; D = C; break;
		case 0x52: left -= 4;  break;
		case 0x53: left -= 4; D = E; break;
		case 0x54: left -= 4; D = H; break;
		case 0x55: left -= 4; D = L; break;
		case 0x56: left -= 7; v = RD(HL); D = v; break;
		case 0x57: left -= 4; D = A; break;
		case 0x58: left -= 4; E = B; break;
		case 0x59: left -= 4; E = C; break;
		case 0x5A: left -= 4; E = D; break;
		case 0x5B: left -= 4;  break;
		case 0x5C: left -= 4; E = H; break;
		case 0x5D: left -= 4; E = L; break;
		case 0x5E: left -= 7; v = RD(HL); E = v; break;
		case 0x5F: left -= 4; E = A; break;
		case 0x60: left -= 4; H = B; break;
		case 0x61: left -= 4; H = C; break;
		case 0x62: left -= 4; H = D; break;
		case 0x63: left -= 4; H = E; break;
		case 0x64: left -= 4;  break;
		case 0x65: left -= 4; H = L; break;
		case 0x66: left -= 7; v = RD(HL); H = v; break;
		case 0x67: left -= 4; H = A; break;
		case 0x68: left -= 4; L = B; break;
		case 0x69: left -= 4; L = C; break;
		case 0x6A: left -= 4; L = D; break;
		case 0x6B: left -= 4; L = E; break;
		case 0x6C: left -= 4; L = H; break;
		case 0x6D: left -= 4;  break;
		case 0x6E: left -= 7; v = RD(HL); L = v; break;
		case 0x6F: left -= 4; L = A; break;
		case 0x70: left -= 7; WR(HL, B); break;
		case 0x71: left -= 7; WR(HL, C); break;
		case 0x72: left -= 7; WR(HL, D); break;
		case 0x73: left -= 7; WR(HL, E); break;
		case 0x74: left -= 7; WR(HL, H); break;
		case 0x75: left -= 7; WR(HL, L); break;
		case 0x77: left -= 7; WR(HL, A); break;
		case 0x78: left -= 4; A = B; break;
		case 0x79: left -= 4; A = C; break;
		case 0x7A: left -= 4; A = D; break;
		case 0x7B: left -= 4; A = E; break;
		case 0x7C: left -= 4; A = H; break;
		case 0x7D: left -= 4; A = L; break;
		case 0x7E: left -= 7; v = RD(HL); A = v; break;
		case 0x7F: left -= 4;  break;
		case 0x80: left -= 4; ADD(B, 0); break;
		case 0x81: left -= 4; ADD(C, 0); break;
		case 0x82: left -= 4; ADD(D, 0); break;
		case 0x83: left -= 4; ADD(E, 0); break;
		case 0x84: left -= 4; ADD(H, 0); break;
		case 0x85: left -= 4; ADD(L, 0); break;
		case 0x86: left -= 7; v = RD(HL); ADD(v, 0); break;
		case 0x87: left -= 4; ADD(A, 0); break;
		case 0xC6: left -= 7; v = NEXT; ADD(v, 0); break;
		case 0x88: left -= 4; ADD(B, F & 1); break;
		case 0x89: left -= 4; ADD(C, F & 1); break;
		case 0x8A: left -= 4; ADD(D, F & 1); break;
		case 0x8B: left -= 4; ADD(E, F & 1); break;
		case 0x8C: left -= 4; ADD(H, F & 1); break;
		case 0x8D: left -= 4; ADD(L, F & 1); break;
		case 0x8E: left -= 7; v = RD(HL); ADD(v, F & 1); break;
		case 0x8F: left -= 4; ADD(A, F & 1); break;
		case 0xCE: left -= 7; v = NEXT; ADD(v, F & 1); break;
		case 0x90: left -= 4; SUB(B, 0); break;
		case 0x91: left -= 4; SUB(C, 0); break;
		case 0x92: left -= 4; SUB(D, 0); break;
		case 0x93: left -= 4; SUB(E, 0); break;
		case 0x94: left -= 4; SUB(H, 0); break;
		case 0x95: left -= 4; SUB(L, 0); break;
		case 0x96: left -= 7; v = RD(HL); SUB(v, 0); break;
		case 0x97: left -= 4; SUB(A, 0); break;
		case 0xD6: left -= 7; v = NEXT; SUB(v, 0); break;
		case 0x98: left -= 4; SUB(B, F & 1); break;
		case 0x99: left -= 4; SUB(C, F & 1); break;
		case 0x9A: left -= 4; SUB(D, F & 1); break;
		case 0x9B: left -= 4; SUB(E, F & 1); break;
		case 0x9C: left -= 4; SUB(H, F & 1); break;
		case 0x9D: left -= 4; SUB(L, F & 1); break;
		case 0x9E: left -= 7; v = RD(HL); SUB(v, F & 1); break;
		case 0x9F: left -= 4; SUB(A, F & 1); break;
		case 0xDE: left -= 7; v = NEXT; SUB(v, F & 1); break;
		case 0xA0: left -= 4; AND(B); break;
		case 0xA1: left -= 4; AND(C); break;
		case 0xA2: left -= 4; AND(D); break;
		case 0xA3: left -= 4; AND(E); break;
		case 0xA4: left -= 4; AND(H); break;
		case 0xA5: left -= 4; AND(L); break;
		case 0xA6: left -= 7; v = RD(HL); AND(v); break;
		case 0xA7: left -= 4; AND(A); break;
		case 0xE6: left -= 7; v = NEXT; AND(v); break;
		case 0xA8: left -= 4; XOR(B); break;
		case 0xA9: left -= 4; XOR(C); break;
		case 0xAA: left -= 4; XOR(D); break;
		case 0xAB: left -= 4; XOR(E); break;
		case 0xAC: left -= 4; XOR(H); break;
		case 0xAD: left -= 4; XOR(L); break;
		case 0xAE: left -= 7; v = RD(HL); XOR(v); break;
		case 0xAF: left -= 4; XOR(A); break;
		case 0xEE: left -= 7; v = NEXT; XOR(v); break;
		case 0xB0: left -= 4; OR(B); break;
		case 0xB1: left -= 4; OR(C); break;
		case 0xB2: left -= 4; OR(D); break;
		case 0xB3: left -= 4; OR(E); break;
		case 0xB4: left -= 4; OR(H); break;
		case 0xB5: left -= 4; OR(L); break;
		case 0xB6: left -= 7; v = RD(HL); OR(v); break;
		case 0xB7: left -= 4; OR(A); break;
		case 0xF6: left -= 7; v = NEXT; OR(v); break;
		case 0xB8: left -= 4; CP(B); break;
		case 0xB9: left -= 4; CP(C); break;
		case 0xBA: left -= 4; CP(D); break;
		case 0xBB: left -= 4; CP(E); break;
		case 0xBC: left -= 4; CP(H); break;
		case 0xBD: left -= 4; CP(L); break;
		case 0xBE: left -= 7; v = RD(HL); CP(v); break;
		case 0xBF: left -= 4; CP(A); break;
		case 0xFE: left -= 7; v = NEXT; CP(v); break;
		case 0x04: left -= 4; v = B; INC(v); B = v; break; case 0x05: left -= 4; v = B; DEC(v); B = v; break; case 0x06: left -= 7; v = NEXT; B = v; break;
		case 0x0C: left -= 4; v = C; INC(v); C = v; break; case 0x0D: left -= 4; v = C; DEC(v); C = v; break; case 0x0E: left -= 7; v = NEXT; C = v; break;
		case 0x14: left -= 4; v = D; INC(v); D = v; break; case 0x15: left -= 4; v = D; DEC(v); D = v; break; case 0x16: left -= 7; v = NEXT; D = v; break;
		case 0x1C: left -= 4; v = E; INC(v); E = v; break; case 0x1D: left -= 4; v = E; DEC(v); E = v; break; case 0x1E: left -= 7; v = NEXT; E = v; break;
		case 0x24: left -= 4; v = H; INC(v); H = v; break; case 0x25: left -= 4; v = H; DEC(v); H = v; break; case 0x26: left -= 7; v = NEXT; H = v; break;
		case 0x2C: left -= 4; v = L; INC(v); L = v; break; case 0x2D: left -= 4; v = L; DEC(v); L = v; break; case 0x2E: left -= 7; v = NEXT; L = v; break;
		case 0x34: left -= 11; v = RD(HL); INC(v); WR(HL, v); break; case 0x35: left -= 11; v = RD(HL); DEC(v); WR(HL, v); break; case 0x36: left -= 10; v = NEXT; WR(HL, v); break;
		case 0x3C: left -= 4; v = A; INC(v); A = v; break; case 0x3D: left -= 4; v = A; DEC(v); A = v; break; case 0x3E: left -= 7; v = NEXT; A = v; break;
		case 0x20: left -= 7; v = NEXT; if (!(F & ZF)) { left -= 5; JR(v); } break;
		case 0x28: left -= 7; v = NEXT; if (F & ZF) { left -= 5; JR(v); } break;
		case 0x30: left -= 7; v = NEXT; if (!(F & CF)) { left -= 5; JR(v); } break;
		case 0x38: left -= 7; v = NEXT; if (F & CF) { left -= 5; JR(v); } break;
		case 0xC0: left -= 5; if (!(F & ZF)) { left -= 6; POP(v); GO(v); } break; case 0xC2: left -= 10; NEXT16(v); if (!(F & ZF)) JUMP(v); break; case 0xC4: left -= 10; NEXT16(v); if (!(F & ZF)) { left -= 7; PUSH(PC); GO(v); } break; case 0xC7: left -= 11; PUSH(PC); GO(0x00); break;
		case 0xC8: left -= 5; if (F & ZF) { left -= 6; POP(v); GO(v); } break; case 0xCA: left -= 10; NEXT16(v); if (F & ZF) JUMP(v); break; case 0xCC: left -= 10; NEXT16(v); if (F & ZF) { left -= 7; PUSH(PC); GO(v); } break; case 0xCF: left -= 11; PUSH(PC); GO(0x08); break;
		case 0xD0: left -= 5; if (!(F & CF)) { left -= 6; POP(v); GO(v); } break; case 0xD2: left -= 10; NEXT16(v); if (!(F & CF)) JUMP(v); break; case 0xD4: left -= 10; NEXT16(v); if (!(F & CF)) { left -= 7; PUSH(PC); GO(v); } break; case 0xD7: left -= 11; PUSH(PC); GO(0x10); break;
		case 0xD8: left -= 5; if (F & CF) { left -= 6; POP(v); GO(v); } break; case 0xDA: left -= 10; NEXT16(v); if (F & CF) JUMP(v); break; case 0xDC: left -= 10; NEXT16(v); if (F & CF) { left -= 7; PUSH(PC); GO(v); } break; case 0xDF: left -= 11; PUSH(PC); GO(0x18); break;
		case 0xE0: left -= 5; if (!(F & PF)) { left -= 6; POP(v); GO(v); } break; case 0xE2: left -= 10; NEXT16(v); if (!(F & PF)) JUMP(v); break; case 0xE4: left -= 10; NEXT16(v); if (!(F & PF)) { left -= 7; PUSH(PC); GO(v); } break; case 0xE7: left -= 11; PUSH(PC); GO(0x20); break;
		case 0xE8: left -= 5; if (F & PF) { left -= 6; POP(v); GO(v); } break; case 0xEA: left -= 10; NEXT16(v); if (F & PF) JUMP(v); break; case 0xEC: left -= 10; NEXT16(v); if (F & PF) { left -= 7; PUSH(PC); GO(v); } break; case 0xEF: left -= 11; PUSH(PC); GO(0x28); break;
		case 0xF0: left -= 5; if (!(F & SF)) { left -= 6; POP(v); GO(v); } break; case 0xF2: left -= 10; NEXT16(v); if (!(F & SF)) JUMP(v); break; case 0xF4: left -= 10; NEXT16(v); if (!(F & SF)) { left -= 7; PUSH(PC); GO(v); } break; case 0xF7: left -= 11; PUSH(PC); GO(0x30); break;
		case 0xF8: left -= 5; if (F & SF) { left -= 6; POP(v); GO(v); } break; case 0xFA: left -= 10; NEXT16(v); if (F & SF) JUMP(v); break; case 0xFC: left -= 10; NEXT16(v); if (F & SF) { left -= 7; PUSH(PC); GO(v); } break; case 0xFF: left -= 11; PUSH(PC); GO(0x38); break;
		case 0x01: left -= 10; NEXT16(v); BC = v; break; case 0x03: left -= 6; BC++; break; case 0x0B: left -= 6; BC--; break; case 0x09: left -= 11; SPILL; HL = add16(HL, BC); F = Z.f; break;
		case 0xC1: left -= 10; POP(v); BC = v; break; case 0xC5: left -= 11; PUSH(BC); break;
		case 0x11: left -= 10; NEXT16(v); DE = v; break; case 0x13: left -= 6; DE++; break; case 0x1B: left -= 6; DE--; break; case 0x19: left -= 11; SPILL; HL = add16(HL, DE); F = Z.f; break;
		case 0xD1: left -= 10; POP(v); DE = v; break; case 0xD5: left -= 11; PUSH(DE); break;
		case 0x21: left -= 10; NEXT16(v); HL = v; break; case 0x23: left -= 6; HL++; break; case 0x2B: left -= 6; HL--; break; case 0x29: left -= 11; SPILL; HL = add16(HL, HL); F = Z.f; break;
		case 0xE1: left -= 10; POP(v); HL = v; break; case 0xE5: left -= 11; PUSH(HL); break;
		case 0x31: left -= 10; NEXT16(v); Z.sp = v; break; case 0x33: left -= 6; Z.sp++; break; case 0x3B: left -= 6; Z.sp--; break; case 0x39: left -= 11; SPILL; HL = add16(HL, Z.sp); F = Z.f; break;
		case 0x02: left -= 7; WR(BC, a); break;    case 0x12: left -= 7; WR(DE, a); break;
		case 0x0A: left -= 7; a = RD(BC); break;   case 0x1A: left -= 7; a = RD(DE); break;
		case 0x22: left -= 16; { u32 t; NEXT16(t); v = HL; WR(t, v); WR(t + 1, v >> 8); break; }
		case 0x2A: left -= 16; { u32 t; NEXT16(t); v = RD(t); v |= RD(t + 1) << 8; HL = v; break; }
		case 0x32: left -= 13; NEXT16(v); WR(v, a); break;
		case 0x3A: left -= 13; NEXT16(v); a = RD(v); break;
		case 0x07: left -= 4; v = a >> 7; a = (a << 1 | v) & 255; f = (f & (SF | ZF | PF)) | (a & (XF | YF)) | v; break;
		case 0x0F: left -= 4; v = a & 1; a = a >> 1 | v << 7; f = (f & (SF | ZF | PF)) | (a & (XF | YF)) | v; break;
		case 0x17: left -= 4; v = a >> 7; a = (a << 1 | (f & 1)) & 255; f = (f & (SF | ZF | PF)) | (a & (XF | YF)) | v; break;
		case 0x1F: left -= 4; v = a & 1; a = a >> 1 | (f & 1) << 7; f = (f & (SF | ZF | PF)) | (a & (XF | YF)) | v; break;
		case 0x10: left -= 8; v = NEXT; if (--B) { left -= 5; JR(v); } break;
		case 0x18: left -= 12; v = NEXT; JR(v); break;
		case 0xC3: left -= 10; NEXT16(v); JUMP(v); break;
		case 0xC9: left -= 10; POP(v); GO(v); break;
		case 0xCD: left -= 17; NEXT16(v); PUSH(PC); GO(v); break;
		case 0xF1: left -= 10; POP(v); a = v >> 8; f = v & 255; break;
		case 0xF5: left -= 11; PUSH(a << 8 | f); break;
		case 0xD9: left -= 4; v = BC; BC = Z.bc2; Z.bc2 = v; v = DE; DE = Z.de2; Z.de2 = v; v = HL; HL = Z.hl2; Z.hl2 = v; events++; break;
		case 0x08: left -= 4; v = a << 8 | f; a = Z.af2 >> 8; f = Z.af2 & 255; Z.af2 = v; events++; break;
		case 0xEB: left -= 4; v = DE; DE = HL; HL = v; break;
		case 0x76: if (PC > 0x2000) { ip -= 0x2001; break; } left -= 4; Z.halted = 1; continue;
		case 0xF3: left -= 4; Z.iff1 = Z.iff2 = 0; break;
		case 0xFB: left -= 4; Z.iff1 = Z.iff2 = 1; if (Z.irq || left <= 0) { Z.after_ei = 1; events++; continue; } break;      /* else nobody asks during the next one */
		case 0xCB: {
			u32 k = NEXT, r = k & 7, n = k >> 3 & 7; left -= 8;
			if (r == 7) v = a; else if (r != 6) v = REG(r); else { left -= k >> 6 == 1 ? 4 : 7; v = RD(HL); }
			switch (k >> 6) {
			case 0: Z.f = f; v = rot(n, v); f = Z.f; break;
			case 1: { u32 t = v & 1 << n; f = (f & CF) | HF | (t ? t & SF : ZF | PF) | (v & (XF | YF)); goto done; }
			case 2: v &= ~(1 << n); break;
			case 3: v |= 1 << n;
			}
			if (r == 7) a = v; else if (r != 6) REG(r) = v; else WR(HL, v);
			break; }
		case 0xDD: case 0xFD: {
			u32 k = ip[0], at = (op == 0xDD ? Z.ix.w : Z.iy.w) + (s8)ip[1];
			if (k != 0x76 && (k & 0xC7) == 0x46) { ip += 2; left -= 19; k = k >> 3 & 7; v = RD(at); if (k == 7) a = v; else REG(k) = v; break; }
			if (k != 0x76 && (k & 0xF8) == 0x70) { ip += 2; left -= 19; k &= 7; v = k == 7 ? a : REG(k); WR(at, v); break; }
			u16 *x = op == 0xDD ? &Z.ix.w : &Z.iy.w;
			if (k == 0xCB && ((ip[2] & 7) == 6 || ip[2] >> 6 == 1)) {
				u32 o = ip[2], n = o >> 3 & 7; ip += 3; left -= 23; v = RD(at);
				switch (o >> 6) {
				case 0: Z.f = f; v = rot(n, v); f = Z.f; break;
				case 1: { left += 3; u32 t = v & 1 << n; f = (f & CF) | HF | (t ? t & SF : ZF | PF) | (at >> 8 & (XF | YF)); goto done; }
				case 2: v &= ~(1 << n); break;
				case 3: v |= 1 << n;
				}
				WR(at, v); break; }
			switch (k) {
			case 0x09: case 0x19: ip++; left -= 15; Z.f = f; *x = add16(*x, k == 9 ? BC : DE); f = Z.f; goto done;
			case 0x21: *x = ip[1] | ip[2] << 8; ip += 3; left -= 14; goto done;
			case 0x23: ++*x; ip++; left -= 10; goto done;
			case 0xE1: ip++; left -= 14; POP(v); *x = v; goto done;
			case 0xE5: ip++; left -= 15; PUSH(*x); goto done;
			case 0x34: ip += 2; left -= 23; v = RD(at); INC(v); WR(at, v); goto done;
			case 0x35: ip += 2; left -= 23; v = RD(at); DEC(v); WR(at, v); goto done;
			case 0x36: v = ip[2]; ip += 3; left -= 19; WR(at, v); goto done;
			}
			if ((k & 0xC7) == 0x86) { ip += 2; left -= 19; v = RD(at); Z.a = a; Z.f = f; alu(k >> 3 & 7, v); a = Z.a; f = Z.f; break; }
			goto rare; }
		case 0x27: case 0x2F: case 0x37: case 0x3F: case 0xD3: case 0xDB: case 0xE3: case 0xE9: case 0xED: case 0xF9:
		rare: ip--; events++; SPILL; v = step(); a = Z.a; f = Z.f; left = rl = Z.left - v; GO(Z.pc); continue;
		default: __builtin_unreachable();
		}
	done:
		if (left > 0) goto more;
		break;
	again:
		if (seen == events && wpc == PC && waf == (Z.iff1 << 16 | a << 8 | f) && wbc == BC && wde == DE && whl == HL && wsp == Z.sp && wxy == (Z.ix.w << 16 | Z.iy.w)) {
			int by = wleft - left, n = left; if (Z.quiet < n) n = Z.quiet; if (n > by && by > 0) left -= n / by * by;
			Z.quiet = 0x7FFFFFFF;
		}
		seen = events; wpc = PC; waf = Z.iff1 << 16 | a << 8 | f; wbc = BC; wde = DE; whl = HL; wsp = Z.sp; wxy = Z.ix.w << 16 | Z.iy.w; wleft = left;
	}
	SPILL; return -left;
away:                                             /* a program that is not in the memory of the Z80 */
	Z.a = a; Z.f = f; Z.pc = far; Z.left = left; events++;
	while (Z.left > 0 && Z.pc >= 0x4000) {
		if (Z.irq && Z.iff1 && !Z.after_ei) { Z.halted = 0; Z.iff1 = Z.iff2 = 0; push(Z.pc); Z.irq = 0; Z.pc = Z.im == 2 ? rd16(Z.i << 8 | 0xFF) : 0x38; Z.left -= 13; if (Z.pc < 0x4000) { FILL; goto more; } }
		if (Z.halted) break;
		Z.after_ei = 0; Z.left -= step();
	}
	if (Z.pc >= 0x4000) { if (Z.halted && Z.left > 0) Z.left = 0; return -Z.left; }
	FILL; goto loop;
}
