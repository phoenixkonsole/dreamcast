/*
 * libnsfb surface for the Dreamcast: picture through the PowerVR, input from
 * controller, mouse and keyboard.
 *
 * (c) 2026 Pascal Papara. MIT license, as libnsfb.
 *
 * NetSurf draws into main memory, where reading back is fast. Only the changed
 * rectangle goes to a texture. The pointer is a polygon of its own: moving it
 * redraws nothing of the page.
 */
#include <stdbool.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kos.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/mouse.h>

#include "libnsfb.h"
#include "libnsfb_plot.h"
#include "libnsfb_event.h"
#include "nsfb.h"
#include "surface.h"
#include "plot.h"

#define TEX_W 1024
#define TEX_H 512
#define POINTER 16

static pvr_ptr_t page_tex, pointer_tex;
static bool ready, need_frame;
static uint32_t frames;
static float px, py;            /* pointer, in pixels */

/* ------------------------------------------------------------ event queue */

#define QUEUE 64                /* power of two; filled by the maple interrupt too */
static nsfb_event_t queue[QUEUE];
static volatile unsigned q_in, q_out;

static void push(nsfb_event_t e)
{
	int old = irq_disable();
	if (q_in - q_out < QUEUE)
		queue[q_in++ % QUEUE] = e;
	irq_restore(old);
}

static void push_key(bool down, enum nsfb_key_code_e code)
{
	nsfb_event_t e = { .type = down ? NSFB_EVENT_KEY_DOWN : NSFB_EVENT_KEY_UP };
	e.value.keycode = code;
	push(e);
}

static bool pop(nsfb_event_t *e)
{
	bool got = false;
	int old = irq_disable();
	if (q_in != q_out) {
		*e = queue[q_out++ % QUEUE];
		got = true;
	}
	irq_restore(old);
	return got;
}

/* --------------------------------------------------------------- keyboard */

/* from KBD_KEY_ENTER on, positions of a US keyboard */
static const uint16_t keys[] = {
	NSFB_KEY_RETURN, NSFB_KEY_ESCAPE, NSFB_KEY_BACKSPACE, NSFB_KEY_TAB, NSFB_KEY_SPACE, NSFB_KEY_MINUS,
	NSFB_KEY_EQUALS, NSFB_KEY_LEFTBRACKET, NSFB_KEY_RIGHTBRACKET, NSFB_KEY_BACKSLASH, NSFB_KEY_HASH,
	NSFB_KEY_SEMICOLON, NSFB_KEY_QUOTE, NSFB_KEY_BACKQUOTE, NSFB_KEY_COMMA, NSFB_KEY_PERIOD, NSFB_KEY_SLASH,
	NSFB_KEY_CAPSLOCK, NSFB_KEY_F1, NSFB_KEY_F2, NSFB_KEY_F3, NSFB_KEY_F4, NSFB_KEY_F5, NSFB_KEY_F6,
	NSFB_KEY_F7, NSFB_KEY_F8, NSFB_KEY_F9, NSFB_KEY_F10, NSFB_KEY_F11, NSFB_KEY_F12, NSFB_KEY_PRINT,
	NSFB_KEY_SCROLLOCK, NSFB_KEY_PAUSE, NSFB_KEY_INSERT, NSFB_KEY_HOME, NSFB_KEY_PAGEUP, NSFB_KEY_DELETE,
	NSFB_KEY_END, NSFB_KEY_PAGEDOWN, NSFB_KEY_RIGHT, NSFB_KEY_LEFT, NSFB_KEY_DOWN, NSFB_KEY_UP,
	NSFB_KEY_NUMLOCK, NSFB_KEY_KP_DIVIDE, NSFB_KEY_KP_MULTIPLY, NSFB_KEY_KP_MINUS, NSFB_KEY_KP_PLUS,
	NSFB_KEY_KP_ENTER, NSFB_KEY_KP1, NSFB_KEY_KP2, NSFB_KEY_KP3, NSFB_KEY_KP4, NSFB_KEY_KP5, NSFB_KEY_KP6,
	NSFB_KEY_KP7, NSFB_KEY_KP8, NSFB_KEY_KP9, NSFB_KEY_KP0, NSFB_KEY_KP_PERIOD,
};

