/* The picture on the PowerVR: every line of the PC Engine goes into a texture as soon as it is ready. Lines with
 * different widths are strips of their own. And the letters of the menu.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <dc/biosfont.h>
#include <string.h>
#include "dc.h"
int screen_smooth, screen_lines, screen_size, screen_dim; volatile u32 blanks;
#define PITCH_BYTES (PITCH * 2)
static u16 room[PITCH + 32] __attribute__((aligned(32)));
static pvr_ptr_t shot[2], font_txr, dark_txr; static LineInfo info[2][LINES]; static int to = 0, shown = 0;

void line_out(int row, int width) {
	/* the line starts at room + 8 + 8: 32 bytes from the start */
	u32 *d = (u32 *)((u32)shot[to] + row * PITCH_BYTES); int n = (width * 2 + 2 + 31) & ~31;
	room[16 + width] = room[15 + width];           /* smooth pictures look one texel further */
	pvr_sq_load(d, (u32 *)(room + 16), n, PVR_DMA_VRAM64);
}
void screen_target(void) { memcpy(info[to], line_info, sizeof line_info); shown = to; to ^= 1; }

/* ---- text and boxes */
static struct { float x, y, w, h; u32 argb; int glyph; } over[1400]; static int overs;
static void font_make(void) {
	u16 *px = memalign(32, 256 * 256 * 2); memset(px, 0, 256 * 256 * 2);
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65;             /* Latin 1: 33 to 126, 160 to 255 */
		static u16 one[24 * 16]; memset(one, 0, sizeof one);
		bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) if (one[y * 12 + x]) px[(n / 20 * 24 + y) * 256 + n % 20 * 12 + x] = 0xFFFF;
	}
	pvr_txr_load(px, font_txr, 256 * 256 * 2);
	for (int i = 0; i < 64; i++) px[i] = i >> 3 & 1 ? 0x8000 : 0;       /* every second line is dark */
	pvr_txr_load(px, dark_txr, 128);
	free(px);
}
int text_width(const char *t) { return strlen(t) * 12; }
void text(float x, float y, u32 color, const char *t) {
	for (; *t; t++, x += 12) {
		int c = (u8)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0;
		if (n && overs < 1400) { over[overs].x = x; over[overs].y = y; over[overs].argb = color; over[overs++].glyph = n; }
	}
}
void box(float x, float y, float w, float h, u32 color) {
	if (overs < 1400) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = color; over[overs++].glyph = 0; }
}

static void head(int list, int format, int w, int h, pvr_ptr_t t, int filter) {
	pvr_poly_cxt_t c; pvr_poly_hdr_t p;
	if (t) pvr_poly_cxt_txr(&c, list, format, w, h, t, filter); else pvr_poly_cxt_col(&c, list);
	c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_GEQUAL;
	if (t) c.txr.env = PVR_TXRENV_MODULATEALPHA;
	pvr_poly_compile(&p, &c); pvr_prim(&p, sizeof p);
}
static void quad(float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, u32 argb) {
	pvr_vertex_t v; v.flags = PVR_CMD_VERTEX; v.z = z; v.argb = argb; v.oargb = 0;
	v.x = x0; v.y = y1; v.u = u0; v.v = v1; pvr_prim(&v, sizeof v);
	v.y = y0; v.v = v0; pvr_prim(&v, sizeof v);
	v.x = x1; v.y = y1; v.u = u1; v.v = v1; pvr_prim(&v, sizeof v);
	v.flags = PVR_CMD_VERTEX_EOL; v.y = y0; v.v = v0; pvr_prim(&v, sizeof v);
}
/* how wide a dot is. Televisions show about 270 of the slow dots in a line */
static float dot(int clock) {
	const float rate = clock == 0 ? 1 : clock == 1 ? 4.0f / 3 : 2;
	return screen_size == SIZE_TV ? 640 / 270.0f / rate : screen_size == SIZE_EXACT ? (clock == 1 ? 1.5f : clock == 0 ? 2 : 1) : 2.5f / rate;
}
void screen_show(int fresh) {
	const LineInfo *l = info[shown];
	pvr_wait_ready(); pvr_scene_begin();
	pvr_list_begin(PVR_LIST_OP_POLY);
	int any = 0;
	for (int y = 0; y < LINES; ) {
		int e = y + 1; while (e < LINES && l[e].width == l[y].width && l[e].clock == l[y].clock && l[e].used == l[y].used) e++;
		if (l[y].used) {
			if (!any) head(PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 1024, 256, shot[shown], screen_smooth ? PVR_FILTER_BILINEAR : PVR_FILTER_NEAREST);
			any = 1;
			float d = dot(l[y].clock), w = l[y].width * d; if (w > 640 && w < 700) d = 640.0f / l[y].width, w = 640;
			/* 480 lines show 240 of the 242; half a texel lower, so that both rows of a line are the same */
			const float x = screen_size == SIZE_EXACT ? (int)(320 - w / 2) : 320 - w / 2;
			quad(x, y * 2 - 2, x + w, e * 2 - 2, 1, 0, y / 256.0f, l[y].width / 1024.0f, e / 256.0f, 0xFFFFFFFF);
		}
		y = e;
	}
	if (!any) { head(PVR_LIST_OP_POLY, 0, 0, 0, NULL, 0); quad(0, 0, 640, 480, 1, 0, 0, 0, 0, 0xFF000000); }
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY);
	float z = 4; int was = -1;
	if (screen_lines) { head(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 8, 8, dark_txr, PVR_FILTER_NEAREST); quad(0, 0, 640, 480, 2, 0, 0, 80, 60, 0x60000000); }
	if (screen_dim) { head(PVR_LIST_TR_POLY, 0, 0, 0, NULL, 0); quad(0, 0, 640, 480, 3, 0, 0, 0, 0, 0x90000000); }
	for (int i = 0; i < overs; i++, z += .01f) {
		if (over[i].glyph) {
			const int c = over[i].glyph; const float u = c % 20 * 12 / 256.0f, v = c / 20 * 24 / 256.0f;
			if (was != 1) head(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 256, 256, font_txr, PVR_FILTER_NEAREST);
			was = 1; quad(over[i].x, over[i].y, over[i].x + 12, over[i].y + 24, z, u, v, u + 12 / 256.0f, v + 24 / 256.0f, over[i].argb);
		} else { if (was) head(PVR_LIST_TR_POLY, 0, 0, 0, NULL, 0); was = 0; quad(over[i].x, over[i].y, over[i].x + over[i].w, over[i].y + over[i].h, z, 0, 0, 0, 0, over[i].argb); }
	}
	overs = 0; (void)fresh;
	pvr_list_finish(); pvr_scene_finish();
}

static void blank(u32 code, void *a) { (void)code; (void)a; blanks++; }
int screen_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_0 }, 256 * 1024, 0, 0, 1, 2, 0 };
	if (pvr_init(&p) < 0) return -1;
	picture = room + 8;
	for (int i = 0; i < 2; i++) if (!(shot[i] = pvr_mem_malloc(PITCH_BYTES * 256))) return -1;
	font_txr = pvr_mem_malloc(256 * 256 * 2); dark_txr = pvr_mem_malloc(128);
	if (!font_txr || !dark_txr) return -1;
	pvr_set_bg_color(0, 0, 0);
	font_make();
	vblank_handler_add(blank, NULL);
	return 0;
}
