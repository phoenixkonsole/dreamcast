/*
 * <canvas> for scripts and pictures that are not in the page: the connection
 * of canvas.c with JavaScript. Part of ns_js.c.
 * (c) 2026 Pascal Papara, GPL v2 (as NetSurf)
 */

/* larger ones are drawn with half of the pixels in each direction */
#ifdef __DREAMCAST__
#define CANVAS_PIXELS (640 * 480)
#define CANVAS_ALL (640 * 1024)         /* pixels of all of them */
#else
#define CANVAS_PIXELS (4096 * 2048)
#define CANVAS_ALL (4096 * 4096)
#endif
#define DASHES 16

enum draw_kind { D_CONTEXT, D_PATH, D_PAINT };

/* what all three objects begin with; the paths have to be freed at the end */
struct drawing {
	enum draw_kind kind;
	struct drawing *next, **prev;
	struct jsthread *t;
	struct cv_path path;            /* contexts: in canvas pixels */
	float x, y, sx, sy;             /* now, and the start of the line */
};

struct mask {
	int uses;
	uint8_t a[];
};

struct style2d {
	uint32_t colour;
	JSValue object;                 /* or a gradient, a pattern */
};

struct state2d {
	struct state2d *below;
	float m[6];
	struct style2d fill, stroke;
	struct cv_pen pen;
	float dash[DASHES];
	float alpha;
	enum cv_op op;
	int x0, y0, x1, y1;             /* clip */
	struct mask *mask;
	int px, font;                   /* DC_FONT_... */
	JSAtom font_name;
	uint8_t align, baseline;
	bool smooth;
};

struct context2d {
	struct drawing d;
	dom_node *node;                 /* the object has the canvas, which keeps it */
	void *bitmap;
	struct cv cv;
	float k;                        /* pixels for each one of the script */
	struct state2d *s;
};

struct paint2d {
	struct drawing d;
	struct cv_paint p;              /* in user space */
	bool pattern, sorted;
	int n, room;
	float *at;
	uint32_t *colours, *ramp, *px;
};

struct picture {
	struct picture *next;
	struct jsthread *t;
	dom_node *node;
	nsurl *url;
	hlcache_handle *h;
	bool done;
};

static JSClassID draw_class;

/* ---- helpers ---- */

static bool number(JSContext *ctx, JSValueConst v, float *f)
{
	double x;
	int tag = JS_VALUE_GET_TAG(v);

	if (tag == JS_TAG_INT) {
		*f = JS_VALUE_GET_INT(v);
		return true;
	}
	if (JS_TAG_IS_FLOAT64(tag)) {
		*f = JS_VALUE_GET_FLOAT64(v);
		return true;
	}
	if (JS_ToFloat64(ctx, &x, v) < 0)
		return false;
	*f = x;
	return true;
}

static bool numbers(JSContext *ctx, int argc, JSValueConst *argv, int n, float *f)
{
	int i;

	if (argc < n) {
		JS_ThrowTypeError(ctx, "%d arguments needed", n);
		return false;
	}
	for (i = 0; i < n; i++)
		if (!number(ctx, argv[i], &f[i]))
			return false;
	return true;
}

#define NUMBERS(f, n) \
	float f[n]; \
	if (!numbers(ctx, argc, argv, n, f)) \
		return JS_EXCEPTION
#define CONTEXT(c) \
	struct context2d *c = JS_GetOpaque(this_val, draw_class); \
	if (c == NULL || c->d.kind != D_CONTEXT) \
		return JS_ThrowTypeError(ctx, "no context")
#define PATH(d) \
	struct drawing *d = JS_GetOpaque(this_val, draw_class); \
	if (d == NULL || d->kind == D_PAINT) \
		return JS_ThrowTypeError(ctx, "no path")

static const float *matrix(const struct drawing *d)
{
	static const float one[6] = { 1, 0, 0, 1, 0, 0 };
	return d->kind == D_CONTEXT ? ((const struct context2d *)d)->s->m : one;
}

static void multiply(float m[6], const float b[6])
{
	const float a[6] = { m[0], m[1], m[2], m[3], m[4], m[5] };
	m[0] = a[0] * b[0] + a[2] * b[1];
	m[1] = a[1] * b[0] + a[3] * b[1];
	m[2] = a[0] * b[2] + a[2] * b[3];
	m[3] = a[1] * b[2] + a[3] * b[3];
	m[4] = a[0] * b[4] + a[2] * b[5] + a[4];
	m[5] = a[1] * b[4] + a[3] * b[5] + a[5];
}

static float scale_of(const float m[6])
{
	return sqrtf(fabsf(m[0] * m[3] - m[1] * m[2]));
}

static inline uint32_t rgba(int r, int g, int b, int a)
{
	return (uint32_t)a << 24 | b << 16 | g << 8 | r;
}

static int byte_of(float v)
{
	return v <= 0 ? 0 : v >= 255 ? 255 : (int)(v + .5f);
}

/* the ways to write a colour */
static bool colour_of(const char *s, uint32_t *out)
{
	css_color named;
	char word[24];
	size_t n = 0;

	while (*s == ' ')
		s++;
	if (*s == '#') {
		uint32_t v = 0;
		for (s++; isxdigit((unsigned char)s[n]); n++)
			v = v << 4 | (s[n] <= '9' ? s[n] - '0' : (s[n] | 32) - 'a' + 10);
		if (n == 3)
			v = v << 4 | 15;
		else if (n == 6)
			v = v << 8 | 255;
		else if (n != 4 && n != 8)
			return false;
		*out = n < 6 ? rgba((v >> 12 & 15) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17) :
			rgba(v >> 24, v >> 16 & 255, v >> 8 & 255, v & 255);
		return true;
	}
	while (isalpha((unsigned char)s[n]) && n < sizeof(word) - 1) {
		word[n] = s[n] | 32;
		n++;
	}
	word[n] = 0;
	if (s[n] == '(') {
		float v[4] = { 0, 0, 0, 1 };
		bool part[4] = { 0 };
		int i;
		const char *p = s + n + 1;
		char *e;
		for (i = 0; i < 4; i++) {
			while (*p == ' ' || *p == ',' || *p == '/')
				p++;
			v[i] = strtof(p, &e);
			if (e == p)
				break;
			p = e;
			if (*p == '%') {
				part[i] = true;
				p++;
			} else
				while (isalpha((unsigned char)*p))
					p++;
		}
		if (i < 3)
			return false;
		if (i == 3)
			v[3] = 1;
		if (part[3])
			v[3] /= 100;
		if (strncmp(word, "hsl", 3) == 0) {
			const float h = fmodf(fmodf(v[0], 360) + 360, 360) / 30, sat = fminf(fmaxf(v[1], 0), 100) / 100,
				l = fminf(fmaxf(v[2], 0), 100) / 100, a = sat * fminf(l, 1 - l);
			for (i = 0; i < 3; i++) {
				const float q = fmodf((i == 0 ? 0 : i == 1 ? 8 : 4) + h, 12);
				v[i] = (l - a * fmaxf(-1, fminf(fminf(q - 3, 9 - q), 1))) * 255;
			}
		} else if (strncmp(word, "rgb", 3) == 0) {
			for (i = 0; i < 3; i++)
				if (part[i])
					v[i] *= 2.55f;
		} else
			return false;
		*out = rgba(byte_of(v[0]), byte_of(v[1]), byte_of(v[2]), byte_of(v[3] * 255));
		return true;
	}
	if (strcmp(word, "transparent") == 0) {
		*out = 0;
		return true;
	}
	if (n == 0 || !nscss_parse_colour(word, &named))
		return false;
	*out = rgba(named >> 16 & 255, named >> 8 & 255, named & 255, 255);
	return true;
}

static JSValue colour_text(JSContext *ctx, uint32_t c)
{
	char s[48];

	if (c >> 24 == 255)
		snprintf(s, sizeof(s), "#%02x%02x%02x", (int)(c & 255), (int)(c >> 8 & 255), (int)(c >> 16 & 255));
	else
		snprintf(s, sizeof(s), "rgba(%d, %d, %d, %.3g)", (int)(c & 255), (int)(c >> 8 & 255), (int)(c >> 16 & 255),
			 (double)((c >> 24) / 255.f));
	return JS_NewString(ctx, s);
}

/* ---- the objects ---- */

static void *drawing_new(JSContext *ctx, enum draw_kind kind, size_t size, JSValue *object)
{
	struct jsthread *t = js_thread(ctx);
	struct drawing *d = js_mallocz(ctx, size);

	*object = JS_EXCEPTION;
	if (d == NULL)
		return NULL;
	*object = JS_NewObjectProtoClass(ctx, t->proto_draw[kind], draw_class);
	if (JS_IsException(*object)) {
		js_free(ctx, d);
		return NULL;
	}
	d->kind = kind;
	d->t = t;
	d->next = t->drawings;
	d->prev = &t->drawings;
	if (d->next != NULL)
		d->next->prev = &d->next;
	t->drawings = d;
	JS_SetOpaque(*object, d);
	return d;
}

static void mask_drop(JSRuntime *rt, struct mask *m)
{
	if (m != NULL && --m->uses == 0)
		js_free_rt(rt, m);
}

static void state_drop(JSRuntime *rt, struct context2d *c)
{
	struct state2d *s = c->s;

	c->s = s->below;
	JS_FreeValueRT(rt, s->fill.object);
	JS_FreeValueRT(rt, s->stroke.object);
	JS_FreeAtomRT(rt, s->font_name);
	mask_drop(rt, s->mask);
	js_free_rt(rt, s);
}

