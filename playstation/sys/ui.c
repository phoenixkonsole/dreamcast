/* Text and boxes over the picture. Part of the PlayStation emulator, GPL v2 or later. */
#include <kos.h>
#include <dc/biosfont.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
static struct { float x, y, w, h; uint32_t argb; int glyph; } over[1500]; static int overs;
static pvr_ptr_t font;
int ui_init(void) {
	/* the letters of the console, 12 x 24, in a texture of 256 x 256 */
	uint16_t *px = memalign(32, 256 * 256 * 2); if (!px || !(font = pvr_mem_malloc(256 * 256 * 2))) return -1;
	memset(px, 0, 256 * 256 * 2);
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65;                /* Latin 1: 33 to 126, 160 to 255 */
		static uint16_t one[24 * 16]; memset(one, 0, sizeof one);
		bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		int gx = n % 20 * 12, gy = n / 20 * 24;
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) if (one[y * 12 + x]) px[(gy + y) * 256 + gx + x] = 0xFFFF;
	}
	pvr_txr_load_ex(px, font, 256, 256, PVR_TXRLOAD_16BPP); free(px);
	return 0;
}
int ui_width(const char *t) { return strlen(t) * 12; }
void ui_text(float x, float y, uint32_t color, const char *t) {
	for (; *t; t++, x += 12) {
		int c = (uint8_t)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0;
		if (n && overs < 1500) { over[overs].x = x; over[overs].y = y; over[overs].argb = color; over[overs++].glyph = n; }
	}
}
void ui_box(float x, float y, float w, float h, uint32_t color) {
	if (overs < 1500) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = color; over[overs++].glyph = 0; }
}
int ui_waiting(void) { return overs; }
static void rect(float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, uint32_t c) {
	pvr_vertex_t v = { .flags = PVR_CMD_VERTEX, .z = z, .argb = c };
	v.x = x0; v.y = y1; v.u = u0; v.v = v1; pvr_prim(&v, sizeof v); v.y = y0; v.v = v0; pvr_prim(&v, sizeof v);
	v.x = x1; v.y = y1; v.u = u1; v.v = v1; pvr_prim(&v, sizeof v); v.y = y0; v.v = v0; v.flags = PVR_CMD_VERTEX_EOL; pvr_prim(&v, sizeof v);
}
void ui_draw(float z) {
	static pvr_poly_hdr_t box, letter; static int made; pvr_poly_cxt_t c; int was = -1;
	if (!made) {
		made = 1;
		pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&box, &c);
		pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED, 256, 256, font, PVR_FILTER_NONE); c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&letter, &c);
	}
	for (int i = 0; i < overs; i++) {
		int g = over[i].glyph; if (!!g != was) { was = !!g; pvr_prim(g ? &letter : &box, sizeof box); }
		if (g) { float u = g % 20 * 12 / 256.0f, v = g / 20 * 24 / 256.0f; rect(over[i].x, over[i].y, over[i].x + 12, over[i].y + 24, z, u, v, u + 12 / 256.0f, v + 24 / 256.0f, over[i].argb); }
		else rect(over[i].x, over[i].y, over[i].x + over[i].w, over[i].y + over[i].h, z, 0, 0, 0, 0, over[i].argb);
	}
	overs = 0;
}
void ui_picture(void) {
	pvr_wait_ready(); pvr_scene_begin();
	pvr_list_begin(PVR_LIST_TR_POLY); ui_draw(2.0f); pvr_list_finish();
	pvr_scene_finish();
}
