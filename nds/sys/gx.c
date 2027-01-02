/* The geometry engine and the 3D picture. Commands are worked off at once with the FPU of the SH-4; the corners go to the PowerVR as they are,
 * with 1/w as depth, and textures are turned into its own formats when they are seen for the first time.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "draw.h"
typedef float Mat[16] __attribute__((aligned(8)));
static Mat proj, pos, vec, texm, clip, proj_s, tex_s, pos_s[32], vec_s[32]; static int mode, sp, clip_old, overflow_;
static const Mat one = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
#define F12 (1 / 4096.f)
#define FX(v) ((s32)(v) * F12)

/* rows one after the other: v * M. The XMTRX of the SH-4 takes them just like this */
#ifdef DREAMCAST
static inline void xload(const float *m) { const float *p = m; asm volatile("fschg\n frchg\n fmov @%0+,dr0\n fmov @%0+,dr2\n fmov @%0+,dr4\n fmov @%0+,dr6\n fmov @%0+,dr8\n fmov @%0+,dr10\n fmov @%0+,dr12\n fmov @%0+,dr14\n frchg\n fschg" : "+r"(p) : : "memory", "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11"); }
#define XFORM(x, y, z, w) do { register float a_ asm("fr0") = (x); register float b_ asm("fr1") = (y); register float c_ asm("fr2") = (z); register float d_ asm("fr3") = (w); asm("ftrv xmtrx,fv0" : "+f"(a_), "+f"(b_), "+f"(c_), "+f"(d_)); (x) = a_; (y) = b_; (z) = c_; (w) = d_; } while (0)
#else
static const float *xm;
static inline void xload(const float *m) { xm = m; }
#define XFORM(x, y, z, w) do { const float *m_ = xm; float a_ = (x), b_ = (y), c_ = (z), d_ = (w); (x) = a_ * m_[0] + b_ * m_[4] + c_ * m_[8] + d_ * m_[12]; (y) = a_ * m_[1] + b_ * m_[5] + c_ * m_[9] + d_ * m_[13]; (z) = a_ * m_[2] + b_ * m_[6] + c_ * m_[10] + d_ * m_[14]; (w) = a_ * m_[3] + b_ * m_[7] + c_ * m_[11] + d_ * m_[15]; } while (0)
#endif
static void mul(float *c, const float *m) { Mat r; xload(c); clip_old |= 2; for (int i = 0; i < 4; i++) { float a = m[i * 4], b = m[i * 4 + 1], d = m[i * 4 + 2], e = m[i * 4 + 3]; XFORM(a, b, d, e); r[i * 4] = a; r[i * 4 + 1] = b; r[i * 4 + 2] = d; r[i * 4 + 3] = e; } memcpy(c, r, sizeof r); }   /* c = m * c */
static void set(const float *m) { switch (mode) { case 0: memcpy(proj, m, 64); break; case 1: memcpy(pos, m, 64); break; case 2: memcpy(pos, m, 64); memcpy(vec, m, 64); break; default: memcpy(texm, m, 64); } clip_old |= 1; }
static void times(const float *m) { switch (mode) { case 0: mul(proj, m); break; case 1: mul(pos, m); break; case 2: mul(pos, m); mul(vec, m); break; default: mul(texm, m); } clip_old |= 1; }
static float depth_a = 1, depth_b = -1;
static void clip_set(void) {
	if (clip_old & 1) { memcpy(clip, proj, 64); mul(clip, pos); if (proj[11] && fabsf(proj[14]) > 1e-9f) { depth_a = proj[10] / proj[11]; depth_b = proj[14] - depth_a * proj[15]; if (depth_b > -1e-9f) { depth_a = 1; depth_b = -1; } } }
	xload(clip); clip_old = 0;
}

/* ---- corners and polygons. Two lists: one is shown, one grows */
typedef struct { float x, y, z, w, u, v, r, g, b; } Vert;      /* in the space of the clip */
typedef struct { float x, y, z, u, v; u32 rgb; } Point;
typedef struct { u32 attr, tex, pal; u16 first; u8 n, flat; } Poly;
#define POINTS 8000
#define POLYS 2600
static struct List { Point p[POINTS]; Poly q[POLYS]; int np, nq; float top; float a, b; } lists[2]; static int grow, pending; static u32 swap_bits; int gx_any;
static struct { u32 cnt, clear, cdepth, fogcol, fogoff; u8 fog[32]; u16 toon[32], edge[8]; } reg, shown;
static Vert last[4]; static int nlast, prim = -1, odd; static float vx, vy, vz, tu, tv, cr = 255, cg = 255, cb = 255, ru, rv; static u32 attr, attr_next, texpar, pltt;
static float view_x = 128, view_y = 96, view_w = 128, view_h = 96; static float nx, ny, nz;
static struct { float x, y, z, hx, hy, hz, r, g, b; } light[4]; static float dif[3], amb[3], spe[3], emi[3]; static int shine; static u8 shines[128];
static u32 result[4], vresult[2]; static int boxed;
/* If the machine is late most pictures are never shown. Of a list that will not be seen only the matrices are worked out, and the last one that is complete stays.
 * What it was made of is kept in the room of its corners: if the program sends nothing more, that picture has to be made after all */
