/*
 * JavaScript for NetSurf on the Dreamcast: the document for QuickJS.
 * (c) 2026 Pascal Papara, GPL v2 (as NetSurf)
 *
 * What is called often or needs much memory is here, the rest of the web's
 * interfaces is in prelude.js, which comes as byte code.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <limits.h>
#include <nsutils/time.h>

#include "utils/config.h"
#include "utils/utils.h"
#include "utils/corestrings.h"
#include "utils/log.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/libdom.h"
#include "netsurf/inttypes.h"
#include "netsurf/content.h"
#include "netsurf/browser_window.h"
#include "netsurf/misc.h"
#include "netsurf/window.h"
#include "content/content.h"
#include "content/content_protected.h"
#include "content/fetch.h"
#include "content/urldb.h"
#include "css/utils.h"
#include "css/select.h"
#include "css/hints.h"
#include "desktop/gui_internal.h"
#include "desktop/browser_private.h"
#include "desktop/textarea.h"
#include "desktop/scrollbar.h"
#include "utils/useragent.h"
#include "utils/utf8.h"
#include "desktop/browser_history.h"
#include "javascript/content.h"
#include "netsurf/keypress.h"
#include "html/html.h"
#include "html/private.h"
#include "html/box.h"
#include "html/box_construct.h"
#include "html/box_inspect.h"
#include "html/form_internal.h"
#include "html/interaction.h"
#include "javascript/js.h"

/* the nodes themselves: walking the tree is what scripts do most */
#include "html/html_element.h"

#include <math.h>
#include "netsurf/bitmap.h"
#include "netsurf/content_type.h"
#include "content/hlcache.h"
#include "canvas.h"
#ifndef M_PI
#define M_PI 3.14159265358979f
#endif

#ifdef __DREAMCAST__
#include <malloc.h>
#include <unistd.h>
#include "dc_ui.h"
#include "font_dc.h"
#define TELL dc_report          /* test discs say what the scripts say */
#elif defined(JS_DEBUG)
#define TELL true
#else
#define TELL false
#endif

#include "engine.h"
#include "ns_js.h"
#include "prelude.h"

#ifdef __DREAMCAST__
#define MEMORY_LIMIT (4 * 1024 * 1024)
#else
#define MEMORY_LIMIT (32 * 1024 * 1024)
#endif
#define STACK_LIMIT (96 * 1024)
#define FETCH_LIMIT (1024 * 1024)
#define RAW(n) ((struct dom_node_internal *)(n))

struct jsheap {
	int timeout;    /* seconds */
};

struct timer {
	struct timer *next;
	struct jsthread *t;
	int id;
	int every;      /* ms, -1: once */
	JSValue f;
};

struct request {
	struct request *next;
	struct jsthread *t;
	struct fetch *fetch;
	nsurl *url;
	JSValue done;
	char *head;
	size_t head_size;
	char *data;
	size_t size, room;
	int hops;
	char *method_body;      /* what is posted, or NULL */
	char **headers;
	bool foreign;
	bool hidden;            /* the page does not see the answer */
};

struct drawing;
struct picture;

struct jsthread {
	JSRuntime *rt;
	JSContext *ctx;
	struct jsheap *heap;
	struct browser_window *bw;
	html_content *c;
	bool closed;
	int depth;
	uint64_t deadline;

	/* node -> object */
	dom_node **nodes;
	JSValue *objects;
	unsigned room, used, sweep_at;

	JSValue protos[DOM_HTML_ELEMENT_TYPE__COUNT];
	JSValue proto_text, proto_comment, proto_document, proto_fragment, proto_node, proto_list;
	JSValue proto_for, fire;

	/* events somebody listens to */
	JSAtom wants[64];
	int n_wants;

	struct timer *timers;
	int timer_id;
	struct request *requests;
	dom_node *submit;       /* the form a script sends */
	dom_node *over;         /* where the pointer is */
	int seen[4];            /* the view when it was drawn last */

	/* ns_canvas.c */
	JSValue proto_draw[3];
	struct drawing *drawings;
	struct picture *pictures;
	int pixels;

	bool sounds;            /* has started some */
	uint64_t touched;       /* the person did something */
};

static JSClassID node_class, map_class;

static JSValue js_wrap(struct jsthread *t, dom_node *n);
static void changed(struct jsthread *t, dom_node *n, int what);
static void canvases_show(struct jsthread *t);

/******************************************************************************
 * Running
 ******************************************************************************/

static uint64_t now_ms(void)
{
	uint64_t ms;
	nsu_getmonotonic_ms(&ms);
	return ms;
}

static int js_interrupt(JSRuntime *rt, void *pw)
{
	struct jsthread *t = pw;
	return t->closed || now_ms() > t->deadline;
}

static void js_report(struct jsthread *t)
{
	JSValue e = JS_GetException(t->ctx);
	const char *s = JS_ToCString(t->ctx, e);

	NSLOG(netsurf, WARNING, "script: %s", s != NULL ? s : "?");
	if (TELL) {
		printf("JS: %s\n", s != NULL ? s : "?");
		if (JS_IsObject(e)) {
			JSValue v = JS_GetPropertyStr(t->ctx, e, "stack");
			const char *c = JS_ToCString(t->ctx, v);
			printf("%s", c != NULL ? c : "");
			JS_FreeCString(t->ctx, c);
			JS_FreeValue(t->ctx, v);
		}
	}
	JS_FreeCString(t->ctx, s);
	JS_FreeValue(t->ctx, e);
}

static void js_enter(struct jsthread *t)
{
	if (t->depth++ == 0) {
		t->deadline = now_ms() + t->heap->timeout * 1000;
		JS_UpdateStackTop(t->rt);
	}
}

static void js_leave(struct jsthread *t)
{
	JSContext *c;
	int r;

	if (t->depth == 1) {
		while (!t->closed && (r = JS_ExecutePendingJob(t->rt, &c)) != 0) {
			if (r < 0)
				js_report(t);
		}
		if (!t->closed && t->drawings != NULL)
			canvases_show(t);
	}
	t->depth--;
}

/* takes F's result */
static void js_done(struct jsthread *t, JSValue r)
{
	if (JS_IsException(r))
		js_report(t);
	else
		JS_FreeValue(t->ctx, r);
	js_leave(t);
}

/******************************************************************************
 * Values and nodes
 ******************************************************************************/

static inline struct jsthread *js_thread(JSContext *ctx)
{
	return JS_GetContextOpaque(ctx);
}

static dom_node *js_node(JSContext *ctx, JSValueConst v)
{
	return JS_GetOpaque2(ctx, v, node_class);
}

static inline dom_node *js_node_opt(JSValueConst v)
{
	return JS_GetOpaque(v, node_class);
}

static JSValue js_str(JSContext *ctx, dom_string *s)
{
	if (s == NULL)
		return JS_NewStringLen(ctx, "", 0);
	return JS_NewStringLen(ctx, dom_string_data(s), dom_string_byte_length(s));
}

/* and drops the reference; NULL for no string */
static JSValue js_str_null(JSContext *ctx, dom_string *s)
{
	JSValue v;
	if (s == NULL)
		return JS_NULL;
	v = js_str(ctx, s);
	dom_string_unref(s);
	return v;
}

static dom_string *js_dom_str(JSContext *ctx, JSValueConst v)
{
	size_t n;
	const char *s = JS_ToCStringLen(ctx, &n, v);
	dom_string *d = NULL;

	if (s == NULL)
		return NULL;
	if (dom_string_create((const uint8_t *)s, n, &d) != DOM_NO_ERR)
		JS_ThrowOutOfMemory(ctx);
	JS_FreeCString(ctx, s);
	return d;
}

static dom_string *js_lower_str(JSContext *ctx, JSValueConst v)
{
	dom_string *s = js_dom_str(ctx, v), *l = NULL;
	const char *p;

	if (s == NULL)
		return NULL;
	for (p = dom_string_data(s); *p != 0; p++)
		if (*p >= 'A' && *p <= 'Z')
			break;
	if (*p == 0)
		return s;
	dom_string_tolower(s, true, &l);
	dom_string_unref(s);
	return l;
}

static JSValue js_dom_error(JSContext *ctx, dom_exception e)
{
	return JS_ThrowTypeError(ctx, "DOM exception %d", (int)e);
}

static inline unsigned node_hash(const dom_node *n)
{
	return ((uintptr_t)n >> 3) * 2654435761u;
}

static void nodes_put(struct jsthread *t, dom_node *n, JSValue v)
{
	unsigned i = (node_hash(n) >> 7) & (t->room - 1);
	while (t->nodes[i] != NULL)
		i = (i + 1) & (t->room - 1);
	t->nodes[i] = n;
	t->objects[i] = v;
	t->used++;
}

/* new table; objects that nobody has and that carry nothing go */
static bool nodes_grow(struct jsthread *t)
{
	dom_node **old = t->nodes;
	JSValue *objects = t->objects;
	unsigned i, room = t->room, keep = 0;

	for (i = 0; i < room; i++)
		if (old[i] != NULL && js_engine_only_ref(objects[i])) {
			dom_node *n = old[i];
			JS_SetOpaque(objects[i], NULL);
			JS_FreeValue(t->ctx, objects[i]);
			old[i] = NULL;
			dom_node_unref(n);
		} else if (old[i] != NULL) {
			keep++;
		}
	for (t->room = 256; t->room < keep * 3; t->room *= 2)
		;
	t->nodes = calloc(t->room, sizeof(*t->nodes));
	t->objects = malloc(t->room * sizeof(*t->objects));
	if (t->nodes == NULL || t->objects == NULL) {
		free(t->nodes);
		free(t->objects);
		t->nodes = old;         /* has free places again, if not many */
		t->objects = objects;
		t->room = room;
		t->used = keep;
		return false;
	}
	t->used = 0;
	for (i = 0; i < room; i++)
		if (old[i] != NULL)
			nodes_put(t, old[i], objects[i]);
	free(old);
	free(objects);
	return true;
}

static JSValue js_wrap(struct jsthread *t, dom_node *n)
{
	JSContext *ctx = t->ctx;
	JSValue v, proto;
	unsigned i;

	if (n == NULL)
		return JS_NULL;
	if (t->room != 0) {
		for (i = (node_hash(n) >> 7) & (t->room - 1); t->nodes[i] != NULL;
		     i = (i + 1) & (t->room - 1))
			if (t->nodes[i] == n)
				return JS_DupValue(ctx, t->objects[i]);
	}
	if (t->used * 3 >= t->room * 2 && !nodes_grow(t) &&
	    t->used + 8 >= t->room)
		return JS_ThrowOutOfMemory(ctx);

	switch (RAW(n)->type) {
	case DOM_ELEMENT_NODE: {
		dom_html_element_type type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
		dom_html_element_get_tag_type(n, &type);
		if (type >= DOM_HTML_ELEMENT_TYPE__COUNT)
			type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
		if (type != DOM_HTML_ELEMENT_TYPE__UNKNOWN &&
		    !JS_IsUndefined(t->protos[type])) {
			proto = t->protos[type];
		} else {
			JSValue name = js_str(ctx, RAW(n)->name);
			proto = JS_Call(ctx, t->proto_for, JS_UNDEFINED, 1, &name);
			JS_FreeValue(ctx, name);
			if (JS_IsException(proto))
				return proto;
			if (type != DOM_HTML_ELEMENT_TYPE__UNKNOWN)
				t->protos[type] = proto;
			else
				JS_FreeValue(ctx, proto);       /* prelude.js has it, too */
		}
		break;
	}
	case DOM_TEXT_NODE:
	case DOM_CDATA_SECTION_NODE:
		proto = t->proto_text;
		break;
	case DOM_COMMENT_NODE:
		proto = t->proto_comment;
		break;
	case DOM_DOCUMENT_NODE:
		proto = t->proto_document;
		break;
	case DOM_DOCUMENT_FRAGMENT_NODE:
		proto = t->proto_fragment;
		break;
	default:
		proto = t->proto_node;
	}
	v = JS_NewObjectProtoClass(ctx, proto, node_class);
	if (JS_IsException(v))
		return v;
	JS_SetOpaque(v, dom_node_ref(n));
	nodes_put(t, n, JS_DupValue(ctx, v));
	return v;
}

/* and drops the reference to N */
static JSValue js_wrap_unref(struct jsthread *t, dom_node *n)
{
	JSValue v = js_wrap(t, n);
	if (n != NULL)
		dom_node_unref(n);
	return v;
}

static bool in_document(struct jsthread *t, dom_node *n)
{
	struct dom_node_internal *p = RAW(n), *doc = RAW(t->c->document);
	while (p != NULL && p != doc)
		p = p->parent;
	return p != NULL;
}

static void changed(struct jsthread *t, dom_node *n, int what)
{
	if (t->c->select_ctx != NULL && in_document(t, n))
		html_changed(t->c, n, what);
}

#define NODE(name) \
	struct jsthread *t = js_thread(ctx); \
	dom_node *name = js_node(ctx, this_val); \
	(void)t; \
	if (name == NULL) \
		return JS_EXCEPTION
#define METHOD(name) static JSValue name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
#define METHODM(name) static JSValue name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic)
#define GET(name) static JSValue name(JSContext *ctx, JSValueConst this_val)
#define GETM(name) static JSValue name(JSContext *ctx, JSValueConst this_val, int magic)
#define SET(name) static JSValue name(JSContext *ctx, JSValueConst this_val, JSValueConst val)
#define SETM(name) static JSValue name(JSContext *ctx, JSValueConst this_val, JSValueConst val, int magic)

/******************************************************************************
 * Node
 ******************************************************************************/

enum { PARENT, PARENT_ELEMENT, FIRST, LAST, PREV, NEXT, FIRST_E, LAST_E, PREV_E, NEXT_E };

static inline bool is_element(const struct dom_node_internal *n)
{
	return n->type == DOM_ELEMENT_NODE;
}

GETM(node_walk)
{
	struct dom_node_internal *p;
	NODE(n);

	p = RAW(n);
	switch (magic) {
	case PARENT:
		p = p->parent;
		break;
	case PARENT_ELEMENT:
		p = p->parent;
		if (p != NULL && !is_element(p))
			p = NULL;
		break;
	case FIRST:
		p = p->first_child;
		break;
	case LAST:
		p = p->last_child;
		break;
	case PREV:
		p = p->previous;
		break;
	case NEXT:
		p = p->next;
		break;
	case FIRST_E:
		for (p = p->first_child; p != NULL && !is_element(p); p = p->next)
			;
		break;
	case LAST_E:
		for (p = p->last_child; p != NULL && !is_element(p); p = p->previous)
			;
		break;
	case PREV_E:
		for (p = p->previous; p != NULL && !is_element(p); p = p->previous)
			;
		break;
	case NEXT_E:
		for (p = p->next; p != NULL && !is_element(p); p = p->next)
			;
		break;
	}
	return js_wrap(t, (dom_node *)p);
}

/* a NodeList, which is an array */
static JSValue js_list(struct jsthread *t)
{
	JSValue v = JS_NewArray(t->ctx);
	if (!JS_IsException(v))
		JS_SetPrototype(t->ctx, v, t->proto_list);
	return v;
}

static void js_add(struct jsthread *t, JSValue list, uint32_t *n, struct dom_node_internal *p)
{
	JS_SetPropertyUint32(t->ctx, list, (*n)++, js_wrap(t, (dom_node *)p));
}

GETM(node_children)
{
	struct dom_node_internal *p;
	uint32_t i = 0;
	JSValue v;
	NODE(n);

	v = js_list(t);
	if (JS_IsException(v))
		return v;
	for (p = RAW(n)->first_child; p != NULL; p = p->next)
		if (!magic || is_element(p))
			js_add(t, v, &i, p);
	return v;
}

GETM(node_number)
{
	struct dom_node_internal *p;
	int i = 0;
	NODE(n);

	switch (magic) {
	case 0:
		return JS_NewInt32(ctx, RAW(n)->type);
	case 1:
		for (p = RAW(n)->first_child; p != NULL; p = p->next)
			i += is_element(p);
		return JS_NewInt32(ctx, i);
	default:
		return JS_NewBool(ctx, in_document(t, n));
	}
}

GETM(node_name)
{
	dom_string *s = NULL;
	NODE(n);

	if (magic == 0) {
		dom_node_get_node_name(n, &s);
		return js_str_null(ctx, s);
	}
	dom_node_get_local_name(n, &s);
	if (s == NULL)
		dom_node_get_node_name(n, &s);
	if (s != NULL) {
		dom_string *l = NULL;
		dom_string_tolower(s, true, &l);
		dom_string_unref(s);
		s = l;
	}
	return js_str_null(ctx, s);
}

GET(node_get_value)
{
	dom_string *s = NULL;
	NODE(n);

	if (is_element(RAW(n)))
		return JS_NULL;
	dom_node_get_node_value(n, &s);
	return js_str_null(ctx, s);
}

SET(node_set_value)
{
	dom_string *s;
	NODE(n);

	if (is_element(RAW(n)))
		return JS_UNDEFINED;
	s = js_dom_str(ctx, JS_IsNull(val) ? JS_UNDEFINED : val);
	if (s == NULL)
		return JS_EXCEPTION;
	dom_node_set_node_value(n, s);
	dom_string_unref(s);
	changed(t, n, HTML_CHANGED_TEXT);
	return JS_UNDEFINED;
}

GET(node_get_text)
{
	dom_string *s = NULL;
	NODE(n);

	if (RAW(n)->type == DOM_DOCUMENT_NODE)
		return JS_NULL;
	dom_node_get_text_content(n, &s);
	if (s == NULL)
		return JS_NewStringLen(ctx, "", 0);
	return js_str_null(ctx, s);
}

static void remove_children(dom_node *n)
{
	struct dom_node_internal *p;
	dom_node *gone;

	while ((p = RAW(n)->last_child) != NULL) {
		gone = NULL;
		if (dom_node_remove_child(n, p, &gone) != DOM_NO_ERR)
			break;
		if (gone != NULL)
			dom_node_unref(gone);
	}
}

SET(node_set_text)
{
	dom_string *s;
	struct dom_node_internal *p;
	dom_text *text = NULL;
	dom_node *r = NULL;
	NODE(n);

	if (RAW(n)->type != DOM_ELEMENT_NODE && RAW(n)->type != DOM_DOCUMENT_FRAGMENT_NODE)
		return node_set_value(ctx, this_val, val);
	s = JS_IsNull(val) ? NULL : js_dom_str(ctx, val);
	if (s == NULL && !JS_IsNull(val))
		return JS_EXCEPTION;

	p = RAW(n)->first_child;
	if (p != NULL && p->next == NULL && p->type == DOM_TEXT_NODE &&
	    s != NULL && dom_string_byte_length(s) != 0) {
		/* only another text, as clocks and counters do */
		dom_node_set_node_value(p, s);
		dom_string_unref(s);
		changed(t, n, HTML_CHANGED_TEXT);
		return JS_UNDEFINED;
	}
	remove_children(n);
	if (s != NULL && dom_string_byte_length(s) != 0 &&
	    dom_document_create_text_node(t->c->document, s, &text) == DOM_NO_ERR) {
		dom_node_append_child(n, text, &r);
		if (r != NULL)
			dom_node_unref(r);
		dom_node_unref(text);
	}
	if (s != NULL)
		dom_string_unref(s);
	changed(t, n, HTML_CHANGED_CHILDREN);
	return JS_UNDEFINED;
}