static enum nsfb_key_code_e keycode(unsigned k)
{
	if (k >= KBD_KEY_A && k <= KBD_KEY_Z)
		return NSFB_KEY_a + (k - KBD_KEY_A);
	if (k >= KBD_KEY_1 && k <= KBD_KEY_9)
		return NSFB_KEY_1 + (k - KBD_KEY_1);
	if (k == KBD_KEY_0)
		return NSFB_KEY_0;
	if (k >= KBD_KEY_ENTER && k - KBD_KEY_ENTER < sizeof(keys) / sizeof(keys[0]))
		return keys[k - KBD_KEY_ENTER];
	return NSFB_KEY_UNKNOWN;
}

static void on_key(maple_device_t *dev, kbd_key_t key, key_state_t state, kbd_mods_t mods, kbd_leds_t leds, void *ud)
{
	static const uint16_t mod_keys[8] = { NSFB_KEY_LCTRL, NSFB_KEY_LSHIFT, NSFB_KEY_LALT, NSFB_KEY_LSUPER,
		NSFB_KEY_RCTRL, NSFB_KEY_RSHIFT, NSFB_KEY_RALT, NSFB_KEY_RSUPER };
	static uint8_t before;
	enum nsfb_key_code_e code = keycode(key);

	(void)dev; (void)leds; (void)ud;
	for (int i = 0; i < 8; i++)
		if ((before ^ mods.raw) & (1 << i))
			push_key(mods.raw & (1 << i), mod_keys[i]);
	before = mods.raw;
	if (code != NSFB_KEY_UNKNOWN)
		push_key(state.is_down, code);
}

/* --------------------------------------------------- controller and mouse */

static const struct { uint32_t pad; uint16_t key; bool repeat; } pad_keys[] = {
	{ CONT_A, NSFB_KEY_MOUSE_1, false },
	{ CONT_DPAD_UP, NSFB_KEY_UP, true },
	{ CONT_DPAD_DOWN, NSFB_KEY_DOWN, true },
	{ CONT_DPAD_LEFT, NSFB_KEY_LEFT, true },
	{ CONT_DPAD_RIGHT, NSFB_KEY_RIGHT, true },
};

static float axis(int v)
{
	float f = v / 127.0f;
	if (f > -0.12f && f < 0.12f)
		return 0;
	return f * fabsf(f) * 9.0f;     /* slow near the middle, 9 pixels per frame at the edge */
}

/* once per picture */
static void poll_devices(nsfb_t *nsfb)
{
	static uint32_t pad_before, mouse_before;
	static int held;
	uint32_t pad = 0, buttons = 0;
	float dx = 0, dy = 0;
	int wheel = 0;

	MAPLE_FOREACH_BEGIN(MAPLE_FUNC_CONTROLLER, cont_state_t, st)
		pad |= st->buttons;
		if (st->ltrig > 100) pad |= 1u << 30;
		if (st->rtrig > 100) pad |= 1u << 31;
		dx += axis(st->joyx);
		dy += axis(st->joyy);
	MAPLE_FOREACH_END()
	MAPLE_FOREACH_BEGIN(MAPLE_FUNC_MOUSE, mouse_state_t, st)
		buttons |= st->buttons;
		dx += st->dx;
		dy += st->dy;
		wheel += st->dz;
	MAPLE_FOREACH_END()

	if (dx != 0 || dy != 0) {
		nsfb_event_t e = { .type = NSFB_EVENT_MOVE_ABSOLUTE };
		px += dx;
		py += dy;
		px = px < 0 ? 0 : px > nsfb->width - 1 ? nsfb->width - 1 : px;
		py = py < 0 ? 0 : py > nsfb->height - 1 ? nsfb->height - 1 : py;
		e.value.vector.x = px;
		e.value.vector.y = py;
		push(e);
		need_frame = true;
	}

	held = pad && pad == pad_before ? held + 1 : 0;
	for (unsigned i = 0; i < sizeof(pad_keys) / sizeof(pad_keys[0]); i++) {
		bool now = pad & pad_keys[i].pad, old = pad_before & pad_keys[i].pad;
		if (now != old)
			push_key(now, pad_keys[i].key);
		else if (now && pad_keys[i].repeat && held > 20 && held % 4 == 0)
			push_key(true, pad_keys[i].key);
	}
	for (int i = 0; i < 2; i++)     /* triggers: a page up or down */
		if ((pad & ~pad_before) & (1u << (30 + i))) {
			push_key(true, i ? NSFB_KEY_PAGEDOWN : NSFB_KEY_PAGEUP);
			push_key(false, i ? NSFB_KEY_PAGEDOWN : NSFB_KEY_PAGEUP);
		}
	pad_before = pad;

	if ((buttons ^ mouse_before) & MOUSE_LEFTBUTTON)
		push_key(buttons & MOUSE_LEFTBUTTON, NSFB_KEY_MOUSE_1);
	if ((buttons ^ mouse_before) & MOUSE_RIGHTBUTTON)
		push_key(buttons & MOUSE_RIGHTBUTTON, NSFB_KEY_MOUSE_3);
	mouse_before = buttons;
	for (; wheel < 0; wheel++) {
		push_key(true, NSFB_KEY_MOUSE_4);
		push_key(false, NSFB_KEY_MOUSE_4);
	}
	for (; wheel > 0; wheel--) {
		push_key(true, NSFB_KEY_MOUSE_5);
		push_key(false, NSFB_KEY_MOUSE_5);
	}
}

