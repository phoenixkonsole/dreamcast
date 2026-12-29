/*
 * The browser's own interface: menu, keyboard on the screen, notices, pointer.
 * (c) 2026 Pascal Papara, GPL v2.
 *
 * Everything is drawn by the PowerVR above the page, from one texture (ui.bin,
 * see browser/ui/atlas.py). Nothing of it is drawn into the page.
 */
#include <ctype.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <kos.h>

#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "netsurf/browser_window.h"
#include "netsurf/keypress.h"
#include "desktop/browser_history.h"
#include "desktop/browser_private.h"

#include "dc_ui.h"
#include "yt_net.h"

#define W 640
#define H 480
#define MARGIN 24               /* televisions hide the edge of the picture */
#define PANEL (drawn_mode == MENU ? 388 : drawn_mode == HELP ? 330 : 304)   /* height */

#define PANEL_COLOUR 0xfa141c26
#define DISABLED 0xff1b242e

/* ------------------------------------------------------------- shared data */

static mutex_t lock = MUTEX_INITIALIZER;
static struct {
	char title[96], url[256], status[96];
	bool loading, link, caret, back, forward;
	int top, height;                /* scrolled to, height of the page */
	int caret_y;                    /* lower end, on the page */
	uint64_t status_at, scroll_at;
} page;
static volatile bool changed;
static int px, py;              /* pointer */
static bool pointer_hidden;     /* moved with the D-pad inside of a panel */

void dc_ui_changed(void) { changed = true; }

enum command { C_BACK, C_FORWARD, C_RELOAD, C_STOP, C_HOME, C_OPEN, C_KEY, C_YOUTUBE, C_LANGUAGE, C_ZOOM, C_SAVE, C_MARK, C_MARKS_SAVE, C_FORGET, C_OPTIONS, C_MEDIA, C_JUMP };
static struct { uint8_t what; int value; char *text; } commands[64];
static unsigned c_in, c_out;
static int scroll_x, scroll_y;

static void order(enum command what, int value, char *text)
{
	mutex_lock(&lock);
	if (c_in - c_out < 64) {
		commands[c_in % 64].what = what;
		commands[c_in % 64].value = value;
		commands[c_in++ % 64].text = text;
		text = NULL;
	}
	mutex_unlock(&lock);
	free(text);
	dc_wake();
}

static int clamp(int v, int low, int high)
{
	return v < low ? low : v > high ? high : v;
}

/* What the D-pad chose on the page, in a frame; coordinates of the picture
 * of the page. It goes
 * when the page moves or changes: the pointer is no longer on it then. */
static struct { bool on; struct dc_box at; } chosen;

static void choose_none(void)
{
	if (chosen.on)
		changed = true;
	chosen.on = false;
}

/* collected while NetSurf is busy, but not more than a screen */
static void scroll(int x, int y)
{
	mutex_lock(&lock);
	scroll_x = clamp(scroll_x + x, -W, W);
	scroll_y = clamp(scroll_y + y, -H, H);
	mutex_unlock(&lock);
	dc_wake();
}

static void copy(char *to, size_t size, const char *from)
{
	mutex_lock(&lock);
	if (from == NULL)
		from = "";
	if (strncmp(to, from, size - 1) != 0) {
		snprintf(to, size, "%s", from);
		changed = true;
	}
	mutex_unlock(&lock);
}

void dc_ui_title(const char *text) { copy(page.title, sizeof(page.title), text); }

void dc_ui_url(const char *text)
{
	copy(page.url, sizeof(page.url), text);
	choose_none();
}

void dc_ui_status(const char *text)
{
	copy(page.status, sizeof(page.status), text);
	if (strstr(page.status, "#dc-media") != NULL)
		*strstr(page.status, "#dc-media") = 0;
	page.status_at = timer_ms_gettime64();
}

static void flag(bool *f, bool on)
{
	if (*f != on) {
		*f = on;
		changed = true;
	}
}

void dc_ui_loading(bool on)
{
	if (!page.loading && on)
		dc_ads_count(true);
	if (page.loading && !on)
		dc_store_soon();
	flag(&page.loading, on);
}
void dc_ui_link(bool on) { flag(&page.link, on); }

void dc_ui_caret(bool on, int bottom)
{
	page.caret_y = bottom;
	flag(&page.caret, on);
}

void dc_ui_history(bool back, bool forward)
{
	flag(&page.back, back);
	flag(&page.forward, forward);
}

void dc_ui_extent(int top, int height)
{
	if (top == page.top && height == page.height)
		return;
	choose_none();
	page.top = top;
	page.height = height;
	page.scroll_at = timer_ms_gettime64();
	changed = true;
}

/* ----------------------------------------------------- thread of NetSurf */

/* films and sound files have the player, by the end of their names */
static bool is_media(const char *url)
{
	static const char *const ends[] = { ".mp4", ".m4v", ".mov", ".m4a", ".mp3" };
	const size_t n = strcspn(url, "?#");

	if (strstr(url, "#dc-media") != NULL)   /* <video>, see box_media() */
		return true;
	for (unsigned i = 0; i < sizeof(ends) / sizeof(*ends); i++)
		if (n > 12 && strncasecmp(url + n - 4, ends[i], 4) == 0)
			return true;
	return false;
}

void dc_play(const char *url)
{
	char *s = strdup(url);

	if (s != NULL)
		s[strcspn(s, "#")] = 0;
	order(C_MEDIA, 0, s);
}

static void media(const char *url)
{
	char title[96];
	const size_t n = strcspn(url, "?#");
	size_t from = n;
	int pos, length, k = 0;

	while (from > 0 && url[from - 1] != '/')
		from--;
	for (size_t i = from; i < n && k < (int)sizeof(title) - 1; i++) {
		unsigned c = url[i];
		if (c == '%' && i + 2 < n && isxdigit((unsigned char)url[i + 1]) && sscanf(url + i + 1, "%2x", &c) == 1)
			i += 2;
		title[k++] = c < ' ' ? ' ' : c;
	}
	title[k] = 0;
	const bool ended = dc_media(url, title, &pos, &length);
	js_media_done(pos, length, ended);
}

/* a click or an address: YouTube does not go to the page but to yt_dc.c */
bool dc_navigate(const char *url)
{
	char what[128];
	const int kind = yt_link(url, what + 1, sizeof(what) - 1);

	/* only from a page of the browser, others must not do that */
	if (strcmp(url, "file:///ram/forget") == 0 && strncmp(page.url, "file:///ram/", 12) == 0) {
		order(C_FORGET, 0, NULL);
		return true;
	}
	if (kind == 0 && is_media(url)) {
		dc_play(url);
		return true;
	}
	if (kind == 0)
		return false;
	what[0] = '=';
	order(C_YOUTUBE, 0, strdup(kind == 1 ? what : what + 1));
	return true;
}

