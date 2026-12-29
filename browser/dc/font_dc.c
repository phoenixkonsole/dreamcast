/*
 * Smoothed letters of web pages, ready made in browser/ui/page.bin (see
 * page_font.py), and the zoom. (c) 2026 Pascal Papara, GPL v2.
 *
 * A size comes from the disc when a page first needs it. The letters stay in
 * video memory, which has room, only their measures are in main memory. What
 * the file does not have is drawn with the old font of NetSurf.
 */
#include <malloc.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kos.h>
#include <libnsfb.h>
#include <libnsfb_plot.h>

#include "utils/utf8.h"
#include "utils/errors.h"
#include "netsurf/browser.h"
#include "netsurf/plot_style.h"
#include "framebuffer/font.h"
#include "font_dc.h"
#include "dc_ui.h"

struct letter { uint8_t advance, w, h; int8_t dx, dy; uint8_t none; uint16_t at; };

struct face {                   /* one face in one size */
	uint32_t offset, length, count;         /* in the file */
	struct letter *letters;
	pvr_ptr_t mem;
	uint32_t used;
};

#define FACES 6
#define SIZES 24
#define KEEP 24                 /* so many stay loaded */

static struct { uint16_t code, index; } *codes;
static int code_count, size_count, loaded;
static uint8_t sizes[SIZES];
static struct face faces[FACES][SIZES];
static uint16_t direct[0x180];          /* index + 1 of the most frequent letters */
static uint32_t now;
static FILE *file;

/* ------------------------------------------------------------------- zoom */

static const uint8_t zooms[DC_ZOOMS] = { 80, 100, 125, 150, 200 };

int dc_zoom(void) { return zooms[dc_settings.zoom < DC_ZOOMS ? dc_settings.zoom : 1]; }
void dc_zoom_use(void) { browser_set_dpi(90 * dc_zoom() / 100); }

/* ---------------------------------------------------------------- loading */

bool dc_font_init(void)
{
	struct { char magic[4]; uint16_t codes, head; uint8_t faces, sizes; uint16_t none; } h;
	struct { uint32_t offset, length, count; } e;

	dc_zoom_use();
	file = fopen("/cd/res/page.bin", "rb");
	if (file == NULL)
		return false;
	setvbuf(file, NULL, _IONBF, 0);
	if (fread(&h, 1, sizeof(h), file) != sizeof(h) || memcmp(h.magic, "DCFP", 4) != 0 || h.faces != FACES ||
	    h.sizes > SIZES || fread(sizes, 1, (h.sizes + 3) & ~3, file) != (size_t)((h.sizes + 3) & ~3))
		goto bad;
	for (int f = 0; f < FACES; f++)
		for (int s = 0; s < h.sizes; s++) {
			if (fread(&e, 1, sizeof(e), file) != sizeof(e))
				goto bad;
			faces[f][s].offset = e.offset;
			faces[f][s].length = e.length;
			faces[f][s].count = e.count;
		}
	codes = malloc(h.codes * sizeof(*codes));
	if (codes == NULL || fread(codes, sizeof(*codes), h.codes, file) != h.codes)
		goto bad;
	for (int i = 0; i < h.codes; i++)
		if (codes[i].code < 0x180)
			direct[codes[i].code] = codes[i].index + 1;
	code_count = h.codes;
	size_count = h.sizes;
	return true;
bad:
	printf("[DC] page.bin is damaged\n");
	fclose(file);
	free(codes);
	codes = NULL;
	return false;
}

static void unload(struct face *f)
{
	free(f->letters);
	if (f->mem != NULL)
		pvr_mem_free(f->mem);
	f->letters = NULL;
	f->mem = NULL;
}

static bool unload_oldest(void)
{
	struct face *old = NULL;

	for (int f = 0; f < FACES; f++)
		for (int s = 0; s < size_count; s++)
			if (faces[f][s].letters != NULL && (old == NULL || faces[f][s].used < old->used))
				old = &faces[f][s];
	if (old == NULL)
		return false;
	unload(old);
	loaded--;
	return true;
}

static bool load(struct face *f)
{
	enum { STEP = 16384 };
	const size_t head = f->count * sizeof(struct letter);
	uint8_t *part;

	if (loaded >= KEEP)
		unload_oldest();
	while ((f->mem = pvr_mem_malloc(f->length)) == NULL)
		if (!unload_oldest())
			return false;
	part = memalign(32, STEP);
	f->letters = malloc(head);
	if (part == NULL || f->letters == NULL || fseek(file, f->offset, SEEK_SET) != 0)
		goto bad;
	for (uint32_t at = 0; at < f->length;) {
		const uint32_t n = f->length - at > STEP ? STEP : f->length - at;
		if (fread(part, 1, n, file) != n)
			goto bad;
		if (at < head)
			memcpy((uint8_t *)f->letters + at, part, head - at < n ? head - at : n);
		pvr_txr_load(part, (uint8_t *)f->mem + at, n);
		at += n;
	}
	free(part);
	loaded++;
	return true;
bad:
	free(part);
	unload(f);
	return false;
}

