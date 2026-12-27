/* Drawing with the PowerVR2: a track is a heap of chunks with their own scale, so that the matrix unit turns whole
   numbers straight into places on the screen. x ahead, y left, z up. (c) 2026 Pascal Papara, GPL v3 */
#include "dc.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dc/fmath.h>
#include "draw.h"
#include "files.h"
#include "font.inc"

#define NEARZ 0.3f
#define INL static inline __attribute__((always_inline))
#define APART static __attribute__((noinline))
struct TV { float w, x, y, z, u, v; uint32_t c, s; };                   /* in front: x, y on the screen, z = 1 / w; else z is 0 */

int draw_corners, draw_vram_low;
static matrix_t view __attribute__((aligned(32)));
static float cam[3], R[3], U[3], D[3], F, X0, X1, Y0, Y1, CX, CY, edge_x, edge_y;
static TV *cache;
enum { CACHE = 4096 };
static pvr_poly_hdr_t h_flat, h_font, h_ball, h_add, h_mark, h_shadow, h_smoke, h_tread;
static pvr_ptr_t font_mem, ball_mem, shadow_mem;

static struct Pic { pvr_ptr_t mem; pvr_poly_hdr_t h, behind; int side, flags; } pics[NPIC];

static struct { char *file; const TrackMesh *m; const Chunk *chunks; const Batch *batches; const TrackVert *verts; const uint16_t *rows;
                pvr_ptr_t mem; pvr_poly_hdr_t *h; uint8_t *alpha; int ntex; uint32_t back; } trk;
static Model models[MOST_CARS];
static pvr_poly_hdr_t h_car[MOST_CARS][8][2];                          /* seen from the front only; from both sides */
static struct Lamp { float p[3], size; int brake; } lamps[MOST_CARS][8];
static int nlamp[MOST_CARS];
static uint32_t red[32], green[64], blue[32], shade[64], gloss[32];
static float far_ = 1200;

INL float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

/* ------------------------------------------------------------- output */
INL void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c, uint32_t s)
{
	pvr_vertex_t *o = (pvr_vertex_t *)pvr_dr_target();
	o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = s;
	pvr_dr_commit(o);
	draw_corners++;
}
static int split;
static void head(const pvr_poly_hdr_t *h)
{
	if (!split) { pvr_prim(h, sizeof *h); return; }
	uint32_t w[8] __attribute__((aligned(32)));
	memcpy(w, h, 32);
	w[0] |= PVR_USERCLIP_INSIDE << PVR_TA_CMD_USERCLIP_SHIFT;
	pvr_prim(w, 32);
}
static void cut(void)
{
	if (!split) return;
	uint32_t w[8] __attribute__((aligned(32))) = { PVR_CMD_USERCLIP, 0, 0, 0, (uint32_t)X0 / 32, (uint32_t)Y0 / 32, (uint32_t)X1 / 32 - 1, (uint32_t)Y1 / 32 - 1 };
	pvr_prim(w, 32);
}
INL void put(uint32_t flags, const TV *t) { vert(flags, t->x, t->y, t->z, t->u, t->v, t->c, t->s); }

static uint32_t mixc(uint32_t a, uint32_t b, float t)
{
	uint32_t r = 0;
	for (int s = 0; s < 32; s += 8) r |= (uint32_t)((float)((a >> s) & 255) + ((float)((b >> s) & 255) - (float)((a >> s) & 255)) * t) << s;
	return r;
}

INL void project(float x, float y, float z, TV *t)
{
	float w = 1;
	mat_trans_nodiv(x, y, z, w);
	(void)z;
	t->w = w;
	if (__builtin_expect(w < NEARZ, 0)) { t->x = x; t->y = y; t->z = 0; return; }
	float k = frsqrt(w * w);
	t->x = x * k; t->y = y * k; t->z = k;
}

/* a triangle that is partly behind the eye */
APART void clipped(const TV *a, const TV *b, const TV *c)
{
	const TV *t[3] = { a, b, c };
	TV p[3], o[4];
	int n = 0;
	for (int i = 0; i < 3; i++) { p[i] = *t[i]; if (p[i].z != 0) { p[i].x *= p[i].w; p[i].y *= p[i].w; } }
	for (int i = 0; i < 3; i++) {
		const TV *a = &p[i], *b = &p[i < 2 ? i + 1 : 0];
		if (a->w >= NEARZ) o[n++] = *a;
		if ((a->w >= NEARZ) != (b->w >= NEARZ)) {
			float q = (NEARZ - a->w) / (b->w - a->w);
			TV r = { NEARZ, a->x + (b->x - a->x) * q, a->y + (b->y - a->y) * q, 0, a->u + (b->u - a->u) * q, a->v + (b->v - a->v) * q, mixc(a->c, b->c, q), mixc(a->s, b->s, q) };
			o[n++] = r;
		}
	}
	for (int i = 0; i < n; i++) { float q = 1 / o[i].w; o[i].x *= q; o[i].y *= q; o[i].z = q; }
	if (n == 3) { put(PVR_CMD_VERTEX, o); put(PVR_CMD_VERTEX, o + 1); put(PVR_CMD_VERTEX_EOL, o + 2); }
	else if (n == 4) { put(PVR_CMD_VERTEX, o); put(PVR_CMD_VERTEX, o + 1); put(PVR_CMD_VERTEX, o + 3); put(PVR_CMD_VERTEX_EOL, o + 2); }
}

/* rows of triangles from the cache; whole: nothing is behind the eye */
INL void rows(const uint16_t *i, int n, int whole)
{
	if (whole) {
		while (n--) {
			int k = *i++;
			const TV *a = &cache[k & 0x7fff];
			__builtin_prefetch(&cache[*i & 0x7fff]);
			put(k & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, a);
		}
		return;
	}
	const TV *a = 0, *b = 0;
	int have = 0;
	while (n--) {
		int k = *i++;
		const TV *c = &cache[k & 0x7fff];
		if (have >= 2) {
			if (a->z != 0 && b->z != 0 && c->z != 0) {
				if (!((a->x < X0 && b->x < X0 && c->x < X0) || (a->x > X1 && b->x > X1 && c->x > X1) || (a->y < Y0 && b->y < Y0 && c->y < Y0) || (a->y > Y1 && b->y > Y1 && c->y > Y1))) {
					put(PVR_CMD_VERTEX, have & 1 ? b : a); put(PVR_CMD_VERTEX, have & 1 ? a : b); put(PVR_CMD_VERTEX_EOL, c);     /* every second one goes the other way round */
				}
			} else if (a->z != 0 || b->z != 0 || c->z != 0) { if (have & 1) clipped(b, a, c); else clipped(a, b, c); }
		}
		a = b; b = c;
		have = k & 0x8000 ? 0 : have + 1;
	}
}