static void navigate(const char *text)
{
	char *full = malloc(strlen(text) * 3 + 64), *o = full;
	nsurl *url;

	if (full == NULL)
		return;
	if (strstr(text, "://") != NULL || strncmp(text, "about:", 6) == 0) {
		strcpy(full, text);
	} else if (strchr(text, ' ') != NULL || strchr(text, '.') == NULL) {
		o += sprintf(o, "https://html.duckduckgo.com/html/?q=");
		for (const unsigned char *s = (const unsigned char *)text; *s; s++)
			o += sprintf(o, *s < 0x80 && isalnum(*s) ? "%c" : "%%%02X", *s);
	} else {
		sprintf(full, "http://%s", text);
	}
	if (nsurl_create(full, &url) == NSERROR_OK) {
		browser_window_navigate(dc_gui_window(), url, NULL, BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
		nsurl_unref(url);
	}
	free(full);
}

static void key(struct browser_window *bw, int code)
{
	if (browser_window_key_press(bw, code))
		return;
	switch (code) {                 /* nobody wants it: scroll */
	case NS_KEY_UP: dc_gui_scroll(0, -60); break;
	case NS_KEY_DOWN: dc_gui_scroll(0, 60); break;
	case NS_KEY_LEFT: dc_gui_scroll(-60, 0); break;
	case NS_KEY_RIGHT: dc_gui_scroll(60, 0); break;
	case NS_KEY_PAGE_UP: dc_gui_scroll(0, -(H - 40)); break;
	case NS_KEY_PAGE_DOWN: case ' ': dc_gui_scroll(0, H - 40); break;
	case NS_KEY_TEXT_START: case NS_KEY_LINE_START: dc_gui_scroll(0, -1000000); break;
	case NS_KEY_TEXT_END: case NS_KEY_LINE_END: dc_gui_scroll(0, 1000000); break;
	case NS_KEY_DELETE_LEFT:
		if (browser_window_back_available(bw))
			browser_window_history_back(bw, false);
		break;
	}
}

static void layout_again(struct browser_window *bw)
{
	if (bw->parent == NULL)
		browser_window_reformat(bw, false, W, H);
	else
		browser_window_reformat(bw, false, bw->width, bw->height);
	for (int i = 0; bw->children != NULL && i < bw->rows * bw->cols; i++)
		layout_again(&bw->children[i]);
	for (int i = 0; bw->iframes != NULL && i < bw->iframe_count; i++)
		layout_again(&bw->iframes[i]);
}

/* sets a bookmark, or takes it away if there is one */
static void mark_page(struct browser_window *bw)
{
	const char *url = nsurl_access(browser_window_access_url(bw));
	const int at = dc_mark_find(url);
	const char *what;

	if (at >= 0) {
		dc_mark_remove(at);
		what = T("Bookmark deleted", "Lesezeichen gelöscht");
	} else if (dc_mark_add(url, page.title)) {
		what = T("Bookmark saved", "Lesezeichen gespeichert");
	} else {
		dc_ui_status(T("The list is full or the address too long", "Die Liste ist voll oder die Adresse zu lang"));
		return;
	}
	if (!dc_marks_save())
		what = T("No (free) memory card: kept until switched off",
			 "Keine (freie) Memory Card: nur bis zum Ausschalten");
	dc_ui_status(what);
	changed = true;
}

/* the text at the top of the screen stays there */
static void zoom(struct browser_window *bw)
{
	const int top = page.top;
	int w, before = 0, after = 0;

	dc_zoom_use();
	browser_window_get_extents(bw, false, &w, &before);
	layout_again(bw);
	browser_window_get_extents(bw, false, &w, &after);
	if (top > 0 && before > 0)
		dc_gui_scroll(0, (int)((int64_t)top * after / before) - page.top);
}

/* the D-pad: to the next link, or if there is none in sight a part of the screen on */
static void jump(struct browser_window *bw, int dx, int dy)
{
	float scale, left, top;
	struct dc_box screen, at = { 0 };
	int sx, sy;

	dc_ui_view(&scale, &left, &top);
	dc_gui_scrolled(&sx, &sy);
	int x = (px - left) / scale + sx, y = (py - top) / scale + sy;
	screen = (struct dc_box){ sx, sy, sx + W, sy + H };
	bool there = dc_jump(bw, dx, dy, &screen, &x, &y, &at);
	if (!there) {           /* the pointer stays on its place of the page, so nothing is left out */
		dc_gui_scroll(dx * 100, dy * 140);
		dc_gui_scrolled(&sx, &sy);
		screen = (struct dc_box){ sx, sy, sx + W, sy + H };
		there = dc_jump(bw, dx, dy, &screen, &x, &y, &at);
		x = clamp(x, sx, sx + W - 1);
		y = clamp(y, sy, sy + H - 1);
	}
	px = (x - sx) * scale + left;
	py = (y - sy) * scale + top;
	dc_pointer(px, py);
	if (!there)
		return;
	mutex_lock(&lock);
	chosen.at = (struct dc_box){ at.x0 - sx, at.y0 - sy, at.x1 - sx, at.y1 - sy, at.in_list };
	chosen.on = true;
	pointer_hidden = false;
	changed = true;
	mutex_unlock(&lock);
}

bool dc_ui_commands(void)
{
	struct browser_window *bw = dc_gui_window();
	bool any = false;
	int x, y;

	if (bw == NULL)
		return false;
	for (;;) {
		int what = -1, value = 0;
		char *text = NULL;
		mutex_lock(&lock);
		if (c_in != c_out) {
			what = commands[c_out % 64].what;
			value = commands[c_out % 64].value;
			text = commands[c_out++ % 64].text;
		}
		mutex_unlock(&lock);
		if (what < 0)
			break;
		any = true;
		switch (what) {
		case C_JUMP: jump(bw, value % 2, value / 2); break;
		case C_BACK:
			if (dc_jump_close(bw))
				break;
			if (browser_window_back_available(bw))
				browser_window_history_back(bw, false);
			break;
		case C_FORWARD:
			if (browser_window_forward_available(bw))
				browser_window_history_forward(bw, false);
			break;
		case C_RELOAD: browser_window_reload(bw, true); break;
		case C_STOP: browser_window_stop(bw); break;
		case C_HOME: navigate(nsoption_charp(homepage_url)); break;
		case C_OPEN: navigate(text); break;
		case C_KEY: key(bw, value); break;
		case C_YOUTUBE: dc_youtube(text != NULL ? text : ""); break;
		case C_MEDIA: media(text); break;
		case C_LANGUAGE:
			dc_language();
			if (strncmp(page.url, "file:///ram/", 12) == 0)
				browser_window_reload(bw, true);
			break;
		case C_ZOOM: zoom(bw); break;
		case C_OPTIONS:
			dc_options();
			browser_window_reload(bw, true);
			break;
		case C_SAVE: dc_settings_save(); break;
		case C_MARK: mark_page(bw); break;
		case C_MARKS_SAVE:
			if (!dc_marks_save())
				dc_ui_status(T("Not saved: no (free) memory card", "Nicht gespeichert: keine (freie) Memory Card"));
			break;
		case C_FORGET: {
			char done[64];
			sprintf(done, T("%d cookies deleted", "%d Cookies gelöscht"), dc_cookies_forget());
			dc_ui_status(done);
			break;
		}
		}
		free(text);
	}
	mutex_lock(&lock);
	x = scroll_x;
	y = scroll_y;
	scroll_x = scroll_y = 0;
	mutex_unlock(&lock);
	if (x != 0 || y != 0) {
		dc_gui_scroll(x, y);
		any = true;
	}
	return any;
}

/* ---------------------------------------------------------------- drawing */

struct glyph {
	uint16_t code;
	uint8_t font, advance, w, h;
	int8_t dx, dy;
	uint16_t x, y;
};

#define TEX 512
static struct glyph *glyphs;
static int glyph_count;
static pvr_ptr_t tex;
static float z;

static const struct glyph *find(int font, unsigned code)
{
	int a = 0, b = glyph_count - 1;
	while (a <= b) {
		int m = (a + b) / 2;
		const struct glyph *g = &glyphs[m];
		int d = g->font != font ? g->font - font : (int)g->code - (int)code;
		if (d == 0)
			return g;
		if (d < 0)
			a = m + 1;
		else
			b = m - 1;
	}
	return code == '?' || font == UI_SYMBOL ? NULL : find(font, '?');
}

/* the texture of letters and symbols for all that follows */
void ui_begin(void)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;

	pvr_poly_cxt_txr(&cxt, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, TEX, TEX, tex, PVR_FILTER_NONE);
	cxt.gen.culling = PVR_CULLING_NONE;
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
}

static uint32_t tint = UI_WHITE;

/* a rectangle of the texture in use, which has tw x th pixels */
void ui_part_of(float x, float y, float w, float h, float u, float v, float uw, float vh, int tw, int th)
{
	pvr_vertex_t p = { .argb = tint, .z = z };

	if (w <= 0 || h <= 0)
		return;
	for (int i = 0; i < 4; i++) {
		p.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		p.x = x + (i & 1 ? w : 0);
		p.y = y + (i & 2 ? h : 0);
		p.u = (u + (i & 1 ? uw : 0)) / tw;
		p.v = (v + (i & 2 ? vh : 0)) / th;
		pvr_prim(&p, sizeof(p));
	}
	z += 0.001f;
}

static void part(float x, float y, float w, float h, float u, float v, float uw, float vh, uint32_t colour)
{
	tint = colour;
	ui_part_of(x, y, w, h, u, v, uw, vh, TEX, TEX);
	tint = UI_WHITE;
}

