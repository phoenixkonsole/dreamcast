/* The pictures of the 3DO as textures of the PowerVR.
 *
 * A buffer that was on the screen once is either in the memory of the 3DO, or the PowerVR has it. Cels, filled and copied pages for a buffer
 * are noted as polygons; when it is shown, the PowerVR draws them over what the buffer had before, into another texture. What the PowerVR cannot do,
 * or a program that looks at its picture, brings the picture back into the memory. If that happens often, all stays there for a while. */
#include "gpu.h"
#include "dc.h"
#include "machine.h"
#include "opera_mem.h"
#include "opera_region.h"
#include <dc/pvr.h>
#include <dc/sq.h>
#include <kos.h>
#include <stdlib.h>
#include <string.h>
#define STRIDE 512
#define BUFS 8
#define PICS 7
#define NOTES 9000                                       /* vertices and headers of 32 bytes */
#define TEXS 2048
#define HASHED 2048
uint32_t gpu_why[WHY_N], gpu_what; int gpu_mode = 1; struct gpu_stats gpu_stats;
static struct pic { pvr_ptr_t mem; uint32_t last; } pic[PICS]; static struct pic *on_screen[2];
static struct buf { uint32_t base; int h, width, own, clear, even, aside; uint32_t color, even_color; struct pic *p; } buf[BUFS]; static int turn, cur = -1;
static pvr_vertex_t *note; static int notes; static const void *header;
static struct gpu_tex tex[TEXS], *table[HASHED], *newest, *oldest, *unused; static int texs;
static uint32_t scene;                                   /* how many were given to the PowerVR */
static uint32_t lock_until, lock_time = 600, back_at[4]; static int stores;
static struct { int kind, start, next, other; uint32_t what; } run;      /* pages one after the other: 1 filled, 2 from memory, 3 from another picture */
static pvr_poly_hdr_t plain_hdr[4] __attribute__((aligned(32)));
static int high(void) { return opera_region_height(); }
static uint32_t size_of(const struct buf *b) { return b->width * b->h * 2; }
static struct buf *at(uint32_t a) { for(int i = 0; i < BUFS; i++) if(buf[i].base && a - buf[i].base < size_of(buf + i)) return buf + i; return NULL; }

/* What scene n uses is free when scene n + 2 was given away: then n + 1 is being drawn. */
static void idle(void) { pvr_wait_ready(); pvr_wait_render_done(); }
static struct pic *free_pic(void) {
    struct pic *best = NULL;
    for(int i = 0; i < PICS; i++) {
        int used = pic + i == on_screen[0] || pic + i == on_screen[1] || video_holds(pic[i].mem); for(int k = 0; k < BUFS; k++) if(buf[k].base && buf[k].p == pic + i) used = 1;
        if(!used && (!best || pic[i].last < best->last)) best = pic + i;
    }
    if(best && best->last + 2 > scene) idle();
    return best;
}
static void header_of(pvr_poly_hdr_t *h, int fmt, int w, int th, void *mem, int mode) {
    static const uint8_t how[4][2] = { { PVR_BLEND_ONE, PVR_BLEND_INVSRCALPHA }, { PVR_BLEND_ZERO, PVR_BLEND_DESTCOLOR }, { PVR_BLEND_DESTCOLOR, PVR_BLEND_ONE }, { PVR_BLEND_INVDESTCOLOR, PVR_BLEND_INVSRCALPHA } };
    pvr_poly_cxt_t c;
    if(mem) pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, fmt | PVR_TXRFMT_NONTWIDDLED, w, th, mem, PVR_FILTER_NONE); else pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
    c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.depth.write = PVR_DEPTHWRITE_DISABLE;
    c.blend.src = how[mode][0]; c.blend.dst = how[mode][1]; if(mem) { c.txr.env = PVR_TXRENV_MODULATEALPHA; c.txr.uv_clamp = PVR_UVCLAMP_UV; c.txr.alpha = PVR_TXRALPHA_ENABLE; }
    pvr_poly_compile(h, &c);
}
int gpu_even = 255; uint32_t gpu_white = 0xFFFFFFFF;
static void even(void) {
    static uint16_t level[32 * 8] __attribute__((aligned(32))); pvr_ptr_t from = pvr_mem_malloc(sizeof level); pvr_poly_hdr_t h; static pvr_vertex_t q[4] __attribute__((aligned(32))); int best = 99;
    for(int i = 0; i < 32 * 8; i++) level[i] = (i & 31) * 0x0841;
    pvr_txr_load(level, from, sizeof level); pvr_wait_ready(); pvr_scene_begin_rtt(pic[0].mem, 320, 240, STRIDE); pvr_list_begin(PVR_LIST_OP_POLY); pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY); header_of(&h, PVR_TXRFMT_RGB565, 32, 8, from, OVER); pvr_prim(&h, 32);
    for(int k = 0; k < 24; k++) {
        for(int i = 0; i < 4; i++) { q[i].flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; q[i].x = i & 2 ? 32 : 0; q[i].y = k * 8 + (i & 1 ? 0 : 8); q[i].z = 1; q[i].u = i & 2 ? 1 : 0; q[i].v = i & 1 ? 0 : 1; q[i].argb = 0xFF000000 | (255 - k) * 0x10101; q[i].oargb = 0; }
        pvr_prim(q, sizeof q);
    }
    pvr_list_finish(); pvr_scene_finish(); scene++; idle();
    for(int k = 0; k < 24; k++) {
        int bad = 0; const volatile uint16_t *p = (const volatile uint16_t *)((uint32_t)pic[0].mem | 0xA0000000) + (k * 8 + 4) * STRIDE;
        for(int i = 0; i < 32; i++) { const int v = p[i]; bad += (v >> 11) != i; bad += (v >> 6 & 31) != i; }
        if(bad < best) best = bad, gpu_even = 255 - k;
    }
    gpu_white = 0xFF000000 | gpu_even * 0x10101; pvr_mem_free(from); printf("GPU levels: %d of 255, %d of 64 change\n", gpu_even, best);
}
int gpu_init(void) {
    for(int i = 0; i < PICS; i++) if(!(pic[i].mem = pvr_mem_malloc(STRIDE * 288 * 2))) return -1;
    if(!(note = memalign(32, NOTES * 32))) return -1;
    for(int i = 0; i < 4; i++) header_of(plain_hdr + i, 0, 0, 0, NULL, i);
    even();
    return 0;
}