static const pvr_cull_mode_t FRONT = PVR_CULLING_CW;
static void header(pvr_poly_hdr_t *h, pvr_list_t list, pvr_ptr_t tex, int fmt, int side, int mips, int fog, int add, int front = 0)
{
	pvr_poly_cxt_t c;
	if (!tex) pvr_poly_cxt_col(&c, list);
	else {
		pvr_poly_cxt_txr(&c, list, fmt, side, side, tex, PVR_FILTER_BILINEAR);
		c.txr.mipmap = mips ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE;
		c.txr.env = list == PVR_LIST_OP_POLY ? PVR_TXRENV_MODULATE : PVR_TXRENV_MODULATEALPHA;
	}
	c.gen.culling = front ? FRONT : PVR_CULLING_NONE;
	c.gen.fog_type = fog ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
	c.gen.specular = fog == 2 ? PVR_SPECULAR_ENABLE : PVR_SPECULAR_DISABLE;
	if (list == PVR_LIST_TR_POLY) c.depth.write = PVR_DEPTHWRITE_DISABLE;
	if (add) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
	pvr_poly_compile(h, &c);
}

/* -------------------------------------------------------------- start */
static uint16_t *page(int side) { return (uint16_t *)memalign(32, side * side * 2); }

static void haze(float r, float g, float b)
{
	pvr_set_bg_color(r, g, b);
	pvr_fog_table_color(1, r, g, b);
	pvr_fog_table_linear(far_ * .35f, far_ * 1.15f);
}

int draw_init(void)
{
	pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1280 * 1024, 0, 0, 1, 3, 0 };
	if (pvr_init(&p) < 0) return -1;
	pvr_set_zclip(0.000001f);
	cache = (TV *)memalign(32, CACHE * sizeof(TV));
	uint16_t *t = page(FONT_SIDE);
	font_mem = pvr_mem_malloc(FONT_SIDE * FONT_SIDE * 2);
	ball_mem = pvr_mem_malloc(32 * 32 * 2);
	shadow_mem = pvr_mem_malloc(32 * 32 * 2);
	if (!cache || !t || !font_mem || !ball_mem || !shadow_mem) return -1;
	for (int i = 0; i < FONT_SIDE * FONT_SIDE; i++) t[i] = (font_grey[i >> 3] >> ((i & 7) * 4) & 15) << 12 | 0xfff;
	pvr_txr_load_ex(t, font_mem, FONT_SIDE, FONT_SIDE, PVR_TXRLOAD_16BPP);
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		float d = clampf(1 - sqrtf((x - 15.5f) * (x - 15.5f) + (y - 15.5f) * (y - 15.5f)) / 15.5f, 0, 1);
		t[y * 32 + x] = (uint16_t)(d * d * (3 - 2 * d) * 15.4f) << 12 | 0xfff;
	}
	pvr_txr_load_ex(t, ball_mem, 32, 32, PVR_TXRLOAD_16BPP);
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {                 /* a car is a soft box from above */
		float a = clampf((15.5f - fabsf(x - 15.5f)) / 3.5f, 0, 1), b = clampf((15.5f - fabsf(y - 15.5f)) / 5, 0, 1);
		t[y * 32 + x] = (uint16_t)(a * b * 15.4f) << 12;
	}
	pvr_txr_load_ex(t, shadow_mem, 32, 32, PVR_TXRLOAD_16BPP);
	free(t);
	const int fmt = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
	header(&h_flat, PVR_LIST_TR_POLY, 0, 0, 0, 0, 0, 0);
	header(&h_tread, PVR_LIST_OP_POLY, 0, 0, 0, 0, 1, 0);
	header(&h_mark, PVR_LIST_TR_POLY, 0, 0, 0, 0, 1, 0);
	header(&h_font, PVR_LIST_TR_POLY, font_mem, fmt, FONT_SIDE, 0, 0, 0);
	header(&h_ball, PVR_LIST_TR_POLY, ball_mem, fmt, 32, 0, 0, 0);
	header(&h_smoke, PVR_LIST_TR_POLY, ball_mem, fmt, 32, 0, 1, 0);
	header(&h_add, PVR_LIST_TR_POLY, ball_mem, fmt, 32, 0, 0, 1);
	header(&h_shadow, PVR_LIST_TR_POLY, shadow_mem, fmt, 32, 0, 1, 0);
	for (int i = 0; i < 32; i++) { red[i] = 0xff000000u | (uint32_t)(i * 255 / 31) << 16; blue[i] = i * 255 / 31; }
	for (int i = 0; i < 64; i++) green[i] = (uint32_t)(i * 255 / 63) << 8;
	haze(.6f, .7f, .8f);
	draw_vram_low = pvr_mem_available();
	return 0;
}

