/* The vector unit, part of jit.c: its registers stay in memory (cpu.v), r3 points to them. fr0 to fr11 are free here, see choose().
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define FSTM(m, n) NM(0xF00B, n, m)
#define FRCHG() E(0xFBFD)
#ifdef __linux__                                     /* qemu has it only when doubles are on, which the SH-4 does not ask for */
#define FTRV(v) do { MOVI(8, 1); SHLL16(1); E(0x416A); E(0xF1FD | (v) << 10); MOVI(0, 1); E(0x416A); } while (0)
#else
#define FTRV(v) E(0xF1FD | (v) << 10)
#endif
#define FSRRA(n) E(0xF07D | (n) << 8)
#ifdef __linux__                                     /* qemu does not have this one at all */
static float turned[4]; static void as_fsca(void) { int i = (int)turned[0]; double a = (i & 65535) * (6.283185307179586 / 65536); turned[1] = sin(a); turned[2] = cos(a); }
#define FSCA(n) do { FLOAT(1); number((u32)(uintptr_t)&turned[3], 1); FST(0, 1); number((u32)(uintptr_t)turned, 1); FST(1, 1); call(as_fsca); number((u32)(uintptr_t)turned, 1); FLDP(1, 1); FLDP(1, n); FLDP(1, (n) + 1); FLD(1, 0); FTRC(1); q.r3 = 0; } while (0)
#define FSCA_CALLS 1
#else
#define FSCA(n) E(0xF0FD | (n) << 8)
#define FSCA_CALLS 0
#endif
/* fr0: an angle, in quarters of a circle. fr8 and fr9 get its sine and cosine: the SH-4 knows them for 65536 angles, the rest is a straight line. What is too large for a whole
 * number gives any angle, but never more than 1 */
