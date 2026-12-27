/* see boxes.h. (c) 2026 Pascal Papara, GPL v3 */
#include "sim.h"
#include "boxes.h"

struct Wall { float a[2], b[2], z0, z1; };
static Wall *walls;
static int nwall, room;
static float low[2], high[2];           // around all walls

void boxNoWalls(void)
{
	free(walls);
	walls = NULL;
	nwall = room = 0;
}

void boxWall(float x0, float y0, float x1, float y1, float z0, float z1)
{
	if (nwall == room) {
		room += 64;
		walls = (Wall *)realloc(walls, room * sizeof(Wall));
	}
	if (!nwall) {
		low[0] = low[1] = 1e30f;
		high[0] = high[1] = -1e30f;
	}
	Wall w = { { x0, y0 }, { x1, y1 }, z0, z1 };
	walls[nwall++] = w;
	low[0] = MIN(low[0], MIN(x0, x1)); high[0] = MAX(high[0], MAX(x0, x1));
	low[1] = MIN(low[1], MIN(y0, y1)); high[1] = MAX(high[1], MAX(y0, y1));
}

struct Box { float m[2], u[2], v[2], hx, hy, r, z0, z1; };   // middle, directions, half sizes

static void box_of(const tCarElt *c, Box *b)
{
	const sgMat4 &p = c->pub.posMat;
	float l = 1 / sqrtf(p[0][0] * p[0][0] + p[0][1] * p[0][1]);
	b->m[0] = p[3][0]; b->m[1] = p[3][1];
	b->u[0] = p[0][0] * l; b->u[1] = p[0][1] * l;
	b->v[0] = -b->u[1]; b->v[1] = b->u[0];
	b->hx = c->_dimension_x * 0.5f; b->hy = c->_dimension_y * 0.5f;
	b->r = sqrtf(b->hx * b->hx + b->hy * b->hy);
	b->z0 = p[3][2] - c->_dimension_z * 0.5f; b->z1 = b->z0 + c->_dimension_z;
}

static inline float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1]; }
static void local(const Box *b, const float *p, float *o)
{
	float d[2] = { p[0] - b->m[0], p[1] - b->m[1] };
	o[0] = dot(d, b->u); o[1] = dot(d, b->v); o[2] = 0;
}
static void corner(const Box *b, int i, float *p)
{
	float x = i & 1 ? b->hx : -b->hx, y = i & 2 ? b->hy : -b->hy;
	p[0] = b->m[0] + b->u[0] * x + b->v[0] * y;
	p[1] = b->m[1] + b->u[1] * x + b->v[1] * y;
}

/* the direction in which they overlap least; n: from b to a. 0: apart */
static float overlap(const Box *a, const Box *b, float *n)
{
	const float d[2] = { a->m[0] - b->m[0], a->m[1] - b->m[1] };
	const float *axis[4] = { a->u, a->v, b->u, b->v };
	float least = 1e30f;
	for (int i = 0; i < 4; i++) {
		const float *x = axis[i];
		float at = dot(d, x);
		float deep = a->hx * fabsf(dot(a->u, x)) + a->hy * fabsf(dot(a->v, x)) + b->hx * fabsf(dot(b->u, x)) + b->hy * fabsf(dot(b->v, x)) - fabsf(at);
		if (deep <= 0) return 0;
		if (deep < least) {
			least = deep;
			float s = at < 0 ? -1 : 1;
			n[0] = x[0] * s; n[1] = x[1] * s;
		}
	}
	return least;
}

static void cars_at(const Box *a, const Box *b, float deep, const float *n, DtCollData *d)
{
	float p[2] = { 0, 0 }, c[2], o[3];
	int many = 0;
	for (int i = 0; i < 8; i++) {           // corners of one in the other
		corner(i < 4 ? a : b, i & 3, c);
		const Box *in = i < 4 ? b : a;
		local(in, c, o);
		if (fabsf(o[0]) <= in->hx + 0.01f && fabsf(o[1]) <= in->hy + 0.01f) { p[0] += c[0]; p[1] += c[1]; many++; }
	}
	if (many) { p[0] /= many; p[1] /= many; }
	else { p[0] = (a->m[0] + b->m[0]) * 0.5f; p[1] = (a->m[1] + b->m[1]) * 0.5f; }
	local(a, p, d->point1);
	local(b, p, d->point2);
	d->normal[0] = n[0] * deep; d->normal[1] = n[1] * deep; d->normal[2] = 0;
}

void boxTest(tSituation *s, tCar *cars, tBoxResponse cars_touch, tBoxResponse wall_touch)
{
	enum { MOST = 32 };
	Box box[MOST];
	tCar *of[MOST];
	int n = 0;
	const int NO_SIMU = RM_CAR_STATE_NO_SIMU & ~RM_CAR_STATE_PIT;
	for (int i = 0; i < s->_ncars && n < MOST; i++) {
		tCar *c = &cars[s->cars[i]->index];
		if (!c->shape || (s->cars[i]->_state & NO_SIMU)) continue;
		box_of(c->carElt, &box[n]);
		of[n++] = c;
	}
	DtCollData d;
	float dir[2];
	for (int i = 0; i < n; i++) {
		for (int j = i + 1; j < n; j++) {
			float dx = box[i].m[0] - box[j].m[0], dy = box[i].m[1] - box[j].m[1], r = box[i].r + box[j].r;
			if (dx * dx + dy * dy > r * r || box[i].z0 > box[j].z1 || box[j].z0 > box[i].z1) continue;
			float deep = overlap(&box[i], &box[j], dir);
			if (deep <= 0) continue;
			cars_at(&box[i], &box[j], deep, dir, &d);
			cars_touch(NULL, of[i], of[j], &d);
		}
		const Box *b = &box[i];
		if (!nwall || b->m[0] < low[0] - b->r || b->m[0] > high[0] + b->r || b->m[1] < low[1] - b->r || b->m[1] > high[1] + b->r) continue;
		for (int k = 0; k < nwall; k++) {
			const Wall *w = &walls[k];
			float e[2] = { w->b[0] - w->a[0], w->b[1] - w->a[1] }, f[2] = { b->m[0] - w->a[0], b->m[1] - w->a[1] };
			float l = dot(e, e), t = l > 0 ? dot(e, f) / l : 0;
			t = t < 0 ? 0 : t > 1 ? 1 : t;
			float g[2] = { w->a[0] + e[0] * t - b->m[0], w->a[1] + e[1] * t - b->m[1] };
			if (l <= 1e-6f || dot(g, g) > b->r * b->r || b->z0 > w->z1 || b->z1 < w->z0) continue;
			l = sqrtf(l);
			Box line = { { w->a[0] + e[0] * 0.5f, w->a[1] + e[1] * 0.5f }, { e[0] / l, e[1] / l }, { -e[1] / l, e[0] / l }, l * 0.5f, 0.01f, 0, 0, 0 };
			float deep = overlap(b, &line, dir);
			if (deep <= 0) continue;
			cars_at(b, &line, deep, dir, &d);
			wall_touch(NULL, of[i], (DtObjectRef)w, &d);
		}
	}
}
