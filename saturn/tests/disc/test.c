/* A Saturn program for the tests. Every part of the machine a game needs is used once: both VDPs, the
 * controller, the sound chip, the CD block, interrupts, DMA, the second CPU and the divider.
 * The picture changes with the frame number only, so that two emulators can be compared. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32;
typedef signed char s8; typedef short s16; typedef int s32;
#include "font.h"
#define R8(a) (*(volatile u8 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define R32(a) (*(volatile u32 *)(a))
#define VDP1 0x25C00000
#define V1R(n) R16(0x25D00000 + (n))
#define VDP2 0x25E00000
#define CRAM 0x25F00000
#define V2R(n) R16(0x25F80000 + (n))
#define RGB(r,g,b) (0x8000 | (b) << 10 | (g) << 5 | (r))
#define TEXT (VDP2 + 0x10000)        /* map of the text screen */
#define BACK (VDP2 + 0x14000)        /* map of the scrolling screen */

static const u16 sine[65] = { 0,402,804,1205,1606,2006,2404,2801,3196,3590,3981,4370,4756,5139,5520,5897,6270,6639,7005,7366,7723,8076,8423,8765,9102,9434,9760,10080,10394,10702,11003,11297,11585,11866,12140,12406,12665,12916,13160,13395,13623,13842,14053,14256,14449,14635,14811,14978,15137,15286,15426,15557,15679,15791,15893,15986,16069,16143,16207,16261,16305,16340,16364,16379,16384 };
static int isin(int a) { a &= 255; int s = a & 128 ? -1 : 1; a &= 127; return s * sine[a > 64 ? 128 - a : a]; }
#define icos(a) isin((a) + 64)

volatile u32 vblanks, hits, slave_done, slave_in;
extern u32 _bss, _bss_end;
void vblank_in(void) { vblanks++; }
void sprite_end(void) { hits++; }