/* ---- what is to be drawn */
static void flush(void);
static void run_end(void);
uint32_t gpu_add;
static void corner(float x, float y, float u, float v, uint32_t argb, int last) {
    pvr_vertex_t *p = note + notes++; p->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; p->x = x; p->y = y; p->z = 1; p->u = u; p->v = v; p->argb = argb; p->oargb = gpu_add;
}
static void room_for(int n) { if(notes + n + 1 > NOTES) { flush(); } }
static void use(const void *h) { if(h != header) { memcpy(note + notes++, h, 32); header = h; } }
static void rect(const void *h, int x0, int y0, int x1, int y1, float iu, float iv, int v0, uint32_t argb) {
    room_for(4); use(h);
    corner(x0, y1, x0 * iu, (y1 - v0) * iv, argb, 0); corner(x0, y0, x0 * iu, (y0 - v0) * iv, argb, 0); corner(x1, y1, x1 * iu, (y1 - v0) * iv, argb, 0); corner(x1, y0, x1 * iu, (y0 - v0) * iv, argb, 1);
}
static uint32_t argb_of(uint32_t c) { c = gpu_color(c); int r = c >> 10 & 31, g = c >> 5 & 31, b = c & 31; return 0xFF010101 | r << 19 | g << 11 | b << 3; }
void gpu_strip(struct gpu_tex *t, const struct gpu_v *v, int n, uint32_t argb) {
    room_for(n);
    if(!gpu_add) use(t->hdr);
    else if(header != (const uint8_t *)t->hdr + 1) {             /* the same with an offset colour, and by the alpha of the texture: what is not there shall stay dark */
        uint32_t *h = (uint32_t *)(note + notes++); memcpy(h, t->hdr, 32); h[0] |= 4; h[2] = (h[2] & 0x1FFFFFFF) | PVR_BLEND_SRCALPHA << 29; header = (const uint8_t *)t->hdr + 1;
    }
    t->last = t->used = scene + 1; gpu_stats.verts += n;
    for(int i = 0; i < n; i++) corner(v[i].x, v[i].y, v[i].u * t->iu + t->du, v[i].v * t->iv + t->dv, argb, i == n - 1);
}
void gpu_flat(const struct gpu_v *v, int n, uint32_t argb, int mode) { room_for(n); use(plain_hdr + mode); gpu_stats.verts += n; for(int i = 0; i < n; i++) corner(v[i].x, v[i].y, 0, 0, argb, i == n - 1); }
int gpu_height(void) { return high(); }
static void flush(void) {
    struct buf *b = buf + cur; struct pic *to; pvr_poly_hdr_t h; pvr_poly_cxt_t c; static pvr_vertex_t q[4] __attribute__((aligned(32)));
    if(cur < 0) return;
    run_end(); if(!notes && !b->clear) return;
    if(!(to = free_pic())) { notes = 0; header = NULL; return; }
    pvr_wait_ready(); pvr_scene_begin_rtt(to->mem, b->width, b->h, STRIDE);
    pvr_list_begin(PVR_LIST_OP_POLY);
    if(b->clear) pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); else pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, STRIDE, 512, b->p->mem, PVR_FILTER_NONE);
    c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.txr.env = PVR_TXRENV_MODULATE; pvr_poly_compile(&h, &c); pvr_prim(&h, 32);
    for(int i = 0; i < 4; i++) {
        q[i].flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; q[i].x = i & 2 ? b->width : 0; q[i].y = i & 1 ? 0 : b->h; q[i].z = .5f;
        q[i].u = q[i].x / STRIDE; q[i].v = q[i].y / 512; q[i].argb = b->clear ? argb_of(b->color) : gpu_white; q[i].oargb = 0;
    }
    pvr_prim(q, sizeof q); pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY); if(notes) pvr_prim(note, notes * 32); pvr_list_finish(); pvr_scene_finish();
    scene++; if(b->p) b->p->last = scene; to->last = scene; b->p = to; b->clear = 0; notes = 0; header = NULL; gpu_stats.scenes++;
}
static void turn_to(struct buf *b) { if(cur != b - buf) { flush(); cur = b - buf; } }

