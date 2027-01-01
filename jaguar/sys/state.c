/* The state of the machine: all of it in one packed block that can be put back later. GPL v3 or later.
 *
 * The packer works on words of 16 bits: matches (also in the file of the game, which is there again when the state is loaded) and single
 * words, both through an adaptive binary range coder. Most programs of 2 MB come down to what fits on a memory card. */
#include "jag.h"
#include <stdlib.h>
#include <stddef.h>

u8 *state_file; u32 state_file_size;     /* the game as it lies in memory */

/* ---- range coder, as in LZMA: 11 bits a probability */
#define TOP (1u << 24)
typedef struct {
	u16 match[3], rep[3], word[2][8][256], len[2][32], lenlow[32][8], dist[3][32], distlow[32][16];
	u64 low; u32 range, code, cache, extra; u8 *p, *end; int over, load;
} Coder;
static void shift_low(Coder *c) {
	if ((u32)c->low < 0xFF000000u || (u32)(c->low >> 32)) {
		const u32 carry = c->low >> 32; u32 b = c->cache;
		do { if (c->p < c->end) *c->p++ = b + carry; else c->over = 1; b = 0xFF; } while (--c->extra);
		c->cache = (u32)c->low >> 24;
	}
	c->extra++; c->low = (u32)c->low << 8;
}
static inline u32 next(Coder *c) { return c->p < c->end ? *c->p++ : (c->over = 1, 0); }
static inline __attribute__((always_inline)) int bit(Coder *c, u16 *q, int v) {
	const u32 p = *q, at = (c->range >> 11) * p;
	if (c->load) {
		if (c->code < at) { c->range = at; *q = p + (2048 - p >> 4); v = 0; } else { c->range -= at; c->code -= at; *q = p - (p >> 4); v = 1; }
		if (c->range < TOP) { c->range <<= 8; c->code = c->code << 8 | next(c); }
	} else {
		if (!v) { c->range = at; *q = p + (2048 - p >> 4); } else { c->low += at; c->range -= at; *q = p - (p >> 4); }
		if (c->range < TOP) { c->range <<= 8; shift_low(c); }
	}
	return v;
}
static u32 plain(Coder *c, u32 v, int n) {          /* n bits as they are */
	u32 r = 0;
	while (n--) {
		c->range >>= 1; int b = v >> n & 1;
		if (c->load) { b = c->code >= c->range; if (b) c->code -= c->range; if (c->range < TOP) { c->range <<= 8; c->code = c->code << 8 | next(c); } }
		else { if (b) c->low += c->range; if (c->range < TOP) { c->range <<= 8; shift_low(c); } }
		r = r << 1 | b;
	}
	return r;
}
static u32 tree(Coder *c, u16 *q, u32 v, int n) { u32 m = 1; while (n--) m = m << 1 | bit(c, q + m, v >> n & 1); return m; }      /* with the 1 in front */
/* a number from 1 on: how many bits, then the upper ones of them by their frequency */
static u32 number(Coder *c, u16 *size, u16 *low, int fine, u32 v) {
	int n = c->load ? 0 : 31 - __builtin_clz(v); n = tree(c, size, n, 5) & 31; if (!n) return 1;
	const int k = n < fine ? n : fine; u32 r = tree(c, low, v >> (n - k) & (1u << k) - 1, k);
	return n > k ? r << (n - k) | plain(c, v & (1u << (n - k)) - 1, n - k) : r;
}
static void coder(Coder *c, u8 *p, u32 n, int load) {
	memset(c, 0, sizeof *c); for (u16 *q = (u16 *)c; q < (u16 *)&c->low; q++) *q = 1024;
	c->range = ~0u; c->extra = 1; c->p = p; c->end = p + n; c->load = load; c->low = 0;
	if (load) for (int i = 0; i < 5; i++) c->code = c->code << 8 | next(c);
}

