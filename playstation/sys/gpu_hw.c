/* Scenes for the PowerVR. They are collected in main memory, in chunks, because a program can work on several pictures at the same time, and so
 * that a picture can still be changed or left out at its end. From there everything goes by interrupts: DMA to the tile accelerator, drawing,
 * and the flip at the vertical blank. The processor only waits if two pictures are on their way already.
 * Consulted: KallistiOS, kernel/arch/dreamcast/hardware/pvr (registers and their order).
 * Part of the PlayStation emulator. SPDX-License-Identifier: GPL-2.0-or-later */
#include <kos.h>
#include <dc/asic.h>
#include <dc/video.h>
#include <dc/vblank.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include "gpudc.h"

#define CHUNKS 152                               /* 1.2 MB for everything that is on its way */
#define SCENES 8
enum { FREE, OPEN, QUEUED, FILLING, FULL, DRAWING };
static struct chunk chunk[CHUNKS], *spare; static struct scene scene[SCENES], *queue[SCENES]; static int queued; static uint32_t numbers;
static semaphore_t event = SEM_INITIALIZER(0);

/* ---- video memory. In each half lies what one scene needs for itself: parameters, bins, tiles, and one of the two pictures of the screen */
#define TILES_X 20
#define TILES_Y 15
#define TA_VERTS 0xB0000
#define BIN 128                                  /* bytes for each tile and list; what does not fit goes on behind them */
#define TA_BINS (BIN * 3 * TILES_X * TILES_Y)
#define TA_MORE (TA_BINS * 2)
#define AT_BINS TA_VERTS
#define AT_TILES (AT_BINS + TA_BINS + TA_MORE + 128)
#define AT_FRAME ((AT_TILES + (TILES_X * TILES_Y + 1) * 24 + 127) & ~127)
#define HALF_USED ((AT_FRAME + 640 * 480 * 2 + 2047) & ~2047)
#define V32(a) ((volatile uint32_t *)(0xA5000000 + (a)))

#define UNIT 2048                                /* of the memory for textures */
#define UNITS ((0x800000 - 2 * HALF_USED) / UNIT)
static uint32_t used[UNITS / 32 + 1]; static int vram_at;
static int taken(int i) { return used[i >> 5] >> (i & 31) & 1; }
uint32_t vram_get(uint32_t bytes) {
	const int n = (bytes + UNIT - 1) / UNIT; int i = vram_at, run = 0;
	for (int seen = 0; seen < UNITS + n; seen++, i++) {
		if (i >= UNITS) { i = 0; run = 0; }
		if (!(i & 31) && used[i >> 5] == 0xFFFFFFFF) { run = 0; i += 31; seen += 31; continue; }
		if (taken(i)) { run = 0; continue; }
		if (++run < n) continue;
		vram_at = i + 1;
		for (int k = i - n + 1; k <= i; k++) used[k >> 5] |= 1u << (k & 31);
		return 2 * HALF_USED + (i - n + 1) * UNIT;
	}
	return 0;
}
void vram_put(uint32_t at, uint32_t bytes) { for (int i = (at - 2 * HALF_USED) / UNIT, n = (bytes + UNIT - 1) / UNIT; n--; i++) used[i >> 5] &= ~(1u << (i & 31)); }

/* No other thread may use the store queues meanwhile; the one with the sound does it without interrupts, too. */
void vram_load(uint32_t at, const void *from, uint32_t bytes) {
	if (!vram_window) { pvr_txr_load(from, TEX(at), bytes); return; }
	while (bytes) { const uint32_t n = bytes < 2048 ? bytes : 2048; const int old = irq_disable(); sq_fast_cpy((void *)(VRAM_WINDOW + at), from, n / 32); irq_restore(old); at += n; from = (const uint8_t *)from + n; bytes -= n; }
}

static struct { uint32_t at, bytes, scene; } later[256]; static int laters;
static void vram_due(void) {
	const uint32_t a = scenes_alive(); int n = 0;
	for (int i = 0; i < laters; i++) if ((int32_t)(later[i].scene - a) < 0) vram_put(later[i].at, later[i].bytes); else later[n++] = later[i];
	laters = n;
}
int vram_room(void) { if (laters == 256) vram_due(); return laters < 256; }
void vram_later(uint32_t at, uint32_t bytes, uint32_t n) {
	while (!vram_room() && hw_waited());
	if (laters == 256) return;
	later[laters].at = at; later[laters].bytes = bytes; later[laters++].scene = n;
}