/* ---- from the memory of the 3DO into a texture and back */
static void upload(struct buf *b) {
    struct pic *to = free_pic(); uint32_t *d; const int w = b->width, n = b->h; if(!to) return;
    d = sq_lock((void *)(((uint32_t)to->mem & 0xFFFFFF) + PVR_TA_TEX_MEM));
    for(int y = 0; y < n; y++) {
        const uint32_t *s = (const uint32_t *)(DRAM + b->base) + (y >> 1) * w; const int sh = y & 1 ? 0 : 16;
        for(int x = 0; x < w; x += 16, s += 16, d += 8) {
            __builtin_prefetch(s + 16);
            if(gpu_low) for(int i = 0; i < 8; i++) { uint32_t v = gpu_color(s[i * 2] >> sh) | gpu_color(s[i * 2 + 1] >> sh) << 16; d[i] = (v & 0x7FE07FE0) << 1 | (v & 0x001F001F); }
            else for(int i = 0; i < 8; i++) { uint32_t v = (s[i * 2] >> sh & 0xFFFF) | (s[i * 2 + 1] >> sh & 0xFFFF) << 16; d[i] = (v & 0x7FE07FE0) << 1 | (v & 0x001F001F); }
            sq_flush(d);
        }
        d += (STRIDE - w) / 2;
    }
    sq_unlock(); to->last = 0; b->p = to; b->own = 1; b->clear = 0; machine_watch(b->base, size_of(b), 1);
}
static void lock(void) { lock_until = machine_fields + lock_time; if(lock_time < 100000) lock_time *= 4; gpu_back(); }
static void back(struct buf *b) {
    const int w = b->width, n = b->h; const uint16_t top = gpu_low ? 0x8000 : 0; if(!b->own) return;
    if(cur == b - buf) { run_end(); if(notes) flush(); }
    if(!GPU_ALONE) ;
    else if(b->clear && cur == b - buf) { uint32_t *p = (uint32_t *)(DRAM + b->base), c = ((b->color & 0xFFFF) | top) * 0x10001; for(int i = size_of(b) / 4; i; i--) *p++ = c; }
    else if(b->p) {
        idle();
        for(int y = 0; y < n; y++) {
            const volatile uint32_t *s = (const volatile uint32_t *)((uint32_t)b->p->mem | 0xA0000000) + y * STRIDE / 2; uint16_t *d = (uint16_t *)(DRAM + b->base) + (y >> 1) * w * 2 + (y & 1 ? 0 : 1);
            for(int x = 0; x < w; x += 2, d += 4) { uint32_t v = *s++; d[0] = (v & 0xFFFF) >> 1 & 0x7FE0 | v & 31 | top; v >>= 16; d[2] = v >> 1 & 0x7FE0 | v & 31 | top; }
        }
    }
    b->own = b->clear = 0; b->p = NULL; if(cur == b - buf) cur = -1, notes = 0, header = NULL;
    machine_watch(b->base, size_of(b), 0); gpu_stats.back++;
}
static void back_often(struct buf *b) {                         /* the fourth time in two seconds: the PowerVR is of no use here */
    back(b); uint32_t first = back_at[3]; memmove(back_at + 1, back_at, 12); back_at[0] = machine_fields;
    if(first && machine_fields - first < 120) { memset(back_at, 0, sizeof back_at); lock(); }
}
void gpu_back(void) { for(int i = 0; i < BUFS; i++) back(buf + i); }
#define SOFT 4
static uint32_t soft[SOFT]; static int softs;            /* such places that the program reads in a way that needs them in the memory */
void gpu_forget(void) { memset(soft, 0, sizeof soft); softs = 0; for(int i = 0; i < BUFS; i++) if(buf[i].own) machine_watch(buf[i].base, size_of(buf + i), 0); memset(buf, 0, sizeof buf); cur = -1; notes = 0; header = NULL; run.kind = 0; lock_until = 0; lock_time = 600; memset(back_at, 0, sizeof back_at); for(int i = 0; i < texs; i++) tex[i].checked = 0; }