/* bytes of a VQ picture without the versions larger than side */
static uint32_t vq_bytes(int side, int flags)
{
	if (flags & TEX_NOMIPS) return 2048 + side * side / 4;
	uint32_t n = 2048 + 1;
	for (int s = 2; s <= side; s *= 2) n += s * s / 4;
	return n;
}
static int vq_format(int flags) { return (flags & TEX_ALPHA ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE; }
static void note_vram(void) { int n = pvr_mem_available(); if (n < draw_vram_low) draw_vram_low = n; }

int pic_show(int slot, const char *book, int n)
{
	const TexRec *t = (const TexRec *)(book + 4) + n;
	Pic *p = &pics[slot];
	const uint32_t bytes = (vq_bytes(t->side, t->flags) + 31) & ~31;
	if (p->mem && (p->side != t->side || p->flags != t->flags)) { pvr_mem_free(p->mem); p->mem = 0; }
	if (!p->mem && !(p->mem = pvr_mem_malloc(bytes))) return -1;
	p->side = t->side;
	p->flags = t->flags;
	pvr_txr_load(book + t->at, p->mem, bytes);
	header(&p->h, PVR_LIST_TR_POLY, p->mem, vq_format(t->flags), t->side, 0, 0, 0);
	header(&p->behind, PVR_LIST_OP_POLY, p->mem, vq_format(t->flags), t->side, 0, 0, 0);
	note_vram();
	return 0;
}

/* -------------------------------------------------------------- track */
void draw_no_track(void)
{
	if (trk.mem) pvr_mem_free(trk.mem);
	if (trk.file) { tc_unmount(trk.file); free(trk.file); }
	free(trk.h);
	free(trk.alpha);
	memset(&trk, 0, sizeof trk);
}

static uint32_t rgb(const float *c, float k)
{
	uint32_t r = 0xff000000u;
	for (int i = 0; i < 3; i++) r |= (uint32_t)(clampf(c[i] * k, 0, 1) * 255) << (16 - 8 * i);
	return r;
}

int draw_track(char *file, uint32_t size)
{
	draw_no_track();
	unsigned nbook;
	const TrackMesh *m = (const TrackMesh *)tc_in(file, "mesh", 0);
	const char *book = tc_in(file, "textures", &nbook);
	if (!m || !book || memcmp(m->magic, "TCM1", 4)) { free(file); return -1; }
	const int n = *(const uint32_t *)book;
	const TexRec *t = (const TexRec *)(book + 4);
	trk.h = (pvr_poly_hdr_t *)memalign(32, 2 * n * sizeof *trk.h);
	trk.alpha = (uint8_t *)malloc(n);
	trk.ntex = n;
	/* smaller pictures until all fit; what the cars need stays free */
	int limit = 1024;
	uint32_t need, room = pvr_mem_available();
	room = room > 700 * 1024 ? room - 700 * 1024 : 0;
	do {
		limit /= 2;
		need = 0;
		for (int i = 0; i < n; i++) need += (vq_bytes(t[i].flags & TEX_NOMIPS || t[i].side < limit ? t[i].side : limit, t[i].flags) + 31) & ~31;
	} while (need > room && limit > 32);
	trk.file = file;
	if (!trk.h || !trk.alpha || !(trk.mem = pvr_mem_malloc(need))) { printf("TC no room for the pictures of the track: %u of %u\n", (unsigned)need, (unsigned)pvr_mem_available()); draw_no_track(); return -1; }
	char *to = (char *)trk.mem;
	for (int i = 0; i < n; i++) {
		const int side = t[i].flags & TEX_NOMIPS || t[i].side < limit ? t[i].side : limit;
		const uint32_t bytes = (vq_bytes(side, t[i].flags) + 31) & ~31;
		pvr_txr_load(book + t[i].at, (pvr_ptr_t)to, bytes);
		trk.alpha[i] = t[i].flags & TEX_ALPHA;
		if (t[i].flags & TEX_NOMIPS) {
			pvr_poly_cxt_t c;
			pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, vq_format(t[i].flags), side, side, (pvr_ptr_t)to, PVR_FILTER_BILINEAR);
			c.txr.env = PVR_TXRENV_REPLACE;
			c.txr.uv_clamp = PVR_UVCLAMP_UV;
			c.gen.culling = PVR_CULLING_NONE;
			pvr_poly_compile(&trk.h[2 * i], &c);
		} else for (int two = 0; two < 2; two++) header(&trk.h[2 * i + two], trk.alpha[i] ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, (pvr_ptr_t)to, vq_format(t[i].flags), side, 1, 1, 0, !two);
		to += bytes;
	}
	note_vram();
	printf("TC track: %u chunks, %u corners, %d pictures up to %d, %u KB\n", (unsigned)m->nchunk, (unsigned)m->nvert, n, limit, (unsigned)need / 1024);
	/* the pictures are the last part of the file */
	char *less = (char *)realloc(file, book - file);
	if (less != file) {                                                     /* never seen, but nothing says it stays */
		file = less;
		m = (const TrackMesh *)tc_in(file, "mesh", 0);
	}
	const char *b = (const char *)m;
	trk.file = file;
	trk.m = m;
	trk.chunks = (const Chunk *)(b + m->chunks);
	trk.batches = (const Batch *)(b + m->batches);
	trk.verts = (const TrackVert *)(b + m->verts);
	trk.rows = (const uint16_t *)(b + m->rows);
	tc_mount(file);
	/* the light on the cars, and the haze */
	float c[3], back[3] = { .62f, .68f, .76f };
	for (int i = 0; i < 64; i++) {
		for (int k = 0; k < 3; k++) c[k] = .2f + .2f + m->ambient[k] * .8f + m->diffuse[k] * .8f * i / 63;
		shade[i] = rgb(c, 1);
	}
	for (int i = 0; i < 32; i++) { float g = i / 31.0f; g *= g; g *= g; g *= g; c[0] = c[1] = c[2] = g * .7f; gloss[i] = rgb(c, 1) & 0xffffff; }
	if (m->back[0] + m->back[1] + m->back[2] > .05f) memcpy(back, m->back, sizeof back);
	trk.back = rgb(back, 1);
	haze(back[0], back[1], back[2]);
	draw_marks_clear();
	return 0;
}

