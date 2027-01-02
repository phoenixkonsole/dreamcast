/* What programs ask the firmware for, natively: nobody needs a BIOS. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <math.h>
#include "nds.h"
u32 root64(u64 v); u16 crc16(u16 v, const u8 *p, u32 n);

static void copy(Cpu *c, u32 src, u32 dst, u32 n, int wide, int fill) {      /* n bytes */
	u32 u = wide ? 4 : 2; c->left -= n / u * (fill ? 2 : 4);
	while (n) {
		u32 a = fill ? u : n, b; const u8 *p = mem_at(c, src, &a, 0); b = fill ? n : a; u8 *q = p ? mem_at(c, dst, &b, 1) : NULL; b &= ~(u - 1); if (!q || !b) break;
		if (fill) { if (wide) { u32 v = R32(p); for (u32 i = 0; i < b; i += 4) R32(q + i) = v; } else { u16 v = R16(p); for (u32 i = 0; i < b; i += 2) R16(q + i) = v; } }
		else { if (q > p && q < p + b) for (u32 i = 0; i < b; i += u) { if (wide) R32(q + i) = R32(p + i); else R16(q + i) = R16(p + i); } else memmove(q, p, b); src += b; }
		dst += b; n -= b;
	}
	for (; n; n -= u) { if (wide) wr32(c, dst, rd32(c, src)); else wr16(c, dst, rd16(c, src)); dst += u; if (!fill) src += u; }
}
/* the unpackers write 16 bits at a time: video memory takes nothing else */
static u32 out_at, out_half; static int out_odd;
static u8 *out_p; static u32 out_from, out_room;         /* and so does what is written */
static u8 *out_to(Cpu *c, u32 a) { if (a - out_from < out_room) return out_p + (a - out_from); u32 room = 1024 - (a & 1023); u8 *p = mem_at(c, a, &room, 1); if (!p || !room) return NULL; out_p = p; out_from = a; out_room = room; return p; }
static void out_begin(u32 at) { out_room = 0; out_at = at; out_odd = at & 1; out_half = 0; }
static void out(Cpu *c, u8 v, int halves) {
	u8 *p; if (!halves) { if (out_at >> 24 < 4 && (p = out_to(c, out_at))) *p = v; else wr8(c, out_at, v); out_at++; return; }
	if (out_odd) { const u32 a = out_at & ~1u; if ((p = out_to(c, a))) R16(p) = out_half | v << 8; else wr16(c, a, out_half | v << 8); } else out_half = v; out_odd ^= 1; out_at++; }