/* a place that was not on the screen, but is as large as if it were to be: for a cel later */
static struct buf *aside(uint32_t to, int w, int h) {
    struct buf *b = NULL; const uint32_t end = to + w * (h & ~1) * 2; h &= ~1;
    if(w & 15 || w < 128 || w > 384 || h < 96 || h > 288 || to < 0x100000 || end > PORT_RAM_BLOCK || machine_fields < lock_until) return NULL;
    for(int i = 0; i < SOFT; i++) if(soft[i] == to) return NULL;
    for(int i = 0; i < BUFS; i++) { if(!buf[i].base) b = buf + i; else if(to < buf[i].base + size_of(buf + i) && end > buf[i].base) return NULL; }
    if(b) { memset(b, 0, sizeof *b); b->base = to; b->width = w; b->h = h; b->aside = 1; }
    return b;
}
struct gpu_tex *gpu_tex_picture(uint32_t a, int width, int w, int h) {
    static struct gpu_tex t; struct buf *o = at(a); int x, y; if(!o || !o->own || o->width != width) return NULL;
    x = ((a - o->base) >> 2) % width; y = ((a - o->base) >> 2) / width * 2; if((a & 3) || x + w > width || y + h > o->h) return NULL;
    if(o == buf + cur) flush();
    else if(o->clear || !o->p) return NULL;
    if(!o->p) return NULL;
    header_of((pvr_poly_hdr_t *)t.hdr, PVR_TXRFMT_RGB565, STRIDE, 512, o->p->mem, OVER); header = NULL;
    t.w = w; t.h = h; t.opaque = w * h; t.iu = 1.0f / STRIDE; t.iv = 1.0f / 512; t.du = x * t.iu; t.dv = y * t.iv; o->p->last = scene + 1; return &t;
}
/* one that was begun when the program drew only in the upper part of it */
static int grow(struct buf *b, int h) {
    h = (h + 1) & ~1; const uint32_t end = b->base + b->width * h * 2; if(h > 288 || end > PORT_RAM_BLOCK) return 0;
    for(int i = 0; i < BUFS; i++) if(buf + i != b && buf[i].base && b->base < buf[i].base + size_of(buf + i) && end > buf[i].base) return 0;
    back(b); b->h = h; return 1;
}
int gpu_rows(uint32_t base) { for(int i = 0; i < BUFS; i++) if(buf[i].base == base) return buf[i].h; return 0; }
int gpu_begin(uint32_t to, int width, int cx, int cy, int *dx, int *dy) {
    struct buf *b; uint32_t o;
    if(!gpu_mode) return 0;
    if(!(b = at(to)) && !(b = aside(to, width, cy + 1))) { gpu_why[WHY_BUFFER]++; gpu_what = to; return 0; }
    if(b->width != width) { gpu_why[WHY_WIDTH]++; gpu_what = width; return 0; }
    if(machine_fields < lock_until) { gpu_why[WHY_LOCKED]++; return 0; }
    o = ((to - b->base) >> 2) / width * 2 + cy + 1; if(b->aside && (int)o > b->h && !grow(b, o)) { gpu_why[WHY_BUFFER]++; gpu_what = to; return 0; }
    if(!b->own) { picture_settle(); upload(b); }
    if(!b->own) return 0;
    if(cur != b - buf) turn_to(b);
    b->even = 0; run_end(); o = (to - b->base) >> 2; *dx = o % width; *dy = o / width * 2; gpu_stats.cels++;
    return 1;
}
void gpu_cannot(uint32_t to) { struct buf *b = at(to); gpu_stats.other++; if(b && b->own) back_often(b); }
int gpu_reads(uint32_t a, uint32_t bytes) { for(int i = 0; i < BUFS; i++) if(buf[i].own && a < buf[i].base + size_of(buf + i) && a + bytes > buf[i].base) { gpu_why[WHY_READ]++; gpu_what = a; if(buf[i].aside) { back(buf + i); soft[softs++ % SOFT] = buf[i].base; if(cur == i) cur = -1; memset(buf + i, 0, sizeof *buf); } else back_often(buf + i); return 1; } return 0; }

