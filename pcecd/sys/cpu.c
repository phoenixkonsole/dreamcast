/* The HuC6280, an interpreter. What it is made for is the cache of the SH-4: one dispatch per
 * instruction, the program is read through a pointer, flags are worked out only when asked for,
 * and a program that waits in a loop gives all of its time back.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include "pce.h"
#include "jit.h"
Cpu cpu;

void cpu_map(int n, int b) {
	cpu.mpr[n] = b;
	cpu.rd[n] = pce.bank_r[b] ? pce.bank_r[b] - n * 0x2000 : NULL;
	cpu.wr[n] = pce.bank_w[b] ? pce.bank_w[b] - n * 0x2000 : NULL;
}
void cpu_remap(void) { for (int i = 0; i < 8; i++) cpu_map(i, cpu.mpr[i]); }
void cpu_reset(void) {
	memset(&cpu, 0, sizeof cpu);
	for (int i = 0; i < 7; i++) cpu_map(i, i == 1 ? 0xF8 : 0xFF);
	cpu_map(7, 0);
	cpu.p = 4; cpu.slow = 2; cpu.s = 0xFF; cpu.timer = 1024;
	cpu.pc = rd8(0xFFFE) | rd8(0xFFFF) << 8;
}

/* ---- the interpreter. Local copies of the registers, written back around everything that leaves it */
#define OUT() (cpu.a = a, cpu.x = x, cpu.y = y, cpu.s = s, cpu.p = GETP(), cpu.pc = ip - bias, cpu.left = left)
#define GETP() ((p & 0x3C) | (nz & 0x8080 ? 0x80 : 0) | (v ? 0x40 : 0) | (nz & 0xFF ? 0 : 2) | c)
#define SETP(q) do { u32 q_ = (q); p = q_ & 0x1C; c = q_ & 1; v = q_ & 0x40; nz = (q_ & 2 ? 0 : 1) | (q_ & 0x80) << 8; } while (0)
#define F8 (*ip++)
#define F16 (ip += 2, ip[-2] | ip[-1] << 8)
#define SLOWR(ad) ({ cpu.left = left; u32 r_ = slow_read(ad); left = cpu.left; r_; })
#define R(ad) ({ u32 a_ = (ad); const u8 *q_ = cpu.rd[a_ >> 13]; q_ ? (u32)q_[a_] : SLOWR(a_); })
#define W(ad, val) do { u32 a_ = (ad); u32 v_ = (val); u8 *q_ = cpu.wr[a_ >> 13]; if (likely(q_ != NULL)) q_[a_] = v_; else { cpu.left = left; cpu.pc = ip - bias; slow_write(a_, v_); left = cpu.left; } } while (0)
#define ZP(n) zp[(u8)(n)]
#define ZP16(n) ({ u32 n_ = (u8)(n); zp[n_] | zp[(u8)(n_ + 1)] << 8; })
#define PUSH(val) (st[s] = (val), s = (u8)(s - 1))
#define POP() (s = (u8)(s + 1), (u32)st[s])
#define CY(n) (left -= (n))
#define NEXT goto next
#define ENTER(ad) do { newpc = (ad) & 0xFFFF; goto enter; } while (0)

#define A_ZP   (zp + F8)
#define E_ABS  F16
#define E_ABX  ((F16 + x) & 0xFFFF)
#define E_ABY  ((F16 + y) & 0xFFFF)
#define E_IND  ({ u32 z_ = F8; ZP16(z_); })
#define E_INX  ({ u32 z_ = F8 + x; ZP16(z_); })
#define E_INY  ({ u32 z_ = F8; (ZP16(z_) + y) & 0xFFFF; })