/* ---- by interrupts */
static struct { struct scene *s; struct chunk *next; int list, sent; } set[2]; static int filling = -1, drawing = -1, last_set = 1;
static volatile int flip, view; static uint32_t shown[2];                  /* flip: a picture is ready and waits for the vertical blank */
static uint32_t loaded[BANKS][16];               /* what is in the palette memory */
static uint8_t last_words[LISTS][64] __attribute__((aligned(32)));       /* ends a list; an empty one needs at least a header */
static uint8_t end_word[32] __attribute__((aligned(32)));

static void dma(const void *p, uint32_t bytes) {
	*(volatile uint32_t *)0xFFA0002C = 0;                 /* CHCR2, then source, count, and on */
	*(volatile uint32_t *)0xFFA00020 = (uint32_t)p & 0x1FFFFFFF; *(volatile uint32_t *)0xFFA00028 = bytes / 32; *(volatile uint32_t *)0xFFA0002C = 0x12C1;
	*(volatile uint32_t *)0xA05F6800 = 0x10000000; *(volatile uint32_t *)0xA05F6804 = bytes; *(volatile uint32_t *)0xA05F6808 = 1;
}
static void ta_open(int i) {
	const uint32_t at = i * 0x400000;
	PVR_SET(PVR_TA_OPB_END, 0x800000 - 4); PVR_SET(PVR_TA_OPB_START, at + AT_BINS); PVR_SET(PVR_TA_OPB_INIT, at + AT_BINS + TA_BINS);
	PVR_SET(PVR_TA_VERTBUF_START, at); PVR_SET(PVR_TA_VERTBUF_END, at + TA_VERTS);
	PVR_SET(PVR_TILEMAT_CFG, (TILES_Y - 1) << 16 | (TILES_X - 1)); PVR_SET(PVR_OPB_CFG, 3 | 3 << 8 | 3 << 16);
	PVR_SET(PVR_TA_INIT, PVR_TA_INIT_GO); (void)PVR_GET(PVR_TA_INIT);
	PVR_SET(PVR_TA_OPB_END, at + AT_BINS + TA_BINS + TA_MORE);
}
static void chunk_back(struct chunk *c) { c->next = spare; spare = c; }
/* the next piece of the scene that is being registered */
static void feed(void) {
	struct scene *s = set[filling].s; struct chunk *c = set[filling].next;
	if (c) { dma(c->data, c->bytes); return; }
	if (set[filling].list < LISTS) { const int l = set[filling].list; if (s->first[l]) dma(end_word, 32); else dma(last_words[l], 64); }
}
static void fed(void) {                          /* a piece has arrived */
	if (filling < 0) return;
	struct scene *s = set[filling].s; struct chunk *c = set[filling].next;
	if (c) {
		set[filling].next = c->next; chunk_back(c);
	} else {
		const int l = ++set[filling].list;
		if (l < LISTS) set[filling].next = s->first[l];
	}
	if (set[filling].list < LISTS) feed();
}
static void draw(int i) {
	struct scene *s = set[i].s; const uint32_t at = i * 0x400000, end = set[i].sent;
	volatile uint32_t *pal = (volatile uint32_t *)0xA05F9000;
	for (uint64_t m = s->banks; m; m &= m - 1) {
		const int b = __builtin_ctzll(m);
		for (int k = 0; k < 16; k++) if (loaded[b][k] != s->pal[b][k]) pal[b * 16 + k] = loaded[b][k] = s->pal[b][k];
	}
	/* the plane behind everything */
	volatile uint32_t *v = V32(end); union { float f; uint32_t i; } z = { 1e-7f }, w = { 640 }, h = { 480 };
	v[0] = 0x90800000; v[1] = 0x20800440; v[2] = 0;
	v[3] = 0; v[4] = h.i; v[5] = z.i; v[6] = s->back; v[7] = 0; v[8] = 0; v[9] = z.i; v[10] = s->back; v[11] = w.i; v[12] = h.i; v[13] = z.i; v[14] = s->back;
	PVR_SET(PVR_ISP_TILEMAT_ADDR, at + AT_TILES); PVR_SET(PVR_ISP_VERTBUF_ADDR, at);
	const uint32_t to = s->target ? s->target | 1 << 24 : (view ^ 1) * 0x400000 + AT_FRAME; if (!s->target) shown[view ^ 1] = s->number;
	PVR_SET(PVR_RENDER_ADDR, to); PVR_SET(PVR_RENDER_ADDR_2, to);
	PVR_SET(PVR_BGPLANE_CFG, 0x01000000 | (end - at) << 1); PVR_SET(PVR_BGPLANE_Z, z.i);
	PVR_SET(PVR_PCLIP_X, (s->target ? s->tw - 1 : 639) << 16); PVR_SET(PVR_PCLIP_Y, (s->target ? s->th - 1 : 479) << 16); PVR_SET(PVR_RENDER_MODULO, STRIDE * 2 / 8);
	PVR_SET(0x0048, s->mask ? 0x00800003 : 1);   /* ARGB1555 or RGB565 */
	PVR_SET(PVR_ISP_START, PVR_ISP_START_GO);
}
static void go_on(void) {
	if (drawing < 0) {
		int i = -1;
		for (int k = 0; k < 2; k++) if (set[k].s && set[k].s->state == FULL && (i < 0 || k != last_set)) i = k;
		if (i >= 0 && (set[i].s->target || !flip)) { drawing = last_set = i; set[i].s->state = DRAWING; draw(i); }
	}
	if (filling < 0 && queued) {
		int i = !set[0].s ? 0 : !set[1].s ? 1 : -1; if (i < 0) return;
		/* in turn, go_on() goes by it */
		if (!set[0].s && !set[1].s) i = last_set ^ 1;
		struct scene *s = queue[0]; queued--; memmove(queue, queue + 1, queued * sizeof *queue);
		filling = i; s->state = FILLING; set[i].s = s; set[i].list = 0; set[i].next = s->first[0]; set[i].sent = 0;
		ta_open(i); feed();
	}
}
static void on_event(uint32_t code, void *data) {
	switch (code) {
	case ASIC_EVT_PVR_DMA: fed(); break;
	case ASIC_EVT_PVR_OPAQUEDONE: case ASIC_EVT_PVR_TRANSDONE: case ASIC_EVT_PVR_PTDONE:
		if (filling < 0 || ++set[filling].sent < LISTS) break;
		set[filling].sent = PVR_GET(PVR_TA_VERTBUF_POS); set[filling].s->state = FULL; filling = -1;
		go_on(); break;
	case ASIC_EVT_PVR_RENDERDONE_TSP:
		if (drawing < 0) break;
		if (!set[drawing].s->target) flip = 1;
		set[drawing].s->state = FREE; set[drawing].s = NULL; drawing = -1;
		go_on(); break;
	}
	if (sem_count(&event) < 1) sem_signal(&event);
}
static void on_vblank(uint32_t code, void *data) {
	if (!flip) return;
	view ^= 1; flip = 0; vid_set_start(view * 0x400000 + AT_FRAME);
	go_on(); if (sem_count(&event) < 1) sem_signal(&event);
}