int gx_ahead, gx_every = 4, gx_before; static int blind, blind_done, quiet, long_; static int lasted = 1, since; static u32 rec_n, blind_rgb, rec_left, rec_rgb; static int rec_over;      /* kept as it comes by way of the FIFO: a word of commands and what they need; of the last one rec_left words are still to come; its format is the one of the FIFO */
static u8 before[6000];
#define REC ((u32 *)lists[grow].p)
#define REC_MAX (u32)(sizeof lists[0].p / 4)
/* Most matrices of such a list are thrown away again unused: fetched ones and products wait here until somebody asks. wait_mul: where in REC its 12 numbers are */
static int wait_slot = -1, wait_mode; static u32 wait_mul;
static void settle(void) {
	const int s = wait_slot; const u32 m = wait_mul; wait_slot = -1; wait_mul = 0; if (s >= 0) { memcpy(pos, pos_s[s], 64); memcpy(vec, vec_s[s], 64); } if (!m) return;
	Mat t; const u32 *p = REC + m; for (int i = 0; i < 4; i++) { for (int k = 0; k < 3; k++) t[i * 4 + k] = FX(p[i * 3 + k]); t[i * 4 + 3] = i == 3; } const int k = mode; mode = wait_mode; times(t); mode = k;
}
#define SETTLE() do { if (wait_slot >= 0 || wait_mul) settle(); } while (0)
static void state_(int back) {
	SETTLE();
	u8 *b = before;
#define S(x) do { if (back) memcpy(&x, b, sizeof x); else memcpy(b, &x, sizeof x); b += sizeof x; } while (0)
	S(mode); S(sp); S(proj); S(proj_s); S(pos); S(vec); S(texm); S(tex_s); S(pos_s); S(vec_s); S(prim); S(odd); S(nlast); S(vx); S(vy); S(vz); S(tu); S(tv); S(ru); S(rv); S(cr); S(cg); S(cb); S(attr); S(attr_next); S(texpar); S(pltt);
	S(view_x); S(view_y); S(view_w); S(view_h); S(light); S(dif); S(amb); S(spe); S(emi); S(shine); S(shines); clip_old = 3;
#undef S
	_Static_assert(sizeof pos_s + sizeof vec_s + 64 * 6 + sizeof light + 128 + 48 + 27 * 4 + 16 * 4 <= sizeof before, "room");
}

