/* The GPU of the PlayStation on the PowerVR: what its parts know of each other. PROVENANCE.md describes the design.
 *   gpu_hw.c    scenes, their way to the PowerVR in the background, palettes, video memory
 *   gpu_tex.c   textures
 *   gpu_draw.c  the lists of the program
 *   video.c     the areas a program draws into, and what the screen shows
 * Part of the PlayStation emulator. SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <stdint.h>
#include <dc/pvr.h>
#include <frontend/plugin_lib.h>
#ifndef NO_GPULIB                                /* PCSX declares the same functions as pointers */
#undef BIT                                      /* gpulib has its own */
#include <plugins/gpulib/gpu.h>
#endif

extern struct rearmed_cbs dc_rearmed_cbs;
extern float screen_fw, screen_fh; extern unsigned screen_bpp, frames_drawn, screen_waited;
int gpu_start(void);

/* ---- gpu_hw.c */
enum { OP, TR, PT, LISTS };                      /* opaque, translucent in the order given, punch through */
#define CHUNK 8192
#define SCENE_CHUNKS 100                         /* of one scene at most, they fit into the memory of the tile accelerator */
#define BANKS 64                                 /* palettes of 16 colours that the PowerVR holds */
#define STRIDE 640                               /* pixels a line of everything that the PowerVR draws into */
struct chunk { struct chunk *next; uint32_t bytes; uint8_t *data; };
typedef struct { uint32_t flags; float x, y, z, u, v; uint32_t argb, oargb; } Vertex;
struct scene {
	struct chunk *first[LISTS], *last[LISTS];
	uint32_t *out[LISTS], *end[LISTS];           /* where the next 32 bytes go, and where the room for one more polygon ends */
	const void *head[LISTS];                     /* the state that polygons of this list have at the moment */
	float z;                                     /* of the next polygon: the later it comes, the nearer it is */
	uint32_t number, chunks, target, back;       /* target: address in video memory, 0: the screen; back: colour behind everything */
	int tw, th, state, mask;                     /* mask: the target keeps one bit for "nothing was drawn here" */
	uint64_t banks; uint32_t palkey[BANKS], palver[BANKS];
	uint32_t pal[BANKS][16];                     /* palettes that it needs, loaded when it is drawn */
};
struct scene *scene_new(void);
void scene_drop(struct scene *s);
void scene_go(struct scene *s);                 /* is drawn in the background, belongs to the PowerVR from now on */
int  scene_more(struct scene *s, int list);     /* a new chunk; not 0: there is no more memory for this scene */
void scene_move(struct scene *s, float kx, float ky, float dx, float dy);      /* all its polygons: x * kx + dx, y * ky + dy */
uint32_t scenes_alive(void);                    /* the lowest number of a scene that is not done */
uint32_t scene_last(void);                      /* the number of the newest one */
int  scene_done(uint32_t number);
const uint16_t *screen_with(uint32_t scene);    /* the picture on the screen or before, if it still is that of this scene */
int  hw_init(void);
void hw_wait(void);                             /* until the PowerVR has done something more */
int  hw_behind(void);                           /* so much is on its way that the next scene would have to wait */
int  hw_waited(void);                           /* waits if something is on its way, 0: nothing is */
void hw_idle(void);                             /* until it has done everything */
uint32_t vram_get(uint32_t bytes);              /* address in video memory, 0: full */
void vram_put(uint32_t at, uint32_t bytes);
#define VRAM_WINDOW 0xE0800000                   /* map.c */
extern int vram_window;
void vram_load(uint32_t at, const void *from, uint32_t bytes);                 /* multiples of 32, both ends */
int  vram_room(void);                           /* can something more be freed later? */
void vram_later(uint32_t at, uint32_t bytes, uint32_t scene);                  /* free as soon as this scene is done */
static inline Vertex *room(struct scene *s, int list) { return s->out[list] < s->end[list] || !scene_more(s, list) ? (Vertex *)s->out[list] : NULL; }
/* begins a cache line that is written whole, so that it is not read before */
static inline void line_new(void *p, uint32_t first) { register uint32_t r __asm__("r0") = first; __asm__ volatile("movca.l %1,@%0" : : "r"(p), "z"(r) : "memory"); }
static inline void line_out(void *p) { __asm__ volatile("ocbwb @%0" : : "r"(p) : "memory"); }
void quad(struct scene *s, int list, const pvr_poly_hdr_t *h, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, uint32_t c);
void header(pvr_poly_hdr_t *h, int list, int src, int dst, uint32_t format, int w, int hh, uint32_t at);
#define PVR_BLEND_INVSRCCOLOR PVR_BLEND_INVDESTCOLOR                            /* for the background the "other" colour is the source */
#define TEX(at) ((pvr_ptr_t)(PVR_RAM_INT_BASE + (at)))