/* a few pixels that the program sets by itself; whoever sets many is better off without the PowerVR */
void gpu_written(uint32_t a) {
    struct buf *b = at(a); int x, y; uint32_t o, v; if(!b || !b->own) return;
    gpu_stats.stores++;
    if(++stores > 400) { gpu_why[WHY_STORES]++; back(b); lock(); return; }
    turn_to(b); run_end(); o = (a - b->base) >> 2; x = o % b->width; y = o / b->width * 2; v = *(uint32_t *)(DRAM + (a & ~3));
    if((v >> 16 ^ v) & 0x7FFF) { rect(plain_hdr, x, y, x + 1, y + 1, 0, 0, 0, argb_of(v >> 16)); rect(plain_hdr, x, y + 1, x + 1, y + 2, 0, 0, 0, argb_of(v)); }
    else rect(plain_hdr, x, y, x + 1, y + 2, 0, 0, 0, argb_of(v));
}
void gpu_field(void) { stores = 0; }

/* ---- textures */
static unsigned place_of(const uint32_t *k) { uint32_t h = 0; for(int i = 0; i < 6; i++) h = (h << 7 | h >> 25) * 5 + k[i]; return (h ^ h >> 9 ^ h >> 18) % HASHED; }
static void unlink_(struct gpu_tex *t) { if(t->newer) t->newer->older = t->older; else newest = t->older; if(t->older) t->older->newer = t->newer; else oldest = t->newer; }
static void first(struct gpu_tex *t) { t->newer = NULL; t->older = newest; if(newest) newest->newer = t; else oldest = t; newest = t; }
struct gpu_tex *gpu_tex_find(const uint32_t *k) { for(struct gpu_tex *t = table[place_of(k)]; t; t = t->next) if(!memcmp(t->key, k, 24)) { t->last = scene + 1; if(t != newest) unlink_(t), first(t); return t; } return NULL; }
/* Memory that a scene may still be reading is given back later. */
#define LATER 64
static struct { void *mem; uint32_t last; } later[LATER]; static int laters;
static void give_back(int all) { int i, n = 0; for(i = 0; i < laters; i++) if(all || later[i].last + 2 <= scene) pvr_mem_free(later[i].mem); else later[n++] = later[i]; laters = n; }
static void free_later(void *m, uint32_t last) {
    if(last + 2 <= scene) { pvr_mem_free(m); return; }
    if(laters == LATER) { give_back(0); if(laters == LATER) { flush(); idle(); give_back(1); } }
    later[laters].mem = m; later[laters++].last = last;
}
static void drop(struct gpu_tex *t) {
    struct gpu_tex **p = table + place_of(t->key); while(*p && *p != t) p = &(*p)->next;
    if(*p) *p = t->next;
    free_later(t->mem, t->last); t->mem = NULL; unlink_(t); t->next = unused; unused = t;
}
static int make_room(void) {
    struct gpu_tex *o = oldest; if(laters) { const int n = laters; give_back(0); if(laters < n) return 0; } if(!o) return -1;
    if(o->last + 2 > scene) { flush(); idle(); give_back(1); o->last = 0; }
    drop(o); return 0;
}
int gpu_tex_wide(const struct gpu_tex *t) { return (int)(1 / t->iu + .5f); }
struct gpu_tex *gpu_tex_make(const uint32_t *k, int w, int h, int mode) {
    int tw = 16, th = 8; struct gpu_tex *t = gpu_tex_find(k); unsigned p; while(tw < w) tw <<= 1; while(th < h) th <<= 1;
    if(tw > 1024 || th > 1024) return NULL;
    gpu_stats.made++;
    const uint32_t restless = t ? t->restless : 0; if(t) { t->last = t->used; drop(t); }
    void *m; while(!(m = pvr_mem_malloc(tw * (h + 1) * 2))) if(make_room()) return NULL;
    while(!unused && texs == TEXS) if(make_room()) { pvr_mem_free(m); return NULL; }
    if(unused) t = unused, unused = t->next; else t = tex + texs++;
    memset(t, 0, sizeof *t); t->mem = m; memcpy(t->key, k, 24); t->w = w; t->h = h; t->last = scene + 1; t->restless = restless; t->iu = 1.0f / tw; t->iv = 1.0f / th;
    header_of((pvr_poly_hdr_t *)t->hdr, PVR_TXRFMT_ARGB1555, tw, th, m, mode); p = place_of(k); t->next = table[p]; table[p] = t; first(t); return t;
}
static uint32_t *sq_to;
void gpu_row_start(void) { sq_to = sq_lock((void *)PVR_TA_TEX_MEM); }
void gpu_tex_empty(struct gpu_tex *t) { pvr_mem_free(t->mem); t->mem = pvr_mem_malloc(32); t->h = 0; }
void gpu_row(struct gpu_tex *t, int y, const uint16_t *px) {
    uint32_t *d = sq_to + ((uint32_t)t->mem & 0x7FFFFF) / 4 + y * (gpu_tex_wide(t) / 2); const uint32_t *s = (const uint32_t *)px;
    for(int n = gpu_tex_wide(t) / 16; n; n--, d += 8, s += 8) { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7]; sq_flush(d); }
}
void gpu_row_done(void) { sq_unlock(); }