static void draw_finalizer(JSRuntime *rt, JSValue v)
{
	struct drawing *d = JS_GetOpaque(v, draw_class);

	if (d == NULL)
		return;
	*d->prev = d->next;
	if (d->next != NULL)
		d->next->prev = d->prev;
	cv_path_free(&d->path);
	if (d->kind == D_CONTEXT) {
		struct context2d *c = (struct context2d *)d;
		d->t->pixels -= c->cv.w * c->cv.h;
		while (c->s != NULL)
			state_drop(rt, c);
	} else if (d->kind == D_PAINT) {
		struct paint2d *p = (struct paint2d *)d;
		js_free_rt(rt, p->at);
		js_free_rt(rt, p->colours);
		js_free_rt(rt, p->ramp);
		js_free_rt(rt, p->px);
	}
	js_free_rt(rt, d);
}

static void draw_mark(JSRuntime *rt, JSValueConst v, JS_MarkFunc *mark)
{
	struct drawing *d = JS_GetOpaque(v, draw_class);
	struct state2d *s;

	if (d == NULL || d->kind != D_CONTEXT)
		return;
	for (s = ((struct context2d *)d)->s; s != NULL; s = s->below) {
		JS_MarkValue(rt, s->fill.object, mark);
		JS_MarkValue(rt, s->stroke.object, mark);
	}
}

/* at the end no finalizer runs, and all else is memory of the engine */
static void drawings_drop(struct jsthread *t)
{
	struct drawing *d;
	for (d = t->drawings; d != NULL; d = d->next)
		cv_path_free(&d->path);
	t->drawings = NULL;
}

/* the pixels belong to the node */
static void canvas_node_handler(dom_node_operation op, dom_string *key, void *data,
		struct dom_node *src, struct dom_node *dst)
{
	(void)key; (void)src; (void)dst;
	if (op == DOM_NODE_DELETED && data != NULL)
		guit->bitmap->destroy(data);
}

static int canvas_side(dom_node *n, dom_string *name, int otherwise)
{
	dom_string *s = NULL;
	int v = otherwise;

	dom_element_get_attribute(n, name, &s);
	if (s != NULL) {
		char *e;
		const long l = strtol(dom_string_data(s), &e, 10);
		if (e != dom_string_data(s) && l >= 0)
			v = l > 32767 ? 32767 : l;
		dom_string_unref(s);
	}
	return v;
}

static void canvas_size(dom_node *n, int *w, int *h)
{
	*w = canvas_side(n, reflect_strings[A_width], 300);
	*h = canvas_side(n, reflect_strings[A_height], 150);
}

static bool state_start(JSContext *ctx, struct context2d *c)
{
	struct state2d *s = js_mallocz(ctx, sizeof(*s));

	if (s == NULL)
		return false;
	while (c->s != NULL)
		state_drop(JS_GetRuntime(ctx), c);
	s->m[0] = s->m[3] = c->k;
	s->fill.colour = s->stroke.colour = 0xff000000;
	s->fill.object = s->stroke.object = JS_UNDEFINED;
	s->pen.width = 1;
	s->pen.miter = 10;
	s->alpha = 1;
	s->x1 = c->cv.w;
	s->y1 = c->cv.h;
	s->px = 10;
	s->font_name = JS_NewAtom(ctx, "10px sans-serif");
	s->smooth = true;
	c->s = s;
	return true;
}

/* new pixels as large as the attributes say */
static bool canvas_start(JSContext *ctx, struct context2d *c)
{
	struct jsthread *t = js_thread(ctx);
	int w, h, i, others = t->pixels - c->cv.w * c->cv.h;
	void *old = NULL;

	canvas_size(c->node, &w, &h);
	if (others > 0 && others + w * h > CANVAS_ALL) {
		JS_RunGC(t->rt);
		others = t->pixels - c->cv.w * c->cv.h;
	}
	c->k = 1;
	while (w * h * c->k * c->k > CANVAS_PIXELS || (c->k > .1f && others + w * h * c->k * c->k > CANVAS_ALL))
		c->k /= 2;
	w = (int)ceilf(w * c->k);
	h = (int)ceilf(h * c->k);
	w = w < 1 ? 1 : w;
	h = h < 1 ? 1 : h;
	if (c->bitmap != NULL && w == c->cv.w && h == c->cv.h) {
		for (i = 0; i < h; i++)
			cv_fill32(c->cv.px + i * c->cv.stride, 0, w);
	} else {
		t->pixels -= c->cv.w * c->cv.h;
		c->cv.w = c->cv.h = 0;
		if (c->bitmap != NULL)
			dom_node_set_user_data(c->node, corestring_dom___ns_key_canvas_node_data, NULL, NULL, &old);
		if (old != NULL)
			guit->bitmap->destroy(old);
		c->bitmap = guit->bitmap->create(w, h, BITMAP_NONE);
		if (c->bitmap == NULL) {
			c->cv.px = NULL;
			return false;
		}
		dom_node_set_user_data(c->node, corestring_dom___ns_key_canvas_node_data, c->bitmap, canvas_node_handler, &old);
		c->cv.px = (uint32_t *)guit->bitmap->get_buffer(c->bitmap);
		c->cv.stride = guit->bitmap->get_rowstride(c->bitmap) / 4;
		c->cv.w = w;
		c->cv.h = h;
		t->pixels += w * h;
		for (i = 0; i < h; i++)
			cv_fill32(c->cv.px + i * c->cv.stride, 0, w);
	}
	c->cv.dx0 = c->cv.dy0 = 0;
	c->cv.dx1 = w;
	c->cv.dy1 = h;
	cv_path_clear(&c->d.path);
	return state_start(ctx, c);
}

/* context(canvas) -> the object, or null */
METHOD(d_context)
{
	dom_node *n = js_node(ctx, argv[0]);
	struct context2d *c;
	JSValue v;

	(void)this_val; (void)argc;
	if (n == NULL)
		return JS_EXCEPTION;
	c = drawing_new(ctx, D_CONTEXT, sizeof(*c), &v);
	if (c == NULL)
		return v;
	c->node = n;
	if (!canvas_start(ctx, c)) {
		JS_FreeValue(ctx, v);
		return JS_NULL;
	}
	return v;
}

/* reset(context): the canvas has another size */
METHOD(d_reset)
{
	struct context2d *c = JS_GetOpaque(argv[0], draw_class);

	(void)this_val; (void)argc;
	if (c == NULL || c->d.kind != D_CONTEXT || !canvas_start(ctx, c))
		return JS_ThrowOutOfMemory(ctx);
	return JS_UNDEFINED;
}

/* shows what has changed */
static void canvases_show(struct jsthread *t)
{
	struct drawing *d;

	for (d = t->drawings; d != NULL; d = d->next) {
		struct context2d *c = (struct context2d *)d;
		struct box *b;
		int x, y, w, h;
		if (d->kind != D_CONTEXT || c->cv.dx1 <= c->cv.dx0)
			continue;
		w = c->cv.w;
		h = c->cv.h;
		if (t->c->had_initial_layout && t->c->changed == 0 && in_document(t, c->node) &&
		    (b = box_for_node(c->node)) != NULL && b->width > 0 && b->height > 0) {
			const int x0 = c->cv.dx0 * b->width / w, y0 = c->cv.dy0 * b->height / h;
			box_coords(b, &x, &y);
			content__request_redraw((struct content *)t->c, x + b->padding[LEFT] + x0, y + b->padding[TOP] + y0,
					(c->cv.dx1 * b->width + w - 1) / w - x0 + 1, (c->cv.dy1 * b->height + h - 1) / h - y0 + 1);
		}
		guit->bitmap->modified(c->bitmap);
		c->cv.dx0 = w;
		c->cv.dy0 = h;
		c->cv.dx1 = c->cv.dy1 = 0;
	}
}

/* ---- state ---- */

METHOD(c2_save)
{
	struct state2d *s;
	CONTEXT(c);

	(void)argc; (void)argv;
	s = js_malloc(ctx, sizeof(*s));
	if (s == NULL)
		return JS_EXCEPTION;
	*s = *c->s;
	s->below = c->s;
	JS_DupValue(ctx, s->fill.object);
	JS_DupValue(ctx, s->stroke.object);
	JS_DupAtom(ctx, s->font_name);
	if (s->mask != NULL)
		s->mask->uses++;
	c->s = s;
	return JS_UNDEFINED;
}

METHOD(c2_restore)
{
	CONTEXT(c);
	(void)argc; (void)argv;
	if (c->s->below != NULL)
		state_drop(JS_GetRuntime(ctx), c);
	return JS_UNDEFINED;
}

METHOD(c2_reset)
{
	CONTEXT(c);
	(void)argc; (void)argv;
	return canvas_start(ctx, c) ? JS_UNDEFINED : JS_EXCEPTION;
}

METHOD(c2_translate)
{
	CONTEXT(c);
	NUMBERS(f, 2);
	c->s->m[4] += c->s->m[0] * f[0] + c->s->m[2] * f[1];
	c->s->m[5] += c->s->m[1] * f[0] + c->s->m[3] * f[1];
	return JS_UNDEFINED;
}

METHOD(c2_scale)
{
	CONTEXT(c);
	NUMBERS(f, 2);
	c->s->m[0] *= f[0];
	c->s->m[1] *= f[0];
	c->s->m[2] *= f[1];
	c->s->m[3] *= f[1];
	return JS_UNDEFINED;
}

METHOD(c2_rotate)
{
	CONTEXT(c);
	NUMBERS(f, 1);
	const float r[6] = { cosf(f[0]), sinf(f[0]), -sinf(f[0]), cosf(f[0]), 0, 0 };
	multiply(c->s->m, r);
	return JS_UNDEFINED;
}

/* a matrix as six numbers or as an object */
static bool matrix_arg(JSContext *ctx, int argc, JSValueConst *argv, float f[6])
{
	static const char *const names[] = { "a", "b", "c", "d", "e", "f" };
	int i;

	if (argc >= 6)
		return numbers(ctx, argc, argv, 6, f);
	f[0] = f[3] = 1;
	f[1] = f[2] = f[4] = f[5] = 0;
	if (argc > 0 && JS_IsObject(argv[0]))
		for (i = 0; i < 6; i++) {
			JSValue v = JS_GetPropertyStr(ctx, argv[0], names[i]);
			const bool ok = JS_IsUndefined(v) || number(ctx, v, &f[i]);
			JS_FreeValue(ctx, v);
			if (!ok)
				return false;
		}
	return true;
}