struct gpu_count gpu_count;
/* ---- from the program */
static void rescue(void) {                       /* the PowerVR is stuck: what is on its way is lost, the next picture comes */
	const int o = irq_disable();
	printf("PS PowerVR stuck: filling %d list %d, drawing %d, queue %d, flip %d", filling, filling < 0 ? 0 : set[filling].list, drawing, queued, flip);
	for (int i = 0; i < SCENES; i++) printf(" %d:%d", (int)scene[i].number, scene[i].state);
	printf(" sets %d %d ta %08x\n", set[0].s ? set[0].s->state : 0, set[1].s ? set[1].s->state : 0, (unsigned)PVR_GET(PVR_TA_VERTBUF_POS));
	PVR_SET(PVR_RESET, PVR_RESET_ALL); PVR_SET(PVR_RESET, PVR_RESET_NONE);
	*(volatile uint32_t *)0xFFA0002C = 0; *(volatile uint32_t *)0xA05F6808 = 0;
	if (filling >= 0) {
		struct chunk *c = set[filling].next; int l = set[filling].list;
		for (;;) { while (c) { struct chunk *n = c->next; chunk_back(c); c = n; } if (++l >= LISTS) break; c = set[filling].s->first[l]; }
	}
	for (int i = 0; i < 2; i++) if (set[i].s) { set[i].s->state = FREE; set[i].s = NULL; }
	filling = drawing = -1; flip = 0; go_on();
	irq_restore(o);
}
void hw_wait(void) {
	const uint64_t t = timer_us_gettime64();
	if (sem_wait_timed(&event, 300)) rescue();
	COUNT(waits, 1); screen_waited += timer_us_gettime64() - t;
}
static int busy(void) { int n = 0; for (int i = 0; i < SCENES; i++) n += scene[i].state > OPEN; return n; }
int hw_behind(void) { return busy() > 2; }
int hw_waited(void) { if (!busy()) return 0; hw_wait(); return 1; }
void hw_idle(void) { while (busy()) hw_wait(); }
uint32_t scenes_alive(void) {
	uint32_t m = numbers + 1; for (int i = 0; i < SCENES; i++) if (scene[i].state != FREE && (int32_t)(scene[i].number - m) < 0) m = scene[i].number;
	return m;
}
uint32_t scene_last(void) { return numbers; }
int scene_done(uint32_t n) { for (int i = 0; i < SCENES; i++) if (scene[i].state != FREE && scene[i].number == n) return 0; return 1; }
const uint16_t *screen_with(uint32_t n) {
	for (int i = 0; i < 2; i++) if (shown[i] == n) return (const uint16_t *)V32(i * 0x400000 + AT_FRAME);
	return NULL;
}
void scene_move(struct scene *s, float kx, float ky, float dx, float dy) {
	for (int l = 0; l < LISTS; l++) for (struct chunk *c = s->first[l]; c; c = c->next) {
		Vertex *v = (Vertex *)c->data, *e = c == s->last[l] ? (Vertex *)s->out[l] : (Vertex *)(c->data + c->bytes);
		for (; v < e; v++) if (v->flags >= PVR_CMD_VERTEX) { v->x = v->x * kx + dx; v->y = v->y * ky + dy; line_out(v); }
	}
}
struct scene *scene_new(void) {
	vram_due();
	for (;;) {
		for (int i = 0; i < SCENES; i++) if (scene[i].state == FREE) {
			struct scene *s = scene + i;
			memset(s, 0, offsetof(struct scene, palver)); s->z = 1; s->number = ++numbers; s->back = 0xFF000000; s->state = OPEN;
			return s;
		}
		if (!busy()) return NULL;
		hw_wait();
	}
}
static void chunks_back(struct scene *s) {
	const int o = irq_disable();
	for (int l = 0; l < LISTS; l++) for (struct chunk *c = s->first[l], *n; c; c = n) { n = c->next; chunk_back(c); }
	irq_restore(o);
}
void scene_drop(struct scene *s) { chunks_back(s); s->state = FREE; }
int scene_more(struct scene *s, int l) {
	struct chunk *c = NULL;
	while (s->chunks < SCENE_CHUNKS) {
		const int o = irq_disable(); if ((c = spare)) spare = c->next; irq_restore(o);
		if (c || !busy()) break;
		hw_wait();
	}
	if (!c) return -1;
	c->next = NULL; c->bytes = 0; if (++s->chunks > SCENE_CHUNKS - 10) draw_forget();
	if (s->last[l]) { s->last[l]->next = c; s->last[l]->bytes = (uint8_t *)s->out[l] - s->last[l]->data; } else s->first[l] = c;
	s->last[l] = c; s->out[l] = (uint32_t *)c->data; s->end[l] = (uint32_t *)(c->data + CHUNK - 32 * 6); s->head[l] = NULL;
	return 0;
}
void scene_go(struct scene *s) {
	COUNT(scenes, 1);
	for (int l = 0; l < LISTS; l++) if (s->last[l]) s->last[l]->bytes = (uint8_t *)s->out[l] - s->last[l]->data;
	while (busy() > 3) hw_wait();
	const int o = irq_disable();
	/* a picture that waits yet is older than this one, which the screen shows then instead */
	if (!s->target) for (int i = 0; i < queued; i++) if (!queue[i]->target) { scene_drop(queue[i]); queued--; memmove(queue + i, queue + i + 1, (queued - i) * sizeof *queue); i--; }
	s->state = QUEUED; queue[queued++] = s; go_on();
	irq_restore(o);
}