/* ---- pages of 2 KB: 512 words, each two pixels one above the other */
static struct gpu_tex *from_memory(uint32_t a, int w, int y0, int y1) {        /* rows of a picture that lies in the memory */
    const uint32_t k[6] = { a, 0x50414745, w, y0, y1, 0 }; struct gpu_tex *t = gpu_tex_find(k); uint32_t h = 0; static uint16_t row[512] __attribute__((aligned(32)));
    const uint32_t *s = (const uint32_t *)(DRAM + a) + (y0 >> 1) * w, *e = (const uint32_t *)(DRAM + a) + (y1 >> 1) * w;
    for(const uint32_t *p = s; p < e; p += 8) { __builtin_prefetch(p + 16); h = (h << 1 | h >> 31) + p[0] + p[1]; h = (h << 1 | h >> 31) + p[2] + p[3]; h = (h << 1 | h >> 31) + p[4] + p[5]; h = (h << 1 | h >> 31) + p[6] + p[7]; }
    if(t && t->hash == h) return t;
    if(!(t = gpu_tex_make(k, w, y1 - y0, OVER))) return NULL;
    gpu_row_start();
    for(int y = y0; y < y1; y++) { const uint32_t *p = (const uint32_t *)(DRAM + a) + (y >> 1) * w; const int sh = y & 1 ? 0 : 16; for(int x = 0; x < w; x++) row[x] = gpu_color(p[x] >> sh) | 0x8000; gpu_row(t, y - y0, row); }
    gpu_row_done(); t->hash = h; t->opaque = w * (y1 - y0); return t;
}
static void run_end(void) {
    const int kind = run.kind; struct buf *b = buf + cur; if(!kind) return;
    run.kind = 0; const int w = b->width, last = size_of(b) >> 2, from = run.start * 512; int to = run.next * 512; if(to > last) to = last;
    if(kind == 1 && !from && to == last) { notes = 0; header = NULL; b->clear = 1; b->color = run.what; return; }
    /* the first row in part, whole ones, the last one in part */
    const void *h = plain_hdr; static pvr_poly_hdr_t other __attribute__((aligned(32))); float iu = 0, iv = 0; int v0 = 0; uint32_t argb = gpu_white; struct gpu_tex *t;
    if(kind == 1) argb = argb_of(run.what);
    else if(kind == 2) { v0 = from / w * 2; if(!(t = from_memory(run.what, w, v0, (to + w - 1) / w * 2))) return; h = t->hdr; iu = t->iu; iv = t->iv; t->last = scene + 1; }
    else { struct buf *o = buf + run.other; if(!o->p) return; header_of(&other, PVR_TXRFMT_RGB565, STRIDE, 512, o->p->mem, OVER); header = NULL; h = &other; iu = 1.0f / STRIDE; iv = 1.0f / 512; o->p->last = scene + 1; }
    int r0 = from / w, r1 = to / w; const int x0 = from % w, x1 = to % w;
    if(r0 == r1) { rect(h, x0, r0 * 2, x1, r0 * 2 + 2, iu, iv, v0, argb); return; }
    if(x0) { rect(h, x0, r0 * 2, w, r0 * 2 + 2, iu, iv, v0, argb); r0++; }
    if(r1 > r0) rect(h, 0, r0 * 2, w, r1 * 2, iu, iv, v0, argb);
    if(x1) rect(h, 0, r1 * 2, x1, r1 * 2 + 2, iu, iv, v0, argb);
}
int gpu_page(uint32_t to, int from, uint32_t mask, uint32_t color) {
    struct buf *b = at(to += 0x200000), *o = from >= 0 ? at(from += 0x200000) : NULL; int kind, n; uint32_t what;
    if(o && !o->own) o = NULL;
    if(o && mask == 0xFFFFFFFF && o != b) {                      /* a picture that goes to another place: that is a picture too from now on */
        const uint32_t base = to - (from - o->base), end = base + size_of(o); int i;
        if(!b && base >= 0x200000 && end <= PORT_RAM_BLOCK) {
            for(i = 0; i < BUFS; i++) if(buf[i].base && base < buf[i].base + size_of(buf + i) && end > buf[i].base) break;
            if(i == BUFS) for(i = 0; i < BUFS; i++) if(!buf[i].base) { b = buf + i; memset(b, 0, sizeof *b); b->base = base; b->width = o->width; b->h = o->h; break; }
        }
        if(b && b->base == base && b->width == o->width && !b->own && machine_fields >= lock_until) { picture_settle(); upload(b); }
    }
    if(to == (uint32_t)from && b && b->own) return 1;            /* a page onto itself */
    if(!b || !b->own) { if(o) { gpu_why[WHY_COPY]++; gpu_what = to; back_often(o); } return 0; }
    if(o == b && mask == 0xFFFFFFFF && b->even == (from - b->base) / 2048 + 1) { from = -1; color = b->even_color; o = NULL; }       /* one page was filled and is copied all over the others */
    if(mask != 0xFFFFFFFF || (b->base & 2047) || o == b || (color >> 16 ^ color) & 0x7FFF && from < 0) { gpu_why[WHY_MASK]++; gpu_what = mask != 0xFFFFFFFF ? mask : o == b ? from : from < 0 ? color : b->base; back_often(b); if(o && o != b) back_often(o); return 0; }
    kind = from < 0 ? 1 : o ? 3 : 2; n = (to - b->base) >> 11; what = kind == 1 ? color & 0xFFFF : from - n * 2048;
    if(kind == 3 && what != o->base) { back_often(o); kind = 2; }
    if(kind == 1) { if(b->even != 1 || n == 0) b->even = n + 1, b->even_color = what; } else if(b->even == n + 1) b->even = 0;
    if(cur != b - buf) turn_to(b);
    if(run.kind && (run.kind != kind || run.what != what || run.next != n)) run_end();
    if(!run.kind) { run.kind = kind; run.what = what; run.start = n; run.other = kind == 3 ? o - buf : 0; if(kind == 3) run.what = what; }
    run.next = n + 1; return 1;
}

