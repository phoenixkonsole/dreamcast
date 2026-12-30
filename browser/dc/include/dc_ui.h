/*
 * Between the surface (surface_dc.c), the interface (ui_dc.c) and NetSurf (gui.c).
 * (c) 2026 Pascal Papara, GPL v2.
 *
 * Two threads: the one of the interface reads the devices and draws a picture
 * per vblank, also while NetSurf is busy with a page. It sends commands, the
 * thread of NetSurf carries them out in dc_ui_commands().
 */
#ifndef DC_UI_H
#define DC_UI_H

#include <stdbool.h>
#include <stdint.h>

/* ---- thread of the interface */
#define DC_PAD_L (1u << 30)     /* triggers, beside the buttons CONT_ */
#define DC_PAD_R (1u << 31)

struct dc_input {
	uint32_t pad, pressed;          /* buttons of all joypads, now and new */
	uint32_t repeat;                /* new or held for a while */
	bool click, right;              /* new clicks of the mouse */
	bool keyboard;                  /* there is one */
	int wheel;
	bool moved;
	int x, y;                       /* pointer */
};

bool dc_ui_init(void);
/* true: the interface uses the input, the page must not see clicks */
bool dc_ui_input(const struct dc_input *in);
void dc_ui_key(int key, uint8_t mods, int region);
bool dc_ui_dirty(void);                 /* something changed or moves */
void dc_ui_view(float *scale, float *left, float *top);
void dc_ui_draw(int x, int y);          /* inside of PVR_LIST_TR_POLY */

/* ---- thread of NetSurf */
bool dc_ui_commands(void);              /* true if there were any */
void dc_ui_title(const char *text);
void dc_ui_url(const char *text);
void dc_ui_status(const char *text);
void dc_ui_loading(bool on);
void dc_ui_link(bool on);               /* the pointer is on a link */
void dc_ui_caret(bool on, int bottom);   /* a text field of the page has the focus */
void dc_ui_extent(int top, int height);
void dc_ui_history(bool back, bool forward);

/* surface_dc.c: wakes the thread of NetSurf; waits for that, at most so many ms */
void dc_wake(void);
void dc_pointer(float x, float y);       /* puts it there, on the screen */
void dc_wait(int ms);

/* ---- main_dc.c: settings, on the first memory card */
#define DC_SPEEDS 5
struct dc_settings { bool german, keys_german, edge, ads, script; uint8_t zoom, speed; };
extern struct dc_settings dc_settings;
#define dc_german dc_settings.german
#define T(en, de) (dc_german ? (de) : (en))
void dc_settings_save(void);
void dc_options(void);                  /* settings for NetSurf, in its thread */
void dc_language(void);                 /* texts of NetSurf and pages, after a change */

extern bool dc_report;                  /* a test disc: tell what happens */

/* ---- ads_dc.c: the ad blocker */
void dc_ads_load(void);
bool dc_ads_refuse(const char *url, const char *page);  /* true: page must not load url */
int dc_ads_count(bool restart);

/* ---- store_dc.c: the memory card, bookmarks and cookies */
#define DC_MARKS 50
#define DC_MARK_URL 512
int dc_card_read(const char *name, void *data, size_t size);
bool dc_card_write(const char *name, const char *what, const void *data, size_t size);
void dc_store_load(void);               /* before NetSurf starts */
void dc_store_soon(void);               /* a page is loaded, there may be new cookies */
void dc_store_tick(void);               /* now and then, in the thread of NetSurf */
int dc_cookies_forget(void);
int dc_marks(void);
bool dc_mark_get(int i, char *title, size_t title_size, char *url, size_t url_size);
int dc_mark_find(const char *url);
bool dc_mark_add(const char *url, const char *title);
void dc_mark_remove(int i);
bool dc_marks_save(void);

/* ---- font_dc.c: the zoom of pages, dc_settings.zoom is a step of it */
#define DC_ZOOMS 5
int dc_zoom(void);                      /* per cent */
void dc_zoom_use(void);                 /* in the thread of NetSurf, pages need a new layout then */

/* ---- sound_dc.c: sounds of pages. In the thread of NetSurf only. */
int dc_sound_play(const uint8_t *data, size_t size, int volume, bool loop, int from, int *length);
int dc_sound_at(int number);
void dc_sound_set(int number, int volume, bool loop);
void dc_sound_end(void);
void dc_sound_log(void);

/* ---- yt_dc.c: YouTube. The first one returns when the person leaves it. */
bool dc_media(const char *url, const char *title, int *pos, int *length);
void js_media_done(int pos, int length, bool ended);     /* ns_js.c */
void dc_play(const char *url);           /* the same soon, not from inside of a script */
void dc_youtube(const char *text);      /* words, or "=" and the number of a video */
bool dc_yt_active(void);
bool dc_yt_input(const struct dc_input *in, bool *hide_pointer);
bool dc_yt_key(int code);
bool dc_yt_dirty(uint64_t now);
bool dc_yt_pointer(void);
void dc_yt_back(void);
void dc_yt_draw(uint64_t now);
void dc_yt_search(const char *words);
const char *dc_yt_words(void);
void dc_ui_ask_search(void);
void dc_ui_changed(void);
bool dc_navigate(const char *url);      /* true: a link to YouTube, it opens there */

/* ---- drawing with letters and symbols, between ui_begin() and another texture */
enum { UI_TEXT, UI_BOLD, UI_SYMBOL };
enum { S_BACK = 0x100, S_FORWARD, S_RELOAD, S_KEYBOARD, S_HOME, S_EDGE, S_NETWORK, S_LAYOUT, S_CLOSE, S_LENS, S_PLAY,
       S_YOUTUBE, S_LANGUAGE, S_SMALLER, S_LARGER, S_MARKS, S_DISC = 0x110, S_PLAIN, S_SPINNER, S_ARROW = 0x120, S_HAND };
#define UI_ACCENT 0xffe85d04
#define UI_TILE 0xff263340
#define UI_WHITE 0xffffffff
#define UI_GREY 0xff9fb0c0
void ui_begin(void);
void ui_part_of(float x, float y, float w, float h, float u, float v, float uw, float vh, int tw, int th);
void ui_plain(float x, float y, float w, float h, uint32_t colour);
void ui_symbol(int code, float x, float y, uint32_t colour);
void ui_area(float x, float y, float w, float h, int r, uint32_t colour);
int ui_width(int font, const char *s);
float ui_text(int font, float x, float y, uint32_t colour, const char *s, int max);
void ui_centred(int font, float x, float w, float y, uint32_t colour, const char *s);
void ui_spinner(float x, float y, uint64_t now);

/* gui.c */
struct browser_window;
struct browser_window *dc_gui_window(void);
void dc_gui_scroll(int x, int y);
void dc_gui_scrolled(int *x, int *y);

/* ---- jump_dc.c: from link to link with the D-pad */
struct dc_box { int x0, y0, x1, y1; bool in_list; };
bool dc_jump(struct browser_window *bw, int dx, int dy, const struct dc_box *screen, int *x, int *y, struct dc_box *at);
bool dc_jump_close(struct browser_window *bw);

#endif