void ui_plain(float x, float y, float w, float h, uint32_t colour)
{
	const struct glyph *g = find(UI_SYMBOL, S_PLAIN);
	part(x, y, w, h, g->x + 1, g->y + 1, 1, 1, colour);
}

void ui_symbol(int code, float x, float y, uint32_t colour)
{
	const struct glyph *g = find(UI_SYMBOL, code);
	part(x, y, g->w, g->h, g->x, g->y, g->w, g->h, colour);
}

/* with round corners, radius up to 12 */
void ui_area(float x, float y, float w, float h, int r, uint32_t colour)
{
	const struct glyph *g = find(UI_SYMBOL, S_DISC);
	const float half = g->w / 2.0f;

	for (int i = 0; i < 4; i++)
		part(i & 1 ? x + w - r : x, i & 2 ? y + h - r : y, r, r, g->x + (i & 1 ? half : 0),
		     g->y + (i & 2 ? half : 0), half, half, colour);
	ui_plain(x + r, y, w - 2 * r, r, colour);
	ui_plain(x, y + r, w, h - 2 * r, colour);
	ui_plain(x + r, y + h - r, w - 2 * r, r, colour);
}

static unsigned next_char(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	unsigned c = *p++;
	int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;

	if (more)
		c &= 0x3f >> more;
	while (more-- > 0 && (*p & 0xc0) == 0x80)
		c = c << 6 | (*p++ & 0x3f);
	*s = (const char *)p;
	return c > 0xffff ? '?' : c;
}

int ui_width(int font, const char *s)
{
	int w = 0;
	while (*s)
		w += find(font, next_char(&s))->advance;
	return w;
}

/* cut with ... if longer than max; returns the end */
float ui_text(int font, float x, float y, uint32_t colour, const char *s, int max)
{
	const bool cut = max > 0 && ui_width(font, s) > max;
	const float end = x + max - 16;

	while (*s) {
		const struct glyph *g = find(font, next_char(&s));
		if (cut && x + g->advance > end) {
			g = find(font, 0x2026);
			s = "";
		}
		part(x + g->dx, y + g->dy, g->w, g->h, g->x, g->y, g->w, g->h, colour);
		x += g->advance;
	}
	return x;
}

void ui_centred(int font, float x, float w, float y, uint32_t colour, const char *s)
{
	int tw = ui_width(font, s);
	ui_text(font, (int)(x + (tw < w ? (w - tw) / 2 : 0)), y, colour, s, w);
}

/* ------------------------------------------------------------------- menu */

static enum { PAGE, MENU, KEYS, MARKS, HELP } mode;
static float shown;             /* 0..1 how far the panel is up */
static int drawn_mode = MENU;   /* what the panel shows while it leaves */
static bool by_pad;             /* the last choice was made with it */
static int menu_at;
static bool unsaved;            /* settings changed in the menu */

enum { M_BACK, M_FORWARD, M_RELOAD, M_ADDRESS, M_YOUTUBE, M_LARGER, M_HOME, M_MARKS, M_LANGUAGE, M_LAYOUT, M_EDGE,
       M_SMALLER, M_ADS, M_SCRIPT, M_SPEED, M_HELP, M_COUNT };

#define ROW 6                           /* tiles in the first two rows, below them four switches */

static void tile_box(int i, int *x, int *y)
{
	*x = MARGIN + (i >= M_ADS ? (i - M_ADS) % 2 * 297 : (i % ROW) * 99);
	*y = i >= M_ADS ? 264 + (i - M_ADS) / 2 * 42 : 80 + (i / ROW) * 92;
}
#define TILE_W 95
#define TILE_H 84
static int tile_w(int i) { return i >= M_ADS ? 293 : TILE_W; }
static int tile_h(int i) { return i >= M_ADS ? 36 : TILE_H; }

static bool tile_active(int i)
{
	return i == M_BACK ? page.back : i == M_FORWARD ? page.forward :
		i == M_LARGER ? dc_settings.zoom < DC_ZOOMS - 1 : i == M_SMALLER ? dc_settings.zoom > 0 : true;
}

static void open_panel(int m)
{
	mode = drawn_mode = m;
	changed = true;
}

static void close_panel(void)
{
	mode = PAGE;
	pointer_hidden = by_pad && dc_yt_active();
	changed = true;
	if (unsaved)
		order(C_SAVE, 0, NULL);
	unsaved = false;
}

static void open_keys(bool address);
static void open_marks(void);

/* step 0: back to 100 % */
static void zoom_by(int step)
{
	const int to = step == 0 ? 1 : clamp(dc_settings.zoom + step, 0, DC_ZOOMS - 1);

	if (to == dc_settings.zoom)
		return;
	dc_settings.zoom = to;
	order(C_ZOOM, 0, NULL);
	changed = unsaved = true;
	if (mode == PAGE) {             /* with the keyboard */
		order(C_SAVE, 0, NULL);
		unsaved = false;
	}
}

static void choose(int i)
{
	if (!tile_active(i))
		return;
	switch (i) {
	case M_BACK: order(C_BACK, 0, NULL); break;
	case M_FORWARD: order(C_FORWARD, 0, NULL); break;
	case M_RELOAD: order(page.loading ? C_STOP : C_RELOAD, 0, NULL); break;
	case M_ADDRESS: open_keys(true); return;
	case M_HOME: order(C_HOME, 0, NULL); break;
	case M_MARKS: open_marks(); return;
	case M_YOUTUBE: order(C_YOUTUBE, 0, NULL); break;
	case M_LANGUAGE:                /* a German keyboard is likely then */
		dc_settings.german = dc_settings.keys_german = !dc_settings.german;
		order(C_LANGUAGE, 0, NULL);
		changed = unsaved = true;
		return;
	case M_LAYOUT: dc_settings.keys_german = !dc_settings.keys_german; changed = unsaved = true; return;        /* the menu stays */
	case M_LARGER: zoom_by(1); return;
	case M_SMALLER: zoom_by(-1); return;
	case M_SPEED: dc_settings.speed = (dc_settings.speed + 1) % DC_SPEEDS; changed = unsaved = true; return;
	case M_HELP: open_panel(HELP); return;
	case M_EDGE: dc_settings.edge = !dc_settings.edge; changed = unsaved = true; return;
	case M_ADS:
	case M_SCRIPT:
		if (i == M_ADS)
			dc_settings.ads = !dc_settings.ads;
		else
			dc_settings.script = !dc_settings.script;
		order(C_OPTIONS, 0, NULL);
		changed = unsaved = true;
		return;
	}
	close_panel();
}