int gpu_low; uint8_t gpu_lows[3][9]; uint32_t gpu_low_turn, gpu_low_used; static uint32_t low_turn[27];        /* when each of the 27 entries was changed last */
void gpu_low_set(const uint8_t *r, const uint8_t *g, const uint8_t *b) {
    uint8_t n[3][9]; int i; if(!r) { if(gpu_low) gpu_back(), gpu_low = 0; return; }
    for(i = 0; i < 9; i++) n[0][i] = r[i] >> 3, n[1][i] = g[i] >> 3, n[2][i] = b[i] >> 3;
    if(gpu_low && !memcmp(n, gpu_lows, sizeof n)) return;
    /* Water and the like: the entries go round all the time. What was drawn keeps its colours until it is drawn again. */
    if(!gpu_low) gpu_back(); gpu_low_turn++;
    for(i = 0; i < 27; i++) if(!gpu_low || n[0][i] != gpu_lows[0][i]) low_turn[i] = gpu_low_turn;
    memcpy(gpu_lows, n, sizeof n); gpu_low = 1;
}
int gpu_low_stale(uint32_t used, uint32_t turn) {
    if(!gpu_low || turn == gpu_low_turn) return 0;
    for(; used; used &= used - 1) if((int32_t)(low_turn[__builtin_ctz(used)] - turn) > 0) return 1;
    return 0;
}

