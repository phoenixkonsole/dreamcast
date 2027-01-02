/* Which parts of the memory are as they came from the disc. Games of the PS2 fill most of their 32 MB with files and then only read them: such a page
 * needs no copy when it has to make room, it can be read again. Nobody tells when a program writes to it, so there is a sum over each part, which
 * has to be right still. Files come in pieces, which do not care for pages: a page is good when its parts leave nothing out.
 * The sum is one over words and their places, so that two parts in a row become one. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "ps2.h"
#define WORDS 16384                                 /* of a page */
#define PAGES (RAM_SIZE >> 16)
#define PARTS 1536
#define NEAR 1024                                   /* sectors in the memory of the second processor */
typedef struct { u32 a, b; } Sum;
static struct Part { u32 disc; Sum sum; u16 from, to; s16 next; } part[PARTS];      /* disc: in words; from, to: words of the page */
static s16 head[PAGES], unused; static int ready;
static struct { u32 at, disc; Sum sum; } near_[NEAR];      /* by address: no two can begin in the same 2 KB */
void origin_reset(void) {
	for (int i = 0; i < PAGES; i++) head[i] = -1; for (int i = 0; i < PARTS; i++) part[i].next = i + 1 < PARTS ? i + 1 : -1; unused = 0; memset(near_, 0, sizeof near_); ready = 1;
}
static Sum sum_of(const u32 *p, u32 i, u32 end) {
	Sum s = { 0, 0 }; u32 k = i * 0x9E3779B1u; for (; i < end; i++, k += 0x9E3779B1u) { const u32 x = (*p++ ^ k) * 0x85EBCA6Bu; s.a += x; s.b += x ^ x >> 15; } return s;
}
static int same(Sum x, Sum y) { return x.a == y.a && x.b == y.b; }
#define PAGE_AT(p) ((const u32 *)(mem_base + ((u32)(p) << 16)))
static void add(int p, u32 from, u32 to, u32 disc, Sum s) {
	s16 *q; int k;
	for (q = &head[p]; (k = *q) >= 0;) {            /* it goes on where another ends, or the other way around */
		struct Part *o = &part[k]; const int after = o->to == from && o->disc + (o->to - o->from) == disc, before = o->from == to && disc + (to - from) == o->disc;
		if (!after && !before) { q = &o->next; continue; }
		if (after) { from = o->from; disc = o->disc; } else to = o->to; s.a += o->sum.a; s.b += o->sum.b; *q = o->next; o->next = unused; unused = k;
	}
	if ((k = unused) < 0) return; unused = part[k].next; part[k].disc = disc; part[k].sum = s; part[k].from = from; part[k].to = to; part[k].next = head[p]; head[p] = k;
}
/* something else is about to come to this place. What a part has outside of it stays */
static void leave(u32 a, u32 n) {
	for (u32 end = a + n; a < end;) {
		const int p = a >> 16; const u32 f = (a & 0xFFFF) >> 2, z = end > ((u32)p + 1) << 16 ? WORDS : ((end - 1) & 0xFFFF) / 4 + 1; struct { u32 from, to, disc; } keep[2]; int n_ = 0;
		for (s16 *q = &head[p]; *q >= 0;) {
			const int k = *q; struct Part *o = &part[k]; if (o->to <= f || o->from >= z) { q = &o->next; continue; }
			if ((o->from < f || o->to > z) && same(sum_of(PAGE_AT(p) + o->from, o->from, o->to), o->sum)) {
				if (o->from < f && n_ < 2) { keep[n_].from = o->from; keep[n_].to = f; keep[n_++].disc = o->disc; } if (o->to > z && n_ < 2) { keep[n_].from = z; keep[n_].to = o->to; keep[n_++].disc = o->disc + (z - o->from); }
			}
			*q = o->next; o->next = unused; unused = k;
		}
		for (int i = 0; i < n_; i++) add(p, keep[i].from, keep[i].to, keep[i].disc, sum_of(PAGE_AT(p) + keep[i].from, keep[i].from, keep[i].to));
		a = ((u32)p + 1) << 16;
	}
}
static void here(u32 a, u32 n, u32 disc) {          /* whole words */
	for (u32 k; n; a += k, n -= k, disc += k / 4) { k = 0x10000 - (a & 0xFFFF); if (k > n) k = n; const u32 f = (a & 0xFFFF) / 4; add(a >> 16, f, f + k / 4, disc, sum_of(PAGE_AT(a >> 16) + f, f, f + k / 4)); }
}
static u32 place(const void *p) { const uintptr_t a = (uintptr_t)p - (uintptr_t)mem_base; return a < 0x20000000 ? (u32)a : ~0u; }
#define SMALL 1024                                  /* not worth it: then the sum will be wrong */
void origin_before(const void *to, u32 n) { const u32 a = place(to); if (ready && n >= SMALL && a < RAM_SIZE && n <= RAM_SIZE - a) leave(a, n); }
/* n bytes have come from the disc, from that sector and byte on */
void origin_read(const void *to, u32 n, u32 sector, u32 byte) {
	const u32 a = place(to), disc = sector * 512 + byte / 4; if (!ready || (a | byte) & 3 || n < SMALL) return;
	if (a < RAM_SIZE && n <= RAM_SIZE - a) here(a, n & ~3u, disc);
	else if (a - IOP_AT < 0x200000) for (u32 k = 0; k + 2048 <= n; k += 2048) { const int i = (a + k - IOP_AT) >> 11 & (NEAR - 1); near_[i].at = a + k; near_[i].disc = disc + k / 4; near_[i].sum = sum_of((const u32 *)(mem_base + a + k), 0, 512); }
}
/* and these from the second processor, which may have read them */
void origin_copy(const void *to, const void *from, u32 n) {
	const u32 a = place(to), s = place(from); if (!ready || n < SMALL || (a | s) & 3 || a >= RAM_SIZE || n > RAM_SIZE - a || s - IOP_AT >= 0x200000) return;
	n &= ~3u; for (u32 k = s > IOP_AT + 2047 ? s - 2047 : IOP_AT; k < s + n + 2047; k += 2048) {
		const int i = (k - IOP_AT) >> 11 & (NEAR - 1); const u32 f = near_[i].at; if (!f || f + 2048 <= s || f >= s + n) continue; if (!same(sum_of((const u32 *)(mem_base + f), 0, 512), near_[i].sum)) { near_[i].at = 0; continue; }
		const u32 b = f < s ? s : f, e = f + 2048 < s + n ? f + 2048 : s + n; here(a + (b - s), e - b, near_[i].disc + (b - f) / 4);
	}
}
/* ---- for the pages */
int origin_whole(int p) { u32 n = 0; if (p < 0 || p >= PAGES || !ready) return 0; for (int k = head[p]; k >= 0; k = part[k].next) n += part[k].to - part[k].from; return n == WORDS; }
int origin_same(int p, const u32 *m) { if (!origin_whole(p)) return 0; for (int k = head[p]; k >= 0; k = part[k].next) if (!same(sum_of(m + part[k].from, part[k].from, part[k].to), part[k].sum)) return 0; return 1; }
/* reads it again. What is missing will be written in the next moment */
int origin_again(int p, u8 *to, int (*read)(u32 sector, u32 byte, u8 *to, u32 n)) { for (int k = head[p]; k >= 0; k = part[k].next) if (!read(part[k].disc / 512, part[k].disc % 512 * 4, to + part[k].from * 4, (part[k].to - part[k].from) * 4)) return 0; return 1; }