/* a new child: scripts in there run at once */
METHODM(node_insert)
{
	dom_node *child, *before = NULL, *r = NULL;
	dom_exception e;
	NODE(n);

	child = js_node(ctx, argc > 0 ? argv[0] : JS_UNDEFINED);
	if (child == NULL)
		return JS_EXCEPTION;
	if (magic != 0 && argc > 1 && !JS_IsNull(argv[1]) && !JS_IsUndefined(argv[1])) {
		before = js_node(ctx, argv[1]);
		if (before == NULL)
			return JS_EXCEPTION;
	}
	if (magic == 2) {
		e = dom_node_replace_child(n, child, before, &r);
	} else {
		if (RAW(child)->parent != NULL && in_document(t, child) &&
		    RAW(child)->parent != RAW(n))
			changed(t, (dom_node *)RAW(child)->parent, HTML_CHANGED_CHILDREN);
		if (before == child)
			before = (dom_node *)RAW(child)->next;
		if (before != NULL)
			e = dom_node_insert_before(n, child, before, &r);
		else
			e = dom_node_append_child(n, child, &r);
	}
	if (r != NULL)
		dom_node_unref(r);
	if (e != DOM_NO_ERR)
		return js_dom_error(ctx, e);
	changed(t, n, HTML_CHANGED_CHILDREN);
	return JS_DupValue(ctx, argv[magic == 2]);
}

METHOD(node_remove_child)
{
	dom_node *child, *r = NULL;
	dom_exception e;
	NODE(n);

	child = js_node(ctx, argv[0]);
	if (child == NULL)
		return JS_EXCEPTION;
	e = dom_node_remove_child(n, child, &r);
	if (r != NULL)
		dom_node_unref(r);
	if (e != DOM_NO_ERR)
		return js_dom_error(ctx, e);
	changed(t, n, HTML_CHANGED_CHILDREN);
	return JS_DupValue(ctx, argv[0]);
}

METHOD(node_remove)
{
	dom_node *parent, *r = NULL;
	NODE(n);

	parent = (dom_node *)RAW(n)->parent;
	if (parent != NULL) {
		dom_node_remove_child(parent, n, &r);
		if (r != NULL)
			dom_node_unref(r);
		changed(t, parent, HTML_CHANGED_CHILDREN);
	}
	return JS_UNDEFINED;
}

METHOD(node_clone)
{
	dom_node *r = NULL;
	dom_exception e;
	NODE(n);

	e = dom_node_clone_node(n, argc > 0 && JS_ToBool(ctx, argv[0]), &r);
	if (e != DOM_NO_ERR)
		return js_dom_error(ctx, e);
	return js_wrap_unref(t, r);
}

METHOD(node_contains)
{
	struct dom_node_internal *o;
	NODE(n);

	for (o = RAW(js_node_opt(argv[0])); o != NULL; o = o->parent)
		if (o == RAW(n))
			return JS_TRUE;
	return JS_FALSE;
}

METHOD(node_position)
{
	struct dom_node_internal *a, *b, *p, *q;
	int da = 0, db = 0;
	NODE(n);

	a = RAW(n);
	b = RAW(js_node(ctx, argv[0]));
	if (b == NULL)
		return JS_EXCEPTION;
	if (a == b)
		return JS_NewInt32(ctx, 0);
	for (p = a; p->parent != NULL; p = p->parent)
		da++;
	for (q = b; q->parent != NULL; q = q->parent)
		db++;
	if (p != q)
		return JS_NewInt32(ctx, 35);
	for (p = a; da > db; da--)
		p = p->parent;
	for (q = b; db > da; db--)
		q = q->parent;
	if (p == b)
		return JS_NewInt32(ctx, 10);    /* B contains A */
	if (q == a)
		return JS_NewInt32(ctx, 20);
	while (p->parent != q->parent) {
		p = p->parent;
		q = q->parent;
	}
	for (p = p->next; p != NULL; p = p->next)
		if (p == q)
			return JS_NewInt32(ctx, 4);
	return JS_NewInt32(ctx, 2);
}

METHOD(node_normalize)
{
	NODE(n);
	dom_node_normalize(n);
	return JS_UNDEFINED;
}

/******************************************************************************
 * Attributes
 ******************************************************************************/

static bool set_attribute(struct jsthread *t, dom_node *n, dom_string *name, dom_string *value)
{
	dom_string *old = NULL;
	const char *s = dom_string_data(name);

	dom_element_get_attribute(n, name, &old);
	if (old != NULL && dom_string_isequal(old, value)) {
		dom_string_unref(old);
		return true;
	}
	if (old != NULL)
		dom_string_unref(old);
	if (dom_element_set_attribute(n, name, value) != DOM_NO_ERR)
		return false;
	if (s[0] == 'o' && s[1] == 'n')
		js_want(t, s + 2);
	else
		changed(t, n, HTML_CHANGED_NODE);
	return true;
}

METHOD(el_get_attr)
{
	dom_string *name, *v = NULL;
	NODE(n);

	name = js_lower_str(ctx, argv[0]);
	if (name == NULL)
		return JS_EXCEPTION;
	if (is_element(RAW(n)))
		dom_element_get_attribute(n, name, &v);
	dom_string_unref(name);
	return js_str_null(ctx, v);
}

METHOD(el_has_attr)
{
	dom_string *name;
	bool r = false;
	NODE(n);

	name = js_lower_str(ctx, argv[0]);
	if (name == NULL)
		return JS_EXCEPTION;
	if (is_element(RAW(n)))
		dom_element_has_attribute(n, name, &r);
	dom_string_unref(name);
	return JS_NewBool(ctx, r);
}

METHOD(el_set_attr)
{
	dom_string *name, *v;
	NODE(n);

	if (!is_element(RAW(n)))
		return JS_ThrowTypeError(ctx, "not an element");
	name = js_lower_str(ctx, argv[0]);
	if (name == NULL)
		return JS_EXCEPTION;
	v = js_dom_str(ctx, argc > 1 ? argv[1] : JS_UNDEFINED);
	if (v == NULL) {
		dom_string_unref(name);
		return JS_EXCEPTION;
	}
	set_attribute(t, n, name, v);
	dom_string_unref(name);
	dom_string_unref(v);
	return JS_UNDEFINED;
}

METHOD(el_remove_attr)
{
	dom_string *name;
	bool had = false;
	NODE(n);

	name = js_lower_str(ctx, argv[0]);
	if (name == NULL)
		return JS_EXCEPTION;
	if (is_element(RAW(n)))
		dom_element_has_attribute(n, name, &had);
	if (had) {
		dom_element_remove_attribute(n, name);
		changed(t, n, HTML_CHANGED_NODE);
	}
	dom_string_unref(name);
	return JS_UNDEFINED;
}

METHOD(el_attr_names)
{
	dom_namednodemap *map = NULL;
	uint32_t i, size = 0;
	JSValue v;
	NODE(n);

	v = JS_NewArray(ctx);
	if (is_element(RAW(n)))
		dom_node_get_attributes(n, &map);
	if (map == NULL)
		return v;
	dom_namednodemap_get_length(map, &size);
	for (i = 0; i < size; i++) {
		dom_node *a = NULL;
		dom_string *s = NULL;
		dom_namednodemap_item(map, i, &a);
		if (a == NULL)
			continue;
		dom_node_get_node_name(a, &s);
		JS_SetPropertyUint32(ctx, v, i, js_str_null(ctx, s));
		dom_node_unref(a);
	}
	dom_namednodemap_unref(map);
	return v;
}

/* properties that are attributes, see REFLECT in the lists below */
enum { R_TEXT, R_URL, R_BOOL, R_NUMBER };
#define R(kind, i) ((kind) << 8 | (i))

static const char *const reflect_names[] = {
	"id", "class", "title", "lang", "dir", "name", "type", "rel", "target", "alt",
	"placeholder", "for", "href", "src", "action", "disabled", "hidden", "readonly", "required", "multiple",
	"width", "height", "tabindex", "maxlength", "rows", "cols", "colspan", "rowspan", "method", "enctype",
	"media", "content", "http-equiv", "charset", "async", "defer", "autoplay", "controls", "loop", "muted",
	"poster", "preload", "srcset", "sizes", "loading", "download", "hreflang", "accept", "autocomplete", "pattern",
	"min", "max", "step", "label", "scope", "align", "size", "role", "slot", "nonce",
	"crossorigin", "integrity", "open", "border", "span", "start", "cite", "data", "usemap", "draggable",
	"contenteditable", "spellcheck", "value", "cellpadding", "cellspacing", "bgcolor", "referrerpolicy", "autofocus",
};
enum {
	A_id, A_class, A_title, A_lang, A_dir, A_name, A_type, A_rel, A_target, A_alt,
	A_placeholder, A_for, A_href, A_src, A_action, A_disabled, A_hidden, A_readonly, A_required, A_multiple,
	A_width, A_height, A_tabindex, A_maxlength, A_rows, A_cols, A_colspan, A_rowspan, A_method, A_enctype,
	A_media, A_content, A_http_equiv, A_charset, A_async, A_defer, A_autoplay, A_controls, A_loop, A_muted,
	A_poster, A_preload, A_srcset, A_sizes, A_loading, A_download, A_hreflang, A_accept, A_autocomplete, A_pattern,
	A_min, A_max, A_step, A_label, A_scope, A_align, A_size, A_role, A_slot, A_nonce,
	A_crossorigin, A_integrity, A_open, A_border, A_span, A_start, A_cite, A_data, A_usemap, A_draggable,
	A_contenteditable, A_spellcheck, A_value, A_cellpadding, A_cellspacing, A_bgcolor, A_referrerpolicy, A_autofocus,
	A__COUNT
};
static dom_string *reflect_strings[A__COUNT];

GETM(el_reflect)
{
	dom_string *s = NULL;
	JSValue v;
	bool b = false;
	NODE(n);

	if (!is_element(RAW(n)))
		return JS_UNDEFINED;
	if (magic >> 8 == R_BOOL) {
		dom_element_has_attribute(n, reflect_strings[magic & 255], &b);
		return JS_NewBool(ctx, b);
	}
	dom_element_get_attribute(n, reflect_strings[magic & 255], &s);
	if (magic >> 8 == R_NUMBER) {
		int i = s != NULL ? atoi(dom_string_data(s)) :
			(magic & 255) == A_tabindex || (magic & 255) == A_maxlength ? -1 :
			(magic & 255) == A_colspan || (magic & 255) == A_rowspan ? 1 : 0;
		v = JS_NewInt32(ctx, i);
	} else if (magic >> 8 == R_URL && s != NULL) {
		nsurl *u = NULL;
		if (nsurl_join(t->c->base_url, dom_string_data(s), &u) == NSERROR_OK) {
			v = JS_NewStringLen(ctx, nsurl_access(u), nsurl_length(u));
			nsurl_unref(u);
		} else {
			v = js_str(ctx, s);
		}
	} else {
		v = js_str(ctx, s);
	}
	if (s != NULL)
		dom_string_unref(s);
	return v;
}

SETM(el_set_reflect)
{
	dom_string *name = reflect_strings[magic & 255], *s;
	NODE(n);

	if (!is_element(RAW(n)))
		return JS_UNDEFINED;
	if (magic >> 8 == R_BOOL && !JS_ToBool(ctx, val)) {
		bool had = false;
		dom_element_has_attribute(n, name, &had);
		if (had) {
			dom_element_remove_attribute(n, name);
			changed(t, n, HTML_CHANGED_NODE);
		}
		return JS_UNDEFINED;
	}
	if (magic >> 8 != R_BOOL)
		s = js_dom_str(ctx, val);
	else if (dom_string_create((const uint8_t *)"", 0, &s) != DOM_NO_ERR)
		s = NULL;
	if (s == NULL)
		return JS_EXCEPTION;
	set_attribute(t, n, name, s);
	dom_string_unref(s);
	return JS_UNDEFINED;
}

/* classList: add, remove, toggle, contains on the words of an attribute */
enum { C_ADD, C_REMOVE, C_TOGGLE, C_HAS };

static const char *find_word(const char *s, const char *word, size_t n)
{
	while (*s != 0) {
		while (isspace((unsigned char)*s))
			s++;
		if (strncmp(s, word, n) == 0 && (s[n] == 0 || isspace((unsigned char)s[n])))
			return s;
		while (*s != 0 && !isspace((unsigned char)*s))
			s++;
	}
	return NULL;
}

/* class_op(node, operation, word[, force]) */
METHOD(d_class)
{
	dom_node *n = js_node(ctx, argv[0]);
	int op = 0;
	size_t size;
	const char *word, *had, *s;
	dom_string *old = NULL, *now = NULL;
	char *b;
	bool result;

	if (n == NULL || JS_ToInt32(ctx, &op, argv[1]))
		return JS_EXCEPTION;
	word = JS_ToCStringLen(ctx, &size, argv[2]);
	if (word == NULL)
		return JS_EXCEPTION;
	dom_element_get_attribute(n, reflect_strings[A_class], &old);
	s = old != NULL ? dom_string_data(old) : "";
	had = size != 0 ? find_word(s, word, size) : NULL;
	if (op == C_TOGGLE) {
		if (argc > 3 && !JS_IsUndefined(argv[3]))
			op = JS_ToBool(ctx, argv[3]) ? C_ADD : C_REMOVE;
		else
			op = had ? C_REMOVE : C_ADD;
	}
	result = op == C_HAS ? had != NULL : op == C_ADD;
	if (size != 0 && ((op == C_ADD && !had) || (op == C_REMOVE && had))) {
		size_t len = strlen(s);
		b = malloc(len + size + 2);
		if (b != NULL) {
			if (op == C_ADD) {
				memcpy(b, s, len);
				if (len != 0)
					b[len++] = ' ';
				memcpy(b + len, word, size);
				len += size;
			} else {
				size_t at = had - s, end = at + size;
				while (isspace((unsigned char)s[end]))
					end++;
				memcpy(b, s, at);
				memcpy(b + at, s + end, len - end);
				len -= end - at;
				while (len > 0 && isspace((unsigned char)b[len - 1]))
					len--;
			}
			if (dom_string_create((uint8_t *)b, len, &now) == DOM_NO_ERR) {
				set_attribute(js_thread(ctx), n, reflect_strings[A_class], now);
				dom_string_unref(now);
			}
			free(b);
		}
	}
	if (old != NULL)
		dom_string_unref(old);
	JS_FreeCString(ctx, word);
	return JS_NewBool(ctx, result);
}

/******************************************************************************
 * Objects with any names: style, dataset, localStorage
 ******************************************************************************/

enum { MAP_STYLE, MAP_DATA, MAP_LOCAL, MAP_SESSION };

struct map {
	int kind;
	dom_node *n;            /* style, dataset; the owner object keeps it */
	JSValue owner;
};

struct stored {
	struct stored *next;
	bool session;
	char *origin, *key, *value;
};
static struct stored *stored;
static size_t stored_size;

