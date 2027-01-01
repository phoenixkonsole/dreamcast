/* Quake draws every point of its picture itself: for the PSP with 222 MHz that was enough, for this machine it is not. So the part of the
 * program that draws the world is not run. This one takes its place: it reads the same lists of the program and gives polygons to the PowerVR.
 * The status bar, letters and menus are still painted by the program; where its picture has colour 255 one sees what is drawn here.
 *
 * Structures and what the functions do: from the source of Quake, (c) 1996-1997 Id Software, Inc., GPL v2 or later.
 * This: (c) 2026 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "psp.h"
#include "native.h"
#include "draw.h"
#ifdef DREAMCAST
#include <dc/matrix.h>
#include <dc/fmath.h>
#endif

/* ---- the program. One line for each that is known: where its functions and its variables are */
static const struct Known {
	u32 edge, edge_sum, entities, entities_sum, gun, gun_sum, particle, particle_sum, warp, warp_sum, extradata, normals;
	u32 framecount, visframecount, viewleaf, origin, vpn, vright, vup, refdef, xshrink, yshrink, xcenter, ycenter, scr_rect, vid_buffer, rowbytes, dowarp, fov_big;
	u32 cl, entities_list, numvis, vis, dlights, styles, drawentities, drawgun;
} known[] = { {       /* Quake v2.0 of 2006 */
	0x08966864, 0xaa367fe1, 0x089653a4, 0xd49b44b9, 0x089656c8, 0x8803206f, 0x08954bfc, 0x33649f1e, 0x08957aa4, 0xd7874c72, 0x08925804, 0x089a34f8,
	0x089a3eec, 0x08a24c68, 0x08a244bc, 0x08a24ba0, 0x08a24c50, 0x08a24ab8, 0x08a24b00, 0x08a24b0c, 0x08a248d0, 0x08a24a18, 0x08a24a34, 0x08a24a28, 0x08a163d0, 0x08a163e8, 0x08a163f8, 0x08a24bd0, 0x08a24c64,
	0x089c9ce0, 0x089ca840, 0x089c18d8, 0x089e5780, 0x089e5b80, 0x08a244d0, 0x089a3e38, 0x089a3e20 } };
static const struct Known *Q;

/* ---- its structures. Pointers are numbers, so that a PC with 64 bits can read them too */
typedef struct { float normal[3], dist; u8 type, bits, pad[2]; } Plane;
typedef struct { char name[16]; u32 w, h; s32 total, min, max; u32 next, other, at[4]; } Miptex;
typedef struct { float s[4], t[4], mip; u32 tex; s32 flags; } Texinfo;
typedef struct { s32 seen, lightframe, lightbits; u32 plane; s32 flags, first, n; u32 spots[4]; s16 mins[2], ext[2]; u32 info; u8 styles[4]; u32 samples; } Surf;
typedef struct { s32 contents, seen; s16 box[6]; u32 parent, plane, kid[2]; u16 first, n; } Node;
typedef struct { s32 contents, seen; s16 box[6]; u32 parent, vis, efrags, marks; s32 nmarks; } Leaf;
typedef struct { char name[64]; s32 need, type, frames, sync, flags; float mins[3], maxs[3], radius; s32 first, n, nsub; u32 sub; s32 nplanes; u32 planes; s32 nleafs; u32 leafs; s32 nverts; u32 verts; s32 nedges; u32 edges; s32 nnodes; u32 nodes; s32 ninfo; u32 info; s32 nsurfs; u32 surfs; s32 nsurfedges; u32 surfedges; s32 nclip; u32 clip; s32 nmarks; u32 marks; u8 hulls[160]; s32 ntex; u32 tex, visdata, light, text, cache; } Model;
typedef struct { u8 a[88]; float origin[3]; u8 b[24]; float angles[3]; u32 model, efrag; s32 frame; float sync; u32 colours; s32 effects, skin, seen; } Entity;
typedef struct { float origin[3], radius, die, decay, minlight; s32 key; } Dlight;
typedef struct { s32 id, version; float scale[3], org[3], radius, eye[3]; s32 skins, sw, sh, verts, tris, frames; } Mdl;
_Static_assert(sizeof(Surf) == 64 && sizeof(Node) == 40 && offsetof(Leaf, nmarks) == 36 && offsetof(Model, cache) == 388 && offsetof(Entity, model) == 136 && offsetof(Entity, seen) == 164 && sizeof(Dlight) == 32 && offsetof(Model, hulls) == 208, "quake.c");
#define P(type, a) ((type *)AT(a))
#define PLANEBACK 2
#define SKY 4
#define TURB 16
#define TILED 32
#define CL_TIME 576
#define CL_VIEWENTITY 2684
#define CL_WORLD 2696
#define CL_VIEWENT 2712
#define CL_HEALTH 28
#define CL_ITEMS 156
#define ENTITY 248

/* ---- colours: three palettes. As the program has them, grey for the light, twice as bright for what has light at its corners */
#define PAL_TRUE 0
#define PAL_GREY 16
#define PAL_TWICE 32
static u32 colours[256]; static int colours_ok;
static void colours_out(void) {
	static u32 c[256]; for (int i = 0; i < 256; i++) c[i] = colours[i] | 0xFF000000; c[255] = 0; draw_palette(0, 256, c);
	for (int i = 0; i < 256; i++) c[i] = 0xFF000000 | i * 0x010101u; draw_palette(256, 256, c);
	for (int i = 0; i < 256; i++) { u32 o = 0xFF000000; for (int k = 0; k < 24; k += 8) { u32 v = (colours[i] >> k & 255) * 2; o |= (v > 255 ? 255 : v) << k; } c[i] = i == 255 ? 0 : o; } draw_palette(512, 256, c);
}