/* --------------------------------------------------------------- eye */
static void norm3(float *v) { float l = 1 / sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + 1e-12f); v[0] *= l; v[1] *= l; v[2] *= l; }
INL float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void look(const float *from, const float *to, float roll)
{
	for (int k = 0; k < 3; k++) { cam[k] = from[k]; D[k] = to[k] - from[k]; }
	norm3(D);
	float up[3] = { roll * D[1], -roll * D[0], 1 };
	R[0] = D[1] * up[2] - D[2] * up[1]; R[1] = D[2] * up[0] - D[0] * up[2]; R[2] = D[0] * up[1] - D[1] * up[0];
	norm3(R);
	U[0] = R[1] * D[2] - R[2] * D[1]; U[1] = R[2] * D[0] - R[0] * D[2]; U[2] = R[0] * D[1] - R[1] * D[0];
	for (int k = 0; k < 3; k++) { view[k][0] = CX * D[k] + F * R[k]; view[k][1] = CY * D[k] - F * U[k]; view[k][2] = 0; view[k][3] = D[k]; }
	const float dc = dot(D, cam), rc = dot(R, cam), uc = dot(U, cam);
	view[3][0] = -(CX * dc + F * rc); view[3][1] = -(CY * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
	const float hx = (X1 - X0) / 2, hy = (Y1 - Y0) / 2;
	edge_x = 1 / sqrtf(1 + hx * hx / (F * F)); edge_y = 1 / sqrtf(1 + hy * hy / (F * F));
	far_ = 1200;
}

/* 0: not in the picture, 1: some of it may be behind the eye, 2: all in front */
INL int seen(const float *c, float r)
{
	const float p[3] = { c[0] - cam[0], c[1] - cam[1], c[2] - cam[2] };
	const float d = dot(p, D);
	if (d < -r || d > far_ + r) return 0;
	const float hx = (X1 - X0) / 2 / F, hy = (Y1 - Y0) / 2 / F;
	if ((fabsf(dot(p, R)) - d * hx) * edge_x > r || (fabsf(dot(p, U)) - d * hy) * edge_y > r) return 0;
	return d - r > NEARZ ? 2 : 1;
}

/* -------------------------------------------------------------- track */
static struct { uint16_t chunk, how; } shown[2048];
static int nshown;

APART void find_chunks(void)
{
	nshown = 0;
	for (uint32_t i = 0; i < trk.m->nchunk && nshown < 2048; i++) {
		const int how = seen(trk.chunks[i].c, trk.chunks[i].r);
		if (how) { shown[nshown].chunk = i; shown[nshown++].how = how; }
	}
}

APART void batch(const Batch *q, int whole)
{
	const TrackVert *v = trk.verts + q->vert;
	const float k = q->uv;
	TV *t = cache;
	head(&trk.h[2 * q->tex + q->both]);
	for (int n = q->nv; n--; v++, t++) {
		__builtin_prefetch(v + 4);
		project(v->p[0], v->p[1], v->p[2], t);
		const uint32_t c = v->c;
		t->u = v->uv[0] * k; t->v = v->uv[1] * k;
		t->c = red[c >> 11] | green[c >> 5 & 63] | blue[c & 31];
		t->s = 0;
	}
	const uint16_t *r = trk.rows + q->row;
	if (whole) rows(r, q->nr, 1); else rows(r, q->nr, 0);
}

APART void draw_chunks(int alpha)
{
	static matrix_t m __attribute__((aligned(32)));
	for (int i = 0; i < nshown; i++) {
		const Chunk *c = &trk.chunks[shown[i].chunk];
		const Batch *q = trk.batches + c->batch;
		int ready = 0;
		for (int n = c->nbatch; n--; q++) if ((trk.alpha[q->tex] != 0) == alpha) {
			if (!ready) {
				memset(m, 0, sizeof m);
				m[0][0] = m[1][1] = m[2][2] = c->scale;
				m[3][0] = c->c[0]; m[3][1] = c->c[1]; m[3][2] = c->c[2]; m[3][3] = 1;
				mat_load(&view);
				mat_apply(&m);
				ready = 1;
			}
			batch(q, shown[i].how == 2);
		}
	}
}

APART void panorama(void)
{
	if (trk.m->high <= trk.m->low) return;
	mat_load(&view);
	enum { STEPS = 5 };
	const float r = 100, k = .003f;                         /* behind all, whatever its size */
	for (int q = 0; q < 4; q++) {
		int h = 0;
		for (int i = 0; i < STEPS; i++) {
			TV t[4];
			int some = 0;
			for (int c = 0; c < 4; c++) {
				float a = (q + (float)(i + (c >> 1)) / STEPS) * (PI / 2), s, o;
				fsincosr(a, &s, &o);
				project(cam[0] + r * o, cam[1] + r * s, cam[2] + r * (c & 1 ? trk.m->high : trk.m->low), &t[c]);
				t[c].u = (float)(i + (c >> 1)) / STEPS; t[c].v = c & 1 ? 0.004f : 0.996f; t[c].c = 0xffffffff; t[c].s = 0;
				some |= t[c].z != 0;
			}
			if (!some || (t[0].z != 0 && t[2].z != 0 && ((t[0].x < X0 && t[2].x < X0) || (t[0].x > X1 && t[2].x > X1)))) continue;
			if (!h) { head(&trk.h[2 * trk.m->round[q]]); h = 1; }
			if (t[0].z != 0 && t[1].z != 0 && t[2].z != 0 && t[3].z != 0) for (int c = 0; c < 4; c++) { t[c].z *= k; put(c < 3 ? PVR_CMD_VERTEX : PVR_CMD_VERTEX_EOL, &t[c]); }
			else {
				for (int c = 0; c < 2; c++) {                   /* at the edge of the picture: cut, then moved away */
					TV p[3] = { t[c], t[c + 1], t[c + 2] }, o[4];
					int n = 0;
					for (int j = 0; j < 3; j++) if (p[j].z != 0) { p[j].x *= p[j].w; p[j].y *= p[j].w; }
					for (int j = 0; j < 3; j++) {
						const TV *a = &p[j], *b = &p[j < 2 ? j + 1 : 0];
						if (a->w >= NEARZ) o[n++] = *a;
						if ((a->w >= NEARZ) != (b->w >= NEARZ)) {
							float e = (NEARZ - a->w) / (b->w - a->w);
							TV x = { NEARZ, a->x + (b->x - a->x) * e, a->y + (b->y - a->y) * e, 0, a->u + (b->u - a->u) * e, a->v + (b->v - a->v) * e, 0xffffffff, 0 };
							o[n++] = x;
						}
					}
					for (int j = 0; j < n; j++) { float e = 1 / o[j].w; o[j].x *= e; o[j].y *= e; o[j].z = e * k; }
					static const uint8_t order[2][4] = { { 0, 1, 2, 0 }, { 0, 1, 3, 2 } };
					for (int j = 0; j < n; j++) put(j < n - 1 ? PVR_CMD_VERTEX : PVR_CMD_VERTEX_EOL, &o[order[n > 3][j]]);
				}
			}
		}
	}
}

/* --------------------------------------------------------------- cars */
Model *draw_model(int slot) { return &models[slot]; }

static void drop_car(int s)
{
	Model *m = &models[s];
	for (auto &t : m->tex) if (t) pvr_mem_free(t);
	if (m->file) { tc_unmount(m->file); free(m->file); }
	memset(m, 0, sizeof *m);
	nlamp[s] = 0;
}
void draw_no_cars(void) { for (int i = 0; i < MOST_CARS; i++) drop_car(i); }

int draw_car(int slot, char *file, uint32_t size, int bot, int side)
{
	Model *m = &models[slot];
	drop_car(slot);
	const CarMesh *h = (const CarMesh *)tc_in(file, "mesh", 0);
	const char *book = tc_in(file, "textures", 0);
	if (!h || !book || memcmp(h->magic, "TCC1", 4)) { free(file); return -1; }
	const TexRec *t = (const TexRec *)(book + 4);
	const int n = 2 + h->nother, skin = bot >= 0 && bot < CAR_BOTS ? h->bot[bot] : 0;
	m->file = file;
	for (int i = 0; i < n && i < 8; i++) {
		const TexRec *r = i ? &t[h->nskin + i - 1] : &t[skin];
		int s = r->side;
		while (s > (i ? side / 4 : side)) s /= 2;
		uint32_t bytes = (vq_bytes(s, r->flags) + 31) & ~31;
		while (!(m->tex[i] = pvr_mem_malloc(bytes)) && s > 32) { s /= 2; bytes = (vq_bytes(s, r->flags) + 31) & ~31; }
		if (!m->tex[i]) { drop_car(slot); return -1; }
		pvr_txr_load(book + r->at, m->tex[i], bytes);
		for (int two = 0; two < 2; two++) header(&h_car[slot][i][two], PVR_LIST_OP_POLY, m->tex[i], vq_format(r->flags), s, 1, 2, 0, !two);
	}
	note_vram();
	const char *rest = tc_in(file, "engine", 0);                            /* the sound is in its own memory by now */
	char *less = (char *)realloc(file, (rest ? rest : book) - file);
	m->file = less;
	m->mesh = (const CarMesh *)tc_in(less, "mesh", 0);
	tc_mount(less);
	return 0;
}

static void find_lamps(const tCarElt *car)
{
	const int s = car->index;
	nlamp[s] = -1;
	int n = 0;
	for (int i = 1; i <= 20 && n < 8; i++) {
		char path[64];
		snprintf(path, sizeof path, "Graphic Objects/Light/%d", i);
		const char *kind = GfParmGetStr(car->_carHandle, path, "type", "");
		if (!*kind) break;
		if (strncmp(kind, "brake", 5) && strcmp(kind, "rear")) continue;
		Lamp *l = &lamps[s][n++];
		l->brake = kind[0] == 'b';
		static const char *const xyz[] = { "xpos", "ypos", "zpos" };
		for (int k = 0; k < 3; k++) l->p[k] = GfParmGetNum(car->_carHandle, path, xyz[k], NULL, 0);
		l->size = GfParmGetNum(car->_carHandle, path, "size", NULL, .1f);
	}
	if (n) nlamp[s] = n;
}

APART void car_part(const CarBatch *q, const char *base, const float *l, const float *e, int whole)
{
	const CarVert *v = (const CarVert *)(base + q->vert);
	if (q->nv > CACHE) return;
	float h[3] = { l[0] + e[0], l[1] + e[1], l[2] + e[2] };
	norm3(h);
	const float lx = l[0] * (32 / 127.0f), ly = l[1] * (32 / 127.0f), lz = l[2] * (32 / 127.0f), hx = h[0] * (31.9f / 127), hy = h[1] * (31.9f / 127), hz = h[2] * (31.9f / 127);
	TV *t = cache;
	for (int n = q->nv; n--; v++, t++) {
		__builtin_prefetch(v + 3);
		project(v->p[0], v->p[1], v->p[2], t);
		const float a = v->n[0], b = v->n[1], c = v->n[2];
		int light = (int)(a * lx + b * ly + c * lz + 31.5f), shiny = (int)(a * hx + b * hy + c * hz);     /* half round the back: it is never dark there */
		t->u = v->uv[0] * (1 / 4096.0f); t->v = v->uv[1] * (1 / 4096.0f);
		t->c = shade[light < 0 ? 0 : light > 63 ? 63 : light]; t->s = gloss[shiny < 0 ? 0 : shiny];
	}
	const uint16_t *r = (const uint16_t *)(base + q->row);
	if (whole) rows(r, q->nr, 1); else rows(r, q->nr, 0);
}

static void place(const float *X, const float *Y, const float *Z, const float *p, float s)
{
	static matrix_t m __attribute__((aligned(32)));
	for (int k = 0; k < 3; k++) { m[0][k] = X[k] * s; m[1][k] = Y[k] * s; m[2][k] = Z[k] * s; m[3][k] = p[k]; m[k][3] = 0; }
	m[3][3] = 1;
	mat_load(&view);
	mat_apply(&m);
}

struct Wheel { float p[3], turn, lean, spin, speed, r, w; };

APART void wheel(int slot, const Wheel *o, const float *X, const float *Y, const float *Z, const float *p, float d, int whole)
{
	const int n = d < 14 ? 14 : d < 45 ? 8 : 6, left = o->p[1] > 0;
	float A[3], B[3], c[3], s, k;
	fsincosr(o->turn, &s, &k);
	for (int i = 0; i < 3; i++) {
		c[i] = p[i] + X[i] * o->p[0] + Y[i] * o->p[1] + Z[i] * o->p[2];
		A[i] = X[i] * k + Y[i] * s;
		B[i] = Y[i] * k - X[i] * s;
	}
	place(A, B, Z, c, 1);
	const float out = left ? o->w / 2 : -o->w / 2;
	TV *t = cache;
	for (int i = 0; i < n; i++, t += 2) {
		fsincosr(o->spin + i * (2 * PI / n), &s, &k);
		project(o->r * k, out, -o->r * s, t);
		project(o->r * k, -out, -o->r * s, t + 1);
		t[0].c = t[1].c = i & 1 ? 0xff262626 : 0xff101010;
		t[0].s = t[1].s = 0;
		t[0].u = k; t[0].v = s;
		t[1].u = t[1].v = 0;
	}
	uint16_t r[40];
	head(&h_tread);
	for (int i = 0; i <= n; i++) { r[2 * i] = 2 * (i % n); r[2 * i + 1] = 2 * (i % n) + 1; }
	r[2 * n + 1] |= 0x8000;
	rows(r, 2 * n + 2, whole);
	/* the rim: at speed the picture with the blurred one */
	const float v = fabsf(o->speed);
	const int q = v < 20 ? 0 : v < 40 ? 1 : v < 70 ? 2 : 3;
	const float u0 = q & 1 ? .75f : .25f, v0 = q & 2 ? .75f : .25f;
	for (int i = 0; i < n; i++) { TV *a = &cache[2 * i]; a->u = u0 + .245f * a->u; a->v = v0 + .245f * a->v; a->c = 0xffd8d8d8; }
	int j = 0;
	for (int a = 0, b = n - 1; a <= b; a++, b--) { r[j++] = 2 * a; if (b != a) r[j++] = 2 * b; }
	r[j - 1] |= 0x8000;
	head(&h_car[slot][1 + models[slot].mesh->nother][1]);
	rows(r, j, whole);
}

static float cam_far(const float *p) { float a = p[0] - cam[0], b = p[1] - cam[1], c = p[2] - cam[2]; return sqrtf(a * a + b * b + c * c); }

/* X, Y, Z: the axes of the car; p: its place; near_: how much finer it is drawn */
APART void body(int slot, const float *X, const float *Y, const float *Z, const float *p, const Wheel *w, int inside)
{
	const Model *m = &models[slot];
	if (!m->mesh) return;
	const float c[3] = { p[0] + Z[0] * .6f, p[1] + Z[1] * .6f, p[2] + Z[2] * .6f };
	const int how = seen(c, 2.8f);
	if (!how) return;
	const float d = cam_far(c), z = d * 520 / F;
	const int lod = z < 11 ? 0 : z < 34 ? 1 : 2;
	float to[3] = { cam[0] - p[0], cam[1] - p[1], cam[2] - p[2] };
	norm3(to);
	static const float noon[3] = { .3f, .4f, .86f };
	const float *sun = trk.m ? trk.m->sun : noon;
	const float l[3] = { dot(X, sun), dot(Y, sun), dot(Z, sun) }, e[3] = { dot(X, to), dot(Y, to), dot(Z, to) };
	if (!inside) {
		place(X, Y, Z, p, 1 / 4096.0f);
		const CarBatch *q = (const CarBatch *)(m->mesh + 1) + m->mesh->lod[lod].first;
		for (int n = m->mesh->lod[lod].n; n--; q++) { head(&h_car[slot][q->tex][q->both]); car_part(q, (const char *)m->mesh, l, e, how == 2); }
	}
	if (z < 160) for (int i = 0; i < 4; i++) {
		if (d > 8 && e[1] * (w[i].p[1] > 0 ? 1 : -1) < -.25f) continue;         /* behind the body */
		wheel(slot, &w[i], X, Y, Z, p, z, how == 2);
	}
}

static void race_car_body(const tCarElt *car, int inside)
{
	const sgMat4 &m = car->pub.posMat;
	Wheel w[4];
	for (int i = 0; i < 4; i++) {
		const auto &o = car->priv.wheel[i];
		w[i] = { { o.relPos.x, o.relPos.y, o.relPos.z }, o.relPos.az, o.relPos.ax, o.relPos.ay, o.spinVel, car->_rimRadius(i) + car->_tireHeight(i), car->_tireWidth(i) };
	}
	body(car->index, m[0], m[1], m[2], m[3], w, inside);
}

/* a flat thing in the world; four corners as a row */
APART void flat(const float p[4][3], uint32_t c, uint32_t c2, float nearer, int tex)
{
	TV *t = cache;
	for (int i = 0; i < 4; i++, t++) {
		project(p[i][0], p[i][1], p[i][2], t);
		t->z *= nearer; t->c = i < 2 ? c : c2; t->s = 0; t->u = tex ? i >> 1 : 0; t->v = tex ? i & 1 : 0;
	}
	static const uint16_t r[4] = { 0, 1, 2, 3 | 0x8000 };
	rows(r, 4, 0);
}

static void sprite(const float *p, float r, uint32_t c, float nearer)
{
	TV t;
	project(p[0], p[1], p[2], &t);
	if (t.z == 0 || t.w < .8f) return;
	const float s = r * F * t.z, z = t.z * nearer;
	if (t.x + s < X0 || t.x - s > X1 || t.y + s < Y0 || t.y - s > Y1) return;
	vert(PVR_CMD_VERTEX, t.x - s, t.y + s, z, 0, 1, c, 0); vert(PVR_CMD_VERTEX, t.x - s, t.y - s, z, 0, 0, c, 0);
	vert(PVR_CMD_VERTEX, t.x + s, t.y + s, z, 1, 1, c, 0); vert(PVR_CMD_VERTEX_EOL, t.x + s, t.y - s, z, 1, 0, c, 0);
}

/* ------------------------------------------------ rubber and smoke */
enum { NMARK = 700, NPUFF = 90 };
static struct Mark { float p[4][3]; uint8_t a, b, dirt; } marks[NMARK];
static int mark_at;
static struct Last { float p[2][3]; uint8_t on, a; } last_of[MOST_CARS][4];
static struct Puff { float p[3], v[3], r, t, life; uint32_t c; } puffs[NPUFF];
static int puff_at;

void draw_marks_clear(void) { memset(marks, 0, sizeof marks); memset(last_of, 0, sizeof last_of); memset(puffs, 0, sizeof puffs); }

static void puff(const float *p, const tCarElt *car, uint32_t c, float life, float r)
{
	Puff *q = &puffs[puff_at = (puff_at + 1) % NPUFF];
	for (int k = 0; k < 3; k++) q->p[k] = p[k];
	q->v[0] = car->_speed_X * .25f; q->v[1] = car->_speed_Y * .25f; q->v[2] = .7f;
	q->r = r; q->t = q->life = life; q->c = c;
}

APART void rubber(float dt)
{
	static float wait;
	const int now = (wait += dt) > .05f;
	if (now) wait = 0;
	for (auto &q : puffs) if (q.t > 0) { q.t -= dt; q.r += dt * 1.6f; for (int k = 0; k < 3; k++) q.p[k] += q.v[k] * dt; q.v[0] *= 1 - dt; q.v[1] *= 1 - dt; }
	if (!now) return;
	static int turn;
	turn++;
	for (int i = 0; i < tc.s->_ncars; i++) {
		tCarElt *car = &tc.carList[i];
		if (car->_state & RM_CAR_STATE_NO_SIMU) continue;
		const sgMat4 &m = car->pub.posMat;
		const float d = cam_far(m[3]);
		if (d > 180) { for (auto &l : last_of[i]) l.on = 0; continue; }
		for (int k = 0; k < 4; k++) {
			Last *l = &last_of[i][k];
			const auto &w = car->priv.wheel[k];
			const char *g = w.seg && w.seg->surface ? w.seg->surface->material : "";
			const int hard = strstr(g, "road") || strstr(g, "asphalt") || strstr(g, "concrete") || strstr(g, "curb") || strstr(g, "tar") || strstr(g, "pits");
			float s = car->_skid[k];
			const int dirt = !hard;
			if (dirt) s = car->_reaction[k] > 0 && car->pub.speed > 6 ? .25f + s : 0;
			if (car->_reaction[k] <= 0) s = 0;
			const float half = car->_tireWidth(k) * .45f, r = w.relPos.z - car->_rimRadius(k) - car->_tireHeight(k);
			float p[2][3];
			for (int j = 0; j < 2; j++) for (int a = 0; a < 3; a++) p[j][a] = m[3][a] + m[0][a] * w.relPos.x + m[1][a] * (w.relPos.y + (j ? half : -half)) + m[2][a] * (r + .02f);
			const uint8_t strong = s > .12f ? (uint8_t)(clampf(s * 1.3f, 0, 1) * (dirt ? 90 : 170)) : 0;
			if (strong && l->on) {
				Mark *q = &marks[mark_at = (mark_at + 1) % NMARK];
				memcpy(q->p[0], l->p, sizeof l->p);
				memcpy(q->p[2], p, sizeof p);
				q->a = l->a; q->b = strong; q->dirt = dirt;
			}
			l->on = strong != 0; l->a = strong;
			memcpy(l->p, p, sizeof p);
			if (((turn + k) & 1) == 0 && d < 90) {
				if (!dirt && s > .45f && car->pub.speed > 4) puff(p[0], car, 0xdddddd, .9f, .35f);
				else if (dirt && k > 1 && car->pub.speed > 10) puff(p[0], car, strstr(g, "grass") ? 0x7d8560 : 0xb39a72, .8f, .4f);
			}
		}
		if (car->_dammage > 6000 && !(turn & 3) && d < 120) { float p[3] = { m[3][0] + m[0][0] * 1.4f, m[3][1] + m[0][1] * 1.4f, m[3][2] + .8f }; puff(p, car, 0x303030, 1.4f, .4f); }
	}
}

APART void through(void)
{
	mat_load(&view);
	head(&h_shadow);
	for (int i = 0; i < tc.s->_ncars; i++) {
		const tCarElt *car = &tc.carList[i];
		const sgMat4 &m = car->pub.posMat;
		if (cam_far(m[3]) > 220 || !seen(m[3], 4)) continue;
		/* it lies on the ground, however the car flies */
		float p[4][3];
		const float x = car->_dimension_x * .54f, y = car->_dimension_y * .58f;
		for (int k = 0; k < 4; k++) {
			const float a = k & 2 ? x : -x, b = k & 1 ? y : -y;
			p[k][0] = m[3][0] + m[0][0] * a + m[1][0] * b; p[k][1] = m[3][1] + m[0][1] * a + m[1][1] * b;
			p[k][2] = RtTrackHeightG(car->_trkPos.seg, p[k][0], p[k][1]) + .04f;
			const float up = m[3][2] + m[0][2] * a + m[1][2] * b;
			if (fabsf(p[k][2] - up) > 1.5f) p[k][2] = up;
		}
		flat(p, 0xa0000000, 0xa0000000, 1.0015f, 1);
	}
	head(&h_mark);
	for (const auto &q : marks) if (q.a | q.b) {
		const float d = cam_far(q.p[0]);
		if (d > 110 || !seen(q.p[0], 3)) continue;
		const float k = clampf(2 - d / 55, 0, 1);
		const uint32_t c = q.dirt ? 0x2a2014 : 0x0a0a0a;
		flat(q.p, (uint32_t)(q.a * k) << 24 | c, (uint32_t)(q.b * k) << 24 | c, 1.001f, 0);
	}
	head(&h_smoke);
	for (const auto &q : puffs) if (q.t > 0) sprite(q.p, q.r, (uint32_t)(clampf(q.t / q.life, 0, 1) * 95) << 24 | q.c, 1.002f);
	head(&h_add);
	for (int i = 0; i < tc.s->_ncars; i++) {
		const tCarElt *car = &tc.carList[i];
		const sgMat4 &m = car->pub.posMat;
		const float d = cam_far(m[3]);
		if (d > 250) continue;
		if (!nlamp[i]) find_lamps(car);
		const float to[3] = { cam[0] - m[3][0], cam[1] - m[3][1], cam[2] - m[3][2] };
		if (dot(to, m[0]) > 0) continue;
		for (int k = 0; k < nlamp[i]; k++) {
			const Lamp *l = &lamps[i][k];
			if (l->brake && car->_brakeCmd <= .02f) continue;
			float p[3];
			for (int a = 0; a < 3; a++) p[a] = m[3][a] + m[0][a] * (l->p[0] - .05f) + m[1][a] * l->p[1] + m[2][a] * l->p[2];
			sprite(p, l->size * (l->brake ? 1.9f : 1.2f), l->brake ? 0xf0ff3018 : 0x70ff2010, 1.01f);
		}
	}
}

/* ------------------------------------------------------------- picture */
void draw_begin(void) { draw_corners = 0; pvr_scene_begin(); }

static void part_of(int n, int players)
{
	split = players > 1;
	X0 = 0; X1 = 640; CX = 320;
	if (!split) { Y0 = 0; Y1 = 480; F = 400; }
	else { Y0 = n ? 256 : 0; Y1 = n ? 480 : 224; F = 300; }
	CY = (Y0 + Y1) / 2;
}

static struct { float yaw, x, y, z; const tCarElt *who; } eyes[2];

static int eye_of(int n, const tCarElt *car, int how, float dt)            /* 1: the car itself is not to be seen */
{
	const sgMat4 &m = car->pub.posMat;
	const float *p = m[3];
	float from[3], to[3];
	if (how == VIEW_HOOD || how == VIEW_ROAD) {
		const float x = how == VIEW_HOOD ? car->_bonnetPos_x : car->_dimension_x * .5f, y = how == VIEW_HOOD ? car->_bonnetPos_y : 0, z = how == VIEW_HOOD ? car->_bonnetPos_z : .6f;
		for (int k = 0; k < 3; k++) { from[k] = p[k] + m[0][k] * x + m[1][k] * y + m[2][k] * z; to[k] = from[k] + m[0][k] * 10 - (k == 2 ? .3f : 0); }
		look(from, to, -m[1][2]);
		return how == VIEW_ROAD;
	}
	if (how == VIEW_TV && car->_trkPos.seg->cam) {
		const t3Dd &c = car->_trkPos.seg->cam->pos;
		from[0] = c.x; from[1] = c.y; from[2] = c.z;
		for (int k = 0; k < 3; k++) to[k] = p[k] + (k == 2 ? .7f : 0);
		F *= clampf(cam_far(p) * 0 + sqrtf((c.x - p[0]) * (c.x - p[0]) + (c.y - p[1]) * (c.y - p[1])) / 26, 1, 5);
		look(from, to, 0);
		return 0;
	}
	/* behind the car: it follows its direction with some delay, so a slide can be seen */
	float want = car->_yaw;
	if (car->_speed_x > 8) {
		float a = atan2f(car->_speed_Y, car->_speed_X) - want;
		NORM_PI_PI(a);
		want += clampf(a, -.5f, .5f) * .45f;
	}
	if (eyes[n].who != car) { eyes[n].who = car; eyes[n].yaw = want; }
	float a = want - eyes[n].yaw;
	NORM_PI_PI(a);
	eyes[n].yaw += a * clampf(dt * 7, 0, 1);
	NORM_PI_PI(eyes[n].yaw);
	const float away = how == VIEW_FAR ? 11 : 7.2f, high = how == VIEW_FAR ? 3.6f : 2.1f;
	float s, c;
	fsincosr(eyes[n].yaw, &s, &c);
	from[0] = p[0] - c * away; from[1] = p[1] - s * away; from[2] = p[2] + high - m[0][2] * away * .8f;
	const float ground = RtTrackHeightG(car->_trkPos.seg, from[0], from[1]) + .7f;
	if (from[2] < ground && ground < p[2] + 6) from[2] = ground;
	to[0] = p[0] + c * 6; to[1] = p[1] + s * 6; to[2] = p[2] + 1 + m[0][2] * 6;
	look(from, to, 0);
	return 0;
}

struct Eye { matrix_t view; float cam[3], R[3], U[3], D[3], F, ex, ey; int hidden; };
static Eye kept[2];
const float *draw_eye(int n) { return kept[n].cam; }
static void keep(int n, int hidden)
{
	Eye *e = &kept[n];
	memcpy(e->view, view, sizeof view); memcpy(e->cam, cam, 12); memcpy(e->R, R, 12); memcpy(e->U, U, 12); memcpy(e->D, D, 12);
	e->F = F; e->ex = edge_x; e->ey = edge_y; e->hidden = hidden;
}
static void back_to(int n, int players)
{
	const Eye *e = &kept[n];
	part_of(n, players);
	memcpy(view, e->view, sizeof view); memcpy(cam, e->cam, 12); memcpy(R, e->R, 12); memcpy(U, e->U, 12); memcpy(D, e->D, 12);
	F = e->F; edge_x = e->ex; edge_y = e->ey;
}

void draw_race(const tCarElt *const *who, const int *how, int players, float dt)
{
	for (int n = 0; n < players; n++) {
		part_of(n, players);
		keep(n, eye_of(n, who[n], how[n], dt));
	}
	pvr_list_begin(PVR_LIST_OP_POLY);
	for (int n = 0; n < players; n++) {
		back_to(n, players);
		cut();
		panorama();
		find_chunks();
		draw_chunks(0);
		for (int i = 0; i < tc.s->_ncars; i++) race_car_body(&tc.carList[i], kept[n].hidden && &tc.carList[i] == who[n]);
	}
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_PT_POLY);
	for (int n = 0; n < players; n++) {
		back_to(n, players);
		if (players > 1) find_chunks();
		cut();
		draw_chunks(1);
	}
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY);
	for (int n = 0; n < players; n++) {
		back_to(n, players);
		cut();
		if (!n) rubber(dt);
		through();
	}
	split = 0;
}

