/* Functions of the libraries that are in nearly every program, as functions of ours: they are recognised by a sum of their whole
 * code (native_table.h, made by tools/natives.py, which also tries each of them against the original). Memory holds words as the
 * SH-4 likes them, so whole words are copied as they are. 0: not here (another kind of memory), the original does it.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include "native.h"
#include "gx.h"

#define R3 cpu.r[3]
#define R4 cpu.r[4]
#define R5 cpu.r[5]
static int in_ram(u32 a, u32 n) { u32 p = a & 0x3FFFFFFF; return a >> 31 && (a >> 28 & 3) == 0 && p < RAM_SIZE && n <= RAM_SIZE - p; }
static void took(u32 n) { cpu.left -= (s32)(n >> 3) + 12; }

static void forward(u32 d, u32 s, u32 n) {
	while (n && d & 3) { RAM8(d) = RAM8(s); d++; s++; n--; }
	u32 k = n >> 2; n &= 3;
	if (k) {
		u32 *q = &RAM32(d); const u32 *p = &RAM32(s & ~3u); int o = (s & 3) * 8; d += k * 4; s += k * 4;
		if (!o) { for (; k >= 4; k -= 4, p += 4, q += 4) { u32 a = p[0], b = p[1], c = p[2], e = p[3]; q[0] = a; q[1] = b; q[2] = c; q[3] = e; } while (k--) *q++ = *p++; }
		else { u32 w = *p++; while (k--) { u32 x = *p++; *q++ = w << o | x >> (32 - o); w = x; } }
	}
	while (n--) { RAM8(d) = RAM8(s); d++; s++; }
}
static void backward(u32 d, u32 s, u32 n) {
	d += n; s += n;
	while (n && d & 3) { d--; s--; RAM8(d) = RAM8(s); n--; }
	u32 k = n >> 2; n &= 3;
	if (k) {
		u32 *q = &RAM32(d); int o = (s & 3) * 8; u32 from = s; d -= k * 4; s -= k * 4;
		if (!o) { const u32 *p = &RAM32(from); while (k--) *--q = *--p; }
		else { const u32 *p = &RAM32(from & ~3u); u32 w = *p; while (k--) { u32 x = *--p; *--q = x << o | w >> (32 - o); w = x; } }
	}
	while (n--) { d--; s--; RAM8(d) = RAM8(s); }
}
static int n_memmove(void) {
	u32 n = R5; if (!in_ram(R3, n) || !in_ram(R4, n)) return 0;
	u32 d = PHYS(R3), s = PHYS(R4); if (d > s && d < s + n) backward(d, s, n); else forward(d, s, n); took(n); return 1;
}
static int n_memset(void) {
	u32 n = R5; if (!in_ram(R3, n)) return 0; u32 d = PHYS(R3), v = (R4 & 255) * 0x01010101u; took(n);
	while (n && d & 3) { RAM8(d) = v; d++; n--; }
	u32 *q = &RAM32(d); for (; n >= 16; n -= 16, q += 4, d += 16) q[0] = q[1] = q[2] = q[3] = v; for (; n >= 4; n -= 4, d += 4) *q++ = v;
	while (n--) { RAM8(d) = v; d++; } return 1;
}
static int n_strlen(void) {
	if (!in_ram(R3, 1)) return 0; u32 s = PHYS(R3), a = s;
	while (a & 3) { if (!RAM8(a)) { R3 = a - s; took(a - s); return 1; } a++; }
	while (a < RAM_SIZE) {
		u32 w = RAM32(a), z = (w - 0x01010101) & ~w & 0x80808080; if (!z) { a += 4; continue; }
		while (RAM8(a)) a++; R3 = a - s; took(a - s); return 1;
	}
	return 0;
}
static int n_strcmp(void) {
	if (!in_ram(R3, 1) || !in_ram(R4, 1)) return 0; u32 a = PHYS(R3), b = PHYS(R4), from = a;
	if (!((a | b) & 3)) while (a < RAM_SIZE && b < RAM_SIZE) { u32 w = RAM32(a); if (w != RAM32(b) || (w - 0x01010101) & ~w & 0x80808080) break; a += 4; b += 4; }
	while (a < RAM_SIZE && b < RAM_SIZE) { u32 x = RAM8(a), y = RAM8(b); if (x != y || !x) { R3 = x - y; took(a - from); return 1; } a++; b++; }
	return 0;
}
static int n_memcmp(void) {
	u32 n = R5; if (!in_ram(R3, n) || !in_ram(R4, n)) return 0; u32 a = PHYS(R3), b = PHYS(R4), from = a;
	if (!((a | b) & 3)) while (n >= 4 && RAM32(a) == RAM32(b)) { a += 4; b += 4; n -= 4; }
	while (n && RAM8(a) == RAM8(b)) { a++; b++; n--; } took(a - from); R3 = n ? (u32)RAM8(a) - RAM8(b) : 0; return 1;
}
/* the cache: nothing has to be written, but somebody wants to know that there is something new */
static int lines(u32 *at, u32 *n) { u32 a = R3, k = R4; if (!in_ram(a, k)) return 0; *at = PHYS(a) & ~31u; *n = (PHYS(a) + k + 31 & ~31u) - *at; took(k); return 1; }
static int n_flush(void) { u32 a, n; if (!lines(&a, &n)) return 0; if (R4) gx_flushed(a, n); return 1; }
static int n_forget(void) { u32 a, n; if (!lines(&a, &n)) return 0; if (R4) cpu_forget(a, n); return 1; }

