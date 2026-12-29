/*
 * The D-pad goes from link to link: finds the next link, field or button of the
 * page in a direction. (c) 2026 Pascal Papara, GPL v2.
 *
 * All in the thread of NetSurf. Coordinates are those of the page.
 */
#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>

#include "utils/nsurl.h"
#include "netsurf/browser_window.h"
#include "netsurf/content.h"
#include "content/hlcache.h"
#include "desktop/browser_private.h"
#include "desktop/scrollbar.h"
#include "css/utils.h"
#include "html/private.h"
#include "html/html.h"
#include "html/html_save.h"
#include "html/box.h"
#include "html/box_inspect.h"
#include "html/form_internal.h"

#include "dc_ui.h"

struct target {
	struct dc_box at;
	const void *what;               /* the link or field, the same for all boxes of it */
	html_content *html;
	int left, top;                  /* of its page, and the place to click */
	int x, y;
	bool refused;
};

static struct {
	struct target *list;
	int count, room;
	struct dc_box screen;
} found;

static html_content *page_of(struct browser_window *bw)
{
	struct hlcache_handle *h = bw->current_content;

	if (h == NULL || content_get_type(h) != CONTENT_HTML ||
	    (content_get_status(h) != CONTENT_STATUS_READY && content_get_status(h) != CONTENT_STATUS_DONE))
		return NULL;
	html_content *html = (html_content *)hlcache_handle_get_content(h);
	return html->layout != NULL ? html : NULL;
}

static bool hand(const struct box *box)
{
	lwc_string **urls = NULL;

	return box != NULL && box->style != NULL && css_computed_cursor(box->style, &urls) == CSS_CURSOR_POINTER;
}

/* the page shows the hand from here on, the sign of something to click made by a script */
static bool own_hand(const struct box *box)
{
	const struct box *p = box->parent;

	while (p != NULL && p->style == NULL)
		p = p->parent;
	return box->node != NULL && hand(box) && !hand(p);
}

/* what a click there would hit */
static const void *hit(html_content *html, int x, int y)
{
	struct box *box = html->layout, *next;
	int bx = 0, by = 0;
	const void *what = NULL;

	while ((next = box_at_point(&html->unit_len_ctx, box, x, y, &bx, &by)) != NULL) {
		box = next;
		if (box->style != NULL && css_computed_visibility(box->style) == CSS_VISIBILITY_HIDDEN)
			continue;
		if (box->href != NULL)
			what = box->href;
		if (box->gadget != NULL)
			what = box->gadget;
		else if (what == NULL && own_hand(box))
			what = box->node;
	}
	return what;
}

static void add(html_content *html, struct box *box, const void *what, int left, int top)
{
	struct target t = { .what = what, .html = html, .left = left, .top = top };
	int x, y;

	box_coords(box, &x, &y);
	t.at.x0 = left + x - box->border[LEFT].width;
	t.at.y0 = top + y - box->border[TOP].width;
	t.at.x1 = left + x + box->padding[LEFT] + box->width + box->padding[RIGHT] + box->border[RIGHT].width;
	t.at.y1 = top + y + box->padding[TOP] + box->height + box->padding[BOTTOM] + box->border[BOTTOM].width;
	if (t.at.x1 - t.at.x0 < 3 || t.at.y1 - t.at.y0 < 3)
		return;
	/* only what one sees at least half of */
	const int mx = (t.at.x0 + t.at.x1) / 2, my = (t.at.y0 + t.at.y1) / 2;
	if (mx < found.screen.x0 || mx >= found.screen.x1 || my < found.screen.y0 + 4 || my >= found.screen.y1 - 4)
		return;
	/* the words of a link are one, its next lines nothing new */
	for (int i = found.count - 1; i >= 0 && i >= found.count - 8; i--) {
		struct target *o = &found.list[i];
		if (o->what != what)
			continue;
		if (t.at.y0 < o->at.y1 && t.at.y1 > o->at.y0) {
			if (t.at.x0 < o->at.x0) o->at.x0 = t.at.x0;
			if (t.at.y0 < o->at.y0) o->at.y0 = t.at.y0;
			if (t.at.x1 > o->at.x1) o->at.x1 = t.at.x1;
			if (t.at.y1 > o->at.y1) o->at.y1 = t.at.y1;
		}
		return;
	}
	t.x = mx;
	t.y = my;
	if (found.count == found.room) {
		const int room = found.room ? found.room * 2 : 64;
		struct target *l = room > 4096 ? NULL : realloc(found.list, room * sizeof(*l));
		if (l == NULL)
			return;
		found.list = l;
		found.room = room;
	}
	found.list[found.count++] = t;
}

static void collect(struct browser_window *bw, int left, int top);

static void walk(html_content *html, int left, int top)
{
	struct box *box = html->layout;

	while (box != NULL) {
		if (box->iframe != NULL) {
			int x, y;
			box_coords(box, &x, &y);
			collect(box->iframe, left + x, top + y);
		} else if (box->gadget != NULL) {
			if (box->gadget->type != GADGET_HIDDEN && !box->gadget->disabled)
				add(html, box, box->gadget, left, top);
		} else if (box->href != NULL) {
			if (box->type != BOX_INLINE && box->type != BOX_INLINE_END && box->type != BOX_INLINE_CONTAINER)
				add(html, box, box->href, left, top);
		} else if (box->type != BOX_INLINE && own_hand(box))
			add(html, box, box->node, left, top);
		if (box->children != NULL && box->gadget == NULL) {
			box = box->children;
			continue;
		}
		while (box != NULL && box->next == NULL)
			box = box->parent;
		if (box != NULL)
			box = box->next;
	}
}