static void f_number(float v, int f);
static void v_sine(void) { f_number(16384, 8); FMUL(8, 0); FTRC(0); FSCA(8); FLOAT(1); FSUB(1, 0); FMOV(0, 5); FABS(5); FLDI1(6); FCMPGT(6, 5); BF(0); FLDI0(0); q.t_reg = -1; f_number(9.58737992e-5f, 1); FMUL(1, 0); FMOV(8, 4); FMAC(9, 8); FNEG(0); FMAC(4, 9); }
static void v_places(int reg, int n, u8 *p) {
	int m = (reg >> 2 & 7) * 16, col = reg & 3, row = n == 1 ? reg >> 5 & 3 : n == 3 ? reg >> 6 & 1 : reg >> 5 & 2, turn = n > 1 && reg & 32;
	for (int i = 0; i < n; i++) p[i] = turn ? m + ((row + i) & 3) * 4 + col : m + col * 4 + ((row + i) & 3);
}
static void v_matrix(int reg, int n, u8 *p) {
	int m = (reg >> 2 & 7) * 16, col = reg & 3, row = n == 3 ? reg >> 6 & 1 : reg >> 5 & 2, turn = reg & 32;
	for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) p[j * 4 + i] = turn ? m + ((row + i) & 3) * 4 + ((col + j) & 3) : m + ((col + j) & 3) * 4 + ((row + i) & 3);
}
static void v_at(int p) { u32 a = (u32)(uintptr_t)&cpu.v[p]; if (q.r3 && a == q.r3k) return; if (q.r3 && a - q.r3k + 128 < 256) ADDI(a - q.r3k, 3); else number(a, 3); q.r3 = 1; q.r3k = a; }
static void v_get(const u8 *p, int n, int f) { for (int i = 0; i < n; i++) { v_at(p[i]); if (i + 1 < n && p[i + 1] == p[i] + 1) { FLDP(3, f + i); q.r3k += 4; } else FLD(3, f + i); } }
static void v_put_all(const u8 *p, int n, int f) { for (int i = n - 1; i >= 0; i--) { if (i && p[i - 1] == p[i] - 1) { v_at(p[i] + 1); FSTM(f + i, 3); q.r3k -= 4; } else if (i < n - 1 && p[i + 1] == p[i] + 1) { FSTM(f + i, 3); q.r3k -= 4; } else { v_at(p[i]); FST(f + i, 3); } } }
static void f_number(float v, int f) { union { float f; u32 u; } b = { v }; if (b.u == 0) FLDI0(f); else if (v == 1) FLDI1(f); else { lit(b.u, 2); LDSF(2); FSTS(f); } }
static void v_src(int reg, int n, u32 pf, int f) {  /* with its prefix */
	static const float k[8] = { 0, 1, 2, .5f, 3, 1 / 3.f, .25f, 1 / 6.f }; u8 p[4]; v_places(reg, n, p); if ((pf & 0xFF0FF) == 0xE4 && !(pf & 0xF00)) { v_get(p, n, f); return; }
	for (int i = 0; i < n; i++) {
		int w = pf >> i * 2 & 3, ab = pf >> (8 + i) & 1; if (pf >> (12 + i) & 1) f_number(k[w + ab * 4], f + i); else { if (w >= n) w = 0; v_at(p[w]); FLD(3, f + i); if (ab) FABS(f + i); } if (pf >> (16 + i) & 1) FNEG(f + i);
	}
}
static void v_dst(int reg, int n, int f) {
	u8 p[4]; v_places(reg, n, p); if (!q.vd) { v_put_all(p, n, f); return; }
	for (int i = 0; i < n; i++) { if (q.vd >> (8 + i) & 1) continue; int k = q.vd >> i * 2 & 3; if (k & 1) { if (q.fcc) t_gone(); q.t_reg = -1; if (k == 1) FLDI0(10); else { FLDI1(10); FNEG(10); } FCMPGT(f + i, 10); BF(0); FMOV(10, f + i); FLDI1(10); FCMPGT(10, f + i); BF(0); FMOV(10, f + i); } v_at(p[i]); FST(f + i, 3); }
}
static void v_leave(u32 op) {                        /* what a C function may destroy goes home */
	t_gone(); mac_home(); q.mac = 0; pfx_home(); u32 m = 0, f = 0; for (int r = 1; r < 32; r++) if (host[r] >= 4 && host[r] < 8) m |= 1u << r; for (int k = 0; k < 32; k++) if (fhost[k] >= 4 && fhost[k] < 12) f |= 1u << k;
	home_all(m | 1u << rs | 1u << rt, f); q.in &= ~m; q.fin &= ~f;
}
static void v_in_c(u32 op, int uses) {              /* uses up the prefixes */
	v_leave(op); number(op, 4); call(vfpu_op); q.r3 = 0; if (uses) { q.pfx = 1; q.vs = q.vt = 0xE4; q.vd = 0; } jit_stats.opcalls++;
}
static void v_used(void) { q.vs = q.vt = 0xE4; q.vd = 0; q.pfx = 1; }
#define VD (op & 127)
#define VS (op >> 8 & 127)
#define VT (op >> 16 & 127)
static int v_pointer(u32 op, int more) {            /* r1 or r3 points to the place in memory + more */
	int off, b = base_of(rs, (s16)(op & 0xFFFC), &off); off += more; if (b == 3) { if (off) ADDI(off, 3); q.r3k += off; return 3; }
	if (off >= -128 && off < 128) { if (b != 1) MOV(b, 1); if (off) ADDI(off, 1); } else if (b == 1) { number(off, 0); ADD(0, 1); } else { number(off, 1); ADD(b, 1); } return 1;
}
static void vfpu(u32 op) {
	int n = 1 + (op >> 7 & 1) + (op >> 14 & 2), k; u8 p[16], e[16]; if (q.fcc) t_gone();
	switch (op >> 26) {
	case 18:
		k = op & 255; if (k >= 128) { home_all(1u << rt, 0); if (rs == 7 && k < 131) { pfx_home(); q.pfx = 0; } v_in_c(op, 0); if (rs == 3 && rt) { q.in &= ~(1u << rt); q.konst &= ~(1u << rt); if (q.t_reg == (int)rt) q.t_reg = -1; } return; }
		v_places(k, 1, p); if (rs == 3) { if (!rt) return; v_at(p[0]); int d = dst(rt); NM(0x6002, d, 3); done(rt, d); } else if (rs == 7) { int S = src(rt, 2); v_at(p[0]); NM(0x2002, 3, S); } return;
	case 50: { int off; v_places((op >> 16 & 31) | (op & 3) << 5, 1, p); int b = base_of(rs, (s16)(op & 0xFFFC), &off); if (off) { number(off, 0); FLDX(b, 0); } else FLD(b, 0); v_at(p[0]); FST(0, 3); return; }
	case 58: { int off; v_places((op >> 16 & 31) | (op & 3) << 5, 1, p); v_at(p[0]); FLD(3, 0); int b = base_of(rs, (s16)(op & 0xFFFC), &off); if (off) { number(off, 0); FSTX(0, b); } else FST(0, b); return; }
	case 54: { int b = v_pointer(op, 0); for (int i = 0; i < 4; i++) FLDP(b, i); if (b == 3) q.r3k += 16; v_places((op >> 16 & 31) | (op & 1) << 5, 4, p); v_put_all(p, 4, 0); return; }
	case 62: { v_places((op >> 16 & 31) | (op & 1) << 5, 4, p); v_get(p, 4, 0); int b = v_pointer(op, 16); for (int i = 3; i >= 0; i--) FSTM(i, b); if (b == 3) q.r3k -= 16; return; }
	case 53: case 61: v_in_c(op, 0); return;
	case 63: return;
	}
	if (!q.pfx) { v_in_c(op, 1); if (op >> 26 == 55 && (op >> 23 & 7) < 6) q.pfx = 0; return; }
	switch (op >> 26) {
	case 55:
		k = op >> 23 & 7; if (k < 6) { if (k < 2) q.vs = op & 0xFFFFF; else if (k < 4) q.vt = op & 0xFFFFF; else q.vd = op & 0xFFF; q.pfx = 2; return; }
		if (k == 6) { f_number((s16)op, 0); v_dst(VT, 1, 0); v_used(); return; } break;
	case 24: k = op >> 23 & 7; if (k != 0 && k != 1 && k != 7) break; v_src(VS, n, q.vs, 0); v_src(VT, n, q.vt, 4); for (int i = 0; i < n; i++) if (k == 0) FADD(4 + i, i); else if (k == 1) FSUB(4 + i, i); else FDIV(4 + i, i); v_dst(VD, n, 0); v_used(); return;
	case 27: k = op >> 23 & 7; if (k != 2 && k != 3) break; q.t_reg = -1; v_src(VS, n, q.vs, 0); v_src(VT, n, q.vt, 4); for (int i = 0; i < n; i++) { if (k == 2) FCMPGT(4 + i, i); else FCMPGT(i, 4 + i); BF(0); FMOV(4 + i, i); } v_dst(VD, n, 0); v_used(); return;
	case 25:
		k = op >> 23 & 7;
		if (k == 2) { v_src(VS, n, q.vs, 0); v_src(VT, 1, q.vt, 4); for (int i = 0; i < n; i++) FMUL(4, i); v_dst(VD, n, 0); v_used(); return; }
		if (k == 0) { v_src(VS, n, q.vs, 0); v_src(VT, n, q.vt, 4); for (int i = 0; i < n; i++) FMUL(4 + i, i); v_dst(VD, n, 0); v_used(); return; }
		if (k == 1 || k == 4) { v_src(VS, n, q.vs, 0); v_src(VT, n, q.vt, 4); if (k == 4) { if (n == 1) { FMOV(4, 0); v_dst(VD, 1, 0); v_used(); return; } } FMUL(0, 4); for (int i = 1; i < n; i++) { if (k == 4 && i == n - 1) FADD(4 + i, 4); else { FMOV(i, 0); FMAC(4 + i, 4); } } v_dst(VD, 1, 4); v_used(); return; }
		if (k == 5 && n == 3) { v_src(VS, 3, q.vs, 0); v_src(VT, 3, q.vt, 4); FMUL(1, 6); FMUL(2, 4); FMUL(0, 5); FMOV(6, 8); FMOV(4, 9); FMOV(5, 10); if (q.vd) break; v_dst(VD, 3, 8); v_used(); return; }
		break;
	case 52:
		k = rt;
		switch (rs) {
		case 0:
			if (k == 6 || k == 7 || k == 3) { for (int i = 0; i < n; i++) if (k == 7 || (k == 3 && i == (int)(VD & (n == 2 ? 1 : 3)))) FLDI1(i); else FLDI0(i); v_dst(VD, n, 0); v_used(); return; }
			if (n == 1 && (k == 18 || k == 19 || k == 26)) { if (FSCA_CALLS) v_leave(op); v_src(VS, 1, q.vs, 0); v_sine(); if (k == 26) FNEG(8); v_dst(VD, 1, k == 19 ? 9 : 8); v_used(); return; }
			if (k != 0 && k != 1 && k != 2 && k != 16 && k != 17 && k != 22 && k != 24) break; v_src(VS, n, q.vs, 0);
			for (int i = 0; i < n; i++) { if (k == 1) FABS(i); else if (k == 2) FNEG(i); else if (k == 17) FSRRA(i); else if (k == 22) { FABS(i); FSQRT(i); } else if (k >= 16) { FLDI1(8); if (k == 24) FNEG(8); FDIV(i, 8); FMOV(8, i); } } v_dst(VD, n, 0); v_used(); return;
		case 2: if (k == 6) { v_src(VS, n, q.vs, 0); for (int i = 1; i < n; i++) FADD(i, 0); v_dst(VD, 1, 0); v_used(); return; } if (k == 4) { v_src(VS, n, q.vs, 0); for (int i = 0; i < n; i++) { FLDI1(8); FSUB(i, 8); FMOV(8, i); } v_dst(VD, n, 0); v_used(); return; } break;
		case 3: f_number(k < 20 ? konst[k] : 0, 0); for (int i = 1; i < n; i++) FMOV(0, i); v_dst(VD, n, 0); v_used(); return;
		case 17: case 20: { v_src(VS, n, q.vs, 0); if (k) f_number(rs == 17 ? (float)(1u << k) : 1.f / (1u << k), 8); u32 vd = q.vd; if (rs == 17) q.vd &= 0xF00; for (int i = 0; i < n; i++) { if (rs == 17) { if (k) FMUL(8, i); FTRC(i); FSTS(i); } else { FLDS(i); FLOAT(i); if (k) FMUL(8, i); } } v_dst(VD, n, 0); (void)vd; v_used(); return; }
		}
		break;
	case 60:
		k = op >> 23 & 7;
		if (k == 0 && n == 4 && !((VD ^ VS) >> 2 & 7) + !((VD ^ VT) >> 2 & 7) == 0) {
			v_matrix(VS, 4, p); for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) e[j * 4 + i] = p[i * 4 + j]; q.t_reg = q.t_reg; home_all(0, ~0u); q.fin = 0; FRCHG(); v_get(e, 16, 0); FRCHG();
			v_matrix(VT, 4, p); v_matrix(VD, 4, e); for (int a = 0; a < 4; a++) { v_get(p + a * 4, 4, 0); FTRV(0); v_put_all(e + a * 4, 4, 0); } v_used(); return;
		}
		if (k >= 1 && k <= 3 && !q.vd) {
			int m = k + 1, h = n < m; v_matrix(VS, m, p); v_places(VT, h ? m - 1 : m, e); v_get(e, h ? m - 1 : m, 4);
			for (int i = 0; i < m; i++) { v_get(p + i * 4, m, 0); FMUL(4, 0); FMOV(0, 8 + i); for (int j = 1; j < m; j++) { if (h && j == m - 1) FADD(j, 8 + i); else { FMOV(j, 0); FMAC(4 + j, 8 + i); } } }
			v_dst(VD, m, 8); v_used(); return;
		}
		if (k == 5 && n == 3 && !q.vd) { v_src(VS, 3, 0xE4, 0); v_src(VT, 3, 0xE4, 4); FMOV(1, 8); FMUL(6, 8); FMOV(2, 9); FMUL(4, 9); FMOV(0, 10); FMUL(5, 10); FMUL(5, 2); FSUB(2, 8); FMUL(6, 0); FSUB(0, 9); FMUL(4, 1); FSUB(1, 10); v_dst(VD, 3, 8); v_used(); return; }
		if (k == 7 && op & 1 << 21) {
			int ls = rt >> 2 & 3, lc = rt & 3; if (FSCA_CALLS) v_leave(op); v_src(VS, 1, 0xE4, 0); v_sine(); if (rt & 16) FNEG(8); for (int i = 0; i < n; i++) { if (i == lc) FMOV(9, 4 + i); else if (i == ls || ls == lc) FMOV(8, 4 + i); else FLDI0(4 + i); } v_dst(VD, n, 4); v_used(); return;
		}
		if (k == 7 && !(op & 1 << 21) && (rt == 0 || rt == 3 || rt == 6 || rt == 7)) {
			v_matrix(VD, n, e); if (rt == 0) { v_matrix(VS, n, p); if ((VS ^ VD) >> 2 & 7) for (int j = 0; j < n; j++) { v_get(p + j * 4, n, 0); v_put_all(e + j * 4, n, 0); } else break; }
			else for (int j = 0; j < n; j++) { for (int i = 0; i < n; i++) if (rt == 7 || (rt == 3 && i == j)) FLDI1(i); else FLDI0(i); v_put_all(e + j * 4, n, 0); } v_used(); return;
		}
		break;
	}
	v_in_c(op, 1);
}
/* ulv.q and usv.q: two halves that are four numbers in a row, for which the SH-4 wants no more than whole words */
static int v_pair(u32 op, u32 b) {
	int h = op >> 26; if ((h != 53 && h != 61) || (op ^ b) & 0xFFFF0001 || !((op ^ b) & 2)) return 0; s16 low = (op & 2 ? op : b) & 0xFFFC, high = (op & 2 ? b : op) & 0xFFFC; if (high != low + 12) return 0;
	vfpu((op & 0x03FF0001) | (h == 53 ? 54u : 62u) << 26 | (u16)low); return 1;
}
#undef VD
#undef VS
#undef VT