/* ---- matches. Places are counted in words over the file, the registers and the memory */
typedef struct { const u16 *p; u32 at, n; } Part;
#define WAYS 4
enum { HASH = 14 };
static u32 hash(const u16 *p) { return (*(const u16 *)p * 0x9E37u ^ p[1] * 0x79B97F4Au) * 2654435761u >> (32 - HASH); }
static inline void learn(u32 *t, u32 h, u32 at) { t += h * WAYS; t[3] = t[2]; t[2] = t[1]; t[1] = t[0]; t[0] = at; }
static int pack(Coder *c, const Part *part, int parts) {
	u32 *t = malloc((WAYS * 4) << HASH), last = 1; int was = 0; if (!t) return -1;
	memset(t, 0xFF, (WAYS * 4) << HASH);
	for (u32 i = 0; i + 2 <= part[0].n; i += 2) { const u16 *p = part[0].p + i; if (p[0] | p[1]) { u32 h = hash(p); if (t[h * WAYS] == ~0u || memcmp(part[0].p + t[h * WAYS], p, 16 > (part[0].n - i) * 2 ? (part[0].n - i) * 2 : 16)) learn(t, h, i); } }
	for (int k = 1; k < parts && !c->over; k++) {
		const u16 *s = part[k].p; const u32 n = part[k].n;
		for (u32 i = 0; i < n && !c->over; ) {
			const u32 here = part[k].at + i, most = n - i; u32 best = 0, from = 0, h = 0;
			if (here >= last && most >= 1) {          /* the same distance again */
				const u32 a = here - last; int g = k; while (a < part[g].at) g--; const u16 *f = part[g].p + (a - part[g].at); u32 m = part[g].n - (a - part[g].at), l = 0; if (g == k || m > most) m = most;
				while (l < m && f[l] == s[i + l]) l++; if (l) best = l, from = a;
			}
			u32 rep = best;
			if (most >= 2 && rep < 32) {
				h = hash(s + i); const u32 *e = t + h * WAYS;
				for (int w = 0; w < WAYS && e[w] != ~0u; w++) {
					const u32 a = e[w]; int g = k; while (a < part[g].at) g--; const u16 *f = part[g].p + (a - part[g].at); u32 m = part[g].n - (a - part[g].at), l = 0; if (g == k || m > most) m = most;
					if (best && best < m && f[best] != s[i + best]) continue;
					while (l < m && f[l] == s[i + l]) l++;
					const u32 far = here - a, need = far < 64 ? 2 : far < 4096 ? 2 : far < 1 << 18 ? 3 : 4;
					if (l >= need && l > best + (best && best == rep ? 1 + (far > 2048) : 0)) best = l, from = a;
				}
				learn(t, h, here);
			}
			if (!best || best == 1 && here - from != last) {
				const u32 v = s[i], before = i ? s[i - 1] : 0;
				bit(c, &c->match[was], 0); tree(c, c->word[0][before >> 13], v >> 8, 8); tree(c, c->word[1][v >> 13], v & 255, 8); was = 0; i++; continue;
			}
			const u32 far = here - from; const int again = far == last; bit(c, &c->match[was], 1); bit(c, &c->rep[was], again);
			number(c, c->len[again], c->lenlow[0], 3, best);
			if (!again) number(c, c->dist[best > 4 ? 2 : best > 2], c->distlow[0], 4, far);
			last = far; was = 1 + again;
			for (u32 j = i + 1; j < i + best && j + 1 < n && j < i + 64; j++) learn(t, hash(s + j), part[k].at + j);
			i += best;
		}
	}
	free(t); return c->over ? -1 : 0;
}
static int unpack(Coder *c, const Part *part, int k) {
	static u32 last; static int was; if (k == 1) last = 1, was = 0;
	u16 *to = (u16 *)part[k].p; const u32 n = part[k].n;
	for (u32 i = 0; i < n; ) {
		if (c->over) return -1;
		if (!bit(c, &c->match[was], 0)) { const u32 before = i ? to[i - 1] : 0, a = tree(c, c->word[0][before >> 13], 0, 8) & 255, b = tree(c, c->word[1][a >> 5], 0, 8) & 255; to[i++] = a << 8 | b; was = 0; continue; }
		const int again = bit(c, &c->rep[was], 0); u32 l = number(c, c->len[again], c->lenlow[0], 3, 1);
		if (!again) last = number(c, c->dist[l > 4 ? 2 : l > 2], c->distlow[0], 4, 1);
		was = 1 + again; const u32 here = part[k].at + i; if (last > here || l > n - i) return -1;
		const u32 a = here - last; int g = k; while (a < part[g].at) g--; const u32 o = a - part[g].at; if (g != k && l > part[g].n - o) return -1;
		const u16 *f = part[g].p + o; for (u16 *t = to + i; l--; i++) *t++ = *f++;
	}
	return 0;
}