/* ---- textures of this map. key: what it is made from */
#define TEXTURES 420
enum { V_PLAIN, V_GLOW, V_SPRITE, V_SKIN };
static struct Tx { u32 key, seen; s16 slot; u8 glow, used; } tx[TEXTURES]; static int txs; static u32 now;     /* now: number of this picture */
static u8 *room; static int room_size; static u8 *need(int n) { if (n > room_size) { free(room); room = malloc(n); room_size = room ? n : 0; } return room; }
static int up2(int n) { int k = 8; while (k < n && k < 512) k *= 2; return k; }
static struct Tx *tx_of(u32 key, int *fresh) {
	int k = -1, old = -1; static u16 last; if (last < txs && tx[last].key == key) k = last; else for (int i = 0; i < txs; i++) if (tx[i].key == key) { k = i; break; } else if (old < 0 || tx[i].seen < tx[old].seen) old = i;
	*fresh = 0; if (k < 0) { if (txs < TEXTURES) k = txs++; else { k = old; if (tx[k].slot >= 0) draw_free(tx[k].slot); } memset(&tx[k], 0, sizeof *tx); tx[k].key = key; tx[k].slot = -1; *fresh = 1; } else if (tx[k].slot < 0 && tx[k].seen != now) *fresh = 1;
	last = k; tx[k].seen = now; return &tx[k];
}
static int put_texture(int w, int h, const u8 *s) {  /* when there is no memory those go that were not used for the longest time */
	for (;;) { int t = draw_texture(-1, w, h, T_PAL8, s, w, h); if (t >= 0) return t; int old = -1; for (int i = 0; i < txs; i++) if (tx[i].slot >= 0 && tx[i].seen < now && (old < 0 || tx[i].seen < tx[old].seen)) old = i; if (old < 0) return -1; draw_free(tx[old].slot); tx[old].slot = -1; }
}
/* any size becomes one the PowerVR has. glow: only colours that shine in the dark */
static int make_texture(const u8 *s, int w, int h, int pitch, int glow, u8 *shines) {
	int W = up2(w), H = up2(h); if (W > 256 && w < 384) W = 256; if (H > 256 && h < 384) H = 256; u8 *d = need(W * H), *o = d; if (!d) return -1; int n = 0;
	for (int y = 0; y < H; y++) { const u8 *q = s + (H == h ? y : y * h / H) * pitch; for (int x = 0; x < W; x++) { u8 c = q[W == w ? x : x * w / W]; int g = c >= 224 && c < 255; n += g; *o++ = glow && !g ? 255 : c; } }
	if (shines) *shines = n * 200 > W * H ? n * 2 > W * H ? 2 : 1 : 0; return put_texture(W, H, d);
}

/* ---- the camera: m leads from the world (or from a thing in it) to places of the screen, times the depth */
static float cam[4][4] __attribute__((aligned(32))), mat[4][4] __attribute__((aligned(32)));      /* columns; the third number is not used */
static float eye[3], fwd[3], rgt[3], top[3], xs, ys, px0, py0, px1, py1, edge_[4][4]; static double when;
static float gun_near = 1;
#define Z_SCALE .25f
static void load(float m[4][4]) {
#ifdef DREAMCAST
	mat_load((matrix_t *)m);
#else
	(void)m;
#endif
}
static inline void go(float m[4][4], const float *p, float *x, float *y, float *w) {
#ifdef DREAMCAST
	(void)m; float a = p[0], b = p[1], c = p[2], d = 1; mat_trans_nodiv(a, b, c, d); *x = a; *y = b; *w = d;
#else
	*x = m[0][0] * p[0] + m[1][0] * p[1] + m[2][0] * p[2] + m[3][0]; *y = m[0][1] * p[0] + m[1][1] * p[1] + m[2][1] * p[2] + m[3][1]; *w = m[0][3] * p[0] + m[1][3] * p[1] + m[2][3] * p[2] + m[3][3];
#endif
}
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void camera(void) {
	memcpy(eye, AT(Q->origin), 12); memcpy(fwd, AT(Q->vpn), 12); memcpy(rgt, AT(Q->vright), 12); memcpy(top, AT(Q->vup), 12); memcpy(&when, AT(Q->cl + CL_TIME), 8);
	const s32 *r = P(s32, Q->refdef), *s = P(s32, Q->scr_rect); float w = r[2], h = r[3], kx = view_sx * 480 / 320, ky = view_sy * 272 / 200, k = w > 8 ? w / (w - 6) : 1; xs = MF(Q->xshrink) * k; ys = MF(Q->yshrink) * k; if (M32(Q->dowarp)) { xs *= 1 + .03f * sinf((float)fmod(when * 1.6, 2 * M_PI)); ys *= 1 + .03f * cosf((float)fmod(when * 1.6, 2 * M_PI)); }      /* under water */
	float cx = MF(Q->xcenter) + .5f + s[0] - r[0], cy = MF(Q->ycenter) + .5f + s[1] - r[1]; px0 = view_ox + s[0] * kx; py0 = view_oy + s[1] * ky; px1 = px0 + w * kx; py1 = py0 + h * ky;
	float ox = view_ox + cx * kx, oy = view_oy + cy * ky, ax = xs * kx, ay = ys * ky;
	for (int i = 0; i < 3; i++) { cam[i][0] = ox * fwd[i] + ax * rgt[i]; cam[i][1] = oy * fwd[i] - ay * top[i]; cam[i][2] = 0; cam[i][3] = fwd[i]; }
	cam[3][0] = -(cam[0][0] * eye[0] + cam[1][0] * eye[1] + cam[2][0] * eye[2]); cam[3][1] = -(cam[0][1] * eye[0] + cam[1][1] * eye[1] + cam[2][1] * eye[2]); cam[3][2] = 0; cam[3][3] = -dot(fwd, eye);
	for (int k_ = 0; k_ < 4; k_++) { float *e = edge_[k_], q = k_ < 2 ? w / 2 / xs : h / 2 / ys; const float *a = k_ < 2 ? rgt : top; float s_ = k_ & 1 ? -1 : 1, l = 1 / sqrtf(1 + q * q); for (int i = 0; i < 3; i++) e[i] = (fwd[i] * q + a[i] * s_) * l; e[3] = dot(e, eye); }
}
static void turned(const float *a, float *f, float *r, float *u) {   /* AngleVectors */
	float y = a[1] * (float)(M_PI / 180), p = a[0] * (float)(M_PI / 180), o = a[2] * (float)(M_PI / 180), sy = sinf(y), cy = cosf(y), sp = sinf(p), cp = cosf(p), sr = sinf(o), cr = cosf(o);
	f[0] = cp * cy; f[1] = cp * sy; f[2] = -sp; r[0] = -sr * sp * cy + cr * sy; r[1] = -sr * sp * sy - cr * cy; r[2] = -sr * cp; u[0] = cr * sp * cy + sr * sy; u[1] = cr * sp * sy - sr * cy; u[2] = cr * cp;
}
static int outside(const float *mid, float r) { for (int i = 0; i < 4; i++) if (dot(mid, edge_[i]) - edge_[i][3] < -r) return 1; return dot(mid, fwd) - dot(eye, fwd) < -r; }
static void local(float m[4][4], const float *x, const float *y, const float *z, const float *o) {     /* x y z: where its axes point; o: where it is */
	const float *a[4] = { x, y, z, o }; for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) m[c][r] = cam[0][r] * a[c][0] + cam[1][r] * a[c][1] + cam[2][r] * a[c][2] + (c == 3 ? cam[3][r] : 0);
}

