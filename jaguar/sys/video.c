/* The picture on the PowerVR: one texture, and letters and boxes over it. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/biosfont.h>
#include <dc/sq.h>
#include <stdlib.h>
#include "dc.h"
int video_smooth = 1, video_dim, video_square; u32 video_us_load, video_us_wait;
static pvr_ptr_t tex[2], font; static int now_tex, tex_w[2], tex_h[2];
static pvr_poly_hdr_t head[2][2], letters, plain;
static struct { float x, y, w, h; u32 argb; int glyph; } over[1400]; static int overs;

static void header(pvr_poly_hdr_t *h, int list, pvr_ptr_t t, int format, int w, int height, int smooth) {
	pvr_poly_cxt_t c;
	if (t) pvr_poly_cxt_txr(&c, list, format, w, height, t, smooth ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE); else pvr_poly_cxt_col(&c, list);
	c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS;
	pvr_poly_compile(h, &c);
}
int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_8, 0, PVR_BINSIZE_16, 0, 0 }, 256 * 1024, 0, 0, 0, 2, 0 };
	if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0);
	for (int i = 0; i < 2; i++) {
		if (!(tex[i] = pvr_mem_malloc(1024 * 256 * 2))) return -1;
		for (int s = 0; s < 2; s++) header(&head[i][s], PVR_LIST_OP_POLY, tex[i], PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 1024, 256, s);
	}
	/* the letters of the console, 12 x 24, in 256 x 256 */
	u16 *px = calloc(256 * 256, 2), one[24 * 16]; if (!px || !(font = pvr_mem_malloc(256 * 256 * 2))) return -1;
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65; memset(one, 0, sizeof one);        /* Latin 1: 33 to 126, 160 to 255 */
		bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) if (one[y * 12 + x]) px[(n / 20 * 24 + y) * 256 + n % 20 * 12 + x] = 0xFFFF;
	}
	pvr_txr_load(px, font, 256 * 256 * 2); free(px);
	header(&letters, PVR_LIST_TR_POLY, font, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED, 256, 256, 0);
	header(&plain, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0);
	return 0;
}
int video_text_width(const char *t) { return strlen(t) * 12; }
void video_text(float x, float y, u32 colour, const char *t) {
	for (; *t; t++, x += 12) { int c = (u8)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0; if (n && overs < 1400) { over[overs].x = x; over[overs].y = y; over[overs].argb = colour; over[overs++].glyph = n; } }
}
void video_box(float x, float y, float w, float h, u32 colour) { if (overs < 1400) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = colour; over[overs++].glyph = 0; } }
static void rect(float x, float y, float w, float h, float u, float v, float uw, float vh, u32 c) {
	pvr_vertex_t p[4] __attribute__((aligned(32)));
	for (int i = 0; i < 4; i++) p[i] = (pvr_vertex_t){ .flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, .x = x + (i & 1) * w, .y = y + (i >> 1) * h, .z = 1, .u = u + (i & 1) * uw, .v = v + (i >> 1) * vh, .argb = c };
	pvr_prim(p, sizeof p);
}
static void scene(int picture) {
	u64 t = timer_us_gettime64(); pvr_wait_ready(); video_us_wait += timer_us_gettime64() - t;
	pvr_scene_begin();
	pvr_list_begin(PVR_LIST_OP_POLY);
	if (picture && tex_w[now_tex]) {
		int w = tex_w[now_tex], h = tex_h[now_tex];
		pvr_prim(&head[now_tex][video_smooth && w > 1], sizeof(pvr_poly_hdr_t));
		float x = video_square ? 40 : 0;     /* square: the whole picture also on a television that cuts the edges off */
		rect(x, x * .75f, 640 - 2 * x, 480 - 1.5f * x, 0, 0, w / 1024.f, h / 256.f, 0xFFFFFFFF);
	}
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY);
	int is = -1;
	if (video_dim || !picture) { pvr_prim(&plain, sizeof plain); is = 0; rect(0, 0, 640, 480, 0, 0, 0, 0, picture ? 0x90000000 : 0xFF141018); }
	for (int i = 0; i < overs; i++) {
		int c = over[i].glyph;
		if (is != !!c) { is = !!c; pvr_prim(c ? &letters : &plain, sizeof plain); }
		if (c) rect(over[i].x, over[i].y, 12, 24, c % 20 * 12 / 256.f, c / 20 * 24 / 256.f, 12 / 256.f, 24 / 256.f, over[i].argb);
		else rect(over[i].x, over[i].y, over[i].w, over[i].h, 0, 0, 0, 0, over[i].argb);
	}
	overs = 0;
	pvr_list_finish(); pvr_scene_finish();
}
void video_frame(void) {
	u64 t = timer_us_gettime64();
	int k = now_tex ^= 1, w = screen_w, n = (w * 2 + 2 + 31) & ~31;
	for (int y = 0; y < screen_h; y++) { u16 *row = screen + y * SCREEN_W; if (w < SCREEN_W) row[w] = row[w - 1]; sq_cpy((void *)(((u32)tex[k] & 0xFFFFFF) + PVR_TA_TEX_MEM + y * 2048), row, n); }
	if (screen_h < 256) sq_cpy((void *)(((u32)tex[k] & 0xFFFFFF) + PVR_TA_TEX_MEM + screen_h * 2048), screen + (screen_h - 1) * SCREEN_W, n);
	tex_w[k] = w; tex_h[k] = screen_h; video_us_load += timer_us_gettime64() - t;
	scene(1);
}
void video_plain(void) { scene(0); }
