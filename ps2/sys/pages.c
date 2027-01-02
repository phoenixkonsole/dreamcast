/* More memory than there is. A page of the PS2 (64 KB) gets its place when the program touches it for the first time. When there is no more, the
 * one that was not used for the longest time has to go: it waits, packed, in the free part of the memory of the PowerVR, and when that is full
 * in the one of the sound chip. Programs load much that they do not look at again for minutes. What is still as it was read from the disc (origin.c)
 * loses its copy when the place gets scarce, and comes from there again. From the emulator of the PSP, psp/sys/pages.c. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <malloc.h>
#include <string.h>
#include "dc.h"
#include "words.h"
#include "bytes.h"
#define PAGE 65536
#define GIVEN(p) ((p) | 0x1A4)                      /* valid, 64 KB, the system may read and write, written to already */
#define VALID 0x100
#define USED 0x200                                  /* only in the tables: tlb.S has given it to the TLB since ages() */
/* all tables in a row. In them: 0 no memory, WAITING: none yet, it would be full of zeros; AWAY: packed somewhere, ONDISC: has to be read again */
#define PAGES 642
u32 page_table[8 * 256];
static const u16 first[8] = { 0, 256, 512, 513, 545, 609, 641, 642 };      /* of each table in pg[] */
static int ix(const u32 *e) { const int k = e - page_table; return first[k >> 8] + (k & 255); }
static u32 *entry(int i) { int k = 6; while (first[k] > i) k--; return &page_table[k * 256 + i - first[k]]; }
#define SLOTS 96
#define PIECES 32                                   /* of a slot, 2 KB each: the copies take as many as they need, anywhere */
#define PIECE 2048
#define LEAVE (1200 << 10)                          /* of the video memory: for the textures of the next pictures */
#define LEAVE_SOUND (500 << 10)                     /* of the memory of the sound chip: for the voices */
#define SOUND(b) ((u32)slot[b] < 0xA4000000)
static struct { s16 slot; u8 age, raw, disc, clean; u32 when, stuck; } pg[PAGES];       /* slot: its first piece. raw: 1 is not packed, 2 by bytes.h. disc: the copy is the same as on the disc. stuck: there was no room for it */
static u8 *slot[SLOTS]; static s16 owner[SLOTS * PIECES], after[SLOTS * PIECES]; static int slots, pieces_free;      /* owner -1: free, -2: there is no slot; after: the next piece of the page or -1 */
static u8 *frame[256]; static int places, places_free, dirty; static u32 turn; struct Pages pages_stats;
#define FRAME(e) ((u8 *)((*(e) & 0x1FFF0000) | 0x80000000))
#define PLACE(s) ((u32 *)(slot[(s) / PIECES] + (s) % PIECES * PIECE))

/* The TLB may only be changed by a program that is not in the cache itself. Everything goes, and those entries that are not of the PS2 come back:
 * to delete single ones would do on the SH-4, but Flycast goes on with what it knew */
static struct { u32 at, what, where; } others[64];
static void __attribute__((noinline, aligned(32))) tlb_anew(int n) {
	volatile u32 *c = (volatile u32 *)0xFF000010; *c |= 4; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop");
	for (int i = 0; i < n; i++) { volatile u32 *e = (volatile u32 *)others[i].at; e[0x1000000 / 4] = others[i].where; *e = others[i].what; } asm volatile("nop; nop; nop; nop; nop; nop; nop; nop");
}
static void tlb_off(void) {
	int irq = irq_disable(), n = 0; void (*anew)(int) = (void (*)(int))(((u32)tlb_anew & 0x1FFFFFFF) | 0xA0000000);
	for (int i = 0; i < 64; i++) { volatile u32 *e = (volatile u32 *)(0xF6000000 + i * 256); u32 v = *e; if (v & 0x100 && v >= 0x80000000) { others[n].at = (u32)e; others[n].what = v; others[n++].where = e[0x1000000 / 4]; } }
	anew(n); irq_restore(irq);
}
/* Has a program written to its memory? Who wants to know that makes the pages 'clean': then the first write to one raises an exception. Graphics that are
 * sent again for each picture need not be looked at any more as long as nobody has touched them (gs.c) */