/* ---- corners that may be behind the eye */
typedef struct { float x, y, w, u, v, s, t; u32 c; } Pt;      /* x y: times w; u v: in the texture, s t: in the light */
#define MOST 72
static int cut_near(const Pt *a, int n, Pt *o, float near) {
	int m = 0; for (int i = 0; i < n; i++) {
		const Pt *p = &a[i], *q = &a[i + 1 == n ? 0 : i + 1]; float d = p->w - near, e = q->w - near; if (d >= 0) o[m++] = *p; if ((d >= 0) == (e >= 0) || m >= MOST) continue;
		float k = d / (d - e); Pt *r = &o[m++]; r->x = p->x + (q->x - p->x) * k; r->y = p->y + (q->y - p->y) * k; r->w = near; r->u = p->u + (q->u - p->u) * k; r->v = p->v + (q->v - p->v) * k; r->s = p->s + (q->s - p->s) * k; r->t = p->t + (q->t - p->t) * k; r->c = k < .5f ? p->c : q->c;
	}
	return m;
}
static inline void corner(Corner *k, const Pt *p, float i) { k->flags = VERTEX; k->x = p->x * i; k->y = p->y * i; k->z = i * Z_SCALE; k->u = p->u; k->v = p->v; k->argb = p->c; k->more = 0; }
static void plain(Look *l, int list, int t, int pal) { memset(l, 0, sizeof *l); l->tex = t; l->pal = pal; l->list = list; l->depth = F_NEARER; l->write = 1; l->src = B_ONE; l->env = E_MODULATE; l->smooth = 1; int x0 = px0, y0 = py0, x1 = px1 - .01f, y1 = py1 - .01f; l->tile[0] = x0 / 32; l->tile[1] = y0 / 32; l->tile[2] = x1 / 32 > 19 ? 19 : x1 / 32; l->tile[3] = y1 / 32; }

/* ---- light of the walls, in one large texture. Which part belongs to a wall is found by its address */
#define PAGE 512
#define LIT 8192
static struct Lit { u32 surf, state; s16 x, y; } *lit; static int light_slot = -1, lx, ly, lh, lits, light_full;
static void light_new(void) { lx = ly = lh = lits = light_full = 0; if (lit) memset(lit, 0, LIT * sizeof *lit); }
static void light_make(const Surf *s, struct Lit *l, int w, int h) {
	static u32 b[18 * 18 + 40]; static u8 o[20 * 20]; const u32 *style = P(u32, Q->styles); int n = w * h; memset(b, 0, n * 4); const u8 *a = P(u8, s->samples);
	if (!s->samples) { if (!P(Model, M32(Q->cl + CL_WORLD))->light) for (int i = 0; i < n; i++) b[i] = 128 << 8; }
	else for (int k = 0; k < 4 && s->styles[k] != 255; k++, a += n) { u32 f = style[s->styles[k]]; for (int i = 0; i < n; i++) b[i] += a[i] * f; }
	if (s->lightframe == (s32)M32(Q->framecount)) {
		const Texinfo *ti = P(Texinfo, s->info); const Plane *p = P(Plane, s->plane); const Dlight *d = P(Dlight, Q->dlights);
		for (int k = 0; k < 32; k++, d++) if (s->lightbits >> k & 1) {
			float far = dot(d->origin, p->normal) - p->dist, r = d->radius - fabsf(far), least = d->minlight; if (r < least) continue; least = r - least; float q[3]; for (int i = 0; i < 3; i++) q[i] = d->origin[i] - p->normal[i] * far;
			int x0 = dot(q, ti->s) + ti->s[3] - s->mins[0], y0 = dot(q, ti->t) + ti->t[3] - s->mins[1]; u32 *z = b; for (int y = 0; y < h; y++) { int e = abs(y0 - y * 16); for (int x = 0; x < w; x++, z++) { int c = abs(x0 - x * 16), g = c > e ? c + (e >> 1) : e + (c >> 1); if (g < least) *z += (u32)((r - g) * 256); } }
		}
	}
	u8 *z = o; u32 *q = b; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 v = *q++ >> 8; *z++ = v > 255 ? 255 : v; } if (h & 1) { memcpy(z, z - w, w); h++; } draw_part(light_slot, l->x, l->y, w, h, o);
}
static const struct Lit *light_of(u32 at, const Surf *s) {
	u32 k = (at >> 6) * 0x9E37 >> 3 & (LIT - 1); while (lit[k].surf && lit[k].surf != at) k = (k + 1) & (LIT - 1); struct Lit *l = &lit[k]; int w = (s->ext[0] >> 4) + 1, h = (s->ext[1] >> 4) + 1; if (w > 18 || h > 18 || w < 1 || h < 1) return NULL;
	if (!l->surf) { int h2 = (h + 1) & ~1; if (lx + w > PAGE) { lx = 0; ly += lh; lh = 0; } if (ly + h2 > PAGE || lits > LIT * 3 / 4) { light_full = 1; return NULL; } l->surf = at; l->x = lx; l->y = ly; l->state = 0; lx += w; if (h2 > lh) lh = h2; lits++; }
	u32 st = 1; const u32 *v = P(u32, Q->styles); for (int i = 0; i < 4 && s->styles[i] != 255; i++) st = st * 1031 + v[s->styles[i]] + 1; if (s->lightframe == (s32)M32(Q->framecount)) st = 0;
	if (!st || st != l->state) { light_make(s, l, w, h); l->state = st; } return l;
}

