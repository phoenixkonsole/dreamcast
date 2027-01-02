/* Text and boxes over the picture. Part of the PlayStation emulator, GPL v2 or later. */
#include <kos.h>
#include <dc/biosfont.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#define NO_GPULIB
#include "gpudc.h"
static struct { float x, y, w, h; uint32_t argb; int glyph; } over[1500]; static int overs;
static uint32_t font;
int ui_init(void) {
	/* the letters of the console, 12 x 24, in a texture of 256 x 256 */
	uint16_t *px = memalign(32, 256 * 256 * 2); if (!px || !(font = vram_get(256 * 256 * 2))) return -1;
	memset(px, 0, 256 * 256 * 2);
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65;                /* Latin 1: 33 to 126, 160 to 255 */
		static uint16_t one[24 * 16]; memset(one, 0, sizeof one);
		bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		int gx = n % 20 * 12, gy = n / 20 * 24;
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) if (one[y * 12 + x]) px[(gy + y) * 256 + gx + x] = 0xFFFF;
	}
	pvr_txr_load_ex(px, TEX(font), 256, 256, PVR_TXRLOAD_16BPP); free(px);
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
void ui_draw(struct scene *s, float z) {
	static pvr_poly_hdr_t box, letter; static int made;
	if (!made) {
		made = 1; header(&box, TR, PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA, 0, 0, 0, 0);
		header(&letter, TR, PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED, 256, 256, font);
	}
	for (int i = 0; i < overs; i++) {
		const int g = over[i].glyph; const float x = over[i].x, y = over[i].y;
		if (g) { const float u = g % 20 * 12 / 256.0f, v = g / 20 * 24 / 256.0f; quad(s, TR, &letter, x, y, x + 12, y + 24, z, u, v, u + 12 / 256.0f, v + 24 / 256.0f, over[i].argb); }
		else quad(s, TR, &box, x, y, x + over[i].w, y + over[i].h, z, 0, 0, 0, 0, over[i].argb);
	}
	overs = 0;
}
void ui_picture(void) { struct scene *s; hw_idle(); if ((s = scene_new())) { ui_draw(s, 2); scene_go(s); } }
