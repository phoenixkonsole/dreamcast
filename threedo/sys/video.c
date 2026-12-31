/* The picture: each line of the 3DO goes straight from its memory into a texture of the PowerVR, two pixels at a time. */
#include "dc.h"
#include "machine.h"
#include "opera_mem.h"
#include "opera_vdlp.h"
#include "opera_region.h"
#include <dc/biosfont.h>
#include <dc/pvr.h>
#include <dc/sq.h>
#include <kos.h>
#include <string.h>
#define STRIDE 512
int video_smooth = 1, video_skip, video_dim; struct video_stats video_stats;
static pvr_ptr_t tex[3], font; static int at, shown = -1, wide = 320, high = 240, quiet;
static uint16_t lut[3][32]; static uint16_t bg; static int plain; static uint32_t known = ~0u;
static int keep, seen, lines;
static struct over { int x, y, w, h; uint32_t argb; int glyph; } over[1500]; static int overs;

static void colors(const struct opera_vdlp_line_s *l) {
    known = l->changes; plain = 1;
    for(int i = 0; i < 32; i++) {
        int r = l->clut[0][i], g = l->clut[1][i], b = l->clut[2][i];
        if(r >> 3 != i || g >> 3 != i || b >> 3 != i) plain = 0;
        lut[0][i] = r >> 3 << 11; lut[1][i] = g >> 2 << 5; lut[2][i] = b >> 3;
    }
    bg = (l->background >> 19 & 31) << 11 | (l->background >> 10 & 63) << 5 | (l->background >> 3 & 31);
    if(bg) plain = 0;
}
static inline uint32_t one(uint32_t p, int bypass) {
    if(!p) return bg;
    if(bypass && p & 0x8000) return (p & 0x7FE0) << 1 | (p & 31);
    return lut[0][p >> 10 & 31] | lut[1][p >> 5 & 31] | lut[2][p & 31];
}
static void line(const struct opera_vdlp_line_s *l) {
    if(keep || (unsigned)l->y >= (unsigned)high) return;
    if(l->src && !l->low && (!video_skip || !seen) && !picture_shown((const uint8_t *)l->src - DRAM, !seen++, l->width)) { keep = 1; return; }      /* it was left out: the last one stays */
    if(video_skip) return;
    if(l->src && l->width != lines) { lines = l->width; wide = lines == 384 && opera_region_get() != OPERA_REGION_NTSC ? 384 : 320; }       /* the program decides */
    int w = l->width < wide ? l->width : wide;
    uint32_t *d = sq_lock((void *)(((uint32_t)tex[at] & 0xFFFFFF) + PVR_TA_TEX_MEM + l->y * STRIDE * 2)); const uint32_t *s = l->src;
    if(l->changes != known) colors(l);
    if(!s) for(int n = wide / 16; n; n--, d += 8) { for(int i = 0; i < 8; i++) d[i] = 0; sq_flush(d); }
    else if(plain) {
        const uint32_t m = 0x7FE07FE0, k = 0x001F001F;
        if(l->low) for(int n = w / 16; n; n--, d += 8, s += 16) {
            __builtin_prefetch(s + 16); __builtin_prefetch(s + 24);
            #define TWO(i) { uint32_t v = (s[i * 2] & 0xFFFF) | s[i * 2 + 1] << 16; d[i] = (v & m) << 1 | (v & k); }
            TWO(0) TWO(1) TWO(2) TWO(3) TWO(4) TWO(5) TWO(6) TWO(7) sq_flush(d);
            #undef TWO
        } else for(int n = w / 16; n; n--, d += 8, s += 16) {
            __builtin_prefetch(s + 16); __builtin_prefetch(s + 24);
            #define TWO(i) { uint32_t v = s[i * 2] >> 16 | (s[i * 2 + 1] & 0xFFFF0000); d[i] = (v & m) << 1 | (v & k); }
            TWO(0) TWO(1) TWO(2) TWO(3) TWO(4) TWO(5) TWO(6) TWO(7) sq_flush(d);
        }
    } else {
        int by = l->bypass, sh = l->low ? 0 : 16; if(l->y == 100) video_stats.lookup++;
        for(int n = w / 16; n; n--, d += 8, s += 16) {
            __builtin_prefetch(s + 16);
            for(int i = 0; i < 8; i++) d[i] = one(s[i * 2] >> sh & 0xFFFF, by) | one(s[i * 2 + 1] >> sh & 0xFFFF, by) << 16;
            sq_flush(d);
        }
    }
    sq_unlock();
}
int video_init(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, 0 }, 256 * 1024, 0, 0, 1, 2, 0 };
    if(pvr_init(&p)) return -1;
    for(int i = 0; i < 3; i++) if(!(tex[i] = pvr_mem_malloc(STRIDE * 288 * 2))) return -1;
    if(!(font = pvr_mem_malloc(256 * 256 * 2))) return -1;
    static uint16_t glyphs[256 * 256] __attribute__((aligned(32))); static uint16_t c[12 * 24];
    for(int n = 1; n < 191; n++) {
        memset(c, 0, sizeof c); bfont_draw_ex(c, 12, 0xFFFF, 0, 16, false, n < 95 ? n + 32 : n + 65, false, false);
        for(int y = 0; y < 24; y++) for(int x = 0; x < 12; x++) glyphs[(n / 20 * 24 + y) * 256 + n % 20 * 12 + x] = c[y * 12 + x] ? 0xFFFF : 0;
    }
    pvr_txr_load(glyphs, font, sizeof glyphs);
    pvr_set_bg_color(0, 0, 0);
    opera_vdlp_line_hook = line;
    return 0;
}
void video_field(void) {
    high = opera_region_height();
    keep = seen = 0; if(!video_skip) at = (shown + 1) % 3;
}
int video_width(const char *s) { return strlen(s) * 12; }
void video_text(int x, int y, uint32_t argb, const char *t) {
    for(; *t; t++, x += 12) {
        int c = (uint8_t)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0;
        if(n && overs < 1500) over[overs++] = (struct over){ x, y, 12, 24, argb, n };
    }
}
void video_box(int x, int y, int w, int h, uint32_t argb) { if(overs < 1500) over[overs++] = (struct over){ x, y, w, h, argb, 0 }; }
static void quad(float x, float y, float w, float h, float z, float u0, float v0, float u1, float v1, uint32_t argb) {
    pvr_vertex_t v = { PVR_CMD_VERTEX, x, y + h, z, u0, v1, argb, 0 };
    pvr_prim(&v, sizeof v); v.y = y; v.v = v0; pvr_prim(&v, sizeof v);
    v.x = x + w; v.y = y + h; v.u = u1; v.v = v1; pvr_prim(&v, sizeof v); v.flags = PVR_CMD_VERTEX_EOL; v.y = y; v.v = v0; pvr_prim(&v, sizeof v);
}
void video_show(void) {
    pvr_poly_cxt_t c; pvr_poly_hdr_t h; int mode = -1;
    if(!video_skip && !quiet && !keep) shown = at;
    pvr_wait_ready(); pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    if(shown >= 0) {
        pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, STRIDE, 512, tex[shown], video_smooth ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE);
        c.gen.culling = PVR_CULLING_NONE; c.txr.env = PVR_TXRENV_MODULATE; pvr_poly_compile(&h, &c); pvr_prim(&h, sizeof h);
        float e = video_smooth ? .5f : 0;           /* the filter must not reach past the edges */
        quad(0, 0, 640, 480, 1, e / STRIDE, e / 512, (wide - e) / STRIDE, (high - e) / 512, video_dim ? 0xFF404048 : 0xFFFFFFFF);
    }
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY);
    for(int i = 0; i < overs; i++) {
        struct over *o = over + i; int m = !!o->glyph;
        if(m != mode) {
            if(m) pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED, 256, 256, font, PVR_FILTER_NONE);
            else pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
            c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&h, &c); pvr_prim(&h, sizeof h); mode = m;
        }
        float u = o->glyph % 20 * 12 / 256.0f, v = o->glyph / 20 * 24 / 256.0f;
        quad(o->x, o->y, o->w, o->h, 2 + i * .01f, u, v, u + 12 / 256.0f, v + 24 / 256.0f, o->argb);
    }
    pvr_list_finish();
    pvr_scene_finish(); overs = 0; video_stats.shown++;
}