#define OP_ORA(m) nz = a = a | (m)
#define OP_AND(m) nz = a = a & (m)
#define OP_EOR(m) nz = a = a ^ (m)
#define OP_LDA(m) nz = a = (m)
#define OP_LDX(m) nz = x = (m)
#define OP_LDY(m) nz = y = (m)
#define CMP_(r, m) do { u32 t_ = (r) - (m); c = !(t_ >> 31); nz = (u8)t_; } while (0)
#define OP_CMP(m) CMP_(a, m)
#define OP_CPX(m) CMP_(x, m)
#define OP_CPY(m) CMP_(y, m)
#define OP_BIT(m) do { u32 m_ = (m); nz = (a & m_) | (m_ & 0x80) << 8; v = m_ & 0x40; } while (0)
#define OP_ADC(m) do { u32 m_ = (m); if (likely(!(p & 8))) { u32 t_ = a + m_ + c; v = (~(a ^ m_) & (a ^ t_)) & 0x80; c = t_ >> 8; nz = a = (u8)t_; } \
	else { u32 t_ = bcd_add(a, m_, c); c = t_ >> 8; nz = a = (u8)t_; CY(1); } } while (0)
#define OP_SBC(m) do { u32 m_ = (m); if (likely(!(p & 8))) { u32 t_ = a - m_ - (1 - c); v = (a ^ m_) & (a ^ t_) & 0x80; c = !(t_ >> 31); nz = a = (u8)t_; } \
	else { u32 t_ = bcd_sub(a, m_, c); c = t_ >> 8; nz = a = (u8)t_; CY(1); } } while (0)
static __attribute__((noinline)) u32 bcd_add(u32 a, u32 b, u32 c) {
	u32 l = (a & 15) + (b & 15) + c, h = (a >> 4) + (b >> 4);
	if (l > 9) { l += 6; h++; }
	c = 0; if (h > 9) { h += 6; c = 1; }
	return c << 8 | (h & 15) << 4 | (l & 15);
}
static __attribute__((noinline)) u32 bcd_sub(u32 a, u32 b, u32 c) {
	s32 t = a - b - (1 - c), l = (a & 15) - (b & 15) - (1 - c); u32 r = t < 0 ? 0 : 1;
	if (t < 0) t -= 0x60;
	if (l < 0) t -= 6;
	return r << 8 | (t & 0xFF);
}
#define M_ASL(m) do { c = (m) >> 7; m = (u8)((m) << 1); nz = m; } while (0)
#define M_LSR(m) do { c = (m) & 1; m = (m) >> 1; nz = m; } while (0)
#define M_ROL(m) do { u32 k_ = (m) >> 7; m = (u8)((m) << 1 | c); c = k_; nz = m; } while (0)
#define M_ROR(m) do { u32 k_ = (m) & 1; m = (m) >> 1 | c << 7; c = k_; nz = m; } while (0)
#define M_INC(m) nz = m = (u8)((m) + 1)
#define M_DEC(m) nz = m = (u8)((m) - 1)
#define M_TSB(m) do { nz = ((m | a) ? 1 : 0) | (m & 0x80) << 8; v = m & 0x40; m |= a; } while (0)
#define M_TRB(m) do { u32 o_ = m; m &= ~a; nz = m | (o_ & 0x80) << 8; v = o_ & 0x40; } while (0)
#define OP_TST(im, m) do { u32 i_ = (im), m_ = (m); nz = (i_ & m_) | (m_ & 0x80) << 8; v = m_ & 0x40; } while (0)

/* all ways to read: zero page, zp,X, absolute, abs,X, abs,Y, (zp), (zp,X), (zp),Y */
#define ALU(OP, im, z, zx, ab, ax, ay, in, ix, iy) \
	case im: { u32 m = F8; CY(2); OP(m); } NEXT; \
	case z:  { u32 m = *A_ZP; CY(4); OP(m); } NEXT; \
	case zx: { u32 m = ZP(F8 + x); CY(4); OP(m); } NEXT; \
	case ab: { u32 m = R(E_ABS); CY(5); OP(m); } NEXT; \
	case ax: { u32 m = R(E_ABX); CY(5); OP(m); } NEXT; \
	case ay: { u32 m = R(E_ABY); CY(5); OP(m); } NEXT; \
	case in: { u32 m = R(E_IND); CY(7); OP(m); } NEXT; \
	case ix: { u32 m = R(E_INX); CY(7); OP(m); } NEXT; \
	case iy: { u32 m = R(E_INY); CY(7); OP(m); } NEXT;
