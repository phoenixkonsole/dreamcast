/* The sixteen voices. On the Dreamcast each of them is one of the AICA, which the SH-4 sets up itself: no mixing, no driver. Samples go into its memory
 * when they are played for the first time. What a program writes while it is heard is brought after it. For the PC there is a mixer.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "nds.h"
enum { PCM8, PCM16, ADPCM, PSG };
static struct Voice { u32 cnt, src; u16 tmr, pnt; u32 len; u8 on, changed; u64 began; u32 samples, loop; } v[16]; static u16 master; static u32 cap[6];
static u32 period(const struct Voice *c) { return 2 * (0x10000 - c->tmr); }
static void begin(int i); static void halt(int i);
static int over(int i) { struct Voice *c = &v[i]; return (c->cnt >> 27 & 3) != 1 && c->cnt >> 29 != 3 && now(&arm7) >= c->began + (u64)c->samples * period(c); }
static void start(int i) {
	struct Voice *c = &v[i]; int f = c->cnt >> 29 & 3; u32 words = c->pnt + c->len; c->samples = f == PCM8 ? words * 4 : f == PCM16 ? words * 2 : f == ADPCM ? (words ? words * 8 - 8 : 0) : 0; c->loop = f == PCM8 ? c->pnt * 4 : f == PCM16 ? c->pnt * 2 : c->pnt ? c->pnt * 8 - 8 : 0;
	if (f == PSG && i < 8) return; if (f != PSG && !c->samples) return; c->on = 1; c->changed = 0; c->began = now(&arm7); begin(i);
}
void sound_write(u32 a, u32 x, int size) {
	static u8 raw[0x120]; u32 o = a - 0x400; if (size == 2) R32(raw + (o & ~3u)) = x; else if (size) R16(raw + (o & ~1u)) = x; else raw[o] = x;
	if (o >= 0x100) { if ((o & ~3u) == 0x100) { master = R16(raw + 0x100); for (int i = 0; i < 16; i++) v[i].changed = 1; } else cap[(o - 0x100) >> 2 & 3] = R32(raw + (o & ~3u)); return; }
	int i = o >> 4; struct Voice *c = &v[i]; u32 w = R32(raw + (o & ~3u));
	switch (o >> 2 & 3) {
	case 0: { u32 was = c->cnt; c->cnt = w; if (!(w >> 31)) { if (c->on) { c->on = 0; halt(i); } } else if (!(was >> 31) || !c->on) start(i); else if (was != w) c->changed = 1; break; }
	case 1: c->src = w & 0x07FFFFFC; break;
	case 2: if (c->tmr != (u16)w) c->changed = 1; c->tmr = w; c->pnt = w >> 16; break;
	default: c->len = w & 0x3FFFFF;
	}
}
u32 sound_read(u32 a) {
	u32 o = a - 0x400; if (o >= 0x100) return (o & ~3u) == 0x100 ? master : o >= 0x108 ? 0 : 0x200; int i = o >> 4; struct Voice *c = &v[i]; if (o & 12) return 0;
	if (c->on && over(i)) { c->on = 0; c->cnt &= 0x7FFFFFFF; halt(i); } return c->cnt;
}
static const u8 *source(u32 a, u32 *room) { return mem_at(&arm7, a, room, 0); }
static const s8 idx_step[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 }; static u16 steps[89];
static void tables(void) { static const u16 s[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 }; memcpy(steps, s, sizeof s); }
typedef struct { s32 p; int i; } Ima;
static inline s16 ima(Ima *s, int n) { int t = steps[s->i], d = t >> 3; if (n & 1) d += t >> 2; if (n & 2) d += t >> 1; if (n & 4) d += t; s->p += n & 8 ? -d : d; if (s->p > 32767) s->p = 32767; if (s->p < -32767) s->p = -32767; s->i += idx_step[n]; if (s->i < 0) s->i = 0; if (s->i > 88) s->i = 88; return s->p; }
static float loud(const struct Voice *c) { static const float d[4] = { 1, .5f, .25f, .0625f }; return master & 0x8000 ? (c->cnt & 127) / 127.f * d[c->cnt >> 8 & 3] * (master & 127) / 127.f : 0; }

#ifndef DREAMCAST
/* ---- the PC: everything in C, 32768 Hz in two channels, to compare and to listen to */
static struct { double at; Ima s; u32 done, seed; s32 value; Ima loop; } m[16]; void sound_out(const s16 *p, int n);
static void begin(int i) { memset(&m[i], 0, sizeof m[i]); m[i].seed = 0x7FFF; } static void halt(int i) { (void)i; }
void sound_reset(void) { tables(); memset(v, 0, sizeof v); master = 0; }
static s32 sample(int i, u32 n) {                   /* n: one after the other */
	struct Voice *c = &v[i]; int f = c->cnt >> 29 & 3;
	if (f == PSG) { if (i < 14) return (int)(n & 7) >= 7 - (int)(c->cnt >> 24 & 7) && (c->cnt >> 24 & 7) != 7 ? 32767 : -32767; while (m[i].done < n) { if (m[i].seed & 1) { m[i].seed = m[i].seed >> 1 ^ 0x6000; m[i].value = -32767; } else { m[i].seed >>= 1; m[i].value = 32767; } m[i].done++; } return m[i].value; }
	if (f < ADPCM) { u32 k = n; if (k >= c->samples) { if ((c->cnt >> 27 & 3) != 1) return 0; k = c->loop + (c->samples > c->loop ? (k - c->loop) % (c->samples - c->loop) : 0); } u32 room = 2; const u8 *p = source(c->src + (f ? k * 2 : k), &room); return !p ? 0 : f ? *(s16 *)p : (s8)*p * 256; }
	while (m[i].done <= n) { u32 k = m[i].done; if (k >= c->samples) { if ((c->cnt >> 27 & 3) != 1 || c->samples <= c->loop) return 0; k = c->loop + (k - c->loop) % (c->samples - c->loop); if (k == c->loop) m[i].s = m[i].loop; }
		if (!k) { m[i].s.p = (s16)rd16(&arm7, c->src); m[i].s.i = rd8(&arm7, c->src + 2) & 127; if (m[i].s.i > 88) m[i].s.i = 88; } if (k == c->loop) m[i].loop = m[i].s; u8 b = rd8(&arm7, c->src + 4 + k / 2); m[i].value = ima(&m[i].s, k & 1 ? b >> 4 : b & 15); m[i].done++; }
	return m[i].value;
}
void sound_frame(void) {
	static double left; left += 560190 / 1022.7686; int n = left; left -= n; static s16 o[2000]; float mix[2][1000]; memset(mix, 0, sizeof mix);
	for (int i = 0; i < 16; i++) { struct Voice *c = &v[i]; if (!c->on) continue; float a = loud(c); int pan = c->cnt >> 16 & 127; double step = 1022.7686 / period(c); for (int k = 0; k < n; k++) { float x = sample(i, (u32)m[i].at) * a * .5f; m[i].at += step; mix[0][k] += x * (127 - pan) / 127; mix[1][k] += x * pan / 127; } if (over(i)) { c->on = 0; c->cnt &= 0x7FFFFFFF; } }
	for (int k = 0; k < n; k++) for (int j = 0; j < 2; j++) { float x = mix[j][k]; o[k * 2 + j] = x > 32767 ? 32767 : x < -32768 ? -32768 : x; } sound_out(o, n);
}
#else
#include <kos.h>
#include <dc/spu.h>
#include <dc/g2bus.h>
#include "dc.h"
#define REG(c, r) (0xA0700000 + (c) * 0x80 + (r))
#define RING 16384
#define SOUND_TOP (2u << 20)
#define RINGS 0x8000                                 /* sixteen of them would take half of the memory: four are enough */
/* what is in the sound memory */
typedef struct { u32 src, len, sum, at, size, used; u8 f; } Item; static Item item[256]; static int items; static u32 fill, clock_, psg_at, noise_at, ring_at[4]; static s8 ring_of[16], ring_user[4];
static struct { u32 at, pos, total, written; int fns, slow; u8 stream, plays; } a[16];
static u32 sum_of(const u8 *p, u32 n) { u32 s = n, k = n > 4096 ? n / 4096 * 4 : 4; for (u32 i = 0; i + 4 <= n; i += k) s = (s << 5 | s >> 27) + R32(p + i); return s; }
static void up(u32 to, const void *from, u32 n) { u32 *q = sq_open(0x00800000 + to); g2_ctx_t c = g2_lock(); g2_fifo_wait(); sq_fast_cpy(q, from, (n + 31) >> 5); sq_wait(); g2_unlock(c); sq_close(); }
static int playing_at(u32 at, u32 size) { for (int i = 0; i < 16; i++) if (a[i].plays && !a[i].stream && a[i].at < at + size && a[i].at + 1 > at) return i; for (int i = 0; i < items; i++) if (item[i].at < at + size && item[i].at + item[i].size > at) for (int k = 0; k < 16; k++) if (a[k].plays && a[k].at == item[i].at) return k; return -1; }
static u32 room_for(u32 size) {
	size = (size + 63) & ~31u; u32 low = ring_at[3] + RING * 2 + 64; if (size > SOUND_TOP - low) return 0;
	for (int t = 0; t < 40; t++) { if (fill < low || fill + size > SOUND_TOP) fill = low; int k = playing_at(fill, size); if (k < 0) break; u32 e = a[k].at; for (int i = 0; i < items; i++) if (item[i].at == a[k].at) e = item[i].at + item[i].size; fill = e > fill ? e : fill + size; if (t == 39) return 0; }
	u32 r = fill; for (int i = 0; i < items; ) if (item[i].at < r + size && item[i].at + item[i].size > r) item[i] = item[--items]; else i++; fill += size; return r;
}
static u32 bring(struct Voice *c, int f) {          /* the whole sample; 0: no */
	u32 n = f == PCM8 ? c->samples : c->samples * (f == ADPCM ? 1 : 2), bytes = f == ADPCM ? c->samples * 2 : n, room = (c->pnt + c->len) * 4, want = room; const u8 *p = source(c->src, &room); (void)n; if (!p || room < want) return 0;
	u32 s = sum_of(p, want); for (int i = 0; i < items; i++) if (item[i].src == c->src && item[i].len == want && item[i].f == f && item[i].sum == s) { item[i].used = ++clock_; return item[i].at; }
	u32 to = room_for(bytes + 32); if (!to) return 0; static u8 b[4096 + 32] __attribute__((aligned(32)));
	if (f == ADPCM) { Ima q = { (s16)R16(p), p[2] & 127 }; if (q.i > 88) q.i = 88; s16 *o = (s16 *)b; for (u32 k = 0; k < c->samples; ) { u32 m = c->samples - k > 2048 ? 2048 : c->samples - k; for (u32 j = 0; j < m; j += 2) { u8 x = p[4 + (k + j) / 2]; o[j] = ima(&q, x & 15); o[j + 1] = ima(&q, x >> 4); } up(to + k * 2, b, m * 2); k += m; } }
	else for (u32 k = 0; k < bytes; k += 4096) { u32 m = bytes - k > 4096 ? 4096 : bytes - k; memcpy(b, p + k, m); memset(b + m, 0, 32); up(to + k, b, m); }
	if (items == 256) { int o = 0; for (int i = 1; i < 256; i++) if (item[i].used < item[o].used) o = i; item[o] = item[--items]; } item[items++] = (Item){ c->src, want, s, to, (bytes + 95) & ~31u, ++clock_, f }; return to;
}
static int pitch(u32 per, int times) {              /* OCT and FNS */
	float r = 33513982.f * times / per / 44100; int o = 0; if (r < 1e-4f) r = 1e-4f; while (r >= 2 && o < 7) r *= .5f, o++; while (r < 1 && o > -8) r *= 2, o--; int f = (r - 1) * 1024 + .5f; if (f > 1023) f = 1023; if (f < 0) f = 0; return (o & 15) << 11 | f;
}
static void level(int i) {
	struct Voice *c = &v[i]; int pan = c->cnt >> 16 & 127; float l = (127 - pan) / 127.f, r = pan / 127.f, big = l > r ? l : r, small = l > r ? r : l, k = loud(c) * big; int tl = k < 1e-4f ? 255 : (int)(-16 * log2f(k) + .5f) + 6; if (tl > 255) tl = 255; int p = small < 1e-4f * big ? 15 : (int)(-6.644f * log10f(small / big) + .5f); if (p > 15) p = 15; if (l > r) p |= 16;
	g2_fifo_wait(); g2_write_32(REG(i, 0x24), 0xF00 | p); g2_write_32(REG(i, 0x28), tl << 8 | 0x24);
	a[i].fns = pitch(period(c), c->cnt >> 29 == 7 || (c->cnt >> 29 & 3) == PSG ? i < 14 ? 4 : 1 : 1); g2_write_32(REG(i, 0x18), a[i].fns);
}
static void halt(int i) { if (!a[i].plays) return; g2_fifo_wait(); g2_write_32(REG(i, 0), 0x8000); a[i].plays = 0; if (ring_of[i] >= 0) { ring_user[ring_of[i]] = -1; ring_of[i] = -1; } }
static s16 chunk[2048 + 16] __attribute__((aligned(32)));
static void pour(int i, u32 upto) {                 /* a stream: the ring is filled up to this sample of the whole */
	struct Voice *c = &v[i]; int f = c->cnt >> 29 & 3, w = f == PCM16; u32 ring = ring_at[ring_of[i]];
	while (a[i].written < upto) {
		u32 k = a[i].written, n = 512, lp = c->samples - c->loop; if (k >= c->samples) { if ((c->cnt >> 27 & 3) != 1 || !lp) { memset(chunk, 0, 1024); goto put; } k = c->loop + (k - c->loop) % lp; }
		for (u32 j = 0; j < n; ) { u32 m = n - j; if (k >= c->samples) { if ((c->cnt >> 27 & 3) != 1 || !lp) { memset(chunk + j, 0, (n - j) * 2); break; } k = c->loop; } if (m > c->samples - k) m = c->samples - k; u32 room = m << w; const u8 *p = source(c->src + (k << w), &room); if (!p || !(room >> w)) { memset(chunk + j, 0, (n - j) * 2); break; } m = room >> w; if (w) memcpy(chunk + j, p, m * 2); else for (u32 q = 0; q < m; q++) chunk[j + q] = (s8)p[q] * 256; j += m; k += m; }
put:	up(ring + (a[i].written % RING) * 2, chunk, 1024); a[i].written += 512;
	}
}
static void begin(int i) {
	struct Voice *c = &v[i]; int f = c->cnt >> 29 & 3, loop = (c->cnt >> 27 & 3) == 1, type = f == PCM8 ? 1 : 0; halt(i); u32 at = 0, n = c->samples, ls = c->loop; a[i].stream = 0;
	if (f == PSG) { loop = 1; ls = 0; type = 1; if (i < 14) { at = psg_at + (c->cnt >> 24 & 7) * 32; n = 32; } else { at = noise_at; n = 32767; } }
	else {
		int big = n > 65500 || (loop && f < ADPCM && n - ls > 400 && n * (f + 1) > 1024 && n <= 65500);      /* long ones, and those that a program may be writing to */
		if (big && f == ADPCM) { if (n > 65500) n = 65500, loop = 0; big = 0; }
		if (big) { int r = -1; for (int k = 0; k < 4; k++) if (ring_user[k] < 0) { r = k; break; } if (r >= 0) { ring_user[r] = i; ring_of[i] = r; a[i].stream = 1; a[i].written = 0; a[i].pos = a[i].total = 0; at = ring_at[r]; pour(i, 2048); type = 0; loop = 1; ls = 0; n = RING; } else if (n > 65500) n = 65500, loop = 0; }
		if (!a[i].stream) { u32 keep = c->samples; c->samples = n; at = bring(c, f); c->samples = keep; if (!at) return; }
	}
	a[i].at = at; a[i].plays = 1; level(i);
	g2_fifo_wait(); g2_write_32(REG(i, 0x04), at & 0xFFFF); g2_write_32(REG(i, 0x08), ls); g2_write_32(REG(i, 0x0C), n); g2_write_32(REG(i, 0x10), 0x1F); g2_write_32(REG(i, 0x14), 0x1F); g2_write_32(REG(i, 0x1C), 0); g2_write_32(REG(i, 0x20), 0);
	g2_fifo_wait(); g2_write_32(REG(i, 0), 0xC000 | (loop ? 0x200 : 0) | type << 7 | at >> 16);
}
void sound_frame(void) {
	for (int i = 0; i < 16; i++) {
		struct Voice *c = &v[i]; if (!a[i].plays) { c->changed = 0; continue; } if (over(i)) { c->on = 0; c->cnt &= 0x7FFFFFFF; halt(i); continue; } if (c->changed) { c->changed = 0; level(i); } if (!a[i].stream) continue;
		g2_write_32(0xA070280C, (g2_read_32(0xA070280C) & 0xFF) | i << 8); for (volatile int k = 0; k < 40; k++) ; u32 p = g2_read_32(0xA0702814) & 0xFFFF; if (p >= RING) p = 0;
		a[i].total += (p - a[i].pos) & (RING - 1); a[i].pos = p; u32 rate = 560190 / period(c) + 1;
		/* in step with the program: its writing stays ahead of what is heard */
		s64 due = (s64)((now(&arm7) - c->began) / period(c)), off = due - a[i].total; if (off > (s64)rate * 20 || off < -(s64)rate * 20) c->began = now(&arm7) - (u64)a[i].total * period(c); else { int want = a[i].fns + (off > (s64)rate / 4 ? 3 : off < -(s64)rate / 4 ? -3 : 0); if ((want ^ a[i].fns) & ~1023) want = a[i].fns; if (want != a[i].slow) { a[i].slow = want; g2_write_32(REG(i, 0x18), want); } }
		u32 ahead = a[i].total + rate * 2 + 512; if (a[i].written > a[i].total + rate + 512) a[i].written = (a[i].total + rate + 511) & ~511u; if (a[i].written < a[i].total) a[i].written = a[i].total & ~511u; pour(i, ahead > a[i].total + RING - 1024 ? a[i].total + RING - 1024 : ahead);
	}
}
void sound_pause(int on) { for (int i = 0; i < 16; i++) if (a[i].plays) { if (on) g2_write_32(REG(i, 0x28), 0xFF24); else level(i); } }
int sound_init(void) {
	spu_disable(); spu_memset_sq(0, 0, SOUND_TOP);      /* its own processor sleeps */
	for (int i = 0; i < 64; i++) { g2_fifo_wait(); g2_write_32(REG(i, 0), 0x8000); for (int k = 4; k < 0x80; k += 4) { if (!(k & 31)) g2_fifo_wait(); g2_write_32(REG(i, k), 0); } g2_write_32(REG(i, 0x14), 0x1F); } g2_write_32(0xA0702800, 0x0F);
	static u8 b[32768] __attribute__((aligned(32))); psg_at = 0x1000; for (int d = 0; d < 8; d++) for (int k = 0; k < 32; k++) b[d * 32 + k] = k / 4 >= 7 - d && d != 7 ? 127 : 129; up(psg_at, b, 256);
	noise_at = 0x2000; u32 x = 0x7FFF; for (int i = 0; i < 32767; i++) { if (x & 1) { x = x >> 1 ^ 0x6000; b[i] = 129; } else { x >>= 1; b[i] = 127; } } b[32767] = b[0]; up(noise_at, b, 32768); for (int i = 0; i < 4; i++) ring_at[i] = 0xC000 + i * (RING * 2 + 64); return 0;
}
void sound_reset(void) { tables(); memset(v, 0, sizeof v); master = 0; items = 0; memset(ring_of, -1, 16); memset(ring_user, -1, 4); for (int i = 0; i < 16; i++) { a[i].plays = 1; halt(i); } }
#endif
