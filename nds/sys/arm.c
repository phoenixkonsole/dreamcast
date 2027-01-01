/* The ARM946E and the ARM7TDMI: every instruction in C. The PC runs programs with it, the Dreamcast only what is rare (jit.c).
 * Instructions of 16 bits are turned into their twins of 32 bits first.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "nds.h"
Cpu arm9 = { .nine = 1 }, arm7;

static int bank_of(u32 m) { switch (m & 31) { case 0x11: return 1; case 0x12: return 2; case 0x13: return 3; case 0x17: return 4; case 0x1B: return 5; } return 0; }
void mode_set(Cpu *c, u32 m) {
	int a = bank_of(c->mode), b = bank_of(m); m = (m & 15) | 16;
	if (a != b) {
		c->r13[a] = c->r[13]; c->r14[a] = c->r[14]; c->r[13] = c->r13[b]; c->r[14] = c->r14[b];
		if (a == 1 || b == 1) { memcpy(c->fiq[a == 1], c->r + 8, 20); memcpy(c->r + 8, c->fiq[b == 1], 20); }
	}
	c->mode = m;
}
u32 cpsr_get(Cpu *c) { return (c->fn & 0x80000000) | (u32)!c->fz << 30 | (c->fc & 1) << 29 | (c->fv & 1) << 28 | c->q << 27 | c->irq_off << 7 | c->thumb << 5 | c->mode; }
void cpsr_set(Cpu *c, u32 v, u32 mask) {
	if (mask & 0xFF000000) { c->fn = v; c->fz = ~v & 0x40000000; c->fc = v >> 29 & 1; c->fv = v >> 28 & 1; c->q = v >> 27 & 1; }
	if (mask & 0xFF && c->mode != 16) { mode_set(c, v & 31); c->irq_off = v >> 7 & 1; irq_check(c); }
}
static u32 *spsr_of(Cpu *c) { return &c->spsr[bank_of(c->mode)]; }
void cpu_back(Cpu *c) { u32 s = *spsr_of(c); u32 m = c->mode; c->mode = 31; cpsr_set(c, s, 0xFF000000); c->mode = m; mode_set(c, s & 31); c->irq_off = s >> 7 & 1; c->thumb = s >> 5 & 1; irq_check(c); }
void cpu_irq(Cpu *c) {
	u32 s = cpsr_get(c), pc = c->r[15]; mode_set(c, 0x12); c->spsr[2] = s; c->r[14] = pc + 4; c->thumb = 0; c->irq_off = 1;
	c->r[15] = (c->nine && c->control & 0x2000 ? 0xFFFF0000 : 0) + 0x18; c->halted = 0;
}
void cpu_end_slice(Cpu *c) { if (c->left > 0) { c->budget -= c->left; c->left = 0; } }

u32 thumb_to_arm(u32 op) {
	u32 d = op & 7, s = op >> 3 & 7, n = op >> 6 & 7, i5 = op >> 6 & 31, d8 = op >> 8 & 7, i8 = op & 255;
	switch (op >> 11) {
	case 0: case 1: case 2: return 0xE1B00000 | d << 12 | i5 << 7 | (op >> 11) << 5 | s;
	case 3: return (op & 0x400 ? 0xE2000000 : 0xE0000000) | (op & 0x200 ? 0x500000 : 0x900000) | s << 16 | d << 12 | n;
	case 4: return 0xE3B00000 | d8 << 12 | i8;
	case 5: return 0xE3500000 | d8 << 16 | i8;
	case 6: return 0xE2900000 | d8 << 16 | d8 << 12 | i8;
	case 7: return 0xE2500000 | d8 << 16 | d8 << 12 | i8;
	case 8:
		if (op & 0x400) {
			u32 rd = d | (op >> 4 & 8), rm = op >> 3 & 15;
			switch (op >> 8 & 3) {
			case 0: return 0xE0800000 | rd << 16 | rd << 12 | rm;
			case 1: return 0xE1500000 | rd << 16 | rm;
			case 2: return 0xE1A00000 | rd << 12 | rm;
			default: return (op & 0x80 ? 0xE12FFF30 : 0xE12FFF10) | rm;
			}
		}
		switch (op >> 6 & 15) {
		case 0: return 0xE0100000 | d << 16 | d << 12 | s;
		case 1: return 0xE0300000 | d << 16 | d << 12 | s;
		case 2: return 0xE1B00010 | d << 12 | s << 8 | d;
		case 3: return 0xE1B00030 | d << 12 | s << 8 | d;
		case 4: return 0xE1B00050 | d << 12 | s << 8 | d;
		case 5: return 0xE0B00000 | d << 16 | d << 12 | s;
		case 6: return 0xE0D00000 | d << 16 | d << 12 | s;
		case 7: return 0xE1B00070 | d << 12 | s << 8 | d;
		case 8: return 0xE1100000 | d << 16 | s;
		case 9: return 0xE2700000 | s << 16 | d << 12;
		case 10: return 0xE1500000 | d << 16 | s;
		case 11: return 0xE1700000 | d << 16 | s;
		case 12: return 0xE1900000 | d << 16 | d << 12 | s;
		case 13: return 0xE0100090 | d << 16 | d << 8 | s;
		case 14: return 0xE1D00000 | d << 16 | d << 12 | s;
		default: return 0xE1F00000 | d << 12 | s;
		}
	case 9: return 0xE59F0000 | d8 << 12 | i8 << 2;
	case 10: case 11: {                             /* with a register: str strh strb ldsb ldr ldrh ldrb ldsh */
		static const u32 k[8] = { 0xE7800000, 0xE18000B0, 0xE7C00000, 0xE19000D0, 0xE7900000, 0xE19000B0, 0xE7D00000, 0xE19000F0 };
		return k[op >> 9 & 7] | s << 16 | d << 12 | n; }
	case 12: return 0xE5800000 | s << 16 | d << 12 | i5 << 2;
	case 13: return 0xE5900000 | s << 16 | d << 12 | i5 << 2;
	case 14: return 0xE5C00000 | s << 16 | d << 12 | i5;
	case 15: return 0xE5D00000 | s << 16 | d << 12 | i5;
	case 16: return 0xE1C000B0 | s << 16 | d << 12 | (i5 >> 3) << 8 | (i5 & 7) << 1;
	case 17: return 0xE1D000B0 | s << 16 | d << 12 | (i5 >> 3) << 8 | (i5 & 7) << 1;
	case 18: return 0xE58D0000 | d8 << 12 | i8 << 2;
	case 19: return 0xE59D0000 | d8 << 12 | i8 << 2;
	case 20: return 0xE28F0F00 | d8 << 12 | i8;
	case 21: return 0xE28D0F00 | d8 << 12 | i8;
	case 22: case 23:
		if ((op & 0xFF00) == 0xB000) return (op & 0x80 ? 0xE24DDF00 : 0xE28DDF00) | (op & 127);
		if ((op & 0xFE00) == 0xB400) return 0xE92D0000 | i8 | (op & 0x100) << 6;
		if ((op & 0xFE00) == 0xBC00) return 0xE8BD0000 | i8 | (op & 0x100) << 7;
		if ((op & 0xFF00) == 0xBE00) return 0xE1200070;
		return 0xE7F000F0;
	case 24: return 0xE8A00000 | d8 << 16 | i8;
	case 25: return (i8 >> d8 & 1 ? 0xE8900000 : 0xE8B00000) | d8 << 16 | i8;
	case 26: case 27:
		if ((op & 0xF00) == 0xF00) return 0xEF000000 | i8 << 16;
		if ((op & 0xF00) == 0xE00) return 0xE7F000F0;
		return 0xF0000000 | (op >> 8 & 15) << 8 | i8;
	case 28: return 0xF1000000 | (op & 2047);
	case 29: return 0xF3000800 | (op & 2047);
	case 30: return 0xF2000000 | (op & 2047);
	default: return 0xF3000000 | (op & 2047);
	}
}