static const u8 *in_p; static u32 in_from, in_room;     /* what is read lies together mostly */
static inline u8 in8(Cpu *c, u32 a) {
	if (a - in_from < in_room) return in_p[a - in_from];
	u32 room = 8192; const u8 *p = mem_at(c, a, &room, 0); if (!p) return rd8(c, a); in_p = p; in_from = a; in_room = room; return *p;
}
/* all of the place for n bytes, if that is plain memory */
static u8 *out_all(Cpu *c, u32 d, u32 n, int halves) { if ((!halves && d >> 24 > 4) || !n) return NULL; u32 room = n; const u8 *p = mem_at(c, d, &room, 0); if (!p || room < n) return NULL; return mem_at(c, d, &room, 1); }
static u32 in_word(Cpu *c, u32 a) { return rd8(c, a) | rd8(c, a + 1) << 8 | rd8(c, a + 2) << 16 | rd8(c, a + 3) << 24; }
static void lz(Cpu *c, u32 s, u32 d, int halves) {
	u32 n = in_word(c, s) >> 8; s += 4; out_begin(d); u32 begin = d; static u8 back[4096]; u32 w = 0; c->left -= n * 6; (void)begin;
	u8 *q = out_all(c, d, n, halves), *e = q + n, *q0 = q; if (q) {
		while (q < e) { u8 f = in8(c, s++); for (int i = 0; i < 8 && q < e; i++, f <<= 1) {
			if (!(f & 0x80)) { *q++ = in8(c, s++); continue; } u32 a = in8(c, s), b = in8(c, s + 1), k = (a >> 4) + 3, o = ((a & 15) << 8 | b) + 1; s += 2; if (k > (u32)(e - q)) k = e - q; if (o > (u32)(q - q0)) { while (k--) { *q = (u32)(q - q0) >= o ? q[-o] : 0; q++; } continue; } do { *q = q[-o]; q++; } while (--k); } }
		return; }
	while (n) { u8 f = in8(c, s++); for (int i = 0; i < 8 && n; i++, f <<= 1) {
		if (f & 0x80) { u32 a = in8(c, s), b = in8(c, s + 1), k = (a >> 4) + 3, o = (a & 15) << 8 | b; s += 2; while (k-- && n) { u8 v = back[(w - o - 1) & 4095]; back[w++ & 4095] = v; out(c, v, halves); n--; } }
		else { u8 v = in8(c, s++); back[w++ & 4095] = v; out(c, v, halves); n--; } } }
}
static void out_run(Cpu *c, u8 v, u32 k, int halves) {      /* k times the same */
	while (k) {
		if (k < 4 || (halves ? out_odd : out_at >> 24 > 3)) { out(c, v, halves); k--; continue; }
		u8 *p = out_to(c, out_at); u32 n = p ? out_room - (out_at - out_from) : 0; if (n > k) n = k; n &= ~1u; if (!n) { out(c, v, halves); k--; continue; } memset(p, v, n); out_at += n; k -= n; }
}
static void rl(Cpu *c, u32 s, u32 d, int halves) {
	u32 n = in_word(c, s) >> 8; s += 4; out_begin(d); c->left -= n * 4;
	while (n) { u8 f = in8(c, s++); u32 k = (f & 127) + (f & 128 ? 3 : 1); if (f & 128) { u8 v = in8(c, s++); if (k > n) k = n; out_run(c, v, k, halves); n -= k; } else while (k-- && n) { out(c, in8(c, s++), halves); n--; } }
}
static void huff(Cpu *c, u32 s, u32 d) {
	u32 h = in_word(c, s), n = h >> 8, bits = h & 15, tree = s + 5, node = tree, acc = 0, have = 0; u32 in = s + 4 + (in8(c, s + 4) + 1) * 2; c->left -= n * 10; if (!bits) return;
	while (n) { u32 w = in_word(c, in); in += 4; for (int i = 31; i >= 0 && n; i--) {
		u8 v = in8(c, node); int b = w >> i & 1; u32 next = (node & ~1u) + (v & 63) * 2 + 2 + b; int leaf = v >> (7 - b) & 1;
		if (!leaf) { node = next; continue; } acc |= (u32)in8(c, next) << have; have += bits; node = tree; if (have >= 32) { wr32(c, d, acc); d += 4; n = n > 4 ? n - 4 : 0; acc = have = 0; } } }
}
static void unpack(Cpu *c, u32 s, u32 d, u32 info) {
	u32 n = rd16(c, info), from = in8(c, info + 2), to = in8(c, info + 3), base = rd32(c, info + 4), acc = 0, have = 0; if (!from || !to) return; c->left -= n * 20;
	for (; n; n--, s++) { u8 v = in8(c, s); for (u32 b = 0; b < 8; b += from) { u32 x = v >> b & ((1u << from) - 1); if (x || base >> 31) x += base & 0x7FFFFFFF; acc |= x << have; have += to; if (have >= 32) { wr32(c, d, acc); d += 4; acc = have = 0; } } }
}
static void diff(Cpu *c, u32 s, u32 d, int wide, int halves) {
	u32 n = in_word(c, s) >> 8, v = 0; s += 4; out_begin(d); if (wide) for (; n > 1; n -= 2, s += 2, d += 2) { v += in8(c, s) | in8(c, s + 1) << 8; wr16(c, d, v); } else for (; n; n--) { v += in8(c, s++); out(c, v, halves); }
}
static u32 flags_at(Cpu *c) { return c->nine ? (c->dtcm_reg & 0xFFFFF000) + 0x3FF8 : 0x0380FFF8; }
static void wait_for(Cpu *c, int fresh, u32 mask) {
	u32 a = flags_at(c), f = rd32(c, a); if (!c->waiting && fresh) f &= ~mask, wr32(c, a, f);
	c->ime = 1;
	if (f & mask && (c->waiting || !fresh)) { wr32(c, a, f & ~mask); c->waiting = 0; return; }
	c->waiting = 1; c->halted = 1; c->r[15] -= c->thumb ? 2 : 4; cpu_end_slice(c); irq_check(c);
}
void swi(Cpu *c, int n) {
	in_room = 0; watch_bad = 1;
#ifdef SWITRACE
	say("swi%d %02x %x %x %x %x lr %x", c->nine ? 9 : 7, n, c->r[0], c->r[1], c->r[2], c->r[3], c->r[14]);
#endif
	u32 *r = c->r; stats.swis++; c->left -= 20;
	switch (n & 31) {
	case 0x03: { u32 k = r[0] * (c->nine ? 4 : 4); if (k > 1u << 28) k = 1u << 28; c->left -= k; r[0] = 0; break; }      /* may reach over many slices: cpu_run */
	case 0x04: wait_for(c, r[0] & 1, r[1]); break; case 0x05: wait_for(c, 1, 1); break;
	case 0x06: c->halted = 1; cpu_end_slice(c); irq_check(c); break; case 0x07: c->halted = 1; cpu_end_slice(c); break;
	case 0x08: R16(io7 + 0x504) = r[0] ? 0x200 : 0; break;
	case 0x09: { s32 a = r[0], b = r[1]; if (!b) { r[0] = a < 0 ? -1 : 1; r[1] = a; r[3] = 1; } else if (b == -1) { r[0] = -(u32)a; r[1] = 0; r[3] = a < 0 ? r[0] : (u32)a; } else { r[0] = a / b; r[1] = a % b; r[3] = (s32)r[0] < 0 ? -r[0] : r[0]; } break; }
	case 0x0B: { int w = r[2] >> 26 & 1; u32 m = w ? ~3u : ~1u; copy(c, r[0] & m, r[1] & m, (r[2] & 0x1FFFFF) * (w ? 4 : 2), w, r[2] >> 24 & 1); break; }
	case 0x0C: copy(c, r[0] & ~3u, r[1] & ~3u, ((r[2] & 0x1FFFFF) + 7 & ~7u) * 4, 1, r[2] >> 24 & 1); break;
	case 0x0D: r[0] = root64(r[0]); break;
	case 0x0E: { u32 v = r[0]; for (u32 i = 0; i < r[2]; i++) { v ^= rd8(c, r[1] + i); for (int k = 0; k < 8; k++) v = v & 1 ? v >> 1 ^ 0xA001 : v >> 1; } r[0] = v & 0xFFFF; break; }
	case 0x0F: r[0] = 0; break; case 0x10: unpack(c, r[0], r[1], r[2]); break; case 0x11: lz(c, r[0], r[1], 0); break; case 0x12: lz(c, r[0], r[1], 1); break; case 0x13: huff(c, r[0], r[1]); break;
	case 0x14: rl(c, r[0], r[1], 0); break; case 0x15: rl(c, r[0], r[1], 1); break; case 0x16: diff(c, r[0], r[1], 0, 0); break; case 0x17: diff(c, r[0], r[1], 0, 1); break; case 0x18: diff(c, r[0], r[1], 1, 1); break;
	case 0x1A: r[0] = (u32)(sinf((r[0] & 63) * 1.5707963f / 64) * 32767 + .5f); break;
	case 0x1B: r[0] = (u32)(65536 * (powf(2, (r[0] & 1023) / 768.f) - 1)); break;
	case 0x1C: { int v = r[0] & 1023; float db = (v - 723) / 10.f; r[0] = v < 1 ? 0 : (u32)(127 * powf(10, (db > 0 ? 0 : db + (db < -24 ? 24 : db < -12 ? 12 : db < -6 ? 6 : 0)) / 20)); break; }
	case 0x1F: if (c->nine) break; if ((r[2] & 0xC0) == 0x80) { c->halted = 1; cpu_end_slice(c); irq_check(c); } break;
	case 0x1E: { void disk_swi(Cpu *c); disk_swi(c); break; }
	}
}