void draw_show_car(int slot, float turn, float dt)
{
	part_of(0, 1);
	F = 620;
	const float from[3] = { .4f, -8.2f, 2.5f }, to[3] = { .4f, 0, 1.25f };
	look(from, to, 0);
	pvr_list_begin(PVR_LIST_OP_POLY);
	const Model *m = &models[slot];
	if (m->mesh && pics[0].mem) {
		pvr_prim(&pics[0].behind, sizeof pics[0].behind);
		vert(PVR_CMD_VERTEX, 0, 480, .001f, 0, 1, 0xff909090, 0); vert(PVR_CMD_VERTEX, 0, 0, .001f, 0, 0, 0xff909090, 0);
		vert(PVR_CMD_VERTEX, 640, 480, .001f, 1, 1, 0xff909090, 0); vert(PVR_CMD_VERTEX_EOL, 640, 0, .001f, 1, 0, 0xff909090, 0);
	}
	if (m->mesh) {
		if (!trk.m) {
			for (int i = 0; i < 64; i++) { float c[3] = { .3f + i / 80.0f, .3f + i / 80.0f, .32f + i / 80.0f }; shade[i] = rgb(c, 1); }
			for (int i = 0; i < 32; i++) { float g = i / 31.0f; g *= g; g *= g; g *= g; float c[3] = { g, g, g }; gloss[i] = rgb(c, .7f) & 0xffffff; }
		}
		float s, c;
		fsincosr(turn, &s, &c);
		const float X[3] = { c, s, 0 }, Y[3] = { -s, c, 0 }, Z[3] = { 0, 0, 1 }, p[3] = { 0, 0, 0 };
		static Wheel w[4];
		static const Model *of;
		static const char *file;
		if (of != m || file != m->file) {                               /* the wheels as the car's file has them */
			of = m;
			file = m->file;
			char name[80];
			snprintf(name, sizeof name, "cars/%s/%s.xml", m->name, m->name);
			void *h = GfParmReadFile(name, GFPARM_RMODE_STD);
			static const char *const wheel_of[] = { SECT_FRNTRGTWHEEL, SECT_FRNTLFTWHEEL, SECT_REARRGTWHEEL, SECT_REARLFTWHEEL };
			for (int i = 0; h && i < 4; i++) {
				const float rim = GfParmGetNum(h, wheel_of[i], PRM_RIMDIAM, NULL, .33f) / 2, width = GfParmGetNum(h, wheel_of[i], PRM_TIREWIDTH, NULL, .145f), ratio = GfParmGetNum(h, wheel_of[i], PRM_TIRERATIO, NULL, .75f);
				const float r = rim + width * ratio;
				w[i] = { { GfParmGetNum(h, i < 2 ? SECT_FRNTAXLE : SECT_REARAXLE, PRM_XPOS, NULL, 0), GfParmGetNum(h, wheel_of[i], PRM_YPOS, NULL, 0), r }, 0, 0, 0, 0, r, width };
			}
			if (h) GfParmReleaseHandle(h);
		}
		for (auto &o : w) o.turn = o.p[0] > 0 ? .35f : 0;
		body(slot, X, Y, Z, p, w, 0);
	}
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY);
	if (m->mesh) {
		float s, c, p[4][3];
		fsincosr(turn, &s, &c);
		for (int k = 0; k < 4; k++) { const float a = k & 2 ? 2.7f : -2.7f, b = k & 1 ? 1.25f : -1.25f; p[k][0] = c * a - s * b; p[k][1] = s * a + c * b; p[k][2] = 0; }
		mat_load(&view);
		head(&h_shadow);
		flat(p, 0xd0000000, 0xd0000000, 1, 1);
	}
}