static inline int cond(Cpu *c, u32 k) {
	int n = c->fn >> 31, z = !c->fz, v = c->fv & 1, cy = c->fc & 1, r;
	switch (k >> 1) { case 0: r = z; break; case 1: r = cy; break; case 2: r = n; break; case 3: r = v; break; case 4: r = cy && !z; break; case 5: r = n == v; break; case 6: r = n == v && !z; break; default: return 1; }
	return r ^ (k & 1);
}
static inline u32 ror(u32 v, int n) { n &= 31; return n ? v >> n | v << (32 - n) : v; }
int arm_cost(u32 op) {                              /* in cycles of this processor; the caches are as good as they usually are */
	u32 k = op >> 25 & 7;
	if (k == 4) return 1 + __builtin_popcount(op & 0xFFFF);
	if (k == 2 || k == 3) return op & 0x100000 ? 2 : 1;
	if (k == 5 || op >> 24 >= 0xF0) return 2;
	if (k == 0 && (op & 0x90) == 0x90) return 2;
	return 1;
}
static void jump(Cpu *c, u32 to) { c->thumb = to & 1; c->r[15] = to & (to & 1 ? ~1u : ~3u); }
static u32 load_word(Cpu *c, u32 a) { return ror(mem_read(c, a & ~3u, 2), (a & 3) * 8); }
static s32 sat(Cpu *c, s64 v) { if (v > 0x7FFFFFFF) { c->q = 1; return 0x7FFFFFFF; } if (v < -0x80000000LL) { c->q = 1; return -0x7FFFFFFF - 1; } return v; }
static u32 cp15_read(Cpu *c, u32 k) {
	switch (k) { case 0x000: return 0x41059461; case 0x001: return 0x0F0D2112; case 0x002: return 0x00140180; case 0x100: return c->control; case 0x910: return c->dtcm_reg; case 0x911: return c->itcm_reg; }
	return 0;
}
static void cp15_write(Cpu *c, u32 k, u32 v) { if (watching != 2 || (k != 0x704 && k != 0x782)) watch_bad = 1;
	switch (k) {
	case 0x100: { u32 was = c->control; c->control = v; if ((was ^ v) & 0x50000) tcm_set(); break; }
	case 0x910: c->dtcm_reg = v; tcm_set(); break;
	case 0x911: c->itcm_reg = v; tcm_set(); break;
	case 0x704: case 0x782: c->halted = 1; cpu_end_slice(c); irq_check(c); break;
	case 0x750: icache_void(); break; case 0x751: code_written(c, v & ~31u, 32); break; case 0x752: icache_void(); break;
	}
}