/* backgroundColor -> background-color */
static char *dashed(const char *s, const char *prefix)
{
	size_t n = strlen(prefix), i;
	char *r = malloc(n + strlen(s) * 2 + 1);

	if (r == NULL)
		return NULL;
	memcpy(r, prefix, n);
	if (*prefix == 0 && (strncmp(s, "webkit", 6) == 0 || strncmp(s, "ms", 2) == 0) &&
	    s[strcspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ")] != 0)
		r[n++] = '-';
	for (i = 0; s[i] != 0; i++) {
		if (s[i] >= 'A' && s[i] <= 'Z') {
			r[n++] = '-';
			r[n++] = s[i] + 32;
		} else {
			r[n++] = s[i];
		}
	}
	r[n] = 0;
	return r;
}

/* the place of a property in a style attribute: from its name to behind the ';' */
static bool style_find(const char *s, const char *name, size_t *from, size_t *val, size_t *end, size_t *next)
{
	size_t n = strlen(name), i = 0, start, colon;
	int depth;
	char quote;

	while (s[i] != 0) {
		while (isspace((unsigned char)s[i]) || s[i] == ';')
			i++;
		start = i;
		colon = 0;
		for (depth = 0, quote = 0; s[i] != 0; i++) {
			if (quote != 0) {
				if (s[i] == '\\' && s[i + 1] != 0)
					i++;
				else if (s[i] == quote)
					quote = 0;
			} else if (s[i] == '"' || s[i] == '\'') {
				quote = s[i];
			} else if (s[i] == '(') {
				depth++;
			} else if (s[i] == ')') {
				depth--;
			} else if (s[i] == ':' && colon == 0) {
				colon = i;
			} else if (s[i] == ';' && depth <= 0) {
				break;
			}
		}
		if (colon != 0) {
			size_t l = colon;
			while (l > start && isspace((unsigned char)s[l - 1]))
				l--;
			if ((name[0] == 0) || (l - start == n && strncasecmp(s + start, name, n) == 0)) {
				*from = start;
				for (*val = colon + 1; isspace((unsigned char)s[*val]); (*val)++)
					;
				for (*end = i; *end > *val && isspace((unsigned char)s[*end - 1]); (*end)--)
					;
				*next = s[i] == ';' ? i + 1 : i;
				return true;
			}
		}
	}
	return false;
}

static dom_string *style_attr(dom_node *n)
{
	dom_string *s = NULL;
	dom_element_get_attribute(n, corestring_dom_style, &s);
	return s;
}

static JSValue style_get(JSContext *ctx, dom_node *n, const char *name)
{
	dom_string *attr = style_attr(n);
	size_t from, val, end, next;
	JSValue v;
	const char *s;

	if (attr == NULL)
		return JS_NewStringLen(ctx, "", 0);
	s = dom_string_data(attr);
	if (style_find(s, name, &from, &val, &end, &next)) {
		/* without !important */
		size_t e = end;
		while (e > val && s[e] != '!')
			e--;
		if (e > val) {
			for (end = e; end > val && isspace((unsigned char)s[end - 1]); end--)
				;
		}
		v = JS_NewStringLen(ctx, s + val, end - val);
	} else {
		v = JS_NewStringLen(ctx, "", 0);
	}
	dom_string_unref(attr);
	return v;
}

static void style_set(struct jsthread *t, dom_node *n, const char *name, const char *value, bool important)
{
	dom_string *attr = style_attr(n), *now = NULL;
	const char *s = attr != NULL ? dom_string_data(attr) : "";
	size_t from, val, end, next, len = strlen(s), size;
	char *b = malloc(len + strlen(name) + strlen(value) + 24);

	if (b == NULL)
		goto out;
	if (style_find(s, name, &from, &val, &end, &next)) {
		if (*value == 0) {
			while (isspace((unsigned char)s[next]))
				next++;
			size = sprintf(b, "%.*s%s", (int)from, s, s + next);
		} else {
			size = sprintf(b, "%.*s%s%s%s", (int)val, s, value,
					important ? " !important" : "", s + end);
		}
	} else {
		if (*value == 0)
			goto out;
		while (len > 0 && isspace((unsigned char)s[len - 1]))
			len--;
		size = sprintf(b, "%.*s%s%s: %s%s;", (int)len, s,
				len == 0 ? "" : s[len - 1] == ';' ? " " : "; ", name, value,
				important ? " !important" : "");
	}
	if (dom_string_create((uint8_t *)b, size, &now) == DOM_NO_ERR) {
		set_attribute(t, n, corestring_dom_style, now);
		dom_string_unref(now);
	}
out:
	free(b);
	if (attr != NULL)
		dom_string_unref(attr);
}

static const char *js_origin(struct jsthread *t)
{
	static char o[160];
	lwc_string *scheme = nsurl_get_component(t->c->base_url, NSURL_SCHEME);
	lwc_string *host = nsurl_get_component(content_get_url(&t->c->base), NSURL_HOST);

	snprintf(o, sizeof(o), "%s://%s", scheme ? lwc_string_data(scheme) : "",
			host ? lwc_string_data(host) : "");
	if (scheme)
		lwc_string_unref(scheme);
	if (host)
		lwc_string_unref(host);
	return o;
}

static struct stored **stored_find(struct jsthread *t, bool session, const char *key)
{
	const char *o = js_origin(t);
	struct stored **p;

	for (p = &stored; *p != NULL; p = &(*p)->next)
		if ((*p)->session == session && strcmp((*p)->key, key) == 0 &&
		    strcmp((*p)->origin, o) == 0)
			break;
	return p;
}

static void stored_drop(struct stored **p)
{
	struct stored *s = *p;
	*p = s->next;
	stored_size -= strlen(s->key) + strlen(s->value);
	free(s->origin);
	free(s->key);
	free(s->value);
	free(s);
}

static struct map *js_map(JSValueConst v)
{
	return JS_GetOpaque(v, map_class);
}

/* value or undefined */
static JSValue map_value(JSContext *ctx, struct map *m, const char *name)
{
	struct stored **p;
	dom_string *k = NULL, *v = NULL;
	char *d;
	JSValue r = JS_UNDEFINED;

	switch (m->kind) {
	case MAP_STYLE:
		if (strcmp(name, "cssFloat") == 0)
			name = "float";
		d = dashed(name, "");
		if (d != NULL)
			r = style_get(ctx, m->n, d);
		free(d);
		return r;
	case MAP_DATA:
		d = dashed(name, "data-");
		if (d == NULL)
			return r;
		if (dom_string_create((uint8_t *)d, strlen(d), &k) == DOM_NO_ERR) {
			dom_element_get_attribute(m->n, k, &v);
			dom_string_unref(k);
		}
		free(d);
		if (v != NULL)
			r = js_str_null(ctx, v);
		return r;
	default:
		p = stored_find(js_thread(ctx), m->kind == MAP_SESSION, name);
		return *p != NULL ? JS_NewString(ctx, (*p)->value) : JS_UNDEFINED;
	}
}

static int map_set(JSContext *ctx, struct map *m, const char *name, JSValueConst value)
{
	struct jsthread *t = js_thread(ctx);
	const char *s = JS_IsNull(value) && m->kind == MAP_STYLE ? NULL : JS_ToCString(ctx, value);
	dom_string *k = NULL, *v = NULL;
	struct stored **p, *e;
	char *d;

	if (s == NULL && !JS_IsNull(value))
		return -1;
	switch (m->kind) {
	case MAP_STYLE:
		if (strcmp(name, "cssFloat") == 0)
			name = "float";
		d = dashed(name, "");
		if (d != NULL)
			style_set(t, m->n, d, s != NULL ? s : "", false);
		free(d);
		break;
	case MAP_DATA:
		d = dashed(name, "data-");
		if (d != NULL &&
		    dom_string_create((uint8_t *)d, strlen(d), &k) == DOM_NO_ERR) {
			if (dom_string_create((const uint8_t *)s, strlen(s), &v) == DOM_NO_ERR) {
				set_attribute(t, m->n, k, v);
				dom_string_unref(v);
			}
			dom_string_unref(k);
		}
		free(d);
		break;
	default:
		p = stored_find(t, m->kind == MAP_SESSION, name);
		if (*p != NULL)
			stored_drop(p);
		if (stored_size + strlen(name) + strlen(s) > 128 * 1024) {
			JS_FreeCString(ctx, s);
			JS_ThrowRangeError(ctx, "QuotaExceededError");
			return -1;
		}
		e = calloc(1, sizeof(*e));
		if (e != NULL) {
			e->session = m->kind == MAP_SESSION;
			e->origin = strdup(js_origin(t));
			e->key = strdup(name);
			e->value = strdup(s);
			if (e->origin == NULL || e->key == NULL || e->value == NULL) {
				free(e->origin);
				free(e->key);
				free(e->value);
				free(e);
			} else {
				stored_size += strlen(name) + strlen(s);
				e->next = stored;
				stored = e;
			}
		}
	}
	if (s != NULL)
		JS_FreeCString(ctx, s);
	return 1;
}

/* its own functions and symbols are found on the prototype */
static const char *map_name(JSContext *ctx, JSAtom a, JSValue *hold)
{
	*hold = JS_AtomToValue(ctx, a);
	if (JS_IsSymbol(*hold)) {
		JS_FreeValue(ctx, *hold);
		*hold = JS_UNDEFINED;
		return NULL;
	}
	return JS_ToCString(ctx, *hold);
}

static int map_get_own(JSContext *ctx, JSPropertyDescriptor *desc, JSValueConst obj, JSAtom prop)
{
	struct map *m = js_map(obj);
	JSValue hold, v, proto;
	const char *name = map_name(ctx, prop, &hold);
	int has = 0;

	if (name == NULL)
		return 0;
	proto = JS_GetPrototype(ctx, obj);
	if (JS_HasProperty(ctx, proto, prop) <= 0) {
		v = map_value(ctx, m, name);
		has = !JS_IsUndefined(v);
		if (m->kind == MAP_STYLE && name[0] != 0 && !isalpha((unsigned char)name[0]) && name[0] != '-')
			has = 0;
		if (has && desc != NULL) {
			desc->flags = JS_PROP_C_W_E;
			desc->value = v;
			desc->getter = desc->setter = JS_UNDEFINED;
		} else {
			JS_FreeValue(ctx, v);
		}
	}
	JS_FreeValue(ctx, proto);
	JS_FreeCString(ctx, name);
	JS_FreeValue(ctx, hold);
	return has;
}

static int map_delete(JSContext *ctx, JSValueConst obj, JSAtom prop)
{
	struct map *m = js_map(obj);
	JSValue hold;
	const char *name = map_name(ctx, prop, &hold);
	dom_string *k;
	char *d;

	if (name == NULL)
		return 1;
	if (m->kind == MAP_STYLE) {
		map_set(ctx, m, name, JS_NULL);
	} else if (m->kind == MAP_DATA) {
		d = dashed(name, "data-");
		if (d != NULL && dom_string_create((uint8_t *)d, strlen(d), &k) == DOM_NO_ERR) {
			dom_element_remove_attribute(m->n, k);
			changed(js_thread(ctx), m->n, HTML_CHANGED_NODE);
			dom_string_unref(k);
		}
		free(d);
	} else {
		struct stored **p = stored_find(js_thread(ctx), m->kind == MAP_SESSION, name);
		if (*p != NULL)
			stored_drop(p);
	}
	JS_FreeCString(ctx, name);
	JS_FreeValue(ctx, hold);
	return 1;
}

static int map_set_property(JSContext *ctx, JSValueConst obj, JSAtom prop, JSValueConst value,
		JSValueConst receiver, int flags)
{
	struct map *m = js_map(obj);
	JSValue hold, proto;
	const char *name = map_name(ctx, prop, &hold);
	int r = 1;

	if (name == NULL)
		return 1;
	proto = JS_GetPrototype(ctx, obj);
	if (strcmp(name, "cssText") == 0 && m->kind == MAP_STYLE) {
		dom_string *s = js_dom_str(ctx, value);
		if (s != NULL) {
			set_attribute(js_thread(ctx), m->n, corestring_dom_style, s);
			dom_string_unref(s);
		}
	} else if (JS_HasProperty(ctx, proto, prop) <= 0) {
		r = map_set(ctx, m, name, value);
	}
	JS_FreeValue(ctx, proto);
	JS_FreeCString(ctx, name);
	JS_FreeValue(ctx, hold);
	return r;
}

static int map_names(JSContext *ctx, JSPropertyEnum **ptab, uint32_t *plen, JSValueConst obj)
{
	struct map *m = js_map(obj);
	uint32_t n = 0, room = 0;
	JSPropertyEnum *tab = NULL;

#define PUT(s, len) do { \
	if (n == room) { \
		JSPropertyEnum *g = js_realloc(ctx, tab, (room = room * 2 + 8) * sizeof(*tab)); \
		if (g == NULL) { js_free(ctx, tab); return -1; } \
		tab = g; \
	} \
	tab[n].is_enumerable = true; \
	tab[n++].atom = JS_NewAtomLen(ctx, s, len); \
} while (0)

	if (m->kind == MAP_STYLE) {
		dom_string *attr = style_attr(m->n);
		if (attr != NULL) {
			const char *s = dom_string_data(attr);
			size_t from, val, end, next, l;
			while (style_find(s, "", &from, &val, &end, &next)) {
				for (l = from; s[l] != ':' && !isspace((unsigned char)s[l]); l++)
					;
				PUT(s + from, l - from);
				s += next;
			}
			dom_string_unref(attr);
		}
	} else if (m->kind == MAP_DATA) {
		dom_namednodemap *map = NULL;
		uint32_t i, size = 0;
		dom_node_get_attributes(m->n, &map);
		if (map != NULL)
			dom_namednodemap_get_length(map, &size);
		for (i = 0; i < size; i++) {
			dom_node *a = NULL;
			dom_string *s = NULL;
			dom_namednodemap_item(map, i, &a);
			if (a == NULL)
				continue;
			dom_node_get_node_name(a, &s);
			if (s != NULL && strncmp(dom_string_data(s), "data-", 5) == 0) {
				char name[80];
				const char *p = dom_string_data(s) + 5;
				size_t l = 0;
				for (; *p != 0 && l < sizeof(name) - 1; p++)
					name[l++] = *p == '-' && p[1] >= 'a' && p[1] <= 'z' ? *++p - 32 : *p;
				PUT(name, l);
			}
			if (s != NULL)
				dom_string_unref(s);
			dom_node_unref(a);
		}
		if (map != NULL)
			dom_namednodemap_unref(map);
	} else {
		const char *o = js_origin(js_thread(ctx));
		struct stored *p;
		for (p = stored; p != NULL; p = p->next)
			if (p->session == (m->kind == MAP_SESSION) && strcmp(p->origin, o) == 0)
				PUT(p->key, strlen(p->key));
	}
#undef PUT
	*ptab = tab;
	*plen = n;
	return 0;
}

static JSValue map_get_property(JSContext *ctx, JSValueConst obj, JSAtom prop, JSValueConst receiver)
{
	struct map *m = js_map(obj);
	JSValue proto = JS_GetPrototype(ctx, obj), v;

	if (JS_HasProperty(ctx, proto, prop) > 0) {
		JSValue hold;
		const char *name;
		if (m->kind == MAP_STYLE && (name = map_name(ctx, prop, &hold)) != NULL) {
			if (strcmp(name, "cssText") == 0) {
				JS_FreeCString(ctx, name);
				JS_FreeValue(ctx, hold);
				JS_FreeValue(ctx, proto);
				dom_string *s = style_attr(m->n);
				return s != NULL ? js_str_null(ctx, s) : JS_NewStringLen(ctx, "", 0);
			}
			JS_FreeCString(ctx, name);
			JS_FreeValue(ctx, hold);
		}
		JSPropertyDescriptor desc;
		JSValue p = JS_DupValue(ctx, proto), up;
		int found = 0;

		/* a getter has to see the map, not the prototype */
		while (JS_IsObject(p) && (found = JS_GetOwnProperty(ctx, &desc, p, prop)) == 0) {
			up = JS_GetPrototype(ctx, p);
			JS_FreeValue(ctx, p);
			p = up;
		}
		JS_FreeValue(ctx, p);
		v = JS_UNDEFINED;
		if (found < 0) {
			v = JS_EXCEPTION;
		} else if (found > 0) {
			if (desc.flags & JS_PROP_GETSET) {
				if (JS_IsFunction(ctx, desc.getter))
					v = JS_Call(ctx, desc.getter, obj, 0, NULL);
				JS_FreeValue(ctx, desc.getter);
				JS_FreeValue(ctx, desc.setter);
			} else {
				v = desc.value;
			}
		}
	} else {
		JSValue hold;
		const char *name = map_name(ctx, prop, &hold);
		v = name != NULL ? map_value(ctx, m, name) : JS_UNDEFINED;
		JS_FreeCString(ctx, name);
		JS_FreeValue(ctx, hold);
	}
	JS_FreeValue(ctx, proto);
	return v;
}

static JSClassExoticMethods map_exotic = {
	.get_own_property = map_get_own,
	.get_own_property_names = map_names,
	.delete_property = map_delete,
	.get_property = map_get_property,
	.set_property = map_set_property,
};

static void map_mark(JSRuntime *rt, JSValueConst v, JS_MarkFunc *mark)
{
	struct map *m = js_map(v);
	if (m != NULL)
		JS_MarkValue(rt, m->owner, mark);
}

static void map_finalizer(JSRuntime *rt, JSValue v)
{
	struct map *m = js_map(v);
	if (m != NULL) {
		JS_FreeValueRT(rt, m->owner);
		js_free_rt(rt, m);
	}
}

/* map(kind, proto[, node]) */
METHOD(d_map)
{
	struct map *m;
	JSValue v;
	int kind;

	JS_ToInt32(ctx, &kind, argv[0]);
	v = JS_NewObjectProtoClass(ctx, argv[1], map_class);
	if (JS_IsException(v))
		return v;
	m = js_mallocz(ctx, sizeof(*m));
	if (m == NULL) {
		JS_FreeValue(ctx, v);
		return JS_EXCEPTION;
	}
	m->kind = kind;
	m->owner = JS_UNDEFINED;
	if (argc > 2) {
		m->n = js_node(ctx, argv[2]);
		if (m->n == NULL) {
			js_free(ctx, m);
			JS_FreeValue(ctx, v);
			return JS_EXCEPTION;
		}
		m->owner = JS_DupValue(ctx, argv[2]);
	}
	JS_SetOpaque(v, m);
	return v;
}

/* style_prop(node, name[, value, important]) */
METHOD(d_style)
{
	dom_node *n = js_node(ctx, argv[0]);
	const char *name, *v;
	JSValue r = JS_UNDEFINED;

	if (n == NULL)
		return JS_EXCEPTION;
	name = JS_ToCString(ctx, argv[1]);
	if (name == NULL)
		return JS_EXCEPTION;
	if (argc < 3) {
		r = style_get(ctx, n, name);
	} else {
		v = JS_IsNull(argv[2]) ? NULL : JS_ToCString(ctx, argv[2]);
		style_set(js_thread(ctx), n, name, v != NULL ? v : "", argc > 3 && JS_ToBool(ctx, argv[3]));
		JS_FreeCString(ctx, v);
	}
	JS_FreeCString(ctx, name);
	return r;
}

/******************************************************************************
 * Selectors
 ******************************************************************************/

enum { S_TAG, S_ID, S_CLASS, S_ATTR, S_NOT, S_IS, S_HAS, S_NTH, S_NTH_LAST, S_NTH_TYPE, S_NTH_LAST_TYPE,
	S_EMPTY, S_CHECKED, S_DISABLED, S_ENABLED, S_ROOT, S_SCOPE, S_FOCUS, S_NEVER, S_LINK };

struct simple {
	uint8_t kind;
	char op;                /* of an attribute: 0 = ~ | ^ $ * */
	bool nocase;
	lwc_string *word;
	dom_string *name;
	char *value;
	int a, b;
	struct selector *sub;
};

/* parts from right to left */
struct part {
	struct simple *s;
	int n;
	char left;              /* what joins it with the next: ' ' > + ~ or 0 */
};

struct selector {
	struct part *p;
	int n;
	struct selector *next;  /* after a comma */
};

struct parser { const char *s; bool bad; };

static void selector_free(struct selector *sel)
{
	struct selector *next;
	int i, j;

	for (; sel != NULL; sel = next) {
		next = sel->next;
		for (i = 0; i < sel->n; i++) {
			for (j = 0; j < sel->p[i].n; j++) {
				struct simple *s = &sel->p[i].s[j];
				if (s->word != NULL)
					lwc_string_unref(s->word);
				if (s->name != NULL)
					dom_string_unref(s->name);
				free(s->value);
				selector_free(s->sub);
			}
			free(sel->p[i].s);
		}
		free(sel->p);
		free(sel);
	}
}

static size_t css_ident(struct parser *p, char *b, size_t room)
{
	size_t n = 0;
	const char *s = p->s;

	while (n < room - 5) {
		if (*s == '\\' && s[1] != 0) {
			s++;
			if (isxdigit((unsigned char)*s)) {
				unsigned c = 0;
				int i;
				for (i = 0; i < 6 && isxdigit((unsigned char)*s); i++, s++)
					c = c * 16 + (*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10);
				if (*s == ' ')
					s++;
				if (c < 0x80) {
					b[n++] = c;
				} else if (c < 0x800) {
					b[n++] = 0xC0 | c >> 6;
					b[n++] = 0x80 | (c & 63);
				} else {
					b[n++] = 0xE0 | (c >> 12 & 15);
					b[n++] = 0x80 | (c >> 6 & 63);
					b[n++] = 0x80 | (c & 63);
				}
			} else {
				b[n++] = *s++;
			}
		} else if (isalnum((unsigned char)*s) || *s == '-' || *s == '_' || (*s & 0x80)) {
			b[n++] = *s++;
		} else {
			break;
		}
	}
	b[n] = 0;
	if (n == 0)
		p->bad = true;
	p->s = s;
	return n;
}

static void css_space(struct parser *p)
{
	while (isspace((unsigned char)*p->s))
		p->s++;
}

static struct selector *selector_parse(struct parser *p, int depth);

static void parse_nth(struct parser *p, struct simple *s)
{
	const char *q = p->s;
	int sign = 1, n = 0;
	bool digits = false;

	while (isspace((unsigned char)*q))
		q++;
	if (strncasecmp(q, "odd", 3) == 0) {
		s->a = 2;
		s->b = 1;
		q += 3;
	} else if (strncasecmp(q, "even", 4) == 0) {
		s->a = 2;
		s->b = 0;
		q += 4;
	} else {
		if (*q == '-' || *q == '+')
			sign = *q++ == '-' ? -1 : 1;
		while (isdigit((unsigned char)*q)) {
			n = n * 10 + *q++ - '0';
			digits = true;
		}
		if (*q == 'n' || *q == 'N') {
			s->a = sign * (digits ? n : 1);
			q++;
			while (isspace((unsigned char)*q))
				q++;
			if (*q == '+' || *q == '-') {
				sign = *q++ == '-' ? -1 : 1;
				while (isspace((unsigned char)*q))
					q++;
				for (n = 0; isdigit((unsigned char)*q); q++)
					n = n * 10 + *q - '0';
				s->b = sign * n;
			}
		} else {
			s->b = sign * n;
			if (!digits)
				p->bad = true;
		}
	}
	p->s = q;
}

static const struct { const char *name; uint8_t kind; int8_t a, b; } pseudos[] = {
	{ "first-child", S_NTH, 0, 1 }, { "last-child", S_NTH_LAST, 0, 1 },
	{ "first-of-type", S_NTH_TYPE, 0, 1 }, { "last-of-type", S_NTH_LAST_TYPE, 0, 1 },
	{ "empty", S_EMPTY, 0, 0 }, { "checked", S_CHECKED, 0, 0 }, { "disabled", S_DISABLED, 0, 0 },
	{ "enabled", S_ENABLED, 0, 0 }, { "root", S_ROOT, 0, 0 }, { "scope", S_SCOPE, 0, 0 },
	{ "focus", S_FOCUS, 0, 0 }, { "focus-within", S_NEVER, 0, 0 }, { "focus-visible", S_NEVER, 0, 0 },
	{ "hover", S_NEVER, 0, 0 }, { "active", S_NEVER, 0, 0 }, { "visited", S_NEVER, 0, 0 },
	{ "target", S_NEVER, 0, 0 }, { "link", S_LINK, 0, 0 }, { "any-link", S_LINK, 0, 0 },
	{ "not", S_NOT, 0, 0 }, { "is", S_IS, 0, 0 }, { "where", S_IS, 0, 0 }, { "matches", S_IS, 0, 0 },
	{ "has", S_HAS, 0, 0 },
	{ "nth-child", S_NTH, 1, 0 }, { "nth-last-child", S_NTH_LAST, 1, 0 },
	{ "nth-of-type", S_NTH_TYPE, 1, 0 }, { "nth-last-of-type", S_NTH_LAST_TYPE, 1, 0 },
	{ "defined", S_IS, 0, 0 }, { "invalid", S_NEVER, 0, 0 }, { "valid", S_NEVER, 0, 0 },
	{ "placeholder-shown", S_NEVER, 0, 0 }, { "autofill", S_NEVER, 0, 0 }, { "-webkit-autofill", S_NEVER, 0, 0 },
};

static bool parse_simple(struct parser *p, struct simple *s, int depth)
{
	char b[256];
	char c = *p->s;
	size_t n, i;

	memset(s, 0, sizeof(*s));
	if (c == '#' || c == '.') {
		p->s++;
		n = css_ident(p, b, sizeof(b));
		s->kind = c == '#' ? S_ID : S_CLASS;
		if (n != 0 && lwc_intern_string(b, n, &s->word) != lwc_error_ok)
			p->bad = true;
	} else if (c == '[') {
		p->s++;
		css_space(p);
		s->kind = S_ATTR;
		n = css_ident(p, b, sizeof(b));
		for (i = 0; i < n; i++)
			b[i] = tolower((unsigned char)b[i]);
		if (dom_string_create((uint8_t *)b, n, &s->name) != DOM_NO_ERR)
			p->bad = true;
		css_space(p);
		if (*p->s != ']') {
			if (strchr("~|^$*", *p->s) != NULL && *p->s != 0)
				s->op = *p->s++;
			else
				s->op = '=';
			if (*p->s++ != '=') {
				p->bad = true;
				return false;
			}
			css_space(p);
			if (*p->s == '"' || *p->s == '\'') {
				char q = *p->s++;
				char *v = s->value = malloc(strlen(p->s) + 1);
				if (v == NULL) {
					p->bad = true;
					return false;
				}
				while (*p->s != 0 && *p->s != q) {
					if (*p->s == '\\' && p->s[1] != 0)
						p->s++;
					*v++ = *p->s++;
				}
				*v = 0;
				if (*p->s != 0)
					p->s++;
			} else {
				css_ident(p, b, sizeof(b));
				s->value = strdup(b);
			}
			css_space(p);
			if ((*p->s | 32) == 'i' || (*p->s | 32) == 's') {
				s->nocase = (*p->s | 32) == 'i';
				p->s++;
				css_space(p);
			}
		}
		if (*p->s == ']')
			p->s++;
		else
			p->bad = true;
	} else if (c == ':') {
		p->s++;
		if (*p->s == ':') {
			p->s++;
			css_ident(p, b, sizeof(b));
			s->kind = S_NEVER;
			return !p->bad;
		}
		css_ident(p, b, sizeof(b));
		if (strcasecmp(b, "only-child") == 0 || strcasecmp(b, "only-of-type") == 0) {
			/* two in one */
			s->kind = b[5] == 'c' ? S_NTH : S_NTH_TYPE;
			s->b = 1;
			s->op = 'o';
			return true;
		}
		for (i = 0; i < sizeof(pseudos) / sizeof(pseudos[0]); i++)
			if (strcasecmp(b, pseudos[i].name) == 0)
				break;
		if (i == sizeof(pseudos) / sizeof(pseudos[0])) {
			p->bad = true;
			return false;
		}
		s->kind = pseudos[i].kind;
		s->a = pseudos[i].a;
		s->b = pseudos[i].b;
		if (*p->s == '(') {
			p->s++;
			if (s->kind == S_NOT || s->kind == S_IS || s->kind == S_HAS)
				s->sub = selector_parse(p, depth + 1);
			else
				parse_nth(p, s);
			css_space(p);
			if (*p->s == ')')
				p->s++;
			else
				p->bad = true;
		}
	} else if (c == '*') {
		p->s++;
		s->kind = S_TAG;
	} else {
		n = css_ident(p, b, sizeof(b));
		s->kind = S_TAG;
		if (n != 0 && lwc_intern_string(b, n, &s->word) != lwc_error_ok)
			p->bad = true;
	}
	return !p->bad;
}

static struct selector *selector_parse(struct parser *p, int depth)
{
	struct selector *first = NULL, **last = &first, *sel;
	int i;

	if (depth > 8) {
		p->bad = true;
		return NULL;
	}
	do {
		char join = 0;
		sel = calloc(1, sizeof(*sel));
		if (sel == NULL) {
			p->bad = true;
			return first;
		}
		*last = sel;
		last = &sel->next;
		css_space(p);
		if (strchr(">+~", *p->s) != NULL && *p->s != 0 && depth > 0) {
			join = *p->s++;         /* :has(> x) */
			css_space(p);
			struct part *g = realloc(sel->p, sizeof(*g));
			if (g == NULL) {
				p->bad = true;
				return first;
			}
			sel->p = g;
			memset(g, 0, sizeof(*g));
			g->s = calloc(1, sizeof(struct simple));
			if (g->s == NULL) {
				p->bad = true;
				return first;
			}
			g->n = 1;
			g->s->kind = S_SCOPE;
			sel->n = 1;
		}
		while (!p->bad) {
			struct part *g = realloc(sel->p, (sel->n + 1) * sizeof(*g)), *q;
			const char *before = p->s;
			if (g == NULL) {
				p->bad = true;
				break;
			}
			sel->p = g;
			q = &g[sel->n++];
			memset(q, 0, sizeof(*q));
			q->left = join;
			while (!p->bad && *p->s != 0 && !isspace((unsigned char)*p->s) &&
			       strchr(">+~,)", *p->s) == NULL) {
				struct simple *m = realloc(q->s, (q->n + 1) * sizeof(*m));
				if (m == NULL) {
					p->bad = true;
					break;
				}
				q->s = m;
				parse_simple(p, &q->s[q->n++], depth);
			}
			if (p->s == before) {
				p->bad = true;
				break;
			}
			join = isspace((unsigned char)*p->s) ? ' ' : 0;
			css_space(p);
			if (*p->s != 0 && strchr(">+~", *p->s) != NULL) {
				join = *p->s++;
				css_space(p);
			} else if (*p->s == 0 || *p->s == ',' || *p->s == ')') {
				break;
			}
		}
		/* matching goes from the last to the first; LEFT is stored with
		 * the right one of the two */
		for (i = 0; i < sel->n / 2; i++) {
			struct part x = sel->p[i];
			sel->p[i] = sel->p[sel->n - 1 - i];
			sel->p[sel->n - 1 - i] = x;
		}
	} while (!p->bad && *p->s == ',' && p->s++);
	return first;
}

static bool selector_match(struct jsthread *t, struct selector *sel, struct dom_node_internal *n,
		struct dom_node_internal *scope);

static bool attr_match(struct simple *s, struct dom_node_internal *n)
{
	dom_string *v = NULL;
	const char *a, *b = s->value;
	size_t la, lb, i;
	bool r = false;
	int (*cmp)(const char *, const char *, size_t) = s->nocase ? strncasecmp : strncmp;

	dom_element_get_attribute(n, s->name, &v);
	if (v == NULL)
		return false;
	if (s->op == 0) {
		dom_string_unref(v);
		return true;
	}
	a = dom_string_data(v);
	la = dom_string_byte_length(v);
	lb = strlen(b);
	switch (s->op) {
	case '=':
		r = la == lb && cmp(a, b, lb) == 0;
		break;
	case '^':
		r = lb != 0 && la >= lb && cmp(a, b, lb) == 0;
		break;
	case '$':
		r = lb != 0 && la >= lb && cmp(a + la - lb, b, lb) == 0;
		break;
	case '*':
		for (i = 0; lb != 0 && !r && i + lb <= la; i++)
			r = cmp(a + i, b, lb) == 0;
		break;
	case '~':
		r = lb != 0 && find_word(a, b, lb) != NULL;
		break;
	case '|':
		r = la >= lb && cmp(a, b, lb) == 0 && (la == lb || a[lb] == '-');
		break;
	}
	dom_string_unref(v);
	return r;
}

static int place(struct dom_node_internal *n, bool last, bool type)
{
	struct dom_node_internal *p = n;
	int i = 1;

	while ((p = last ? p->next : p->previous) != NULL)
		if (is_element(p) && (!type || dom_string_caseless_isequal(p->name, n->name)))
			i++;
	return i;
}

static bool nth_match(const struct simple *s, int i)
{
	i -= s->b;
	return s->a == 0 ? i == 0 : i % s->a == 0 && i / s->a >= 0;
}

static bool el_checked(struct dom_node_internal *n)
{
	dom_html_element_type type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	bool b = false;

	dom_html_element_get_tag_type(n, &type);
	if (type == DOM_HTML_ELEMENT_TYPE_INPUT)
		dom_html_input_element_get_checked((dom_html_input_element *)n, &b);
	else if (type == DOM_HTML_ELEMENT_TYPE_OPTION)
		dom_html_option_element_get_selected((dom_html_option_element *)n, &b);
	return b;
}

static bool simple_match(struct jsthread *t, struct simple *s, struct dom_node_internal *n,
		struct dom_node_internal *scope)
{
	struct dom_node_internal *p;
	bool b = false;

	switch (s->kind) {
	case S_TAG:
		return s->word == NULL || dom_string_caseless_lwc_isequal(n->name, s->word);
	case S_ID: {
		dom_string *id = NULL;
		dom_element_get_attribute(n, corestring_dom_id, &id);
		if (id != NULL) {
			b = dom_string_lwc_isequal(id, s->word);
			dom_string_unref(id);
		}
		return b;
	}
	case S_CLASS:
		dom_element_has_class((dom_element *)n, s->word, &b);
		return b;
	case S_ATTR:
		return attr_match(s, n);
	case S_NOT:
		return !selector_match(t, s->sub, n, scope);
	case S_IS:
		return s->sub == NULL || selector_match(t, s->sub, n, scope);
	case S_HAS:
		for (p = n->first_child; p != NULL;) {
			if (is_element(p) && selector_match(t, s->sub, p, n))
				return true;
			if (p->first_child != NULL) {
				p = p->first_child;
			} else {
				while (p != n && p->next == NULL)
					p = p->parent;
				p = p == n ? NULL : p->next;
			}
		}
		for (p = n->next; p != NULL; p = p->next)
			if (is_element(p) && s->sub->n > 1 && strchr("+~", s->sub->p[s->sub->n - 2].left ?: 'x') &&
			    selector_match(t, s->sub, p, n))
				return true;
		return false;
	case S_NTH:
	case S_NTH_TYPE:
		if (!nth_match(s, place(n, false, s->kind == S_NTH_TYPE)))
			return false;
		return s->op != 'o' || place(n, true, s->kind == S_NTH_TYPE) == 1;
	case S_NTH_LAST:
	case S_NTH_LAST_TYPE:
		return nth_match(s, place(n, true, s->kind == S_NTH_LAST_TYPE));
	case S_EMPTY:
		for (p = n->first_child; p != NULL; p = p->next)
			if (p->type != DOM_COMMENT_NODE)
				return false;
		return true;
	case S_CHECKED:
		return el_checked(n);
	case S_DISABLED:
	case S_ENABLED:
		dom_element_has_attribute(n, reflect_strings[A_disabled], &b);
		return b == (s->kind == S_DISABLED);
	case S_ROOT:
		return n->parent != NULL && n->parent->type == DOM_DOCUMENT_NODE;
	case S_SCOPE:
		return n == scope || (scope != NULL && scope->type == DOM_DOCUMENT_NODE && n->parent == scope);
	case S_FOCUS:
		return t->c->focus_type == HTML_FOCUS_TEXTAREA &&
			t->c->focus_owner.textarea->gadget != NULL &&
			t->c->focus_owner.textarea->gadget->node == (void *)n;
	case S_LINK:
		dom_element_has_attribute(n, corestring_dom_href, &b);
		return b;
	}
	return false;
}

static bool parts_match(struct jsthread *t, struct selector *sel, int i, struct dom_node_internal *n,
		struct dom_node_internal *scope)
{
	struct part *p = &sel->p[i];
	int j;

	for (j = 0; j < p->n; j++)
		if (!simple_match(t, &p->s[j], n, scope))
			return false;
	if (i + 1 == sel->n)
		return true;
	switch (p->left) {
	case '>':
		n = n->parent;
		return n != NULL && is_element(n) && parts_match(t, sel, i + 1, n, scope);
	case '+':
		for (n = n->previous; n != NULL && !is_element(n); n = n->previous)
			;
		return n != NULL && parts_match(t, sel, i + 1, n, scope);
	case '~':
		for (n = n->previous; n != NULL; n = n->previous)
			if (is_element(n) && parts_match(t, sel, i + 1, n, scope))
				return true;
		return false;
	default:
		for (n = n->parent; n != NULL && is_element(n); n = n->parent)
			if (parts_match(t, sel, i + 1, n, scope))
				return true;
		return false;
	}
}

static bool selector_match(struct jsthread *t, struct selector *sel, struct dom_node_internal *n,
		struct dom_node_internal *scope)
{
	for (; sel != NULL; sel = sel->next)
		if (parts_match(t, sel, 0, n, scope))
			return true;
	return false;
}

/* the last ones asked for */
#define CACHED 32
static struct { char *text; struct selector *sel; } selectors[CACHED];
static unsigned selector_next;

static struct selector *selector_get(JSContext *ctx, JSValueConst v)
{
	const char *s = JS_ToCString(ctx, v);
	struct parser p = { s, false };
	struct selector *sel;
	int i;

	if (s == NULL)
		return NULL;
	for (i = 0; i < CACHED; i++)
		if (selectors[i].text != NULL && strcmp(selectors[i].text, s) == 0) {
			JS_FreeCString(ctx, s);
			return selectors[i].sel;
		}
	sel = selector_parse(&p, 0);
	if (p.bad || *p.s != 0 || sel == NULL) {
		selector_free(sel);
		JS_ThrowSyntaxError(ctx, "'%s' is not a valid selector", s);
		JS_FreeCString(ctx, s);
		return NULL;
	}
	i = selector_next++ % CACHED;
	free(selectors[i].text);
	selector_free(selectors[i].sel);
	selectors[i].text = strdup(s);
	selectors[i].sel = sel;
	JS_FreeCString(ctx, s);
	return sel;
}

static struct dom_node_internal *next_in(struct dom_node_internal *p, struct dom_node_internal *top)
{
	if (p->first_child != NULL)
		return p->first_child;
	while (p != top && p->next == NULL)
		p = p->parent;
	return p == top ? NULL : p->next;
}

METHODM(node_query)
{
	struct selector *sel;
	struct dom_node_internal *p;
	JSValue v = JS_NULL;
	uint32_t i = 0;
	NODE(n);

	sel = selector_get(ctx, argv[0]);
	if (sel == NULL)
		return JS_EXCEPTION;
	if (magic == 0 && sel->next == NULL && sel->n == 1 && sel->p->n == 1 &&
	    sel->p->s->kind == S_ID && RAW(n)->type == DOM_DOCUMENT_NODE) {
		dom_string *id;
		dom_element *e = NULL;
		if (dom_string_create_interned((const uint8_t *)lwc_string_data(sel->p->s->word),
				lwc_string_length(sel->p->s->word), &id) == DOM_NO_ERR) {
			dom_document_get_element_by_id(n, id, &e);
			dom_string_unref(id);
		}
		return js_wrap_unref(t, (dom_node *)e);
	}
	if (magic == 1) {
		v = js_list(t);
		if (JS_IsException(v))
			return v;
	}
	for (p = RAW(n)->first_child; p != NULL; p = next_in(p, RAW(n))) {
		if (!is_element(p) || !selector_match(t, sel, p, RAW(n)))
			continue;
		if (magic == 0)
			return js_wrap(t, (dom_node *)p);
		js_add(t, v, &i, p);
	}
	return v;
}

METHODM(el_matches)
{
	struct selector *sel;
	struct dom_node_internal *p;
	NODE(n);

	sel = selector_get(ctx, argv[0]);
	if (sel == NULL)
		return JS_EXCEPTION;
	if (magic == 0)
		return JS_NewBool(ctx, selector_match(t, sel, RAW(n), RAW(n)));
	for (p = RAW(n); p != NULL && is_element(p); p = p->parent)
		if (selector_match(t, sel, p, RAW(n)))
			return js_wrap(t, (dom_node *)p);
	return JS_NULL;
}

/* 0: by tag, 1: by class(es), 2: by name */
METHODM(node_get_all)
{
	struct dom_node_internal *p;
	lwc_string *w[8];
	const char *s, *q;
	int nw = 0, k;
	JSValue v;
	uint32_t i = 0;
	NODE(n);

	s = JS_ToCString(ctx, argv[0]);
	if (s == NULL)
		return JS_EXCEPTION;
	v = js_list(t);
	for (q = s; *q != 0 && nw < 8 && !JS_IsException(v);) {
		size_t l;
		while (magic == 1 && isspace((unsigned char)*q))
			q++;
		l = magic == 1 ? strcspn(q, " \t\r\n\f") : strlen(q);
		if (l != 0 && lwc_intern_string(q, l, &w[nw]) == lwc_error_ok)
			nw++;
		q += l;
	}
	for (p = RAW(n)->first_child; p != NULL && nw != 0; p = next_in(p, RAW(n))) {
		bool b = true;
		if (!is_element(p))
			continue;
		if (magic == 0) {
			b = strcmp(s, "*") == 0 || dom_string_caseless_lwc_isequal(p->name, w[0]);
		} else if (magic == 1) {
			for (k = 0; k < nw && b; k++)
				dom_element_has_class((dom_element *)p, w[k], &b);
		} else {
			dom_string *name = NULL;
			dom_element_get_attribute(p, reflect_strings[A_name], &name);
			b = name != NULL && dom_string_lwc_isequal(name, w[0]);
			if (name != NULL)
				dom_string_unref(name);
		}
		if (b)
			js_add(t, v, &i, p);
	}
	for (k = 0; k < nw; k++)
		lwc_string_unref(w[k]);
	JS_FreeCString(ctx, s);
	return v;
}

/******************************************************************************
 * HTML from and to text
 ******************************************************************************/

struct text { char *s; size_t n, room; bool bad; };

static void put(struct text *b, const char *s, size_t n)
{
	if (b->n + n > b->room) {
		size_t room = (b->n + n) * 3 / 2 + 256;
		char *g = realloc(b->s, room);
		if (g == NULL) {
			b->bad = true;
			return;
		}
		b->s = g;
		b->room = room;
	}
	memcpy(b->s + b->n, s, n);
	b->n += n;
}

static void put_escaped(struct text *b, dom_string *str, bool attribute)
{
	const char *s = dom_string_data(str), *e = s + dom_string_byte_length(str), *p;

	while (s < e) {
		for (p = s; p < e && *p != '&' && *p != '<' && *p != '>' && *p != '"'; p++)
			;
		put(b, s, p - s);
		if (p == e)
			break;
		if (*p == '&')
			put(b, "&amp;", 5);
		else if (*p == '"' && attribute)
			put(b, "&quot;", 6);
		else if (*p == '<' && !attribute)
			put(b, "&lt;", 4);
		else if (*p == '>' && !attribute)
			put(b, "&gt;", 4);
		else
			put(b, p, 1);
		s = p + 1;
	}
}

static const char *const no_end[] = {
	"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr"
};

static void put_node(struct text *b, struct dom_node_internal *n, bool itself, bool raw)
{
	struct dom_node_internal *p;
	char name[64];
	size_t i, len = 0;

	if (n->type == DOM_TEXT_NODE || n->type == DOM_CDATA_SECTION_NODE) {
		if (n->value != NULL) {
			if (raw)
				put(b, dom_string_data(n->value), dom_string_byte_length(n->value));
			else
				put_escaped(b, n->value, false);
		}
		return;
	}
	if (n->type == DOM_COMMENT_NODE) {
		put(b, "<!--", 4);
		if (n->value != NULL)
			put(b, dom_string_data(n->value), dom_string_byte_length(n->value));
		put(b, "-->", 3);
		return;
	}
	if (is_element(n)) {
		const char *s = dom_string_data(n->name);
		for (; len < sizeof(name) - 1 && s[len] != 0; len++)
			name[len] = tolower((unsigned char)s[len]);
		name[len] = 0;
		raw = strcmp(name, "script") == 0 || strcmp(name, "style") == 0;
	}
	if (itself && is_element(n)) {
		dom_namednodemap *map = NULL;
		uint32_t k, size = 0;
		put(b, "<", 1);
		put(b, name, len);
		dom_node_get_attributes(n, &map);
		if (map != NULL)
			dom_namednodemap_get_length(map, &size);
		for (k = 0; k < size; k++) {
			dom_node *a = NULL;
			dom_string *s = NULL;
			dom_namednodemap_item(map, k, &a);
			if (a == NULL)
				continue;
			dom_node_get_node_name(a, &s);
			put(b, " ", 1);
			if (s != NULL) {
				put(b, dom_string_data(s), dom_string_byte_length(s));
				dom_string_unref(s);
			}
			s = NULL;
			dom_node_get_node_value(a, &s);
			put(b, "=\"", 2);
			if (s != NULL) {
				put_escaped(b, s, true);
				dom_string_unref(s);
			}
			put(b, "\"", 1);
			dom_node_unref(a);
		}
		if (map != NULL)
			dom_namednodemap_unref(map);
		put(b, ">", 1);
		for (i = 0; i < sizeof(no_end) / sizeof(no_end[0]); i++)
			if (strcmp(no_end[i], name) == 0)
				return;
	}
	for (p = n->first_child; p != NULL; p = p->next)
		put_node(b, p, true, raw);
	if (itself && is_element(n)) {
		put(b, "</", 2);
		put(b, name, len);
		put(b, ">", 1);
	}
}

GETM(el_get_html)
{
	struct text b = { 0 };
	JSValue v;
	NODE(n);

	put_node(&b, RAW(n), magic, false);
	v = b.bad ? JS_ThrowOutOfMemory(ctx) : JS_NewStringLen(ctx, b.s != NULL ? b.s : "", b.n);
	free(b.s);
	return v;
}

/* Parse text for the inside of an element of the name PARENT; the nodes go
 * into DEST before BEFORE */
static bool parse_into(struct jsthread *t, const char *s, size_t size, dom_string *parent,
		dom_node *dest, dom_node *before)
{
	bool stay = t->c->scripts_stay;
	static const struct { const char *parent, *start; int down; } around[] = {
		{ "table", "<table>", 1 }, { "tbody", "<table><tbody>", 2 }, { "thead", "<table><thead>", 2 },
		{ "tfoot", "<table><tfoot>", 2 }, { "tr", "<table><tbody><tr>", 3 },
		{ "colgroup", "<table><colgroup>", 2 }, { "select", "<select>", 1 },
	};
	dom_hubbub_parser_params params = { .enc = "UTF-8", .fix_enc = true };
	dom_hubbub_parser *parser = NULL;
	dom_document_fragment *fragment = NULL;
	struct dom_node_internal *p, *next;
	dom_node *r;
	int down = 0;
	size_t i;
	bool ok = false;

	if (memchr(s, '<', size) == NULL && memchr(s, '&', size) == NULL) {
		/* only text */
		dom_string *str = NULL;
		dom_text *text = NULL;
		if (size == 0)
			return true;
		if (dom_string_create((const uint8_t *)s, size, &str) != DOM_NO_ERR)
			return false;
		dom_document_create_text_node(t->c->document, str, &text);
		dom_string_unref(str);
		if (text == NULL)
			return false;
		r = NULL;
		if (before != NULL)
			dom_node_insert_before(dest, text, before, &r);
		else
			dom_node_append_child(dest, text, &r);
		if (r != NULL)
			dom_node_unref(r);
		dom_node_unref(text);
		return true;
	}

	if (dom_hubbub_fragment_parser_create(&params, t->c->document, &parser, &fragment) != DOM_HUBBUB_OK)
		return false;
	dom_hubbub_parser_parse_chunk(parser, (const uint8_t *)"<!DOCTYPE html><body>", 21);
	for (i = 0; parent != NULL && i < sizeof(around) / sizeof(around[0]); i++)
		if (strcasecmp(around[i].parent, dom_string_data(parent)) == 0) {
			down = around[i].down;
			dom_hubbub_parser_parse_chunk(parser, (const uint8_t *)around[i].start,
					strlen(around[i].start));
			break;
		}
	if (dom_hubbub_parser_parse_chunk(parser, (const uint8_t *)s, size) == DOM_HUBBUB_OK &&
	    dom_hubbub_parser_completed(parser) == DOM_HUBBUB_OK) {
		/* html, body, and what was put around */
		for (p = RAW(fragment)->first_child; p != NULL && !is_element(p); p = p->next)
			;
		if (p != NULL)
			p = p->last_child;
		while (down-- > 0 && p != NULL)
			for (p = p->first_child; p != NULL && !is_element(p); p = p->next)
				;
		ok = true;
		t->c->scripts_stay = true;
		for (p = p != NULL ? p->first_child : NULL; p != NULL; p = next) {
			next = p->next;
			r = NULL;
			if (before != NULL)
				dom_node_insert_before(dest, p, before, &r);
			else
				dom_node_append_child(dest, p, &r);
			if (r == NULL) {
				ok = false;
				break;
			}
			dom_node_unref(r);
		}
	}
	t->c->scripts_stay = stay;
	dom_hubbub_parser_destroy(parser);
	dom_node_unref(fragment);
	return ok;
}

SETM(el_set_html)
{
	size_t size;
	const char *s;
	bool ok;
	NODE(n);

	(void)magic;
	if (JS_IsNull(val)) {
		remove_children(n);
		changed(t, n, HTML_CHANGED_CHILDREN);
		return JS_UNDEFINED;
	}
	s = JS_ToCStringLen(ctx, &size, val);
	if (s == NULL)
		return JS_EXCEPTION;
	remove_children(n);
	ok = parse_into(t, s, size, RAW(n)->name, n, NULL);
	JS_FreeCString(ctx, s);
	changed(t, n, HTML_CHANGED_CHILDREN);
	return ok ? JS_UNDEFINED : JS_ThrowOutOfMemory(ctx);
}

/* parse(text, parent, before): also for insertAdjacentHTML */
METHOD(d_parse)
{
	struct jsthread *t = js_thread(ctx);
	size_t size;
	const char *s;
	dom_node *n = js_node(ctx, argv[1]);

	if (n == NULL)
		return JS_EXCEPTION;
	s = JS_ToCStringLen(ctx, &size, argv[0]);
	if (s == NULL)
		return JS_EXCEPTION;
	parse_into(t, s, size, is_element(RAW(n)) ? RAW(n)->name : NULL, n,
			argc > 2 ? js_node_opt(argv[2]) : NULL);
	JS_FreeCString(ctx, s);
	changed(t, n, HTML_CHANGED_CHILDREN);
	return JS_UNDEFINED;
}

/******************************************************************************
 * Document
 ******************************************************************************/

/* 0: element, 1: text, 2: comment, 3: fragment */
METHODM(doc_create)
{
	dom_document *doc;
	dom_node *r = NULL;
	dom_string *s = NULL;
	NODE(n);

	doc = t->c->document;
	(void)n;
	if (magic != 3) {
		s = js_dom_str(ctx, argc > 0 ? argv[0] : JS_UNDEFINED);
		if (s == NULL)
			return JS_EXCEPTION;
	}
	switch (magic) {
	case 0: {
		const char *p = dom_string_data(s);
		if (!isalpha((unsigned char)*p) || p[strcspn(p, " <>/\t\n")] != 0) {
			dom_string_unref(s);
			return JS_ThrowTypeError(ctx, "InvalidCharacterError");
		}
		dom_document_create_element(doc, s, &r);
		break;
	}
	case 1:
		dom_document_create_text_node(doc, s, &r);
		break;
	case 2:
		dom_document_create_comment(doc, s, &r);
		break;
	case 3:
		dom_document_create_document_fragment(doc, &r);
		break;
	}
	if (s != NULL)
		dom_string_unref(s);
	if (r == NULL)
		return JS_ThrowOutOfMemory(ctx);
	return js_wrap_unref(t, r);
}

/* the ids of a page are names for scripts, too */
static JS_BOOL js_named(JSContext *ctx, JSAtom name, JSValue *v)
{
	struct jsthread *t = js_thread(ctx);
	const char *s;
	dom_string *id = NULL;
	dom_element *e = NULL;

	if (t == NULL || t->closed || t->c == NULL || t->c->document == NULL || (s = JS_AtomToCString(ctx, name)) == NULL)
		return false;
	if (dom_string_create_interned((const uint8_t *)s, strlen(s), &id) == DOM_NO_ERR) {
		dom_document_get_element_by_id(t->c->document, id, &e);
		dom_string_unref(id);
	}
	JS_FreeCString(ctx, s);
	if (e == NULL)
		return false;
	*v = js_wrap_unref(t, (dom_node *)e);
	return true;
}

METHOD(doc_by_id)
{
	dom_string *s;
	dom_element *e = NULL;
	NODE(n);

	s = js_dom_str(ctx, argv[0]);
	if (s == NULL)
		return JS_EXCEPTION;
	if (RAW(n)->type == DOM_DOCUMENT_NODE)
		dom_document_get_element_by_id(n, s, &e);
	dom_string_unref(s);
	return js_wrap_unref(t, (dom_node *)e);
}

static struct dom_node_internal *child_named(struct dom_node_internal *p, lwc_string *name)
{
	for (p = p != NULL ? p->first_child : NULL; p != NULL; p = p->next)
		if (is_element(p) && (name == NULL || dom_string_caseless_lwc_isequal(p->name, name)))
			return p;
	return NULL;
}

GETM(doc_part)
{
	struct dom_node_internal *p;
	NODE(n);

	p = child_named(RAW(n), NULL);
	if (magic == 1)
		p = child_named(p, corestring_lwc_head);
	else if (magic == 2)
		p = child_named(p, corestring_lwc_body);
	return js_wrap(t, (dom_node *)p);
}

GET(doc_script)
{
	NODE(n);
	(void)n;
	return js_wrap(t, t->c->script_node);
}

GET(doc_get_cookie)
{
	char *s;
	JSValue v;
	NODE(n);

	(void)n;
	s = urldb_get_cookie(content_get_url(&t->c->base), false);
	v = JS_NewString(ctx, s != NULL ? s : "");
	free(s);
	return v;
}

SET(doc_set_cookie)
{
	const char *s;
	NODE(n);

	(void)n;
	s = JS_ToCString(ctx, val);
	if (s == NULL)
		return JS_EXCEPTION;
	urldb_set_cookie(s, content_get_url(&t->c->base), NULL);
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

METHODM(doc_write)
{
	int i;
	NODE(n);

	(void)n;
	/* only while the page is being read: later it would replace the page */
	if (t->c->parser == NULL || t->c->parse_completed)
		return JS_UNDEFINED;
	for (i = 0; i < argc; i++) {
		size_t size;
		const char *s = JS_ToCStringLen(ctx, &size, argv[i]);
		if (s == NULL)
			return JS_EXCEPTION;
		dom_hubbub_parser_insert_chunk(t->c->parser, (const uint8_t *)s, size);
		JS_FreeCString(ctx, s);
	}
	if (magic)
		dom_hubbub_parser_insert_chunk(t->c->parser, (const uint8_t *)"\n", 1);
	return JS_UNDEFINED;
}

/******************************************************************************
 * Places on the page
 ******************************************************************************/

/* a pixel of the page is one of the screen at 90 dpi, which is 100 % */
static int to_css(struct jsthread *t, int v)
{
	int dpi = FIXTOINT(t->c->unit_len_ctx.device_dpi);
	return dpi == 90 || dpi == 0 ? v : v * 90 / dpi;
}

static int from_css(struct jsthread *t, int v)
{
	int dpi = FIXTOINT(t->c->unit_len_ctx.device_dpi);
	return dpi == 90 || dpi == 0 ? v : v * dpi / 90;
}

static void scroll_of(struct jsthread *t, int *x, int *y)
{
	*x = *y = 0;
	if (t->bw != NULL && t->bw->window != NULL)
		guit->window->get_scroll(t->bw->window, x, y);
}

static struct box *place_box(struct jsthread *t, dom_node *n)
{
	if (t->c->changed != 0)
		html_rebuild(t->c);
	return t->c->had_initial_layout ? box_for_node(n) : NULL;
}

static bool hidden_by_script(struct dom_node_internal *n)
{
	dom_string *s = style_attr((dom_node *)n);
	size_t from, val, end, next;
	bool r = false;

	if (s != NULL) {
		if (style_find(dom_string_data(s), "display", &from, &val, &end, &next))
			r = strncasecmp(dom_string_data(s) + val, "none", 4) == 0;
		dom_string_unref(s);
	}
	return r;
}

/* rect(node) -> [x, y, width, height] on the page in CSS pixels, or null;
 * rect(node, 1): the inside of the border, and what is scrolled in there:
 * [left, top, width, height, scrollLeft, scrollTop, scrollWidth, scrollHeight] */
METHOD(d_rect)
{
	struct jsthread *t = js_thread(ctx);
	dom_node *n = js_node(ctx, argv[0]);
	struct box *box, *b;
	struct rect r, u;
	int v[8], i, count = 4;
	JSValue a;

	if (n == NULL)
		return JS_EXCEPTION;
	box = place_box(t, n);
	if (box == NULL && !t->c->had_initial_layout) {
		/* before there are any places: a guess, so that nothing seems hidden */
		struct dom_node_internal *p;
		int w = 640, h = 480;
		if (t->bw != NULL)
			browser_window_get_dimensions(t->bw, &w, &h);
		for (p = RAW(n); p != NULL && is_element(p); p = p->parent)
			if (hidden_by_script(p))
				return JS_NULL;
		if (!in_document(t, n))
			return JS_NULL;
		a = JS_NewArray(ctx);
		for (i = 0; i < 8; i++)
			JS_SetPropertyUint32(ctx, a, i, JS_NewInt32(ctx, i == 2 || (argc > 1 && i == 6) ? w :
					i == 3 || (argc > 1 && i == 7) ? 16 : 0));
		return a;
	}
	if (box == NULL)
		return JS_NULL;
	if (argc > 1) {
		v[0] = box->border[LEFT].width;
		v[1] = box->border[TOP].width;
		v[2] = box->padding[LEFT] + box->width + box->padding[RIGHT];
		v[3] = box->padding[TOP] + box->height + box->padding[BOTTOM];
		v[4] = scrollbar_get_offset(box->scroll_x);
		v[5] = scrollbar_get_offset(box->scroll_y);
		v[6] = max(v[2], box->descendant_x1);
		v[7] = max(v[3], box->descendant_y1);
		count = 8;
	} else {
		box_bounds(box, &r);
		if (box->type == BOX_INLINE && box->inline_end != NULL)
			for (b = box; b != NULL && b != box->inline_end; b = b->next) {
				if (b->type == BOX_INLINE && b == box)
					continue;
				box_bounds(b, &u);
				r.x0 = min(r.x0, u.x0);
				r.y0 = min(r.y0, u.y0);
				r.x1 = max(r.x1, u.x1);
				r.y1 = max(r.y1, u.y1);
			}
		if (box->type != BOX_INLINE) {
			r.x0 -= box->border[LEFT].width;
			r.y0 -= box->border[TOP].width;
			r.x1 += box->border[RIGHT].width;
			r.y1 += box->border[BOTTOM].width;
		}
		v[0] = r.x0;
		v[1] = r.y0;
		v[2] = r.x1 - r.x0;
		v[3] = r.y1 - r.y0;
	}
	a = JS_NewArray(ctx);
	for (i = 0; i < count; i++)
		JS_SetPropertyUint32(ctx, a, i, JS_NewInt32(ctx, to_css(t, v[i])));
	return a;
}

/* view() -> [scrollX, scrollY, innerWidth, innerHeight, page width, page height] */
METHOD(d_view)
{
	struct jsthread *t = js_thread(ctx);
	int v[6] = { 0, 0, 640, 480, 0, 0 }, i;
	JSValue a = JS_NewArray(ctx);

	scroll_of(t, &v[0], &v[1]);
	if (t->bw != NULL)
		browser_window_get_dimensions(t->bw, &v[2], &v[3]);
	if (t->c->had_initial_layout) {
		if (t->c->changed != 0)
			html_rebuild(t->c);
		v[4] = t->c->base.width;
		v[5] = t->c->base.height;
	}
	for (i = 0; i < 6; i++)
		JS_SetPropertyUint32(ctx, a, i, JS_NewInt32(ctx, to_css(t, v[i])));
	return a;
}

/* scroll(x, y[, node]) */
METHOD(d_scroll)
{
	struct jsthread *t = js_thread(ctx);
	union content_msg_data msg;
	int x = 0, y = 0;
	struct box *box;

	JS_ToInt32(ctx, &x, argv[0]);
	JS_ToInt32(ctx, &y, argv[1]);
	x = from_css(t, x);
	y = from_css(t, y);
	if (argc > 2 && js_node_opt(argv[2]) != NULL) {
		box = place_box(t, js_node_opt(argv[2]));
		if (box != NULL && box->scroll_x != NULL)
			scrollbar_set(box->scroll_x, x, false);
		if (box != NULL && box->scroll_y != NULL)
			scrollbar_set(box->scroll_y, y, false);
		return JS_UNDEFINED;
	}
	if (t->c->bw == NULL || !t->c->had_initial_layout)
		return JS_UNDEFINED;
	if (t->c->changed != 0)
		html_rebuild(t->c);
	msg.scroll.area = false;
	msg.scroll.x0 = max(x, 0);
	msg.scroll.y0 = max(y, 0);
	content_broadcast(&t->c->base, CONTENT_MSG_SCROLL, &msg);
	return JS_UNDEFINED;
}

/* at(x, y): the element there */
METHOD(d_at)
{
	struct jsthread *t = js_thread(ctx);
	struct box *box = t->c->layout, *found = NULL;
	int x = 0, y = 0, bx = 0, by = 0, sx, sy;

	JS_ToInt32(ctx, &x, argv[0]);
	JS_ToInt32(ctx, &y, argv[1]);
	if (box == NULL || !t->c->had_initial_layout)
		return JS_NULL;
	scroll_of(t, &sx, &sy);
	x = from_css(t, x) + sx;
	y = from_css(t, y) + sy;
	bx = box->margin[LEFT];
	by = box->margin[TOP];
	while (box != NULL) {
		if (box->node != NULL && is_element(RAW(box->node)) && box->style != NULL &&
		    css_computed_visibility(box->style) != CSS_VISIBILITY_HIDDEN)
			found = box;
		else if (box->node == NULL && box->type == BOX_TEXT && box_inline_around(box) != NULL)
			found = box_inline_around(box);
		box = box_at_point(&t->c->unit_len_ctx, box, x, y, &bx, &by);
	}
	return found != NULL ? js_wrap(t, found->node) : JS_NULL;
}

/* computed(node, name): a few that scripts ask for, undefined for others */
METHOD(d_computed)
{
	static const char *const displays[] = {
		"inherit", "inline", "block", "list-item", "run-in", "inline-block", "table", "inline-table",
		"table-row-group", "table-header-group", "table-footer-group", "table-row", "table-column-group",
		"table-column", "table-cell", "table-caption", "none", "flex", "inline-flex", "grid", "inline-grid" };
	static const char *const positions[] = { "inherit", "static", "relative", "absolute", "fixed", "sticky" };
	struct jsthread *t = js_thread(ctx);
	dom_node *n = js_node(ctx, argv[0]);
	const char *name, *r = NULL;
	char b[48];
	struct box *box;
	css_color color;
	css_fixed len = 0;
	css_unit unit = CSS_UNIT_PX;
	unsigned i;

	if (n == NULL)
		return JS_EXCEPTION;
	name = JS_ToCString(ctx, argv[1]);
	if (name == NULL)
		return JS_EXCEPTION;
	box = place_box(t, n);
	if (name[0] == '-' && name[1] == '-') {
		size_t l = 0;
		char *v = nscss_custom_property(n, name, &l);
		JSValue s = JS_NewStringLen(ctx, v != NULL ? v : "", l);
		free(v);
		JS_FreeCString(ctx, name);
		return s;
	}
	if (box == NULL || box->style == NULL) {
		if (strcmp(name, "display") == 0 && t->c->had_initial_layout) {
			r = "none";
		} else if (!t->c->had_initial_layout && hidden_by_script(RAW(n)) == false &&
				strcmp(name, "width") == 0) {
			int w = 640, h;         /* as d_rect() guesses */
			if (t->bw != NULL)
				browser_window_get_dimensions(t->bw, &w, &h);
			snprintf(b, sizeof(b), "%dpx", w);
			r = b;
		}
	} else if (strcmp(name, "display") == 0) {
		i = css_computed_display_static(box->style);
		r = i < sizeof(displays) / sizeof(displays[0]) ? displays[i] : "block";
	} else if (strcmp(name, "position") == 0) {
		i = css_computed_position(box->style);
		r = i < sizeof(positions) / sizeof(positions[0]) ? positions[i] : "static";
	} else if (strcmp(name, "visibility") == 0) {
		r = css_computed_visibility(box->style) == CSS_VISIBILITY_HIDDEN ? "hidden" : "visible";
	} else if (strcmp(name, "opacity") == 0) {
		css_computed_opacity(box->style, &len);
		snprintf(b, sizeof(b), "%g", FIXTOFLT(len));
		r = b;
	} else if (strcmp(name, "color") == 0 || strcmp(name, "background-color") == 0) {
		if (name[0] == 'c')
			css_computed_color(box->style, &color);
		else if (css_computed_background_color(box->style, &color) != CSS_BACKGROUND_COLOR_COLOR)
			color = 0;
		if (color >> 24 == 255)
			snprintf(b, sizeof(b), "rgb(%d, %d, %d)", (int)(color >> 16 & 255),
					(int)(color >> 8 & 255), (int)(color & 255));
		else
			snprintf(b, sizeof(b), "rgba(%d, %d, %d, %.3g)", (int)(color >> 16 & 255),
					(int)(color >> 8 & 255), (int)(color & 255), (color >> 24) / 255.0);
		r = b;
	} else if (strcmp(name, "font-size") == 0) {
		css_computed_font_size(box->style, &len, &unit);
		snprintf(b, sizeof(b), "%gpx", FIXTOFLT(css_unit_len2css_px(box->style,
				&t->c->unit_len_ctx, len, unit)));
		r = b;
	} else if (strcmp(name, "width") == 0 || strcmp(name, "height") == 0) {
		snprintf(b, sizeof(b), "%dpx", to_css(t, name[0] == 'w' ? box->width : box->height));
		r = b;
	} else if (strncmp(name, "margin-", 7) == 0 || strncmp(name, "padding-", 8) == 0) {
		const char *side = strchr(name, '-') + 1;
		int k = side[0] == 't' ? TOP : side[0] == 'r' ? RIGHT : side[0] == 'b' ? BOTTOM : LEFT;
		int v = name[0] == 'm' ? box->margin[k] : box->padding[k];
		snprintf(b, sizeof(b), "%dpx", v == INT_MIN ? 0 : to_css(t, v));
		r = b;
	}
	JS_FreeCString(ctx, name);
	return r != NULL ? JS_NewString(ctx, r) : JS_UNDEFINED;
}

/******************************************************************************
 * Forms
 ******************************************************************************/

/* libdom's own function leaves references behind */
static dom_string *select_value(struct dom_node_internal *n)
{
	struct dom_node_internal *p, *first = NULL, *found = NULL;
	dom_string *s = NULL;

	for (p = n->first_child; p != NULL && found == NULL; p = next_in(p, n)) {
		dom_html_element_type type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
		if (is_element(p))
			dom_html_element_get_tag_type(p, &type);
		if (type != DOM_HTML_ELEMENT_TYPE_OPTION)
			continue;
		if (first == NULL)
			first = p;
		if (el_checked(p))
			found = p;
	}
	if (found == NULL)
		found = first;
	if (found != NULL)
		dom_html_option_element_get_value((dom_html_option_element *)found, &s);
	return s;
}

GET(el_get_value)
{
	dom_html_element_type type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	dom_string *s = NULL;
	NODE(n);

	if (!is_element(RAW(n)))
		return JS_UNDEFINED;
	dom_html_element_get_tag_type(n, &type);
	switch (type) {
	case DOM_HTML_ELEMENT_TYPE_INPUT:
		dom_html_input_element_get_value((dom_html_input_element *)n, &s);
		break;
	case DOM_HTML_ELEMENT_TYPE_TEXTAREA:
		dom_html_text_area_element_get_value((dom_html_text_area_element *)n, &s);
		break;
	case DOM_HTML_ELEMENT_TYPE_SELECT:
		s = select_value(RAW(n));
		break;
	case DOM_HTML_ELEMENT_TYPE_OPTION:
		dom_html_option_element_get_value((dom_html_option_element *)n, &s);
		break;
	default:
		dom_element_get_attribute(n, reflect_strings[A_value], &s);
	}
	return s != NULL ? js_str_null(ctx, s) : JS_NewStringLen(ctx, "", 0);
}

SET(el_set_value)
{
	dom_html_element_type type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	dom_string *s;
	struct dom_node_internal *p;
	NODE(n);

	if (!is_element(RAW(n)))
		return JS_UNDEFINED;
	s = JS_IsNull(val) ? NULL : js_dom_str(ctx, val);
	if (s == NULL && !JS_IsNull(val))
		return JS_EXCEPTION;
	if (s == NULL && dom_string_create((const uint8_t *)"", 0, &s) != DOM_NO_ERR)
		return JS_ThrowOutOfMemory(ctx);
	dom_html_element_get_tag_type(n, &type);
	switch (type) {
	case DOM_HTML_ELEMENT_TYPE_INPUT:
		/* the text field on the page follows by itself */
		dom_html_input_element_set_value((dom_html_input_element *)n, s);
		if (box_for_node(n) == NULL || box_for_node(n)->gadget == NULL ||
		    box_for_node(n)->gadget->type != GADGET_TEXTBOX)
			changed(t, n, HTML_CHANGED_TEXT);
		break;
	case DOM_HTML_ELEMENT_TYPE_TEXTAREA:
		dom_html_text_area_element_set_value((dom_html_text_area_element *)n, s);
		break;
	case DOM_HTML_ELEMENT_TYPE_SELECT:
		for (p = RAW(n)->first_child; p != NULL; p = next_in(p, RAW(n))) {
			dom_html_element_type pt = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
			dom_string *v = NULL;
			if (is_element(p))
				dom_html_element_get_tag_type(p, &pt);
			if (pt != DOM_HTML_ELEMENT_TYPE_OPTION)
				continue;
			dom_html_option_element_get_value((dom_html_option_element *)p, &v);
			dom_html_option_element_set_selected((dom_html_option_element *)p,
					v != NULL && dom_string_isequal(v, s));
			if (v != NULL)
				dom_string_unref(v);
		}
		changed(t, n, HTML_CHANGED_TEXT);
		break;
	default:
		set_attribute(t, n, reflect_strings[A_value], s);
	}
	dom_string_unref(s);
	return JS_UNDEFINED;
}

GET(el_get_checked)
{
	NODE(n);
	return JS_NewBool(ctx, is_element(RAW(n)) && el_checked(RAW(n)));
}

SET(el_set_checked)
{
	dom_html_element_type type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	bool on = JS_ToBool(ctx, val);
	struct box *box;
	NODE(n);

	if (!is_element(RAW(n)))
		return JS_UNDEFINED;
	dom_html_element_get_tag_type(n, &type);
	if (type == DOM_HTML_ELEMENT_TYPE_INPUT) {
		dom_html_input_element_set_checked((dom_html_input_element *)n, on);
		box = box_for_node(n);
		if (box != NULL && box->gadget != NULL && t->c->changed == 0) {
			if (box->gadget->type == GADGET_RADIO && on) {
				form_radio_set(box->gadget);
			} else {
				box->gadget->selected = on;
				html__redraw_a_box(t->c, box);
			}
		}
	} else if (type == DOM_HTML_ELEMENT_TYPE_OPTION) {
		dom_html_option_element_set_selected((dom_html_option_element *)n, on);
		changed(t, n, HTML_CHANGED_TEXT);
	}
	return JS_UNDEFINED;
}

/* focus(node, on) */
METHOD(d_focus)
{
	struct jsthread *t = js_thread(ctx);
	dom_node *n = js_node(ctx, argv[0]);
	struct box *box;

	if (n == NULL)
		return JS_EXCEPTION;
	box = place_box(t, n);
	if (box == NULL || box->gadget == NULL || t->c->bw == NULL)
		return JS_FALSE;
	if (box->gadget->type != GADGET_TEXTBOX && box->gadget->type != GADGET_PASSWORD &&
	    box->gadget->type != GADGET_TEXTAREA)
		return JS_FALSE;
	if (box->gadget->data.text.ta != NULL)
	{
		t->c->rebuild_lock++;   /* prelude.js tells the listeners */
		textarea_set_caret(box->gadget->data.text.ta, JS_ToBool(ctx, argv[1]) ? 0 : -1);
		t->c->rebuild_lock--;
	}
	return JS_TRUE;
}

GET(doc_active)
{
	NODE(n);
	if (t->c->focus_type == HTML_FOCUS_TEXTAREA && t->c->focus_owner.textarea->gadget != NULL)
		return js_wrap(t, t->c->focus_owner.textarea->gadget->node);
	return doc_part(ctx, this_val, 2);
	(void)n;
}

/* submit(form) */
static void submit_later(void *p)
{
	struct jsthread *t = p;
	struct form *f;
	dom_node *n = t->submit;

	t->submit = NULL;
	if (n == NULL)
		return;
	if (!t->closed && t->c->bw != NULL) {
		if (t->c->changed != 0)
			html_rebuild(t->c);
		for (f = t->c->forms; f != NULL && f->node != n; f = f->prev)
			;
		dom_node_unref(n);
		if (f != NULL)
			form_submit(content_get_url(&t->c->base),
				browser_window_find_target(t->c->bw, f->target, 0), f, NULL);
	} else {
		dom_node_unref(n);
	}
}

METHOD(d_submit)
{
	struct jsthread *t = js_thread(ctx);
	dom_node *n = js_node(ctx, argv[0]);

	if (n == NULL)
		return JS_EXCEPTION;
	if (t->submit != NULL)
		dom_node_unref(t->submit);
	t->submit = dom_node_ref(n);
	guit->misc->schedule(0, submit_later, t);
	return JS_UNDEFINED;
}

/******************************************************************************
 * Window
 ******************************************************************************/

/* url([what, base]): the address of the page, or WHAT made absolute, or null */
METHOD(d_url)
{
	struct jsthread *t = js_thread(ctx);
	const char *s, *b = NULL;
	nsurl *base = NULL, *u = NULL;
	JSValue v = JS_NULL;

	if (argc == 0) {
		u = content_get_url(&t->c->base);
		return JS_NewStringLen(ctx, nsurl_access(u), nsurl_length(u));
	}
	s = JS_ToCString(ctx, argv[0]);
	if (argc > 1 && !JS_IsUndefined(argv[1])) {
		b = JS_ToCString(ctx, argv[1]);
		if (b != NULL)
			nsurl_create(b, &base);
	} else if (argc == 1) {
		base = nsurl_ref(t->c->base_url);
	}
	if (s != NULL) {
		if (base != NULL)
			nsurl_join(base, s, &u);
		else if (strchr(s, ':') != NULL)
			nsurl_create(s, &u);
	}
	if (u != NULL) {
		v = JS_NewStringLen(ctx, nsurl_access(u), nsurl_length(u));
		nsurl_unref(u);
	}
	if (base != NULL)
		nsurl_unref(base);
	JS_FreeCString(ctx, s);
	JS_FreeCString(ctx, b);
	return v;
}

struct go { struct jsthread *t; nsurl *url; bool replace; };
static struct go going;

static void go_later(void *p)
{
	struct go g = going;

	(void)p;
	going.url = NULL;
	if (g.url == NULL)
		return;
	if (!g.t->closed && g.t->bw != NULL)
		browser_window_navigate(g.t->bw, g.url, content_get_url(&g.t->c->base),
				g.replace ? BW_NAVIGATE_UNVERIFIABLE : BW_NAVIGATE_HISTORY,
				NULL, NULL, NULL);
	nsurl_unref(g.url);
}

/* go(url, replace) */
METHOD(d_go)
{
	struct jsthread *t = js_thread(ctx);
	const char *s = JS_ToCString(ctx, argv[0]);
	nsurl *u = NULL;

	if (s == NULL)
		return JS_EXCEPTION;
	if (nsurl_join(t->c->base_url, s, &u) == NSERROR_OK) {
		lwc_string *scheme = nsurl_get_component(u, NSURL_SCHEME);
		if (scheme != NULL && scheme != corestring_lwc_javascript) {
			if (going.url != NULL)
				nsurl_unref(going.url);
			going.t = t;
			going.url = nsurl_ref(u);
			going.replace = argc > 1 && JS_ToBool(ctx, argv[1]);
			guit->misc->schedule(0, go_later, NULL);
		}
		if (scheme != NULL)
			lwc_string_unref(scheme);
		nsurl_unref(u);
	}
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

METHOD(d_history)
{
	struct jsthread *t = js_thread(ctx);
	int n = 0;

	JS_ToInt32(ctx, &n, argv[0]);
	if (t->bw != NULL && n < 0 && browser_window_back_available(t->bw))
		browser_window_history_back(t->bw, false);
	else if (t->bw != NULL && n > 0 && browser_window_forward_available(t->bw))
		browser_window_history_forward(t->bw, false);
	return JS_UNDEFINED;
}

METHOD(d_now)
{
	return JS_NewInt64(ctx, now_ms());
}

METHOD(d_log)
{
	const char *s = JS_ToCString(ctx, argv[0]);
	NSLOG(netsurf, INFO, "console: %s", s != NULL ? s : "?");
	if (TELL)
		printf("LOG: %s\n", s != NULL ? s : "?");
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

METHOD(d_want)
{
	const char *s = JS_ToCString(ctx, argv[0]);
	if (s != NULL)
		js_want(js_thread(ctx), s);
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

METHOD(d_lang)
{
	const char *s = nsoption_charp(accept_language);
	return JS_NewString(ctx, s != NULL && *s != 0 ? s : "en");
}

METHOD(d_agent)
{
	return JS_NewString(ctx, user_agent_string());
}

/* utf8(text) -> ArrayBuffer, utf8(ArrayBuffer, from, size) -> text */
METHOD(d_utf8)
{
	size_t n;
	uint8_t *b;
	const char *s;
	JSValue v;

	if (JS_IsString(argv[0])) {
		s = JS_ToCStringLen(ctx, &n, argv[0]);
		if (s == NULL)
			return JS_EXCEPTION;
		v = JS_NewArrayBufferCopy(ctx, (const uint8_t *)s, n);
		JS_FreeCString(ctx, s);
		return v;
	}
	b = JS_GetArrayBuffer(ctx, &n, argv[0]);
	if (b == NULL)
		return JS_EXCEPTION;
	if (argc > 2) {
		uint32_t from = 0, size = 0;
		JS_ToUint32(ctx, &from, argv[1]);
		JS_ToUint32(ctx, &size, argv[2]);
		if (from > n || size > n - from)
			return JS_ThrowRangeError(ctx, "out of range");
		b += from;
		n = size;
	}
	return JS_NewStringLen(ctx, (const char *)b, n);
}

/******************************************************************************
 * Timers
 ******************************************************************************/

static void timer_free(struct timer *m)
{
	guit->misc->schedule(-1, js_timer_due, m);
	JS_FreeValue(m->t->ctx, m->f);
	free(m);
}

void js_timer_due(void *p)
{
	struct timer *m = p, **q;
	struct jsthread *t = m->t;
	JSValue f = JS_DupValue(t->ctx, m->f);

	if (m->every >= 0) {
		guit->misc->schedule(max(m->every, 10), js_timer_due, m);
	} else {
		for (q = &t->timers; *q != NULL; q = &(*q)->next)
			if (*q == m) {
				*q = m->next;
				break;
			}
		JS_FreeValue(t->ctx, m->f);
		free(m);
	}
	js_enter(t);
	js_done(t, JS_Call(t->ctx, f, JS_UNDEFINED, 0, NULL));
	JS_FreeValue(t->ctx, f);
}

/* timer(f, ms, again) -> id */
METHOD(d_timer)
{
	struct jsthread *t = js_thread(ctx);
	struct timer *m;
	double ms = 0;

	JS_ToFloat64(ctx, &ms, argv[1]);
	if (!(ms >= 0))
		ms = 0;
	if (ms > 1e9)
		ms = 1e9;
	if (t->closed || !JS_IsFunction(ctx, argv[0]))
		return JS_NewInt32(ctx, 0);
	m = calloc(1, sizeof(*m));
	if (m == NULL)
		return JS_ThrowOutOfMemory(ctx);
	m->t = t;
	m->id = ++t->timer_id;
	m->every = JS_ToBool(ctx, argv[2]) ? ms : -1;
	m->f = JS_DupValue(ctx, argv[0]);
	m->next = t->timers;
	t->timers = m;
	guit->misc->schedule(ms, js_timer_due, m);
	return JS_NewInt32(ctx, m->id);
}

METHOD(d_clear)
{
	struct jsthread *t = js_thread(ctx);
	struct timer **q, *m;
	int id = 0;

	JS_ToInt32(ctx, &id, argv[0]);
	for (q = &t->timers; (m = *q) != NULL; q = &m->next)
		if (m->id == id) {
			*q = m->next;
			timer_free(m);
			break;
		}
	return JS_UNDEFINED;
}

/******************************************************************************
 * XMLHttpRequest and fetch()
 ******************************************************************************/

static void request_free(struct request *r)
{
	struct request **q;
	int i;

	for (q = &r->t->requests; *q != NULL; q = &(*q)->next)
		if (*q == r) {
			*q = r->next;
			break;
		}
	if (r->fetch != NULL)
		fetch_abort(r->fetch);
	guit->misc->schedule(-1, js_request_start, r);
	JS_FreeValue(r->t->ctx, r->done);
	if (r->url != NULL)
		nsurl_unref(r->url);
	for (i = 0; r->headers != NULL && r->headers[i] != NULL; i++)
		free(r->headers[i]);
	free(r->headers);
	free(r->method_body);
	free(r->head);
	free(r->data);
	free(r);
}

/* done(status, headers, data, url); status 0: failed */
static void request_done(struct request *r, int status)
{
	struct jsthread *t = r->t;
	JSContext *ctx = t->ctx;
	JSValue a[4], f = JS_DupValue(ctx, r->done);

	r->fetch = NULL;
	if (status != 0 && r->foreign && !r->hidden) {
		/* only if the server allows it to others */
		const char *h = r->head;
		bool ok = false;
		while (h != NULL && *h != 0) {
			if (strncasecmp(h, "access-control-allow-origin:", 28) == 0)
				ok = true;
			h = strchr(h, '\n');
			if (h != NULL)
				h++;
		}
		if (!ok)
			status = 0;
	}
	a[0] = JS_NewInt32(ctx, status);
	a[1] = JS_NewStringLen(ctx, r->head != NULL && status ? r->head : "", status ? r->head_size : 0);
	a[2] = JS_NewArrayBufferCopy(ctx, (const uint8_t *)(r->data != NULL ? r->data : ""), status ? r->size : 0);
	a[3] = JS_NewString(ctx, nsurl_access(r->url));
	request_free(r);
	js_enter(t);
	js_done(t, JS_Call(ctx, f, JS_UNDEFINED, 4, a));
	JS_FreeValue(ctx, f);
	JS_FreeValue(ctx, a[0]);
	JS_FreeValue(ctx, a[1]);
	JS_FreeValue(ctx, a[2]);
	JS_FreeValue(ctx, a[3]);
}

static bool same_origin(nsurl *a, nsurl *b)
{
	return nsurl_compare(a, b, NSURL_SCHEME | NSURL_HOST | NSURL_PORT);
}

static void request_event(const fetch_msg *msg, void *p)
{
	struct request *r = p;
	nsurl *u;

	switch (msg->type) {
	case FETCH_HEADER:
		if (r->head_size + msg->data.header_or_data.len < 16384) {
			char *g = realloc(r->head, r->head_size + msg->data.header_or_data.len + 1);
			if (g != NULL) {
				memcpy(g + r->head_size, msg->data.header_or_data.buf, msg->data.header_or_data.len);
				r->head = g;
				r->head_size += msg->data.header_or_data.len;
				g[r->head_size] = 0;
			}
		}
		if (msg->data.header_or_data.len > 11 &&
		    strncasecmp((const char *)msg->data.header_or_data.buf, "set-cookie:", 11) == 0)
			fetch_set_cookie(r->fetch, (const char *)msg->data.header_or_data.buf + 11);
		break;
	case FETCH_DATA:
		if (r->size + msg->data.header_or_data.len > r->room) {
			size_t room = (r->size + msg->data.header_or_data.len) * 3 / 2 + 1024;
			char *g = r->size > FETCH_LIMIT ? NULL : realloc(r->data, room);
			if (g == NULL) {
				fetch_abort(r->fetch);
				request_done(r, 0);
				return;
			}
			r->data = g;
			r->room = room;
		}
		memcpy(r->data + r->size, msg->data.header_or_data.buf, msg->data.header_or_data.len);
		r->size += msg->data.header_or_data.len;
		break;
	case FETCH_FINISHED: {
		int status = fetch_http_code(r->fetch);
		request_done(r, status != 0 ? status : 200);
		break;
	}
	case FETCH_REDIRECT:
		r->fetch = NULL;
		if (++r->hops < 6 && nsurl_join(r->url, msg->data.redirect, &u) == NSERROR_OK) {
			nsurl_unref(r->url);
			r->url = u;
			free(r->head);
			r->head = NULL;
			r->head_size = 0;
			free(r->method_body);
			r->method_body = NULL;
			r->foreign |= !same_origin(u, content_get_url(&r->t->c->base));
			guit->misc->schedule(0, js_request_start, r);
		} else {
			request_done(r, 0);
		}
		break;
	case FETCH_NOTMODIFIED:
		request_done(r, 304);
		break;
	case FETCH_AUTH:
		request_done(r, 401);
		break;
	case FETCH_TIMEDOUT:
	case FETCH_ERROR:
	case FETCH_CERT_ERR:
	case FETCH_SSL_ERR:
		request_done(r, 0);
		break;
	default:
		break;
	}
}

void js_request_start(void *p)
{
	struct request *r = p;

	if (r->t->closed)
		return;
	if (fetch_start(r->url, content_get_url(&r->t->c->base), request_event, r, false,
			r->method_body, NULL, true, false, (const char **)r->headers,
			&r->fetch) != NSERROR_OK) {
		r->fetch = NULL;
		request_done(r, 0);
	}
}

/* request(url, body or null, [header, ...], done) -> id for abort */
METHOD(d_request)
{
	struct jsthread *t = js_thread(ctx);
	struct request *r;
	const char *s = JS_ToCString(ctx, argv[0]);
	lwc_string *scheme;
	uint32_t i, n = 0;
	bool ok;
	JSValue v;

	if (s == NULL)
		return JS_EXCEPTION;
	r = calloc(1, sizeof(*r));
	if (r == NULL) {
		JS_FreeCString(ctx, s);
		return JS_ThrowOutOfMemory(ctx);
	}
	r->t = t;
	r->done = JS_DupValue(ctx, argv[3]);
	r->next = t->requests;
	t->requests = r;
	nsurl_join(t->c->base_url, s, &r->url);
	JS_FreeCString(ctx, s);
	if (r->url == NULL) {
		request_free(r);
		return JS_ThrowTypeError(ctx, "bad address");
	}
	scheme = nsurl_get_component(r->url, NSURL_SCHEME);
	r->foreign = !same_origin(r->url, content_get_url(&t->c->base));
	ok = scheme == corestring_lwc_http || scheme == corestring_lwc_https ||
		scheme == corestring_lwc_data || !r->foreign;
	if (scheme == corestring_lwc_data)
		r->foreign = false;
	if (scheme == corestring_lwc_file) {    /* neighbours of a page on the disc */
		lwc_string *own = nsurl_get_component(content_get_url(&t->c->base), NSURL_SCHEME);
		ok = own == scheme;
		r->foreign = false;
		if (own != NULL)
			lwc_string_unref(own);
	}
	if (scheme != NULL)
		lwc_string_unref(scheme);
	if (!ok) {
		request_free(r);
		return JS_ThrowTypeError(ctx, "this address is not allowed");
	}
	r->hidden = argc > 4 && JS_ToBool(ctx, argv[4]);
	if (!JS_IsNull(argv[1]) && !JS_IsUndefined(argv[1])) {
		s = JS_ToCString(ctx, argv[1]);
		r->method_body = strdup(s != NULL ? s : "");
		JS_FreeCString(ctx, s);
	}
	v = JS_GetPropertyStr(ctx, argv[2], "length");
	JS_ToUint32(ctx, &n, v);
	JS_FreeValue(ctx, v);
	n = min(n, 32);
	r->headers = calloc(n + 1, sizeof(char *));
	for (i = 0; r->headers != NULL && i < n; i++) {
		v = JS_GetPropertyUint32(ctx, argv[2], i);
		s = JS_ToCString(ctx, v);
		r->headers[i] = strdup(s != NULL ? s : "");
		JS_FreeCString(ctx, s);
		JS_FreeValue(ctx, v);
		if (r->headers[i] == NULL)
			break;
		r->headers[i][strcspn(r->headers[i], "\r\n")] = 0;
	}
	guit->misc->schedule(0, js_request_start, r);
	return JS_NewInt64(ctx, (intptr_t)r);
}

METHOD(d_abort)
{
	struct jsthread *t = js_thread(ctx);
	struct request *r;
	int64_t id = 0;

	JS_ToInt64(ctx, &id, argv[0]);
	for (r = t->requests; r != NULL; r = r->next)
		if ((intptr_t)r == id) {
			request_free(r);
			break;
		}
	return JS_UNDEFINED;
}

/******************************************************************************
 * The lists of functions
 ******************************************************************************/

#define TEXT(prop, a) JS_CGETSET_MAGIC_DEF(prop, el_reflect, el_set_reflect, R(R_TEXT, A_##a))
#define URL(prop, a) JS_CGETSET_MAGIC_DEF(prop, el_reflect, el_set_reflect, R(R_URL, A_##a))
#define BOOL(prop, a) JS_CGETSET_MAGIC_DEF(prop, el_reflect, el_set_reflect, R(R_BOOL, A_##a))
#define NUMBER(prop, a) JS_CGETSET_MAGIC_DEF(prop, el_reflect, el_set_reflect, R(R_NUMBER, A_##a))

#include "ns_canvas.c"

/* play(node, address): the player on the whole screen, only soon after a
 * click or key; false: refused */
static dom_node *media_node;
static struct jsthread *media_thread;

METHOD(d_play)
{
	struct jsthread *t = js_thread(ctx);
	dom_node *n = js_node(ctx, argv[0]);
	const char *s;

	(void)this_val; (void)argc;
	if (n == NULL)
		return JS_EXCEPTION;
	if (t->touched == 0 || now_ms() - t->touched > 5000 || media_node != NULL)
		return JS_FALSE;
	s = JS_ToCString(ctx, argv[1]);
	if (s == NULL)
		return JS_EXCEPTION;
#ifdef __DREAMCAST__
	media_node = dom_node_ref(n);
	media_thread = t;
	dc_play(s);
#endif
	JS_FreeCString(ctx, s);
	return JS_NewBool(ctx, media_node != NULL);
}

/* sound(bytes, volume, loop, from) -> [number, length], or why not: null before a
 * click or key, false: kind not known */
METHOD(d_sound)
{
	struct jsthread *t = js_thread(ctx);
	size_t n;
	uint8_t *p = JS_GetArrayBuffer(ctx, &n, argv[0]);
	double volume = 1;
	int32_t from = 0;
	int number = -1, length = 0;
	JSValue v;

	(void)this_val; (void)argc;
	if (p == NULL)
		return JS_EXCEPTION;
	if (t->touched == 0)
		return JS_NULL;
	JS_ToFloat64(ctx, &volume, argv[1]);
	JS_ToInt32(ctx, &from, argv[3]);
#ifdef __DREAMCAST__
	number = dc_sound_play(p, n, (int)(volume * 256), JS_ToBool(ctx, argv[2]), from, &length);
#endif
	if (number < 0)
		return JS_FALSE;
	t->sounds = true;
	v = JS_NewArray(ctx);
	JS_SetPropertyUint32(ctx, v, 0, JS_NewInt32(ctx, number));
	JS_SetPropertyUint32(ctx, v, 1, JS_NewInt32(ctx, length));
	return v;
}

/* sound_at(number, [volume, loop]) -> milliseconds, -1: over. Volume below 0 ends it. */
METHOD(d_sound_at)
{
	int32_t number = 0, at = -1;
	double volume = 0;

	(void)this_val;
	JS_ToInt32(ctx, &number, argv[0]);
#ifdef __DREAMCAST__
	at = dc_sound_at(number);
	if (argc > 1) {
		JS_ToFloat64(ctx, &volume, argv[1]);
		dc_sound_set(number, volume < 0 ? -1 : (int)(volume * 256), argc > 2 && JS_ToBool(ctx, argv[2]));
	}
#endif
	(void)volume; (void)argc;
	return JS_NewInt32(ctx, at);
}

static const JSCFunctionListEntry node_functions[] = {
	JS_CGETSET_MAGIC_DEF("parentNode", node_walk, NULL, PARENT),
	JS_CGETSET_MAGIC_DEF("parentElement", node_walk, NULL, PARENT_ELEMENT),
	JS_CGETSET_MAGIC_DEF("firstChild", node_walk, NULL, FIRST),
	JS_CGETSET_MAGIC_DEF("lastChild", node_walk, NULL, LAST),
	JS_CGETSET_MAGIC_DEF("previousSibling", node_walk, NULL, PREV),
	JS_CGETSET_MAGIC_DEF("nextSibling", node_walk, NULL, NEXT),
	JS_CGETSET_MAGIC_DEF("childNodes", node_children, NULL, 0),
	JS_CGETSET_MAGIC_DEF("nodeType", node_number, NULL, 0),
	JS_CGETSET_MAGIC_DEF("isConnected", node_number, NULL, 2),
	JS_CGETSET_MAGIC_DEF("nodeName", node_name, NULL, 0),
	JS_CGETSET_DEF("nodeValue", node_get_value, node_set_value),
	JS_CGETSET_DEF("textContent", node_get_text, node_set_text),
	JS_CFUNC_MAGIC_DEF("appendChild", 1, node_insert, 0),
	JS_CFUNC_MAGIC_DEF("insertBefore", 2, node_insert, 1),
	JS_CFUNC_MAGIC_DEF("replaceChild", 2, node_insert, 2),
	JS_CFUNC_DEF("removeChild", 1, node_remove_child),
	JS_CFUNC_DEF("cloneNode", 1, node_clone),
	JS_CFUNC_DEF("contains", 1, node_contains),
	JS_CFUNC_DEF("compareDocumentPosition", 1, node_position),
	JS_CFUNC_DEF("normalize", 0, node_normalize),
};

/* of elements, documents and fragments */
static const JSCFunctionListEntry parent_functions[] = {
	JS_CGETSET_MAGIC_DEF("children", node_children, NULL, 1),
	JS_CGETSET_MAGIC_DEF("firstElementChild", node_walk, NULL, FIRST_E),
	JS_CGETSET_MAGIC_DEF("lastElementChild", node_walk, NULL, LAST_E),
	JS_CGETSET_MAGIC_DEF("childElementCount", node_number, NULL, 1),
	JS_CFUNC_MAGIC_DEF("querySelector", 1, node_query, 0),
	JS_CFUNC_MAGIC_DEF("querySelectorAll", 1, node_query, 1),
	JS_CFUNC_MAGIC_DEF("getElementsByTagName", 1, node_get_all, 0),
	JS_CFUNC_MAGIC_DEF("getElementsByClassName", 1, node_get_all, 1),
};

/* of elements and texts */
static const JSCFunctionListEntry child_functions[] = {
	JS_CGETSET_MAGIC_DEF("previousElementSibling", node_walk, NULL, PREV_E),
	JS_CGETSET_MAGIC_DEF("nextElementSibling", node_walk, NULL, NEXT_E),
	JS_CFUNC_DEF("remove", 0, node_remove),
};

static const JSCFunctionListEntry text_functions[] = {
	JS_CGETSET_DEF("data", node_get_value, node_set_value),
};

static const JSCFunctionListEntry element_functions[] = {
	JS_CGETSET_MAGIC_DEF("tagName", node_name, NULL, 0),
	JS_CGETSET_MAGIC_DEF("localName", node_name, NULL, 1),
	TEXT("id", id),
	TEXT("className", class),
	TEXT("slot", slot),
	JS_CFUNC_DEF("getAttribute", 1, el_get_attr),
	JS_CFUNC_DEF("setAttribute", 2, el_set_attr),
	JS_CFUNC_DEF("hasAttribute", 1, el_has_attr),
	JS_CFUNC_DEF("removeAttribute", 1, el_remove_attr),
	JS_CFUNC_DEF("getAttributeNames", 0, el_attr_names),
	JS_CFUNC_MAGIC_DEF("matches", 1, el_matches, 0),
	JS_CFUNC_MAGIC_DEF("webkitMatchesSelector", 1, el_matches, 0),
	JS_CFUNC_MAGIC_DEF("closest", 1, el_matches, 1),
	JS_CGETSET_MAGIC_DEF("innerHTML", el_get_html, el_set_html, 0),
	JS_CGETSET_MAGIC_DEF("_outer", el_get_html, NULL, 1),
};

static const JSCFunctionListEntry html_functions[] = {
	TEXT("title", title), TEXT("lang", lang), TEXT("dir", dir),
	BOOL("hidden", hidden), NUMBER("tabIndex", tabindex),
	TEXT("contentEditable", contenteditable), TEXT("nonce", nonce), BOOL("autofocus", autofocus),
};

static const JSCFunctionListEntry link_functions[] = {
	URL("href", href), TEXT("target", target), TEXT("rel", rel), TEXT("type", type), TEXT("name", name),
	TEXT("hreflang", hreflang), TEXT("media", media), TEXT("download", download),
	TEXT("integrity", integrity), TEXT("crossOrigin", crossorigin), TEXT("referrerPolicy", referrerpolicy),
	TEXT("sizes", sizes), BOOL("disabled", disabled),
};

/* pictures, films, scripts, frames */
static const JSCFunctionListEntry source_functions[] = {
	URL("src", src), TEXT("alt", alt), TEXT("name", name), TEXT("type", type), TEXT("srcset", srcset),
	TEXT("sizes", sizes), TEXT("loading", loading), TEXT("crossOrigin", crossorigin), TEXT("useMap", usemap),
	TEXT("referrerPolicy", referrerpolicy), TEXT("integrity", integrity), TEXT("charset", charset),
	BOOL("async", async), BOOL("defer", defer), BOOL("autoplay", autoplay), BOOL("controls", controls),
	BOOL("loop", loop), URL("poster", poster), TEXT("preload", preload),
	NUMBER("width", width), NUMBER("height", height),
};

static const JSCFunctionListEntry control_functions[] = {
	JS_CGETSET_DEF("value", el_get_value, el_set_value),
	JS_CGETSET_DEF("checked", el_get_checked, el_set_checked),
	JS_CGETSET_DEF("selected", el_get_checked, el_set_checked),
	TEXT("defaultValue", value),
	TEXT("name", name), TEXT("type", type), TEXT("placeholder", placeholder), TEXT("accept", accept),
	TEXT("autocomplete", autocomplete), TEXT("pattern", pattern), TEXT("min", min), TEXT("max", max),
	TEXT("step", step), TEXT("label", label), TEXT("alt", alt), URL("src", src),
	BOOL("disabled", disabled), BOOL("readOnly", readonly), BOOL("required", required), BOOL("multiple", multiple),
	NUMBER("maxLength", maxlength), NUMBER("size", size), NUMBER("rows", rows), NUMBER("cols", cols),
};

static const JSCFunctionListEntry form_functions[] = {
	URL("action", action), TEXT("method", method), TEXT("name", name), TEXT("target", target),
	TEXT("enctype", enctype), TEXT("autocomplete", autocomplete),
};

/* of the other elements */
static const JSCFunctionListEntry misc_functions[] = {
	TEXT("name", name), TEXT("content", content), TEXT("httpEquiv", http_equiv), TEXT("charset", charset),
	TEXT("htmlFor", for), TEXT("align", align), TEXT("type", type), TEXT("media", media), TEXT("cite", cite),
	NUMBER("colSpan", colspan), NUMBER("rowSpan", rowspan), TEXT("scope", scope), TEXT("bgColor", bgcolor),
	NUMBER("start", start), BOOL("open", open), BOOL("disabled", disabled), URL("data", data),
	NUMBER("span", span), TEXT("label", label),
	JS_CGETSET_DEF("value", el_get_value, el_set_value),
};

static const JSCFunctionListEntry document_functions[] = {
	JS_CGETSET_MAGIC_DEF("documentElement", doc_part, NULL, 0),
	JS_CGETSET_MAGIC_DEF("head", doc_part, NULL, 1),
	JS_CGETSET_MAGIC_DEF("body", doc_part, NULL, 2),
	JS_CGETSET_DEF("activeElement", doc_active, NULL),
	JS_CGETSET_DEF("currentScript", doc_script, NULL),
	JS_CGETSET_DEF("cookie", doc_get_cookie, doc_set_cookie),
	JS_CFUNC_DEF("getElementById", 1, doc_by_id),
	JS_CFUNC_MAGIC_DEF("getElementsByName", 1, node_get_all, 2),
	JS_CFUNC_MAGIC_DEF("createElement", 1, doc_create, 0),
	JS_CFUNC_MAGIC_DEF("createTextNode", 1, doc_create, 1),
	JS_CFUNC_MAGIC_DEF("createComment", 1, doc_create, 2),
	JS_CFUNC_MAGIC_DEF("createDocumentFragment", 0, doc_create, 3),
	JS_CFUNC_MAGIC_DEF("write", 1, doc_write, 0),
	JS_CFUNC_MAGIC_DEF("writeln", 1, doc_write, 1),
};

static const JSCFunctionListEntry hidden_functions[] = {
	JS_CFUNC_DEF("play", 2, d_play),
	JS_CFUNC_DEF("sound", 4, d_sound),
	JS_CFUNC_DEF("sound_at", 3, d_sound_at),
	JS_CFUNC_DEF("context", 1, d_context),
	JS_CFUNC_DEF("reset", 1, d_reset),
	JS_CFUNC_DEF("path", 1, d_path),
	JS_CFUNC_DEF("picture", 2, d_picture),
	JS_CFUNC_DEF("pixels", 5, d_pixels),
	JS_CFUNC_DEF("put", 10, d_put),
	JS_CFUNC_DEF("measure", 2, d_measure),
	JS_CFUNC_DEF("cls", 4, d_class),
	JS_CFUNC_DEF("map", 2, d_map),
	JS_CFUNC_DEF("style", 2, d_style),
	JS_CFUNC_DEF("parse", 2, d_parse),
	JS_CFUNC_DEF("rect", 1, d_rect),
	JS_CFUNC_DEF("view", 0, d_view),
	JS_CFUNC_DEF("scroll", 2, d_scroll),
	JS_CFUNC_DEF("at", 2, d_at),
	JS_CFUNC_DEF("computed", 2, d_computed),
	JS_CFUNC_DEF("focus", 2, d_focus),
	JS_CFUNC_DEF("submit", 1, d_submit),
	JS_CFUNC_DEF("url", 0, d_url),
	JS_CFUNC_DEF("go", 1, d_go),
	JS_CFUNC_DEF("history", 1, d_history),
	JS_CFUNC_DEF("now", 0, d_now),
	JS_CFUNC_DEF("log", 1, d_log),
	JS_CFUNC_DEF("want", 1, d_want),
	JS_CFUNC_DEF("lang", 0, d_lang),
	JS_CFUNC_DEF("agent", 0, d_agent),
	JS_CFUNC_DEF("utf8", 1, d_utf8),
	JS_CFUNC_DEF("timer", 3, d_timer),
	JS_CFUNC_DEF("clear", 1, d_clear),
	JS_CFUNC_DEF("request", 4, d_request),
	JS_CFUNC_DEF("abort", 1, d_abort),
};

#define LIST(x) x, sizeof(x) / sizeof(x[0])
static const struct { const char *name; const JSCFunctionListEntry *list; int n; } proto_lists[] = {
	{ "Node", LIST(node_functions) },
	{ "Element", LIST(element_functions) },
	{ "Element", LIST(parent_functions) },
	{ "Element", LIST(child_functions) },
	{ "HTMLElement", LIST(html_functions) },
	{ "Text", LIST(text_functions) },
	{ "Text", LIST(child_functions) },
	{ "Comment", LIST(text_functions) },
	{ "Comment", LIST(child_functions) },
	{ "Document", LIST(document_functions) },
	{ "Document", LIST(parent_functions) },
	{ "DocumentFragment", LIST(parent_functions) },
	{ "link", LIST(link_functions) },
	{ "source", LIST(source_functions) },
	{ "control", LIST(control_functions) },
	{ "form", LIST(form_functions) },
	{ "misc", LIST(misc_functions) },
	{ "Context2D", LIST(context_functions) },
	{ "Path2D", LIST(path_functions) },
	{ "Gradient", LIST(gradient_functions) },
};

/******************************************************************************
 * NetSurf's side
 ******************************************************************************/

void js_want(struct jsthread *t, const char *type)
{
	JSAtom a = JS_NewAtom(t->ctx, type);
	int i;

	for (i = 0; i < t->n_wants; i++)
		if (t->wants[i] == a) {
			JS_FreeAtom(t->ctx, a);
			return;
		}
	if (t->n_wants < 64)
		t->wants[t->n_wants++] = a;
	else
		JS_FreeAtom(t->ctx, a);
}

/* exported interface documented in js.h */
bool js_wants(struct jsthread *t, const char *type)
{
	JSAtom a;
	int i;

	if (t == NULL || t->closed || t->n_wants == 0)
		return false;
	a = JS_NewAtom(t->ctx, type);
	for (i = 0; i < t->n_wants && t->wants[i] != a; i++)
		;
	JS_FreeAtom(t->ctx, a);
	return i < t->n_wants;
}

static bool js_tell(struct jsthread *t, dom_node *n, const char *type, int x, int y, const char *key, int code)
{
	JSContext *ctx;
	JSValue a[6], r;
	bool go_on = true;
	int i;

	ctx = t->ctx;
	js_enter(t);
	t->c->rebuild_lock++;
	a[0] = n != NULL ? js_wrap(t, n) : JS_NULL;
	a[1] = JS_NewString(ctx, type);
	a[2] = JS_NewInt32(ctx, to_css(t, x));
	a[3] = JS_NewInt32(ctx, to_css(t, y));
	a[4] = key != NULL ? JS_NewString(ctx, key) : JS_NULL;
	a[5] = JS_NewInt32(ctx, code);
	r = JS_Call(ctx, t->fire, JS_UNDEFINED, 6, a);
	if (JS_IsBool(r))
		go_on = JS_ToBool(ctx, r);
	for (i = 0; i < 6; i++)
		JS_FreeValue(ctx, a[i]);
	js_done(t, r);
	t->c->rebuild_lock--;
	html_rebuild_later(t->c);
	return go_on;
}

/* exported interface documented in js.h */
/* the player is closed; also for films that a click on a page has started */
void js_media_done(int pos, int length, bool ended)
{
	dom_node *n = media_node;
	struct jsthread *t = media_thread;

	media_node = NULL;
	media_thread = NULL;
	if (n == NULL)
		return;
	if (t != NULL)
		js_tell(t, n, "_media", pos, length, NULL, ended);
	dom_node_unref(n);
}

bool js_event(jsthread *t, struct dom_node *n, const char *type, int x, int y, const char *key, int code)
{
	if (strcmp(type, "click") == 0 || strcmp(type, "mousedown") == 0 || strcmp(type, "keydown") == 0)
		t->touched = now_ms();
	return !js_wants(t, type) || js_tell(t, n, type, x, y, key, code);
}

/* exported interface documented in js.h */
void js_pointer(jsthread *t, struct dom_node *n, int x, int y, int buttons)
{
	static const char *const moves[] = { "mousemove", "pointermove", "mouseover", "mouseout", "mouseenter",
		"mouseleave", "pointerover", "pointerout", "pointerenter", "pointerleave" };
	unsigned i;

	if (t == NULL || t->closed)
		return;
	for (i = 0; i < (n == t->over ? 2 : 10); i++)
		if (js_wants(t, moves[i]))
			break;
	if (i == (n == t->over ? 2 : 10))
		return;
	js_tell(t, n, "mousemove", x, y, NULL, buttons << 2);
	if (t->over != NULL)
		dom_node_unref(t->over);
	t->over = n != NULL ? dom_node_ref(n) : NULL;
}

/* exported interface documented in js.h */
bool js_key(jsthread *t, struct dom_node *n, uint32_t key)
{
	static const struct { uint8_t key, code; const char *name; } keys[] = {
		{ NS_KEY_DELETE_LEFT, 8, "Backspace" }, { NS_KEY_TAB, 9, "Tab" }, { NS_KEY_NL, 13, "Enter" },
		{ NS_KEY_CR, 13, "Enter" }, { NS_KEY_ESCAPE, 27, "Escape" }, { NS_KEY_LEFT, 37, "ArrowLeft" },
		{ NS_KEY_UP, 38, "ArrowUp" }, { NS_KEY_RIGHT, 39, "ArrowRight" }, { NS_KEY_DOWN, 40, "ArrowDown" },
		{ NS_KEY_DELETE_RIGHT, 46, "Delete" }, { NS_KEY_PAGE_UP, 33, "PageUp" }, { NS_KEY_PAGE_DOWN, 34, "PageDown" },
		{ NS_KEY_TEXT_START, 36, "Home" }, { NS_KEY_TEXT_END, 35, "End" },
		{ NS_KEY_LINE_START, 36, "Home" }, { NS_KEY_LINE_END, 35, "End" },
	};
	char b[8];
	const char *name = NULL;
	int code = 0;
	unsigned i;
	bool go_on;

	if (t == NULL || t->closed)
		return true;
	for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		if (keys[i].key == key) {
			name = keys[i].name;
			code = keys[i].code;
		}
	if (name == NULL) {
		if (key < 32 || (key >= 127 && key < 160))
			return true;
		b[utf8_from_ucs4(key, b)] = 0;
		name = b;
		code = key >= 'a' && key <= 'z' ? key - 32 : key;
	}
	go_on = js_event(t, n, "keydown", 0, 0, name, code);
	if (go_on && (name == b || code == 13))
		go_on = js_event(t, n, "keypress", 0, 0, name, code == 13 ? 13 : key);
	js_event(t, n, "keyup", 0, 0, name, code);
	return go_on;
}

static void js_view_changed(void *p)
{
	struct jsthread *t = p;
	int v[4];

	scroll_of(t, &v[0], &v[1]);
	browser_window_get_dimensions(t->bw, &v[2], &v[3]);
	if (v[2] != t->seen[2] || v[3] != t->seen[3])
		js_event(t, NULL, "resize", 0, 0, NULL, 0);
	if (v[0] != t->seen[0] || v[1] != t->seen[1])
		js_event(t, NULL, "scroll", 0, 0, NULL, 0);
	memcpy(t->seen, v, sizeof(v));
}

/* exported interface documented in js.h */
void js_redrawn(jsthread *t)
{
	int v[4];

	if (t == NULL || t->closed || t->bw == NULL ||
	    !(js_wants(t, "scroll") || js_wants(t, "resize")))
		return;
	scroll_of(t, &v[0], &v[1]);
	browser_window_get_dimensions(t->bw, &v[2], &v[3]);
	if (memcmp(t->seen, v, sizeof(v)) != 0)
		guit->misc->schedule(50, js_view_changed, t);
}

void js_initialise(void)
{
	int i;

	for (i = 0; i < A__COUNT; i++)
		if (dom_string_create_interned((const uint8_t *)reflect_names[i],
				strlen(reflect_names[i]), &reflect_strings[i]) != DOM_NO_ERR)
			nsoption_set_bool(enable_javascript, false);
	JS_NewClassID(&node_class);
	JS_SetGlobalMissing(js_named);
	JS_NewClassID(&map_class);
	JS_NewClassID(&draw_class);
	javascript_init();
}

void js_finalise(void)
{
	int i;

	for (i = 0; i < A__COUNT; i++)
		if (reflect_strings[i] != NULL)
			dom_string_unref(reflect_strings[i]);
	for (i = 0; i < CACHED; i++) {
		free(selectors[i].text);
		selector_free(selectors[i].sel);
	}
	while (stored != NULL)
		stored_drop(&stored);
}

nserror js_newheap(int timeout, jsheap **heap)
{
	*heap = calloc(1, sizeof(**heap));
	if (*heap == NULL)
		return NSERROR_NOMEM;
	(*heap)->timeout = timeout > 0 ? timeout : 10;
	return NSERROR_OK;
}

void js_destroyheap(jsheap *heap)
{
	free(heap);
}

static JSValue js_prelude(struct jsthread *t)
{
	JSContext *ctx = t->ctx;
	JSValue code = JS_ReadObject(ctx, prelude, sizeof(prelude), JS_READ_OBJ_BYTECODE | JS_READ_OBJ_ROM_DATA);
	JSValue f, d, p, r, doc;
	unsigned i;

	if (JS_IsException(code))
		return code;
	f = JS_EvalFunction(ctx, code);
	if (JS_IsException(f))
		return f;
	d = JS_NewObject(ctx);
	JS_SetPropertyFunctionList(ctx, d, LIST(hidden_functions));
	for (i = 0; i < sizeof(proto_lists) / sizeof(proto_lists[0]); i++) {
		p = JS_GetPropertyStr(ctx, d, proto_lists[i].name);
		if (JS_IsUndefined(p)) {
			p = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, d, proto_lists[i].name, JS_DupValue(ctx, p));
		}
		JS_SetPropertyFunctionList(ctx, p, proto_lists[i].list, proto_lists[i].n);
		JS_FreeValue(ctx, p);
	}
	t->proto_document = JS_GetPropertyStr(ctx, d, "Document");
	t->proto_node = JS_GetPropertyStr(ctx, d, "Node");
	t->proto_text = JS_GetPropertyStr(ctx, d, "Text");
	t->proto_comment = JS_GetPropertyStr(ctx, d, "Comment");
	t->proto_fragment = JS_GetPropertyStr(ctx, d, "DocumentFragment");
	t->proto_draw[D_CONTEXT] = JS_GetPropertyStr(ctx, d, "Context2D");
	t->proto_draw[D_PATH] = JS_GetPropertyStr(ctx, d, "Path2D");
	t->proto_draw[D_PAINT] = JS_GetPropertyStr(ctx, d, "Gradient");
	doc = js_wrap(t, (dom_node *)t->c->document);
	JS_SetPropertyStr(ctx, d, "document", doc);
	r = JS_Call(ctx, f, JS_UNDEFINED, 1, &d);
	JS_FreeValue(ctx, f);
	if (!JS_IsException(r)) {
		JS_FreeValue(ctx, r);
		r = JS_UNDEFINED;
		t->fire = JS_GetPropertyStr(ctx, d, "fire");
		t->proto_for = JS_GetPropertyStr(ctx, d, "protoFor");
		t->proto_list = JS_GetPropertyStr(ctx, d, "NodeList");
	}
	JS_FreeValue(ctx, d);
	return r;
}

nserror js_newthread(jsheap *heap, void *win_priv, void *doc_priv, jsthread **thread)
{
	struct jsthread *t = calloc(1, sizeof(*t));
	uint64_t begun = now_ms();
	JSClassDef node_def = { .class_name = "Node" }, map_def = { "Map of names", map_finalizer, map_mark, NULL, &map_exotic };
	const JSClassDef draw_def = { "Drawing", draw_finalizer, draw_mark, NULL, NULL };
	JSValue r;
	int i;

	*thread = NULL;
	if (t == NULL)
		return NSERROR_NOMEM;
	t->heap = heap;
	t->bw = win_priv;
	t->c = doc_priv;
	t->rt = js_engine_new();
	if (t->rt == NULL) {
		free(t);
		return NSERROR_NOMEM;
	}
	JS_SetMemoryLimit(t->rt, MEMORY_LIMIT);
	JS_SetGCThreshold(t->rt, 512 * 1024);
	JS_SetMaxStackSize(t->rt, STACK_LIMIT);
	JS_SetInterruptHandler(t->rt, js_interrupt, t);
#ifndef JS_DEBUG
	JS_SetStripInfo(t->rt, JS_STRIP_DEBUG);
#endif
	JS_NewClass(t->rt, node_class, &node_def);
	JS_NewClass(t->rt, map_class, &map_def);
	JS_NewClass(t->rt, draw_class, &draw_def);
	t->ctx = JS_NewContext(t->rt);
	if (t->ctx == NULL)
		goto fail;
	JS_SetContextOpaque(t->ctx, t);
	for (i = 0; i < DOM_HTML_ELEMENT_TYPE__COUNT; i++)
		t->protos[i] = JS_UNDEFINED;
	t->fire = t->proto_for = t->proto_list = JS_UNDEFINED;

	js_enter(t);
	r = js_prelude(t);
	i = JS_IsException(r);
	js_done(t, r);
	if (i)
		goto fail;
	*thread = t;
#ifdef __DREAMCAST__
	if (TELL && access("/cd/res/nojit", F_OK) == 0)
		js_engine_jit(false);
#endif
	if (TELL)
		printf("JS: ready after %d ms, %d KB\n", (int)(now_ms() - begun),
				(int)(js_engine_memory(t->rt) / 1024));
	return NSERROR_OK;
fail:
	js_destroythread(t);
	return NSERROR_NOMEM;
}

nserror js_closethread(jsthread *t)
{
	struct timer *m;

	t->closed = true;
	while ((m = t->timers) != NULL) {
		t->timers = m->next;
		timer_free(m);
	}
	if (media_thread == t)
		media_thread = NULL;
#ifdef __DREAMCAST__
	if (t->sounds)
		dc_sound_end();
#endif
	t->sounds = false;
	while (t->requests != NULL)
		request_free(t->requests);
	while (t->pictures != NULL)
		picture_drop(t->pictures);
	guit->misc->schedule(-1, submit_later, t);
	guit->misc->schedule(-1, js_view_changed, t);
	if (t->submit != NULL)
		dom_node_unref(t->submit);
	if (t->over != NULL)
		dom_node_unref(t->over);
	t->submit = t->over = NULL;
	if (going.url != NULL && going.t == t) {
		nsurl_unref(going.url);
		going.url = NULL;
	}
	return NSERROR_OK;
}

void js_destroythread(jsthread *t)
{
	unsigned i;

	js_closethread(t);
	if (TELL)
		js_engine_tell(t->rt);
	drawings_drop(t);
	js_engine_drop(t->rt);
	for (i = 0; i < t->room; i++)
		if (t->nodes[i] != NULL)
			dom_node_unref(t->nodes[i]);
	free(t->nodes);
	free(t->objects);
	free(t);
}

bool js_exec(jsthread *t, const uint8_t *txt, size_t txtlen, const char *name)
{
	JSValue r;
	char *s;
	uint64_t begun;

	if (t == NULL || t->closed || txt == NULL || txtlen == 0)
		return false;
	s = malloc(txtlen + 1);
	if (s == NULL)
		return false;
	memcpy(s, txt, txtlen);
	s[txtlen] = 0;
	begun = now_ms();
	js_enter(t);
	r = JS_Eval(t->ctx, s, txtlen, name != NULL ? name : "?", JS_EVAL_TYPE_GLOBAL);
	free(s);
	js_done(t, r);
	if (TELL) {
		printf("JS: %d KB took %d ms\n", (int)(txtlen / 1024), (int)(now_ms() - begun));
		js_engine_tell(t->rt);
	}
	return !t->closed;
}

bool js_fire_event(jsthread *t, const char *type, struct dom_document *doc, struct dom_node *target)
{
	(void)doc;
	if (t == NULL)
		return true;
	return js_tell(t, target, type, 0, 0, NULL, 0);
}

/* inline handlers: the events that somebody waits for */
void js_handle_new_element(jsthread *t, struct dom_element *node)
{
	dom_namednodemap *map = NULL;
	uint32_t i, size = 0;

	dom_node_get_attributes(node, &map);
	if (map == NULL)
		return;
	dom_namednodemap_get_length(map, &size);
	for (i = 0; i < size; i++) {
		dom_node *a = NULL;
		dom_namednodemap_item(map, i, &a);
		if (a == NULL)
			continue;
		if (RAW(a)->name != NULL && strncmp(dom_string_data(RAW(a)->name), "on", 2) == 0)
			js_want(t, dom_string_data(RAW(a)->name) + 2);
		dom_node_unref(a);
	}
	dom_namednodemap_unref(map);
}

void js_event_cleanup(jsthread *t, struct dom_event *evt)
{
	(void)t;
	(void)evt;
}