void header(pvr_poly_hdr_t *h, int list, int src, int dst, uint32_t format, int w, int hh, uint32_t at) {
	static const uint8_t L[LISTS] = { PVR_LIST_OP_POLY, PVR_LIST_TR_POLY, PVR_LIST_PT_POLY }; pvr_poly_cxt_t c;
	if (w) { pvr_poly_cxt_txr(&c, L[list], format, w, hh, TEX(at), PVR_FILTER_NONE); c.txr.env = PVR_TXRENV_MODULATEALPHA; }
	else pvr_poly_cxt_col(&c, L[list]);
	c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_GEQUAL; c.gen.alpha = 1; c.blend.src = src; c.blend.dst = dst;
	pvr_poly_compile(h, &c);
}
void quad(struct scene *s, int l, const pvr_poly_hdr_t *h, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, uint32_t c) {
	Vertex *v = room(s, l); if (!v) return;
	if (s->head[l] != h) { s->head[l] = h; memcpy(v, h, 32); dcache_wback_range((uintptr_t)v, 32); v++; }
	for (int i = 0; i < 4; i++, v++) { *v = (Vertex){ i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, i & 1 ? x1 : x0, i & 2 ? y1 : y0, z, i & 1 ? u1 : u0, i & 2 ? v1 : v0, c, 0 }; line_out(v); }
	s->out[l] = (uint32_t *)v;
}