static int code_of(const Vert *v) { return (v->x < -v->w) | (v->x > v->w) << 1 | (v->y < -v->w) << 2 | (v->y > v->w) << 3 | (v->z < -v->w) << 4 | (v->z > v->w) << 5; }
static int cut(const Vert *a, int n, Vert *b, int plane) {
	int m = 0; const int k = plane >> 1; const float s = plane & 1 ? -1 : 1;
	for (int i = 0; i < n; i++) { const Vert *p = &a[i], *q = &a[i + 1 == n ? 0 : i + 1]; float d = p->w + s * (&p->x)[k], e = q->w + s * (&q->x)[k]; if (d >= 0) b[m++] = *p; if ((d >= 0) != (e >= 0)) { float t = d / (d - e); const float *x = &p->x, *y = &q->x; float *o = &b[m++].x; for (int j = 0; j < 9; j++) o[j] = x[j] + (y[j] - x[j]) * t; } }
	return m;
}
static void polygon(const Vert *const *in, int n) {
	struct List *l = &lists[grow]; if (l->nq >= POLYS || l->np + 10 > POINTS) { overflow_ = 1; return; } if ((attr >> 4 & 3) == 3) return;      /* shadows: not yet */
	int all = 63, any = 0; for (int i = 0; i < n; i++) { int c = code_of(in[i]); all &= c; any |= c; } if (all) return;
	if ((attr >> 6 & 3) != 3) {
		const Vert *a = in[0], *b = in[1], *c = in[2]; float det = a->x * (b->y * c->w - c->y * b->w) - a->y * (b->x * c->w - c->x * b->w) + a->w * (b->x * c->y - c->x * b->y);
		if (n == 4 && fabsf(det) < 1e-9f) { b = c; c = in[3]; det = a->x * (b->y * c->w - c->y * b->w) - a->y * (b->x * c->w - c->x * b->w) + a->w * (b->x * c->y - c->x * b->y); }
		if (!(attr >> (det > 0 ? 7 : 6) & 1)) return; }
	static Vert t[2][12]; const Vert *src[12]; for (int i = 0; i < n; i++) src[i] = in[i];
	if (any) { for (int i = 0; i < n; i++) t[0][i] = *in[i]; int k = 0; static const u8 order[6] = { 4, 5, 0, 1, 2, 3 }; for (int i = 0; i < 6; i++) if (any >> order[i] & 1) { n = cut(t[k], n, t[!k], order[i]); k = !k; if (n < 3) return; } if (n > 10) n = 10; for (int i = 0; i < n; i++) src[i] = &t[k][i]; }
	Poly *q = &l->q[l->nq]; q->attr = attr; q->tex = texpar; q->pal = pltt; q->first = l->np; q->n = n; Point *p = &l->p[l->np]; float w0 = src[0]->w; int flat_ = 1; for (int i = 1; i < n; i++) if (fabsf(src[i]->w - w0) > fabsf(w0) * 1e-4f) flat_ = 0;
	q->flat = flat_;
	for (int i = 0; i < n; i++, p++) {
		const Vert *v = src[i]; if (v->w < 1e-6f) return; float iw = 1 / v->w; p->x = view_x + v->x * iw * view_w; p->y = view_y - v->y * iw * view_h; p->z = flat_ ? (v->z * iw - depth_a) / depth_b + 1e-4f : iw; if (p->z < 1e-7f) p->z = 1e-7f; if (p->z > l->top) l->top = p->z;
		p->u = v->u; p->v = v->v; int r = v->r, g = v->g, b = v->b; p->rgb = r << 16 | g << 8 | b; }
	l->np += n; l->nq++; l->a = depth_a; l->b = depth_b; stats.polys++;
}
static void corner(void) {
	if (prim < 0 || blind) return; if (clip_old) clip_set(); Vert *v;
	if (prim < 2) v = &last[nlast]; else if (prim == 2) v = nlast < 3 ? &last[nlast] : NULL; else v = nlast < 4 ? &last[nlast] : NULL; (void)v;
	v->x = vx; v->y = vy; v->z = vz; v->w = 1; XFORM(v->x, v->y, v->z, v->w);
	switch (texpar >> 30) { case 3: v->u = ru + (vx * texm[0] + vy * texm[4] + vz * texm[8]) / 16; v->v = rv + (vx * texm[1] + vy * texm[5] + vz * texm[9]) / 16; break; default: v->u = tu; v->v = tv; }
	v->r = cr; v->g = cg; v->b = cb; nlast++; const Vert *o[4];
	switch (prim) {
	case 0: if (nlast == 3) { o[0] = last; o[1] = last + 1; o[2] = last + 2; polygon(o, 3); nlast = 0; } break;
	case 1: if (nlast == 4) { for (int i = 0; i < 4; i++) o[i] = last + i; polygon(o, 4); nlast = 0; } break;
	case 2: if (nlast == 3) { o[odd] = last; o[!odd] = last + 1; o[2] = last + 2; polygon(o, 3); last[0] = last[1]; last[1] = last[2]; nlast = 2; odd ^= 1; } break;
	case 3: if (nlast == 4) { o[0] = last; o[1] = last + 1; o[2] = last + 3; o[3] = last + 2; polygon(o, 4); last[0] = last[2]; last[1] = last[3]; nlast = 2; } break;
	}
}
static void rgb5(float *o, u32 v) { o[0] = (v & 31) * (255 / 31.f); o[1] = (v >> 5 & 31) * (255 / 31.f); o[2] = (v >> 10 & 31) * (255 / 31.f); }
static float s10(u32 v) { return ((s32)(v << 22) >> 22) / 512.f; }
static void normal(u32 v) {
	nx = s10(v); ny = s10(v >> 10); nz = s10(v >> 20);
	if (texpar >> 30 == 2) { tu = ru + (nx * texm[0] + ny * texm[4] + nz * texm[8]) / 16; tv = rv + (nx * texm[1] + ny * texm[5] + nz * texm[9]) / 16; }
	float x = nx * vec[0] + ny * vec[4] + nz * vec[8], y = nx * vec[1] + ny * vec[5] + nz * vec[9], z = nx * vec[2] + ny * vec[6] + nz * vec[10], r = emi[0], g = emi[1], b = emi[2];
	for (int i = 0; i < 4; i++) if (attr >> i & 1) {
		float d = -(x * light[i].x + y * light[i].y + z * light[i].z), h = -(x * light[i].hx + y * light[i].hy + z * light[i].hz); if (d < 0) d = 0; if (h < 0) h = 0; h *= h; if (h > 1) h = 1; if (shine) h = shines[(int)(h * 127)] * (1 / 255.f);
		r += light[i].r * (spe[0] * h + dif[0] * d + amb[0]); g += light[i].g * (spe[1] * h + dif[1] * d + amb[1]); b += light[i].b * (spe[2] * h + dif[2] * d + amb[2]); }
	cr = r > 255 ? 255 : r; cg = g > 255 ? 255 : g; cb = b > 255 ? 255 : b;
}
static int box(const u32 *p) {
	float x = (s16)p[0] * F12, y = (s16)(p[0] >> 16) * F12, z = (s16)p[1] * F12, w = (s16)(p[1] >> 16) * F12, h = (s16)p[2] * F12, d = (s16)(p[2] >> 16) * F12; int all = 63; if (clip_old) clip_set();
	for (int i = 0; i < 8; i++) { Vert v = { x + (i & 1 ? w : 0), y + (i & 2 ? h : 0), z + (i & 4 ? d : 0), 1 }; XFORM(v.x, v.y, v.z, v.w); all &= code_of(&v); } return !all;
}
static const u8 params[128] = { [0x10] = 1, 0, 1, 1, 1, 0, 16, 12, 16, 12, 9, 3, 3, [0x20] = 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, [0x30] = 1, 1, 1, 1, 32, [0x40] = 1, 0, [0x50] = 1, [0x60] = 1, [0x70] = 3, 2, 1 };
/* the first command of a list: only now what was kept of the one before may go */
static void first(void) { quiet = 0; if (blind) { rec_n = rec_left = rec_rgb = rec_over = 0; state_(0); } }
static inline void rec_room(u32 n) { if (rec_n + n + 1 > REC_MAX) { SETTLE(); if (rec_rgb) blind_rgb = REC[rec_rgb] | 1u << 31; rec_rgb = rec_n = 0; rec_over = 1; } }
static void command(int c, const u32 *p) {
	stats.gxcmds++; if (quiet) first();
	if (blind && c != 0x50) { const int n = c & 0x80 ? 0 : params[c]; if (rec_left) rec_left = 0, rec_over = 1; rec_room(n); { u32 *r = REC + rec_n; rec_n += n + 1; *r++ = c; for (int i = 0; i < n; i++) r[i] = p[i]; }
		if (mode == 1 || mode == 2) switch (c) {
		case 0x12: sp = (sp - ((s32)(p[0] << 26) >> 26)) & 63; wait_slot = sp & 31; wait_mul = 0; clip_old |= 1; return;
		case 0x14: wait_slot = p[0] & 31; wait_mul = 0; clip_old |= 1; return;
		case 0x19: if (wait_mul) settle(); wait_mul = rec_n - 12; wait_mode = mode; clip_old |= 1; return;
		case 0x11: case 0x13: case 0x15: case 0x16: case 0x17: case 0x18: case 0x1A: case 0x1B: case 0x1C: SETTLE(); }
		if (c == 0x32 || c >= 0x70) SETTLE(); }
	switch (c) {
	case 0x10: mode = p[0] & 3; break;
	case 0x11: if (mode == 0) memcpy(proj_s, proj, 64); else if (mode == 3) memcpy(tex_s, texm, 64); else { memcpy(pos_s[sp & 31], pos, 64); memcpy(vec_s[sp & 31], vec, 64); sp = (sp + 1) & 63; } break;
	case 0x12: if (mode == 0) memcpy(proj, proj_s, 64); else if (mode == 3) memcpy(texm, tex_s, 64); else { sp = (sp - ((s32)(p[0] << 26) >> 26)) & 63; memcpy(pos, pos_s[sp & 31], 64); memcpy(vec, vec_s[sp & 31], 64); } clip_old |= 1; break;
	case 0x13: if (mode == 0) memcpy(proj_s, proj, 64); else if (mode == 3) memcpy(tex_s, texm, 64); else { memcpy(pos_s[p[0] & 31], pos, 64); memcpy(vec_s[p[0] & 31], vec, 64); } break;
	case 0x14: if (mode == 0) memcpy(proj, proj_s, 64); else if (mode == 3) memcpy(texm, tex_s, 64); else { memcpy(pos, pos_s[p[0] & 31], 64); memcpy(vec, vec_s[p[0] & 31], 64); } clip_old |= 1; break;
	case 0x15: set(one); break;
	case 0x16: case 0x18: { Mat m; for (int i = 0; i < 16; i++) m[i] = FX(p[i]); if (c == 0x16) set(m); else times(m); break; }
	case 0x17: case 0x19: { Mat m; for (int i = 0; i < 4; i++) { for (int k = 0; k < 3; k++) m[i * 4 + k] = FX(p[i * 3 + k]); m[i * 4 + 3] = i == 3; } if (c == 0x17) set(m); else times(m); break; }
	case 0x1A: { Mat m; for (int i = 0; i < 4; i++) { for (int k = 0; k < 3; k++) m[i * 4 + k] = i < 3 ? FX(p[i * 3 + k]) : 0; m[i * 4 + 3] = i == 3; } times(m); break; }
	case 0x1B: { float *m = mode == 0 ? proj : mode == 3 ? texm : pos; for (int i = 0; i < 3; i++) { float f = FX(p[i]); for (int k = 0; k < 4; k++) m[i * 4 + k] *= f; } clip_old |= 1; break; }      /* not for the directions */
	case 0x1C: { float x = FX(p[0]), y = FX(p[1]), z = FX(p[2]); for (int j = mode == 2 ? 2 : 1; j; j--) { float *m = mode == 0 ? proj : mode == 3 ? texm : j == 2 ? vec : pos; for (int k = 0; k < 4; k++) m[12 + k] += x * m[k] + y * m[4 + k] + z * m[8 + k]; } clip_old |= 1; break; }
	case 0x20: { blind_rgb = rec_rgb = 0; float o[3]; rgb5(o, p[0]); cr = o[0]; cg = o[1]; cb = o[2]; break; }
	case 0x21: if (!blind) normal(p[0]); break;
	case 0x22: if (blind) break; ru = (s16)p[0] / 16.f; rv = (s16)(p[0] >> 16) / 16.f; if (texpar >> 30 == 1) { tu = ru * texm[0] + rv * texm[4] + (texm[8] + texm[12]) / 16; tv = ru * texm[1] + rv * texm[5] + (texm[9] + texm[13]) / 16; } else tu = ru, tv = rv; break;
	case 0x23: vx = (s16)p[0] * F12; vy = (s16)(p[0] >> 16) * F12; vz = (s16)p[1] * F12; corner(); break;
	case 0x24: vx = s10(p[0]) * 8; vy = s10(p[0] >> 10) * 8; vz = s10(p[0] >> 20) * 8; corner(); break;
	case 0x25: vx = (s16)p[0] * F12; vy = (s16)(p[0] >> 16) * F12; corner(); break;
	case 0x26: vx = (s16)p[0] * F12; vz = (s16)(p[0] >> 16) * F12; corner(); break;
	case 0x27: vy = (s16)p[0] * F12; vz = (s16)(p[0] >> 16) * F12; corner(); break;
	case 0x28: vx += s10(p[0]) / 8; vy += s10(p[0] >> 10) / 8; vz += s10(p[0] >> 20) / 8; corner(); break;
	case 0x29: attr_next = p[0]; break; case 0x2A: texpar = p[0]; break; case 0x2B: pltt = p[0] & 0x1FFF; break;
	case 0x30: rgb5(dif, p[0]); rgb5(amb, p[0] >> 16); if (p[0] & 0x8000) { cr = dif[0]; cg = dif[1]; cb = dif[2]; } for (int i = 0; i < 3; i++) dif[i] *= 1 / 255.f, amb[i] *= 1 / 255.f; break;
	case 0x31: rgb5(spe, p[0]); rgb5(emi, p[0] >> 16); shine = p[0] >> 15 & 1; for (int i = 0; i < 3; i++) spe[i] *= 1 / 255.f; break;
	case 0x32: { int i = p[0] >> 30; float x = s10(p[0]), y = s10(p[0] >> 10), z = s10(p[0] >> 20), a = x * vec[0] + y * vec[4] + z * vec[8], b = x * vec[1] + y * vec[5] + z * vec[9], d = x * vec[2] + y * vec[6] + z * vec[10]; light[i].x = a; light[i].y = b; light[i].z = d; d -= 1; float k = a * a + b * b + d * d; k = k > 1e-6f ? 1 / sqrtf(k) : 0; light[i].hx = a * k; light[i].hy = b * k; light[i].hz = d * k; break; }
	case 0x33: { int i = p[0] >> 30; float o[3]; rgb5(o, p[0]); light[i].r = o[0]; light[i].g = o[1]; light[i].b = o[2]; break; }
	case 0x34: memcpy(shines, p, 128); break;
	case 0x40: prim = p[0] & 3; nlast = odd = 0; attr = attr_next; break; case 0x41: break;
	case 0x50: if (pending) { int to = line < 192 ? 192 - line : LINES - line + 192; arm9.left -= to * LINE_CYCLES * 2; } pending = 1; swap_bits = p[0]; grow = grow; prim = -1; clip_old |= 3; break;
	case 0x60: { int x1 = p[0] & 255, y1 = p[0] >> 8 & 255, x2 = p[0] >> 16 & 255, y2 = p[0] >> 24; view_w = (x2 - x1 + 1) * .5f; view_h = (y2 - y1 + 1) * .5f; view_x = x1 + view_w; view_y = 192 - y1 - view_h; break; }
	case 0x70: boxed = box(p); break;
	case 0x71: { vx = (s16)p[0] * F12; vy = (s16)(p[0] >> 16) * F12; vz = (s16)p[1] * F12; if (clip_old) clip_set(); float a = vx, b = vy, d = vz, e = 1; XFORM(a, b, d, e); result[0] = (s32)(a * 4096); result[1] = (s32)(b * 4096); result[2] = (s32)(d * 4096); result[3] = (s32)(e * 4096); break; }
	case 0x72: { float x = s10(p[0]), y = s10(p[0] >> 10), z = s10(p[0] >> 20); s16 *o = (s16 *)vresult; for (int k = 0; k < 3; k++) o[k] = (s16)((x * vec[k] + y * vec[4 + k] + z * vec[8 + k]) * 4096); break; }
	}
}
/* commands come four in a word, followed by what they need; what comes after the end of a picture waits for the next one */
static u32 words[32], packed; static int have, want_; static struct { u32 *w; int n, room; } later; static u32 later_buf[16384];
static void feed(u32 v) {
	if (!packed) { packed = v; have = 0; if (!v) return; } else { words[have++] = v; if (have < params[packed & 127]) return; command(packed & 255, words); packed >>= 8; have = 0; }
	while (packed && (packed & 0x80 || !params[packed & 127])) { if (packed & 255) command(packed & 255, words); packed >>= 8; }
}
void gx_fifo(const u32 *p, u32 n) {
	(void)want_; while (n) { if (pending) { if (later.n + (int)n > 16384) { later.n = 0; packed = 0; return; } memcpy(later_buf + later.n, p, n * 4); later.n += n; return; }
		if (blind) {
			if (rec_left) { u32 k = rec_left < n ? rec_left : n; rec_left -= k; n -= k; u32 *r = REC + rec_n; rec_n += k; while (k--) *r++ = *p++; continue; }
			const u32 v = *p; if (!packed && v) {       /* only what need not be looked at? */
				if (quiet) first(); u32 k = 0, rgb = 0, mul_ = 0, w = v; int slot = -1; const int m12 = mode == 1 || mode == 2;
				do {
					const u32 c = w & 255;
					if (c - 0x20 <= 8) { if (c == 0x20) rgb = k + 1; }
					else if (c == 0x40) attr = attr_next; else if (c == 0x14 && m12 && k + 1 < n) slot = p[k + 1] & 31, mul_ = 0; else if (c == 0x19 && m12 && !mul_) mul_ = k + 1; else if (c && c != 0x41) break;
					k += params[c]; w >>= 8; } while (w);
				if (!w && k) {
					rec_room(k); if (slot >= 0) wait_slot = slot, wait_mul = 0, clip_old |= 1; if (mul_) { if (wait_mul) settle(); wait_mul = rec_n + mul_; wait_mode = mode; clip_old |= 1; }
					if (rgb) rec_rgb = rec_n + rgb; REC[rec_n++] = v; rec_left = k; p++; n--; continue; } } }
		if (packed && !have && params[packed & 127] <= n && !(packed & 0x80)) { int c = packed & 255, k = params[c];
			command(c, p); p += k; n -= k; packed >>= 8; bare: while (packed && (packed & 0x80 || !params[packed & 127])) { if (packed & 255) command(packed & 255, words); packed >>= 8; } continue; }
		if (packed) { int k = params[packed & 127] - have; if (k > (int)n) k = n; n -= k; u32 *w = words + have; have += k; while (k--) *w++ = *p++; if (have == params[packed & 127]) { command(packed & 255, words); have = 0; packed >>= 8; goto bare; } continue; }
		feed(*p++); n--; }
}
static u32 dwords[32]; static int dcmd, dhave;
static struct { u32 c, n, p[32]; } wait_[64]; static int waits;
static void direct(int c, const u32 *p) { if (pending && c != 0x50) { if (waits < 64) { wait_[waits].c = c; memcpy(wait_[waits].p, p, params[c] * 4); waits++; return; } int to = line < 192 ? 192 - line : LINES - line + 192; arm9.left -= to * LINE_CYCLES * 2; waits = 0; } command(c, p); }
void gx_write(u32 a, u32 v) {
	if (a >= 0x400 && a < 0x440) { gx_fifo(&v, 1); return; }
	if (a >= 0x440 && a < 0x600) { int c = (a - 0x400) >> 2; if (!params[c]) { direct(c, &v); return; } if (c != dcmd) { dcmd = c; dhave = 0; } dwords[dhave++] = v; if (dhave == params[c]) { dhave = 0; direct(c, dwords); } return; }
	if (a == 0x600) { if (v & 0x8000) { overflow_ = 0; sp = 0; } io9[0x603] = v >> 24; return; }
	if (a == 0x060) { reg.cnt = v; return; } if (a == 0x350) reg.clear = v; else if (a == 0x354) reg.cdepth = v; else if (a == 0x358) reg.fogcol = v; else if (a == 0x35C) reg.fogoff = v & 0x7FFF; else if (a >= 0x360 && a < 0x380) R32(reg.fog + a - 0x360) = v; else if (a >= 0x380 && a < 0x3C0) R32((u8 *)reg.toon + a - 0x380) = v; else if (a >= 0x330 && a < 0x340) R32((u8 *)reg.edge + a - 0x330) = v;
}
u32 gx_read(u32 a) {
	if (a == 0x600) return boxed << 1 | (sp & 31) << 8 | 1u << 25 | 1u << 26 | (pending ? 1u << 27 : 0) | (u32)(io9[0x603] & 0xC0) << 24;
	if (a == 0x604) { struct List *l = &lists[grow]; return l->nq | l->np << 16; }
	if (a >= 0x620 && a < 0x630) return result[(a - 0x620) >> 2]; if (a >= 0x630 && a < 0x638) return vresult[(a - 0x630) >> 2];
	if (a >= 0x640 && a < 0x6A4) SETTLE();
	if (a >= 0x640 && a < 0x680) { if (clip_old) clip_set(); return (s32)(clip[(a - 0x640) >> 2] * 4096); }
	if (a >= 0x680 && a < 0x6A4) { int i = (a - 0x680) >> 2; return (s32)(vec[i / 3 * 4 + i % 3] * 4096); }
	if (a == 0x320) return 46; return 0;
}
void gx_swap(void) {                                /* the lower edge of the picture was reached */
	since++; static __typeof__(reg) reg_kept; static u32 again[16384];
	if (!pending) {
		if (!blind_done || !quiet || since < lasted + 3) return;      /* nothing more came: now for real */
		blind_done = 0; u32 *again = malloc(rec_n * 4 + 4); if (!again) return; memcpy(again, REC, rec_n * 4); blind = 0; state_(1); struct List *l = &lists[grow]; l->np = l->nq = 0; l->top = 0; const u32 pk = packed; const int hv = have; u32 wk[32]; memcpy(wk, words, sizeof wk); packed = have = 0; gx_fifo(again, rec_n); free(again); packed = pk; have = hv; memcpy(words, wk, sizeof wk);
		shown = reg_kept; grow ^= 1; l = &lists[grow]; l->np = l->nq = 0; l->top = 0; quiet = 1; return; }
	SETTLE(); pending = 0; reg.cnt = IO9(0x60); lasted = since < 8 ? since : 8; since = 0; blind_done = 0;
	if (blind) { reg_kept = reg; long_ = rec_over ? 60 : 0; if (rec_rgb) blind_rgb = REC[rec_rgb] | 1u << 31; rec_rgb = 0; blind_done = !long_; } else { gx_any = 1; shown = reg; grow ^= 1; if (long_) long_--; }
	struct List *l = &lists[grow]; l->np = l->nq = 0; l->top = 0;
	/* the next one is seen from lasted + 1 to 2 * lasted pictures from now; one is shown in gx_ahead, and then every gx_every-th; the gx_before ones before it are taken for it */
	if (blind_rgb) { float o[3]; rgb5(o, blind_rgb); cr = o[0]; cg = o[1]; cb = o[2]; blind_rgb = 0; }
	blind = 0; if (gx_ahead && gx_any && !long_) { blind = 1; for (int i = lasted + 1; i <= lasted * 2; i++) { int k = (i - gx_ahead) % gx_every; if (k < 0) k += gx_every; if (!k || k >= gx_every - gx_before) blind = 0; } }
	quiet = 1;
	int n = later.n; memcpy(again, later_buf, n * 4); later.n = 0; int w = waits; waits = 0; for (int i = 0; i < w; i++) command(wait_[i].c, wait_[i].p); if (n) gx_fifo(again, n);
}
void gx_reset(void) {
	wait_slot = -1; wait_mul = rec_left = 0;
	memcpy(proj, one, 64); memcpy(pos, one, 64); memcpy(vec, one, 64); memcpy(texm, one, 64); clip_old = 3; mode = sp = 0; for (int i = 0; i < 2; i++) lists[i].np = lists[i].nq = 0; grow = pending = gx_any = 0; packed = 0; have = dhave = dcmd = later.n = waits = 0; blind = blind_done = long_ = since = 0; lasted = 1; gx_ahead = 0; prim = -1; memset(&reg, 0, sizeof reg); shown = reg; attr = attr_next = 0x1F00C0; texpar = pltt = 0;
}