static void draw_menu(int top)
{
	static const uint16_t symbols[M_COUNT] = { S_BACK, S_FORWARD, S_RELOAD, S_KEYBOARD, S_YOUTUBE, S_LARGER, S_HOME, S_MARKS,
						    S_LANGUAGE, S_LAYOUT, S_EDGE, S_SMALLER };
	const char *names[M_COUNT] = {
		T("Back", "Zurück"), T("Forward", "Vor"), page.loading ? T("Stop", "Anhalten") : T("Reload", "Neu laden"),
		T("Address", "Adresse"), "YouTube", T("Larger", "Größer"), T("Home", "Startseite"),
		T("Bookmarks", "Lesezeichen"), T("English", "Deutsch"), dc_settings.keys_german ? T("Keys: DE", "Tasten: DE") : T("Keys: US", "Tasten: US"),
		dc_settings.edge ? T("Edge: on", "Rand: an") : T("Edge: off", "Rand: aus"),
		T("Smaller", "Kleiner") };
	char percent[16], ads[48], speed[40];
	const int refused = dc_ads_count(false);

	ui_text(UI_BOLD, MARGIN, top + 16, UI_WHITE, page.title[0] ? page.title :
	     page.loading ? T("Loading ...", "Lädt ...") : T("No title", "Ohne Titel"), W - 2 * MARGIN - 110);
	sprintf(percent, "Zoom %d %%", dc_zoom());
	ui_text(UI_TEXT, W - MARGIN - ui_width(UI_TEXT, percent), top + 19, UI_GREY, percent, 0);
	ui_text(UI_TEXT, MARGIN, top + 46, UI_GREY, page.url, W - 2 * MARGIN);
	if (dc_settings.ads && refused > 0)
		sprintf(ads, T("Ad blocker: on (%d here)", "Werbeblocker: an (%d hier)"), refused);
	else
		strcpy(ads, dc_settings.ads ? T("Ad blocker: on", "Werbeblocker: an") : T("Ad blocker: off", "Werbeblocker: aus"));
	sprintf(speed, T("Pointer speed: %d of %d", "Zeigertempo: %d von %d"), dc_settings.speed + 1, DC_SPEEDS);
	for (int i = M_ADS; i < M_COUNT; i++) {
		int x, y;
		tile_box(i, &x, &y);
		ui_area(x, y + top, tile_w(i), tile_h(i), 8, i == menu_at ? UI_ACCENT : UI_TILE);
		ui_centred(UI_TEXT, x, tile_w(i), y + top + 9, UI_WHITE, i == M_ADS ? ads : i == M_SPEED ? speed :
			   i == M_HELP ? T("Controls", "Tastenbelegung") :
			   dc_settings.script ? T("JavaScript: on", "JavaScript: an") : T("JavaScript: off", "JavaScript: aus"));
	}
	for (int i = 0; i < M_ADS; i++) {
		int x, y;
		const bool on = tile_active(i);
		tile_box(i, &x, &y);
		y += top;
		ui_area(x, y, TILE_W, TILE_H, 10, i == menu_at ? (on ? UI_ACCENT : 0xff5a3a22) : on ? UI_TILE : DISABLED);
		ui_symbol(page.loading && i == M_RELOAD ? S_CLOSE : symbols[i], x + (TILE_W - 36) / 2, y + 12,
		       on ? UI_WHITE : 0xff556370);
		ui_centred(UI_TEXT, x, TILE_W, y + 56, on ? UI_WHITE : 0xff556370, names[i]);
	}
}

/* what the buttons do on a page */
static void draw_help(int top)
{
	const char *const lines[][2] = {
		{ T("D-pad", "Steuerkreuz"), T("to the next link or field, hold: scroll", "zum nächsten Link oder Feld, halten: rollen") },
		{ "Stick", T("move the pointer", "Zeiger bewegen") },
		{ "A", T("click", "klicken") },
		{ "B", T("back", "zurück") },
		{ "X", T("type: an address, or into the chosen field", "tippen: Adresse, oder in das gewählte Feld") },
		{ "Y", T("reload, or stop loading", "neu laden, oder Laden anhalten") },
		{ "L / R", T("a screen up / down", "einen Bildschirm hoch / runter") },
		{ "START", T("menu", "Menü") } };

	ui_text(UI_BOLD, MARGIN, top + 16, UI_WHITE, T("Controls", "Tastenbelegung"), 0);
	for (unsigned i = 0; i < sizeof(lines) / sizeof(*lines); i++) {
		const int y = top + 52 + i * 29;
		ui_area(MARGIN, y, 120, 25, 7, UI_TILE);
		ui_centred(UI_TEXT, MARGIN, 120, y + 4, UI_WHITE, lines[i][0]);
		ui_text(UI_TEXT, MARGIN + 136, y + 4, UI_WHITE, lines[i][1], W - 2 * MARGIN - 136);
	}
}

/* rows: two of tiles, two of two switches each */
static void menu_move(int dx, int dy)
{
	static int column;              /* to come back from the wide switches */
	int row = menu_at < M_ADS ? menu_at / ROW : 2 + (menu_at - M_ADS) / 2;

	if (row < 2)
		column = menu_at % ROW;
	else if (column / 3 != (menu_at - M_ADS) % 2)
		column = (menu_at - M_ADS) % 2 * 3 + 1;
	if (dx != 0)
		column = row < 2 ? (column + dx + ROW) % ROW : (column + 3) % ROW;
	row = (row + dy + 4) % 4;
	menu_at = row < 2 ? row * ROW + column : M_ADS + (row - 2) * 2 + column / 3;
	changed = true;
}

static int tile_under(void)
{
	const int top = H - PANEL;
	for (int i = 0; i < M_COUNT; i++) {
		int x, y;
		tile_box(i, &x, &y);
		if (px >= x && px < x + tile_w(i) && py >= y + top && py < y + top + tile_h(i))
			return i;
	}
	return -1;
}

/* -------------------------------------------------------------- bookmarks */

#define ROWS 5
#define ROW_H 42
#define ROWS_TOP 48
static int mark_at, mark_top;           /* 0: this page, then the bookmarks */
static int mark_delete = -1;            /* asked for once, the second time it goes */

static bool page_marked(void) { return dc_mark_find(page.url) >= 0; }

static void mark_move(int to)
{
	mark_at = clamp(to, 0, dc_marks());
	mark_top = clamp(mark_top, mark_at - ROWS + 1, mark_at);
	mark_top = clamp(mark_top, 0, clamp(dc_marks() + 1 - ROWS, 0, DC_MARKS));
	changed = true;
}

static void open_marks(void)
{
	mark_delete = -1;
	mark_top = 0;
	mark_move(dc_marks() > 0 ? 1 : 0);
	open_panel(MARKS);
}

static void mark_choose(void)
{
	char title[96], url[DC_MARK_URL];

	if (mark_at == 0)
		order(C_MARK, 0, NULL);
	else if (dc_mark_get(mark_at - 1, title, sizeof(title), url, sizeof(url)))
		order(C_OPEN, 0, strdup(url));
	close_panel();
}

static void mark_erase(void)
{
	if (mark_at == 0)
		return;
	if (mark_delete != mark_at) {
		mark_delete = mark_at;
	} else {
		dc_mark_remove(mark_at - 1);
		order(C_MARKS_SAVE, 0, NULL);
		mark_delete = -1;
		mark_move(mark_at);
	}
	changed = true;
}

static void draw_marks(int top)
{
	char title[96], url[DC_MARK_URL], number[16];

	ui_text(UI_BOLD, MARGIN, top + 16, UI_WHITE, T("Bookmarks", "Lesezeichen"), 0);
	sprintf(number, "%d / %d", dc_marks(), DC_MARKS);
	ui_text(UI_TEXT, W - MARGIN - ui_width(UI_TEXT, number), top + 19, UI_GREY, number, 0);
	for (int r = 0; r < ROWS; r++) {
		const int i = mark_top + r, y = top + ROWS_TOP + r * ROW_H;
		if (i > dc_marks())
			break;
		ui_area(MARGIN, y, W - 2 * MARGIN, ROW_H - 4, 8, i == mark_at ? UI_ACCENT : UI_TILE);
		if (i == 0) {
			const bool on = page_marked();
			ui_text(UI_TEXT, MARGIN + 12, y + 10, UI_WHITE, on ? T("Delete the bookmark of this page", "Lesezeichen dieser Seite löschen") :
				T("+  Add this page", "+  Diese Seite hinzufügen"), 0);
			if (!on)
				ui_text(UI_TEXT, MARGIN + 260, y + 10, i == mark_at ? 0xffffd9bf : UI_GREY, page.title, W - 2 * MARGIN - 272);
			continue;
		}
		if (!dc_mark_get(i - 1, title, sizeof(title), url, sizeof(url)))
			break;
		if (i == mark_delete) {
			ui_text(UI_TEXT, MARGIN + 12, y + 10, UI_WHITE, T("Delete? Once more X or the cross", "Löschen? Noch einmal X oder das Kreuz"), 0);
		} else {
			char *host = strstr(url, "://"), *end;
			host = host != NULL ? host + 3 : url;
			if (strncmp(host, "www.", 4) == 0)
				host += 4;
			if ((end = strchr(host, '/')) != NULL && end != host)
				*end = 0;
			ui_text(UI_TEXT, MARGIN + 12, y + 10, UI_WHITE, title, 350);
			ui_text(UI_TEXT, MARGIN + 376, y + 10, i == mark_at ? 0xffffd9bf : UI_GREY, host, 170);
		}
		ui_symbol(S_CLOSE, W - MARGIN - 38, y + 1, i == mark_delete ? UI_WHITE : 0x80ffffff);
	}
	if (dc_marks() + 1 > ROWS)
		ui_plain(W - 12, top + ROWS_TOP + (float)mark_top / (dc_marks() + 1) * ROWS * ROW_H, 4,
			 (float)ROWS / (dc_marks() + 1) * ROWS * ROW_H - 4, UI_ACCENT);
}