/* ---- walls */
#define WALLS 1800
static struct { u32 at; u16 next; } wall[WALLS]; static int walls;
static struct { u32 tex; u16 first; } chain[200]; static int chains; static u32 sky_first;
static u32 world_key; static int frame_alt;
static u32 tex_now(u32 t) {                          /* those that move */
	const Miptex *m = P(Miptex, t); if (frame_alt && m->other) { t = m->other; m = P(Miptex, t); } if (!m->total) return t; int r = (int)(when * 10) % m->total;
	for (int i = 0; i < 100 && m->next && (m->min > r || m->max <= r); i++) { t = m->next; m = P(Miptex, t); } return t;
}
static void wall_add(u32 at, const Surf *s) {
	if (walls == WALLS) return; int w = walls++; wall[w].at = at; if (s->flags & SKY) { wall[w].next = sky_first; sky_first = w + 1; return; }
	u32 t = P(Texinfo, s->info)->tex; int k = 0; while (k < chains && chain[k].tex != t) k++; if (k == chains) { if (k == 200) { walls--; return; } chain[chains++] = (typeof(chain[0])){ t, 0 }; } wall[w].next = chain[k].first; chain[k].first = w + 1;
}
static int faces(const Surf *s, const float *from) { const Plane *p = P(Plane, s->plane); float d = (p->type < 3 ? from[p->type] * 1 : dot(from, p->normal)) - p->dist; return s->flags & PLANEBACK ? d < 0 : d > 0; }
static void node_walk(u32 at, int test) {
	for (;;) {
		Node *n = P(Node, at); if (n->contents == -2 || n->seen != (s32)M32(Q->visframecount)) return;
		for (int i = 0; i < 4; i++) if (test >> i & 1) { const float *e = edge_[i]; float a = 0, b = 0; for (int k = 0; k < 3; k++) { float lo = e[k] * n->box[k], hi = e[k] * n->box[k + 3]; if (lo < hi) { a += hi; b += lo; } else { a += lo; b += hi; } } if (a < e[3]) return; if (b >= e[3]) test &= ~(1 << i); }
		if (n->contents < 0) {
			Leaf *l = P(Leaf, at); u32 f = M32(Q->framecount); const u32 *m = P(u32, l->marks);
			for (int i = 0; i < l->nmarks; i++) { Surf *s = P(Surf, m[i]); if (s->seen == (s32)f) continue; s->seen = f; if (faces(s, eye)) wall_add(m[i], s); }
			for (u32 e = l->efrags; e; e = M32(e + 4)) { Entity *t = P(Entity, M32(e + 8)); s32 *c = P(s32, Q->numvis); if (t->seen != (s32)f && *c < 256) { M32(Q->vis + 4 * (*c)++) = M32(e + 8); t->seen = f; } } return;
		}
		node_walk(n->kid[0], test); at = n->kid[1];
	}
}
/* the corners of one, in the order of the program */
static int wall_points(const Model *m, const Surf *s, Pt *o, float us, float vs, const struct Lit *l, int *behind) {
	const s32 *se = P(s32, m->surfedges) + s->first; const Texinfo *ti = P(Texinfo, s->info); int n = s->n > 64 ? 64 : s->n; *behind = 0;
	for (int i = 0; i < n; i++, o++) {
		s32 e = se[i]; const u16 *ed = P(u16, m->edges + (e < 0 ? -e : e) * 8); const float *p = P(float, m->verts + ed[e < 0] * 12); go(mat, p, &o->x, &o->y, &o->w); if (o->w < 1) *behind = 1;
		float a = dot(p, ti->s) + ti->s[3], b = dot(p, ti->t) + ti->t[3]; o->u = a * us; o->v = b * vs; o->c = ~0u; if (l) { o->s = (a - s->mins[0] + 8) * (1 / 16.f / PAGE) + l->x * (1.f / PAGE); o->t = (b - s->mins[1] + 8) * (1 / 16.f / PAGE) + l->y * (1.f / PAGE); }
	}
	return n;
}
/* under water and the surface of it: the texture itself is bent, 128 x 128 points of it */
static int bent(const Miptex *m, u32 at, u32 key) {
	int fresh; struct Tx *t = tx_of(key ^ 0x77777777, &fresh); static u32 done[4]; (void)fresh; u32 tick = (u32)(when * 20); if (t->slot >= 0 && done[key & 3] == tick) return t->slot; done[key & 3] = tick;
	static s8 wave[128]; for (int i = 0; i < 128; i++) wave[i] = lrintf(8 + 8 * sinf((i + (float)fmod(when * 20, 128)) * (float)(M_PI / 64))); const u8 *s = P(u8, at + m->at[0]); int w = m->w - 1, h = m->h - 1; u8 *d = need(128 * 128); if (!d) return -1;
	for (int y = 0; y < 128; y++) { int sx = wave[y]; for (int x = 0; x < 128; x++) *d++ = s[((y + wave[x]) & h) * m->w + ((x + sx) & w)]; }
	if (t->slot >= 0) { draw_free(t->slot); t->slot = -1; } return t->slot = put_texture(128, 128, room);
}
static void polygon(const Pt *p, int n, int light) { /* a strip: 0 1 n-1 2 n-2 ... */
	Corner *k = draw_room(n); int a = 1, b = n - 1; for (int i = 0; i < n; i++) { const Pt *q = &p[i == 0 ? 0 : i & 1 ? a++ : b--]; corner(&k[i], q, 1 / q->w); if (light) { k[i].u = q->s; k[i].v = q->t; } } k[n - 1].flags = END; draw_done(n); stats.tris += n - 2;
}
static void chains_out(const Model *m) {
	static Pt a[MOST + 2], b[MOST + 2]; Look l, g; plain(&g, L_BLEND, light_slot, PAL_GREY); g.write = 0; g.src = B_OTHER; g.dst = B_OTHER; g.clamp_u = g.clamp_v = 1; g.env = E_REPLACE;
	for (int c = 0; c < chains; c++) {
		u32 at = tex_now(chain[c].tex); const Miptex *t = P(Miptex, at); int turb = P(Surf, wall[chain[c].first - 1].at)->flags & TURB, slot, fresh, glow = -1; float us = 1.f / t->w, vs = 1.f / t->h; u32 key = at * 4 ^ world_key;
		if (turb) { slot = bent(t, at, key); us = vs = 1 / 128.f; }
		else { struct Tx *x = tx_of(key, &fresh); if (fresh) x->slot = make_texture(P(u8, at + t->at[0]), t->w, t->h, t->w, 0, &x->glow); slot = x->slot; if (x->glow) { int i = x - tx; struct Tx *y = tx_of(key + 1, &fresh); if (fresh) y->slot = make_texture(P(u8, at + t->at[0]), t->w, t->h, t->w, 1, NULL); glow = tx[i].slot == slot ? y->slot : -1; } }
		plain(&l, L_OPAQUE, slot, PAL_TRUE); l.env = E_REPLACE;
		for (int w = chain[c].first; w; w = wall[w - 1].next) {
			const Surf *s = P(Surf, wall[w - 1].at); const struct Lit *q = turb ? NULL : light_of(wall[w - 1].at, s); int behind, n = wall_points(m, s, a, us, vs, q, &behind); const Pt *p = a; if (behind) { n = cut_near(a, n, b, 1); p = b; } if (n < 3) continue;
			draw_look(&l); polygon(p, n, 0); if (q) { draw_look(&g); polygon(p, n, 1); }
			if (glow >= 0) { Look h = l; h.tex = glow; h.list = L_BLEND; h.write = 0; h.texalpha = 1; h.src = B_ALPHA; h.dst = B_NOT_ALPHA; draw_look(&h); polygon(p, n, 0); }
		}
	}
	walls = chains = 0;
}

