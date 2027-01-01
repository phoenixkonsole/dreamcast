/* More memory than there is: 24 MB and the 16 MB beside the signal processor, in the 16 MB of the Dreamcast. A page of the GameCube (64 KB) gets
 * its place when the program touches it for the first time. When there is no more, the one that was not used for the longest time has to go: it waits, packed, in the free part of the memory of the PowerVR, and when that is full
 * in the one of the sound chip. Programs load much that they do not look at again for minutes. From the emulators of the PSP and the
 * PS2, psp/sys/pages.c and ps2/sys/pages.c. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <malloc.h>
#include <string.h>
#include "dc.h"
#include "words.h"
#define PAGE 65536
#ifndef DIRTY
#define DIRTY 0
#endif
#define GIVEN(p) ((p) | 0x1A4)                      /* valid, 64 KB, the system may read and write, written to already */
#define VALID 0x100
#define USED 0x200                                  /* only in the tables: tlb.S has given it to the TLB since ages() */
/* all tables in a row. In them: 0 no memory, WAITING: none yet, it would be full of zeros; AWAY: packed somewhere */
#define PAGES 640                                   /* 256 + 128 of the main memory, 256 of the other one */
u32 page_table[3 * 256];
static const u16 first[4] = { 0, 256, 384, 640 };      /* of each table in pg[] */
static int ix(const u32 *e) { const int k = e - page_table; return first[k >> 8] + (k & 255); }
static u32 *entry(int i) { int k = 2; while (first[k] > i) k--; return &page_table[k * 256 + i - first[k]]; }
#define SLOTS 96
#define PIECES 16                                   /* of a slot, 4 KB each: the copies take as many as they need, anywhere */
#define PIECE 4096
#define LEAVE (1200 << 10)                          /* of the video memory: for the textures of the next pictures */
#define LEAVE_SOUND (500 << 10)                     /* of the memory of the sound chip: for the voices */
#define ROOM (900u << 10)                           /* for pages that have to go before the next picture */
#define SOUND(b) ((u32)slot[b] < 0xA4000000)
static struct { s16 slot; u8 age, raw; u32 when; } pg[PAGES];       /* slot: its first piece. raw: is not packed */
static u8 *slot[SLOTS]; static s16 owner[SLOTS * PIECES], after[SLOTS * PIECES]; static int slots, pieces_free;      /* owner -1: free, -2: there is no slot; after: the next piece of the page or -1 */
static u8 *frame[256]; static int places, places_free, dirty = DIRTY; static u32 turn; struct Pages pages_stats;
#define FRAME(e) ((u8 *)((*(e) & 0x1FFF0000) | 0x80000000))
#define PLACE(s) ((u32 *)(slot[(s) / PIECES] + (s) % PIECES * PIECE))