static void print(int x, int y, const char *s, int pal) {
	volatile u16 *m = (volatile u16 *)TEXT + y * 64 + x;
	while (*s) *m++ = pal << 12 | (*s++ - 32);
}
static void hex(int x, int y, u32 v, int n, int pal) {
	char b[9]; b[n] = 0;
	while (n--) { b[n] = "0123456789ABCDEF"[v & 15]; v >>= 4; }
	print(x, y, b, pal);
}
static void screens(void) {
	V2R(0x00) = 0x0000;                                   /* off while it is prepared, 320x224 */
	V2R(0x0E) = 0x1000;                                   /* RAMCTL: colour RAM mode 1, 2048 colours */
	for (u32 a = 0; a < 0x80000; a += 4) R32(VDP2 + a) = 0;
	for (int i = 0; i < 96; i++) for (int y = 0; y < 8; y++) { /* the font, 4 bits per dot */
		u32 v = 0; for (int x = 0; x < 8; x++) v = v << 4 | (font[i][y] >> (7 - x) & 1 ? 1 : 0);
		R32(VDP2 + i * 32 + y * 4) = v;
	}
	for (int i = 0; i < 16; i++) for (int n = 0; n < 64; n++) /* 16 patterns of 8 bits per dot */
		R8(VDP2 + 0x2000 + i * 64 + n) = 16 + (((n & 7) + (n >> 3) + i * 2) & 31) + (i & 3) * 32;
	for (int p = 0; p < 16; p++) for (int c = 0; c < 16; c++) R16(CRAM + (p * 16 + c) * 2) = c ? RGB(31 - p, 16 + p, (p * 8) & 31) : 0;
	for (int c = 0; c < 256; c++) R16(CRAM + 0x200 + c * 2) = RGB((c >> 1) & 31, (c * 3) & 31, 31 - ((c >> 2) & 31));
	for (int c = 0; c < 256; c++) R16(CRAM + 0x400 + c * 2) = RGB(c & 31, (c >> 3) & 31, (c * 5) & 31);
	for (int i = 0; i < 64 * 64; i++) R16(TEXT + i * 2) = 0;
	for (int i = 0; i < 64 * 64; i++) R16(BACK + i * 2) = 0x1000 | ((((i & 63) ^ (i >> 6)) & 15) << 1) + 0x100 | ((i & 3) << 10);
	V2R(0x10) = 0x0F44; V2R(0x12) = 0xFFFF; V2R(0x14) = 0x1555; V2R(0x16) = 0xFFFF; V2R(0x18) = 0xFFFF; V2R(0x1A) = 0xFFFF; V2R(0x1C) = 0xFFFF; V2R(0x1E) = 0xFFFF;
	V2R(0x28) = 0x1000;                                   /* CHCTLA: NBG0 16 colours, NBG1 256, both 1x1 */
	V2R(0x30) = 0x8000;                                   /* PNCN0: 1 word */
	V2R(0x32) = 0x8000;                                   /* PNCN1: 1 word, with flip */
	V2R(0x34) = 0; V2R(0x3A) = 0; V2R(0x3C) = 0;
	V2R(0x40) = 0x0808; V2R(0x42) = 0x0808;               /* maps of NBG0 (0x10000 / 0x2000) */
	V2R(0x44) = 0x0A0A; V2R(0x46) = 0x0A0A;
	V2R(0x70) = 0; V2R(0x74) = 0; V2R(0x78) = 1; V2R(0x7A) = 0; V2R(0x7C) = 1; V2R(0x7E) = 0;
	V2R(0x80) = 0; V2R(0x84) = 0; V2R(0x88) = 1; V2R(0x8A) = 0; V2R(0x8C) = 1; V2R(0x8E) = 0;
	V2R(0xAC) = 0x0003; V2R(0xAE) = 0; R16(VDP2 + 0x7FFFE) = 0; /* back colour */
	V2R(0xAC) = 3; V2R(0xAE) = 0xFFFF;
	V2R(0xE0) = 0x0020;                                   /* SPCTL: type 0, RGB allowed */
	V2R(0xE4) = 0x0010;                                   /* CRAOFA: NBG1 from colour 256 */
	V2R(0xE6) = 0x0020;                                   /* CRAOFB: sprites from colour 512 */
	V2R(0xF0) = 0x0505; V2R(0xF2) = 0x0505; V2R(0xF4) = 0x0505; V2R(0xF6) = 0x0505;
	V2R(0xF8) = 0x0207;                                   /* NBG0 over the sprites, NBG1 below */
	V2R(0x20) = 0x0003 | 0x0200;
	V2R(0xEC) = 0; V2R(0x110) = 0; V2R(0x112) = 0; V2R(0x100) = 0;
	V2R(0x108) = 0x0F00;
	V2R(0x00) = 0x8000;
}
static u32 cmd;
static volatile u16 *command(void) { volatile u16 *c = (volatile u16 *)(VDP1 + cmd); cmd += 32; for (int i = 0; i < 16; i++) c[i] = 0; return c; }
static void corners(volatile u16 *c, const s16 *p, int n) { for (int i = 0; i < n * 2; i++) c[6 + i] = p[i]; }
static void sprites(int f) {
	cmd = 0;
	volatile u16 *c = command(); c[0] = 9; c[10] = 319; c[11] = 223;     /* system clip */
	c = command(); c[0] = 10; c[6] = 160; c[7] = 112;                    /* local coordinates */
	c = command(); c[0] = 8; c[6] = 8; c[7] = 8; c[10] = 311; c[11] = 215;   /* user clip */
	/* normal sprite: 16 colours of a bank, then colours in a table, 256 colours, RGB */
	static const u16 tex[] = { 0x1000, 0x1200, 0x1400, 0x1800 };
	static const u16 mode[] = { 0x0080 | 0 << 3, 0x0080 | 1 << 3, 0x0080 | 4 << 3, 0x0080 | 5 << 3 };
	static const u16 colr[] = { 0x0010, 0x0400, 0x0000, 0 };
	for (int i = 0; i < 4; i++) {
		c = command(); c[0] = 0x0000 | (i & 3) << 4; c[2] = mode[i] & ~0x80; c[3] = colr[i]; c[4] = tex[i] * 8 / 8; c[5] = 4 << 8 | 32;
		c[6] = -140 + i * 40; c[7] = -100 + (isin(f * 2 + i * 32) >> 11);
	}
	/* scaled */
	c = command(); c[0] = 1; c[2] = 4 << 3; c[4] = tex[2]; c[5] = 4 << 8 | 32; c[6] = -140; c[7] = -40; c[10] = -140 + 16 + (f & 63); c[11] = -40 + 64;
	/* turned, with half brightness */
	for (int k = 0; k < 3; k++) {
		int a = f * 2 + k * 85, r = 28, x = -20 + k * 60, y = 0;
		s16 p[8]; for (int i = 0; i < 4; i++) { p[i * 2] = x + (icos(a + i * 64) * r >> 14); p[i * 2 + 1] = y + (isin(a + i * 64) * r >> 14); }
		c = command(); c[0] = 2; c[2] = (k == 2 ? 5 : 5) << 3 | (k == 1 ? 3 : k == 2 ? 4 : 0); c[4] = tex[3]; c[5] = 4 << 8 | 32; corners(c, p, 4);
		c[14] = 0x3000 / 8;
	}
	/* polygons: plain, gouraud, mesh, half transparent; line and frame */
	static const s16 p1[] = { -140,40, -90,50, -100,90, -150,80 }, p2[] = { -80,40, -20,40, -20,90, -80,90 };
	static const s16 p3[] = { -10,40, 40,40, 40,90, -10,90 }, p4[] = { 50,40, 110,40, 110,90, 50,90 };
	c = command(); c[0] = 4; c[2] = 0xC0; c[3] = RGB(31, 8, 0); corners(c, p1, 4);
	c = command(); c[0] = 4; c[2] = 0xC4; c[3] = RGB(16, 16, 16); c[14] = 0x3000 / 8; corners(c, p2, 4);
	c = command(); c[0] = 4; c[2] = 0x1C0; c[3] = RGB(0, 31, 8); corners(c, p3, 4);
	c = command(); c[0] = 4; c[2] = 0xC0; c[3] = RGB(0, 0, 31); corners(c, p4, 4);
	c = command(); c[0] = 4; c[2] = 0xC3; c[3] = RGB(31, 31, 0); c[6] = 30; c[7] = 50; c[8] = 80; c[9] = 50; c[10] = 80; c[11] = 80; c[12] = 30; c[13] = 80;
	c = command(); c[0] = 5; c[2] = 0xC0; c[3] = RGB(31, 31, 31); static const s16 p5[] = { 118,42, 150,42, 150,90, 118,90 }; corners(c, p5, 4);
	c = command(); c[0] = 6; c[2] = 0xC0; c[3] = RGB(31, 0, 31); c[6] = 118; c[7] = 42; c[8] = 150; c[9] = 90;
	/* clipped by the user window */
	c = command(); c[0] = 4; c[2] = 0x4C0; c[3] = RGB(20, 20, 31); c[6] = 120; c[7] = -110; c[8] = 170; c[9] = -110; c[10] = 170; c[11] = -80; c[12] = 120; c[13] = -80;
	c = command(); c[0] = 0x8000;
}
static void textures(void) {
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int edge = x == 0 || y == 0 || x == 31 || y == 31, d = (x - 16) * (x - 16) + (y - 16) * (y - 16), out = d > 240 && !edge;
		int v = out ? 0 : edge ? 15 : 1 + ((x + y) & 7) + (x > y ? 6 : 0);
		volatile u8 *p = (volatile u8 *)(VDP1 + 0x8000 + y * 16 + (x >> 1)), *q = p + 0x1000;
		if (x & 1) { *p |= v; *q |= v; } else { *p = v << 4; *q = v << 4; }
		R8(VDP1 + 0xA000 + y * 32 + x) = out ? 0 : 1 + ((x * 8) ^ (y * 4)) % 255;
		R16(VDP1 + 0xC000 + y * 64 + x * 2) = out ? 0 : RGB(x, y, 31 - x);
	}
	for (int i = 0; i < 16; i++) R16(VDP1 + 0x2000 + i * 2) = RGB(i * 2, 31 - i * 2, 10);
	R16(VDP1 + 0x3000) = RGB(31, 0, 0); R16(VDP1 + 0x3002) = RGB(0, 31, 0); R16(VDP1 + 0x3004) = RGB(0, 0, 31); R16(VDP1 + 0x3006) = RGB(31, 31, 31);
}
/* the CD block, spoken to directly */
static int cd(u16 a, u16 b, u16 c, u16 d, u16 *r) {
	int t = 100000;
	R16(0x25890008) = ~1;
	R16(0x25890018) = a; R16(0x2589001C) = b; R16(0x25890020) = c; R16(0x25890024) = d;
	while (!(R16(0x25890008) & 1) && --t);
	r[0] = R16(0x25890018); r[1] = R16(0x2589001C); r[2] = R16(0x25890020); r[3] = R16(0x25890024);
	return t;
}
static u32 cdread(void) {                 /* the first sector of the disc: the sum of its words */
	u16 r[4]; int t = 2000000; u32 sum = 0;
	cd(0x4800, 0, 0, 0, r);               /* reset the selector */
	cd(0x3000, 0, 0x0000, 0, r);          /* the drive goes to filter 0 */
	cd(0x1080, 150, 0x0080, 1, r);        /* play one sector */
	do { cd(0x5100, 0, 0, 0, r); } while (!(r[3] & 0xFF) && --t);
	if (!t) return 0xDEAD;
	cd(0x6300, 0, 0, 1, r);               /* get and delete */
	while (!(R16(0x25890008) & 2) && --t);
	for (int i = 0; i < 512; i++) sum = (sum << 1 | sum >> 31) + R32(0x25818000);
	cd(0x0600, 0, 0, 0, r);
	return sum;
}
static u32 pad(void) {
	R8(0x20100001) = 0; R8(0x20100003) = 0x08; R8(0x20100005) = 0xF0;
	while (R8(0x20100063) & 1);
	R8(0x20100063) = 1; R8(0x2010001F) = 0x10;
	int t = 100000; while ((R8(0x20100063) & 1) && --t);
	return R8(0x20100025) << 8 | R8(0x20100027);
}
static void sound(void) {                 /* a square wave and a noise-like wave, played without the 68000 */
	R8(0x2010001F) = 7;                   /* 68000 off */
	for (volatile int i = 0; i < 1000; i++);
	R16(0x25B00400) = 0x020F;
	for (int i = 0; i < 64; i++) R16(0x25A01000 + i * 2) = i & 32 ? 0x3000 : 0xD000;
	for (int i = 0; i < 128; i++) R8(0x25A02000 + i) = isin(i * 2) >> 8;
	for (int v = 0; v < 32; v++) for (int i = 0; i < 24; i += 2) R16(0x25B00000 + v * 32 + i) = 0;
}
static void tone(int v, int wave, int oct, int fns, int pan) {
	u32 s = 0x25B00000 + v * 32;
	R16(s + 2) = wave ? 0x2000 : 0x1000; R16(s + 4) = 0; R16(s + 6) = wave ? 128 : 64;
	R16(s + 8) = 0x001F | 4 << 6; R16(s + 10) = 0x0008; R16(s + 12) = 0; R16(s + 14) = 0;
	R16(s + 16) = (oct & 15) << 11 | fns; R16(s + 18) = 0; R16(s + 20) = 0; R16(s + 22) = 0xE000 | pan << 8;
	R16(s) = 0x1800 | 1 << 5 | (wave ? 0x10 : 0);
}
/* CPU: a sum over many kinds of instructions, has to be the same everywhere */
static u32 rnd = 12345; static u32 next(void) { return rnd = rnd * 1103515245u + 12345u; }
static u32 work[256];
static __attribute__((noinline)) u32 cpu(int rounds) {
	u32 h = 0; u8 *b = (u8 *)work; s16 *w = (s16 *)work;
	for (int r = 0; r < rounds; r++) {
		for (int i = 0; i < 256; i++) work[i] = next();
		for (int i = 0; i < 1000; i += 3) h = (h << 5 | h >> 27) ^ b[i] + (s8)b[i + 1] * w[i >> 1];
		for (int i = 0; i < 255; i++) { long long m = (long long)(s32)work[i] * (s32)work[i + 1]; h += (u32)(m >> 32) ^ (u32)m; }
		for (int i = 0; i < 40; i++) h ^= work[i] / (work[i + 1] >> 20 | 1) + (s32)work[i] % ((s32)work[i + 2] >> 18 | 1);
		for (int i = 0; i < 255; i++) if (work[i] > work[i + 1]) { u32 t = work[i]; work[i] = work[i + 1]; work[i + 1] = t; }
		for (int i = 0; i < 256; i++) h = h * 33 + work[i];
		s32 s = 0; asm volatile("clrmac\n" : : : "mach", "macl");
		for (int i = 0; i < 64; i++) { s16 *p = w + i, *q = w + 100 + i; asm volatile("mac.w @%0+,@%1+" : "+r"(p), "+r"(q) : : "mach", "macl"); }
		asm("sts macl,%0" : "=r"(s) : : "macl"); h += s;
	}
	return h;
}
static u32 divide(s32 a, s32 b) { R32(0xFFFFFF00) = b; R32(0xFFFFFF04) = a; return R32(0xFFFFFF14) ^ R32(0xFFFFFF10) << 8; }
static u32 dma(void) {                    /* SCU DMA level 0 from work RAM to VDP2 VRAM, then the CPU's own */
	for (int i = 0; i < 64; i++) work[i] = i * 0x01010101;
	R32(0x25FE0000) = (u32)work & 0x07FFFFFF; R32(0x25FE0004) = VDP2 + 0x70000 & 0x07FFFFFF; R32(0x25FE0008) = 256; R32(0x25FE000C) = 0x101; R32(0x25FE0014) = 7; R32(0x25FE0010) = 0x101;
	for (volatile int i = 0; i < 2000; i++);
	u32 s = 0; for (int i = 0; i < 64; i++) s += R32(VDP2 + 0x70000 + i * 4) * (i + 1);
	return s;
}
static void slave(void) {
	static u32 stack[64]; (void)stack;
	for (;;) { while (slave_in == slave_done) asm volatile("" : : : "memory"); u32 s = 0; for (int i = 0; i < 1000; i++) s += i * slave_in; R32(0x26080000) = s; *(volatile u32 *)((u32)&slave_done | 0x20000000) = slave_in; slave_done = slave_in; }
}
int main(void) {
	extern u32 __bss_start[], __end[];
	screens(); textures();
	print(2, 1, "SATURN TEST", 1);
	void (**set)(u32, void *) = (void *)0x06000300;
	(*set)(0x40, vblank_in); (*set)(0x4D, sprite_end);
	(*(void (**)(u32))0x06000340)(~0x2001u & 0xBFFF);     /* VBlank-IN and sprite end */
	asm volatile("ldc %0,sr" : : "r"(0));
	R32(0x26080004) = 0;
	*(volatile u32 *)0x26000250 = (u32)slave;
	while (R8(0x20100063) & 1); R8(0x20100063) = 1; R8(0x2010001F) = 2; while (R8(0x20100063) & 1);
	V1R(0) = 0; V1R(2) = 0; V1R(4) = 2; V1R(6) = 0; V1R(8) = 0; V1R(10) = 0x50DF;
	sound();
	print(2, 3, "CPU", 2); hex(8, 3, cpu(8), 8, 0);
	print(2, 4, "DIV", 2); hex(8, 4, divide(-1234567, 89), 8, 0);
	print(2, 5, "DMA", 2); hex(8, 5, dma(), 8, 0);
	print(2, 6, "CD", 2); hex(8, 6, cdread(), 8, 0);
	print(20, 3, "BLANKS", 3); print(20, 4, "PAD", 3); print(20, 5, "DRAWN", 3); print(20, 6, "SLAVE", 3);
	u32 last = vblanks; for (int f = 0; ; f++) {
		while (vblanks == last); last = vblanks;
		u32 p = pad();
		V2R(0x80) = f & 0x7FF; V2R(0x84) = f >> 1 & 0x7FF;
		hex(28, 3, f, 4, 0); hex(28, 4, p, 4, 0); hex(28, 5, hits ? 1 : 0, 4, 0);
		sprites(f);
		if (f % 60 == 10) tone(0, 0, -1, 0x100, 8);
		if (f % 60 == 40) tone(1, 1, 0, 0x55 * (f / 60 & 3), 0x18);
		if (!(f & 31)) { *(volatile u32 *)((u32)&slave_in | 0x20000000) = f + 1; }
		hex(28, 6, *(volatile u32 *)((u32)&slave_done | 0x20000000), 4, 0);
	}
}