/* ---------------------------------------------------------------- picture */

static void make_pointer(void)
{
	static const char *art[POINTER] = {
		"X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X", "X......X", "X.......X", "X........X",
		"X.....XXXXX", "X..X..X", "X.X X..X", "XX  X..X", "X    X..X", "     XXX" };
	static uint16_t img[POINTER * POINTER] __attribute__((aligned(32)));

	for (int y = 0; y < POINTER; y++)
		for (int x = 0; x < (int)strlen(art[y]); x++)
			img[y * POINTER + x] = art[y][x] == 'X' ? 0x8000 : art[y][x] == '.' ? 0xffff : 0;
	pvr_txr_load(img, pointer_tex, sizeof(img));
}

static void quad(pvr_list_t list, uint32_t format, pvr_ptr_t tex, int tw, int th, float x, float y, float w, float h,
		 float z)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	pvr_vertex_t v = { .argb = 0xffffffff, .z = z };

	pvr_poly_cxt_txr(&cxt, list, format, tw, th, tex, PVR_FILTER_NONE);
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	for (int i = 0; i < 4; i++) {
		v.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		v.x = x + (i & 1 ? w : 0);
		v.y = y + (i & 2 ? h : 0);
		v.u = i & 1 ? w / tw : 0;
		v.v = i & 2 ? h / th : 0;
		pvr_prim(&v, sizeof(v));
	}
}

static void draw(nsfb_t *nsfb)
{
	pvr_wait_ready();
	pvr_scene_begin();
	pvr_list_begin(PVR_LIST_OP_POLY);
	quad(PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, page_tex, TEX_W, TEX_H, 0, 0, nsfb->width,
	     nsfb->height, 1);
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_PT_POLY);
	quad(PVR_LIST_PT_POLY, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED, pointer_tex, POINTER, POINTER, (int)px,
	     (int)py, POINTER, POINTER, 2);
	pvr_list_finish();
	pvr_scene_finish();
	need_frame = false;
	frames++;
}

/* ---------------------------------------------------------------- surface */

static int dc_defaults(nsfb_t *nsfb)
{
	nsfb->width = 640;
	nsfb->height = 480;
	nsfb->format = NSFB_FMT_RGB565;
	select_plotters(nsfb);
	return 0;
}

static int dc_geometry(nsfb_t *nsfb, int width, int height, enum nsfb_format_e format)
{
	(void)format;
	if (nsfb->ptr != NULL)
		return -1;
	if (width > 0 && width <= 640)
		nsfb->width = width & ~15;      /* lines in whole store queues */
	if (height > 0 && height <= 480)
		nsfb->height = height;
	nsfb->format = NSFB_FMT_RGB565;
	select_plotters(nsfb);
	nsfb->linelen = nsfb->width * 2;
	return 0;
}