/* ---- textures */
#define TEXS 320
static struct Tex { u32 key, pal, built, used, pages; s16 t; u8 kind, soft; } texs[TEXS]; static u16 tex_hash[256], tex_next[TEXS + 1]; static u32 when;
static const u8 *tpage(u32 a) { static const u8 none[0x4000]; int k = v_tex[a >> 14 & 31]; return (k < 0 ? none : vram + k * 0x4000) + (a & 0x3FFF); }
static u32 tgen(u32 a, u32 n) { u32 g = 0; for (u32 k = a & ~1023u; k < a + n; k += 1024) { int p = v_tex[k >> 14 & 31]; if (p >= 0) { u32 v = vram_gen[p * 16 + (k >> 10 & 15)]; if (v > g) g = v; } } return g; }
static u16 tpal(u32 a) { int k = v_texpal[a >> 14 & 7]; return k < 0 ? 0 : R16(vram + k * 0x4000 + (a & 0x3FFE)); }
static u32 pgen(u32 a, u32 n) { u32 g = 0; for (u32 k = a & ~1023u; k < a + n; k += 1024) { int p = v_texpal[k >> 14 & 7]; if (p >= 0) { u32 v = vram_gen[p * 16 + (k >> 10 & 15)]; if (v > g) g = v; } } return g; }
static u16 mix(u32 a, u32 b, int p, int q, int s) { u32 r = 0; for (int i = 0; i < 15; i += 5) r |= ((a >> i & 31) * p + (b >> i & 31) * q >> s) << i; return r; }
static void rehash(void) { memset(tex_hash, 0, sizeof tex_hash); for (int i = 0; i < TEXS; i++) if (texs[i].used) { int h = (texs[i].key ^ texs[i].pal << 5) * 2654435761u >> 24; tex_next[i + 1] = tex_hash[h]; tex_hash[h] = i + 1; } }
static struct Tex *texture(u32 par, u32 pal) {
	int f = par >> 26 & 7, lw = (par >> 20 & 7) + 3, lh = (par >> 23 & 7) + 3, w = 1 << lw, h = 1 << lh; u32 at = (par & 0xFFFF) << 3; par &= 0x3FF0FFFF; if (!f) return NULL; if (f == 7) pal = 0; u32 pa = pal << (f == 2 ? 3 : 4);
	static const u8 bits[8] = { 0, 8, 2, 4, 8, 2, 8, 16 }; static const u16 pals[8] = { 0, 64, 8, 32, 512, 0, 16, 0 }; u32 size = w * h * bits[f] / 8; int hh = (par ^ pal << 5) * 2654435761u >> 24; struct Tex *t = NULL;
	for (int i = tex_hash[hh]; i; i = tex_next[i]) if (texs[i - 1].key == par && texs[i - 1].pal == pal) { t = &texs[i - 1]; break; }
	u32 pages = 0; for (u32 k = at >> 14; k <= (at + size - 1) >> 14; k++) pages = pages * 33 + (u8)v_tex[k & 31]; pages = pages * 33 + (u8)v_texpal[pa >> 14 & 7]; u32 ex = f == 5 ? 0x20000 + ((at & 0x1FFFF) >> 1) : 0;
	if (t) { if (t->used == when) return t; t->used = when; u32 g = tgen(at, size), g2 = f == 5 ? pgen(pa, 2048) : pals[f] ? pgen(pa, pals[f]) : 0; if (g2 > g) g = g2; if (f == 5 && (g2 = tgen(ex, size / 2)) > g) g = g2; if (g <= t->built && pages == t->pages) return t; }
	int fmt = f == 1 || f == 6 ? T_4444 : T_1555;
	if (!t) {
		for (int i = 0; i < TEXS; i++) { if (!texs[i].used) { t = &texs[i]; break; } if (!t || texs[i].used < t->used) t = &texs[i]; } if (t->used == when) return NULL; if (t->used) { tex_free(t->t); t->used = 0; }
		t->t = tex_new(w, h, fmt); if (t->t < 0) { for (int i = 0; i < TEXS; i++) if (texs[i].used && texs[i].used < when) { tex_free(texs[i].t); texs[i].used = 0; } t->t = tex_new(w, h, fmt); }
		if (t->t < 0) { t->used = 0; rehash(); return NULL; } t->key = par; t->pal = pal; t->used = when; rehash(); }
	t->built = vram_time; t->pages = pages; t->soft = f == 1 || f == 6; int clear = 0, zero = par >> 29 & 1; u16 c[256]; stats.texs++; stats.texbytes += w * h * 2;
	if (pals[f]) { int n = pals[f] / 2; for (int i = 0; i < n; i++) { u16 v = swap_rb(tpal(pa + i * 2)); if (fmt == T_4444) v = (v >> 11 & 15) << 8 | (v >> 6 & 15) << 4 | (v >> 1 & 15); else v |= 0x8000; c[i] = v; } if (zero && fmt == T_1555) c[0] = 0; }
	u16 d[64] __attribute__((aligned(32)));
	for (int y = 0; y < h; y += 8) for (int x = 0; x < w; x += 8) {
		if (f == 5) for (int k = 0; k < 4; k++) {
			u32 n = (y / 4 + (k >> 1)) * (w / 4) + x / 4 + (k & 1), b = R32(tpage(at + n * 4)), m = R16(tpage(ex + n * 2)), p = pa + (m & 0x3FFF) * 4; u16 q[4]; q[0] = tpal(p); q[1] = tpal(p + 2);
			switch (m >> 14) { case 0: q[2] = tpal(p + 4); q[3] = 0; break; case 1: q[2] = mix(q[0], q[1], 1, 1, 1); q[3] = 0; break; case 2: q[2] = tpal(p + 4); q[3] = tpal(p + 6); break; default: q[2] = mix(q[0], q[1], 5, 3, 3); q[3] = mix(q[0], q[1], 3, 5, 3); }
			for (int i = 0; i < 4; i++) q[i] = swap_rb(q[i] | 0x8000); if (m >> 14 < 2) q[3] = 0; for (int i = 0; i < 16; i++, b >>= 2) { u16 v = q[b & 3]; if (!v) clear = 1; d[TW((k & 1) * 4 + (i & 3), (k >> 1) * 4 + (i >> 2))] = v; } }
		else for (int i = 0; i < 8; i++) {
			const u8 *s = tpage(at + (((y + i) * w + x) * bits[f] >> 3)); for (int k = 0; k < 8; k++) { u32 v; switch (f) {
				case 1: v = s[k]; v = c[v & 31] | ((v >> 5) * 15 / 7) << 12; break; case 2: v = c[s[k >> 2] >> (k & 3) * 2 & 3]; break; case 3: v = c[s[k >> 1] >> (k & 1) * 4 & 15]; break; case 4: v = c[s[k]]; break; case 6: v = s[k]; v = c[v & 7] | (v >> 4) << 12; break; default: v = swap_rb(((const u16 *)s)[k]); }
				if (!(v & 0x8000)) clear = 1; d[TW(k, i)] = v; } }
		tex_tile16(t->t, x / 8, y / 8, d);
	}
	tex_done(); t->kind = clear; return t;
}