static bool marks_input(const struct dc_input *in, int dy)
{
	const int y = py - (H - PANEL + ROWS_TOP), old = mark_at;
	bool hit = in->pressed & CONT_A, erase = in->pressed & CONT_X;

	if (dy != 0)
		mark_move(mark_at + dy);
	if (in->pressed & DC_PAD_L)
		mark_move(mark_at - ROWS);
	if (in->pressed & DC_PAD_R)
		mark_move(mark_at + ROWS);
	if (in->wheel != 0) {
		mark_top = clamp(mark_top + in->wheel, 0, clamp(dc_marks() + 1 - ROWS, 0, DC_MARKS));
		mark_at = clamp(mark_at, mark_top, mark_top + ROWS - 1);
		changed = true;
	}
	if (!pointer_hidden && (in->moved || in->click || hit)) {
		const int r = y / ROW_H;
		const bool on = y >= 0 && r < ROWS && mark_top + r <= dc_marks() && px >= MARGIN && px < W - MARGIN;
		if (on) {
			mark_at = mark_top + r;
			hit |= in->click;
			if (hit && mark_at > 0 && px >= W - MARGIN - 42) {
				hit = false;
				erase = true;
			}
		} else if (in->click || hit) {
			hit = false;
			if (py < H - PANEL)
				close_panel();
		}
		changed = true;
	}
	if (mark_at != old)
		mark_delete = -1;
	if (erase)
		mark_erase();
	else if (hit)
		mark_choose();
	return true;
}

/* ------------------------------------------------- keyboard on the screen */

enum { K_SHIFT = 1, K_SYMBOLS, K_DOMAIN, K_DELETE, K_DONE };
struct cap { float x, w; int row, code; };
static struct cap caps[60];
static int cap_count, cap_at;
static bool shift, symbols, address;
static bool for_search;                 /* the line is for the search of YouTube, not an address */
static volatile bool ask_search;
static uint16_t line[256];              /* the address being typed */
static int line_len, line_at;
static bool line_fresh;                 /* the first letter replaces the old address */

#define KEY_H 38
#define KEY_TOP 58

static void build_caps(void)
{
	static const char *rows[3][4] = {
		{ "1234567890ß", "qwertzuiopü", "asdfghjklöä", "yxcvbnm,.-" },
		{ "1234567890-", "qwertyuiop'", "asdfghjkl:_", "zxcvbnm,.?" },
		{ "!\"§$%&/()=?", "€@[]{}\\|<>~", "+*#'`´^°_;:", "àéèêçñ£¥¿¡" },
	};
	const float unit = (W - 2 * MARGIN + 4) / 11.0f;

	cap_count = 0;
	for (int r = 0; r < 4; r++) {
		const char *s = rows[symbols ? 2 : dc_german ? 0 : 1][r];
		int c = 0;
		if (r == 3)
			caps[cap_count++] = (struct cap){ MARGIN + c++ * unit, unit - 4, r, K_SHIFT };
		while (*s) {
			int code = next_char(&s);
			if (shift && !symbols && code != 0xdf && ((code >= 'a' && code <= 'z') || code >= 0xe0))
				code -= 32;
			caps[cap_count++] = (struct cap){ MARGIN + c++ * unit, unit - 4, r, code };
		}
	}
	static const struct { uint8_t units, code; } last[] = {
		{ 1, K_SYMBOLS }, { 1, '/' }, { 1, ':' }, { 1, '@' }, { 3, ' ' }, { 1, K_DOMAIN }, { 1, K_DELETE }, { 2, K_DONE } };
	int c = 0;
	for (unsigned i = 0; i < sizeof(last) / sizeof(*last); c += last[i++].units)
		caps[cap_count++] = (struct cap){ MARGIN + c * unit, last[i].units * unit - 4, 4, last[i].code };
	changed = true;
}

static void open_keys(bool for_address)
{
	address = for_address;
	for_search = address && dc_yt_active();
	shift = symbols = false;
	build_caps();
	cap_at = 11;
	if (address) {
		const char *s = for_search ? dc_yt_words() : page.url;
		mutex_lock(&lock);
		for (line_len = 0; *s && line_len < 255;)
			line[line_len++] = next_char(&s);
		mutex_unlock(&lock);
		line_at = line_len;
		line_fresh = true;
	}
	open_panel(KEYS);
}

static void line_done(void)
{
	char *out = malloc(256 * 3 + 1), *o = out;

	if (out == NULL)
		return;
	for (int i = 0; i < line_len; i++) {
		unsigned c = line[i];
		if (c < 0x80) {
			*o++ = c;
		} else if (c < 0x800) {
			*o++ = 0xc0 | c >> 6;
			*o++ = 0x80 | (c & 0x3f);
		} else {
			*o++ = 0xe0 | c >> 12;
			*o++ = 0x80 | (c >> 6 & 0x3f);
			*o++ = 0x80 | (c & 0x3f);
		}
	}
	*o = 0;
	if (line_len > 0 && !for_search)
		order(C_OPEN, 0, out);
	else {
		if (line_len > 0)
			dc_yt_search(out);
		free(out);
	}
	close_panel();
}

/* a letter or a code of NetSurf, into the address or the page */
static void type(int code)
{
	changed = true;
	if (!address) {
		order(C_KEY, code, NULL);
		if (code == NS_KEY_CR)
			close_panel();
		return;
	}
	switch (code) {
	case NS_KEY_CR: line_done(); return;
	case NS_KEY_LEFT: line_at -= line_at > 0; break;
	case NS_KEY_RIGHT: line_at += line_at < line_len; break;
	case NS_KEY_LINE_START: line_at = 0; break;
	case NS_KEY_LINE_END: line_at = line_len; break;
	case NS_KEY_DELETE_RIGHT:
		if (line_at == line_len)
			break;
		line_at++;
		/* fall through */
	case NS_KEY_DELETE_LEFT:
		if (line_at > 0) {
			memmove(line + line_at - 1, line + line_at, (line_len - line_at) * sizeof(*line));
			line_len--;
			line_at--;
		}
		break;
	default:
		if (code < 32 || (code >= NS_KEY_DELETE_RIGHT && code <= NS_KEY_REDO))
			return;
		if (line_fresh)
			line_len = line_at = 0;
		if (line_len < 255) {
			memmove(line + line_at + 1, line + line_at, (line_len - line_at) * sizeof(*line));
			line[line_at++] = code;
			line_len++;
		}
	}
	line_fresh = false;
}

static void press_cap(int code)
{
	switch (code) {
	case K_SHIFT: shift = !shift; build_caps(); return;
	case K_SYMBOLS: symbols = !symbols; shift = false; build_caps(); return;
	case K_DELETE: type(NS_KEY_DELETE_LEFT); return;
	case K_DONE: type(NS_KEY_CR); return;
	case K_DOMAIN:
		for (const char *s = T(".com", ".de"); *s; s++)
			type(*s);
		return;
	}
	type(code);
	if (shift) {
		shift = false;
		build_caps();
	}
}

static void encode(char *o, unsigned c)
{
	if (c < 0x80) {
		o[0] = c;
		o[1] = 0;
	} else if (c < 0x800) {
		o[0] = 0xc0 | c >> 6;
		o[1] = 0x80 | (c & 0x3f);
		o[2] = 0;
	} else {
		o[0] = 0xe0 | c >> 12;
		o[1] = 0x80 | (c >> 6 & 0x3f);
		o[2] = 0x80 | (c & 0x3f);
		o[3] = 0;
	}
}