/* ---- what belongs to the machine */
static u8 *at; static int loading;
void state_io(void *p, u32 n) { if (at) { if (loading) memcpy(p, at, n); else memcpy(at, p, n); at += (n + 1) & ~1u; } else { extern u32 state_sum; state_sum += (n + 1) & ~1u; } }
u32 state_sum;
static void all(void) { machine_state(loading); bus_state(loading); blit_state(loading); op_state(loading); cd_state(loading); cpu_state(loading); }
typedef struct { char id[4]; u32 game, size, blob, sum, disc; } Head;      /* sum: over what is packed */
static u32 summed(const u8 *p, u32 n) { u32 s = n; while (n--) s = (s << 5 | s >> 27) ^ *p++; return s * 2654435761u; }
static u32 disc_sum(void) { return cd_inside ? summed((const u8 *)&cd_index, sizeof cd_index) : 0; }
static void parts(Part *p, u8 *blob, u32 n) {
	p[0] = (Part){ (const u16 *)state_file, 0, state_file && !cd_inside ? state_file_size >> 1 : 0 }; p[1] = (Part){ (const u16 *)blob, p[0].n, n >> 1 }; p[2] = (Part){ (const u16 *)jag_ram, p[1].at + p[1].n, RAM_SIZE >> 1 };
}
/* between two pictures only. to has room for n bytes; returns how many it takes, 0: too few, or no memory */
u32 state_save(u8 *to, u32 room, u32 game) {
	Head *h = (Head *)to; Part p[3]; u32 r = 0; if (room < sizeof *h + 64) return 0;
	loading = 0; at = NULL; state_sum = 0; all(); const u32 n = state_sum; u8 *blob = malloc(n); Coder *c = malloc(sizeof *c);
	if (blob && c) {
		memset(blob, 0, n); at = blob; all(); at = NULL; parts(p, blob, n); coder(c, to + sizeof *h, room - sizeof *h, 0);
		if (!pack(c, p, 3)) { for (int i = 0; i < 5; i++) shift_low(c); if (!c->over) r = c->p - to; }
	}
	free(c); free(blob); if (!r) return 0;
	memcpy(h->id, "JGS1", 4); h->game = game; h->size = r; h->blob = n; h->disc = disc_sum(); h->sum = summed(to + sizeof *h, r - sizeof *h);
	return r;
}
/* 0: done. 1: of another game or version, 2: of another CD, 3: no memory. Nothing has changed then */
int state_load(const u8 *from, u32 n, u32 game) {
	const Head *h = (const Head *)from; Part p[3]; int r = 3;
	if (n < sizeof *h + 64 || memcmp(h->id, "JGS1", 4) || h->game != game || h->size > n || h->size < sizeof *h || h->sum != summed(from + sizeof *h, h->size - sizeof *h)) return 1;
	loading = 0; at = NULL; state_sum = 0; all(); if (state_sum != h->blob) return 1;
	if (h->disc != disc_sum()) return 2;
	u8 *blob = malloc(h->blob); Coder *c = malloc(sizeof *c);
	if (blob && c) { parts(p, blob, h->blob); coder(c, (u8 *)from + sizeof *h, h->size - sizeof *h, 1); r = unpack(c, p, 1) ? 1 : 0; if (!r) { unpack(c, p, 2); loading = 1; at = blob; all(); at = NULL; loading = 0; } }
	free(c); free(blob); return r;
}