/* The TLB may only be changed by a program that is not in the cache itself. Everything goes, and those entries that are not of the GameCube come back:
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
static int is_empty(const u32 *p) { for (const u32 *e = p + PAGE / 4; p < e; p += 8) if (p[0] | p[1] | p[2] | p[3] | p[4] | p[5] | p[6] | p[7]) return 0; return 1; }
static void slot_off(int i) { for (int s = pg[i].slot; s >= 0; s = after[s]) { owner[s] = -1; pieces_free++; } pg[i].slot = -1; }
static void ages(void) { for (int i = 0; i < PAGES; i++) { u32 *e = entry(i); if (*e & VALID) { if (*e & USED) pg[i].age = 0; else if (pg[i].age < 255) pg[i].age++; *e &= ~USED; } } tlb_off(); }
static void give(u32 *e, u32 now_) { frame[places_free++] = FRAME(e); *e = now_; }
/* more places. Also in the middle of an exception: nobody reaches for memory of the GameCube while he is in pvr_mem_malloc */
static void slot_new(u8 *m) { int b = 0; while (slot[b]) b++; slot[b] = m; for (int i = 0; i < PIECES; i++) owner[b * PIECES + i] = -1; slots++; pieces_free += PIECES; }
static void slots_more(int need) {                   /* need: this or the end, then nothing is left for textures and voices but the least */
	const u32 video = need ? 256 << 10 : LEAVE, sound = need ? 64 << 10 : LEAVE_SOUND;
	while (pieces_free < 4 * PIECES && slots < SLOTS && pvr_mem_available() > video + PAGE) { u8 *m = pvr_mem_malloc(PAGE); if (!m) break; slot_new((u8 *)(((u32)m & 0x00FFFFFF) | 0xA4000000)); }
	while (pieces_free < 2 * PIECES && slots < SLOTS && snd_mem_available() > sound + PAGE) { u32 m = snd_mem_malloc(PAGE); if (!m) break; slot_new((u8 *)(0xA0800000 + m)); }
}
static void piece_write(int s, const u32 *from) { if (SOUND(s / PIECES)) { g2_write_block_32(from, (u32)PLACE(s), PIECE / 4); return; } volatile u32 *to = PLACE(s); for (int k = 0; k < PIECE / 4; k++) to[k] = from[k]; }
static void piece_read(int s, u32 *to) { if (SOUND(s / PIECES)) { g2_read_block_32(to, (u32)PLACE(s), PIECE / 4); return; } const volatile u32 *from = PLACE(s); for (int k = 0; k < PIECE / 4; k++) to[k] = from[k]; }
static int going, last_piece, search; static u32 piece_buf[PIECE / 4] __attribute__((aligned(32)));
static int piece_new(void) {
	if (!pieces_free) return 0; while (owner[search] != -1) if (++search == SLOTS * PIECES) search = 0;
	owner[search] = going; after[search] = -1; pieces_free--; if (last_piece < 0) pg[going].slot = search; else after[last_piece] = search; last_piece = search; return 1;
}
static volatile uint32_t *piece_after(void) { if (last_piece >= 0) piece_write(last_piece, piece_buf); return piece_new() ? (volatile uint32_t *)piece_buf : NULL; }
static int copy_out(int i, const u32 *from) {       /* 0: there is no room. Then it has no copy */
	going = i; last_piece = -1; pg[i].raw = 0; if (words_pack((const uint32_t *)from, piece_after, 14)) { piece_write(last_piece, piece_buf); return 1; }
	slot_off(i); last_piece = -1; pg[i].raw = 1; for (int k = 0; k < PIECES; k++, from += PIECE / 4) { if (!piece_new()) { slot_off(i); return 0; } piece_write(last_piece, from); } return 1;
}
static void piece_in(u32 *to) { piece_read(last_piece, to); last_piece = after[last_piece]; }
static const uint32_t *piece_next(void) { piece_in(piece_buf); return (const uint32_t *)piece_buf; }
static void copy_in(int i, u32 *to) { last_piece = pg[i].slot; if (pg[i].raw) for (int k = 0; k < PIECES; k++, to += PIECE / 4) piece_in(to); else words_unpack((uint32_t *)to, piece_next); slot_off(i); }
static int page_goes(void) {                        /* the one that has not been used for the longest time. 0: none can */
	static u32 last; int best = -1, most = -1; if (turn - last > 12) { last = turn; ages(); } slots_more(0);
	for (int i = 0; i < PAGES; i++) { if (!(*entry(i) & VALID)) continue; u32 old = turn - pg[i].when; if (old < 8) continue; int score = (pg[i].age << 9) + (old > 511 ? 511 : old); if (score > most) { most = score; best = i; } }
	if (best < 0) return 0; u32 *e = entry(best), *f = (u32 *)FRAME(e);
	if (is_empty(f)) give(e, WAITING); else { if (!copy_out(best, f)) { slots_more(1); if (!copy_out(best, f)) return 0; } give(e, AWAY); pages_stats.out++; }
	tlb_off(); return 1;
}
/* called in an exception. 0: this program needs more than there is */
int page_comes(u32 *e) {
	const int i = ix(e), away = *e == AWAY; turn++;
	static u32 looked; if (!places_free && (!looked || turn - looked > 400)) { looked = turn | 1; for (int k = 0; k < PAGES; k++) { u32 *x = entry(k); if (*x & VALID && is_empty((u32 *)FRAME(x))) give(x, WAITING); } tlb_off(); dirty = 1; }      /* programs clear a lot of memory that they do not need */
	if (!places_free) { dirty = 1; if (!page_goes()) return 0; }
	u8 *f = frame[--places_free]; if (away) { copy_in(i, (u32 *)f); pages_stats.in++; } else if (dirty) memset(f, 0, PAGE);
	pg[i].age = 0; pg[i].when = turn; *e = GIVEN((u32)f & 0x1FFFFFFF); return 1;
}
/* now and then, when nothing else goes on: a little in advance, so that the program does not wait */
void pages_watch(int second) {
	if (places_free < 3 && jit_give_back()) return;
	if (places_free < 3 && pvr_mem_available() + pieces_free * PIECE < ROOM) { draw_less(); for (int n = 0; n < 8 && pvr_mem_available() + pieces_free * PIECE < ROOM && tex_less(); n++) {} draw_less(); }        /* textures can be made again, pages cannot */
	if (places_free > 8) return; int irq = irq_disable(); if (second) ages(); for (int n = 0; n < 2 && places_free < 3; n++) { dirty = 1; if (!page_goes()) break; } irq_restore(irq);
}
/* places side by side that nobody needs so far, for more code */
void *jit_more_space(u32 *n) {
	int irq = irq_disable(); u8 *at = NULL; int k = places_free - 16; if (k > 24) k = 24;
	for (; k >= 6 && !at; k--) for (int i = 0; i < places_free && !at; i++) {
		int c = 0; for (int j = 0; j < places_free; j++) c += frame[j] >= frame[i] && frame[j] < frame[i] + k * PAGE; if (c < k) continue;
		at = frame[i]; *n = k * PAGE; int to = 0; for (int j = 0; j < places_free; j++) if (!(frame[j] >= at && frame[j] < at + k * PAGE)) frame[to++] = frame[j]; places_free = to;
	}
	irq_restore(irq); return at;
}
void jit_more_back(void *p, u32 n) { int irq = irq_disable(); for (u32 i = 0; i < n; i += PAGE) frame[places_free++] = (u8 *)p + i; dirty = 1; irq_restore(irq); }
/* the textures need the place. 0: there is nothing to give */
int pages_less(void) {
	int irq = irq_disable(), best = -1, least = PIECES + 1;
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
/* is there anything but zeros? No page comes for the question */
int ram_there(u32 a) { return page_table[a >> 16] != WAITING; }
int aram_there(u32 a) { return page_table[512 + (a >> 16 & 255)] != WAITING; }
void pages_back(void) {                             /* for the next program */
	jit_give_back();
	for (int i = 0; i < PAGES; i++) { u32 *e = entry(i); if (*e & VALID) give(e, WAITING); else if (*e == AWAY) *e = WAITING; slot_off(i); } tlb_off(); dirty = 1;
}
u32 pages_taken(void) { return (places - places_free) * PAGE; }
u32 pages_init(void) {                              /* how much there is. All but 768 KB: the lists of the kernel, files, threads */
	for (int i = 0; i < SLOTS * PIECES; i++) owner[i] = -2; for (int i = 0; i < PAGES; i++) { pg[i].slot = -1; *entry(i) = WAITING; }
	#ifndef PLACES
#define PLACES 240
#endif
	for (places = PLACES; places > 32; places--) { void *volatile spare = malloc(640 << 10); u8 *m = spare ? memalign(PAGE, places * PAGE) : NULL; free(spare); if (m) { memset(m, 0, places * PAGE); for (int i = 0; i < places; i++) frame[i] = m + (places - 1 - i) * PAGE; break; } }
	places_free = places; return places > 32 ? places * PAGE : 0;
}