/* ---- the sky: at each place of the screen it depends on the direction only. So its walls are cut into pieces of the screen */
static void sky_at(Corner *k, float x, float y, float z) {
	float a = (x - (px0 + px1) / 2) * (320 / 480.f) / view_sx / 160 * 1, b = (view_oy + 136 * view_sy - y) * (200 / 272.f) / view_sy / 160, d[3]; for (int i = 0; i < 3; i++) d[i] = fwd[i] + a * rgt[i] + b * top[i]; d[2] *= 3; float l = 1 / sqrtf(dot(d, d)), t = (float)fmod(when, 16) * 8;
	k->flags = VERTEX; k->x = x; k->y = y; k->z = z; k->u = (t + 378 * l * d[0]) / 128; k->v = (t + 378 * l * d[1]) / 128; k->argb = ~0u; k->more = 0;
}
typedef struct { float x, y, z; } Sp;
static int cut_line(const Sp *a, int n, Sp *o, int axis, float at, int keep) {
	int m = 0; for (int i = 0; i < n; i++) { const Sp *p = &a[i], *q = &a[i + 1 == n ? 0 : i + 1]; float d = (&p->x)[axis] - at, e = (&q->x)[axis] - at; if (keep) d = -d, e = -e; if (d >= 0) o[m++] = *p; if ((d >= 0) != (e >= 0)) { float k = d / (d - e); o[m].x = p->x + (q->x - p->x) * k; o[m].y = p->y + (q->y - p->y) * k; o[m++].z = p->z + (q->z - p->z) * k; } } return m;
}
static void sky_out(const Model *m) {
	if (!sky_first) return; static Pt a[MOST + 2], b[MOST + 2]; static Sp s0[MOST + 12], s1[MOST + 12], row[MOST + 12], c0[MOST + 12], c1[MOST + 12]; u32 at = P(Texinfo, P(Surf, wall[sky_first - 1].at)->info)->tex; const Miptex *t = P(Miptex, at); int fresh; struct Tx *x = tx_of(at ^ 0x5C5C5C5C ^ world_key, &fresh); static int was = -1; int sh = (int)(when * 8) & 127;
	if (x->slot < 0 || sh != was) { u8 *d = need(128 * 128); if (!d) return; was = sh; const u8 *s = P(u8, at + t->at[0]); for (int y = 0; y < 128; y++) { const u8 *f = s + ((y + sh) & 127) * 256, *g = s + y * 256 + 128; for (int i = 0; i < 128; i++) { u8 c = f[(i + sh) & 127]; *d++ = c ? c : g[i]; } } if (x->slot >= 0) draw_free(x->slot); x->slot = -1; x->slot = put_texture(128, 128, room); }
	Look l; plain(&l, L_OPAQUE, x->slot, PAL_TRUE); l.env = E_REPLACE; draw_look(&l); float cw = 48, ch = 32;
	for (int w = sky_first; w; w = wall[w - 1].next) {
		int behind, n = wall_points(m, P(Surf, wall[w - 1].at), a, 0, 0, NULL, &behind); const Pt *p = a; if (behind) { n = cut_near(a, n, b, 1); p = b; } if (n < 3) continue; for (int i = 0; i < n; i++) { float q = 1 / p[i].w; s0[i].x = p[i].x * q; s0[i].y = p[i].y * q; s0[i].z = q * Z_SCALE; }
		n = cut_line(s0, n, s1, 0, px0, 0); n = cut_line(s1, n, s0, 0, px1, 1); n = cut_line(s0, n, s1, 1, py0, 0); n = cut_line(s1, n, s0, 1, py1, 1); if (n < 3) continue;
		float y0 = 1e9f, y1 = -1e9f; for (int i = 0; i < n; i++) { if (s0[i].y < y0) y0 = s0[i].y; if (s0[i].y > y1) y1 = s0[i].y; }
		for (int yi = (int)(y0 / ch); yi * ch < y1; yi++) {
			int r = cut_line(s0, n, s1, 1, yi * ch, 0); r = cut_line(s1, r, row, 1, (yi + 1) * ch, 1); if (r < 3) continue; float x0 = 1e9f, x1 = -1e9f; for (int i = 0; i < r; i++) { if (row[i].x < x0) x0 = row[i].x; if (row[i].x > x1) x1 = row[i].x; }
			for (int xi = (int)(x0 / cw); xi * cw < x1; xi++) { int c = cut_line(row, r, c0, 0, xi * cw, 0); c = cut_line(c0, c, c1, 0, (xi + 1) * cw, 1); if (c < 3) continue; Corner *k = draw_room(c); int e = 1, f = c - 1; for (int i = 0; i < c; i++) { const Sp *q = &c1[i == 0 ? 0 : i & 1 ? e++ : f--]; sky_at(&k[i], q->x, q->y, q->z); } k[c - 1].flags = END; draw_done(c); stats.tris += c - 2; }
		}
	}
	sky_first = 0;
}

/* ---- doors, lifts, boxes: models made of walls */
static void mark(const Dlight *d, int bit, const Model *m, u32 at, const float *o) {       /* R_MarkLights */
	for (;;) { const Node *n = P(Node, at); if (n->contents < 0) return; const Plane *p = P(Plane, n->plane); float k = dot(o, p->normal) - p->dist; if (k > d->radius) { at = n->kid[0]; continue; } if (k < -d->radius) { at = n->kid[1]; continue; }
		for (int i = 0; i < n->n; i++) { Surf *s = P(Surf, m->surfs) + n->first + i; if (s->lightframe != (s32)M32(Q->framecount)) { s->lightbits = 0; s->lightframe = M32(Q->framecount); } s->lightbits |= bit; } mark(d, bit, m, n->kid[0], o); at = n->kid[1]; }
}
static void brush(const Entity *e, const Model *m) {
	float x[3] = { 1, 0, 0 }, y[3] = { 0, 1, 0 }, z[3] = { 0, 0, 1 }, d[3], from[3], mid[3]; int turn = e->angles[0] != 0 || e->angles[1] != 0 || e->angles[2] != 0; float r = m->radius;
	if (turn) { memcpy(mid, e->origin, 12); turned(e->angles, x, y, z); for (int i = 0; i < 3; i++) y[i] = -y[i]; } else { r = 0; for (int i = 0; i < 3; i++) { float h = (m->maxs[i] - m->mins[i]) / 2; mid[i] = e->origin[i] + m->mins[i] + h; r += h * h; } r = sqrtf(r); } if (outside(mid, r)) return;
	for (int i = 0; i < 3; i++) d[i] = eye[i] - e->origin[i]; from[0] = dot(d, x); from[1] = dot(d, y); from[2] = dot(d, z); local(mat, x, y, z, e->origin); load(mat);
	if (m->first) { const Dlight *q = P(Dlight, Q->dlights); for (int k = 0; k < 32; k++, q++) if (q->die >= (float)when && q->radius != 0) mark(q, 1 << k, m, m->nodes + *(const u32 *)(m->hulls + 8) * 40, q->origin); }
	frame_alt = e->frame; u32 at = m->surfs + m->first * 64; for (int i = 0; i < m->n; i++, at += 64) { const Surf *s = P(Surf, at); if (faces(s, from)) wall_add(at, s); } chains_out(m); sky_out(m); frame_alt = 0;
}