/* ---- an image of a disc without its films: DISC.MAP says which sectors are there, and where. See ps2films.py of the creator */
static struct { u32 first, n, at; } *runs, *films; static u32 nruns, nfilms, whole;      /* films: n is in bytes */
int image_map(const u32 *p, u32 n) {                /* the file, n bytes; stays in memory. 0: that is none */
	nruns = nfilms = whole = 0; runs = films = NULL; if (n < 16 || p[0] != 0x314D3250 || p[1] > n / 12 || p[3] > n / 12 || (p[1] + p[3]) * 12 + 16 > n) return 0; nruns = p[1]; whole = p[2]; nfilms = p[3]; runs = (void *)(p + 4); films = runs + nruns; return 1;
}
int image_film(u32 sector, u32 *at_, u32 *n) { for (u32 i = 0; i < nfilms; i++) if (films[i].first == sector) { *at_ = films[i].at; *n = films[i].n; return 1; } return 0; }      /* does one begin here */
u32 image_sectors(void) { return whole; }           /* 0: the image has all of them */
/* where a sector is in the file (~0: nowhere, it is empty), and how many of the next *n go on like that; 0: the disc ends */
u32 image_at(u32 sector, u32 *n) {
	if (!whole) return sector; if (sector >= whole) { *n = 0; return ~0u; } if (*n > whole - sector) *n = whole - sector;
	u32 lo = 0, hi = nruns; while (lo < hi) { const u32 m = (lo + hi) / 2; if (runs[m].first <= sector) lo = m + 1; else hi = m; }      /* the first one behind it */
	if (lo && sector - runs[lo - 1].first < runs[lo - 1].n) { const u32 k = sector - runs[lo - 1].first; if (*n > runs[lo - 1].n - k) *n = runs[lo - 1].n - k; return runs[lo - 1].at + k; }
	if (lo < nruns && *n > runs[lo].first - sector) *n = runs[lo].first - sector; return ~0u;
}