#define RMW(OP, z, zx, ab, ax) \
	case z:  { u8 *q = A_ZP; u32 m = *q; CY(6); OP(m); *q = m; } NEXT; \
	case zx: { u8 *q = &ZP(F8 + x); u32 m = *q; CY(6); OP(m); *q = m; } NEXT; \
	case ab: { u32 e = E_ABS, m = R(e); CY(7); OP(m); W(e, m); } NEXT; \
	case ax: { u32 e = E_ABX, m = R(e); CY(7); OP(m); W(e, m); } NEXT;
#define BRANCH(cond) do { s32 d_ = (s8)F8; CY(2); if (cond) { CY(2); rel = d_; own = 2; goto jump; } NEXT; } while (0)

/* Does the program only wait here? The loop from q to end may do nothing but look at memory: then nothing
 * changes before the next interrupt. The branch at its end is not looked at. */
__attribute__((noinline)) int waits(const u8 *q, const u8 *end) {
	while (q < end) {
		switch (*q) {
		case 0xA9: case 0xA2: case 0xA0: case 0xC9: case 0xE0: case 0xC0: case 0x29: case 0x89:      /* immediate */
		case 0xA5: case 0xA6: case 0xA4: case 0xC5: case 0xE4: case 0xC4: case 0x24: case 0x25: q += 2; break;
		case 0xAD: case 0xAE: case 0xAC: case 0xCD: case 0xEC: case 0xCC: case 0x2C: case 0x2D: if (!cpu.rd[q[2] >> 5]) return 0; q += 3; break;
		case 0x83: q += 3; break;                    /* TST #,zp */
		case 0x93: if (!cpu.rd[q[3] >> 5]) return 0; q += 4; break;
		case 0xEA: case 0x58: case 0x18: case 0x38: q++; break;
		case 0x90: case 0xB0: case 0xF0: case 0xD0: case 0x10: case 0x30: case 0x50: case 0x70: if (q + 2 != end) return 0; q += 2; break;
		case 0x80: if (q + 2 != end) return 0; q += 2; break;
		default:
			if ((*q & 15) == 15) { if (q + 3 != end) return 0; q += 3; break; }     /* BBR, BBS */
			return 0;
		}
	}
	return q == end;
}

/* the block moves; how many clocks they take. Bytes to the VDC are most of what a program moves */
static __attribute__((noinline)) void block(int op, u32 src, u32 dst, u32 n) {
	if (!n) n = 0x10000;
	const int down = op == 0xC3 ? 1 : 0;
	u32 k = 0;
	if (op == 0xE3 && dst >> 13 < 8 && cpu.mpr[dst >> 13] == 0xFF && (dst & 0x1FFF) < 0x400 && (pce.sgx == 0)) {       /* TIA to the VDC */
		for (int d = dst & 3; k < n; k++) vdc_write(0, d | (k & 1), rd8(src + k));
		return;
	}
	if ((op == 0x73 || op == 0xD3) ) {
		const u8 *q; u8 *w;
		while (n && (q = cpu.rd[src >> 13]) && (op == 0xD3 || (w = cpu.wr[dst >> 13]))) {
			u32 m = 0x2000 - (src & 0x1FFF); if (op == 0x73 && m > 0x2000 - (dst & 0x1FFF)) m = 0x2000 - (dst & 0x1FFF);
			if (m > n) m = n;
			if (op == 0xD3) { for (u32 i = 0; i < m; i++) wr8(dst, q[src + i]); }
			else { const u8 *f = q + src; u8 *t = w + dst; for (u32 i = m; i--; ) *t++ = *f++; dst = (dst + m) & 0xFFFF; }     /* byte by byte: they may overlap */
			src = (src + m) & 0xFFFF; n -= m;
		}
	}
	for (; k < n; k++) {
		u32 s, d;
		if (op == 0xF3) s = src + (k & 1), d = dst + k;             /* TAI */
		else if (op == 0xE3) s = src + k, d = dst + (k & 1);        /* TIA */
		else if (op == 0xD3) s = src + k, d = dst;                  /* TIN */
		else if (down) s = src - k, d = dst - k;                    /* TDD */
		else s = src + k, d = dst + k;                              /* TII */
		wr8(d, rd8(s));
	}
}
/* SET: the next instruction works with (zp),X instead of the accumulator */
static __attribute__((noinline)) int with_t(const u8 *ip, u32 x, u32 y, u8 *zp, u32 *pp, u32 *cc, u32 *vv, u32 *nzz) {
	u32 op = ip[0], e = 0, m, n = 2; static const u8 cost[8] = { 7, 4, 2, 5, 7, 4, 5, 5 };
	if ((op & 3) != 1 && (op & 0x1F) != 0x12) return 0;
	if (op >> 5 > 3) return 0;
	switch (op & 0x1F) {
	case 0x01: { u32 z = ip[1] + x; e = zp[(u8)z] | zp[(u8)(z + 1)] << 8; } break;
	case 0x05: e = 0x2000 + ip[1]; break;
	case 0x09: break;
	case 0x0D: e = ip[1] | ip[2] << 8; n = 3; break;
	case 0x11: e = (zp[ip[1]] | zp[(u8)(ip[1] + 1)] << 8) + y; break;
	case 0x12: e = zp[ip[1]] | zp[(u8)(ip[1] + 1)] << 8; break;
	case 0x15: e = 0x2000 + (u8)(ip[1] + x); break;
	case 0x19: e = (ip[1] | ip[2] << 8) + y; n = 3; break;
	case 0x1D: e = (ip[1] | ip[2] << 8) + x; n = 3; break;
	default: return 0;
	}
	m = (op & 0x1F) == 9 ? ip[1] : rd8(e);
	u32 t = zp[x];
	switch (op >> 5) {
	case 0: t |= m; break; case 1: t &= m; break; case 2: t ^= m; break;
	default: if (*pp & 8) { t = bcd_add(t, m, *cc); *cc = t >> 8; } else { u32 r = t + m + *cc; *vv = ~(t ^ m) & (t ^ r) & 0x80; *cc = r >> 8; t = r; }
	}
	zp[x] = t; *nzz = (u8)t;
	return n | (cost[(op >> 2) & 7] + 3) << 4;
}