#define WRITTEN 4                                   /* in the tables and the TLB: writing raises no exception */
static u32 writes[PAGES];                           /* how often a clean page was written to */
static u32 given(int i, const u8 *f) { return GIVEN((u32)f & 0x1FFFFFFF) & (pg[i].clean ? ~WRITTEN : ~0u); }
static void __attribute__((noinline, aligned(32))) tlb_written(u32 what) { *(volatile u32 *)0xF6000080 = what; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop"); }      /* the entry for this address */
void page_written(u32 a) {
	static u32 last; u32 *e = &page_top[a >> 24][a >> 16 & 255]; const int i = ix(e); if (!(*e & WRITTEN)) { *e |= WRITTEN; pg[i].clean = 0; writes[i]++; pages_stats.written++; last = 0; }
	if (last == a) { tlb_off(); last = 0; return; } last = a;
	((void (*)(u32))(((u32)tlb_written & 0x1FFFFFFF) | 0xA0000000))((a & 0xFFFF0000) | 0x300);
}
/* a number that stays the same as long as nobody writes to these n bytes; 0: that is not known. arm: from now on it is */
u32 mem_state(const void *p, u32 n, int arm) {
	const u32 a = (u32)p; u32 sum = 1; int off = 0; if (a >= 0x80000000) return 0;
	for (u32 k = a >> 16; k <= (a + n - 1) >> 16; k++) {
		u32 *e = &page_top[k >> 8][k & 255]; if (e < page_table || e >= page_table + 7 * 256 || !*e) return 0; const int i = ix(e);
		if (!pg[i].clean) { if (!arm) return 0; pg[i].clean = 1; if (*e & VALID) { *e &= ~WRITTEN; off = 1; } } sum += writes[i];
	}
	if (off) tlb_off(); return sum;
}
static int is_empty(const u32 *p) { for (const u32 *e = p + PAGE / 4; p < e; p += 8) if (p[0] | p[1] | p[2] | p[3] | p[4] | p[5] | p[6] | p[7]) return 0; return 1; }
static void slot_off(int i) { for (int s = pg[i].slot; s >= 0; s = after[s]) { owner[s] = -1; pieces_free++; } pg[i].slot = -1; }
static void ages(void) { for (int i = 0; i < PAGES; i++) { u32 *e = entry(i); if (*e & VALID) { if (*e & USED) pg[i].age = 0; else if (pg[i].age < 255) pg[i].age++; *e &= ~USED; } } tlb_off(); }
static void give(u32 *e, u32 now_) { frame[places_free++] = FRAME(e); *e = now_; }
/* more places. Also in the middle of an exception: nobody reaches for memory of the PS2 while he is in pvr_mem_malloc */
static void slot_new(u8 *m) { int b = 0; while (slot[b]) b++; slot[b] = m; for (int i = 0; i < PIECES; i++) owner[b * PIECES + i] = -1; slots++; pieces_free += PIECES; }
static void slots_more(void) {
	const u32 less = pieces_free < PIECES ? 2 : 0;      /* better fewer textures and voices than none of it */
	while (pieces_free < 4 * PIECES && slots < SLOTS && pvr_mem_available() > LEAVE / (1 + less) + PAGE) { u8 *m = pvr_mem_malloc(PAGE); if (!m) break; slot_new((u8 *)(((u32)m & 0x00FFFFFF) | 0xA4000000)); }
	while (pieces_free < 2 * PIECES && slots < SLOTS && snd_mem_available() > LEAVE_SOUND / (1 + less / 2) + PAGE) { u32 m = snd_mem_malloc(PAGE); if (!m) break; slot_new((u8 *)(0xA0800000 + m)); }
}
static void piece_write(int s, const u32 *from) { if (SOUND(s / PIECES)) { g2_write_block_32(from, (u32)PLACE(s), PIECE / 4); return; } volatile u32 *to = PLACE(s); for (int k = 0; k < PIECE / 4; k++) to[k] = from[k]; }
static void piece_read(int s, u32 *to) { if (SOUND(s / PIECES)) { g2_read_block_32(to, (u32)PLACE(s), PIECE / 4); return; } const volatile u32 *from = PLACE(s); for (int k = 0; k < PIECE / 4; k++) to[k] = from[k]; }
#ifdef CHECK_PAGES                                  /* does everything come back as it went? */
static u32 sums[PAGES], wrong, right;
static u32 sum_of(const u32 *p) { u32 a = 1, b = 0; for (const u32 *e = p + PAGE / 4; p < e; p++) { a += *p; b += a; } return a ^ (b << 7 | b >> 25); }
#define SUM_OUT(i, f) (sums[i] = sum_of((const u32 *)(f)))
#define SUM_IN(i, f, how) do { if (sums[i] != sum_of((const u32 *)(f))) { if (wrong++ < 40) dbgio_printf("PS2 page %d is wrong: %s, %d, after %lu right ones\n", i, how, pg[i].raw, (unsigned long)right); } else right++; } while (0)
#else
#define SUM_OUT(i, f) ((void)0)
#define SUM_IN(i, f, how) ((void)0)
#endif
static int going, last_piece, search; static u32 piece_buf[PIECE / 4] __attribute__((aligned(32)));
static int piece_new(void) {
	if (!pieces_free) return 0; while (owner[search] != -1) if (++search == SLOTS * PIECES) search = 0;
	owner[search] = going; after[search] = -1; pieces_free--; if (last_piece < 0) pg[going].slot = search; else after[last_piece] = search; last_piece = search; return 1;
}
static volatile uint32_t *piece_after(void) { if (last_piece >= 0) piece_write(last_piece, piece_buf); return piece_new() ? (volatile uint32_t *)piece_buf : NULL; }
#define TIGHT 26
static u8 tight[TIGHT * PIECE] __attribute__((aligned(32)));
static int copy_out(int i, const u32 *from, int most) {      /* most: pieces. 0: there is no room. Then it has no copy */
	going = i; last_piece = -1; pg[i].raw = 0; int n = words_pack((const uint32_t *)from, piece_after, most < 28 ? most : 28); if (n) { piece_write(last_piece, piece_buf); if (n < 9) return 1; }
	if (!n) slot_off(i); int k = n ? n - 1 : pieces_free < most ? pieces_free : most; if (k > TIGHT) k = TIGHT;
	if (k && (k = bytes_pack((const u8 *)from, tight, k * PIECE))) { slot_off(i); last_piece = -1; pg[i].raw = 2; for (int at = 0; at < k; at += PIECE) { piece_new(); piece_write(last_piece, (const u32 *)(tight + at)); } return 1; }
	if (n) return 1; if (most < PIECES || pieces_free < PIECES) return 0;
	last_piece = -1; pg[i].raw = 1; for (int k = 0; k < PIECES; k++, from += PIECE / 4) { piece_new(); piece_write(last_piece, from); } return 1;
}
static void piece_in(u32 *to) { piece_read(last_piece, to); last_piece = after[last_piece]; }
static const uint32_t *piece_next(void) { piece_in(piece_buf); return (const uint32_t *)piece_buf; }
static void copy_in(int i, u32 *to) { last_piece = pg[i].slot; if (pg[i].raw == 1) for (int k = 0; k < PIECES; k++, to += PIECE / 4) piece_in(to); else if (pg[i].raw) { for (u32 *p = (u32 *)tight; last_piece >= 0; p += PIECE / 4) piece_in(p); bytes_unpack(tight, (u8 *)to); } else words_unpack((uint32_t *)to, piece_next); slot_off(i); }
/* the oldest copy that the disc has, too, makes room */
static int copy_drops(void) {
	int best = -1; for (int i = 0; i < first[2]; i++) if (pg[i].disc && *entry(i) == AWAY && (best < 0 || (s32)(pg[i].when - pg[best].when) < 0)) { if (origin_whole(i)) best = i; else pg[i].disc = 0; }
	if (best < 0) return 0; slot_off(best); *entry(best) = ONDISC; pages_stats.dropped++; return 1;
}
static int page_goes(void) {                        /* the one that has not been used for the longest time. 0: none can */
	static u32 last; int best, most; if (turn - last > 12) { last = turn; ages(); } slots_more(); while (pieces_free < 2 * PIECES && copy_drops()) ;
	/* when the place gets scarce those go first that become small */
	int room = pieces_free > slots * PIECES / 2 ? PIECES : pieces_free > slots * PIECES / 4 ? 20 : 14;
again: best = most = -1;
	for (int i = 0; i < PAGES; i++) { if (i == first[2] || i == first[6] || !(*entry(i) & VALID)) continue; u32 old = turn - pg[i].when; if (old < 8 || (pg[i].stuck && (s32)(turn - pg[i].stuck) < 60)) continue; int score = (pg[i].age << 9) + (old > 511 ? 511 : old); if (score > most) { most = score; best = i; } }      /* not those of the vector units and the small fast memory */
	if (best < 0) { if (room == PIECES) return 0; room = PIECES; for (int i = 0; i < PAGES; i++) pg[i].stuck = 0; goto again; } u32 *e = entry(best), *f = (u32 *)FRAME(e);
	if (is_empty(f)) give(e, WAITING);
	else {
		const int disc = best < first[2] && origin_same(best, f); SUM_OUT(best, f);
		if (pieces_free && copy_out(best, f, room)) { pg[best].disc = disc; give(e, AWAY); pages_stats.out++; } else if (disc) { give(e, ONDISC); pages_stats.dropped++; } else { pg[best].stuck = turn | 1; goto again; }      /* another one may be smaller */
	}
	tlb_off(); return 1;
}
/* called in an exception. 0: this program needs more than there is */
/* A page from the disc: that cannot be done in an exception. The program goes on in page_reads(), and what it was doing is put back afterwards */
static irq_context_t before __attribute__((aligned(32))); static u32 *coming; static u8 *coming_to;
static void page_reads(void) {
	u8 *const to = coming_to; if (!origin_again(ix(coming), to, disc_part)) fatal("The disc cannot be read"); SUM_IN(ix(coming), to, "disc");
	*coming = given(ix(coming), to); coming = NULL; pages_stats.disc++; asm volatile("trapa #0x51"); for (;;) ;
}
static void goes_on(irq_t code, irq_context_t *c, void *data) { (void)code; (void)data; *c = before; }
int page_comes(u32 *e, irq_context_t *c) {
	const int i = ix(e), away = *e == AWAY, disc = *e == ONDISC; turn++; if (coming) return 0;
	static u32 looked; if (!places_free && (!looked || turn - looked > 400)) { looked = turn | 1; for (int k = 0; k < PAGES; k++) { u32 *x = entry(k); if (*x & VALID && is_empty((u32 *)FRAME(x))) give(x, WAITING); } tlb_off(); dirty = 1; }      /* programs clear a lot of memory that they do not need */
	if (!places_free) { dirty = 1; if (!page_goes()) return 0; }
	u8 *f = frame[--places_free]; if (away) { copy_in(i, (u32 *)f); SUM_IN(i, f, "copy"); pages_stats.in++; } else if (dirty) memset(f, 0, PAGE);
	pg[i].age = 0; pg[i].when = turn; pg[i].stuck = 0;
	if (disc) { before = *c; coming = e; coming_to = f; c->pc = (u32)page_reads; c->r[15] = (c->r[15] & ~31u) - 64; c->sr &= ~0xF0; c->fpscr = 0x40000; return 1; } *e = given(i, f); return 1;
}
/* now and then, when nothing else goes on: a little in advance, so that the program does not wait */
void pages_watch(int second) {
	if (places_free > 8) return; if (pieces_free < 10 * PIECES) { slots_more(); if (pieces_free < 10 * PIECES) { extern void gs_gives(void); gs_gives(); slots_more(); } } int irq = irq_disable(); if (second) ages(); for (int n = 0; n < 2 && places_free < 3; n++) { dirty = 1; if (!page_goes()) break; } irq_restore(irq);
}
/* the textures need the place. 0: there is nothing to give */
int pages_less(void) {
	int irq = irq_disable(), best = -1, least = PIECES + 1; while (pieces_free < 2 * PIECES && copy_drops()) ;
	for (int b = 0; b < SLOTS; b++) if (slot[b] && !SOUND(b)) { int n = 0; for (int k = b * PIECES; k < (b + 1) * PIECES; k++) n += owner[k] >= 0; if (n < least) { least = n; best = b; } }
	if (best >= 0) {                                /* what is in there moves to another slot */
		int a = best * PIECES, z = a + PIECES; if (pieces_free - (PIECES - least) < least) best = -1;
		else for (int k = a, to = 0; k < z; k++) if (owner[k] >= 0) {
			while (owner[to] != -1 || (to >= a && to < z)) to++; piece_read(k, piece_buf); piece_write(to, piece_buf);
			int i = owner[k]; if (pg[i].slot == k) pg[i].slot = to; else { int w = pg[i].slot; while (after[w] != k) w = after[w]; after[w] = to; } owner[to] = i; after[to] = after[k]; owner[k] = -1;
		}
		if (best >= 0) { for (int k = a; k < z; k++) owner[k] = -2; pieces_free -= PIECES; slots--; pvr_mem_free((pvr_ptr_t)(((u32)slot[best] & 0x00FFFFFF) | 0xA4000000)); slot[best] = NULL; }
	}
	irq_restore(irq); return best >= 0;
}
/* n places in a row for somebody else, until he gives them back. NULL: the program needs them too much */
static u8 *all; static int lent;
u8 *pages_lend(int n) {
	if (lent || n > places - 40) return NULL;
	for (int tries = 0; places_free < n; tries++) { if (tries > places * 4) return NULL; const int irq = irq_disable(); turn++; dirty = 1; page_goes(); irq_restore(irq); }
	const int irq = irq_disable(); u8 *const end = all + n * PAGE; int k = 0;
	for (int i = 0; i < PAGES; i++) {                /* who is in there moves out */
		u32 *e = entry(i); if (!(*e & VALID) || (u32)FRAME(e) >= (u32)end) continue; while (frame[k] < end) k++;
		u8 *const f = FRAME(e), *const to = frame[k]; memcpy(to, f, PAGE); *e = given(i, to); frame[k] = f;
	}
	int m = 0; for (int i = 0; i < places_free; i++) if (frame[i] >= end) frame[m++] = frame[i]; places_free = m; lent = n; dirty = 1; tlb_off(); irq_restore(irq); return all;
}
void pages_returned(void) { const int irq = irq_disable(); while (lent) frame[places_free++] = all + --lent * PAGE; dirty = 1; irq_restore(irq); }
void pages_back(void) {                             /* for the next program */
	for (int i = 0; i < PAGES; i++) { u32 *e = entry(i); if (*e & VALID) give(e, WAITING); else if (*e) *e = WAITING; slot_off(i); pg[i].disc = 0; pg[i].stuck = 0; if (pg[i].clean) writes[i]++; pg[i].clean = 0; } tlb_off(); dirty = 1;
}
void pages_report(void) {                           /* when there was not enough */
	int n[6] = { 0 }, sl = 0; for (int i = 0; i < PAGES; i++) { const u32 e = *entry(i); if (e & VALID) n[0]++; else if (e == AWAY) n[1]++; else if (e == ONDISC) n[2]++; if (e & VALID && pg[i].stuck) n[3]++; if (e == AWAY && pg[i].raw == 1) n[4]++; if (e == AWAY && i >= first[4]) n[5]++; } for (int b = 0; b < SLOTS; b++) sl += slot[b] && SOUND(b);
	printf("PS2 pages: %d here, %d put aside (%d as they are, %d of the graphics chip), %d left to the disc, %d did not fit; %d places of 64 KB in the video memory, %d in that of the sound, %d KB free in them; %lu KB and %lu KB free elsewhere\n", n[0], n[1], n[4], n[5], n[2], n[3], slots - sl, sl, pieces_free * 2, (unsigned long)pvr_mem_available() >> 10, (unsigned long)snd_mem_available() >> 10);
}
u32 pages_taken(void) { return (places - places_free) * PAGE; }
u32 pages_init(void) {                              /* how much there is. All but 768 KB: the lists of the kernel, files, threads */
	irq_set_handler(IRQ_TRAP_CODE(0x51), goes_on, NULL); for (int i = 0; i < SLOTS * PIECES; i++) owner[i] = -2; for (int i = 0; i < PAGES; i++) { pg[i].slot = -1; *entry(i) = WAITING; }
	for (places = 240; places > 32; places--) { void *volatile spare = malloc(640 << 10); u8 *m = spare ? memalign(PAGE, places * PAGE) : NULL; free(spare); if (m) { memset(m, 0, places * PAGE); for (int i = 0; i < places; i++) frame[i] = m + (places - 1 - i) * PAGE; all = m; break; } }
	places_free = places; return places > 32 ? places * PAGE : 0;
}