/* ---- how bright it is at a place */
static int light_point(u32 at, const float *a, const float *b) {
	for (;;) {
		const Node *n = P(Node, at); if (n->contents < 0) return -1; const Plane *p = P(Plane, n->plane); float f = dot(a, p->normal) - p->dist, k = dot(b, p->normal) - p->dist; int side = f < 0; if ((k < 0) == side) { at = n->kid[side]; continue; }
		float q = f / (f - k), mid[3]; for (int i = 0; i < 3; i++) mid[i] = a[i] + (b[i] - a[i]) * q; int r = light_point(n->kid[side], a, mid); if (r >= 0) return r;
		const Surf *s = P(Surf, P(Model, M32(Q->cl + CL_WORLD))->surfs) + n->first; for (int i = 0; i < n->n; i++, s++) {
			if (s->flags & TILED) continue; const Texinfo *t = P(Texinfo, s->info); int x = (int)(dot(mid, t->s) + t->s[3]) - s->mins[0], y = (int)(dot(mid, t->t) + t->t[3]) - s->mins[1]; if (x < 0 || y < 0 || x > s->ext[0] || y > s->ext[1]) continue; if (!s->samples) return 0;
			int w = (s->ext[0] >> 4) + 1, h = (s->ext[1] >> 4) + 1; const u8 *l = P(u8, s->samples) + (y >> 4) * w + (x >> 4); u32 v = 0; for (int j = 0; j < 4 && s->styles[j] != 255; j++, l += w * h) v += *l * P(u32, Q->styles)[s->styles[j]]; return v >> 8;
		}
		a = memcpy(alloca(12), mid, 12); at = n->kid[!side];
	}
}
static void light_at(const float *o, int least, int *ambient, int *shade, int gun) {
	const Model *w = P(Model, M32(Q->cl + CL_WORLD)); int l = 255; if (w->light) { float e[3] = { o[0], o[1], o[2] - 2048 }; l = light_point(w->nodes, o, e); if (l < 0) l = 0; } if (l < least) l = least; float a = l; (void)gun;
	const Dlight *d = P(Dlight, Q->dlights); for (int i = 0; i < 32; i++, d++) if (d->radius != 0 && d->die >= (float)when) { float v[3] = { o[0] - d->origin[0], o[1] - d->origin[1], o[2] - d->origin[2] }, q = d->radius - sqrtf(dot(v, v)); if (q > 0) a += q; }
	*ambient = a > 128 ? 128 : a; *shade = l + *ambient > 192 ? 192 - *ambient : l;
}

/* ---- figures. Their triangles become strips once; they stay until the map changes */
#define SHAPES 90
static struct Shape { u32 key; u16 *strip; int n; u32 seen; } shape[SHAPES]; static int shapes;        /* strip: how many corners, then for each: number, s, t of 65536 */
static struct Shape *shape_of(u32 key, const Mdl *h, u32 hdr) {
	for (int i = 0; i < shapes; i++) if (shape[i].key == key) { shape[i].seen = now; return &shape[i]; }
	int k = shapes; if (k == SHAPES) { k = 0; for (int i = 1; i < SHAPES; i++) if (shape[i].seen < shape[k].seen) k = i; free(shape[k].strip); } else shapes++; struct Shape *q = &shape[k]; q->key = key; q->seen = now; q->n = 0; q->strip = NULL;
	const s32 *st = P(s32, hdr + M32(hdr + 4)), *tr = P(s32, hdr + M32(hdr + 12)); int n = h->tris; u8 *used = calloc(1, n); u16 *o = malloc(n * 3 * 6 + n * 2 + 8), *w = o; if (!used || !o) { free(used); free(o); return NULL; }
	for (int i = 0; i < n; i++) if (!used[i]) {
		int v[40], m = 3, front = tr[i * 4] != 0; used[i] = 1; for (int j = 0; j < 3; j++) v[j] = tr[i * 4 + 1 + j];
		for (int turn = 0; turn < 3; turn++) { int a = v[2], b = v[1], f = 0; for (int t = i + 1; t < n && !f; t++) if (!used[t] && (tr[t * 4] != 0) == front) for (int j = 0; j < 3; j++) if (tr[t * 4 + 1 + j] == a && tr[t * 4 + 1 + (j + 1) % 3] == b) f = 1; if (f) break; int x = v[0]; v[0] = v[1]; v[1] = v[2]; v[2] = x; }
		while (m < 40) { int a = m & 1 ? v[m - 1] : v[m - 2], b = m & 1 ? v[m - 2] : v[m - 1], f = -1, x = 0; for (int t = i + 1; t < n && f < 0; t++) if (!used[t] && (tr[t * 4] != 0) == front) for (int j = 0; j < 3; j++) if (tr[t * 4 + 1 + j] == a && tr[t * 4 + 1 + (j + 1) % 3] == b) { f = t; x = tr[t * 4 + 1 + (j + 2) % 3]; break; } if (f < 0) break; used[f] = 1; v[m++] = x; }
		*w++ = m; for (int j = 0; j < m; j++) { const s32 *c = st + v[j] * 3; int s = c[1] >> 16; if (!front && c[0] & 32) s += h->sw / 2; *w++ = v[j]; *w++ = (s * 2 + 1) * 32767 / h->sw; *w++ = ((c[2] >> 16) * 2 + 1) * 32767 / h->sh; }
	}
	*w++ = 0; free(used); q->n = w - o; u16 *fit = realloc(o, q->n * 2); q->strip = fit ? fit : o; return q;
}
static u32 interval(u32 list, int n, float sync) { const float *t = P(float, list); float all = t[n - 1], k = (float)when + sync; k -= (int)(k / all) * all; int i = 0; while (i < n - 1 && t[i] <= k) i++; return i; }
#define VERTS 1100
static void figure(u32 ent, int gun) {
	const Entity *e = P(Entity, ent); u32 mo = e->model; const Model *m = P(Model, mo); int ambient, shade; if (!gun) { float r = 0; for (int i = 0; i < 3; i++) { float a = fabsf(m->mins[i]), b = fabsf(m->maxs[i]); if (b > a) a = b; r += a * a; } if (outside(e->origin, sqrtf(r) + 8)) return; }
	light_at(e->origin, gun ? 24 : 0, &ambient, &shade, gun); u32 hdr = m->cache; if (!hdr) hdr = guest_call(Q->extradata, mo, 0, 0, 0); if (!hdr) return; const Mdl *h = P(Mdl, hdr + M32(hdr)); if (h->verts > VERTS) return;
	u32 name = 0; for (int i = 0; i < 64 && m->name[i]; i++) name = name * 31 + (u8)m->name[i]; name ^= mo; struct Shape *q = shape_of(name, h, hdr); if (!q || !q->strip) return;
	int sk = e->skin; if (sk < 0 || sk >= h->skins) sk = 0; u32 sd = hdr + M32(hdr + 8) + sk * 12, skin = hdr + M32(sd + 8); if (M32(sd)) { int n = M32(skin), i = interval(hdr + M32(skin + 4), n, e->sync); skin = hdr + M32(skin + 8 + i * 12 + 8); sk += i * 64; }
	int fresh; struct Tx *t = tx_of(name * 7 + sk * 0x10001 + 3, &fresh); if (fresh) t->slot = make_texture(P(u8, skin), h->sw, h->sh, h->sw, 0, &t->glow); int slot = t->slot, glow = -1, shines = t->glow; if (shines == 1) { t = tx_of(name * 7 + sk * 0x10001 + 4, &fresh); if (fresh) t->slot = make_texture(P(u8, skin), h->sw, h->sh, h->sw, 1, NULL); glow = t->slot; }
	int fr = e->frame; if (fr < 0 || fr >= h->frames) fr = 0; u32 fd = hdr + 16 + fr * 32, v = M32(fd + 12) + hdr; if (M32(fd)) { int n = M32(v), i = interval(hdr + M32(v + 4), n, e->sync); v = hdr + M32(v + 8 + i * 12 + 8); }
	float a[3] = { -e->angles[0], e->angles[1], e->angles[2] }, x[3], y[3], z[3], o[3], lv[3]; turned(a, x, y, z); for (int i = 0; i < 3; i++) y[i] = -y[i]; lv[0] = -x[0]; lv[1] = -y[0]; lv[2] = -z[0];
	for (int i = 0; i < 3; i++) { o[i] = e->origin[i] + x[i] * h->org[0] + y[i] * h->org[1] + z[i] * h->org[2]; x[i] *= h->scale[0]; y[i] *= h->scale[1]; z[i] *= h->scale[2]; } local(mat, x, y, z, o); load(mat);
	static Corner c[VERTS] __attribute__((aligned(32))); static u32 bright[162]; if (ambient < 5) ambient = 5; if (shines == 2) for (int i = 0; i < 162; i++) bright[i] = 0xFF808080; else { const float *nm = P(float, Q->normals); for (int i = 0; i < 162; i++, nm += 3) { float k = dot(nm, lv); int b = k < 0 ? ambient - (int)(shade * k) : ambient; if (b > 255) b = 255; bright[i] = 0xFF000000 | b * 0x010101u; } }
	float near = gun ? 3 : 2, kz = gun ? Z_SCALE * 4 : Z_SCALE; int any = 0, n = h->verts; const u8 *p = P(u8, v);
	for (int i = 0; i < n; i++, p += 4) { float g[3] = { p[0], p[1], p[2] }, X, Y, W; go(mat, g, &X, &Y, &W); Corner *k = &c[i]; k->argb = bright[p[3] < 162 ? p[3] : 0]; if (W < near) { any = 1; k->flags = 0; k->x = X; k->y = Y; k->z = W; continue; } float q_ = 1 / W; k->flags = VERTEX; k->x = X * q_; k->y = Y * q_; k->z = q_ * kz; }
	Look l; plain(&l, L_OPAQUE, slot, PAL_TWICE); l.cull = 2; draw_look(&l);
again:
	for (const u16 *s = q->strip; *s; ) {
		int m_ = *s++; if (any) { int bad = 0; for (int i = 0; i < m_; i++) bad |= !c[s[i * 3]].flags; if (bad) {
			for (int i = 0; i + 2 < m_; i++) { Pt tri[3], out[6]; for (int j = 0; j < 3; j++) { int w = i + (i & 1 && j ? 3 - j : j); const Corner *k = &c[s[w * 3]]; Pt *r = &tri[j]; r->w = k->flags ? kz / k->z : k->z; r->x = k->flags ? k->x * r->w : k->x; r->y = k->flags ? k->y * r->w : k->y; r->u = s[w * 3 + 1] * (1 / 65536.f); r->v = s[w * 3 + 2] * (1 / 65536.f); r->c = k->argb; r->s = r->t = 0; }
				int g = cut_near(tri, 3, out, near); if (g < 3) continue; Corner *k = draw_room(g); static const u8 ord[2][4] = { { 0, 1, 2 }, { 0, 1, 3, 2 } }; for (int j = 0; j < g; j++) { const Pt *r = &out[ord[g - 3][j]]; corner(&k[j], r, 1 / r->w); k[j].z = kz / r->w; } k[g - 1].flags = END; draw_done(g); }
			s += m_ * 3; continue; } }
		Corner *k = draw_room(m_); for (int i = 0; i < m_; i++, s += 3) { const Corner *r = &c[s[0]]; k[i].flags = VERTEX; k[i].x = r->x; k[i].y = r->y; k[i].z = r->z; k[i].u = s[1] * (1 / 65536.f); k[i].v = s[2] * (1 / 65536.f); k[i].argb = r->argb; k[i].more = 0; } k[m_ - 1].flags = END; draw_done(m_); stats.tris += m_ - 2;
	}
	if (glow >= 0) { l.tex = glow; l.pal = PAL_TRUE; l.list = L_BLEND; l.write = 0; l.texalpha = 1; l.src = B_ALPHA; l.dst = B_NOT_ALPHA; l.env = E_REPLACE; draw_look(&l); glow = -1; goto again; }      /* what shines in the dark */
}

