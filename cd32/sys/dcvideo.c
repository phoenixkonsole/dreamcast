/* The picture: Lisa's lines go one by one into a texture of the PowerVR, which stretches them to the screen.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "dc.h"
#include <dc/sq.h>
#include <dc/biosfont.h>
#include <malloc.h>
#include <string.h>
#define BUFS 2                                  /* one is shown while the other one is made */
int video_zoom = 1, video_sharp; struct video_stats video_stats;
static pvr_ptr_t tex[BUFS], letters; static int into, shown = -1;
static uint8_t wide[BUFS][FB_H]; static struct { int x0, x1, y0, y1, lines; } used[BUFS];
static struct { float x, y, w, h; uint32_t argb; int glyph; } over[1500]; static int overs;
static struct { uint32_t a, b; } known[BUFS][FB_H];      /* what the lines of each texture are made of */
int video_known(int y, uint32_t a, uint32_t b)
{
	if (known[into][y].a == a && known[into][y].b == b && b) return 1;
	known[into][y].a = a; known[into][y].b = b; return 0;
}
void video_line(int y, int r, const uint16_t *pixels)
{
	sq_fast_cpy(sq_lock((uint8_t *)tex[into] + y * FB_W * 2), pixels, r * 23); sq_unlock();
	wide[into][y] = (uint8_t)r; video_stats.lines++;
}
void video_frame(void)
{
	used[into].x0 = fb_x0; used[into].x1 = fb_x1; used[into].y0 = fb_y0; used[into].y1 = fb_y1; used[into].lines = ntsc ? 240 : FB_H;
	if (!fb_skip) { shown = into; into = (into + 1) % BUFS; }
}
int video_text_width(const char *t) { return strlen(t) * 12; }
void video_text(float x, float y, uint32_t c, const char *t) { for (; *t; t++, x += 12) if ((uint8_t)*t > 32 && overs < 1500) { over[overs].x = x; over[overs].y = y; over[overs].w = 12; over[overs].h = 24; over[overs].argb = c; over[overs++].glyph = (uint8_t)*t; } }
void video_box(float x, float y, float w, float h, uint32_t c) { if (overs < 1500) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = c; over[overs++].glyph = 0; } }
#define PLACE(c) ((c) - ((c) < 128 ? 33 : 67))            /* in the table of letters: 188 of them, ten lines of 21 have room */
int video_init(void)
{
	pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, 0 }, 128 * 1024, 0, 0, 0, 3 };
	uint16_t *px;
	if (pvr_init(&p) < 0) return -1;
	for (int i = 0; i < BUFS; i++) { tex[i] = pvr_mem_malloc(1024 * FB_H * 2); if (!tex[i]) return -1; sq_set16(tex[i], 0, 1024 * FB_H * 2); memset(wide[i], 1, FB_H); }
	letters = pvr_mem_malloc(256 * 256 * 2); px = memalign(32, 256 * 256 * 2); if (!px || !letters) return -1;
	memset(px, 0, 256 * 256 * 2); bfont_set_encoding(BFONT_CODE_ISO8859_1);
	for (int c = 33; c < 256; c++) { if (c > 126 && c < 161) continue; bfont_draw_ex(px + PLACE(c) / 21 * 24 * 256 + PLACE(c) % 21 * 12, 256, 0xFFFF, 0, 16, false, c, false, false); }
	pvr_txr_load_ex(px, letters, 256, 256, PVR_TXRLOAD_16BPP); free(px);
	return 0;
}
static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t c, float z)
{
	pvr_vertex_t v; v.flags = PVR_CMD_VERTEX; v.z = z; v.argb = c; v.oargb = 0;
	v.x = x0; v.y = y1; v.u = u0; v.v = v1; pvr_prim(&v, sizeof v); v.y = y0; v.v = v0; pvr_prim(&v, sizeof v);
	v.x = x1; v.y = y1; v.u = u1; v.v = v1; pvr_prim(&v, sizeof v); v.flags = PVR_CMD_VERTEX_EOL; v.y = y0; v.v = v0; pvr_prim(&v, sizeof v);
}
static void picture(int b, uint32_t light)
{
	static float left = 24, top = 26, w = 320, h = 256; static int calm, l0, t0;
	pvr_poly_cxt_t c; pvr_poly_hdr_t hdr; float sx, sy; int all = used[b].lines ? used[b].lines : FB_H, y, e;
	if (video_zoom && used[b].x1 > used[b].x0 && used[b].y1 > used[b].y0) {
		/* 320 points and 256 lines (200 to 240 with 60 Hz) fill the screen; more of them, and it gets smaller. The middle moves only when the picture stays there */
		int uw = used[b].x1 - used[b].x0, uh = used[b].y1 - used[b].y0, nh = ntsc ? 224 : 256, W, H, L, T;
		W = uw > 320 ? uw : 320; H = uh > nh ? uh : nh; L = used[b].x0 - (W - uw) / 2; T = used[b].y0 - (H - uh) / 2;
		if (L < 0) L = 0; if (L + W > 368) L = 368 - W; if (T + H > all) T = all - H; if (T < 0) T = 0;
		if (L != l0 || T != t0) { l0 = L; t0 = T; calm = 0; } else if (++calm == 8) { left = L; top = T; w = W; h = H; }
	} else { left = 0; top = 0; w = 368; h = all; }
	sx = 640 / w; sy = 480 / h;
	pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE, 1024, 512, tex[b], video_sharp ? PVR_FILTER_NONE : PVR_FILTER_BILINEAR);
	c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.gen.culling = PVR_CULLING_NONE; c.txr.env = PVR_TXRENV_MODULATE;
	pvr_poly_compile(&hdr, &c); pvr_prim(&hdr, sizeof hdr);
	for (y = (int)top; y < (int)(top + h); y = e) {
		int r = wide[b][y]; float y0, y1;
		for (e = y; e < (int)(top + h) && wide[b][e] == r; e++) ;
		y0 = (y - top) * sy; y1 = (e - top) * sy;
		quad(0, y0, w * sx, y1, left * r / 1024, y / 512.f, (left + w) * r / 1024, e / 512.f, light, 1);
	}
}
void video_show(int again)
{
	pvr_poly_cxt_t c; pvr_poly_hdr_t hdr; u64 t = timer_us_gettime64(); int kind = -1;
	pvr_wait_ready(); video_stats.us_wait += timer_us_gettime64() - t;
	pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY);
	pvr_txr_set_stride(FB_W);
	if (shown >= 0) picture(shown, again ? 0xFF404040 : 0xFFFFFFFF);
	pvr_list_finish();
	if (overs) {
		pvr_list_begin(PVR_LIST_TR_POLY);
		for (int i = 0; i < overs; i++) {
			int k = over[i].glyph != 0; float x = over[i].x, y = over[i].y, z = 2 + i * .001f;
			if (k != kind) {
				if (k) pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555, 256, 256, letters, PVR_FILTER_NONE); else pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
				c.gen.culling = PVR_CULLING_NONE; c.txr.env = PVR_TXRENV_MODULATEALPHA; pvr_poly_compile(&hdr, &c); pvr_prim(&hdr, sizeof hdr); kind = k;
			}
			if (k) { int g = PLACE(over[i].glyph); float u = g % 21 * 12 / 256.f, v = g / 21 * 24 / 256.f; quad(x, y, x + 12, y + 24, u, v, u + 12 / 256.f, v + 24 / 256.f, over[i].argb, z); }
			else quad(x, y, x + over[i].w, y + over[i].h, 0, 0, 0, 0, over[i].argb, z);
		}
		pvr_list_finish();
	}
	pvr_scene_finish(); overs = 0; video_stats.shown++;
}