static void collect(struct browser_window *bw, int left, int top)
{
	const struct dc_box before = found.screen;

	if (bw->parent != NULL) {       /* a frame shows only a part of its page */
		struct dc_box *s = &found.screen;
		if (s->x0 < left) s->x0 = left;
		if (s->y0 < top - 4) s->y0 = top - 4;
		if (s->x1 > left + bw->width) s->x1 = left + bw->width;
		if (s->y1 > top + bw->height + 4) s->y1 = top + bw->height + 4;
	}
	left -= scrollbar_get_offset(bw->scroll_x);
	top -= scrollbar_get_offset(bw->scroll_y);
	if (bw->children != NULL) {
		for (int i = 0; i < bw->rows * bw->cols; i++)
			collect(&bw->children[i], left + bw->children[i].x, top + bw->children[i].y);
	} else {
		html_content *html = page_of(bw);
		if (html != NULL)
			walk(html, left, top);
	}
	found.screen = before;
}

static int gap(int a0, int a1, int b0, int b1)
{
	return b0 >= a1 ? b0 - a1 : a0 >= b1 ? a0 - b1 : 0;
}

/* an open list of a form takes the D-pad for itself */
static bool step_in_list(html_content *html, int dy, int *x, int *y, struct dc_box *at)
{
	struct form_control *c = html->visible_select_menu;
	int bx, by, w, h, row;

	box_coords(c->box, &bx, &by);
	bx -= c->box->border[LEFT].width;
	by += c->box->height + c->box->border[BOTTOM].width + c->box->padding[BOTTOM] + c->box->padding[TOP];
	form_select_get_dimensions(c, &w, &h);
	const int to = form_select_step(c, *x >= bx && *x < bx + w ? *y - by : -1, dy, &row);
	*x = bx + 12;
	*y = by + to;
	*at = (struct dc_box){ bx, *y - row / 2, bx + w, *y + row / 2, true };
	return true;
}

/* X, Y: the pointer; AT: what it was sent to before, or empty; SCREEN: the part one sees */
bool dc_jump(struct browser_window *bw, int dx, int dy, const struct dc_box *screen, int *x, int *y, struct dc_box *at)
{
	html_content *html = page_of(bw);
	int best, cost;

	if (html != NULL && html->visible_select_menu != NULL)
		return dy != 0 && step_in_list(html, dy, x, y, at);
	found.count = 0;
	found.screen = *screen;
	collect(bw, 0, 0);

	struct dc_box from = { *x, *y, *x + 1, *y + 1, false };
	const void *here = NULL;
	for (int i = 0; i < found.count; i++) {
		const struct dc_box *b = &found.list[i].at;
		if (*x >= b->x0 && *x < b->x1 && *y >= b->y0 && *y < b->y1) {
			from = *b;
			here = found.list[i].what;
		}
	}
next:
	best = -1;
	cost = INT_MAX;
	for (int i = 0; i < found.count; i++) {
		const struct dc_box *b = &found.list[i].at;
		int far, side;
		if (found.list[i].what == here || found.list[i].refused)
			continue;
		if (dy != 0) {
			const int a = (from.y0 + from.y1) / 2, m = (b->y0 + b->y1) / 2;
			/* not one of the same line */
			if ((m - a) * dy <= 0 || (dy > 0 ? b->y1 <= from.y1 : b->y0 >= from.y0) ||
			    (b->y0 < a && b->y1 > a && m - a < 8 && a - m < 8))
				continue;
			far = gap(from.y0, from.y1, b->y0, b->y1);
			side = gap(from.x0, from.x1, b->x0, b->x1) * 2 + abs(b->x0 - from.x0) / 8;
		} else {
			const int a = (from.x0 + from.x1) / 2, m = (b->x0 + b->x1) / 2;
			if ((m - a) * dx <= 0)
				continue;
			far = gap(from.x0, from.x1, b->x0, b->x1);
			side = gap(from.y0, from.y1, b->y0, b->y1);
			if (side > 60)          /* another row */
				continue;
			side = side * 6 + abs(b->y0 + b->y1 - from.y0 - from.y1) / 4;
		}
		if (far + side < cost) {
			cost = far + side;
			best = i;
		}
	}
	if (best < 0)
		return false;
	/* covered, or cut off by its parent: slow to find out, so only for the best */
	const struct target *t = &found.list[best];
	if (hit(t->html, t->x - t->left, t->y - t->top) != t->what) {
		found.list[best].refused = true;
		goto next;
	}
	*at = found.list[best].at;
	*x = t->x;
	*y = t->y;
	return true;
}

/* true: there was an open list, now it is closed */
bool dc_jump_close(struct browser_window *bw)
{
	html_content *html = page_of(bw);
	int x, y, w, h;

	if (html == NULL || html->visible_select_menu == NULL)
		return false;
	struct box *box = html->visible_select_menu->box;
	box_coords(box, &x, &y);
	form_select_get_dimensions(html->visible_select_menu, &w, &h);
	html->visible_select_menu = NULL;
	content_request_redraw(bw->current_content, x - box->border[LEFT].width, y + box->height + box->border[BOTTOM].width +
			       box->padding[BOTTOM] + box->padding[TOP], w, h);
	return true;
}
