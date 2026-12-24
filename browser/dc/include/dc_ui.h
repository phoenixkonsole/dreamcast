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

/* surface_dc.c: wakes the thread of NetSurf */
void dc_wake(void);

/* gui.c */
struct browser_window;
struct browser_window *dc_gui_window(void);
void dc_gui_scroll(int x, int y);

#endif