/* ---- the picture: out of the other list */
static int density(float z, const struct List *l) {
	float d = reg.cnt >> 0 & 0 ? 0 : swap_bits & 2 ? 1 / z * 4096 / 512 : (l->a + l->b * z + 1) * 16384; int o = shown.fogoff, s = shown.cnt >> 8 & 15; float k = (d - o) / (float)(0x400 >> s); if (k <= 0) return shown.fog[0] & 127; if (k >= 32) return shown.fog[31] & 127; int i = k; float f = k - i; int a = i ? shown.fog[i - 1] & 127 : shown.fog[0] & 127, b = shown.fog[i] & 127; return a + (b - a) * f;
}
u32 gx_mul = 0xFFFFFFFF, gx_add;
void gx_draw(const struct Place *p, float x0, float y0, float x1, float y1, float shift, float zbase) {
	if (!gx_any || !(IO9(0x304) & 4)) return; const struct List *l = &lists[!grow]; when = vram_time + 1; Look k; memset(&k, 0, sizeof k); int full = x0 <= 0 && y0 <= 0 && x1 >= 256 && y1 >= 192; float s = p->s, scale = 1e2f / (l->top > 0 ? l->top : 1);
	u32 ca = shown.clear >> 16 & 31; if (ca) { u32 c = shown.clear; k.tex = -1; k.list = ca == 31 ? L_CUT : L_BLEND; k.src = ca == 31 ? B_ONE : B_ALPHA; k.dst = ca == 31 ? B_ZERO : B_REST; k.write = 1; k.depth = F_NEAR_OR_SAME; draw_look(&k); Corner *o = draw_room(4); u32 v = (ca * 255 / 31) << 24 | (c & 31) * 255 / 31 << 16 | (c >> 5 & 31) * 255 / 31 << 8 | (c >> 10 & 31) * 255 / 31; for (int i = 0; i < 4; i++) o[i] = (Corner){ i == 3 ? END : VERTEX, p->x + (i & 1 ? x1 : x0) * s, p->y + (i & 2 ? y1 : y0) * s, zbase, 0, 0, v, 0 }; draw_done(4); }
	u32 lt = ~0u, lp = 0, la = ~0u; struct Tex *t = NULL; float iw = 0, ih = 0; int tooned = 0; u32 alpha = 0xFF000000; int fog = 0;
	for (int i = 0; i < l->nq; i++) {
		const Poly *q = &l->q[i]; const Point *v = &l->p[q->first]; int n = q->n;
		if (q->tex != lt || q->pal != lp || q->attr != la) {
			lt = q->tex; lp = q->pal; la = q->attr; t = shown.cnt & 1 ? texture(q->tex, q->pal) : NULL; int a = q->attr >> 16 & 31, m = q->attr >> 4 & 3; if (!a) a = 31; alpha = (u32)(a * 255 / 31) << 24; fog = (q->attr >> 15 & 1) && (shown.cnt >> 7 & 1);
			memset(&k, 0, sizeof k); k.tex = t ? t->t : -1; k.smooth = smooth_all; k.texalpha = 1; k.decal = m == 1 && t; k.fog = fog; if (t) { iw = 1.f / (8 << (lt >> 20 & 7)); ih = 1.f / (8 << (lt >> 23 & 7)); k.clamp_u = !(lt >> 16 & 1); k.clamp_v = !(lt >> 17 & 1); k.flip_u = !k.clamp_u && lt >> 18 & 1; k.flip_v = !k.clamp_v && lt >> 19 & 1; }
			if (a < 31 || (t && t->soft && m != 1)) { k.list = L_BLEND; k.src = B_ALPHA; k.dst = B_REST; k.write = q->attr >> 11 & 1; } else { k.list = L_CUT; k.src = B_ONE; k.write = 1; } k.depth = F_NEAR_OR_SAME;
			tooned = m == 2; if (tooned && shown.cnt & 2) k.offset = 1; if (gx_add) k.offset = 1; draw_look(&k); }
		Point cutp[2][14]; if (!full) { int b = 0; memcpy(cutp[0], v, n * sizeof *v); const float lim[4] = { x0 - shift, x1 - shift, y0, y1 }; for (int e = 0; e < 4 && n > 2; e++) { int m = 0; const Point *in = cutp[b]; Point *o = cutp[!b]; for (int j = 0; j < n; j++) { const Point *c = &in[j], *d = &in[j + 1 == n ? 0 : j + 1]; float f = (&c->x)[e >> 1] - lim[e], g = (&d->x)[e >> 1] - lim[e]; if (e & 1) f = -f, g = -g; if (f >= 0) o[m++] = *c; if ((f >= 0) != (g >= 0)) { float h = f / (f - g), z = c->z + (d->z - c->z) * h, w = h * d->z / z; o[m] = *c; o[m].x = c->x + (d->x - c->x) * h; o[m].y = c->y + (d->y - c->y) * h; o[m].z = z; o[m].u = c->u + (d->u - c->u) * w; o[m++].v = c->v + (d->v - c->v) * w; } } n = m; b = !b; } v = cutp[b]; if (n < 3) continue; }
		if (!(la >> 16 & 31)) {                         /* no alpha: only its edges, each as a thin strip */
			for (int j = 0; j < n; j++) { const Point *f = &v[j], *g = &v[j + 1 == n ? 0 : j + 1]; float dx = g->x - f->x, dy = g->y - f->y; int flat = fabsf(dx) > fabsf(dy); Corner *c = draw_room(4); if (!c) return;
				for (int h = 0; h < 4; h++) { const Point *w = h & 2 ? g : f; float o = h & 1 ? .5f : -.5f; c[h] = (Corner){ h == 3 ? END : VERTEX, p->x + (w->x + shift + (flat ? 0 : o)) * s, p->y + (w->y + (flat ? o : 0)) * s, w->z * scale, w->u * iw, w->v * ih, 0xFF000000 | w->rgb, gx_add }; } draw_done(4); }
			continue; }
		Corner *c = draw_room(n); int a = 1, b = n - 1; if (!c) return;
		for (int j = 0; j < n; j++) { const Point *f = j ? j & 1 ? &v[a++] : &v[b--] : v; c[j].flags = j == n - 1 ? END : VERTEX; c[j].x = p->x + (f->x + shift) * s; c[j].y = p->y + f->y * s; c[j].z = f->z * scale; c[j].u = f->u * iw; c[j].v = f->v * ih; u32 rgb = f->rgb, add = gx_add;
			if (tooned) { u16 h = shown.toon[rgb >> 19 & 31]; u32 w = (h & 31) * 255 / 31 << 16 | (h >> 5 & 31) * 255 / 31 << 8 | (h >> 10 & 31) * 255 / 31; if (shown.cnt & 2) { add = w; rgb = (rgb >> 16 & 255) * 0x10101; } else rgb = w; }
			if (gx_mul != 0xFFFFFFFF) { u32 w = gx_mul & 255; rgb = ((rgb & 0xFF00FF) * w >> 8 & 0xFF00FF) | ((rgb & 0xFF00) * w >> 8 & 0xFF00); }
			if (fog) add |= (u32)density(f->z, l) * 2 << 24; c[j].argb = alpha | rgb; c[j].oargb = add; }
		draw_done(n); stats.tris2d += 0;
	}
	{ u32 c = shown.fogcol; static u8 none[1]; draw_fog(none, (c & 31) * 255 / 31 << 16 | (c >> 5 & 31) * 255 / 31 << 8 | (c >> 10 & 31) * 255 / 31, 0, 1); }
}