/* magic 1: from the start */
METHODM(c2_transform)
{
	float f[6];
	CONTEXT(c);

	if (!matrix_arg(ctx, magic == 2 ? 0 : argc, argv, f))
		return JS_EXCEPTION;
	if (magic != 0) {
		c->s->m[0] = c->s->m[3] = c->k;
		c->s->m[1] = c->s->m[2] = c->s->m[4] = c->s->m[5] = 0;
	}
	multiply(c->s->m, f);
	return JS_UNDEFINED;
}

GETM(c2_matrix)
{
	CONTEXT(c);
	return JS_NewFloat64(ctx, c->s->m[magic] / c->k);
}

enum { S_WIDTH, S_MITER, S_ALPHA, S_DASH_AT, S_SMOOTH };

GETM(c2_get)
{
	CONTEXT(c);
	switch (magic) {
	case S_WIDTH: return JS_NewFloat64(ctx, c->s->pen.width);
	case S_MITER: return JS_NewFloat64(ctx, c->s->pen.miter);
	case S_ALPHA: return JS_NewFloat64(ctx, c->s->alpha);
	case S_DASH_AT: return JS_NewFloat64(ctx, c->s->pen.dash_at);
	default: return JS_NewBool(ctx, c->s->smooth);
	}
}

SETM(c2_set)
{
	float f;
	CONTEXT(c);

	if (magic == S_SMOOTH) {
		c->s->smooth = JS_ToBool(ctx, val);
		return JS_UNDEFINED;
	}
	if (!number(ctx, val, &f))
		return JS_EXCEPTION;
	if (!isfinite(f))
		return JS_UNDEFINED;
	if (magic == S_WIDTH && f > 0)
		c->s->pen.width = f;
	else if (magic == S_MITER && f > 0)
		c->s->pen.miter = f;
	else if (magic == S_ALPHA && f >= 0 && f <= 1)
		c->s->alpha = f;
	else if (magic == S_DASH_AT)
		c->s->pen.dash_at = f;
	return JS_UNDEFINED;
}

static const char *const op_names[] = {
	"source-over", "source-in", "source-out", "source-atop", "destination-over", "destination-in", "destination-out",
	"destination-atop", "lighter", "copy", "xor", "multiply", "screen", "overlay", "darken", "lighten", "color-dodge",
	"color-burn", "hard-light", "soft-light", "difference", "exclusion", NULL
};
static const char *const cap_names[] = { "butt", "round", "square", NULL };
static const char *const join_names[] = { "miter", "round", "bevel", NULL };
static const char *const align_names[] = { "start", "end", "left", "right", "center", NULL };
static const char *const baseline_names[] = { "alphabetic", "top", "hanging", "middle", "ideographic", "bottom", NULL };
static const char *const *const word_lists[] = { op_names, cap_names, join_names, align_names, baseline_names };
enum { W_OP, W_CAP, W_JOIN, W_ALIGN, W_BASELINE };

GETM(c2_get_word)
{
	int i;
	CONTEXT(c);
	i = magic == W_OP ? (int)c->s->op : magic == W_CAP ? (int)c->s->pen.cap : magic == W_JOIN ? (int)c->s->pen.join :
		magic == W_ALIGN ? c->s->align : c->s->baseline;
	return JS_NewString(ctx, word_lists[magic][i]);
}

SETM(c2_set_word)
{
	const char *s;
	int i;
	CONTEXT(c);

	s = JS_ToCString(ctx, val);
	if (s == NULL)
		return JS_EXCEPTION;
	for (i = 0; word_lists[magic][i] != NULL; i++)
		if (strcmp(word_lists[magic][i], s) == 0)
			break;
	JS_FreeCString(ctx, s);
	if (word_lists[magic][i] == NULL)
		return JS_UNDEFINED;
	switch (magic) {
	case W_OP: c->s->op = i; break;
	case W_CAP: c->s->pen.cap = i; break;
	case W_JOIN: c->s->pen.join = i; break;
	case W_ALIGN: c->s->align = i; break;
	default: c->s->baseline = i; break;
	}
	return JS_UNDEFINED;
}

GETM(c2_get_style)
{
	const struct style2d *y;
	CONTEXT(c);
	y = magic ? &c->s->stroke : &c->s->fill;
	return JS_IsUndefined(y->object) ? colour_text(ctx, y->colour) : JS_DupValue(ctx, y->object);
}

