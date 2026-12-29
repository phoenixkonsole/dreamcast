/*
 * libnsfb surface for the Dreamcast: picture through the PowerVR, input from
 * controller, mouse and keyboard.
 *
 * (c) 2026 Pascal Papara. MIT license, as libnsfb.
 *
 * NetSurf draws into main memory, where reading back is fast. Only the changed
 * rectangle goes to a texture. Pointer, menu and keyboard are polygons above it
 * (ui_dc.c): moving them redraws nothing of the page.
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
#include <dc/vblank.h>
#include <kos/sem.h>

#include "dc_ui.h"
#include "libnsfb.h"
#include "libnsfb_plot.h"
#include "libnsfb_event.h"
#include "nsfb.h"
#include "surface.h"
#include "plot.h"

#define TEX_W 1024
#define TEX_H 512

static pvr_ptr_t page_tex;
static volatile bool ready, need_frame;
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
	dc_wake();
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

/* ---------------------------------------------------------------- devices */

static struct { uint8_t key, mods, region; } typed[32];         /* filled by an interrupt */
static volatile unsigned t_in, t_out;

static void on_key(maple_device_t *dev, kbd_key_t key, key_state_t state, kbd_mods_t mods, kbd_leds_t leds, void *ud)
{
	(void)leds; (void)ud;
	if (state.is_down && t_in - t_out < 32) {
		typed[t_in % 32].key = key;
		typed[t_in % 32].mods = mods.raw;
		typed[t_in % 32].region = kbd_get_state(dev)->region;
		t_in++;
	}
}

static float axis(int v)
{
	static const float speeds[DC_SPEEDS] = { 3.5f, 6, 9, 12.5f, 17 };
	float f = v / 127.0f;
	if (f > -0.12f && f < 0.12f)
		return 0;
	return f * fabsf(f) * speeds[dc_settings.speed];        /* slow near the middle, pixels per frame at the edge */
}

/* the page learns where the pointer is */
static void tell_place(nsfb_t *nsfb, float at_x, float at_y)
{
	nsfb_event_t e = { .type = NSFB_EVENT_MOVE_ABSOLUTE };
	float scale, left, top;

	dc_ui_view(&scale, &left, &top);
	int x = (at_x - left) / scale, y = (at_y - top) / scale;
	e.value.vector.x = x < 0 ? 0 : x >= nsfb->width ? nsfb->width - 1 : x;
	e.value.vector.y = y < 0 ? 0 : y >= nsfb->height ? nsfb->height - 1 : y;
	push(e);
}

static volatile bool sent;              /* by the D-pad, see dc_pointer() */
static volatile float sent_x, sent_y;

void dc_pointer(float x, float y)
{
	int old = irq_disable();
	sent_x = x;
	sent_y = y;
	sent = true;
	irq_restore(old);
}

/* once per picture */
static void poll_devices(nsfb_t *nsfb)
{
	static uint32_t pad_before, mouse_before;
	static int held;
	static bool down;               /* the page has got a click and waits for the end of it */
	struct dc_input in = { 0 };
	uint32_t buttons = 0;
	float dx = 0, dy = 0;

	for (; t_out != t_in; t_out++)
		dc_ui_key(typed[t_out % 32].key, typed[t_out % 32].mods, typed[t_out % 32].region);

	MAPLE_FOREACH_BEGIN(MAPLE_FUNC_CONTROLLER, cont_state_t, st)
		in.pad |= st->buttons;
		if (st->ltrig > 100) in.pad |= DC_PAD_L;
		if (st->rtrig > 100) in.pad |= DC_PAD_R;
		dx += axis(st->joyx);
		dy += axis(st->joyy);
	MAPLE_FOREACH_END()
	MAPLE_FOREACH_BEGIN(MAPLE_FUNC_MOUSE, mouse_state_t, st)
		buttons |= st->buttons;
		dx += st->dx;
		dy += st->dy;
		in.wheel += st->dz;
	MAPLE_FOREACH_END()

	in.moved = dx != 0 || dy != 0;
	if (in.moved) {
		px += dx;
		py += dy;
		px = px < 0 ? 0 : px > nsfb->width - 1 ? nsfb->width - 1 : px;
		py = py < 0 ? 0 : py > nsfb->height - 1 ? nsfb->height - 1 : py;
	}
	int old = irq_disable();
	const bool jump = sent;
	if (jump) {
		px = sent_x;
		py = sent_y;
		sent = false;
	}
	irq_restore(old);
	held = in.pad && in.pad == pad_before ? held + 1 : 0;
	in.pressed = in.pad & ~pad_before;
	in.repeat = in.pressed | (held > 20 && held % 5 == 0 ? in.pad : 0);
	in.click = buttons & ~mouse_before & MOUSE_LEFTBUTTON;
	in.right = buttons & ~mouse_before & MOUSE_RIGHTBUTTON;
	in.keyboard = maple_enum_type(0, MAPLE_FUNC_KEYBOARD) != NULL;
	in.x = px;
	in.y = py;
	pad_before = in.pad;
	mouse_before = buttons;

	const bool taken = dc_ui_input(&in);
	if ((in.moved && (!taken || down)) || jump)
		tell_place(nsfb, in.x, in.y);
	if (!taken && !down && (in.click || in.pressed & CONT_A)) {
		push_key(true, NSFB_KEY_MOUSE_1);
		down = true;
	} else if (down && !(buttons & MOUSE_LEFTBUTTON) && !(in.pad & CONT_A)) {
		push_key(false, NSFB_KEY_MOUSE_1);
		down = false;
	}
}