/* ---------------------------------------------------------------- flat */
static float zed;
static const pvr_poly_hdr_t *now;
static int in_list;
static void use(const pvr_poly_hdr_t *h) { if (now != h) { pvr_prim(h, sizeof *h); now = h; } zed += .01f; }

void draw_over(void)
{
	now = 0;
	zed = 10;                                                       /* nearer than all of the world */
	in_list = 1;
}
void draw_end(void) { pvr_list_finish(); pvr_scene_finish(); }

static void four(float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t c, uint32_t d)
{
	vert(PVR_CMD_VERTEX, x, y + h, zed, u0, v1, c, 0); vert(PVR_CMD_VERTEX, x, y, zed, u0, v0, c, 0);
	vert(PVR_CMD_VERTEX, x + w, y + h, zed, u1, v1, d, 0); vert(PVR_CMD_VERTEX_EOL, x + w, y, zed, u1, v0, d, 0);
}
void box(float x, float y, float w, float h, uint32_t c) { use(&h_flat); four(x, y, w, h, 0, 0, 0, 0, c, c); }
void slope(float x, float y, float w, float h, uint32_t a, uint32_t b) { use(&h_flat); four(x, y, w, h, 0, 0, 0, 0, a, b); }
void ball(float x, float y, float r, uint32_t c) { use(&h_ball); four(x - r, y - r, 2 * r, 2 * r, 0, 0, 1, 1, c, c); }
void pic(int slot, float x, float y, float w, float h, uint32_t c) { if (pics[slot].mem) { now = 0; use(&pics[slot].h); now = 0; four(x, y, w, h, 0, 0, 1, 1, c, c); } }
void line(float x0, float y0, float x1, float y1, float w, uint32_t c)
{
	float dx = x1 - x0, dy = y1 - y0, l = w / 2 / sqrtf(dx * dx + dy * dy + 1e-6f), nx = -dy * l, ny = dx * l;
	use(&h_flat);
	vert(PVR_CMD_VERTEX, x0 + nx, y0 + ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x0 - nx, y0 - ny, zed, 0, 0, c, 0);
	vert(PVR_CMD_VERTEX, x1 + nx, y1 + ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX_EOL, x1 - nx, y1 - ny, zed, 0, 0, c, 0);
}