static struct face *face_of(const plot_font_style_t *style)
{
	const int px = (style->size * browser_get_dpi() / 72 + PLOT_STYLE_SCALE / 2) / PLOT_STYLE_SCALE;
	const bool bold = style->weight >= 600, slanted = style->flags & (FONTF_ITALIC | FONTF_OBLIQUE);
	int s = 0;

	if (code_count == 0)
		return NULL;
	while (s < size_count - 1 && 2 * px > sizes[s] + sizes[s + 1])         /* the nearest one */
		s++;
	struct face *f = &faces[style->family == PLOT_FONT_FAMILY_MONOSPACE ? 4 + bold : bold + 2 * slanted][s];
	if (f->letters == NULL && !load(f))
		return NULL;
	f->used = ++now;
	return f;
}

static const struct letter *find(const struct face *f, uint32_t code)
{
	int i = -1;

	if (code < 0x180) {
		i = direct[code] - 1;
	} else {
		int a = 0, b = code_count - 1;
		while (a <= b) {
			const int m = (a + b) / 2;
			if (codes[m].code == code) {
				i = codes[m].index;
				break;
			}
			if (codes[m].code < code)
				a = m + 1;
			else
				b = m - 1;
		}
	}
	return i >= 0 && (uint32_t)i < f->count ? &f->letters[i] : NULL;
}

/* spaces and marks that are not in the file */
static int special(uint32_t code, const struct face *f)
{
	if (code == 0xad || (code >= 0x200b && code <= 0x200f) || code == 0x2060 || code == 0xfeff || code < 0x20)
		return 0;
	if (code == 0x2002 || code == 0x2003 || (code >= 0x2004 && code <= 0x200a) || code == 0x202f) {
		const struct letter *space = find(f, ' ');
		return code == 0x2003 ? space->advance * 3 : code == 0x2002 ? space->advance * 2 : space->advance;
	}
	return -1;
}

static int advance(const struct face *f, uint32_t code, int old)
{
	const struct letter *l = find(f, code);
	const int s = l != NULL ? l->advance : special(code, f);

	return s >= 0 ? s : old;
}

static inline uint32_t next(const char *s, size_t length, size_t *at)
{
	const uint8_t c = s[*at];
	uint32_t code;

	if (c < 0x80) {
		++*at;
		return c;
	}
	code = utf8_to_ucs4(s + *at, length - *at);
	*at = utf8_next(s, length, *at);
	return code;
}

/* --------------------------------------------------------------- measures */

/* false: the caller uses the old font */
bool dc_font_width(const plot_font_style_t *style, const char *s, size_t length, int *width)
{
	const struct face *f = face_of(style);
	const int old = 8 * fb_get_font_size(style);

	if (f == NULL)
		return false;
	*width = 0;
	for (size_t at = 0; at < length;)
		*width += advance(f, next(s, length, &at), old);
	return true;
}

bool dc_font_position(const plot_font_style_t *style, const char *s, size_t length, int x, size_t *offset, int *actual)
{
	const struct face *f = face_of(style);
	const int old = 8 * fb_get_font_size(style);
	int w = 0;
	size_t at = 0;

	if (f == NULL)
		return false;
	while (at < length) {
		size_t after = at;
		const int a = advance(f, next(s, length, &after), old);
		if (x < w + (a + 1) / 2)
			break;
		w += a;
		at = after;
	}
	*offset = at;
	*actual = w;
	return true;
}

/* the last space before x, or the first one after it, or the end */
bool dc_font_split(const plot_font_style_t *style, const char *s, size_t length, int x, size_t *offset, int *actual)
{
	const struct face *f = face_of(style);
	const int old = 8 * fb_get_font_size(style);
	size_t space = 0;
	int w = 0, space_w = 0;

	if (f == NULL)
		return false;
	for (size_t at = 0; at < length;) {
		if (s[at] == ' ') {
			space = at;
			space_w = w;
		}
		w += advance(f, next(s, length, &at), old);
		if (w > x && space != 0) {
			*offset = space;
			*actual = space_w;
			return true;
		}
	}
	*offset = length;
	*actual = w;
	return true;
}

/* ---------------------------------------------------------------- drawing */

#define SPREAD 0x07e0f81fu      /* green above, red and blue below: three products in one */