/* ---------------------------------------------------------------- picture */

static void draw(nsfb_t *nsfb)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	pvr_vertex_t v = { .argb = 0xffffffff, .z = 1 };
	float scale, left, top;

	dc_ui_view(&scale, &left, &top);

	pvr_wait_ready();
	pvr_scene_begin();
	pvr_list_begin(PVR_LIST_OP_POLY);
	if (dc_yt_active()) {
		dc_yt_back();
		goto above;
	}
	pvr_poly_cxt_txr(&cxt, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, TEX_W, TEX_H, page_tex,
			 scale == 1 ? PVR_FILTER_NONE : PVR_FILTER_BILINEAR);
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	for (int i = 0; i < 4; i++) {
		v.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		v.u = i & 1 ? (float)nsfb->width / TEX_W : 0;
		v.v = i & 2 ? (float)nsfb->height / TEX_H : 0;
		v.x = left + (i & 1 ? nsfb->width * scale : 0);
		v.y = top + (i & 2 ? nsfb->height * scale : 0);
		pvr_prim(&v, sizeof(v));
	}
above:
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY);
	dc_ui_draw(px, py);
	pvr_list_finish();
	pvr_scene_finish();
	frames++;
}

static semaphore_t vblank = SEM_INITIALIZER(0), work = SEM_INITIALIZER(0);

static void on_vblank(uint32_t code, void *data)
{
	(void)code; (void)data;
	if (sem_count(&vblank) <= 0)          /* -1: a thread waits */
		sem_signal(&vblank);
}

void dc_wake(void)
{
	if (sem_count(&work) <= 0)          /* -1: a thread waits */
		sem_signal(&work);
}

void dc_wait(int ms)
{
	sem_wait_timed(&work, ms);
}

static kthread_t *picture;
static vblhnd_t *vblank_handle;

/* Goes on while NetSurf reads or lays out a page: the pointer never stands still. */
static void *picture_thread(void *arg)
{
	nsfb_t *nsfb = arg;

	while (ready) {
		sem_wait(&vblank);
		poll_devices(nsfb);
		if (need_frame || dc_ui_dirty()) {
			need_frame = false;
			draw(nsfb);
		}
	}
	return NULL;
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
		.opb_sizes = { PVR_BINSIZE_8, PVR_BINSIZE_0, PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_0 },
		.vertex_buf_size = 256 * 1024, .autosort_disabled = 1, .opb_overflow_count = 3 };

	nsfb->linelen = nsfb->width * 2;
	nsfb->ptr = memalign(32, nsfb->linelen * nsfb->height);
	if (nsfb->ptr == NULL || pvr_init(&params) < 0)
		return -1;
	memset(nsfb->ptr, 0xff, nsfb->linelen * nsfb->height);
	page_tex = pvr_mem_malloc(TEX_W * TEX_H * 2);
	if (page_tex == NULL)
		return -1;
	dc_ui_init();
	px = nsfb->width / 2;
	py = nsfb->height / 2;
	kbd_set_event_handler(on_key, NULL);
	ready = need_frame = true;
	const kthread_attr_t attr = { .stack_size = 32 * 1024, .prio = PRIO_DEFAULT - 2, .label = "picture" };
	picture = thd_create_ex(&attr, picture_thread, nsfb);
	vblank_handle = vblank_handler_add(on_vblank, NULL);
	return 0;
}

static int dc_finalise(nsfb_t *nsfb)
{
	kbd_set_event_handler(NULL, NULL);
	ready = false;
	thd_join(picture, NULL);
	vblank_handler_remove(vblank_handle);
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

static uint64_t busy_since;     /* NetSurf carries out commands of the interface */
static uint32_t busy_time, busy_count;
extern bool dc_report;          /* main_dc.c */

uint64_t dc_alive;             /* NetSurf last asked for input then, see main() */

/* every five seconds: what the page takes, see scripts/test-browser.sh. Not in
 * a thread of its own: output of two threads at once crashes. */
static void report(void)
{
	static uint64_t next;
	uint64_t now = timer_ms_gettime64();

	dc_alive = now;

	if (dc_report && now >= next) {
		struct mallinfo m = mallinfo();
		dc_sound_log();
		printf("[DC] heap used %d top %d, %lu frames, vram free %u\n", (int)m.uordblks, (int)m.arena,
		       (unsigned long)frames, (unsigned)pvr_mem_available());
		if (busy_count > 0)
			printf("[DC] %lu commands, %.1f ms each\n", (unsigned long)busy_count, busy_time / 1000.0 / busy_count);
		busy_time = busy_count = 0;
		next = now + 5000;
	}
}

static bool dc_input(nsfb_t *nsfb, nsfb_event_t *event, int timeout)
{
	const uint64_t end = timer_ms_gettime64() + (timeout > 0 ? timeout : 0);

	(void)nsfb;
	if (busy_since != 0) {
		busy_time += timer_us_gettime64() - busy_since;
		busy_count++;
		busy_since = 0;
	}
	report();
	for (;;) {
		if (pop(event))
			return true;
		dc_store_tick();
		const uint64_t start = timer_us_gettime64();
		if (dc_ui_commands()) {
			busy_since = start;
			break;          /* NetSurf redraws, then comes back */
		}
		const uint64_t now = timer_ms_gettime64();
		if (timeout >= 0 && now >= end)
			break;
		sem_wait_timed(&work, timeout < 0 || end - now > 1000 ? 1000 : end - now);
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