static int glyph(const char **s)                                        /* -1: a space */
{
	int c = (uint8_t)*(*s)++;
	if (c == 0xc3 && **s) {
		static const char german[] = "\x84\x96\x9c\xa4\xb6\xbc\x9f";
		const char *g = strchr(german, *(*s)++);
		return g ? 94 + (int)(g - german) : -1;
	}
	return c > 32 && c < 127 ? c - 33 : -1;
}
float text_width(float size, const char *s)
{
	float w = 0;
	while (*s) { int g = glyph(&s); w += g < 0 ? 7 : font_at[g].go; }
	return w * size;
}
static float letters(float x, float y, float size, uint32_t c, const char *s)
{
	const float lean = FONT_HIGH * .2f * size, k = 1.0f / FONT_SIDE;        /* leaning like the ones on a racing car */
	use(&h_font);
	while (*s) {
		const int g = glyph(&s);
		if (g < 0) { x += 7 * size; continue; }
		const auto &f = font_at[g];
		const float w = f.w * size, h = FONT_HIGH * size, u = f.x * k, v = f.y * k, u1 = (f.x + f.w) * k, v1 = (f.y + FONT_HIGH) * k, sx = x - lean / 2;
		zed += .0005f;
		vert(PVR_CMD_VERTEX, sx, y + h, zed, u, v1, c, 0); vert(PVR_CMD_VERTEX, sx + lean, y, zed, u, v, c, 0);
		vert(PVR_CMD_VERTEX, sx + w, y + h, zed, u1, v1, c, 0); vert(PVR_CMD_VERTEX_EOL, sx + w + lean, y, zed, u1, v, c, 0);
		x += f.go * size;
	}
	return x;
}
float text(float x, float y, float size, uint32_t c, const char *s)
{
	if ((c >> 8 & 255) > 90 || (c >> 16 & 255) > 90) letters(x + 1.6f, y + 1.6f, size, 0xb0000000, s);     /* the sky can be as white as the letters */
	return letters(x, y, size, c, s);
}
float text_right(float x, float y, float size, uint32_t c, const char *s) { return text(x - text_width(size, s), y, size, c, s); }
float text_middle(float x, float y, float size, uint32_t c, const char *s) { return text(x - text_width(size, s) / 2, y, size, c, s); }