/* ---- the screen */
int gpu_shows(uint32_t base, int width, int h, int top, uint32_t *from, int *row) {
    struct buf *b = at(base); *from = base; *row = 0; if(!gpu_mode || base < 0x200000) return 0;
    if(b && top && b->width == width && !((base - b->base) % (width * 4))) {      /* a screen that begins here and has no room: two pictures of 240 lines where PAL could have 288 */
        const int r = (base - b->base) / (width * 4) * 2; if(r >= 200 && r + h > b->h) { back(b); b->h = r; b = NULL; }
    }
    if(b && b->width == width && !((base - b->base) % (width * 4))) { *from = b->base; *row = (base - b->base) / (width * 4) * 2; return b->own; }
    b = NULL;
    for(int i = 0; i < BUFS; i++) if(buf[i].base == base) b = buf + i;
    if(!b || b->width != width || b->h != h) {
        b = NULL;
        for(int i = 0; i < BUFS; i++) if(buf[i].base && base < buf[i].base + size_of(buf + i) && base + width * h * 2 > buf[i].base) { back(buf + i); buf[i].base = 0; }      /* the program has other buffers now */
        if(base + width * h * 2 > PORT_RAM_BLOCK || width > 384) return 0;
        for(int i = 0; i < BUFS && !b; i++) if(!buf[i].base) b = buf + i;
        if(!b) { b = buf + turn++ % BUFS; back(b); }
        memset(b, 0, sizeof *b); b->base = base; b->width = width; b->h = h; return 0;
    }
    return b->own;
}
void gpu_lost(void) { gpu_why[WHY_COLORS]++; gpu_back(); if(lock_until < machine_fields + 40) lock_until = machine_fields + 40; }        /* a picture that fades: that is over soon */
#ifdef GPUCHECK
static uint16_t *g_is, *g_should;
static int apart(int a, int b) { int r = abs((a >> 10 & 31) - (b >> 10 & 31)), g = abs((a >> 5 & 31) - (b >> 5 & 31)), c = abs((a & 31) - (b & 31)); return r > g ? r > c ? r : c : g > c ? g : c; }
static void compare(struct buf *b) {
    static struct pic *last; static int count; const int w = b->width, h = b->h; int x, y, bad = 0, far = 0; static const char hex[] = "0123456789abcdef"; if(b->p == last) return;
    last = b->p; idle(); if(!g_is) g_is = malloc(384 * 288 * 2), g_should = malloc(384 * 288 * 2);
    for(y = 0; y < h; y++) for(x = 0; x < w; x++) { uint32_t v = ((volatile uint16_t *)((uint32_t)b->p->mem | 0xA0000000))[y * STRIDE + x]; g_is[y * w + x] = (v >> 1 & 0x7FE0) | (v & 31); v = ((uint32_t *)(DRAM + b->base))[(y >> 1) * w + x]; g_should[y * w + x] = gpu_color(y & 1 ? v : v >> 16) & 0x7FFF; }
    for(y = 0; y < h; y++) for(x = 0; x < w; x++) if(apart(g_is[y * w + x], g_should[y * w + x]) > 2) {
        int i, k, ok = 0; bad++;
        for(i = y ? -1 : 0; i < 2 && y + i < h; i++) for(k = x ? -1 : 0; k < 2 && x + k < w; k++) ok |= apart(g_is[y * w + x], g_should[(y + i) * w + x + k]) < 4 || apart(g_is[(y + i) * w + x + k], g_should[y * w + x]) < 4;
        far += !ok;
    }
    printf("GPU check %d: %d of 1000 differ, %d far\n", ++count, bad * 1000 / (w * h), far * 1000 / (w * h));
    if(count == GPUCHECK) for(y = 0; y < h * 2; y++) { static char s[384 * 4 + 1]; const uint16_t *p = (y < h ? g_is : g_should) + y % h * w; for(x = 0; x < w; x++) for(int k = 0; k < 4; k++) s[x * 4 + k] = hex[p[x] >> (12 - k * 4) & 15]; s[w * 4] = 0; printf("GPUPIX %d %s\n", y, s); }
}
#else
static void compare(struct buf *b) { (void)b; }
#endif
void *gpu_picture(uint32_t base) { struct buf *b = at(base); if(!b || !b->own) return NULL; if(cur == b - buf) flush(); if(!GPU_ALONE && b->p) compare(b); return b->p ? b->p->mem : NULL; }
void gpu_shown(void *m, int first) { if(first) on_screen[0] = on_screen[1] = NULL; for(int i = 0; i < PICS; i++) if(pic[i].mem == m) { on_screen[!first] = pic + i; pic[i].last = scene + 1; } }
void gpu_scene(void) { scene++; }