/* what goes wrong or costs time, printed with STATS each second by main.c */
#define GPU_COUNTS(x) x(no_room) x(no_texture) x(no_state) x(no_palette) x(no_copy) x(cells) x(copies) x(fetches) x(own) x(scenes) x(vertices) x(quick) x(looks) x(splits) x(waits)
#define GPU_COUNT(n) unsigned n;
extern struct gpu_count { GPU_COUNTS(GPU_COUNT) } gpu_count;
#ifdef STATS
#define COUNT(n, k) (gpu_count.n += (k))
#else
#define COUNT(n, k) ((void)0)
#endif

/* ---- gpu_tex.c */
enum { ALL, NOSTP, STP, MASK, MIX0, MIX1, MIX3, MARK };                       /* how colours 0000 and those with bit 15 look, see palette() */
struct tex {
	struct tex *next, *same; uint32_t key, clut, seen;
	uint16_t x, y, w, h; uint8_t mode, n, now, full, form, piece, cu, cv;
	uint64_t ok, all, touched; uint32_t scene, used[8], changes;                 /* used: which colours are in it, changes: how often that has changed */
	struct copy { uint32_t at, last, *scene, ver[]; } *copy[3];          /* ver and scene for each cell */
};
extern uint32_t vram_version[16][64], page_version[32];                       /* of 32 lines of 16 words; of a page */
void tex_init(void);
void tex_reset(void);
void vram_changed(int x, int y, int w, int h);
struct tex *tex_find(int page, int mode, int window, int clut, int form);      /* mode + 4: with its colours instead of a palette */
void tex_fetch(struct tex *t, uint64_t cells);
int  tex_need(struct tex *t, struct scene *s, uint64_t cells);                 /* not 0: it is somewhere else now */
struct clut { uint32_t key, ver; uint32_t zero[8], stp[8]; };
const struct clut *clut_info(int clut, int mode);
int  palette(struct scene *s, int clut, int mode, int form);                   /* the bank, -1: all are in use */
int  palette_free(const struct scene *s, int clut, int mode);                 /* is it there, or is there a place for it? */
uint32_t upload(const uint16_t *src, int w, int h);                            /* lines of 1024 words as RGB565 texture of a width 2^n */

/* ---- video.c */
extern int lists;                               /* something was drawn since the last vertical blank */
struct area {
	int x, y, w, h; float kx, ky, ox, oy;        /* place in VRAM; VRAM to picture */
	struct scene *s; float sum; uint32_t surf, other, age, drawn_in;                  /* surf: the picture as a texture, if it is needed again */
	uint8_t is_screen, covered, keep, valid, lost, from_vram, polys, stp, fetched, twin, few, unseen; int surf_h, loads, waits; short load[16][4];
	float dx0, dy0, dx1, dy1;                    /* twin: the scene reads from the surface of the same area, and has drawn here since */
};
extern struct area *cur;                        /* what is drawn into, NULL: nothing */
struct scene *draw_begin(void);                 /* the scene for the drawing area of now, or NULL */
#define FEW 12
void draw_mark(float x0, float y0, float x1, float y1);
struct scene *draw_split(void);                 /* the same, but a new one, after what was drawn so far */
extern int clipping; extern float clip_x0, clip_y0, clip_x1, clip_y1;          /* in VRAM */
void area_set(const uint32_t *ex);              /* E3 to E5 have changed */
void area_fill(int x, int y, int w, int h, uint32_t rgb);
void vram_fetch(int x, int y, int w, int h);    /* what the PowerVR has drawn there goes to gpu.vram */
struct area *area_texture(int x, int y, int w, int h);                       /* this piece of VRAM is in the surface of this area */
#define SURF_FORMAT(a) ((a)->is_screen ? PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE : PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE)
extern int drawn_any;
int  fetch_due(int x, int y, int w, int h);
int  area_spare(void);                          /* frees video memory */
int  drawn_at(int x, int y, int w, int h);      /* is there something that gpu.vram lacks? */
void draw_elsewhere(void);                      /* gpu_draw.c: another drawing area */
void draw_forget(void);                         /* gpu_draw.c: states that were worked out are no longer right */