static int dc_initialise(nsfb_t *nsfb)
{
	static const pvr_init_params_t params = {
		{ PVR_BINSIZE_8, PVR_BINSIZE_0, PVR_BINSIZE_0, PVR_BINSIZE_0, PVR_BINSIZE_8 },
		64 * 1024, 0, 0, 0, 0 };

	nsfb->linelen = nsfb->width * 2;
	nsfb->ptr = memalign(32, nsfb->linelen * nsfb->height);
	if (nsfb->ptr == NULL || pvr_init(&params) < 0)
		return -1;
	memset(nsfb->ptr, 0xff, nsfb->linelen * nsfb->height);
	page_tex = pvr_mem_malloc(TEX_W * TEX_H * 2);
	pointer_tex = pvr_mem_malloc(POINTER * POINTER * 2);
	if (page_tex == NULL || pointer_tex == NULL)
		return -1;
	make_pointer();
	px = nsfb->width / 2;
	py = nsfb->height / 2;
	kbd_set_event_handler(on_key, NULL);
	ready = need_frame = true;
	return 0;
}

static int dc_finalise(nsfb_t *nsfb)
{
	kbd_set_event_handler(NULL, NULL);
	ready = false;
	pvr_shutdown();
	free(nsfb->ptr);
	nsfb->ptr = NULL;
	return 0;
}

static int dc_claim(nsfb_t *nsfb, nsfb_bbox_t *box)
{
	(void)nsfb; (void)box;
	return 0;
}

static int dc_update(nsfb_t *nsfb, nsfb_bbox_t *box)
{
	int x0 = box->x0 < 0 ? 0 : box->x0 & ~15, x1 = (box->x1 + 15) & ~15;
	int y0 = box->y0 < 0 ? 0 : box->y0, y1 = box->y1 > nsfb->height ? nsfb->height : box->y1;

	if (x1 > nsfb->width)
		x1 = nsfb->width;
	if (!ready || x0 >= x1)
		return 0;
	for (int y = y0; y < y1; y++)
		pvr_txr_load(nsfb->ptr + y * nsfb->linelen + x0 * 2, (uint8_t *)page_tex + (y * TEX_W + x0) * 2,
			     (x1 - x0) * 2);
	need_frame = true;
	return 0;
}

static int dc_cursor(nsfb_t *nsfb, struct nsfb_cursor_s *cursor)
{
	(void)nsfb; (void)cursor;       /* see draw() */
	return 0;
}

extern bool dc_report;          /* main_dc.c */

/* every five seconds: what the page takes, see scripts/test-browser.sh. Not in
 * a thread of its own: output of two threads at once crashes. */
static void report(void)
{
	static uint64_t next;
	uint64_t now = timer_ms_gettime64();

	if (dc_report && now >= next) {
		struct mallinfo m = mallinfo();
		printf("[DC] heap used %d top %d, %lu frames, vram free %u\n", (int)m.uordblks, (int)m.arena,
		       (unsigned long)frames, (unsigned)pvr_mem_available());
		next = now + 5000;
	}
}

static bool dc_input(nsfb_t *nsfb, nsfb_event_t *event, int timeout)
{
	static uint32_t last_vbl;
	uint64_t end = timer_ms_gettime64() + (timeout > 0 ? timeout : 0);
	pvr_stats_t stats;

	report();
	for (;;) {
		pvr_get_stats(&stats);
		if (stats.vbl_count != last_vbl) {
			last_vbl = stats.vbl_count;
			poll_devices(nsfb);
			if (need_frame)
				draw(nsfb);
		}
		if (pop(event))
			return true;
		if (timeout >= 0 && timer_ms_gettime64() >= end)
			break;
		thd_sleep(2);           /* the network runs meanwhile */
	}
	event->type = NSFB_EVENT_CONTROL;
	event->value.controlcode = NSFB_CONTROL_TIMEOUT;
	return true;
}

const nsfb_surface_rtns_t dc_rtns = {
	.defaults = dc_defaults,
	.initialise = dc_initialise,
	.finalise = dc_finalise,
	.input = dc_input,
	.claim = dc_claim,
	.update = dc_update,
	.cursor = dc_cursor,
	.geometry = dc_geometry,
};

NSFB_SURFACE_DEF(dc, NSFB_SURFACE_LINUX, &dc_rtns)