static void draw_keys(int top)
{
	if (address) {
		int from = 0, w = 0, x = MARGIN + 10;
		const int room = W - 2 * MARGIN - 20;
		ui_area(MARGIN, top + 14, W - 2 * MARGIN, 34, 8, 0xffffffff);
		for (int i = line_at - 1; i >= 0; i--)          /* the place of typing stays visible */
			if ((w += find(UI_TEXT, line[i])->advance) > room - 20) {
				from = i + 1;
				break;
			}
		if (line_fresh)         /* selected */
			ui_plain(x - 2, top + 20, room + 4, 22, 0xffffd9bf);
		for (int i = from; i <= line_len; i++) {
			if (i == line_at && !line_fresh)
				ui_plain(x, top + 20, 2, 22, UI_ACCENT);
			if (i == line_len)
				break;
			const struct glyph *g = find(UI_TEXT, line[i]);
			if (x + g->advance > MARGIN + 10 + room)
				break;
			part(x + g->dx, top + 22 + g->dy, g->w, g->h, g->x, g->y, g->w, g->h, 0xff102030);
			x += g->advance;
		}
	} else
		ui_text(UI_BOLD, MARGIN, top + 18, UI_WHITE, T("Type into the page", "Text in die Seite eingeben"), 0);

	for (int i = 0; i < cap_count; i++) {
		const struct cap *c = &caps[i];
		const int x = c->x, w = c->w, y = top + KEY_TOP + c->row * (KEY_H + 4);
		const bool special = c->code < 32 && c->code != ' ';
		char s[8];
		const char *name = s;
		ui_area(x, y, w, KEY_H, 7, i == cap_at ? UI_ACCENT : (c->code == K_SHIFT && shift) || (c->code == K_SYMBOLS && symbols) ?
		     0xff4d6478 : special ? 0xff1f2a35 : UI_TILE);
		switch (c->code) {
		case K_SHIFT: name = "⇧"; break;
		case K_SYMBOLS: name = symbols ? "abc" : "#+="; break;
		case K_DOMAIN: name = T(".com", ".de"); break;
		case K_DELETE: name = "⌫"; break;
		case K_DONE: name = for_search ? T("Search", "Suchen") : address ? T("Open", "Öffnen") : "Enter"; break;
		case ' ': name = T("Space", "Leertaste"); break;
		default: encode(s, c->code);
		}
		if (special || c->code == ' ')
			ui_centred(UI_TEXT, x, w, y + 10, UI_WHITE, name);
		else
			ui_centred(UI_BOLD, x, w, y + 8, UI_WHITE, name);
	}
}

static int cap_under(void)
{
	const int top = H - PANEL;
	for (int i = 0; i < cap_count; i++) {
		const int y = top + KEY_TOP + caps[i].row * (KEY_H + 4);
		if (px >= caps[i].x && px < caps[i].x + caps[i].w && py >= y && py < y + KEY_H)
			return i;
	}
	return -1;
}

static void move_cap(int dx, int dy)
{
	const struct cap *c = &caps[cap_at];
	const float middle = c->x + c->w / 2;
	int row = (c->row + dy + 5) % 5, best = cap_at;
	float distance = 1e9f;

	if (dx != 0) {
		best = cap_at + dx;
		if (best < 0 || best >= cap_count || caps[best].row != c->row) {        /* around */
			best = cap_at;
			while (best - dx >= 0 && best - dx < cap_count && caps[best - dx].row == c->row)
				best -= dx;
		}
	} else
		for (int i = 0; i < cap_count; i++) {
			float d = fabsf(caps[i].x + caps[i].w / 2 - middle);
			if (caps[i].row == row && d < distance) {
				distance = d;
				best = i;
			}
		}
	cap_at = best;
	changed = true;
}

/* ------------------------------------------------------------------ input */

static bool caret_wanted;       /* a click of the joypad may open the keyboard */
static uint64_t caret_until;

static bool page_input(const struct dc_input *in)
{
	const uint32_t dpad = CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT;
	static float speed;
	static int held;                /* pictures */
	int dx = 0, dy = 0;

	if (in->pressed & CONT_START || in->right) {
		menu_at = page.back ? M_BACK : M_ADDRESS;
		pointer_hidden = !in->right;
		open_panel(MENU);
		return true;
	}
	if (in->pressed & CONT_B)
		order(C_BACK, 0, NULL);
	if (in->pressed & CONT_X) {
		pointer_hidden = true;
		open_keys(!page.caret);
		return true;
	}
	if (in->pressed & CONT_Y)
		order(page.loading ? C_STOP : C_RELOAD, 0, NULL);
	if (in->pressed & DC_PAD_L)
		dy -= H - 40;
	if (in->pressed & DC_PAD_R)
		dy += H - 40;
	if (in->pressed & dpad) {       /* a push: the next link; held: scroll */
		held = 0;
		const uint32_t p = in->pressed;
		order(C_JUMP, p & CONT_DPAD_DOWN ? 2 : p & CONT_DPAD_UP ? -2 : p & CONT_DPAD_RIGHT ? 1 : -1, NULL);
	}
	if (in->pad & dpad && ++held > 18) {
		speed = speed < 6 ? 6 : speed < 22 ? speed + 0.3f : 22;
		dy += in->pad & CONT_DPAD_DOWN ? speed : in->pad & CONT_DPAD_UP ? -speed : 0;
		dx += in->pad & CONT_DPAD_RIGHT ? speed : in->pad & CONT_DPAD_LEFT ? -speed : 0;
	} else
		speed = 0;
	dy += in->wheel * 60;
	if (dx != 0 || dy != 0)
		scroll(dx, dy);
	/* a click into a text field: with a joypad alone the keyboard on the screen comes */
	if ((in->pressed & CONT_A || in->click) && !in->keyboard) {
		dc_ui_caret(false, 0);
		caret_wanted = true;
		caret_until = timer_ms_gettime64() + 1500;
	}
	if (caret_wanted && page.caret) {
		caret_wanted = false;
		pointer_hidden = !in->click;
		open_keys(false);
		return true;
	}
	if (caret_wanted && timer_ms_gettime64() > caret_until)
		caret_wanted = false;
	return false;
}

bool dc_ui_input(const struct dc_input *in)
{
	const uint32_t r = in->repeat;
	const int dx = r & CONT_DPAD_RIGHT ? 1 : r & CONT_DPAD_LEFT ? -1 : 0;
	const int dy = r & CONT_DPAD_DOWN ? 1 : r & CONT_DPAD_UP ? -1 : 0;
	bool hit = in->pressed & CONT_A;

	px = in->x;
	py = in->y;
	if (glyphs == NULL)
		return false;
	if (in->moved || in->click || (chosen.at.in_list && in->pressed & (CONT_A | CONT_B)))     /* the list closes */
		choose_none();
	if (in->moved || in->click)
		by_pad = false;
	else if (dx != 0 || dy != 0)
		by_pad = true;
	if (in->moved) {
		pointer_hidden = false;
		changed = true;
	}
	if (ask_search) {
		ask_search = false;
		pointer_hidden = by_pad;
		open_keys(true);
		return true;
	}
	if (mode == PAGE)
		return dc_yt_active() ? dc_yt_input(in, &pointer_hidden) : page_input(in);
	if (mode == HELP) {
		if (in->pressed & (CONT_A | CONT_B | CONT_START) || in->click || in->right)
			open_panel(MENU);
		return true;
	}
	if (in->pressed & (CONT_B | (mode != KEYS ? CONT_START : 0)) || in->right) {
		close_panel();
		return true;
	}
	if (dx != 0 || dy != 0)
		pointer_hidden = true;
	if (mode == MARKS)
		return marks_input(in, dy);
	if (!pointer_hidden && (in->moved || in->click || hit)) {
		int under = mode == MENU ? tile_under() : cap_under();
		if (under >= 0) {
			*(mode == MENU ? &menu_at : &cap_at) = under;
			hit |= in->click;
		} else if (in->click || hit) {
			if (py < H - PANEL)     /* beside the panel */
				close_panel();
			hit = false;
		}
		changed = true;
	}
	if (mode == MENU) {
		if (dx != 0 || dy != 0)
			menu_move(dx, dy);
		if (hit)
			choose(menu_at);
	} else if (mode == KEYS) {
		if (dx != 0 || dy != 0)
			move_cap(dx, dy);
		if (hit)
			press_cap(caps[cap_at].code);
		else if (r & CONT_X)
			type(NS_KEY_DELETE_LEFT);
		else if (in->pressed & CONT_Y)
			type(' ');
		else if (in->pressed & CONT_START)
			type(NS_KEY_CR);
		else if (in->pressed & DC_PAD_L)
			press_cap(K_SHIFT);
		else if (in->pressed & DC_PAD_R)
			press_cap(K_SYMBOLS);
	}
	return true;
}