static void put(uint16_t *line, int pitch, const nsfb_bbox_t *clip, int x, int y, const struct letter *l,
		const uint32_t *from, uint32_t fg)
{
	static const uint8_t parts[16] = { 0, 2, 4, 6, 9, 11, 13, 15, 17, 19, 21, 23, 26, 28, 30, 32 };
	uint32_t bits[(256 * 64) / 4 / 2];
	const int stride = (l->w + 1) / 2, n = (stride * l->h + 3) / 4;
	int x0 = x < clip->x0 ? clip->x0 - x : 0, x1 = x + l->w > clip->x1 ? clip->x1 - x : l->w;
	int y0 = y < clip->y0 ? clip->y0 - y : 0, y1 = y + l->h > clip->y1 ? clip->y1 - y : l->h;
	const uint32_t spread = (fg | fg << 16) & SPREAD;

	if (x0 >= x1 || y0 >= y1 || n > (int)(sizeof(bits) / sizeof(*bits)))
		return;
	for (int i = 0; i < n; i++)     /* video memory: whole words only */
		bits[i] = from[i];
	line += (y + y0) * pitch + x;
	for (; y0 < y1; y0++, line += pitch) {
		const uint8_t *b = (const uint8_t *)bits + y0 * stride;
		for (int i = x0; i < x1; i++) {
			const int a = i & 1 ? b[i >> 1] >> 4 : b[i >> 1] & 15;
			if (a == 15) {
				line[i] = fg;
			} else if (a != 0) {
				uint32_t d = (line[i] | (uint32_t)line[i] << 16) & SPREAD;
				d = (d + ((spread - d) * parts[a] >> 5)) & SPREAD;
				line[i] = d | d >> 16;
			}
		}
	}
}

bool dc_font_plot(nsfb_t *nsfb, const plot_font_style_t *style, int x, int y, const char *s, size_t length)
{
	const struct face *f = face_of(style);
	const uint32_t c = style->foreground;
	const uint32_t fg = (c & 0xf8) << 8 | (c >> 5 & 0x7e0) | (c >> 19 & 0x1f);
	uint8_t *buffer;
	int pitch;
	nsfb_bbox_t clip;

	if (f == NULL || nsfb_get_buffer(nsfb, &buffer, &pitch) != 0 || !nsfb_plot_get_clip(nsfb, &clip))
		return false;
	for (size_t at = 0; at < length && x < clip.x1;) {
		const uint32_t code = next(s, length, &at);
		const struct letter *l = find(f, code);
		if (l != NULL) {
			if (l->w > 0)
				put((uint16_t *)buffer, pitch / 2, &clip, x + l->dx, y + l->dy, l,
				    (const uint32_t *)f->mem + l->at, fg);
			x += l->advance;
			continue;
		}
		const int w = special(code, f);
		if (w >= 0) {
			x += w;
			continue;
		}
		const int size = fb_get_font_size(style);
		nsfb_bbox_t box = { x, y + 1 - size * 12, x + size * 8, y + 1 + size * 4 };
		nsfb_plot_glyph1(nsfb, &box, fb_get_glyph(code, fb_get_font_style(style), size), 8 * size, c);
		x += size * 8;
	}
	return true;
}

/* --------------------------------------------------------- masks (canvas) */

/*
 * The letters with the baseline at x, y as 0 - 255 into MASK (w * h, may be
 * NULL). The zoom does nothing here. *GOT: the size nearest to PX that there
 * is. Returns the width in pixels of that size.
 */
int dc_font_mask(bool bold, bool slanted, bool mono, int px, int *got, const char *s, size_t length,
		uint8_t *mask, int w, int h, int x, int y)
{
	const int start = x;
	int size = 0;

	*got = 0;
	if (code_count == 0)
		return 0;
	while (size < size_count - 1 && 2 * px > sizes[size] + sizes[size + 1])
		size++;
	struct face *f = &faces[mono ? 4 + bold : bold + 2 * slanted][size];
	if (f->letters == NULL && !load(f))
		return 0;
	f->used = ++now;
	*got = sizes[size];
	for (size_t at = 0; at < length;) {
		const uint32_t code = next(s, length, &at);
		const struct letter *l = find(f, code);
		uint32_t bits[(256 * 64) / 4 / 2];
		if (l == NULL) {
			const int n = special(code, f);
			x += n >= 0 ? n : sizes[size] / 2;
			continue;
		}
		const int stride = (l->w + 1) / 2, n = (stride * l->h + 3) / 4;
		if (mask != NULL && l->w > 0 && n <= (int)(sizeof(bits) / sizeof(*bits))) {
			const uint32_t *from = (const uint32_t *)f->mem + l->at;
			const int left = x + l->dx, top = y + l->dy;
			for (int i = 0; i < n; i++)
				bits[i] = from[i];
			for (int j = top < 0 ? -top : 0; j < l->h && top + j < h; j++) {
				const uint8_t *b = (const uint8_t *)bits + j * stride;
				uint8_t *to = mask + (top + j) * w + left;
				for (int i = left < 0 ? -left : 0; i < l->w && left + i < w; i++) {
					const int a = i & 1 ? b[i >> 1] >> 4 : b[i >> 1] & 15;
					if (a * 17 > to[i])
						to[i] = a * 17;
				}
			}
		}
		x += l->advance;
	}
	return x - start;
}