/* ---- flat pictures in space: explosions, bubbles */
static void sprite(const Entity *e) {
	u32 d = P(Model, e->model)->cache; if (!d) return; int n = M32(d + 12), f = e->frame, type = M32(d); if (f < 0 || f >= n) f = 0; u32 fr = M32(d + 24 + f * 8 + 4); if (M32(d + 24 + f * 8)) fr = M32(fr + 8 + 4 * interval(M32(fr + 4), M32(fr), e->sync));
	float r[3], u[3], w[3]; memcpy(r, rgt, 12); memcpy(u, top, 12); if (type == 0) { float l = 1 / sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1] + 1e-6f); u[0] = u[1] = 0; u[2] = 1; r[0] = fwd[1] * l; r[1] = -fwd[0] * l; r[2] = 0; } else if (type == 3) turned(e->angles, w, r, u);
	int fresh, sw = M32(fr), sh = M32(fr + 4); struct Tx *t = tx_of(fr ^ world_key ^ 0x3300, &fresh); if (fresh) t->slot = make_texture(P(u8, fr + 28), sw, sh, sw, 0, NULL); float up = MF(fr + 12), down = MF(fr + 16), left = MF(fr + 20), right = MF(fr + 24); Corner c[4]; load(cam);
	for (int i = 0; i < 4; i++) { float a = i & 1 ? right : left, b = i & 2 ? down : up, p[3], X, Y, W; for (int k = 0; k < 3; k++) p[k] = e->origin[k] + r[k] * a + u[k] * b; go(cam, p, &X, &Y, &W); if (W < 4) return; W = 1 / W; c[i] = (Corner){ VERTEX, X * W, Y * W, W * Z_SCALE, i & 1, i >> 1, ~0u, 0 }; }
	Look l; plain(&l, L_CUT, t->slot, PAL_TRUE); l.texalpha = 1; l.env = E_REPLACE; l.smooth = 0; draw_look(&l); Corner *k = draw_room(4); memcpy(k, c, sizeof c); k[3].flags = END; draw_done(4); stats.tris += 2;
}

