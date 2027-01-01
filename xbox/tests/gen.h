/* Random instructions for the tests. Memory is only touched at DATA. (c) 2026 Pascal Papara. GPL v3 or later. */
#define DATA 0x03000000u
#define CODE 0x03010000u
static u64 seed_ = 1; static u32 rnd(void) { seed_ = seed_ * 6364136223846793005ull + 1442695040888963407ull; return seed_ >> 32; }
static u8 *at_; static void b1(u32 v) { *at_++ = v; } static void b4(u32 v) { memcpy(at_, &v, 4); at_ += 4; }
static u32 gen_undefined;                           /* flags that a real processor leaves undefined */
static int gen_align = 1; static int gen_shapes = 1;                          /* other ways to an address than a plain one */
/* an operand: a register, or memory. With shapes the registers EBX and ECX have to hold small numbers */
static void operand(int reg, int registers, int align) {
	u32 r = rnd();
	if (registers && r & 1) { int m = rnd() & 7; if (registers == 1) while (m == ESP) m = rnd() & 7; b1(0xC0 | reg << 3 | m); return; }
	if (align < gen_align) align = gen_align; 	u32 a = DATA + 256 + (rnd() & 255 & ~(align - 1));
	if (!gen_shapes || r & 2) { b1(reg << 3 | 5); b4(a); }
	else if (r & 4) { b1(0x80 | reg << 3 | EBX); b4(a); } else { b1(0x84 | reg << 3); b1((r >> 8 & 1) << 6 | ECX << 3 | EBX); b4(a); }
}
static const u32 nice_[] = { 0, 1, 2, 31, 32, 127, 128, 255, 256, 32767, 32768, 65535, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFFFF80, 0xFFFF8000, 0x12345678 };
static u32 number(void) { u32 r = rnd(); return r & 3 ? rnd() : nice_[(r >> 8) % 18]; }
static void gen_int(void) {
	int w, r; u32 k; gen_undefined = 0;
#define REGN(v) do { v = rnd() & 7; } while (v == ESP)
#define ANY(v) do { v = rnd() & 7; } while (w && v == ESP)
	w = rnd() % 5; int o16 = w == 1; w = w != 0; 
	switch (rnd() % 30) {
	case 0: case 1: case 2: k = rnd() & 7; if (o16) b1(0x66); b1(k << 3 | (rnd() & 2) | w); ANY(r); operand(r, w ? 1 : 2, 1); if (k == 1 || k == 4 || k == 6) gen_undefined = AF; break;
	case 3: case 4: k = rnd() & 7; if (o16) b1(0x66); if (w && rnd() & 1) { b1(0x83); operand(k, 1, 1); b1(number()); } else { b1(0x80 | w); operand(k, w ? 1 : 2, 1); u32 v = number(); if (!w) b1(v); else if (o16) { b1(v); b1(v >> 8); } else b4(v); } if (k == 1 || k == 4 || k == 6) gen_undefined = AF; break;
	case 5: k = rnd() & 7; if (o16) b1(0x66); b1(k << 3 | 4 | w); { u32 v = number(); if (!w) b1(v); else if (o16) { b1(v); b1(v >> 8); } else b4(v); } if (k == 1 || k == 4 || k == 6) gen_undefined = AF; break;
	case 6: REGN(r); if (o16) b1(0x66); b1(0x40 | (rnd() & 8) | r); break;
	case 7: if (o16) b1(0x66); b1(0xFE | w); operand(rnd() & 1, w ? 1 : 2, 1); break;
	case 8: if (o16) b1(0x66); b1(0x84 | w); ANY(r); operand(r, w ? 1 : 2, 1); gen_undefined = AF; break;
	case 9: if (o16) b1(0x66); b1(0x88 | (rnd() & 2) | w); ANY(r); operand(r, w ? 1 : 2, 1); break;
	case 10: if (o16) b1(0x66); b1(0x86 | w); ANY(r); operand(r, w ? 1 : 2, 1); break;
	case 11: { int at = rnd() & 7; if (o16) b1(0x66); k = rnd() % 3; int c = rnd() & 31; b1((k ? k == 1 ? 0xD0 : 0xD2 : 0xC0) | w); operand(at, w ? 1 : 2, 1); if (!k) b1(c); gen_undefined = AF | OF; if ((at & 4) && !(w && !o16)) gen_undefined |= CF; break; }
	case 12: if (o16) b1(0x66); b1(0xF6 | w); k = 2 + rnd() % 6; operand(k, w ? 1 : 2, 1); gen_undefined = k == 2 ? 0 : k == 3 ? 0 : k < 6 ? SF | ZF | AF | PF : SF | ZF | AF | PF | CF | OF; break;
	case 13: if (o16) b1(0x66); b1(0xF6 | w); operand(0, w ? 1 : 2, 1); { u32 v = number(); if (!w) b1(v); else if (o16) { b1(v); b1(v >> 8); } else b4(v); } gen_undefined = AF; break;
	case 14: if (o16) b1(0x66); b1(0x0F); b1(0xAF); REGN(r); operand(r, 1, 1); gen_undefined = SF | ZF | AF | PF; break;
	case 15: if (o16) b1(0x66); k = rnd() & 1; b1(k ? 0x69 : 0x6B); REGN(r); operand(r, 1, 1); if (k && !o16) b4(number()); else { b1(rnd()); if (k) b1(rnd()); } gen_undefined = SF | ZF | AF | PF; break;
	case 16: b1(0x0F); b1(0x90 | (rnd() & 15)); operand(0, 2, 1); break;
	case 17: if (o16) b1(0x66); b1(0x0F); b1(0x40 | (rnd() & 15)); REGN(r); operand(r, 1, 1); break;
	case 18: k = rnd() & 3; if (o16) b1(0x66); b1(0x0F); b1(0xB6 | (k & 1) | (k & 2) << 2); REGN(r); operand(r, k & 1 ? 1 : 2, 1); break;
	case 19: if (o16) b1(0x66); b1(0x8D); REGN(r); k = rnd(); b1(0x84 | r << 3); k = k >> 8 & 255; if ((k & 7) == ESP) k ^= 1; b1(k); b4(number()); break;
	case 20: b1(0x0F); REGN(r); b1(0xC8 | r); break;
	case 21: if (o16) b1(0x66); k = rnd() & 3; b1(0x0F); b1(k & 1 ? 0xBA : 0xA3 | (k >> 1) << 3 | (rnd() & 1) << 4); if (k & 1) { operand(4 + (rnd() & 3), 1, 1); b1(rnd() & (o16 ? 15 : 31)); } else { int m; REGN(r); REGN(m); b1(0xC0 | r << 3 | m); } gen_undefined = OF | SF | AF | PF; break;
	case 22: k = rnd() & 3; b1(0x0F); b1(0xA4 | (k & 1) | (k & 2) << 2); REGN(r); operand(r, 1, 1); if (!(k & 1)) b1(rnd() & 31); gen_undefined = AF | OF; break;
	case 23: if (o16) b1(0x66); b1(0x0F); b1(0xBC | (rnd() & 1)); REGN(r); operand(r, 1, 1); gen_undefined = CF | OF | SF | AF | PF; break;
	case 24: if (o16) b1(0x66); b1(rnd() & 1 ? 0x98 : 0x99); break;
	case 25: k = rnd() % 5; b1(k == 0 ? 0xF5 : k == 1 ? 0xF8 : k == 2 ? 0xF9 : k == 3 ? 0x9E : 0x9F); break;
	case 26: if (o16) b1(0x66); b1(0x0F); b1(0xB0 | (rnd() & 1) * 0x10 | w); ANY(r); operand(r, w ? 1 : 2, 1); break;
	case 27: if (o16) b1(0x66); b1(w ? 0xB8 | (r = rnd() & 7, r == ESP ? 0 : r) : 0xB0 | (rnd() & 7)); { u32 v = number(); if (!w) b1(v); else if (o16) { b1(v); b1(v >> 8); } else b4(v); } break;
	case 28: if (o16) b1(0x66); b1(0xC6 | w); operand(0, w ? 1 : 2, 1); { u32 v = number(); if (!w) b1(v); else if (o16) { b1(v); b1(v >> 8); } else b4(v); } break;
	case 29: if (o16) b1(0x66); REGN(r); b1(0x90 | r); break;
	}
}
static void gen_sse(void) {
	static const u8 a[] = { 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x28, 0x29, 0x2A, 0x2C, 0x2D, 0x2E, 0x2F, 0x50, 0x51, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5C, 0x5D, 0x5E, 0x5F, 0xC2, 0xC6 };
	int op = a[rnd() % sizeof a], s = rnd() & 1 && !(op == 0x12 || op == 0x13 || op == 0x14 || op == 0x15 || op == 0x16 || op == 0x17 || op == 0x28 || op == 0x29 || op == 0x2E || op == 0x2F || op == 0x50 || (op >= 0x54 && op < 0x58) || op == 0xC6);
	if (op == 0x2A || op == 0x2C || op == 0x2D) s = 1;
	gen_undefined = 0; if (s) b1(0xF3); b1(0x0F); b1(op); int r = rnd() & 7; if ((op == 0x2C || op == 0x2D || op == 0x50) && r == ESP) r = 0;
	int only = op == 0x13 || op == 0x17, gp = op == 0x2A;
	if (op == 0x50) b1(0xC0 | r << 3 | (rnd() & 7)); else operand(r, only ? 0 : gp ? 1 : 2, 16);
	if (op == 0xC2) b1(rnd() & 7); if (op == 0xC6) b1(rnd());
}
static void gen_mmx(void) {
	static const u8 a[] = { 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6E, 0x6F, 0x70, 0x74, 0x75, 0x76, 0x7E, 0x7F, 0xD1, 0xD2, 0xD3, 0xD5, 0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF1, 0xF2, 0xF3, 0xF5, 0xF6, 0xF8, 0xF9, 0xFA, 0xFC, 0xFD, 0xFE, 0x71, 0x72, 0x73, 0xC4, 0xC5, 0xD7 };
	int op = a[rnd() % sizeof a]; gen_undefined = 0; b1(0x0F); b1(op);
	if (op >= 0x71 && op <= 0x73) { int k = 2 + (rnd() % 3) * 2; if (op == 0x73 && k == 4) k = 6; b1(0xC0 | k << 3 | (rnd() & 7)); b1(rnd() % 70); return; }
	if (op == 0xD7 || op == 0xC5) { int r; do r = rnd() & 7; while (r == ESP); b1(0xC0 | r << 3 | (rnd() & 7)); if (op == 0xC5) b1(rnd() & 3); return; }
	operand(rnd() & 7, op == 0x6E || op == 0x7E || op == 0xC4 ? 1 : 2, 8); if (op == 0x70) b1(rnd()); if (op == 0xC4) b1(rnd() & 3);
}
static void gen_x87(void) {                         /* eight numbers are on the stack, and stay there */
	static const u8 form[] = { 0xD8, 0xDC, 0xDA, 0xDE }; u32 k = rnd() % 15; gen_undefined = 0;
	switch (k) {
	case 0: case 1: b1(form[rnd() & 3]); { int r; do r = rnd() & 7; while (r == 2 || r == 3); operand(r, 0, 8); } break;
	case 2: case 3: b1(0xD8); { int r; do r = rnd() & 7; while (r == 2 || r == 3); b1(0xC0 | r << 3 | (rnd() & 7)); } break;
	case 4: b1(0xDC); { int r; do r = rnd() & 7; while (r == 2 || r == 3); b1(0xC0 | r << 3 | (rnd() & 7)); } break;
	case 5: b1(0xD9); b1(0xC8 | (rnd() & 7)); break;
	case 6: b1(0xD9); b1(0xE0 | (rnd() & 1)); break;
	case 7: b1(0xD9); operand(2, 0, 4); break; case 8: b1(0xDD); operand(2, 0, 8); break; case 9: b1(0xDB); operand(2, 0, 4); break;
	case 10: b1(0xDB); b1(0xE8 | (rnd() & 8) | (rnd() & 7)); break;
	case 11: b1(0xD9); b1(0xFA); break; case 12: b1(0xD9); b1(0xFC); break;
	case 13: b1(0xDD); b1(0xD0 | (rnd() & 7)); break;
	case 14: b1(0xDA | (rnd() & 1)); b1(0xC0 | (rnd() & 3) << 3 | (rnd() & 7)); break;
	}
}