void draw_map(const tCarElt *me, float x, float y, float side)
{
	const tTrack *t = tc.track;
	const float k = side / MAX(t->max.x - t->min.x, t->max.y - t->min.y), mx = (t->max.x + t->min.x) / 2, my = (t->max.y + t->min.y) / 2, cx = x + side / 2, cy = y + side / 2;
	const tTrackSeg *s = t->seg;
	const int skip = t->nseg / 110 + 1;
	float px = 0, py = 0;
	for (int i = 0; i <= t->nseg; i++, s = s->next) {
		if (i % skip && i < t->nseg) continue;
		const float qx = cx + ((s->vertex[TR_SL].x + s->vertex[TR_SR].x) / 2 - mx) * k, qy = cy - ((s->vertex[TR_SL].y + s->vertex[TR_SR].y) / 2 - my) * k;
		if (i) line(px, py, qx, qy, 3, 0xb0ffffff);
		px = qx; py = qy;
	}
	for (int i = tc.s->_ncars; i--; ) {
		const tCarElt *c = tc.s->cars[i];
		if (c->_state & RM_CAR_STATE_NO_SIMU || c == me) continue;
		ball(cx + (c->_pos_X - mx) * k, cy - (c->_pos_Y - my) * k, 6, c->_pos < me->_pos ? 0xffff5030 : 0xff40c0ff);
	}
	ball(cx + (me->_pos_X - mx) * k, cy - (me->_pos_Y - my) * k, 8, 0xffffe020);
}