/* code of the key -> letter: plain, with shift, with AltGr */
static int letter(int k, bool up, bool alt)
{
	static const uint16_t de[][4] = {
		{ KBD_KEY_1, '1', '!' }, { KBD_KEY_2, '2', '"', 0xb2 }, { KBD_KEY_3, '3', 0xa7, 0xb3 }, { KBD_KEY_4, '4', '$' },
		{ KBD_KEY_5, '5', '%' }, { KBD_KEY_6, '6', '&' }, { KBD_KEY_7, '7', '/', '{' }, { KBD_KEY_8, '8', '(', '[' },
		{ KBD_KEY_9, '9', ')', ']' }, { KBD_KEY_0, '0', '=', '}' }, { 0x2d, 0xdf, '?', '\\' }, { 0x2e, 0xb4, '`' },
		{ 0x2f, 0xfc, 0xdc }, { 0x30, '+', '*', '~' }, { 0x31, '#', '\'' }, { 0x32, '#', '\'' }, { 0x33, 0xf6, 0xd6 },
		{ 0x34, 0xe4, 0xc4 }, { 0x35, '^', 0xb0 }, { 0x36, ',', ';' }, { 0x37, '.', ':' }, { 0x38, '-', '_' },
		{ 0x64, '<', '>', '|' }, { KBD_KEY_Q, 'q', 'Q', '@' }, { KBD_KEY_E, 'e', 'E', 0x20ac },
		{ KBD_KEY_M, 'm', 'M', 0xb5 }, { KBD_KEY_Y, 'z', 'Z' }, { KBD_KEY_Z, 'y', 'Y' } };
	static const uint16_t us[][4] = {
		{ KBD_KEY_1, '1', '!' }, { KBD_KEY_2, '2', '@' }, { KBD_KEY_3, '3', '#' }, { KBD_KEY_4, '4', '$' },
		{ KBD_KEY_5, '5', '%' }, { KBD_KEY_6, '6', '^' }, { KBD_KEY_7, '7', '&' }, { KBD_KEY_8, '8', '*' },
		{ KBD_KEY_9, '9', '(' }, { KBD_KEY_0, '0', ')' }, { 0x2d, '-', '_' }, { 0x2e, '=', '+' }, { 0x2f, '[', '{' },
		{ 0x30, ']', '}' }, { 0x31, '\\', '|' }, { 0x32, '#', '~' }, { 0x33, ';', ':' }, { 0x34, '\'', '"' },
		{ 0x35, '`', '~' }, { 0x36, ',', '<' }, { 0x37, '.', '>' }, { 0x38, '/', '?' }, { 0x64, '\\', '|' } };
	static const char numbers[] = "/*-+\r1234567890.";
	const uint16_t (*t)[4] = dc_settings.keys_german ? de : us;
	const int n = dc_settings.keys_german ? sizeof(de) / sizeof(*de) : sizeof(us) / sizeof(*us);

	for (int i = 0; i < n; i++)
		if (t[i][0] == k)
			return t[i][alt && t[i][3] ? 3 : up ? 2 : 1];
	if (k >= KBD_KEY_A && k <= KBD_KEY_Z)
		return (up ? 'A' : 'a') + (k - KBD_KEY_A);
	if (k >= 0x54 && k < 0x54 + 16)
		return numbers[k - 0x54] == '.' && dc_settings.keys_german ? ',' : numbers[k - 0x54];
	return k == 0x2c ? ' ' : 0;
}

void dc_ui_ask_search(void) { ask_search = true; }

void dc_ui_key(int k, uint8_t mods, int region)
{
	const bool ctrl = mods & 0x11, up = mods & 0x22, alt = mods & 0x04;
	const bool altgr = mods & 0x40 || ((mods & 0x01) && alt);
	int code = 0;

	(void)region;
	if (glyphs == NULL)
		return;
	switch (k) {
	case 0x29:                                              /* Esc */
	case 0x3a:                                              /* F1 */
		if (mode == HELP)
			open_panel(MENU);
		else if (mode != PAGE)
			close_panel();
		else if (dc_yt_active())
			dc_yt_key(NS_KEY_ESCAPE);
		else {
			menu_at = page.back ? M_BACK : M_ADDRESS;
			pointer_hidden = true;
			open_panel(MENU);
		}
		return;
	case 0x3e: if (!dc_yt_active()) order(C_RELOAD, 0, NULL); return;             /* F5 */
	case 0x3f: open_keys(true); return;                     /* F6 */
	case 0x28: code = NS_KEY_CR; break;
	case 0x2a: code = NS_KEY_DELETE_LEFT; break;
	case 0x2b: code = up ? NS_KEY_SHIFT_TAB : NS_KEY_TAB; break;
	case 0x4a: code = ctrl ? NS_KEY_TEXT_START : NS_KEY_LINE_START; break;
	case 0x4b: code = NS_KEY_PAGE_UP; break;
	case 0x4c: code = NS_KEY_DELETE_RIGHT; break;
	case 0x4d: code = ctrl ? NS_KEY_TEXT_END : NS_KEY_LINE_END; break;
	case 0x4e: code = NS_KEY_PAGE_DOWN; break;
	case 0x4f: code = ctrl ? NS_KEY_WORD_RIGHT : NS_KEY_RIGHT; break;
	case 0x50: code = ctrl ? NS_KEY_WORD_LEFT : NS_KEY_LEFT; break;
	case 0x51: code = NS_KEY_DOWN; break;
	case 0x52: code = NS_KEY_UP; break;
	default:
		code = letter(k, up, altgr);
		if (ctrl && !altgr) {
			switch (code) {
			case 'l': open_keys(true); return;
			case 'b': if (!dc_yt_active()) open_marks(); return;
			case 'd': if (!dc_yt_active()) order(C_MARK, 0, NULL); return;
			case '+': case '=': case '-': case '0':
				if (!dc_yt_active())
					zoom_by(code == '0' ? 0 : code == '-' ? -1 : 1);
				return;
			case 'a': code = NS_KEY_SELECT_ALL; break;
			case 'c': code = NS_KEY_COPY_SELECTION; break;
			case 'v': code = NS_KEY_PASTE; break;
			case 'x': code = NS_KEY_CUT_SELECTION; break;
			case 'z': code = NS_KEY_UNDO; break;
			case 'y': code = NS_KEY_REDO; break;
			default: return;
			}
		}
	}
	if (code == 0)
		return;
	if (mode == PAGE && dc_yt_active()) {
		pointer_hidden = true;
		if (!dc_yt_key(code)) {         /* a letter: the search begins with it */
			open_keys(true);
			type(code);
		}
		return;
	}
	if (alt && !altgr && (code == NS_KEY_LEFT || code == NS_KEY_RIGHT)) {
		order(code == NS_KEY_LEFT ? C_BACK : C_FORWARD, 0, NULL);
		return;
	}
	if (mode == MENU) {
		pointer_hidden = true;
		if (code == NS_KEY_LEFT || code == NS_KEY_RIGHT)
			menu_move(code == NS_KEY_LEFT ? -1 : 1, 0);
		else if (code == NS_KEY_UP || code == NS_KEY_DOWN)
			menu_move(0, code == NS_KEY_UP ? -1 : 1);
		else if (code == NS_KEY_CR)
			choose(menu_at);
		changed = true;
	} else if (mode == HELP) {
		open_panel(MENU);
	} else if (mode == KEYS)
		type(code);
	else if (mode == MARKS) {
		pointer_hidden = true;
		const int old = mark_at;
		if (code == NS_KEY_UP || code == NS_KEY_DOWN)
			mark_move(mark_at + (code == NS_KEY_UP ? -1 : 1));
		else if (code == NS_KEY_PAGE_UP || code == NS_KEY_PAGE_DOWN)
			mark_move(mark_at + (code == NS_KEY_PAGE_UP ? -ROWS : ROWS));
		if (mark_at != old)
			mark_delete = -1;
		if (code == NS_KEY_CR)
			mark_choose();
		else if (code == NS_KEY_DELETE_RIGHT || code == NS_KEY_DELETE_LEFT)
			mark_erase();
	} else
		order(C_KEY, code, NULL);
}