int hw_init(void) {
	/* KallistiOS starts the chip and keeps to less of its memory than HALF_USED; its interrupts are taken over */
	pvr_init_params_t p = { { PVR_BINSIZE_32, 0, PVR_BINSIZE_32, 0, PVR_BINSIZE_32 }, 0x10000, 0, 0, 1, 0, 0 };
	if (pvr_init(&p)) return -1;
	uint8_t *m = memalign(32, CHUNKS * CHUNK); if (!m) return -1;
	for (int i = 0; i < CHUNKS; i++) { chunk[i].data = m + i * CHUNK; chunk_back(chunk + i); }
	static const uint8_t L[LISTS] = { PVR_LIST_OP_POLY, PVR_LIST_TR_POLY, PVR_LIST_PT_POLY };
	for (int l = 0; l < LISTS; l++) { memset(last_words[l], 0, 64); *(uint32_t *)last_words[l] = 0x80840012 | L[l] << 24; }
	dcache_wback_range((uintptr_t)last_words, sizeof last_words); dcache_wback_range((uintptr_t)end_word, 32);
	for (int i = 0; i < 2; i++) {
		const uint32_t at = i * 0x400000; volatile uint32_t *v = V32(at + AT_TILES - 0x48);
		for (int k = 0; k < 0x48 / 4; k++) *v++ = 0;
		/* before the first tile an empty one, KallistiOS has it */
		*v++ = 0x10000000; for (int k = 0; k < 5; k++) *v++ = 0x80000000;
		for (int x = 0; x < TILES_X; x++) for (int y = 0; y < TILES_Y; y++) {
			const uint32_t b = at + AT_BINS + (y * TILES_X + x) * BIN, all = BIN * TILES_X * TILES_Y;
			const int last = x == TILES_X - 1 && y == TILES_Y - 1;
			*v++ = (last ? 1u << 31 : 0) | 1 << 29 | y << 8 | x << 2;       /* bit 29: translucent ones in the order they come */
			*v++ = b; *v++ = 0x80000000; *v++ = b + all; *v++ = 0x80000000; *v++ = b + all * 2;
		}
	}
	memset(loaded, 0, sizeof loaded); for (int i = 0; i < 1024; i++) PVR_SET(PVR_PALETTE_TABLE_BASE + i * 4, 0);
	PVR_SET(PVR_PALETTE_CFG, PVR_PAL_ARGB8888); PVR_SET(PVR_TEXTURE_MODULO, STRIDE / 32);
	static const uint16_t E[] = { ASIC_EVT_PVR_DMA, ASIC_EVT_PVR_OPAQUEDONE, ASIC_EVT_PVR_TRANSDONE, ASIC_EVT_PVR_PTDONE, ASIC_EVT_PVR_RENDERDONE_TSP };
	for (unsigned i = 0; i < sizeof E / sizeof *E; i++) { asic_evt_set_handler(E[i], on_event, NULL); asic_evt_enable(E[i], ASIC_IRQ_DEFAULT); }
	vblank_handler_add(on_vblank, NULL); vid_set_start(AT_FRAME);
	return 0;
}