static void execute(void) {
	const u8 *ip = NULL, *lim = NULL, *bias = NULL;
	u8 edge[24];
	register s32 left = cpu.left;
	u32 a = cpu.a, x = cpu.x, y = cpu.y, s = cpu.s, p, c, v, nz, newpc = cpu.pc; s32 rel; int own;      /* own: bytes of the branch itself */
	u8 *zp, *st;
#define PAGE1() do { u8 *q_ = cpu.wr[1]; if (!q_) q_ = pce.ram - 0x2000; zp = q_ + 0x2000; st = q_ + 0x2100; } while (0)
	PAGE1(); SETP(cpu.p);
	goto look;

enter:	/* a new place: newpc */
#ifdef DREAMCAST
	if (likely(jit_on && left > 0)) {
		J.a = a; J.x = x; J.y = y; J.nz = nz; J.left = left; J.zp = zp + 0x80; J.c = c; J.v = v ? 0x80 : 0; J.s = s; J.p = p; J.pc = newpc;
		jit_go();
		a = J.a; x = J.x; y = J.y; nz = J.nz; left = J.left; c = J.c; v = J.v & 0x80; s = J.s; p = J.p; newpc = J.pc;
	}
#endif
	{
		u32 off = newpc & 0x1FFF; const u8 *q = cpu.rd[newpc >> 13];
		if (likely(q != NULL && off < 0x1FF8)) { bias = q; ip = q + newpc; lim = ip - off + 0x1FF8; }
		else {                                    /* the end of a page: the next can be somewhere else */
			u32 n = 0x2000 - off, k = n > 8 ? 8 : n;
			for (u32 i = 0; i < k + 8; i++) edge[i] = rd8(newpc + i);
			ip = edge; bias = ip - newpc; lim = edge + k;
		}
	}
next:
	if (unlikely(left <= 0)) goto done;
	if (unlikely(ip >= lim)) { newpc = (ip - bias) & 0xFFFF; goto enter; }
#ifdef TEST_JIT
	{ extern int jit_trace; void jit_log(u32, u32, u32, u32, u32, s32); if (jit_trace) jit_log((ip - bias) & 0xFFFF, a, x, y, s, left); }
#endif
	switch (*ip++) {
	ALU(OP_ORA, 0x09, 0x05, 0x15, 0x0D, 0x1D, 0x19, 0x12, 0x01, 0x11)
	ALU(OP_AND, 0x29, 0x25, 0x35, 0x2D, 0x3D, 0x39, 0x32, 0x21, 0x31)
	ALU(OP_EOR, 0x49, 0x45, 0x55, 0x4D, 0x5D, 0x59, 0x52, 0x41, 0x51)
	ALU(OP_ADC, 0x69, 0x65, 0x75, 0x6D, 0x7D, 0x79, 0x72, 0x61, 0x71)
	ALU(OP_LDA, 0xA9, 0xA5, 0xB5, 0xAD, 0xBD, 0xB9, 0xB2, 0xA1, 0xB1)
	ALU(OP_CMP, 0xC9, 0xC5, 0xD5, 0xCD, 0xDD, 0xD9, 0xD2, 0xC1, 0xD1)
	ALU(OP_SBC, 0xE9, 0xE5, 0xF5, 0xED, 0xFD, 0xF9, 0xF2, 0xE1, 0xF1)
	case 0xA2: { u32 m = F8; CY(2); OP_LDX(m); } NEXT;
	case 0xA6: { u32 m = *A_ZP; CY(4); OP_LDX(m); } NEXT;
	case 0xB6: { u32 m = ZP(F8 + y); CY(4); OP_LDX(m); } NEXT;
	case 0xAE: { u32 m = R(E_ABS); CY(5); OP_LDX(m); } NEXT;
	case 0xBE: { u32 m = R(E_ABY); CY(5); OP_LDX(m); } NEXT;
	case 0xA0: { u32 m = F8; CY(2); OP_LDY(m); } NEXT;
	case 0xA4: { u32 m = *A_ZP; CY(4); OP_LDY(m); } NEXT;
	case 0xB4: { u32 m = ZP(F8 + x); CY(4); OP_LDY(m); } NEXT;
	case 0xAC: { u32 m = R(E_ABS); CY(5); OP_LDY(m); } NEXT;
	case 0xBC: { u32 m = R(E_ABX); CY(5); OP_LDY(m); } NEXT;
	case 0xE0: { u32 m = F8; CY(2); OP_CPX(m); } NEXT;
	case 0xE4: { u32 m = *A_ZP; CY(4); OP_CPX(m); } NEXT;
	case 0xEC: { u32 m = R(E_ABS); CY(5); OP_CPX(m); } NEXT;
	case 0xC0: { u32 m = F8; CY(2); OP_CPY(m); } NEXT;
	case 0xC4: { u32 m = *A_ZP; CY(4); OP_CPY(m); } NEXT;
	case 0xCC: { u32 m = R(E_ABS); CY(5); OP_CPY(m); } NEXT;
	case 0x89: { u32 m = F8; CY(2); OP_BIT(m); } NEXT;
	case 0x24: { u32 m = *A_ZP; CY(4); OP_BIT(m); } NEXT;
	case 0x34: { u32 m = ZP(F8 + x); CY(4); OP_BIT(m); } NEXT;
	case 0x2C: { u32 m = R(E_ABS); CY(5); OP_BIT(m); } NEXT;
	case 0x3C: { u32 m = R(E_ABX); CY(5); OP_BIT(m); } NEXT;
	/* store */
	case 0x85: *A_ZP = a; CY(4); NEXT;
	case 0x95: ZP(F8 + x) = a; CY(4); NEXT;
	case 0x8D: { u32 e = E_ABS; CY(5); W(e, a); } NEXT;
	case 0x9D: { u32 e = E_ABX; CY(5); W(e, a); } NEXT;
	case 0x99: { u32 e = E_ABY; CY(5); W(e, a); } NEXT;
	case 0x92: { u32 e = E_IND; CY(7); W(e, a); } NEXT;
	case 0x81: { u32 e = E_INX; CY(7); W(e, a); } NEXT;
	case 0x91: { u32 e = E_INY; CY(7); W(e, a); } NEXT;
	case 0x86: *A_ZP = x; CY(4); NEXT;
	case 0x96: ZP(F8 + y) = x; CY(4); NEXT;
	case 0x8E: { u32 e = E_ABS; CY(5); W(e, x); } NEXT;
	case 0x84: *A_ZP = y; CY(4); NEXT;
	case 0x94: ZP(F8 + x) = y; CY(4); NEXT;
	case 0x8C: { u32 e = E_ABS; CY(5); W(e, y); } NEXT;
	case 0x64: *A_ZP = 0; CY(4); NEXT;
	case 0x74: ZP(F8 + x) = 0; CY(4); NEXT;
	case 0x9C: { u32 e = E_ABS; CY(5); W(e, 0); } NEXT;
	case 0x9E: { u32 e = E_ABX; CY(5); W(e, 0); } NEXT;
	/* change */
	RMW(M_ASL, 0x06, 0x16, 0x0E, 0x1E)
	RMW(M_LSR, 0x46, 0x56, 0x4E, 0x5E)
	RMW(M_ROL, 0x26, 0x36, 0x2E, 0x3E)
	RMW(M_ROR, 0x66, 0x76, 0x6E, 0x7E)
	RMW(M_INC, 0xE6, 0xF6, 0xEE, 0xFE)
	RMW(M_DEC, 0xC6, 0xD6, 0xCE, 0xDE)
	case 0x0A: M_ASL(a); CY(2); NEXT;
	case 0x4A: M_LSR(a); CY(2); NEXT;
	case 0x2A: M_ROL(a); CY(2); NEXT;
	case 0x6A: M_ROR(a); CY(2); NEXT;
	case 0x1A: M_INC(a); CY(2); NEXT;
	case 0x3A: M_DEC(a); CY(2); NEXT;
	case 0xE8: M_INC(x); CY(2); NEXT;
	case 0xCA: M_DEC(x); CY(2); NEXT;
	case 0xC8: M_INC(y); CY(2); NEXT;
	case 0x88: M_DEC(y); CY(2); NEXT;
	case 0x04: { u8 *q = A_ZP; u32 m = *q; CY(6); M_TSB(m); *q = m; } NEXT;
	case 0x0C: { u32 e = E_ABS, m = R(e); CY(7); M_TSB(m); W(e, m); } NEXT;
	case 0x14: { u8 *q = A_ZP; u32 m = *q; CY(6); M_TRB(m); *q = m; } NEXT;
	case 0x1C: { u32 e = E_ABS, m = R(e); CY(7); M_TRB(m); W(e, m); } NEXT;
	case 0x83: { u32 i = F8, m = *A_ZP; CY(7); OP_TST(i, m); } NEXT;
	case 0xA3: { u32 i = F8, m = ZP(F8 + x); CY(7); OP_TST(i, m); } NEXT;
	case 0x93: { u32 i = F8, m = R(E_ABS); CY(8); OP_TST(i, m); } NEXT;
	case 0xB3: { u32 i = F8, m = R(E_ABX); CY(8); OP_TST(i, m); } NEXT;
#define BITS(n) case 0x07 + n * 16: *A_ZP &= ~(1 << n); CY(7); NEXT; \
	case 0x87 + n * 16: *A_ZP |= 1 << n; CY(7); NEXT; \
	case 0x0F + n * 16: { u32 m = *A_ZP; s32 d = (s8)F8; CY(6); if (!(m >> n & 1)) { CY(2); rel = d; own = 3; goto jump; } } NEXT; \
	case 0x8F + n * 16: { u32 m = *A_ZP; s32 d = (s8)F8; CY(6); if (m >> n & 1) { CY(2); rel = d; own = 3; goto jump; } } NEXT;
	BITS(0) BITS(1) BITS(2) BITS(3) BITS(4) BITS(5) BITS(6) BITS(7)
	/* registers */
	case 0xAA: nz = x = a; CY(2); NEXT;
	case 0xA8: nz = y = a; CY(2); NEXT;
	case 0x8A: nz = a = x; CY(2); NEXT;
	case 0x98: nz = a = y; CY(2); NEXT;
	case 0xBA: nz = x = s; CY(2); NEXT;
	case 0x9A: s = x; CY(2); NEXT;
	case 0x02: { u32 t = x; x = y; y = t; } CY(3); NEXT;
	case 0x22: { u32 t = a; a = x; x = t; } CY(3); NEXT;
	case 0x42: { u32 t = a; a = y; y = t; } CY(3); NEXT;
	case 0x62: a = 0; CY(2); NEXT;
	case 0x82: x = 0; CY(2); NEXT;
	case 0xC2: y = 0; CY(2); NEXT;
	case 0x48: PUSH(a); CY(3); NEXT;
	case 0xDA: PUSH(x); CY(3); NEXT;
	case 0x5A: PUSH(y); CY(3); NEXT;
	case 0x08: PUSH(GETP() | 0x10); CY(3); NEXT;
	case 0x68: nz = a = POP(); CY(4); NEXT;
	case 0xFA: nz = x = POP(); CY(4); NEXT;
	case 0x7A: nz = y = POP(); CY(4); NEXT;
	case 0x28: { u32 q = POP(); SETP(q); CY(4); } newpc = ip - bias; goto look;
	/* flags */
	case 0x18: c = 0; CY(2); NEXT;
	case 0x38: c = 1; CY(2); NEXT;
	case 0xB8: v = 0; CY(2); NEXT;
	case 0xD8: p &= ~8; CY(2); NEXT;
	case 0xF8: p |= 8; CY(2); NEXT;
	case 0x78: p |= 4; CY(2); NEXT;
	case 0x58: p &= ~4; CY(2); newpc = ip - bias; goto look;
	case 0x54: if (!cpu.slow) { left >>= 2; cpu.slow = 2; } CY(3); NEXT;      /* CSL */
	case 0xD4: if (cpu.slow) { left <<= 2; cpu.slow = 0; } CY(3); NEXT;       /* CSH */
	case 0xF4: { u32 p_ = p, c_ = c, v_ = v, n_ = nz, r = with_t(ip, x, y, zp, &p_, &c_, &v_, &n_); CY(2); if (r) { c = c_; v = v_; nz = n_; ip += r & 15; CY(r >> 4); } } NEXT;
	/* jumps */
	case 0x10: BRANCH(!(nz & 0x8080));
	case 0x30: BRANCH(nz & 0x8080);
	case 0x50: BRANCH(!v);
	case 0x70: BRANCH(v);
	case 0x90: BRANCH(!c);
	case 0xB0: BRANCH(c);
	case 0xD0: BRANCH(nz & 0xFF);
	case 0xF0: BRANCH(!(nz & 0xFF));
	case 0x80: BRANCH(1);
	case 0x44: { s32 d = (s8)F8; u32 r = ip - bias - 1; PUSH(r >> 8 & 0xFF); PUSH(r & 0xFF); CY(8); rel = d; own = 128; goto jump; }
	case 0x20: { u32 e = F16, r = ip - bias - 1; PUSH(r >> 8 & 0xFF); PUSH(r & 0xFF); CY(7); ENTER(e); }
	case 0x60: { u32 e = POP(); e |= POP() << 8; CY(7); ENTER(e + 1); }
	case 0x4C: { u32 e = F16, at = ip - bias - 3; CY(4); if (e <= at && at - e < 24 && ip - 3 - (at - e) >= bias + (at & 0xE000) && (ip < edge || ip > edge + 24) && waits(ip - 3 - (at - e), ip - 3)) { if (left > 0) left = 0; } ENTER(e); }
	case 0x6C: { u32 e = F16; u32 t = R(e); t |= R((e + 1) & 0xFFFF) << 8; CY(7); ENTER(t); }
	case 0x7C: { u32 e = F16 + x; e &= 0xFFFF; u32 t = R(e); t |= R((e + 1) & 0xFFFF) << 8; CY(7); ENTER(t); }
	case 0x40: { u32 q = POP(); SETP(q); u32 e = POP(); e |= POP() << 8; CY(7); newpc = e; goto look; }
	case 0x00: { u32 r = ip - bias + 1; PUSH(r >> 8 & 0xFF); PUSH(r & 0xFF); PUSH(GETP() | 0x10); p = (p | 4) & ~8; CY(8); u32 t = R(0xFFF6); t |= R(0xFFF7) << 8; ENTER(t); }
	/* memory pages */
	case 0x53: { u32 m = F8; CY(5); for (int i = 0; i < 8; i++) if (m >> i & 1) cpu_map(i, a); PAGE1(); newpc = ip - bias; goto enter; }
	case 0x43: { u32 m = F8; CY(4); for (int i = 0; i < 8; i++) if (m >> i & 1) a = cpu.mpr[i]; } NEXT;
	/* straight to the VDC */
	case 0x03: { u32 m = F8; CY(5); cpu.left = left; vdc_write(vce.st & pce.sgx, 0, m); left = cpu.left; } NEXT;
	case 0x13: { u32 m = F8; CY(5); cpu.left = left; vdc_write(vce.st & pce.sgx, 2, m); left = cpu.left; } NEXT;
	case 0x23: { u32 m = F8; CY(5); cpu.left = left; vdc_write(vce.st & pce.sgx, 3, m); left = cpu.left; } NEXT;
	/* blocks */
	case 0x73: case 0xC3: case 0xD3: case 0xE3: case 0xF3: {
		int op = ip[-1]; u32 src = F16, dst = F16, n = F16; u32 all = 17 + 6 * (n ? n : 0x10000);
		cpu.left = left; block(op, src, dst, n); left = cpu.left;
		CY(all);
	} NEXT;
	case 0xE2:                                     /* no instruction of the HuC6280: a call of the System Card, see bios.c */
		if (pce.cd && cpu.mpr[7] == 0) {
			int n = F8, r; OUT(); r = bios_call(n);
			left = cpu.left; a = cpu.a; x = cpu.x; y = cpu.y; s = cpu.s; SETP(cpu.p); newpc = cpu.pc; PAGE1();
			if (!r) { newpc -= 2; if (left > 0) left = 0; }     /* asks again after the next line or interrupt */
			goto look;
		}
		CY(2); NEXT;
	default: CY(2); NEXT;                          /* the others do nothing */
	}

jump:	/* rel, from the end of the instruction. Most stay in the page */
	if (rel < 0 && rel >= -20 && ip + rel >= bias + (((u32)(ip - bias) - 1) & 0xE000) && (ip < edge || ip > edge + 24)) {
		if (rel <= -own && left > 0 && waits(ip + rel, ip - own)) left = 0;
	}
	{
		const u8 *t = ip + rel;
		if (likely(t < lim && ((u32)(t - bias) & 0xE000) == ((u32)(ip - bias - 1) & 0xE000) && (ip < edge || ip > edge + 24))) {
#ifdef DREAMCAST
			if (jit_on) ENTER((u32)(t - bias));
#endif
			ip = t; goto next; }
		ENTER((u32)(t - bias));
	}

look:	/* is there an interrupt? newpc: where the program is */
	{
		int q = cpu.irq & ~cpu.mask;
		if (q && !(p & 4) && left > 0) {
			u32 to = q & IRQT ? 0xFFFA : q & IRQ1 ? 0xFFF8 : 0xFFF6;
			PUSH(newpc >> 8 & 0xFF); PUSH(newpc & 0xFF); PUSH(GETP() & ~0x10);
			p = (p | 4) & ~8; CY(8);
			newpc = rd8(to) | rd8(to + 1) << 8;
		}
	}
	goto enter;
done:
	OUT();
}

void cpu_run(s32 n) {
	/* the timer cuts the time into parts */
	cpu.run += n;
	while (cpu.run > 0) {
		s32 part = cpu.run;
		if (cpu.timer_on && cpu.timer < part) part = cpu.timer;
		if (part < 1) part = 1;
		s32 done = 0;
		cpu.part = part; cpu.owed = 0; cpu.left = cpu.slow ? (part + 3) >> 2 : part;
		for (;;) {
			execute();
			if (cpu.owed) { cpu.left += cpu.owed; cpu.owed = 0; if (cpu.left > 0 && !cpu.recut) continue; }
			break;
		}
		done = part - (cpu.left << cpu.slow);     /* left is negative or 0, a little more was done; or the timer was started */
		cpu.part = 0; cpu.left = cpu.owed = 0; cpu.recut = 0;
		cpu.run -= done;
		cpu.line_at += done;
		if (cpu.timer_on) { cpu.timer -= done; while (cpu.timer <= 0) { cpu.timer += (cpu.timer_load + 1) * 1024; cpu.irq |= IRQT; } }
	}
}
u32 cpu_now(void) { return cpu.line_at + cpu.part - ((cpu.left + cpu.owed) << cpu.slow); }