/* ---- in place of functions of the program */
static int on, fell; static u32 painted;
static void h_edge(void) {                          /* R_EdgeDrawing: world and models made of walls */
	u32 w = M32(Q->cl + CL_WORLD); const Model *m = P(Model, w); now++; ge_own_begin(); on = 1; camera();
	/* the place where the world will be seen */
	const s32 *s = P(s32, Q->scr_rect); u32 pitch = M32(Q->rowbytes); painted = M32(Q->vid_buffer); for (int y = 0; y < s[3]; y++) memset(AT(painted + (s[1] + y) * pitch + s[0]), 255, s[2]);
	u32 key = w ^ m->surfs * 3 ^ m->nsurfs * 0x10003 ^ m->light * 5; for (int i = 0; i < 64 && m->name[i]; i++) key = key * 31 + (u8)m->name[i];
	if (key != world_key || light_full) { if (key != world_key) { for (int i = 0; i < txs; i++) if (tx[i].slot >= 0) draw_free(tx[i].slot); txs = 0; for (int i = 0; i < shapes; i++) free(shape[i].strip); shapes = 0; } world_key = key; if (!lit) lit = malloc(LIT * sizeof *lit); light_new(); }
	if (light_slot < 0) light_slot = draw_texture(-1, PAGE, PAGE, T_PAL8, NULL, 0, 0);
	if (!lit || light_slot < 0) { if (!fell++) say("Quake: no memory for the light"); return; }
	sky_first = 0; memcpy(mat, cam, sizeof mat); load(mat); node_walk(m->nodes, 15); chains_out(m); sky_out(m);
	if (MF(Q->drawentities) != 0) { int n = M32(Q->numvis); for (int i = 0; i < n; i++) { const Entity *e = P(Entity, M32(Q->vis + i * 4)); if (e->model && P(Model, e->model)->type == 0) brush(e, P(Model, e->model)); } }
}
static void h_entities(void) {                      /* R_DrawEntitiesOnList */
	if (MF(Q->drawentities) == 0 || !on) return; u32 own = Q->entities_list + M32(Q->cl + CL_VIEWENTITY) * ENTITY; int n = M32(Q->numvis);
	for (int i = 0; i < n; i++) { u32 e = M32(Q->vis + i * 4); if (e == own) continue; u32 m = P(Entity, e)->model; if (!m) continue; int t = P(Model, m)->type; if (t == 2) figure(e, 0); else if (t == 1) sprite(P(Entity, e)); }
}
static void h_gun(void) {                           /* R_DrawViewModel */
	u32 e = Q->cl + CL_VIEWENT; if (!on || MF(Q->drawgun) == 0 || M32(Q->fov_big) || M32(Q->cl + CL_ITEMS) & 0x80000 || (s32)M32(Q->cl + CL_HEALTH) <= 0 || !P(Entity, e)->model) return; figure(e, 1);
}
static void h_particle(void) {                      /* D_DrawParticle */
	if (!on) return; const float *p = P(float, A0); load(cam); float x, y, w; go(cam, p, &x, &y, &w); if (w < 8) return; Look l; plain(&l, L_OPAQUE, -1, 0); draw_look(&l);
	w = 1 / w; x *= w; y *= w; float s = 256 * w, kx, ky; s = s < 1 ? 1 : s > 4 ? 4 : s; kx = s * 1.5f * view_sx; ky = s * 1.36f * view_sy; if (x + kx < px0 || y + ky < py0 || x > px1 || y > py1) return; u32 c = colours[(int)p[3] & 255] | 0xFF000000;
	Corner *k = draw_room(4); for (int i = 0; i < 4; i++) k[i] = (Corner){ i == 3 ? END : VERTEX, x + (i & 1 ? kx : 0), y + (i & 2 ? ky : 0), w * Z_SCALE, 0, 0, c, 0 }; draw_done(4); stats.tris += 2;
}
static void h_warp(void) { }                        /* D_WarpScreen: there is nothing in its buffer */

/* ---- the picture of the program comes on top, in bands of 16 rows: most of them stay as they were */
#define BANDS 13
static struct { int slot; u32 sum; u8 empty; } band[BANDS];
int quake_over(u32 at, float z) {
	if (!on || at != painted) return 0; on = 0; static u32 c[256]; ge_colours(c); if (!colours_ok || memcmp(c, colours, sizeof c)) { memcpy(colours, c, sizeof c); colours_ok = 1; } colours_out(); u32 pitch = M32(Q->rowbytes);
	for (int b = 0; b < BANDS; b++) {
		int rows = b == BANDS - 1 ? 8 : 16; u32 s = 0, all = ~0u; const u8 *from = P(u8, at + b * 16 * pitch); for (int y = 0; y < rows; y++) { const u32 *p = (const u32 *)(from + y * pitch); for (int x = 0; x < 80; x += 4) { u32 v0 = p[x], v1 = p[x + 1], v2 = p[x + 2], v3 = p[x + 3]; all &= v0 & v1 & v2 & v3; s = (s << 5 | s >> 27) + v0 + v1 * 3 + v2 * 5 + v3 * 7; } }
		if (all == ~0u) continue; if (band[b].slot < 0 || s != band[b].sum) { static u8 t[512 * 16]; for (int y = 0; y < rows; y++) memcpy(t + y * 512, from + y * pitch, 320); if (band[b].slot >= 0) draw_free(band[b].slot); band[b].slot = draw_texture(-1, 512, 16, T_PAL8, t, 320, 16); band[b].sum = s; } if (band[b].slot < 0) continue;
		Look l; memset(&l, 0, sizeof l); l.tex = band[b].slot; l.pal = PAL_TRUE; l.list = L_CUT; l.depth = F_NEARER; l.write = 1; l.src = B_ONE; l.env = E_REPLACE; l.texalpha = 1; l.clamp_u = l.clamp_v = 1; l.tile[2] = 19; l.tile[3] = 14; draw_look(&l);
		Corner *k = draw_room(4); for (int i = 0; i < 4; i++) k[i] = (Corner){ i == 3 ? END : VERTEX, view_ox + (i & 1) * 480 * view_sx, view_oy + (b * 16 + (i >> 1) * rows) * 1.36f * view_sy, z, (i & 1) * .625f, (i >> 1) * rows / 16.f, ~0u, 0 }; draw_done(4);
	}
	return 1;
}
void quake_look(u32 from, u32 to) {
	Q = NULL; on = 0; world_key = 0; colours_ok = 0; for (int i = 0; i < BANDS; i++) band[i].slot = -1; light_slot = -1; txs = 0; for (int i = 0; i < shapes; i++) free(shape[i].strip); shapes = 0; free(lit); lit = NULL; free(room); room = NULL; room_size = 0;
	for (unsigned i = 0; i < sizeof known / sizeof *known; i++) {
		const struct Known *k = &known[i]; const u32 *f = &k->edge; int ok = 1; void (*const own[5])(void) = { h_edge, h_entities, h_gun, h_particle, h_warp };
		for (int j = 0; j < 5 && ok; j++) { u32 at = f[j * 2]; if (at < from || at + 256 > to) { ok = 0; break; } u32 s = native_sum(at, 40); if (s != f[j * 2 + 1]) { ok = 0; } }
		if (!ok) continue; Q = k; for (int j = 0; j < 5; j++) { M32(f[j * 2]) = 0x03E00008; M32(f[j * 2] + 4) = OP_SYSCALL(hle_own(own[j])); } say("Quake: the world is drawn by this machine"); return;
	}
}
