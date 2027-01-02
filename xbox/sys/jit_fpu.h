/* The x87 as floating point code of the SH-4 (part of jit.c), after the one of QRX OS (qrxos/runtimes/jit86fpu.h). Within a block the depth of the
 * register stack is known: the first such instruction compares it with what it was when the block was made. So ST(i) is a fixed place, and up to
 * six of them stay in DR0 to DR10. What memory does not have yet is written before a jump, a call, or the interpreter. R0 to R2 are for anything.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define F(k, m, n) O(0xF000 | (n) << 8 | (m) << 4 | (k))        /* FADD 0, FSUB 1, FMUL 2, FDIV 3, FCMP/EQ 4, FCMP/GT 5; to register n */
#define F1(k, n) O(0xF00D | (n) << 8 | (k) << 4)                /* FSTS 0, FLDS 1, FLOAT 2, FTRC 3, FNEG 4, FABS 5, FSQRT 6, FCNVSD A, FCNVDS B */
#define TO_FPUL(r) O(0x405A | (r) << 8)
#define FROM_FPUL(r) O(0x005A | (r) << 8)
#define C_ST 192
#define C_TOP 320
#define C_WHOLE 324
#define C_FCW 328
#define C_FSW 332
#define C_TAG 340
#define FIELD(off) do { O(0xE000 | (off) / 4); O(0x4008); } while (0)       /* R0 = off; T stays */
#define CPU_GET(off, r) do { FIELD(off); NM(0x000E, r, 14); } while (0)
#define CPU_PUT(off, r) do { FIELD(off); NM(0x0006, 14, r); } while (0)
static struct { int on, no, t, tmem, pr, guess, whole; s8 slot[6]; u32 dirty, tagm, tago, wrote, clock, used[6]; } fp;      /* t: the depth now, tmem: what memory says */
extern char jit_top_asm[], jit_fist_asm[];
static void fp_pr(int on) { if (fp.pr == on) return; fp.pr = on; O(0xE000 | (on ? 12 : 4)); O(0x4028); O(0x406A); }
static void fp_place(int s) { FIELD(C_ST + 8 * s); NM(0x300C, 0, 14); }
static void fp_put(int i) { fp_place(fp.slot[i]); F(10, 2 * i + 1, 0); ADDI(4, 0); F(10, 2 * i, 0); fp.dirty &= ~(1u << i); fp.wrote |= 1u << fp.slot[i]; }
static void fp_lose(void) { memset(fp.slot, -1, sizeof fp.slot); fp.dirty = 0; }
static void fp_sync(void) {                         /* everything where the interpreter has it; T stays */
	if (!fp.on) return;
	for (int i = 0; i < 6; i++) if (fp.dirty >> i & 1) fp_put(i);
	if (fp.t != fp.tmem) { O(0xE100 | fp.t); CPU_PUT(C_TOP, 1); fp.tmem = fp.t; }
	if (fp.tagm) { CPU_GET(C_TAG, 1); O(0xE200 | (~fp.tagm & 255)); NM(0x2009, 1, 2); if (fp.tago) { O(0xE200 | fp.tago); NM(0x600C, 2, 2); NM(0x200B, 1, 2); } NM(0x600C, 1, 1); NM(0x0006, 14, 1); }
	if (fp.wrote) { CPU_GET(C_WHOLE, 1); O(0xE200 | (~fp.wrote & 255)); NM(0x2009, 1, 2); NM(0x600C, 1, 1); NM(0x0006, 14, 1); }
	fp.tagm = fp.tago = fp.wrote = 0; fp_pr(0);
}
static void fp_rest(void) { fp_sync(); fp_lose(); }             /* before code in C */
static int fp_new(u32 lock) {                       /* a free register; lock: bits of those that have to stay */
	int best = 0; u32 cost = ~0u;
	for (int i = 0; i < 6; i++) { u32 k = fp.slot[i] < 0 ? 0 : (fp.dirty >> i & 1 ? 1000 : 1) + (fp.used[i] & 511); if (!(lock >> i & 1) && k < cost) { cost = k; best = i; } }
	if (fp.dirty >> best & 1) fp_put(best); fp.slot[best] = -1; fp.used[best] = ++fp.clock; return best;
}
static int fp_get(int s, u32 lock) {
	int i; for (i = 0; i < 6; i++) if (fp.slot[i] == s) { fp.used[i] = ++fp.clock; return i; }
	i = fp_new(lock); fp_place(s); F(9, 0, 2 * i + 1); F(8, 0, 2 * i); fp.slot[i] = s; return i;
}
static void fp_bind(int i, int s) { for (int k = 0; k < 6; k++) if (k != i && fp.slot[k] == s) { fp.slot[k] = -1; fp.dirty &= ~(1u << k); } fp.slot[i] = s; fp.dirty |= 1u << i; fp.wrote |= 1u << s; }     /* register i is the new value of place s */
static void fp_push(int i) { fp.t = (fp.t - 1) & 7; u32 m = 1u << fp.t; fp.tagm |= m; fp.tago |= m; fp_bind(i, fp.t); }
static void fp_pop(void) { u32 m = 1u << fp.t; for (int k = 0; k < 6; k++) if (fp.slot[k] == fp.t) { if (jit_keep_empty && fp.dirty >> k & 1) fp_put(k); fp.slot[k] = -1; fp.dirty &= ~(1u << k); } fp.tagm |= m; fp.tago &= ~m; fp.wrote |= m; fp.t = (fp.t + 1) & 7; }
/* what an instruction does to the depth; 99: not known */
static int fp_delta(const Ins *i) {
	static const s8 mem_[8][8] = { { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 99, 0, 1, 99, 0, 99, 0 }, { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 1, 0, 1, 99, -1, 99, 1 }, { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 1, 0, 1, 99, 99, 99, 0 }, { 0, 0, 0, 1, 0, 0, 0, 0 }, { -1, 1, 0, 1, -1, -1, 1, 1 } };
	static const s8 misc[32] = { 0, 0, 99, 99, 0, 0, 99, 99, -1, -1, -1, -1, -1, -1, -1, 99, 0, 1, -1, 1, -1, 0, 99, 99, 0, 1, 0, -1, 0, 0, 0, 0 };
	int n = i->reg, r = i->rm; if (i->mod != 3) return mem_[i->op & 7][n];
	switch (i->op) { case 0xD8: case 0xDC: return n == 3; case 0xD9: return n == 0 ? -1 : n == 1 || (n == 2 && !r) ? 0 : n >= 4 ? misc[(n - 4) * 8 + r] : 99; case 0xDA: return n < 4 ? 0 : n == 5 && r == 1 ? 2 : 99;
	case 0xDB: return n < 4 || n == 5 || n == 6 ? 0 : 99; case 0xDD: return n == 0 || n == 2 || n == 4 ? 0 : n == 3 || n == 5 ? 1 : 99; case 0xDE: return n == 3 ? 2 : 1; default: return n == 4 ? 0 : 1; }
}
static void fp_start(int k) {
	if (fp.on) return; CPU_GET(C_TOP, 0); O(0x8800 | fp.guess); u16 *b = p; O(0x8900); lit(op_[k].at, 0); lit((u32)jit_top_asm, 1); O(0x412B); O(0x0009); *b |= p - b - 2;
	fp.on = 1; fp.t = fp.tmem = fp.guess; fp.tagm = fp.tago = fp.wrote = fp.dirty = 0; fp.pr = 0; fp_lose();
}
/* the operand in memory as a double: kind 0 float, 1 int32, 2 double, 3 int16 */
static int fp_mem(const Ins *i, int kind, u32 lock) {
	int q = fp_new(lock); Ad a = address(i);
	if (kind == 2 && careful) { Ins h = *i; load(&a, 4, 2); TO_FPUL(2); F1(0, 2 * q + 1); h.disp += 4; a = address(&h); load(&a, 4, 2); TO_FPUL(2); F1(0, 2 * q); return q; }
	if (kind == 2) { whole(&a); F(9, 0, 2 * q + 1); F(8, 0, 2 * q); return q; }
	load(&a, kind == 3 ? 2 : 4, 2); TO_FPUL(2); fp_pr(1); F1(kind ? 2 : 10, 2 * q); return q;
}
static void fp_arith(int op, int d, int s, int tmp) {           /* place d = d op register s (tmp: which may be changed), op as in the instruction */
	int r = fp_get(d, 1u << s); fp_pr(1);
	switch (op) { case 0: F(0, 2 * s, 2 * r); break; case 1: F(2, 2 * s, 2 * r); break; case 4: F(1, 2 * s, 2 * r); break; case 6: F(3, 2 * s, 2 * r); break;
	default: if (!tmp) { int n = fp_new(1u << s | 1u << r); F(12, 2 * s, 2 * n); F(12, 2 * s + 1, 2 * n + 1); s = n; } F(op == 5 ? 1 : 3, 2 * r, 2 * s); r = s; }
	fp_bind(r, d);
}
static void fp_compare(int a, int b) {
	u16 *x, *y, *z; fp_pr(1);
	O(0xE200); F(5, 2 * b, 2 * a); x = p; O(0x8900); O(0xE201); F(5, 2 * a, 2 * b); y = p; O(0x8900); O(0xE240); F(4, 2 * a, 2 * b); z = p; O(0x8900); O(0xE245);
	*x |= p - x - 2; *y |= p - y - 2; *z |= p - z - 2; O(0x4218);
	CPU_GET(C_FSW, 1); imm(0xFFFFBA00, 0); ADDI(127, 0); ADDI(127, 0); ADDI(1, 0); NM(0x2009, 1, 0); NM(0x200B, 1, 2); CPU_PUT(C_FSW, 1);
}
/* R2 (R1: the upper half, for 64 bits) = register r as a whole number, rounded as the control word wants it: to the nearest or towards 0 here, the rest in C */
static void fp_fist(int r, int bits) {
	int q = fp_new(1u << r), s = fp.slot[r], stale = fp.wrote >> s & 1; u16 *cut, *bad[6], *done[2]; int b = 0; fp_pr(1);
	if (bits == 64 && !stale) { CPU_GET(C_WHOLE, 1); O(0xE200 | (1 << s & 255)); NM(0x2008, 1, 2); bad[b++] = p; O(0x8B00); }
	CPU_GET(C_FCW, 1); O(0xE00C); O(0x4018); NM(0x2009, 1, 0); NM(0x2008, 1, 1); cut = p; O(0x8B00);
	O(0xE000); TO_FPUL(0); F1(0, 2 * q + 1); lit(0x43380000, 1); TO_FPUL(1); F1(0, 2 * q); F(0, 2 * r, 2 * q); F1(1, 2 * q + 1); FROM_FPUL(2); F1(1, 2 * q); FROM_FPUL(0);      /* added to 2^52 + 2^51 it is in the lower half */
	O(0x4211); O(0x8900 | 0); ADDI(-1, 1); NM(0x3000, 0, 1); bad[b++] = p; O(0x8B00);      /* below zero the upper half is one less */
	u16 *j = p; O(0xA000); O(0x0009); *cut |= p - cut - 2;
	NM(0x3000, 0, 1); bad[b++] = p; O(0x8B00); F1(3, 2 * r); FROM_FPUL(2); lit(0x7FFFFFFF, 1); NM(0x3000, 1, 2); bad[b++] = p; O(0x8900); NM(0x6007, 1, 1); NM(0x3000, 1, 2); bad[b++] = p; O(0x8900);
	*j |= p - j - 2; if (bits == 16) { NM(0x600F, 1, 2); NM(0x3000, 1, 2); bad[b++] = p; O(0x8B00); } if (bits == 64) { MOV(2, 1); O(0xE0E1); NM(0x400C, 1, 0); }
	done[0] = p; O(0xA000); O(0x0009); for (int k = 0; k < b; k++) *bad[k] |= (p - bad[k] - 2) & 255;
	fp_place(s); F(10, 2 * r + 1, 0); ADDI(4, 0); F(10, 2 * r, 0); imm(s | stale << 7 | bits << 8, 2); lit((u32)jit_fist_asm, 1); O(0x410B); O(0x0009);
	*done[0] |= p - done[0] - 2;
}
static int fp_native(int k) {
	static const u32 consts[7][2] = { { 0x3FF00000, 0 }, { 0x400A934F, 0x0979A371 }, { 0x3FF71547, 0x652B82FE }, { 0x400921FB, 0x54442D18 }, { 0x3FD34413, 0x509F79FF }, { 0x3FE62E42, 0xFEFA39EF }, { 0, 0 } };
	const Ins *in = &op_[k].i; int n = in->reg, op = in->op & 7, i = in->rm, r, T, m;
	if (in->mod != 3) {
		static const s8 kind[8] = { 0, 0, 1, 1, 2, 2, 3, 3 }; int arith = !(op & 1); Ad a;
		if (op == 1 && n == 5) { a = address(in); load(&a, 2, 1); NM(0x600D, 1, 1); CPU_PUT(C_FCW, 1); return 1; }
		if (op == 1 && n == 7) { a = address(in); if (careful) { whole(&a); MOV(0, 2); CPU_GET(C_FCW, 1); MOV(2, 0); a.r = a.r0 = a.d = 0; store(&a, 2, 1); } else { whole(&a); MOV(0, 2); CPU_GET(C_FCW, 1); NM(0x2001, 2, 1); } return 1; }
		if (!arith && n && !((op == 1 || op == 5 || op == 3 || op == 7) && (n == 2 || n == 3)) && !(op == 7 && n == 7)) return 0;
		if (op == 7 && n == 7 && fp.whole) return 0;
		if (op == 1 && n == 1) return 0;
		fp_start(k);
		if (arith) { m = fp_mem(in, kind[op], 0); T = fp.t; if (n == 2 || n == 3) { i = fp_get(T, 1u << m); fp_compare(i, m); if (n == 3) fp_pop(); } else fp_arith(n, T, m, 1); }
		else if (!n) fp_push(fp_mem(in, kind[op], 0));
		else {
			r = fp_get(fp.t, 0);
			if (op == 1) { fp_pr(1); F1(11, 2 * r); FROM_FPUL(1); a = address(in); store(&a, 4, 1); }
			else if (op == 5) { a = address(in); if (careful) { Ins h = *in; h.disp += 4; F1(1, 2 * r + 1); FROM_FPUL(1); store(&a, 4, 1); a = address(&h); F1(1, 2 * r); FROM_FPUL(1); store(&a, 4, 1); } else { whole(&a); F(10, 2 * r + 1, 0); ADDI(4, 0); F(10, 2 * r, 0); } }
			else if (n == 7) { Ins h = *in; h.disp += 4; fp_fist(r, 64); O(0x2F16); forget_near(); MOV(2, 1); a = address(in); store(&a, 4, 1); O(0x61F6); a = address(&h); store(&a, 4, 1); fp_pop(); return 1; }
			else { fp_fist(r, op == 3 ? 32 : 16); forget_near(); MOV(2, 1); a = address(in); store(&a, op == 3 ? 4 : 2, 1); }
			if (n == 3) fp_pop();
		}
		return 1;
	}
	if (op == 7 && n == 4 && !i) {                  /* the status to AX */
		if (!fp.on) { CPU_GET(C_TOP, 2); CPU_GET(C_FSW, 1); O(0x4218); O(0x4208); O(0x4200); NM(0x200B, 1, 2); put(EAX, 2, 1); return 1; } CPU_GET(C_FSW, 1); if (fp.t) { imm(fp.t << 11, 0); NM(0x200B, 1, 0); } put(EAX, 2, 1); return 1; }
	switch (op) { case 0: case 4: case 6: break; case 1: if (n < 1 || (n == 1 && !fp.whole) || (n == 4 && i < 2) || (n == 5 && i < 7) || (n == 7 && i == 2)) break; return 0;
	case 2: if (n == 5 && i == 1) break; return 0; case 5: if (n >= 2 && n <= 5) break; return 0; default: return 0; }
	if ((op == 6 && n == 3 && i != 1) || (op == 6 && n == 2) || (op == 4 && (n == 2 || n == 3))) return 0;
	if (fp.whole && ((op == 1 && n == 0) || (op == 5 && n < 4))) return 0;
	fp_start(k); T = fp.t; int s = (T + i) & 7;
	if (op == 0 || op == 4 || op == 6) {
		static const u8 map[8] = { 0, 1, 2, 3, 5, 4, 7, 6 }; int a = fp_get(T, 0), b = fp_get(s, 1u << a);
		if (n == 2 || n == 3) { fp_compare(a, b); if (n == 3) { fp_pop(); if (op == 6) fp_pop(); } } else if (!op) fp_arith(n, T, b, 0); else { fp_arith(map[n], s, a, 0); if (op == 6) fp_pop(); }
	} else if (op == 2) { int a = fp_get(T, 0), b = fp_get((T + 1) & 7, 1u << a); fp_compare(a, b); fp_pop(); fp_pop(); }
	else if (op == 5) { int a = fp_get(T, 0); if (n < 4) { if (i) { r = fp_new(1u << a); F(12, 2 * a, 2 * r); F(12, 2 * a + 1, 2 * r + 1); fp_bind(r, s); } fp.tagm |= 1u << s; fp.tago |= 1u << s; if (n == 3) fp_pop(); } else { fp_compare(a, fp_get(s, 1u << a)); if (n == 5) fp_pop(); } }
	else if (n == 0) { int a = fp_get(s, 0); r = fp_new(1u << a); F(12, 2 * a, 2 * r); F(12, 2 * a + 1, 2 * r + 1); fp_push(r); }
	else if (n == 1) { if (i) { int a = fp_get(T, 0), b = fp_get(s, 1u << a); fp.slot[a] = s; fp.slot[b] = T; fp.dirty |= 1u << a | 1u << b; fp.wrote |= 1u << s | 1u << T; } }
	else if (n == 5) { r = fp_new(0); imm(consts[i][0], 2); TO_FPUL(2); F1(0, 2 * r); if (consts[i][1] != consts[i][0]) { imm(consts[i][1], 2); TO_FPUL(2); } F1(0, 2 * r + 1); fp_push(r); }
	else { r = fp_get(T, 0); fp_pr(1); F1(n == 7 ? 6 : i ? 5 : 4, 2 * r); fp.dirty |= 1u << r; fp.wrote |= 1u << T; }
	return 1;
}