SETM(c2_set_style)
{
	struct style2d *y;
	const struct drawing *d = JS_GetOpaque(val, draw_class);
	uint32_t colour;
	const char *s;
	CONTEXT(c);

	y = magic ? &c->s->stroke : &c->s->fill;
	if (d != NULL && d->kind == D_PAINT) {
		JS_FreeValue(ctx, y->object);
		y->object = JS_DupValue(ctx, val);
		return JS_UNDEFINED;
	}
	s = JS_ToCString(ctx, val);
	if (s == NULL)
		return JS_EXCEPTION;
	if (colour_of(s, &colour)) {
		y->colour = colour;
		JS_FreeValue(ctx, y->object);
		y->object = JS_UNDEFINED;
	}
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

METHOD(c2_set_dash)
{
	uint32_t i, n = 0;
	float dash[DASHES];
	JSValue v;
	CONTEXT(c);

	(void)argc;
	v = JS_GetPropertyStr(ctx, argv[0], "length");
	JS_ToUint32(ctx, &n, v);
	JS_FreeValue(ctx, v);
	n = n > DASHES ? DASHES : n;
	for (i = 0; i < n; i++) {
		v = JS_GetPropertyUint32(ctx, argv[0], i);
		if (!number(ctx, v, &dash[i])) {
			JS_FreeValue(ctx, v);
			return JS_EXCEPTION;
		}
		JS_FreeValue(ctx, v);
		if (!(dash[i] >= 0) || !isfinite(dash[i]))
			return JS_UNDEFINED;
	}
	memcpy(c->s->dash, dash, n * sizeof(*dash));
	c->s->pen.dashes = n;
	return JS_UNDEFINED;
}

METHOD(c2_get_dash)
{
	JSValue v;
	int i, n;
	CONTEXT(c);

	(void)argc; (void)argv;
	v = JS_NewArray(ctx);
	n = c->s->pen.dashes;
	for (i = 0; i < (n & 1 ? 2 * n : n); i++)
		JS_SetPropertyUint32(ctx, v, i, JS_NewFloat64(ctx, c->s->dash[i % n]));
	return v;
}

/* ---- lines ---- */

static inline void put_point(struct drawing *d, const float *m, float x, float y, bool move)
{
	(move ? cv_move : cv_line)(&d->path, x * m[0] + y * m[2] + m[4], x * m[1] + y * m[3] + m[5]);
	d->x = x;
	d->y = y;
}

/* magic 1: the start of a line */
METHODM(path_point)
{
	PATH(d);
	NUMBERS(f, 2);
	if (magic || d->path.lines == 0) {
		d->sx = f[0];
		d->sy = f[1];
	}
	put_point(d, matrix(d), f[0], f[1], magic || d->path.lines == 0);
	return JS_UNDEFINED;
}

METHOD(path_close)
{
	PATH(d);
	(void)argc; (void)argv;
	cv_close(&d->path);
	d->x = d->sx;
	d->y = d->sy;
	return JS_UNDEFINED;
}

/* how many pieces for a curve: M is how far its points are from even steps */
static int pieces(float distance, float scale)
{
	const float n = sqrtf(distance * scale * 5) + 1;
	return n >= 60 ? 60 : n >= 1 ? (int)n : 1;
}

static float scale_for(const struct drawing *d)
{
	return d->kind == D_CONTEXT ? scale_of(matrix(d)) : 1.5f;
}

static void path_begin(struct drawing *d, float x, float y)
{
	if (d->path.lines == 0) {
		d->sx = x;
		d->sy = y;
		put_point(d, matrix(d), x, y, true);
	}
}

METHOD(path_quadratic)
{
	int i, n;
	PATH(d);
	NUMBERS(f, 4);
	const float *m = matrix(d);

	path_begin(d, f[0], f[1]);
	const float x = d->x, y = d->y;
	n = pieces(hypotf(x - 2 * f[0] + f[2], y - 2 * f[1] + f[3]) * .25f, scale_for(d));
	for (i = 1; i <= n; i++) {
		const float t = (float)i / n, u = 1 - t, a = u * u, b = 2 * u * t, e = t * t;
		put_point(d, m, a * x + b * f[0] + e * f[2], a * y + b * f[1] + e * f[3], false);
	}
	return JS_UNDEFINED;
}

METHOD(path_cubic)
{
	int i, n;
	PATH(d);
	NUMBERS(f, 6);
	const float *m = matrix(d);

	path_begin(d, f[0], f[1]);
	const float x = d->x, y = d->y;
	n = pieces(fmaxf(hypotf(x - 2 * f[0] + f[2], y - 2 * f[1] + f[3]), hypotf(f[0] - 2 * f[2] + f[4], f[1] - 2 * f[3] + f[5])) * .75f,
			scale_for(d));
	for (i = 1; i <= n; i++) {
		const float t = (float)i / n, u = 1 - t, a = u * u * u, b = 3 * u * u * t, e = 3 * u * t * t, g = t * t * t;
		put_point(d, m, a * x + b * f[0] + e * f[2] + g * f[4], a * y + b * f[1] + e * f[3] + g * f[5], false);
	}
	return JS_UNDEFINED;
}

#define TURN (2 * (float)M_PI)

static void arc(struct drawing *d, float cx, float cy, float rx, float ry, float turn, float from, float to, bool back)
{
	const float *m = matrix(d), ct = cosf(turn), st = sinf(turn);
	float sweep = to - from, c, s, dc, ds;
	int i, n;

	if (back) {
		if (sweep <= -TURN)
			sweep = -TURN;
		else {
			sweep = fmodf(sweep, TURN);
			if (sweep > 0)
				sweep -= TURN;
		}
	} else {
		if (sweep >= TURN)
			sweep = TURN;
		else {
			sweep = fmodf(sweep, TURN);
			if (sweep < 0)
				sweep += TURN;
		}
	}
	n = (int)ceilf(fabsf(sweep) * sqrtf(fmaxf(rx, ry) * scale_for(d)) * .8f) + 1;
	n = n > 200 ? 200 : n;
	if (fabsf(sweep) > 6 && n < 8)
		n = 8;
	c = cosf(from);
	s = sinf(from);
	dc = cosf(sweep / n);
	ds = sinf(sweep / n);
	for (i = 0; i <= n; i++) {
		const float x = c * rx, y = s * ry, z = c;
		if (i == 0)
			path_begin(d, cx + x * ct - y * st, cy + x * st + y * ct);
		put_point(d, m, cx + x * ct - y * st, cy + x * st + y * ct, false);
		c = c * dc - s * ds;
		s = s * dc + z * ds;
	}
}

METHOD(path_arc)
{
	PATH(d);
	NUMBERS(f, 5);
	if (f[2] < 0)
		return JS_ThrowRangeError(ctx, "negative radius");
	arc(d, f[0], f[1], f[2], f[2], 0, f[3], f[4], argc > 5 && JS_ToBool(ctx, argv[5]));
	return JS_UNDEFINED;
}

METHOD(path_ellipse)
{
	PATH(d);
	NUMBERS(f, 7);
	if (f[2] < 0 || f[3] < 0)
		return JS_ThrowRangeError(ctx, "negative radius");
	arc(d, f[0], f[1], f[2], f[3], f[4], f[5], f[6], argc > 7 && JS_ToBool(ctx, argv[7]));
	return JS_UNDEFINED;
}

METHOD(path_arc_to)
{
	PATH(d);
	NUMBERS(f, 5);
	path_begin(d, f[0], f[1]);
	float ux = d->x - f[0], uy = d->y - f[1], vx = f[2] - f[0], vy = f[3] - f[1];
	const float a = hypotf(ux, uy), b = hypotf(vx, vy), r = f[4];
	float cross, cosine, far, cx, cy;

	if (a < 1e-6f || b < 1e-6f || r <= 0) {
		put_point(d, matrix(d), f[0], f[1], false);
		return JS_UNDEFINED;
	}
	ux /= a, uy /= a, vx /= b, vy /= b;
	cross = ux * vy - uy * vx;
	cosine = ux * vx + uy * vy;
	if (fabsf(cross) < 1e-5f) {
		put_point(d, matrix(d), f[0], f[1], false);
		return JS_UNDEFINED;
	}
	far = r * (1 + cosine) / fabsf(cross);          /* r / tan(half of the angle) */
	{
		const float x0 = f[0] + ux * far, y0 = f[1] + uy * far, x1 = f[0] + vx * far, y1 = f[1] + vy * far,
			side = cross > 0 ? 1 : -1;
		cx = x0 - uy * r * side;
		cy = y0 + ux * r * side;
		put_point(d, matrix(d), x0, y0, false);
		arc(d, cx, cy, r, r, 0, atan2f(y0 - cy, x0 - cx), atan2f(y1 - cy, x1 - cx), cross > 0);
	}
	return JS_UNDEFINED;
}

METHOD(path_rect)
{
	PATH(d);
	NUMBERS(f, 4);
	const float *m = matrix(d);
	put_point(d, m, f[0], f[1], true);
	put_point(d, m, f[0] + f[2], f[1], false);
	put_point(d, m, f[0] + f[2], f[1] + f[3], false);
	put_point(d, m, f[0], f[1] + f[3], false);
	cv_close(&d->path);
	put_point(d, m, f[0], f[1], true);
	d->sx = f[0];
	d->sy = f[1];
	return JS_UNDEFINED;
}

METHOD(path_round_rect)
{
	float r[4] = { 0 }, k = 1;
	uint32_t i, n = 1;
	PATH(d);
	NUMBERS(f, 4);
	const float *m = matrix(d);

	if (argc > 4 && JS_IsArray(ctx, argv[4])) {
		JSValue v = JS_GetPropertyStr(ctx, argv[4], "length");
		JS_ToUint32(ctx, &n, v);
		JS_FreeValue(ctx, v);
		for (i = 0; i < n && i < 4; i++) {
			v = JS_GetPropertyUint32(ctx, argv[4], i);
			number(ctx, v, &r[i]);
			JS_FreeValue(ctx, v);
		}
	} else if (argc > 4 && !number(ctx, argv[4], &r[0]))
		return JS_EXCEPTION;
	if (n < 2) r[1] = r[0];
	if (n < 3) r[2] = r[0];
	if (n < 4) r[3] = r[1];
	if (f[2] < 0) f[0] += f[2], f[2] = -f[2];
	if (f[3] < 0) f[1] += f[3], f[3] = -f[3];
	for (i = 0; i < 4; i++) {
		const float sum = r[i] + r[(i + 1) & 3], side = i & 1 ? f[3] : f[2];
		if (sum * k > side)
			k = side / sum;
	}
	for (i = 0; i < 4; i++)
		r[i] = fmaxf(r[i] * k, 0);
	put_point(d, m, f[0] + r[0], f[1], true);
	arc(d, f[0] + f[2] - r[1], f[1] + r[1], r[1], r[1], 0, -TURN / 4, 0, false);
	arc(d, f[0] + f[2] - r[2], f[1] + f[3] - r[2], r[2], r[2], 0, 0, TURN / 4, false);
	arc(d, f[0] + r[3], f[1] + f[3] - r[3], r[3], r[3], 0, TURN / 4, TURN / 2, false);
	arc(d, f[0] + r[0], f[1] + r[0], r[0], r[0], 0, TURN / 2, TURN * .75f, false);
	cv_close(&d->path);
	put_point(d, m, f[0], f[1], true);
	return JS_UNDEFINED;
}

METHOD(c2_begin)
{
	CONTEXT(c);
	(void)argc; (void)argv;
	cv_path_clear(&c->d.path);
	return JS_UNDEFINED;
}

/* path([other]) for Path2D; svg data are done in the prelude */
METHOD(d_path)
{
	const struct drawing *from = argc > 0 ? JS_GetOpaque(argv[0], draw_class) : NULL;
	static const float one[6] = { 1, 0, 0, 1, 0, 0 };
	JSValue v;
	struct drawing *d = drawing_new(ctx, D_PATH, sizeof(*d), &v);

	(void)this_val;
	if (d != NULL && from != NULL && from->kind == D_PATH)
		cv_path_add(&d->path, &from->path, one);
	return v;
}

METHOD(path_add)
{
	const struct drawing *from = argc > 0 ? JS_GetOpaque(argv[0], draw_class) : NULL;
	float f[6];
	PATH(d);

	if (from == NULL || from->kind != D_PATH || !matrix_arg(ctx, argc - 1, argv + 1, f))
		return JS_ThrowTypeError(ctx, "no path");
	if (from != d)
		cv_path_add(&d->path, &from->path, f);
	return JS_UNDEFINED;
}

/* ---- areas ---- */

/* the state for canvas.c; false: nothing to do */
static bool canvas_use(struct context2d *c)
{
	struct cv *v = &c->cv;
	const struct state2d *s = c->s;

	if (c->bitmap == NULL || v->px == NULL)
		return false;
	v->x0 = s->x0;
	v->y0 = s->y0;
	v->x1 = s->x1;
	v->y1 = s->y1;
	v->mask = s->mask != NULL ? s->mask->a : NULL;
	v->op = s->op;
	v->alpha = byte_of(s->alpha * 255);
	return v->x1 > v->x0 && v->y1 > v->y0;
}

static bool paint_of(JSContext *ctx, struct context2d *c, const struct style2d *y, struct cv_paint *p)
{
	struct paint2d *g = JS_GetOpaque(y->object, draw_class);
	float inv[6];

	if (g == NULL) {
		*p = (struct cv_paint){ .kind = CV_COLOUR, .colour = y->colour };
		return true;
	}
	if (!g->pattern && !g->sorted) {
		if (g->ramp == NULL)
			g->ramp = js_malloc(ctx, 256 * sizeof(*g->ramp));
		if (g->ramp == NULL)
			return false;
		cv_ramp(g->ramp, g->at, g->colours, g->n);
		g->sorted = true;
	}
	*p = g->p;
	p->ramp = g->ramp;
	if (!cv_invert(c->s->m, inv))
		return false;
	/* first to the user, then to the paint */
	memcpy(p->m, g->p.m, sizeof(p->m));
	multiply(p->m, inv);
	return g->pattern || g->n > 0;
}

/* [path], [rule] */
static const struct cv_path *path_args(JSContext *ctx, struct context2d *c, int argc, JSValueConst *argv,
		struct cv_path *own, bool *evenodd)
{
	const struct drawing *d = argc > 0 ? JS_GetOpaque(argv[0], draw_class) : NULL;
	const struct cv_path *p = &c->d.path;

	if (d != NULL && d->kind == D_PATH) {
		cv_path_add(own, &d->path, c->s->m);
		p = own;
		argc--;
		argv++;
	}
	*evenodd = false;
	if (argc > 0 && JS_IsString(argv[0])) {
		const char *s = JS_ToCString(ctx, argv[0]);
		*evenodd = s != NULL && strcmp(s, "evenodd") == 0;
		JS_FreeCString(ctx, s);
	}
	return p;
}

METHOD(c2_fill)
{
	struct cv_path own = { 0 };
	struct cv_paint p;
	bool evenodd;
	CONTEXT(c);
	const struct cv_path *path = path_args(ctx, c, argc, argv, &own, &evenodd);

	if (canvas_use(c) && paint_of(ctx, c, &c->s->fill, &p))
		cv_fill(&c->cv, path, evenodd, &p);
	cv_path_free(&own);
	return JS_UNDEFINED;
}

/* the outline of a path in canvas pixels, also in canvas pixels */
static void outline_of(struct context2d *c, const struct cv_path *path, struct cv_path *out)
{
	struct cv_path user = { 0 };
	static const float one[6] = { 1, 0, 0, 1, 0, 0 };
	const float *m = c->s->m;
	struct cv_pen pen = c->s->pen;
	float inv[6];

	pen.dash = c->s->dash;
	if (m[0] == 1 && m[3] == 1 && m[1] == 0 && m[2] == 0) {
		cv_stroke(path, &pen, one, out);
	} else if (cv_invert(m, inv)) {
		cv_path_add(&user, path, inv);
		cv_stroke(&user, &pen, m, out);
		cv_path_free(&user);
	}
}

METHOD(c2_stroke)
{
	struct cv_path own = { 0 }, out = { 0 };
	struct cv_paint p;
	bool evenodd;
	CONTEXT(c);
	const struct cv_path *path = path_args(ctx, c, argc, argv, &own, &evenodd);

	if (canvas_use(c) && paint_of(ctx, c, &c->s->stroke, &p)) {
		outline_of(c, path, &out);
		cv_fill(&c->cv, &out, false, &p);
	}
	cv_path_free(&own);
	cv_path_free(&out);
	return JS_UNDEFINED;
}

METHOD(c2_clip)
{
	struct cv_path own = { 0 };
	struct mask *m;
	bool evenodd;
	CONTEXT(c);
	const struct cv_path *path = path_args(ctx, c, argc, argv, &own, &evenodd);
	struct state2d *s = c->s;
	const float *q = path->p;

	if (!canvas_use(c))
		goto end;
	/* a rectangle of whole pixels needs no mask */
	if (path->n >= 4 && path->n <= 5 && path->closed[0] && (path->n == 4 || path->lines == 2) &&
	    ((q[1] == q[3] && q[2] == q[4] && q[5] == q[7] && q[6] == q[0]) ||
	     (q[0] == q[2] && q[3] == q[5] && q[4] == q[6] && q[7] == q[1])) &&
	    fabsf(q[0]) < 32000 && fabsf(q[1]) < 32000 && fabsf(q[4]) < 32000 && fabsf(q[5]) < 32000) {
		const int x0 = (int)floorf(fminf(q[0], q[4]) + .5f), x1 = (int)floorf(fmaxf(q[0], q[4]) + .5f),
			y0 = (int)floorf(fminf(q[1], q[5]) + .5f), y1 = (int)floorf(fmaxf(q[1], q[5]) + .5f);
		if (x0 > s->x0) s->x0 = x0;
		if (y0 > s->y0) s->y0 = y0;
		if (x1 < s->x1) s->x1 = x1;
		if (y1 < s->y1) s->y1 = y1;
		goto end;
	}
	m = js_malloc(ctx, sizeof(*m) + c->cv.w * c->cv.h);
	if (m == NULL) {
		cv_path_free(&own);
		return JS_EXCEPTION;
	}
	m->uses = 1;
	cv_clip(&c->cv, path, evenodd, m->a);
	s->x0 = c->cv.x0;
	s->y0 = c->cv.y0;
	s->x1 = c->cv.x1;
	s->y1 = c->cv.y1;
	mask_drop(JS_GetRuntime(ctx), s->mask);
	s->mask = m;
end:
	cv_path_free(&own);
	return JS_UNDEFINED;
}

/* a rectangle as a path */
static void corners(const float *m, const float *f, float *q)
{
	const float x[4] = { f[0], f[0] + f[2], f[0] + f[2], f[0] }, y[4] = { f[1], f[1], f[1] + f[3], f[1] + f[3] };
	int i;
	for (i = 0; i < 4; i++) {
		q[i * 2] = x[i] * m[0] + y[i] * m[2] + m[4];
		q[i * 2 + 1] = x[i] * m[1] + y[i] * m[3] + m[5];
	}
}

/* is it one of whole pixels? */
static bool whole(const float *q, int *r)
{
	const float x0 = fminf(q[0], q[4]), y0 = fminf(q[1], q[5]), x1 = fmaxf(q[0], q[4]), y1 = fmaxf(q[1], q[5]);

	if ((q[1] != q[3] || q[2] != q[4]) && (q[0] != q[2] || q[3] != q[5]))
		return false;
	if (!(x0 > -1e6f && y0 > -1e6f && x1 < 1e6f && y1 < 1e6f))
		return false;
	r[0] = (int)floorf(x0 + .5f);
	r[1] = (int)floorf(y0 + .5f);
	r[2] = (int)floorf(x1 + .5f);
	r[3] = (int)floorf(y1 + .5f);
	return fabsf(x0 - r[0]) < .05f && fabsf(y0 - r[1]) < .05f && fabsf(x1 - r[2]) < .05f && fabsf(y1 - r[3]) < .05f;
}

METHODM(c2_rect)        /* 0: fill, 1: clear */
{
	struct cv_paint p;
	float q[8];
	int r[4], start = 0;
	bool closed = true;
	CONTEXT(c);
	NUMBERS(f, 4);
	const struct cv_path path = { q, 4, 4, &start, &closed, 1, 1, false };

	if (!canvas_use(c))
		return JS_UNDEFINED;
	corners(c->s->m, f, q);
	if (magic == 1) {
		c->cv.alpha = 255;
		if (whole(q, r)) {
			cv_clear(&c->cv, r[0], r[1], r[2], r[3]);
		} else {
			c->cv.op = CV_DEST_OUT;
			p = (struct cv_paint){ .kind = CV_COLOUR, .colour = 0xff000000 };
			cv_fill(&c->cv, &path, false, &p);
		}
		return JS_UNDEFINED;
	}
	if (!paint_of(ctx, c, &c->s->fill, &p))
		return JS_UNDEFINED;
	if (whole(q, r))
		cv_rect(&c->cv, r[0], r[1], r[2], r[3], &p);
	else
		cv_fill(&c->cv, &path, false, &p);
	return JS_UNDEFINED;
}

METHOD(c2_stroke_rect)
{
	struct cv_path out = { 0 };
	struct cv_paint p;
	float q[8];
	int start = 0;
	bool closed = true;
	CONTEXT(c);
	NUMBERS(f, 4);
	const struct cv_path path = { q, 4, 4, &start, &closed, 1, 1, false };

	if (!canvas_use(c) || !paint_of(ctx, c, &c->s->stroke, &p))
		return JS_UNDEFINED;
	corners(c->s->m, f, q);
	outline_of(c, &path, &out);
	cv_fill(&c->cv, &out, false, &p);
	cv_path_free(&out);
	return JS_UNDEFINED;
}

METHODM(c2_inside)      /* 1: the outline */
{
	struct cv_path own = { 0 }, out = { 0 };
	bool evenodd, r;
	float f[2];
	CONTEXT(c);
	const int skip = argc > 0 && JS_IsObject(argv[0]);
	const struct cv_path *path;

	if (!numbers(ctx, argc - skip, argv + skip, 2, f))
		return JS_EXCEPTION;
	if (skip) {     /* path, x, y, rule */
		const struct drawing *d = JS_GetOpaque(argv[0], draw_class);
		if (d == NULL || d->kind != D_PATH)
			return JS_ThrowTypeError(ctx, "no path");
		cv_path_add(&own, &d->path, c->s->m);
	}
	path = path_args(ctx, c, argc - skip - 2, argv + skip + 2, &out, &evenodd);
	if (skip)
		path = &own;
	if (magic) {
		outline_of(c, path, &out);
		path = &out;
		evenodd = false;
	}
	r = cv_inside(path, evenodd, f[0] * c->k, f[1] * c->k);
	cv_path_free(&own);
	cv_path_free(&out);
	return JS_NewBool(ctx, r);
}

/* ---- gradients and patterns ---- */

METHODM(c2_gradient)    /* 0: linear, 1: radial, 2: around a point (is not one) */
{
	struct paint2d *g;
	JSValue v;
	CONTEXT(c);
	float f[6];

	(void)c;
	if (!numbers(ctx, argc, argv, magic == 1 ? 6 : magic == 0 ? 4 : 3, f))
		return JS_EXCEPTION;
	g = drawing_new(ctx, D_PAINT, sizeof(*g), &v);
	if (g == NULL)
		return v;
	g->p.m[0] = g->p.m[3] = 1;
	if (magic == 1) {
		g->p.kind = CV_RADIAL;
		g->p.m[4] = -f[0];
		g->p.m[5] = -f[1];
		g->p.cx = f[3] - f[0];
		g->p.cy = f[4] - f[1];
		g->p.r0 = f[2];
		g->p.dr = f[5] - f[2];
		g->p.a = g->p.cx * g->p.cx + g->p.cy * g->p.cy - g->p.dr * g->p.dr;
	} else {
		const float dx = magic ? 1 : f[2] - f[0], dy = magic ? 0 : f[3] - f[1], l = dx * dx + dy * dy, k = l > 0 ? 255 / l : 0;
		g->p.kind = CV_LINEAR;
		g->p.m[0] = dx * k;
		g->p.m[2] = dy * k;
		g->p.m[4] = l > 0 ? -(f[0] * dx + f[1] * dy) * k : 255;
	}
	return v;
}

METHOD(paint_stop)
{
	struct paint2d *g = JS_GetOpaque(this_val, draw_class);
	uint32_t colour;
	float at;
	const char *s;
	int i;

	if (g == NULL || g->d.kind != D_PAINT || g->pattern || argc < 2)
		return JS_ThrowTypeError(ctx, "no gradient");
	if (!number(ctx, argv[0], &at))
		return JS_EXCEPTION;
	if (!(at >= 0 && at <= 1))
		return JS_ThrowRangeError(ctx, "not from 0 to 1");
	s = JS_ToCString(ctx, argv[1]);
	if (s == NULL)
		return JS_EXCEPTION;
	i = colour_of(s, &colour);
	JS_FreeCString(ctx, s);
	if (!i)
		return JS_ThrowSyntaxError(ctx, "no colour");
	if (g->n == g->room) {
		float *a = js_realloc(ctx, g->at, (g->room + 8) * sizeof(*a));
		uint32_t *b;
		if (a == NULL)
			return JS_EXCEPTION;
		g->at = a;
		b = js_realloc(ctx, g->colours, (g->room + 8) * sizeof(*b));
		if (b == NULL)
			return JS_EXCEPTION;
		g->colours = b;
		g->room += 8;
	}
	for (i = g->n++; i > 0 && g->at[i - 1] > at; i--) {
		g->at[i] = g->at[i - 1];
		g->colours[i] = g->colours[i - 1];
	}
	g->at[i] = at;
	g->colours[i] = colour;
	g->sorted = false;
	return JS_UNDEFINED;
}

/* ---- pictures ---- */

static struct picture *picture_find(struct jsthread *t, dom_node *n)
{
	struct picture *p;
	for (p = t->pictures; p != NULL; p = p->next)
		if (p->node == n)
			return p;
	return NULL;
}

static void picture_drop(struct picture *p)
{
	struct picture **q;
	for (q = &p->t->pictures; *q != p; q = &(*q)->next)
		;
	*q = p->next;
	if (p->h != NULL)
		hlcache_handle_release(p->h);
	nsurl_unref(p->url);
	dom_node_unref(p->node);
	free(p);
}

static nserror picture_event(hlcache_handle *h, const hlcache_event *e, void *pw)
{
	struct picture *p = pw;

	switch (e->type) {
	case CONTENT_MSG_DONE:
		p->done = true;
		js_event(p->t, p->node, "load", 0, 0, NULL, 0);
		break;
	case CONTENT_MSG_ERROR:
		p->h = NULL;
		p->done = true;
		hlcache_handle_release(h);
		js_event(p->t, p->node, "error", 0, 0, NULL, 0);
		break;
	default:
		break;
	}
	return NSERROR_OK;
}

static struct picture *picture_load(struct jsthread *t, dom_node *n)
{
	struct picture *p = picture_find(t, n);
	dom_string *s = NULL;
	nsurl *url = NULL;
	hlcache_child_context child;

	dom_element_get_attribute(n, corestring_dom_src, &s);
	if (s != NULL) {
		if (dom_string_byte_length(s) == 0 || nsurl_join(t->c->base_url, dom_string_data(s), &url) != NSERROR_OK)
			url = NULL;
		dom_string_unref(s);
	}
	if (p != NULL && url != NULL && nsurl_compare(url, p->url, NSURL_COMPLETE)) {
		nsurl_unref(url);
		return p;
	}
	if (p != NULL)
		picture_drop(p);
	if (url == NULL)
		return NULL;
	p = calloc(1, sizeof(*p));
	if (p == NULL) {
		nsurl_unref(url);
		return NULL;
	}
	p->t = t;
	p->url = url;
	p->node = dom_node_ref(n);
	p->next = t->pictures;
	t->pictures = p;
	child.charset = t->c->encoding;
	child.quirks = t->c->base.quirks;
	if (hlcache_handle_retrieve(url, HLCACHE_RETRIEVE_SNIFF_TYPE, content_get_url(&t->c->base), NULL, picture_event, p,
			&child, CONTENT_IMAGE, &p->h) != NSERROR_OK) {
		p->h = NULL;
		p->done = true;
	}
	return p;
}

/* the content of an <img>: in the page or our own */
static hlcache_handle *picture_content(struct jsthread *t, dom_node *n)
{
	struct picture *p = picture_find(t, n);
	struct box *b;

	if (p != NULL && p->done && p->h != NULL)
		return p->h;
	if (t->c->had_initial_layout && t->c->changed == 0 && in_document(t, n) && (b = box_for_node(n)) != NULL &&
	    b->object != NULL && content_get_type(b->object) == CONTENT_IMAGE &&
	    content_get_status(b->object) == CONTENT_STATUS_DONE)
		return b->object;
	return NULL;
}

/* picture(img, load) -> [width, height] when it is there, false when it can not be, null: not yet */
METHOD(d_picture)
{
	struct jsthread *t = js_thread(ctx);
	dom_node *n = js_node(ctx, argv[0]);
	hlcache_handle *h;
	const struct picture *p;
	JSValue v;

	(void)this_val;
	if (n == NULL)
		return JS_EXCEPTION;
	if (argc > 1 && JS_ToBool(ctx, argv[1]))
		picture_load(t, n);
	h = picture_content(t, n);
	if (h == NULL) {
		p = picture_find(t, n);
		return p != NULL && p->done ? JS_FALSE : JS_NULL;
	}
	v = JS_NewArray(ctx);
	JS_SetPropertyUint32(ctx, v, 0, JS_NewInt32(ctx, content_get_width(h)));
	JS_SetPropertyUint32(ctx, v, 1, JS_NewInt32(ctx, content_get_height(h)));
	return v;
}

/* the pixels of a canvas or an <img>; K: pixels for each one of the script */
static bool image_of(JSContext *ctx, JSValueConst v, struct cv_image *im, float *k)
{
	struct jsthread *t = js_thread(ctx);
	dom_node *n = js_node_opt(v);
	dom_html_element_type type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	void *b = NULL;

	if (n == NULL || !is_element(RAW(n)))
		return false;
	dom_html_element_get_tag_type(n, &type);
	*k = 1;
	if (type == DOM_HTML_ELEMENT_TYPE_CANVAS) {
		int w, h;
		dom_node_get_user_data(n, corestring_dom___ns_key_canvas_node_data, &b);
		canvas_size(n, &w, &h);
		if (b != NULL && w > 0)
			*k = (float)guit->bitmap->get_width(b) / w;
	} else if (type == DOM_HTML_ELEMENT_TYPE_IMG) {
		hlcache_handle *h = picture_content(t, n);
		if (h != NULL)
			b = content_get_bitmap(h);
		else
			picture_load(t, n);     /* for the next time */
	}
	if (b == NULL)
		return false;
	im->px = (const uint32_t *)guit->bitmap->get_buffer(b);
	im->w = guit->bitmap->get_width(b);
	im->h = guit->bitmap->get_height(b);
	im->stride = guit->bitmap->get_rowstride(b) / 4;
	im->opaque = guit->bitmap->get_opaque(b);
	return im->px != NULL;
}

METHOD(c2_draw_image)
{
	struct cv_image im;
	float f[8], k;
	const int n = argc >= 9 ? 8 : argc >= 5 ? 4 : 2;
	CONTEXT(c);

	if (argc < 3 || !JS_IsObject(argv[0]))
		return JS_ThrowTypeError(ctx, "no picture");
	if (!numbers(ctx, argc - 1, argv + 1, n, f))
		return JS_EXCEPTION;
	if (!image_of(ctx, argv[0], &im, &k) || !canvas_use(c))
		return JS_UNDEFINED;
	if (n != 8) {
		f[4] = f[0];
		f[5] = f[1];
		f[6] = n == 4 ? f[2] : im.w / k;
		f[7] = n == 4 ? f[3] : im.h / k;
		f[0] = f[1] = 0;
		f[2] = im.w / k;
		f[3] = im.h / k;
	}
	if (f[2] < 0) f[0] += f[2], f[2] = -f[2];
	if (f[3] < 0) f[1] += f[3], f[3] = -f[3];
	if (f[2] == 0 || f[3] == 0 || f[6] == 0 || f[7] == 0)
		return JS_UNDEFINED;
	{
		float m[6];
		const float to[6] = { f[6], 0, 0, f[7], f[4], f[5] };
		memcpy(m, c->s->m, sizeof(m));
		multiply(m, to);
		cv_draw(&c->cv, &im, f[0] * k, f[1] * k, f[2] * k, f[3] * k, m);
	}
	return JS_UNDEFINED;
}

METHOD(c2_pattern)
{
	struct cv_image im;
	struct paint2d *g;
	const char *s;
	JSValue v;
	float k;
	int y;
	CONTEXT(c);

	(void)c;
	if (argc < 1 || !JS_IsObject(argv[0]))
		return JS_ThrowTypeError(ctx, "no picture");
	if (!image_of(ctx, argv[0], &im, &k))
		return JS_NULL;
	g = drawing_new(ctx, D_PAINT, sizeof(*g), &v);
	if (g == NULL)
		return v;
	/* it stays as it is now */
	g->px = js_malloc(ctx, im.w * im.h * 4);
	if (g->px == NULL) {
		JS_FreeValue(ctx, v);
		return JS_EXCEPTION;
	}
	for (y = 0; y < im.h; y++)
		memcpy(g->px + y * im.w, im.px + y * im.stride, im.w * 4);
	im.px = g->px;
	im.stride = im.w;
	g->pattern = true;
	g->p.kind = CV_IMAGE;
	g->p.image = im;
	g->p.m[0] = g->p.m[3] = k;
	g->p.x1 = im.w;
	g->p.y1 = im.h;
	g->p.repeat_x = g->p.repeat_y = true;
	if (argc > 1 && JS_IsString(argv[1]) && (s = JS_ToCString(ctx, argv[1])) != NULL) {
		g->p.repeat_x = strcmp(s, "repeat-y") != 0 && strcmp(s, "no-repeat") != 0;
		g->p.repeat_y = strcmp(s, "repeat-x") != 0 && strcmp(s, "no-repeat") != 0;
		JS_FreeCString(ctx, s);
	}
	return v;
}

METHOD(paint_transform)
{
	struct paint2d *g = JS_GetOpaque(this_val, draw_class);
	float f[6], inv[6];

	if (g == NULL || g->d.kind != D_PAINT || !g->pattern || !matrix_arg(ctx, argc, argv, f))
		return JS_ThrowTypeError(ctx, "no pattern");
	if (cv_invert(f, inv)) {
		g->p.m[0] = g->p.m[3] = 1;
		g->p.m[1] = g->p.m[2] = g->p.m[4] = g->p.m[5] = 0;
		multiply(g->p.m, inv);
	}
	return JS_UNDEFINED;
}

static uint8_t *bytes_of(JSContext *ctx, JSValueConst v, size_t *n)
{
	size_t at, each, whole_;
	JSValue b = JS_GetTypedArrayBuffer(ctx, v, &at, n, &each);
	uint8_t *p;

	if (JS_IsException(b))
		return NULL;
	p = JS_GetArrayBuffer(ctx, &whole_, b);
	JS_FreeValue(ctx, b);           /* V has it */
	return p != NULL ? p + at : NULL;
}

/* pixels(context, x, y, w, h) -> Uint8ClampedArray */
METHOD(d_pixels)
{
	struct context2d *c = JS_GetOpaque(argv[0], draw_class);
	int r[4], i, x, y;
	JSValue v, n;
	uint32_t *p;
	size_t size;

	(void)this_val;
	if (c == NULL || c->d.kind != D_CONTEXT || argc < 5)
		return JS_ThrowTypeError(ctx, "no context");
	for (i = 0; i < 4; i++) {
		float f;
		if (!number(ctx, argv[i + 1], &f))
			return JS_EXCEPTION;
		r[i] = f;
	}
	if (r[2] <= 0 || r[3] <= 0 || r[2] > 4096 || r[3] > 4096)
		return JS_ThrowRangeError(ctx, "size");
	n = JS_NewInt32(ctx, r[2] * r[3] * 4);
	v = JS_NewTypedArray(ctx, 1, (JSValueConst *)&n, JS_TYPED_ARRAY_UINT8C);
	if (JS_IsException(v))
		return v;
	p = (uint32_t *)bytes_of(ctx, v, &size);
	if (p == NULL || c->cv.px == NULL)
		return v;
	for (y = 0; y < r[3]; y++, p += r[2]) {
		const int sy = c->k == 1 ? r[1] + y : (int)floorf((r[1] + y) * c->k);
		const uint32_t *s = c->cv.px + sy * c->cv.stride;
		if (sy < 0 || sy >= c->cv.h)
			continue;
		if (c->k == 1) {
			const int x0 = r[0] < 0 ? -r[0] : 0, x1 = r[0] + r[2] > c->cv.w ? c->cv.w - r[0] : r[2];
			if (x1 > x0)
				memcpy(p + x0, s + r[0] + x0, (x1 - x0) * 4);
		} else
			for (x = 0; x < r[2]; x++) {
				const int sx = (int)floorf((r[0] + x) * c->k);
				if (sx >= 0 && sx < c->cv.w)
					p[x] = s[sx];
			}
	}
	return v;
}

/* put(context, bytes, w, h, x, y, dirty x, y, w, h) */
METHOD(d_put)
{
	struct context2d *c = JS_GetOpaque(argv[0], draw_class);
	int r[8], i, x, y, x0, y0, x1, y1;
	const uint8_t *p;       /* a part of an array can start anywhere */
	size_t size;

	(void)this_val;
	if (c == NULL || c->d.kind != D_CONTEXT || argc < 10)
		return JS_ThrowTypeError(ctx, "no context");
	for (i = 0; i < 8; i++) {
		float f;
		if (!number(ctx, argv[i + 2], &f))
			return JS_EXCEPTION;
		r[i] = f;
	}
	p = bytes_of(ctx, argv[1], &size);
	if (p == NULL || r[0] <= 0 || r[1] <= 0 || size / 4 / r[0] < (size_t)r[1])
		return JS_ThrowTypeError(ctx, "no pixels");
	if (c->cv.px == NULL)
		return JS_UNDEFINED;
	if (r[6] < 0) r[4] += r[6], r[6] = -r[6];
	if (r[7] < 0) r[5] += r[7], r[7] = -r[7];
	x0 = r[4] < 0 ? 0 : r[4];
	y0 = r[5] < 0 ? 0 : r[5];
	x1 = r[4] + r[6] > r[0] ? r[0] : r[4] + r[6];
	y1 = r[5] + r[7] > r[1] ? r[1] : r[5] + r[7];
	if (c->k == 1) {
		if (r[2] + x0 < 0) x0 = -r[2];
		if (r[3] + y0 < 0) y0 = -r[3];
		if (r[2] + x1 > c->cv.w) x1 = c->cv.w - r[2];
		if (r[3] + y1 > c->cv.h) y1 = c->cv.h - r[3];
		for (y = y0; y < y1 && x1 > x0; y++)
			memcpy(c->cv.px + (r[3] + y) * c->cv.stride + r[2] + x0, p + (y * r[0] + x0) * 4, (x1 - x0) * 4);
	} else {
		const int a0 = (int)floorf((r[2] + x0) * c->k), a1 = (int)floorf((r[2] + x1) * c->k),
			b0 = (int)floorf((r[3] + y0) * c->k), b1 = (int)floorf((r[3] + y1) * c->k);
		for (y = b0 < 0 ? 0 : b0; y < b1 && y < c->cv.h; y++)
			for (x = a0 < 0 ? 0 : a0; x < a1 && x < c->cv.w; x++) {
				const int sx = (int)(x / c->k) - r[2], sy = (int)(y / c->k) - r[3];
				if (sx >= x0 && sx < x1 && sy >= y0 && sy < y1)
					memcpy(&c->cv.px[y * c->cv.stride + x], p + (sy * r[0] + sx) * 4, 4);
			}
	}
	if (x1 > x0 && y1 > y0) {
		x0 = (int)floorf((r[2] + x0) * c->k), y0 = (int)floorf((r[3] + y0) * c->k);
		x1 = (int)ceilf((r[2] + x1) * c->k), y1 = (int)ceilf((r[3] + y1) * c->k);
		if (x0 < c->cv.dx0) c->cv.dx0 = x0 < 0 ? 0 : x0;
		if (y0 < c->cv.dy0) c->cv.dy0 = y0 < 0 ? 0 : y0;
		if (x1 > c->cv.dx1) c->cv.dx1 = x1 > c->cv.w ? c->cv.w : x1;
		if (y1 > c->cv.dy1) c->cv.dy1 = y1 > c->cv.h ? c->cv.h : y1;
	}
	return JS_UNDEFINED;
}

/* ---- letters ---- */

enum { FONT_BOLD = 1, FONT_ITALIC = 2, FONT_MONO = 4 };

/* draws into MASK (w * h, may be NULL) with the baseline at x, y; *GOT: the
 * size that there is. -> width */
static int letters(int font, int px, int *got, const char *s, size_t n, uint8_t *mask, int w, int h, int x, int y)
{
#ifdef __DREAMCAST__
	return dc_font_mask(font & FONT_BOLD, font & FONT_ITALIC, font & FONT_MONO, px, got, s, n, mask, w, h, x, y);
#else
	/* for tests: a block for each letter */
	int each = px * 6 / 10, i, k, width = 0;
	(void)font;
	*got = px;
	for (; n > 0; n--, s++) {
		if ((*s & 0xc0) == 0x80)
			continue;
		if (mask != NULL && *s != ' ')
			for (i = 0; i < px * 7 / 10; i++)
				for (k = 1; k < each; k++)
					if (y - i >= 0 && y - i < h && x + width + k >= 0 && x + width + k < w)
						mask[(y - i) * w + x + width + k] = 255;
		width += each;
	}
	return width;
#endif
}

GET(c2_get_font)
{
	CONTEXT(c);
	return JS_AtomToString(ctx, c->s->font_name);
}

SET(c2_set_font)
{
	const char *s, *p;
	int font = 0;
	float px = 0;
	CONTEXT(c);

	s = JS_ToCString(ctx, val);
	if (s == NULL)
		return JS_EXCEPTION;
	for (p = s; *p != 0;) {
		if (*p == ' ') {
			p++;
		} else if (isdigit((unsigned char)*p) || *p == '.') {
			char *e;
			const float v = strtof(p, &e);
			p = e;
			if (*p == ' ' || *p == 0) {
				if (v >= 600)
					font |= FONT_BOLD;
				continue;
			}
			px = strncmp(p, "px", 2) == 0 ? v : strncmp(p, "pt", 2) == 0 ? v * 4 / 3 :
				strncmp(p, "em", 2) == 0 || strncmp(p, "rem", 3) == 0 ? v * 16 : *p == '%' ? v * .16f : 0;
			break;
		} else {
			const size_t n = strcspn(p, " ");
			if (strncasecmp(p, "bold", 4) == 0)
				font |= FONT_BOLD;
			else if (strncasecmp(p, "italic", 6) == 0 || strncasecmp(p, "oblique", 7) == 0)
				font |= FONT_ITALIC;
			p += n;
		}
	}
	if (px > 0) {
		if (strcasestr(p, "mono") != NULL || strcasestr(p, "courier") != NULL || strcasestr(p, "consol") != NULL)
			font |= FONT_MONO;
		c->s->px = px < 1 ? 1 : px > 500 ? 500 : (int)(px + .5f);
		c->s->font = font;
		JS_FreeAtom(ctx, c->s->font_name);
		c->s->font_name = JS_NewAtom(ctx, s);
	}
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

/* measure(context, text) -> width, and the size of the letters */
METHOD(d_measure)
{
	struct context2d *c = JS_GetOpaque(argv[0], draw_class);
	const char *s;
	size_t n;
	int got, w;

	(void)this_val; (void)argc;
	if (c == NULL || c->d.kind != D_CONTEXT)
		return JS_ThrowTypeError(ctx, "no context");
	s = JS_ToCStringLen(ctx, &n, argv[1]);
	if (s == NULL)
		return JS_EXCEPTION;
	w = letters(c->s->font, c->s->px, &got, s, n, NULL, 0, 0, 0, 0);
	JS_FreeCString(ctx, s);
	return JS_NewFloat64(ctx, (float)w * c->s->px / (got > 0 ? got : 1));
}

GET(c2_font_px)
{
	CONTEXT(c);
	return JS_NewInt32(ctx, c->s->px);
}

METHODM(c2_text)        /* 1: outlines */
{
	struct state2d *s;
	struct cv_paint p;
	const char *text;
	float f[3], m[6], k, x, y, sx = 1, width;
	size_t n, i;
	int got = 0, w, want, mw, mh, top;
	uint8_t *mask;
	char *line;
	CONTEXT(c);

	if (!numbers(ctx, argc - 1, argv + 1, argc > 3 && !JS_IsUndefined(argv[3]) ? 3 : 2, f))
		return JS_EXCEPTION;
	text = JS_ToCStringLen(ctx, &n, argv[0]);
	if (text == NULL)
		return JS_EXCEPTION;
	s = c->s;
	if (n == 0 || n > 2000 || !canvas_use(c) || !paint_of(ctx, c, magic ? &s->stroke : &s->fill, &p) || (line = strdup(text)) == NULL) {
		JS_FreeCString(ctx, text);
		return JS_UNDEFINED;
	}
	JS_FreeCString(ctx, text);
	for (i = 0; i < n; i++)
		if ((unsigned char)line[i] < ' ')
			line[i] = ' ';
	want = (int)(s->px * scale_of(s->m) + .5f);
	want = want < 1 ? 1 : want > 500 ? 500 : want;
	w = letters(s->font, want, &got, line, n, NULL, 0, 0, 0, 0);
	if (got <= 0 || w <= 0)
		goto end;
	k = (float)s->px / got;         /* a pixel of the letters for the user */
	width = w * k;
	if (argc > 3 && !JS_IsUndefined(argv[3]) && f[2] > 0 && width > f[2]) {
		sx = f[2] / width;
		width = f[2];
	}
	x = f[0] - (s->align == 4 ? width / 2 : s->align == 1 || s->align == 3 ? width : 0);
	y = f[1] + s->px * (s->baseline == 1 ? .9f : s->baseline == 2 ? .75f : s->baseline == 3 ? .33f : s->baseline >= 4 ? -.21f : 0);
	mw = w + got;
	mh = got * 3 / 2 + 2;
	top = got * 11 / 10 + 1;
	/* what can be seen of long lines only */
	if (mw > 4096 || (mask = calloc(mw, mh)) == NULL)
		goto end;
	letters(s->font, want, &got, line, n, mask, mw, mh, got / 4, top);
	if (magic) {            /* wider by the pen */
		const int r = (int)fminf(fmaxf(s->pen.width * scale_of(s->m) / 2 + .5f, 1), 4);
		uint8_t *b = calloc(mw, mh);
		int a, e, u, v;
		if (b != NULL) {
			for (a = 0; a < mh; a++)
				for (e = 0; e < mw; e++) {
					const unsigned q = mask[a * mw + e];
					if (q == 0)
						continue;
					for (v = -r; v <= r; v++)
						for (u = -r; u <= r; u++)
							if (a + v >= 0 && a + v < mh && e + u >= 0 && e + u < mw &&
							    u * u + v * v <= r * r + 1 && b[(a + v) * mw + e + u] < q)
								b[(a + v) * mw + e + u] = q;
				}
			free(mask);
			mask = b;
		}
	}
	memcpy(m, s->m, sizeof(m));
	{
		const float to[6] = { k * sx, 0, 0, k, x - got / 4 * k * sx, y - top * k };
		multiply(m, to);
	}
	if (m[1] == 0 && m[2] == 0 && fabsf(m[0] - 1) < .12f && fabsf(m[3] - 1) < .12f) {
		cv_cover(&c->cv, (int)floorf(m[4] + .5f), (int)floorf(m[5] + .5f), mw, mh, mask, mw, &p);
	} else {                /* as a picture */
		uint32_t *px = malloc(mw * mh * 4);
		const uint32_t colour = p.kind == CV_COLOUR ? p.colour : p.kind == CV_IMAGE ? 0xff000000 : p.ramp[128];
		if (px != NULL) {
			const struct cv_image im = { px, mw, mh, mw, false };
			for (i = 0; i < (size_t)(mw * mh); i++)
				px[i] = (colour & 0xffffff) | ((colour >> 24) * mask[i] / 255) << 24;
			m[0] *= mw, m[1] *= mw, m[2] *= mh, m[3] *= mh;
			cv_draw(&c->cv, &im, 0, 0, mw, mh, m);
			free(px);
		}
	}
	free(mask);
end:
	free(line);
	return JS_UNDEFINED;
}

/* ---- lists ---- */

#define PATH_FUNCTIONS \
	JS_CFUNC_MAGIC_DEF("moveTo", 2, path_point, 1), \
	JS_CFUNC_MAGIC_DEF("lineTo", 2, path_point, 0), \
	JS_CFUNC_DEF("closePath", 0, path_close), \
	JS_CFUNC_DEF("quadraticCurveTo", 4, path_quadratic), \
	JS_CFUNC_DEF("bezierCurveTo", 6, path_cubic), \
	JS_CFUNC_DEF("arc", 5, path_arc), \
	JS_CFUNC_DEF("arcTo", 5, path_arc_to), \
	JS_CFUNC_DEF("ellipse", 7, path_ellipse), \
	JS_CFUNC_DEF("rect", 4, path_rect), \
	JS_CFUNC_DEF("roundRect", 4, path_round_rect)

static const JSCFunctionListEntry path_functions[] = {
	PATH_FUNCTIONS,
	JS_CFUNC_DEF("addPath", 1, path_add),
};

static const JSCFunctionListEntry gradient_functions[] = {
	JS_CFUNC_DEF("addColorStop", 2, paint_stop),
	JS_CFUNC_DEF("setTransform", 1, paint_transform),
};

static const JSCFunctionListEntry context_functions[] = {
	PATH_FUNCTIONS,
	JS_CFUNC_DEF("beginPath", 0, c2_begin),
	JS_CFUNC_DEF("save", 0, c2_save),
	JS_CFUNC_DEF("restore", 0, c2_restore),
	JS_CFUNC_DEF("reset", 0, c2_reset),
	JS_CFUNC_DEF("translate", 2, c2_translate),
	JS_CFUNC_DEF("scale", 2, c2_scale),
	JS_CFUNC_DEF("rotate", 1, c2_rotate),
	JS_CFUNC_MAGIC_DEF("transform", 6, c2_transform, 0),
	JS_CFUNC_MAGIC_DEF("setTransform", 6, c2_transform, 1),
	JS_CFUNC_MAGIC_DEF("resetTransform", 0, c2_transform, 2),
	JS_CGETSET_MAGIC_DEF("_a", c2_matrix, NULL, 0),
	JS_CGETSET_MAGIC_DEF("_b", c2_matrix, NULL, 1),
	JS_CGETSET_MAGIC_DEF("_c", c2_matrix, NULL, 2),
	JS_CGETSET_MAGIC_DEF("_d", c2_matrix, NULL, 3),
	JS_CGETSET_MAGIC_DEF("_e", c2_matrix, NULL, 4),
	JS_CGETSET_MAGIC_DEF("_f", c2_matrix, NULL, 5),
	JS_CGETSET_DEF("_px", c2_font_px, NULL),
	JS_CGETSET_MAGIC_DEF("lineWidth", c2_get, c2_set, S_WIDTH),
	JS_CGETSET_MAGIC_DEF("miterLimit", c2_get, c2_set, S_MITER),
	JS_CGETSET_MAGIC_DEF("globalAlpha", c2_get, c2_set, S_ALPHA),
	JS_CGETSET_MAGIC_DEF("lineDashOffset", c2_get, c2_set, S_DASH_AT),
	JS_CGETSET_MAGIC_DEF("imageSmoothingEnabled", c2_get, c2_set, S_SMOOTH),
	JS_CGETSET_MAGIC_DEF("globalCompositeOperation", c2_get_word, c2_set_word, W_OP),
	JS_CGETSET_MAGIC_DEF("lineCap", c2_get_word, c2_set_word, W_CAP),
	JS_CGETSET_MAGIC_DEF("lineJoin", c2_get_word, c2_set_word, W_JOIN),
	JS_CGETSET_MAGIC_DEF("textAlign", c2_get_word, c2_set_word, W_ALIGN),
	JS_CGETSET_MAGIC_DEF("textBaseline", c2_get_word, c2_set_word, W_BASELINE),
	JS_CGETSET_MAGIC_DEF("fillStyle", c2_get_style, c2_set_style, 0),
	JS_CGETSET_MAGIC_DEF("strokeStyle", c2_get_style, c2_set_style, 1),
	JS_CGETSET_DEF("font", c2_get_font, c2_set_font),
	JS_CFUNC_DEF("setLineDash", 1, c2_set_dash),
	JS_CFUNC_DEF("getLineDash", 0, c2_get_dash),
	JS_CFUNC_DEF("fill", 0, c2_fill),
	JS_CFUNC_DEF("stroke", 0, c2_stroke),
	JS_CFUNC_DEF("clip", 0, c2_clip),
	JS_CFUNC_MAGIC_DEF("fillRect", 4, c2_rect, 0),
	JS_CFUNC_MAGIC_DEF("clearRect", 4, c2_rect, 1),
	JS_CFUNC_DEF("strokeRect", 4, c2_stroke_rect),
	JS_CFUNC_MAGIC_DEF("isPointInPath", 2, c2_inside, 0),
	JS_CFUNC_MAGIC_DEF("isPointInStroke", 2, c2_inside, 1),
	JS_CFUNC_MAGIC_DEF("createLinearGradient", 4, c2_gradient, 0),
	JS_CFUNC_MAGIC_DEF("createRadialGradient", 6, c2_gradient, 1),
	JS_CFUNC_MAGIC_DEF("createConicGradient", 3, c2_gradient, 2),
	JS_CFUNC_DEF("createPattern", 2, c2_pattern),
	JS_CFUNC_DEF("drawImage", 3, c2_draw_image),
	JS_CFUNC_MAGIC_DEF("fillText", 3, c2_text, 0),
	JS_CFUNC_MAGIC_DEF("strokeText", 3, c2_text, 1),
};