void arm_one(Cpu *c, u32 op, u32 pc) {
	u32 *r = c->r; const u32 pc8 = pc + (c->thumb ? 4 : 8);
#define REG(n) ((n) == 15 ? pc8 : r[n])
	c->ops++;
	if (op >> 28 == 15) {
		s32 o = (s32)(op << 21) >> 20;
		switch (op >> 24) {
		case T_BCC: if (cond(c, op >> 8 & 15)) r[15] = pc8 + (s8)op * 2; return;
		case T_B: r[15] = pc8 + o; return;
		case T_BL1: r[14] = pc8 + o * 2048; return;
		case T_BL2: { u32 to = r[14] + (op & 2047) * 2; r[14] = (pc + 2) | 1; if (op & 0x800) { c->thumb = 0; to &= ~3u; } r[15] = to; return; }
		case T_BLX: { u32 to = pc + 4 + ((s32)(op << 9) >> 9) * 2; r[14] = (pc + 4) | 1; if (op & 0x800000) { c->thumb = 0; to &= ~3u; } r[15] = to; return; }
		case 0xFA: case 0xFB: r[14] = pc + 4; c->thumb = 1; r[15] = pc8 + ((s32)(op << 8) >> 6) + (op >> 23 & 2); return;
		}
		return;                                     /* pld and what is not there */
	}
	if (op < 0xE0000000 && !cond(c, op >> 28)) return;
	u32 rn = op >> 16 & 15, rd = op >> 12 & 15, rm = op & 15;
	switch (op >> 25 & 7) {
	case 0:
		if ((op & 0x90) == 0x90) {
			if ((op & 0x60) == 0) {
				u32 rs = op >> 8 & 15;
				switch (op >> 20 & 31) {
				case 0: case 1: r[rn] = r[rm] * r[rs]; if (op & 0x100000) c->fn = c->fz = r[rn]; return;
				case 2: case 3: r[rn] = r[rm] * r[rs] + r[rd]; if (op & 0x100000) c->fn = c->fz = r[rn]; return;
				case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15: {
					u64 v = op & 0x400000 ? (u64)((s64)(s32)r[rm] * (s32)r[rs]) : (u64)r[rm] * r[rs]; if (op & 0x200000) v += (u64)r[rn] << 32 | r[rd];
					r[rd] = v; r[rn] = v >> 32; if (op & 0x100000) { c->fn = v >> 32; c->fz = (u32)v | (u32)(v >> 32); } return; }
				case 16: { u32 a = REG(rn), v = load_word(c, a); wr32(c, a, REG(rm)); r[rd] = v; return; }
				case 20: { u32 a = REG(rn), v = rd8(c, a); wr8(c, a, REG(rm)); r[rd] = v; return; }
				}
				return;
			}
			u32 off = op & 0x400000 ? (op >> 4 & 0xF0) | rm : REG(rm), base = REG(rn), a = base + (op & 0x800000 ? off : -off), at = op & 0x1000000 ? a : base;
			int wb = !(op & 0x1000000) || op & 0x200000, k = op >> 5 & 3;
			if (op & 0x100000) {
				if (wb) r[rn] = a;
				u32 v = k == 1 ? rd16(c, at) : k == 2 ? (u32)(s8)rd8(c, at) : (u32)(s16)rd16(c, at);
				if (k == 1 && at & 1 && !c->nine) v = ror(v, 8); if (k == 3 && at & 1 && !c->nine) v = (s32)v >> 8;
				if (rd == 15) jump(c, v); else r[rd] = v;
			} else if (k == 1) { wr16(c, at, REG(rd)); if (wb) r[rn] = a; }
			else if (k == 2) { u32 x = rd32(c, at), y = rd32(c, at + 4); if (wb) r[rn] = a; r[rd] = x; if (rd < 14) r[rd + 1] = y; else jump(c, y); }
			else { wr32(c, at, r[rd]); wr32(c, at + 4, r[(rd + 1) & 15]); if (wb) r[rn] = a; }
			return;
		}
		if ((op & 0x1900000) == 0x1000000) {        /* between the compares without result */
			u32 k = op >> 4 & 15, o = op >> 21 & 3;
			if (k == 0) {
				if (o & 1) { u32 m = (op & 0x80000 ? 0xFF000000 : 0) | (op & 0x10000 ? 0xFF : 0); if (op & 0x400000) { u32 *s = spsr_of(c); *s = (*s & ~m) | (REG(rm) & m); } else cpsr_set(c, REG(rm), m); }
				else r[rd] = op & 0x400000 ? *spsr_of(c) : cpsr_get(c);
				return;
			}
			if (k == 1) { if (o == 1) jump(c, REG(rm)); else if (o == 3) r[rd] = r[rm] ? __builtin_clz(r[rm]) : 32; return; }
			if (k == 3) { u32 to = REG(rm); r[14] = (pc + (c->thumb ? 2 : 4)) | c->thumb; jump(c, to); return; }
			if (k == 5) { s64 a = (s32)r[rm], b = (s32)r[rn]; if (o & 2) b = sat(c, b * 2); r[rd] = sat(c, o & 1 ? a - b : a + b); return; }
			if (k == 7) return;
			if ((k & 9) == 8) {
				s32 y = op & 0x40 ? (s32)r[op >> 8 & 15] >> 16 : (s16)r[op >> 8 & 15], x = op & 0x20 ? (s32)r[rm] >> 16 : (s16)r[rm];
				switch (o) {
				case 0: { s64 v = (s64)(x * y) + (s32)r[rd]; r[rn] = (u32)v; if (v != (s32)v) c->q = 1; return; }
				case 1: { s32 v = ((s64)(s32)r[rm] * y) >> 16; if (op & 0x20) r[rn] = v; else { s64 w = (s64)v + (s32)r[rd]; r[rn] = (u32)w; if (w != (s32)w) c->q = 1; } return; }
				case 2: { u64 v = ((u64)r[rn] << 32 | r[rd]) + (s64)(x * y); r[rd] = v; r[rn] = v >> 32; return; }
				default: r[rn] = x * y; return;
				}
			}
			return;
		}
		/* fall through */
	case 1: {
		u32 b, cy = c->fc & 1, a = REG(rn), s = op & 0x100000, v, old = cy;
		if (op & 0x2000000) {
			if ((op & 0x1900000) == 0x1000000) {
				if ((op >> 21 & 1)) { u32 m = (op & 0x80000 ? 0xFF000000 : 0) | (op & 0x10000 ? 0xFF : 0), x = ror(op & 255, op >> 7 & 30); if (op & 0x400000) { u32 *q = spsr_of(c); *q = (*q & ~m) | (x & m); } else cpsr_set(c, x, m); }
				return;
			}
			int n = op >> 7 & 30; b = ror(op & 255, n); if (n) cy = b >> 31;
			if (rn == 15 && c->thumb) a &= ~3u;
		} else {
			b = REG(rm); int t = op >> 5 & 3, n;
			if (op & 16) {
				n = r[op >> 8 & 15] & 255; if (rm == 15) b += 4; if (rn == 15) a += 4;
				if (n) switch (t) {
				case 0: cy = n > 32 ? 0 : b >> (32 - n) & 1; b = n > 31 ? 0 : b << n; break;
				case 1: cy = n > 32 ? 0 : b >> (n - 1) & 1; b = n > 31 ? 0 : b >> n; break;
				case 2: if (n > 31) { b = (s32)b >> 31; cy = b & 1; } else { cy = b >> (n - 1) & 1; b = (s32)b >> n; } break;
				default: b = ror(b, n); cy = b >> 31; }
			} else {
				n = op >> 7 & 31;
				switch (t) {
				case 0: if (n) { cy = b >> (32 - n) & 1; b <<= n; } break;
				case 1: if (n) { cy = b >> (n - 1) & 1; b >>= n; } else { cy = b >> 31; b = 0; } break;
				case 2: if (n) { cy = b >> (n - 1) & 1; b = (s32)b >> n; } else { b = (s32)b >> 31; cy = b & 1; } break;
				default: if (n) { b = ror(b, n); cy = b >> 31; } else { u32 x = b & 1; b = b >> 1 | cy << 31; cy = x; } }
			}
		}
		u32 k = op >> 21 & 15, vv = c->fv;
		switch (k) {
		case 0: case 8: v = a & b; break;
		case 1: case 9: v = a ^ b; break;
		case 2: case 10: v = a - b; cy = a >= b; vv = ((a ^ b) & (a ^ v)) >> 31; break;
		case 3: v = b - a; cy = b >= a; vv = ((b ^ a) & (b ^ v)) >> 31; break;
		case 4: case 11: v = a + b; cy = v < a; vv = (~(a ^ b) & (a ^ v)) >> 31; break;
		case 5: { u64 w = (u64)a + b + old; v = w; cy = w >> 32; vv = (~(a ^ b) & (a ^ v)) >> 31; break; }
		case 6: { u64 w = (u64)a + (u32)~b + old; v = w; cy = w >> 32; vv = ((a ^ b) & (a ^ v)) >> 31; break; }
		case 7: { u64 w = (u64)b + (u32)~a + old; v = w; cy = w >> 32; vv = ((b ^ a) & (b ^ v)) >> 31; break; }
		case 12: v = a | b; break;
		case 13: v = b; break;
		case 14: v = a & ~b; break;
		default: v = ~b;
		}
		if (s && !(rd == 15 && (k < 8 || k > 11))) { c->fn = c->fz = v; c->fc = cy; c->fv = vv; }
		if (k >= 8 && k <= 11) return;
		if (rd == 15) { if (s) cpu_back(c); r[15] = v & (c->thumb ? ~1u : ~3u); } else r[rd] = v;
		return; }
	case 2: case 3: {
		u32 off, base = REG(rn), a, at;
		if (op & 0x2000000) {
			if (op & 16) return;
			int n = op >> 7 & 31; off = REG(rm);
			switch (op >> 5 & 3) { case 0: off <<= n; break; case 1: off = n ? off >> n : 0; break; case 2: off = (s32)off >> (n ? n : 31); break; default: off = n ? ror(off, n) : off >> 1 | (c->fc & 1) << 31; }
		} else { off = op & 0xFFF; if (rn == 15) base &= ~3u; }
		a = op & 0x800000 ? base + off : base - off; at = op & 0x1000000 ? a : base;
		int wb = !(op & 0x1000000) || op & 0x200000;
		if (op & 0x100000) {
			u32 v = op & 0x400000 ? rd8(c, at) : load_word(c, at); if (wb) r[rn] = a;
			if (rd == 15) { if (c->nine) jump(c, v); else r[15] = v & (c->thumb ? ~1u : ~3u); } else r[rd] = v;
		} else { u32 v = rd == 15 ? pc + 12 : r[rd]; if (op & 0x400000) wr8(c, at, v); else wr32(c, at, v); if (wb) r[rn] = a; }
		return; }
	case 4: {
		u32 list = op & 0xFFFF, n = __builtin_popcount(list) * 4, base = r[rn], a, end; if (!list) { r[rn] += op & 0x800000 ? 64 : -64; return; }
		if (op & 0x800000) { end = base + n; a = base + (op & 0x1000000 ? 4 : 0); } else { end = base - n; a = end + (op & 0x1000000 ? 0 : 4); }
		int user = op & 0x400000 && !(op & 0x100000 && list & 0x8000); u32 m = c->mode; if (user) mode_set(c, 31);
		u32 room = n; u32 *q = a >> 24 < 4 && !watching ? (u32 *)mem_at(c, a & ~3u, &room, 0) : NULL; if (room < n) q = NULL;      /* most lists are in plain memory */
#define LIST_GET (q ? *q++ : rd32(c, a))
		if (op & 0x100000) {
			u32 keep = r[rn]; (void)keep;
			if (op & 0x200000 && (!(list >> rn & 1) || (c->nine && (list == 1u << rn || list >> (rn + 1))))) { for (int i = 0; i < 15; i++) if (list >> i & 1) { r[i] = LIST_GET; a += 4; } r[rn] = end; }
			else for (int i = 0; i < 15; i++) if (list >> i & 1) { r[i] = LIST_GET; a += 4; }
			if (list & 0x8000) { u32 v = LIST_GET; if (op & 0x400000) { cpu_back(c); r[15] = v & (c->thumb ? ~1u : ~3u); } else if (c->nine) jump(c, v); else r[15] = v & (c->thumb ? ~1u : ~3u); }
		} else {
			for (int i = 0; i < 16; i++) if (list >> i & 1) { u32 v = i == 15 ? pc + 12 : (u32)i == rn && !c->nine && op & 0x200000 && list & ((1u << i) - 1) ? end : r[i]; if (q) *q++ = v; else wr32(c, a, v); a += 4; }
			if (op & 0x200000) r[rn] = end;
		}
		if (user) mode_set(c, m);
		return; }
	case 5: if (op & 0x1000000) r[14] = pc + 4; r[15] = pc8 + ((s32)(op << 8) >> 6); return;
	case 7:
		if (op & 0x1000000) { swi(c, op >> 16 & 255); return; }
		if (op & 16 && (op >> 8 & 15) == 15 && c->nine) {
			u32 k = rn << 8 | rm << 4 | (op >> 5 & 7);
			if (op & 0x100000) { u32 v = cp15_read(c, k); if (rd == 15) cpsr_set(c, v, 0xFF000000); else r[rd] = v; } else cp15_write(c, k, REG(rd));
		}
		return;
	}
}
int cpu_cond(Cpu *c, u32 k) { return cond(c, k); }
void arm_step(Cpu *c) {
	u32 pc = c->r[15], op;
	if (c->thumb) { op = thumb_to_arm(rd16(c, pc)); c->r[15] = pc + 2; } else { op = rd32(c, pc); c->r[15] = pc + 4; }
	arm_one(c, op, pc); c->left -= arm_cost(op);
}