/* ---------------------------------------------------------------- picture */

/* where the page is on the screen: x * scale + left, y * scale + top */
void dc_ui_view(float *scale, float *left, float *top)
{
	*scale = dc_settings.edge ? 0.925f : 1;
	*left = dc_settings.edge ? W * 0.0375f : 0;
	*top = dc_settings.edge ? H * 0.0375f : 0;
	if (drawn_mode == KEYS && !address && shown > 0) {      /* the text field above the keyboard */
		int up = (page.caret_y - page.top) * *scale + *top - (H - PANEL - 20);
		*top -= (int)(clamp(up, 0, PANEL) * shown);
	}
}

static bool moving(uint64_t now)
{
	static uint32_t step;
	const uint32_t s = now / 90;
	if ((mode == PAGE ? shown > 0 : shown < 1) || now - page.scroll_at - 900 < 200 || now - page.status_at - 1900 < 300)
		return true;            /* a panel moves or a notice goes away */
	if (!page.loading || s == step)
		return false;
	step = s;                       /* the ring turns, 11 pictures per second are enough */
	return true;
}

bool dc_ui_dirty(void)
{
	const uint64_t now = timer_ms_gettime64();
	return changed || moving(now) || (dc_yt_active() && dc_yt_dirty(now));
}

/* turns in steps of a quarter, drawn as four corners */
void ui_spinner(float x, float y, uint64_t now)
{
	static const uint8_t clockwise[4] = { 0, 1, 3, 2 };
	const struct glyph *g = find(UI_SYMBOL, S_SPINNER);
	const int turn = now / 90 % 4;
	pvr_vertex_t p = { .argb = UI_ACCENT, .z = z };

	for (int i = 0; i < 4; i++) {
		const int c = clockwise[(clockwise[i] + 4 - turn) % 4];
		p.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		p.x = x + (i & 1 ? 24 : 0);
		p.y = y + (i & 2 ? 24 : 0);
		p.u = (g->x + (c & 1 ? 24 : 0)) / (float)TEX;
		p.v = (g->y + (c & 2 ? 24 : 0)) / (float)TEX;
		pvr_prim(&p, sizeof(p));
	}
	z += 0.001f;
}

static void notice(uint64_t now)
{
	const bool busy = page.loading;
	const char *s = page.status;
	const int y = py > H - 120 ? MARGIN - 8 : H - MARGIN - 30;      /* not above what the pointer is on */
	int w;

	if (!busy && !(page.link && s[0]) && !(s[0] && now - page.status_at < 2000))
		return;
	w = ui_width(UI_TEXT, s);
	w = (w > 480 ? 480 : w) + 24 + (busy ? 30 : 0);
	ui_area(MARGIN - 8, y, w, 32, 10, 0xe0141c26);
	if (busy)
		ui_spinner(MARGIN, y + 4, now);
	ui_text(UI_TEXT, MARGIN + 4 + (busy ? 28 : 0), y + 7, UI_WHITE, s, 480);
}

void dc_ui_draw(int x, int y)
{
	const uint64_t now = timer_ms_gettime64();

	if (glyphs == NULL)
		return;
	changed = false;
	z = 2;
	ui_begin();
	mutex_lock(&lock);
	const bool yt = dc_yt_active();
	if (!yt && page.height > H && now - page.scroll_at < 1000 && mode == PAGE) {
		const int h = H * H / page.height < 24 ? 24 : H * H / page.height;
		ui_plain(W - 7, 0, 5, H, 0x30000000);
		ui_plain(W - 7, (float)(H - h) * page.top / (page.height - H), 5, h, 0xc0e85d04);
	}
	if (!yt && mode == PAGE && chosen.on) {
		float scale, left, up;
		dc_ui_view(&scale, &left, &up);
		const float x0 = chosen.at.x0 * scale + left - 3, y0 = chosen.at.y0 * scale + up - 3;
		const float x1 = chosen.at.x1 * scale + left + 3, y1 = chosen.at.y1 * scale + up + 3;
		for (int i = 0; i < 2; i++) {           /* seen on every colour */
			const float o = i == 0 ? 2 : 1, d = i == 0 ? 5 : 3;
			const uint32_t c = i == 0 ? 0xff141c26 : UI_ACCENT;
			ui_plain(x0 - o, y0 - o, x1 - x0 + 2 * o, d, c);
			ui_plain(x0 - o, y1 + o - d, x1 - x0 + 2 * o, d, c);
			ui_plain(x0 - o, y0 - o, d, y1 - y0 + 2 * o, c);
			ui_plain(x1 + o - d, y0 - o, d, y1 - y0 + 2 * o, c);
		}
	}
	if (yt)
		dc_yt_draw(now);
	else if (mode == PAGE)
		notice(now);
	shown += mode == PAGE ? -0.12f : 0.12f;
	shown = shown < 0 ? 0 : shown > 1 ? 1 : shown;
	if (shown > 0) {
		const float left = 1 - shown;
		const int top = H - PANEL + (int)(left * left * left * PANEL);
		ui_plain(0, 0, W, H, (uint32_t)(shown * 0x70) << 24);
		ui_plain(0, top, W, PANEL, PANEL_COLOUR);
		ui_plain(0, top, W, 3, UI_ACCENT);
		if (drawn_mode == MENU)
			draw_menu(top);
		else if (drawn_mode == MARKS)
			draw_marks(top);
		else if (drawn_mode == HELP)
			draw_help(top);
		else
			draw_keys(top);
		ui_text(UI_TEXT, MARGIN, top + PANEL - (drawn_mode == MENU ? 38 : 35), UI_GREY,
		     drawn_mode == MARKS ? T("A  Open     X  Delete     L/R  Page     B  Close",
					     "A  Öffnen     X  Löschen     L/R  Blättern     B  Schließen") : drawn_mode == HELP ?
		     T("B  Back to the menu", "B  Zurück zum Menü") : drawn_mode == MENU ?
		     T("A  Choose     B  Close", "A  Auswählen     B  Schließen") :
		     T("A Type  X Delete  Y Space  L Shift  R Symbols  START Done  B Close",
		       "A Tippen  X Löschen  Y Leer  L Groß  R Zeichen  START Fertig  B Zu"), W - 2 * MARGIN);
	}
	mutex_unlock(&lock);
	const bool hand = page.link && mode == PAGE && !yt;
	if (!pointer_hidden && (!yt || mode != PAGE || dc_yt_pointer()))
		ui_symbol(hand ? S_HAND : S_ARROW, x - (hand ? 13 : 3), y - 3, UI_WHITE);
}

bool dc_ui_init(void)
{
	FILE *f = fopen("/cd/res/ui.bin", "rb");
	uint32_t head[2];
	void *part;
	const int step = 16384;

	if (dc_german)
		order(C_LANGUAGE, 0, NULL);
	if (f != NULL)                  /* the buffer is small, with it this takes four seconds */
		setvbuf(f, NULL, _IONBF, 0);
	if (f == NULL || fread(head, 1, 8, f) != 8 || memcmp(head, "DCUI", 4) != 0) {
		printf("[DC] no /cd/res/ui.bin\n");
		return false;
	}
	glyph_count = head[1];
	struct glyph *g = malloc(glyph_count * sizeof(*g));
	tex = pvr_mem_malloc(TEX * TEX * 2);
	part = memalign(32, step);
	if (g != NULL && tex != NULL && part != NULL && fread(g, sizeof(*g), glyph_count, f) == (size_t)glyph_count) {
		fseek(f, (8 + glyph_count * sizeof(*g) + 31) & ~31, SEEK_SET);
		int at = 0;
		while (at < TEX * TEX * 2 && fread(part, 1, step, f) == (size_t)step) {
			pvr_txr_load(part, (uint8_t *)tex + at, step);
			at += step;
		}
		if (at == TEX * TEX * 2)
			glyphs = g;
	}
	free(part);
	fclose(f);
	return glyphs != NULL;
}