/* c = a * b, each three rows of four. A row of c is the row of a times b, and the rows of b lie in memory as the matrix of the SH-4 wants its columns */
static int n_concat(void) {
	if (!in_ram(R3, 48) || !in_ram(R4, 48) || !in_ram(R5, 48) || (R3 | R4 | R5) & 3) return 0; const float *a = (const float *)&RAM32(PHYS(R3)), *b = (const float *)&RAM32(PHYS(R4)); float *c = (float *)&RAM32(PHYS(R5)); cpu.left -= 50;
#if defined __sh__ && !defined __linux__
	__asm__ volatile("frchg\n\tfmov.s @%0+,fr0\n\tfmov.s @%0+,fr1\n\tfmov.s @%0+,fr2\n\tfmov.s @%0+,fr3\n\tfmov.s @%0+,fr4\n\tfmov.s @%0+,fr5\n\tfmov.s @%0+,fr6\n\tfmov.s @%0+,fr7\n\tfmov.s @%0+,fr8\n\tfmov.s @%0+,fr9\n\tfmov.s @%0+,fr10\n\tfmov.s @%0+,fr11\n\t"
		"fldi0 fr12\n\tfldi0 fr13\n\tfldi0 fr14\n\tfldi1 fr15\n\tfrchg" : "+r"(b) : : "memory");
	for (int i = 0; i < 3; i++, a += 4, c += 4) {
		register float x __asm__("fr0") = a[0], y __asm__("fr1") = a[1], z __asm__("fr2") = a[2], w __asm__("fr3") = a[3];
		__asm__("ftrv xmtrx,fv0" : "+f"(x), "+f"(y), "+f"(z), "+f"(w)); c[0] = x; c[1] = y; c[2] = z; c[3] = w;
	}
#else
	float r[12]; for (int i = 0; i < 3; i++) for (int k = 0; k < 4; k++) r[i * 4 + k] = a[i * 4] * b[k] + a[i * 4 + 1] * b[4 + k] + a[i * 4 + 2] * b[8 + k] + (k == 3 ? a[i * 4 + 3] : 0);
	for (int i = 0; i < 12; i++) c[i] = r[i];
#endif
	return 1;
}

const Native natives[] = { { n_memmove, "memmove" }, { n_memmove, "memcpy" }, { n_memset, "memset" }, { n_strlen, "strlen" }, { n_strcmp, "strcmp" }, { n_memcmp, "memcmp" }, { n_flush, "flush" }, { n_forget, "forget" }, { n_concat, "concat" } };
const int native_count = sizeof natives / sizeof *natives;

static const struct { u32 first, sum; u16 words; u8 what; } table[] = {
#include "native_table.h"
};
u32 native_sum(u32 at, int words) {                 /* for matrices: where the linker put the constants does not count */
	u32 h = words, far = 1u << 13; const int matrix = RAM32(at) == 0x9421FFC0; for (int i = 0; i < words; i++) {
		u32 w = RAM32(at + i * 4); const u32 o = w >> 26, d = w >> 21 & 31, a = w >> 16 & 31; if (!matrix) {} else if (o == 15 && !a) { far |= 1u << d; w &= ~0xFFFFu; } else if (o == 14 && a == d && a != 13 && far >> a & 1) w &= ~0xFFFFu; else if (a && far >> a & 1 && o == 56) w &= ~0xFFFu;
		h = (h ^ w) * 0x9E3779B1u; h ^= h >> 15;
	} return h;
}
int native_at(u32 at) {                             /* physical; the number of the function that begins there, or -1 */
	static u32 maybe[2]; if (!maybe[0] && !maybe[1]) for (unsigned i = 0; i < sizeof table / sizeof *table; i++) { int k = (table[i].first ^ table[i].first >> 16) * 7 & 63; maybe[k >> 5] |= 1u << (k & 31); }
	u32 w = RAM32(at); int k = (w ^ w >> 16) * 7 & 63; if (!(maybe[k >> 5] >> (k & 31) & 1)) return -1;
	for (unsigned i = 0; i < sizeof table / sizeof *table; i++) if (table[i].first == w && at + table[i].words * 4 <= RAM_SIZE && native_sum(at, table[i].words) == table[i].sum) return table[i].what;
	return -1;
}
