/* Our own driving model, fed with the numbers of a car's file, and our own rules. GPL v3 */
#include <stdlib.h>
#include <string.h>
#include "game.h"
#define APART static __attribute__((noinline))
Game g; Car cars[NCAR]; const TrackHead *track; const NodeRec *node; int nnode; float lap_len;
static const SegRec *segs; static const float *points; static const FaceRec *faces; static const uint16_t *first, *lists; static uint32_t dice = 77;
static float chance(void) { dice = dice * 1103515245 + 12345; return (float)(dice >> 16 & 1023) / 1023; }

/* a damaged file must not take the console down: everything that is followed later is looked at once here */
/* How hard a hit must be for a wreck, metres a second along the line of the hit. Watched in the original: 73 mph almost square into a guard rail costs
   speed (17 mph are left) but is no wreck, nor is 68 mph into the back of a bus; 86 mph is one. Against other racers and wrecks: our choice */
#define WALL_WRECK 28.0f
#define CIVIL_WRECK 14.0f
#define RIVAL_WRECK 22.0f
#define PILE_WRECK 9.0f
#define WALL_RUB .08f                                   /* share of the hit that also goes from the speed along the wall: 108 mph at a flat angle become 65, 78 mph steeply 30 */
int track_use(const void *file, uint32_t size) {
    const TrackHead *h = file; const char *f = file;
    if (size < sizeof *h || memcmp(h->magic, TRACK_MAGIC, 4) || h->size > size || h->nnode < 8 || !h->nseg || !h->nchunk) return -1;
    const uint32_t *o = &h->segs; for (int i = 0; i < 15; i++) if (o[i] > h->size || o[i] & 31 || (i && o[i] < o[i - 1])) return -1;
#define ROOM(a, b, type) ((h->b - h->a) / sizeof(type))
    if (h->nseg > ROOM(segs, nodes, SegRec) || h->nnode > ROOM(nodes, chunks, NodeRec) || h->nchunk > ROOM(chunks, batches, ChunkRec) || h->ntex > ROOM(textable, texdata, TexRec) || h->texbytes > h->sight - h->texdata || h->nbar > ROOM(bars, glows, float[12]) || h->nglow > (h->size - h->glows) / 12) return -1;
    const uint32_t wide = (h->nchunk + 31) / 32, table = (h->nnode + 1) / 2 * 4, left_ = h->bars - h->sight; if (!h->nplace || h->nplace > 32767 || h->nnode > 2048 || table > left_ || (left_ - table) / 4 / wide < h->nplace) return -1;
    for (uint32_t i = 0; i < h->nnode; i++) if (((const uint16_t *)(f + h->sight))[i] % 32768 >= h->nplace) return -1;
    const uint32_t nb = ROOM(batches, index, BatchRec), ni = ROOM(index, verts, uint16_t), nv = ROOM(verts, points, VertRec), np = ROOM(points, faces, float[3]), nf = ROOM(faces, first, FaceRec), n1 = ROOM(first, lists, uint16_t), nl = ROOM(lists, textable, uint16_t);
    const ChunkRec *c = (const void *)(f + h->chunks); const BatchRec *b = (const void *)(f + h->batches); const uint16_t *ix = (const void *)(f + h->index); const TexRec *t = (const void *)(f + h->textable);
    for (uint32_t i = 0; i < h->ntex; i++) if (t[i].at >= h->texbytes || t[i].kind > 1) return -1;
    for (uint32_t i = 0; i < h->nchunk; i++, c++) {
        if (c->far > 3 || c->nvert > CORNERS || c->vert > nv || c->nvert > nv - c->vert || c->batch > nb || c->nbatch > nb - c->batch) return -1;
        for (int k = 0; k < c->nbatch; k++) { const BatchRec *q = &b[c->batch + k]; if (q->tex >= h->ntex || t[q->tex].kind != c->kind || q->index > ni || q->n > ni - q->index || !q->n || !(ix[q->index + q->n - 1] & 0x8000)) return -1; for (int j = 0; j < q->n; j++) if ((ix[q->index + j] & 0x7fff) >= c->nvert) return -1; }
    }
    segs = (const void *)(f + h->segs); node = (const void *)(f + h->nodes); points = (const void *)(f + h->points); faces = (const void *)(f + h->faces); first = (const void *)(f + h->first); lists = (const void *)(f + h->lists);
    for (uint32_t i = 0; i < h->nseg; i++) {
        const SegRec *s = &segs[i]; const uint32_t cells = (uint32_t)s->nx * s->nz; if (s->point > np || s->npoint > np - s->point || s->face > nf || s->nface > nf - s->face || s->first > n1 || cells >= n1 - s->first || s->list > nl) return -1;
        const uint16_t *l = first + s->first; for (uint32_t k = 0; k < cells; k++) if (l[k] > l[k + 1]) return -1; if (l[cells] > nl - s->list) return -1;
        for (int k = 0; k < l[cells]; k++) if (lists[s->list + k] >= s->nface) return -1;
        for (uint32_t k = 0; k < s->nface; k++) for (int j = 0; j < 3; j++) if (faces[s->face + k].p[j] >= s->npoint) return -1;
    }
    for (uint32_t i = 0; i < np * 3; i++) if (!(fabsf(points[i]) < 1e5f)) return -1;
    for (uint32_t i = 0; i < h->nseg; i++) if (!(fabsf(segs[i].lo[0]) < 1e5f && fabsf(segs[i].lo[1]) < 1e5f)) return -1;
    for (uint32_t i = 0; i < h->nnode; i++) { const NodeRec *q = &node[i]; for (int k = 0; k < 3; k++) if (!(fabsf(q->p[k]) < 1e5f)) return -1; if (!(fabsf(q->d[0]) < 1.1f && fabsf(q->d[1]) < 1.1f && fabsf(q->left) < 500 && fabsf(q->right) < 500 && fabsf(q->hidden[0]) < 500 && fabsf(q->hidden[1]) < 500 && q->dist < 1e5f && (i ? q->dist >= q[-1].dist : q->dist >= 0))) return -1; }
    for (uint32_t i = 0, n = h->nbar * 12; i < n; i++) if (!(fabsf(((const float *)(f + h->bars))[i]) < 1e5f)) return -1; for (uint32_t i = 0, n = h->nglow * 3; i < n; i++) if (!(fabsf(((const float *)(f + h->glows))[i]) < 1e5f)) return -1;
    track = h; nnode = h->nnode; for (int i = 0; i < nnode; i++) if (node[i].seg >= h->nseg) return -1;
    const NodeRec *a = &node[nnode - 1]; lap_len = a->dist + hypotf(node[0].p[0] - a->p[0], node[0].p[2] - a->p[2]);
    return lap_len > 100 ? 0 : -1;
}
static int floor_in(const SegRec *s, float x, float y, float z, float *h, float *nrm) {
    int cx = (int)floorf((x - s->lo[0]) / CELL), cz = (int)floorf((z - s->lo[1]) / CELL), hit = 0; if (cx < 0 || cz < 0 || cx >= s->nx || cz >= s->nz) return 0;
    const uint16_t *l = first + s->first + cz * s->nx + cx; const float *p = points + 3 * s->point;
    for (int i = l[1] - 1; i >= l[0]; i--) {
        const FaceRec *t = &faces[s->face + lists[s->list + i]]; if (t->kind & 0x8000) break; const float *a = p + 3 * t->p[0], *b = p + 3 * t->p[1], *c = p + 3 * t->p[2];
        float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]); if (fabsf(d) < 1e-4f) continue;
        float u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d, v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
        if (u < -1e-3f || v < -1e-3f || u + v > 1.001f) continue;
        float e = u * a[1] + v * b[1] + (1 - u - v) * c[1]; if (e > y + 1.2f || (hit && e <= *h)) continue;
        float n[3] = { (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]), (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]), (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) };
        float q = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-9f; if (n[1] < 0) q = -q;
        if (n[1] / q < .5f) continue;                    /* a wall */
        *h = e; hit = 1; if (nrm) for (int k = 0; k < 3; k++) nrm[k] = n[k] / q;
    }
    return hit;
}
int ground(float x, float y, float z, int seg, float *h, float *nrm) {
    int n = track->nseg, any = 0; float e, m[3];
    for (int k = -1; k <= 1; k++) if (floor_in(&segs[(seg + k + n) % n], x, y, z, &e, m) && (!any || e > *h)) { any = 1; *h = e; if (nrm) memcpy(nrm, m, 12); }
    return any;
}
/* walls: the steep faces of the road's own collision, cut at the height of a bumper; the whole way since the last step counts, so nothing
   slips through at speed. First what is in reach is picked, mostly nothing; then both ends of the car, round and as wide as it, are tried */
#define NPICK 64
#define ARROWS 0x1d                                      /* the surface of the barriers with the green arrows: they stop a car, but never wreck it */
static const float *picked[NPICK][3]; static uint8_t arrows[NPICK]; static int at_arrows;
int place_of(int i) { return ((const uint16_t *)((const char *)track + track->sight))[i] & 0x7fff; }
int roofed(int i) { return ((const uint16_t *)((const char *)track + track->sight))[i] >> 15; }
static int pick(const SegRec *s, const float *box, float y, int n) {
    const float *p = points + 3 * s->point; int a = (int)floorf((box[0] - s->lo[0]) / CELL), b = (int)floorf((box[1] - s->lo[0]) / CELL), c = (int)floorf((box[2] - s->lo[1]) / CELL), d = (int)floorf((box[3] - s->lo[1]) / CELL); if (a < 0) a = 0; if (c < 0) c = 0; if (b >= s->nx) b = s->nx - 1; if (d >= s->nz) d = s->nz - 1;
    for (int cz = c; cz <= d; cz++) for (int cx = a; cx <= b; cx++) { const uint16_t *l = first + s->first + cz * s->nx + cx; for (int i = l[0]; i < l[1] && n < NPICK; i++) {
        const FaceRec *t = &faces[s->face + lists[s->list + i]]; if (!(t->kind & 0x8000)) break; const float *q0 = p + 3 * t->p[0], *q1 = p + 3 * t->p[1], *q2 = p + 3 * t->p[2];
        if ((q0[0] < box[0] && q1[0] < box[0] && q2[0] < box[0]) || (q0[0] > box[1] && q1[0] > box[1] && q2[0] > box[1]) || (q0[2] < box[2] && q1[2] < box[2] && q2[2] < box[2]) || (q0[2] > box[3] && q1[2] > box[3] && q2[2] > box[3]) || (q0[1] < y - .65f && q1[1] < y - .65f && q2[1] < y - .65f) || (q0[1] > y + 2 && q1[1] > y + 2 && q2[1] > y + 2)) continue;
        arrows[n] = (t->kind & 255) == ARROWS; picked[n][0] = q0; picked[n][1] = q1; picked[n++][2] = q2;
    } } return n;
}
/* a round thing of radius r at (x, z), coming from (x0, z0): how deep it is in a wall, and the way out */
static float wall_in(int count, float x0, float z0, float x, float z, float y, float r, float *n) {
    float most = 0; int which = -1; for (int i = 0; i < count; i++) {
        const float *const *q = picked[i], top = fmaxf(q[0][1], fmaxf(q[1][1], q[2][1])), low = fminf(q[0][1], fminf(q[1][1], q[2][1])); if (top < y + .35f || low > y + 1) continue;
        const float h = clampf(y + .6f, low + (top - low) * .02f, top - (top - low) * .02f); float c[3][2]; int k = 0;
        for (int j = 0; j < 3; j++) { const float *u = q[j], *v = q[j < 2 ? j + 1 : 0]; if ((u[1] < h) == (v[1] < h)) continue; const float w = (h - u[1]) / (v[1] - u[1]); c[k][0] = u[0] + (v[0] - u[0]) * w; c[k++][1] = u[2] + (v[2] - u[2]) * w; } if (k < 2) continue;
        const float dx = c[1][0] - c[0][0], dz = c[1][1] - c[0][1], ll = dx * dx + dz * dz; if (ll < 1e-6f) continue;
        const float s0 = dx * (z0 - c[0][1]) - dz * (x0 - c[0][0]), s1 = dx * (z - c[0][1]) - dz * (x - c[0][0]);
        if ((s0 < 0) != (s1 < 0)) { const float w = s0 / (s0 - s1), u = ((x0 + (x - x0) * w - c[0][0]) * dx + (z0 + (z - z0) * w - c[0][1]) * dz) / ll; if (u > -.02f && u < 1.02f) { const float len = sqrtf(ll), o = s0 < 0 ? -1 : 1, deep = r + fabsf(s1) / len; if (deep > most) { most = deep; which = i; n[0] = -dz / len * o; n[1] = dx / len * o; } continue; } }
        if (s1 * s1 > r * r * ll) continue; const float u = clampf(((x - c[0][0]) * dx + (z - c[0][1]) * dz) / ll, 0, 1), ex = x - c[0][0] - dx * u, ez = z - c[0][1] - dz * u, far = ex * ex + ez * ez; if (far >= r * r || far < 1e-8f) continue;
        const float w = sqrtf(far); if (r - w > most) { most = r - w; which = i; n[0] = ex / w; n[1] = ez / w; }
    } if (which >= 0 && arrows[which]) at_arrows = 1; return most;
}
/* moves a car out of the walls; y: height of the ground; n: the way it was pushed in all. 1 the nose touched, -1 the tail, 0 free */
static int walls(Car *c, float y, float *n) {
    const float r = c->n->half * .95f, end[2] = { c->n->nose - r, c->n->tail + r }, long_ = fmaxf(c->n->nose, -c->n->tail) + .3f, box[4] = { fminf(c->x, c->last[0]) - long_, fmaxf(c->x, c->last[0]) + long_, fminf(c->z, c->last[1]) - long_, fmaxf(c->z, c->last[1]) + long_ };
    int hit = 0, count = 0; float all[2] = { 0, 0 }; at_arrows = 0; const int seg = node[c->node].seg, m = track->nseg; for (int k = -1; k <= 1; k++) count = pick(&segs[(seg + k + m) % m], box, y, count);
    if (count) { const float s0 = sinf(c->last[2]), e0 = cosf(c->last[2]), s1 = sinf(c->yaw), e1 = cosf(c->yaw), up = sinf(c->pitch); for (int again = 0; again < 3; again++) { int now = 0; for (int e = 0; e < 2; e++) {
        float w[2] = { 0, 0 }; const float deep = wall_in(count, c->last[0] + s0 * end[e], c->last[1] + e0 * end[e], c->x + s1 * end[e], c->z + e1 * end[e], y + clampf(up * end[e], -1, 1), r, w);
        if (deep > .001f) { c->x += w[0] * deep; c->z += w[1] * deep; all[0] += w[0] * deep; all[1] += w[1] * deep; now = 1; if (!hit) hit = e ? -1 : 1; } } if (!now) break; } }
    c->last[0] = c->x; c->last[1] = c->z; c->last[2] = c->yaw; const float l = sqrtf(all[0] * all[0] + all[1] * all[1]); if (!hit || l < 1e-5f) return 0; n[0] = all[0] / l; n[1] = all[1] / l; return hit;
}
/* 1: no ground here nor three metres on, or too far from the road: the car goes back to where it was; n: the way back to the road */
static int edge(Car *c, float x0, float z0, float side, const NodeRec *a, float *n) {
    if (side > a->left - 1 && side < a->right + 1) return 0; const float dx = c->x - x0, dz = c->z - z0, l = sqrtf(dx * dx + dz * dz), k = l > 1e-4f ? 3 / l : 0; float h;
    if (fabsf(side) < 62 && ((ground(c->x, c->y + .5f, c->z, a->seg, &h, 0) && h > c->y - 9) || (ground(c->x + dx * k, c->y + .5f, c->z + dz * k, a->seg, &h, 0) && h > c->y - 9))) return 0;
    const float s = side < 0 ? 1 : -1; n[0] = a->d[1] * s; n[1] = -a->d[0] * s; if (l < 3) { c->x = x0; c->z = z0; } c->x += n[0] * .05f; c->z += n[1] * .05f; c->last[0] = c->x; c->last[1] = c->z; return 1;
}
/* nearest piece of the line; side: metres to the right of it */
static void locate(Car *c, float *side, float *along) {
    int best = c->node; float far = 1e9f;
    for (int k = -4; k <= 6; k++) { int i = (c->node + k + nnode) % nnode; const NodeRec *a = &node[i], *b = &node[(i + 1) % nnode]; float dx = b->p[0] - a->p[0], dz = b->p[2] - a->p[2], l = dx * dx + dz * dz + 1e-6f, t = clampf(((c->x - a->p[0]) * dx + (c->z - a->p[2]) * dz) / l, 0, 1), ex = a->p[0] + dx * t - c->x, ez = a->p[2] + dz * t - c->z, d = ex * ex + ez * ez; if (d < far) { far = d; best = i; *along = t; } }
    c->node = best; const NodeRec *a = &node[best]; *side = (c->x - a->p[0]) * a->d[1] - (c->z - a->p[2]) * a->d[0];
}
static float len_of(int i) { return i + 1 < nnode ? node[i + 1].dist - node[i].dist : lap_len - node[i].dist; }
static void place(Car *c, int i, float side) {
    const NodeRec *a = &node[(i % nnode + nnode) % nnode]; c->node = a - node; c->x = a->p[0] + a->d[1] * side; c->z = a->p[2] - a->d[0] * side; c->y = a->p[1];
    c->yaw = atan2f(a->d[0], a->d[1]) + (c->way < 0 ? PI : 0); float h; if (ground(c->x, a->p[1] + 1, c->z, a->seg, &h, 0) && fabsf(h - a->p[1]) < 5) c->y = h; c->last[0] = c->x; c->last[1] = c->z; c->last[2] = c->yaw;
}
static float middle(int i, float part) { return node[i].left + (node[i].right - node[i].left) * part; }
int ahead(int i, float m) { for (int k = nnode; k-- && m > 0; ) { m -= len_of(i) + .01f; i = (i + 1) % nnode; } for (int k = nnode; k-- && m < 0; ) { i = (i + nnode - 1) % nnode; m += len_of(i) + .01f; } return i; }
float bend(int i, float m) { const NodeRec *a = &node[i], *b = &node[ahead(i, m)]; return wrap(atan2f(b->d[0], b->d[1]) - atan2f(a->d[0], a->d[1])); }
static float gap_of(const Car *c, const Car *o) { float d = node[o->node].dist - node[c->node].dist; if (d > lap_len / 2) d -= lap_len; else if (d < -lap_len / 2) d += lap_len; return d; }      /* metres down the road from c to o */
static float side_of(const Car *c) { const NodeRec *a = &node[c->node]; return (c->x - a->p[0]) * a->d[1] - (c->z - a->p[2]) * a->d[0]; }
static float weight(const Car *c) { return 2 * c->n->half * c->n->high * (c->n->nose - c->n->tail); }

/* the edges of the road as the traffic takes them: where it narrows they come in slowly, long before, so nobody jumps aside */
#define MAXNODE 2048
static float edge_l[MAXNODE], edge_r[MAXNODE]; float watch[4]; int watched;
static void edges(void) {
    for (int i = 0; i < nnode; i++) { edge_l[i] = node[i].left; edge_r[i] = node[i].right; }
    for (int k = 0; k < 2 * nnode; k++) { const int i = k % nnode, j = (i + 1) % nnode; const float s = len_of(i) * .06f; edge_r[j] = fminf(edge_r[j], edge_r[i] + s); edge_l[j] = fmaxf(edge_l[j], edge_l[i] - s); }
    for (int k = 2 * nnode; k--; ) { const int i = k % nnode, j = (i + 1) % nnode; const float s = len_of(i) * .06f; edge_r[i] = fminf(edge_r[i], edge_r[j] + s); edge_l[i] = fmaxf(edge_l[i], edge_l[j] - s); }
}
static float lane_at(int i, float lane) { return edge_l[i] + (edge_r[i] - edge_l[i]) * lane; }
static int hidden(float x, float z) {                   /* nobody looking there sees a car come or go */
    const float dx = x - watch[0], dz = z - watch[1], d = dx * dx + dz * dz; if (d > (IN_SIGHT + 10) * (IN_SIGHT + 10)) return 1; if (d < 45 * 45 || !watched) return 0;
    const float l = hypotf(watch[2], watch[3]); if (l < .5f) return 0; const float w = (dx * watch[2] + dz * watch[3]) / l, s = (dx * watch[3] - dz * watch[2]) / l; return w < -8 || fabsf(s) > w * 1.2f + 10;
}
/* a car of the traffic down the road, out of sight. how: 1 anywhere, before the first picture; 2 it has to go, the picture is cut anyway. 0: it stays as it is where there is no such place */
static void enter(Car *c, int how) {
    const int me = c - cars; Car to = *c; int ok = 0; for (int t = 0; t < (how ? 12 : 4) && !ok; t++) {
        to.way = me & 1 ? 1 : -1; int k = ahead(cars[0].node, how == 1 ? (to.way > 0 ? 90 : 170) + 330 * chance() : 475 + 60 * chance() + t * 45); const float w = edge_r[k] - edge_l[k]; const int lanes = w > 26 ? 3 : w > 14 ? 2 : 1, l = (int)(chance() * lanes * .999f);
        to.lane = .5f + to.way * .5f * (l + .5f) / lanes; place(&to, k, lane_at(k, to.lane)); ok = how == 1 || hidden(to.x, to.z); for (int j = 0; j < NCAR && ok; j++) if (j != me && cars[j].n) { const float dx = cars[j].x - to.x, dz = cars[j].z - to.z; ok = dx * dx + dz * dz > (how == 1 ? 500 : 900); }
    }
    if (!ok && !how) return; *c = to;
    c->cruise = c->way > 0 ? 15 + 6 * chance() : 13 + 6 * chance(); c->vf = c->cruise; c->crash = c->age = c->pitch = c->roll = c->lean = c->dive = c->steer = 0; c->ndent = c->brakes = 0; for (int i = 0; i < NRACER; i++) cars[i].near &= ~(1u << me);
}
static float par_[NCHECK];                              /* seconds the road between two checkpoints takes somebody who drives well */
static void par(void) {
    memset(par_, 0, sizeof par_); float v = 20; for (int i = 0; i < nnode; i++) { const float turn = fabsf(bend(i, 40)) / 40, safe = clampf(sqrtf(15 / (turn + 1e-4f)), 14, 50), l = len_of(i); v = safe < v ? safe : fminf(safe, v + l * .06f); int k = (int)(node[i].dist / lap_len * NCHECK); par_[k < 0 ? 0 : k >= NCHECK ? NCHECK - 1 : k] += l / v; }
}
static float sector_time(int i) { return par_[i % NCHECK] * (g.timed == 1 ? 1.4f : 1.15f) + (i == 0 ? 12 : 0); }
void race_start(const CarNum *const *num, int racers, int civils, int laps, int timed) {
    memset(cars, 0, sizeof cars); g = (Game){ .laps = laps, .count = 3, .timed = timed, .next = 1 }; watched = 0; edges(); par(); g.clock = sector_time(0);
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; c->way = 1; c->n = i < racers || i >= NRACER ? num[i] : 0; if (!c->n || i >= NRACER + civils) { c->n = 0; continue; }
        c->gear = 1; c->civil = i >= NRACER; c->lap = 0;
        if (c->civil) enter(c, 1); else { const int at = i ? racers - 1 - i : racers - 1; c->place = i ? i : racers; c->lane = .35f + .1f * i; const float back = 14 + 11 * at, lane = at & 1 ? .84f : .63f;      /* the grid: on our side of the road, 11 m from row to row */
            int k = nnode - 1; while (k > 1 && lap_len - node[k].dist < back) k--; const float t = clampf((lap_len - back - node[k].dist) / (len_of(k) + .01f), 0, 1); const int j = (k + 1) % nnode; place(c, j, lane_at(j, lane)); const float x = c->x, y = c->y, z = c->z; place(c, k, lane_at(k, lane)); c->x += (x - c->x) * t; c->y += (y - c->y) * t; c->z += (z - c->z) * t; c->progress = -back; }
    }
}
void car_axes(const Car *c, float m[3][3]) {
    if (c->crash > 0) { memcpy(m, c->body, sizeof c->body); return; }
    const float p = c->pitch + c->dive, r = c->roll + c->lean, sy = sinf(c->yaw), cy = cosf(c->yaw), sp = sinf(p), cp = cosf(p), sr = sinf(r), cr = cosf(r);
    const float f[3] = { sy * cp, sp, cy * cp }, x[3] = { cy, 0, -sy }, u[3] = { f[1] * x[2] - f[2] * x[1], f[2] * x[0] - f[0] * x[2], f[0] * x[1] - f[1] * x[0] };
    for (int k = 0; k < 3; k++) { m[0][k] = x[k] * cr + u[k] * sr; m[1][k] = u[k] * cr - x[k] * sr; m[2][k] = f[k]; }
}
void autopilot(const Car *c, Input *in) {
    float v = fabsf(c->vf), far = 9 + v * .55f; const float side = side_of(c); int i = c->node; float left = far, lo = -1e9f, hi = 1e9f, tight = v * 1.3f + 25;
    for (int k = c->node; tight > 0; k = (k + 1) % nnode) { const NodeRec *q = &node[k]; if (q->left + 1.7f > hi || q->right - 1.7f < lo) break; lo = fmaxf(lo, q->left + 1.7f); hi = fminf(hi, q->right - 1.7f); tight -= len_of(k) + .01f; }       /* what stays free up to there */
    if (hi < lo) lo = hi = (lo + hi) / 2;
    left += hypotf(c->x - node[i].p[0], c->z - node[i].p[2]); while (left > len_of(i)) { left -= len_of(i) + .01f; i = (i + 1) % nnode; } const NodeRec *a = &node[i], *b = &node[(i + 1) % nnode]; const float part = left / (len_of(i) + .01f), like = clampf(middle(i, c->lane), lo, hi); float lane = like, least = 1e9f, slow = 0;
    for (int k = 0; k < 9; k++) {                        /* the freest of nine tracks across the road */
        const float s = lo + (hi - lo) * k / 8; float cost = fabsf(s - like) * .05f + fabsf(s - side) * .12f, block = 0;
        for (int j = 0; j < NCAR; j++) {
            const Car *o = &cars[j]; if (!o->n || o == c) continue; const float d = gap_of(c, o) - (o->n->nose - o->n->tail) / 2; if (d < -4 || d > 130) continue; const float own = o->crash > 0 ? 0 : o->vf * o->way, meet_ = d / fmaxf(v - own, 1); if (meet_ > 3.2f) continue;
            const float wide = c->n->half + o->n->half + .7f, at = fabsf(side_of(o) - s); if (at < wide) { const float x = (3.4f - meet_) * (o->civil || o->crash > 0 ? 6 : 1.5f) * (1.2f - at / wide); cost += x; if (o->civil || o->crash > 0) block = fmaxf(block, meet_ < 1.1f ? 1.1f - meet_ : 0); } }
        if (cost < least) { least = cost; lane = s; slow = block; }
    }
    lane = clampf(lane, side - far * .22f, side + far * .22f); const float dx = a->d[0] + (b->d[0] - a->d[0]) * part, dz = a->d[1] + (b->d[1] - a->d[1]) * part;
    float e = wrap(atan2f(a->p[0] + (b->p[0] - a->p[0]) * part + dz * lane - c->x, a->p[2] + (b->p[2] - a->p[2]) * part - dx * lane - c->z) - c->yaw);
    in->steer = clampf(e * 3.2f, -1, 1); int j = i; float most = 0; for (int k = 0; k < 5; k++) { const NodeRec *p = &node[j], *q = &node[j = (j + 1) % nnode]; most = fmaxf(most, fabsf(p->d[0] * q->d[1] - p->d[1] * q->d[0]) / (len_of(p - node) + 1)); }
    float safe = sqrtf(15 / (most + 1e-4f)); in->gas = v < safe && slow < .4f; in->brake = v > safe * 1.15f || slow > .4f; in->boost = c->ready && safe > 60 && slow <= 0;
}

/* ---- wrecks: a box with speed and spin that lands on the floor below it ---- */
static void dent(Car *c, float px, float py, float pz, float deep) {
    float m[3][3]; car_axes(c, m); const float d[3] = { px - c->x, py - c->y, pz - c->z }, r[3] = { d[0] * m[0][0] + d[1] * m[0][1] + d[2] * m[0][2], d[0] * m[1][0] + d[1] * m[1][1] + d[2] * m[1][2], d[0] * m[2][0] + d[1] * m[2][1] + d[2] * m[2][2] };
    int k = c->ndent; if (k < NDENT) c->ndent++; else { k = 0; for (int i = 1; i < NDENT; i++) if (c->dent[i][3] < c->dent[k][3]) k = i; if (c->dent[k][3] >= deep) return; }
    c->dent[k][0] = clampf(r[0], -c->n->half, c->n->half); c->dent[k][1] = clampf(r[1], .1f, c->n->high); c->dent[k][2] = clampf(r[2], c->n->tail, c->n->nose); c->dent[k][3] = clampf(deep, .1f, .75f);
}
static void wreck(Car *c, float time) {
    if (c->crash > 0) return; float m[3][3]; car_axes(c, m); const float s = sinf(c->yaw), e = cosf(c->yaw); memcpy(c->body, m, sizeof m); c->vel[0] = s * c->vf + e * c->vl; c->vel[1] = 0; c->vel[2] = e * c->vf - s * c->vl; c->spin[0] = c->spin[2] = 0; c->spin[1] = c->turn;
    c->crash = time; c->age = 0; c->burning = c->ready = c->drift = 0; c->lean = c->dive = 0; c->boost *= .66f; c->last[0] = c->x; c->last[1] = c->z; c->last[2] = c->yaw;
}
static float inertia(const Car *c) { const float l = c->n->nose - c->n->tail; return (l * l + 4) / 12; }            /* for a mass of 1 */
static void kick(Car *c, float px, float py, float pz, float jx, float jy, float jz) {       /* a push at a place, for a mass of 1 */
    const float r[3] = { px - c->x, py - c->y - .5f, pz - c->z }, k = 1 / inertia(c); c->vel[0] += jx; c->vel[1] += jy; c->vel[2] += jz; c->spin[0] += (r[1] * jz - r[2] * jy) * k; c->spin[1] += (r[2] * jx - r[0] * jz) * k; c->spin[2] += (r[0] * jy - r[1] * jx) * k;
    for (int i = 0; i < 3; i++) { c->spin[i] = clampf(c->spin[i], -9, 9); c->vel[i] = clampf(c->vel[i], -80, 80); } c->vel[1] = fminf(c->vel[1], 9);
}
APART void tumble(Car *c, uint32_t *ev) {
    const float dt = TICK; float (*m)[3] = c->body, h, nr[3] = { 0, 1, 0 }, side, along; c->vel[1] -= 10 * dt; c->x += c->vel[0] * dt; c->y += c->vel[1] * dt; c->z += c->vel[2] * dt; locate(c, &side, &along);
    for (int i = 0; i < 3; i++) { const float *w = c->spin, r[3] = { m[i][0], m[i][1], m[i][2] }; m[i][0] += (w[1] * r[2] - w[2] * r[1]) * dt; m[i][1] += (w[2] * r[0] - w[0] * r[2]) * dt; m[i][2] += (w[0] * r[1] - w[1] * r[0]) * dt; }
    float l = 1 / sqrtf(m[2][0] * m[2][0] + m[2][1] * m[2][1] + m[2][2] * m[2][2] + 1e-9f), d; for (int k = 0; k < 3; k++) m[2][k] *= l; d = m[1][0] * m[2][0] + m[1][1] * m[2][1] + m[1][2] * m[2][2]; for (int k = 0; k < 3; k++) m[1][k] -= d * m[2][k];
    l = 1 / sqrtf(m[1][0] * m[1][0] + m[1][1] * m[1][1] + m[1][2] * m[1][2] + 1e-9f); for (int k = 0; k < 3; k++) m[1][k] *= l; m[0][0] = m[1][1] * m[2][2] - m[1][2] * m[2][1]; m[0][1] = m[1][2] * m[2][0] - m[1][0] * m[2][2]; m[0][2] = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    const NodeRec *a = &node[c->node], *b = &node[(c->node + 1) % nnode]; const float road = a->p[1] + (b->p[1] - a->p[1]) * along; if (!ground(c->x, fmaxf(c->y, road + .2f), c->z, a->seg, &h, nr) || fabsf(h - road) > 5) { h = road; nr[0] = nr[2] = 0; nr[1] = 1; }
    c->yaw = atan2f(m[2][0], m[2][2]); float w[2]; const float x0 = c->last[0], z0 = c->last[1]; int met = walls(c, c->y > h && c->y < h + 2 ? h : c->y, w); if (edge(c, x0, z0, side, a, w)) met = 2;
    if (met) { const float in_ = c->vel[0] * w[0] + c->vel[2] * w[1]; if (in_ < 0) { const float e = met == 1 ? c->n->nose * .8f : met < 0 ? c->n->tail * .8f : 0, px = c->x - w[0] * c->n->half + m[2][0] * e, pz = c->z - w[1] * c->n->half + m[2][2] * e; if (in_ < -5) { *ev |= E_WALL; dent(c, px, c->y + .6f, pz, -in_ * .03f); } kick(c, px, c->y + .6f, pz, -w[0] * in_ * 1.35f, 0, -w[1] * in_ * 1.35f); } }
    int touch = 0; const float I = 1 / inertia(c); for (int i = 0; i < 8; i++) {
        const float u = i & 1 ? c->n->half : -c->n->half, v = i & 2 ? c->n->high * .92f : 0, w = i & 4 ? c->n->nose : c->n->tail, q[3] = { m[0][0] * u + m[1][0] * v + m[2][0] * w, m[0][1] * u + m[1][1] * v + m[2][1] * w, m[0][2] * u + m[1][2] * v + m[2][2] * w };
        const float deep = h - (nr[0] * q[0] + nr[2] * q[2]) / nr[1] - c->y - q[1]; if (deep <= 0) continue; touch++;
        const float r[3] = { q[0], q[1] - .5f, q[2] }, *s = c->spin; float vel[3] = { c->vel[0] + s[1] * r[2] - s[2] * r[1], c->vel[1] + s[2] * r[0] - s[0] * r[2], c->vel[2] + s[0] * r[1] - s[1] * r[0] };
        const float vn = vel[0] * nr[0] + vel[1] * nr[1] + vel[2] * nr[2], t[3] = { r[1] * nr[2] - r[2] * nr[1], r[2] * nr[0] - r[0] * nr[2], r[0] * nr[1] - r[1] * nr[0] }, eff = 1 / (1 + (t[0] * t[0] + t[1] * t[1] + t[2] * t[2]) * I); float j = (-(vn < -2 ? 1.3f : 1) * vn + fminf(deep, .3f) * 5) * eff; if (j <= 0) continue;
        if (vn < -4 && v > 0) { dent(c, c->x + q[0], c->y + q[1], c->z + q[2], -vn * .04f); *ev |= E_WALL; }
        for (int k = 0; k < 3; k++) vel[k] -= vn * nr[k]; const float slide = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]) + 1e-6f, rub = fminf(slide * eff, .6f * j + .035f) / slide; kick(c, c->x + q[0], c->y + q[1], c->z + q[2], nr[0] * j - vel[0] * rub, nr[1] * j - vel[1] * rub, nr[2] * j - vel[2] * rub);
    }
    if (c->civil && c->vel[1] > 4.5f) c->vel[1] = 4.5f;      /* thrown about, not into the sky */
    if (touch) { for (int k = 0; k < 3; k++) { c->spin[k] *= .985f; c->vel[k] *= .996f; } } if (c->y < h - 1.5f) { c->y = h; c->vel[1] = 0; }
    if (!isfinite(c->x + c->y + c->z + m[0][0] + m[1][1] + m[2][2] + c->vel[0])) { place(c, c->node, 0); memset(c->vel, 0, sizeof c->vel); memset(c->spin, 0, sizeof c->spin); memset(m, 0, 36); m[0][0] = m[1][1] = m[2][2] = 1; }
    c->yaw = atan2f(m[2][0], m[2][2]); c->vf = c->vel[0] * m[2][0] + c->vel[2] * m[2][2]; c->turn = 0;
}
static void laps_of(Car *c, int was, float along) { int step = c->node - was; if (step < -nnode / 2) c->lap++; else if (step > nnode / 2) c->lap--; c->progress = (float)(c->lap - 1) * lap_len + node[c->node].dist + along * len_of(c->node); }

APART void drive(Car *c, const Input *in, uint32_t *ev) {
    const CarNum *n = c->n; const float dt = TICK; const int was = c->node; c->sore = fmaxf(0, c->sore - dt); c->brakes = in->brake > .1f; c->pedal = c->brakes ? -in->brake : in->gas;
    if (c->crash > 0) {
        c->crash -= dt; c->age += dt; tumble(c, ev); if (in->skip && c->age > 1) c->crash = 0;
        if (c->crash <= 0) { const float s = clampf(side_of(c), middle(c->node, .55f), middle(c->node, .8f)); memset(&c->pitch, 0, 8); c->crash = c->vl = c->turn = c->vy = c->slip = c->steer = 0; c->ndent = 0; c->sore = 2; place(c, c->node, s); c->vf = 19.7f; c->gear = 2; *ev |= E_BACK; if (c == cars) { watch[0] = c->x; watch[1] = c->z; watch[2] = sinf(c->yaw); watch[3] = cosf(c->yaw); watched = 1; } for (int k = NRACER; k < NCAR; k++) if (cars[k].n && (cars[k].crash > 0 || cars[k].way < 0)) { const float d = gap_of(c, &cars[k]); if (d > -20 && d < 90 && (c == cars || hidden(cars[k].x, cars[k].z))) enter(&cars[k], c == cars ? 2 : 0); } }
        locate(c, &(float){ 0 }, &(float){ 0 }); laps_of(c, was, 0); return;
    }
    const float v = fabsf(c->vf), mph = v * 2.237f, top = n->boost_top / 2.237f, q = clampf((v - n->v_slow) / fmaxf(n->v_fast - n->v_slow, 1), 0, 1), before = c->vf;
    const float most = (n->steer_slow + (n->steer_fast - n->steer_slow) * q + (mph < n->low_speed ? (n->low_angle - n->steer_slow) * (1 - mph / n->low_speed) : 0)) * PI / 180 * 1.25f;
    c->steer += (in->steer * most - c->steer) * clampf(n->response * (in->steer * c->steer < 0 || fabsf(in->steer * most) < fabsf(c->steer) ? 2 : 1.4f), .08f, 1);      /* let go, the wheel comes back faster */ c->rpm = clampf(v / .3f * n->gear[c->gear] * n->final * 9.55f, 1000, n->red);
    if (in->manual) { if (in->shift > 0 && c->gear < 5 && n->gear[c->gear + 1] > 0) c->gear++; else if (in->shift < 0 && c->gear > 1 && v / .3f * n->gear[c->gear - 1] * n->final * 9.55f < n->red) c->gear--; }
    else if (c->rpm > n->up && c->gear < 5 && n->gear[c->gear + 1] > 0) c->gear++; else if (c->rpm < n->down && c->gear > 1) c->gear--;
    if (c->boost >= 1 && !c->ready) { c->ready = 1; *ev |= E_FULL; } const int hot = in->boost && c->ready && in->gas > .1f; if (hot && !c->burning) *ev |= E_BOOST; c->burning = hot; if (hot) { c->boost -= dt / 5.5f; if (c->boost <= 0) c->boost = c->ready = c->burning = 0; }
    const float cap = top * (c->burning ? 1 : .84f), pull = (in->manual && c->rpm >= n->red ? 0 : 1) * n->torque * n->gear[c->gear] * n->final / .3f / n->mass * .42f * (c->burning ? 1.7f : 1);
    c->vf += (in->gas * pull * clampf((cap - c->vf) / (cap * .3f), -.3f, 1) - in->brake * (c->vf > 0 ? (c->drift ? 3 : 11) * n->brake * .8f : 4) - n->drag * .015f * c->vf + (in->gas < .1f && c->vf > 2 ? n->engine_brake / n->mass * .3f : 0)) * dt; c->vf = fmaxf(c->vf, -8);
    /* drift: with the brake in a bend, or with the wheel held at its stop at high speed */
    c->hold = fabsf(in->steer) > .92f && mph > n->drift_speed + 15 ? c->hold + dt : 0; const float need = (1 + (n->drift_press - 1) * clampf((mph - n->drift_speed) / fmaxf(130 - n->drift_speed, 1), 0, 1)) * .8f;
    if (in->human && !c->drift && mph > n->drift_speed && fabsf(in->steer) > .3f && (in->brake > need || c->hold > n->drift_auto * 1.6f)) { c->drift = in->steer > 0 ? 1 : -1; c->age = 0; }
    if (c->drift) {
        const float w = (n->drift_60 + (n->drift_110 - n->drift_60) * clampf((mph - 60) / 50, 0, 1)) * .001f * clampf(n->drift_rate, .3f, 2), limit = asinf(clampf(n->drift_sin, .1f, .95f)), loose = n->drift_min + (n->drift_max - n->drift_min) * in->gas; float want = in->steer * w * .62f;
        c->age += dt; c->slip = atan2f(-c->vl, fmaxf(c->vf, 1)); if (want * c->slip > 0) want *= clampf(1.6f - fabsf(c->slip) / limit * 1.6f, 0, 1); c->turn += (want - c->turn) * .14f; c->yaw = wrap(c->yaw + c->turn * dt);
        const float f = c->vf, s = c->vl, bite = (26 - 11 * loose) * dt; c->vf = f + c->turn * s * dt; c->vl = s - c->turn * f * dt; c->vl = fabsf(c->vl) < bite ? 0 : c->vl - copysignf(bite, c->vl); c->boost = fminf(1, c->boost + dt * .09f);
        if ((c->age > .4f && fabsf(c->slip) < .07f) || mph < n->drift_speed * .55f || (in->steer * c->drift < -.2f && fabsf(c->slip) < .2f)) { c->drift = 0; c->hold = 0; }
    } else {
        /* As measured on the screen of the original: 40 to 45 degrees a second at the stop from 70 to 95 mph, and the way the stick stands says how much of it */
        const float grip = fminf(.86f, 35 / (v + 1)) * (.5f + .04f * n->steer_fast), hold = in->brake > .3f && v > 22 ? 1.2f : 1, all = clampf(c->vf * tanf(most) / fmaxf(n->front - n->rear, 1), -grip * hold, grip * hold), want = all * c->steer / most; c->slip *= .85f;
        if (c->shoved > 0) c->shoved -= dt; else c->turn += (want - c->turn) * .3f; c->yaw = wrap(c->yaw + c->turn * dt); if (c->shoved > 0) c->turn *= .95f; c->vl += (-c->turn * c->vf * .12f - c->vl * (c->shoved > 0 ? 1.2f : 7)) * dt; c->vf -= n->steer_drag * .03f * fabsf(c->turn * c->vf) * dt;
    }
    const float acc = clampf((c->vf - before) / dt, -14, 9), lat = clampf(c->turn * c->vf, -20, 20); c->lean += (lat * (c->drift ? n->roll_drift : n->roll_steer) * -.032f - c->lean) * .1f; c->dive += (acc * (acc < 0 ? -n->roll_brake * .0075f : -n->roll_accel * .055f) - c->dive) * .1f;
    float fx = sinf(c->yaw), fz = cosf(c->yaw), side, along, h, nr[3] = { 0, 1, 0 }; c->x += (fx * c->vf + fz * c->vl) * dt; c->z += (fz * c->vf - fx * c->vl) * dt; locate(c, &side, &along);
    const NodeRec *a = &node[c->node], *b = &node[(c->node + 1) % nnode]; const float x0 = c->last[0], z0 = c->last[1]; float w[2]; int met = walls(c, c->y, w); if (edge(c, x0, z0, side, a, w)) met = 1;
    if (met) {                                           /* a wall: slide along it, or crash when it is hit square */
        const float nx = w[0], nz = w[1], sx = fx * c->vf + fz * c->vl, sz = fz * c->vf - fx * c->vl, hit = -(sx * nx + sz * nz), e = met > 0 ? n->nose * .8f : n->tail * .8f; g.spark[0] = c->x + fx * e - nx * n->half; g.spark[1] = c->y + .5f; g.spark[2] = c->z + fz * e - nz * n->half;
        if (hit > WALL_WRECK && c->sore <= 0 && !at_arrows) { dent(c, c->x + fx * n->nose * .8f - nx * n->half * .5f, c->y + .5f, c->z + fz * n->nose * .8f - nz * n->half * .5f, .55f); wreck(c, in->human ? CRASH_TIME : 2.4f); kick(c, c->x + fx * n->nose, c->y + .35f, c->z + fz * n->nose, nx * hit * 1.35f, 2.2f + hit * .05f, nz * hit * 1.35f); *ev |= E_CRASH; g.pile += c == cars; return; }
        if (hit > 0) {
            const float speed = sqrtf(sx * sx + sz * sz) + .01f; *ev |= E_SCRAPE; if (hit > 4) *ev |= E_BUMP; const float ax = sx + nx * hit, az = sz + nz * hit, slide = sqrtf(ax * ax + az * az) + .01f, keep = fmaxf(0, 1 - WALL_RUB * hit / slide), vx = ax * keep + nx * hit * .1f, vz = az * keep + nz * hit * .1f; c->vf = (vx * fx + vz * fz) * (hit > .05f * speed ? clampf(n->wall, .9f, 1) * .998f : .9995f); c->vl = (vx * fz - vz * fx) * .5f; c->drift = 0;
            if (met > 0 && c->vf > 2) { float tx = nz, tz = -nx; if (tx * fx + tz * fz < 0) { tx = -tx; tz = -tz; } c->yaw = wrap(c->yaw + wrap(atan2f(tx, tz) - c->yaw) * .13f); }      /* turns the nose along the wall */
        }
    }
    if (g.state != S_DRIVE || in->gas <= .5f || in->brake > .3f || hypotf(c->x - c->spot[0], c->z - c->spot[1]) > 2) { c->still = 0; c->spot[0] = c->x; c->spot[1] = c->z; } else c->still += dt;      /* what counts is whether it gets away from where it is: something may push it to and fro there */
    if (c->still > 3) { int off = abs(c->node - c->freed); if (off > nnode / 2) off = nnode - off; c->tries = off <= 2 * c->tries + 2 ? c->tries + 1 : 0; const int to = (c->node + 2 * c->tries) % nnode; c->freed = to; place(c, to, middle(to, .65f));      /* the same place again: further on */
        c->still = c->vl = c->turn = c->vy = c->slip = c->steer = 0; c->sore = 2; c->vf = 12; c->gear = 1; *ev |= E_BACK; laps_of(c, was, 0); return; }      /* stuck behind something: back on the road */
    c->vy -= 10 * dt; c->y += c->vy * dt; const float road = a->p[1] + (b->p[1] - a->p[1]) * along;
    const int lanes = side > a->left - 1 && side < a->right + 1; if (!ground(c->x, lanes ? fmaxf(c->y, road + .2f) : c->y + .3f, c->z, a->seg, &h, nr) || fabsf(h - road) > (lanes ? 5 : 11)) { h = road; nr[0] = nr[2] = 0; nr[1] = 1; }      /* no floor, or that of the land below a bridge; beside the road there may be a slope or a slip road */
    c->air = c->y > h + .15f; if (!c->air) { c->y = h; c->vy = fminf(0, c->vy); if (c->vy < -2) c->vy = 0; float up = clampf(-(nr[0] * fx + nr[2] * fz) / nr[1], -.35f, .35f), ro = clampf(-(nr[0] * fz - nr[2] * fx) / nr[1], -.35f, .35f); c->pitch += (up - c->pitch) * .3f; c->roll += (ro - c->roll) * .3f; c->vy = clampf(up * c->vf, -12, 5); }
    laps_of(c, was, along); c->against = side < (a->left + a->right) / 2 - 1.2f && v > 18; if (c->against) c->boost = fminf(1, c->boost + dt * .055f);
}
APART void civil(Car *c) {
    const float d = gap_of(&cars[0], c); if ((d < -45 || d > 1000) && hidden(c->x, c->z)) { const float x = c->x, z = c->z; enter(c, 0); if (c->x != x || c->z != z) return; }
    if (c->crash > 0) { c->age += TICK; if (c->age < 7) tumble(c, &(uint32_t){ 0 }); return; }
    float go = c->cruise; for (int j = 0; j < NCAR; j++) {                /* brakes for what is in its lane, but often too late */
        const Car *o = &cars[j]; if (!o->n || o == c || (o->crash <= 0 && (!o->civil || o->way != c->way))) continue; const float e = gap_of(c, o) * c->way - (o->n->nose - o->n->tail) / 2 + c->n->tail; if (e < -1 || e > 32 || fabsf(side_of(o) - side_of(c)) > 2.4f) continue; go = o->crash > 0 ? 0 : fminf(go, e < 9 ? o->vf - 1 : o->vf + 2); }
    c->brakes = go < c->vf - 1; c->vf += clampf(go - c->vf, -8.5f * TICK, 3 * TICK); if (c->vf < 0) c->vf = 0;
    /* along the line, between two places of it, and to its lane no faster than a car can go aside */
    float side, t; locate(c, &side, &t); const int j = (c->node + 1) % nnode; const NodeRec *a = &node[c->node], *b = &node[j]; float dx = a->d[0] + (b->d[0] - a->d[0]) * t, dz = a->d[1] + (b->d[1] - a->d[1]) * t; const float l = 1 / (hypotf(dx, dz) + 1e-6f); dx *= l; dz *= l;
    side = (c->x - a->p[0] - (b->p[0] - a->p[0]) * t) * dz - (c->z - a->p[2] - (b->p[2] - a->p[2]) * t) * dx; const float want = lane_at(c->node, c->lane), most = (.12f * c->vf + .1f) * TICK, e = clampf((want + (lane_at(j, c->lane) - want) * t - side) * .05f, -most, most); go = c->vf * TICK * c->way;
    c->x += dx * go + dz * e; c->z += dz * go - dx * e; c->yaw = wrap(c->yaw + clampf(wrap(atan2f(dx, dz) + (c->way < 0 ? PI : 0) - c->yaw) * .15f, -2.5f * TICK, 2.5f * TICK));
    float h, nr[3]; const float road = a->p[1] + (b->p[1] - a->p[1]) * t, rise = (.45f * c->vf + 1) * TICK; if (ground(c->x, fminf(c->y + .6f, road + 3), c->z, a->seg, &h, nr) && fabsf(h - road) < 3) { const float fx = sinf(c->yaw), fz = cosf(c->yaw); c->pitch += (clampf(-(nr[0] * fx + nr[2] * fz) / nr[1], -.3f, .3f) - c->pitch) * .1f; } else h = road;
    c->y += clampf(h - c->y, -rise, rise);
}
typedef struct { float x, z, r[2], f[2], hw, hl; } Box;
static Box box_of(const Car *c) { const float s = sinf(c->yaw), e = cosf(c->yaw), m = (c->n->nose + c->n->tail) / 2; return (Box){ c->x + s * m, c->z + e * m, { e, -s }, { s, e }, c->n->half, (c->n->nose - c->n->tail) / 2 }; }
static float span(const Box *b, float x, float z) { return fabsf(b->r[0] * x + b->r[1] * z) * b->hw + fabsf(b->f[0] * x + b->f[1] * z) * b->hl; }
/* two boxes seen from above: how deep they are in each other, along which way from a to b, and where */
static float overlap(const Box *a, const Box *b, float *n, float *p) {
    const float dx = b->x - a->x, dz = b->z - a->z, *ax[4] = { a->r, a->f, b->r, b->f }; float least = 1e9f;
    for (int i = 0; i < 4; i++) { const float x = ax[i][0], z = ax[i][1], d = dx * x + dz * z, o = span(a, x, z) + span(b, x, z) - fabsf(d); if (o <= 0) return 0; if (o < least) { least = o; n[0] = d < 0 ? -x : x; n[1] = d < 0 ? -z : z; } }
    p[0] = p[1] = 0; int k = 0; for (int t = 0; t < 2; t++) { const Box *q = t ? b : a, *o = t ? a : b; for (int i = 0; i < 4; i++) { const float u = i & 1 ? q->hw : -q->hw, w = i & 2 ? q->hl : -q->hl, x = q->x + q->r[0] * u + q->f[0] * w, z = q->z + q->r[1] * u + q->f[1] * w, ex = x - o->x, ez = z - o->z; if (fabsf(ex * o->r[0] + ez * o->r[1]) <= o->hw + .05f && fabsf(ex * o->f[0] + ez * o->f[1]) <= o->hl + .05f) { p[0] += x; p[1] += z; k++; } } }
    if (k) { p[0] /= k; p[1] /= k; } else { p[0] = (a->x + b->x) / 2; p[1] = (a->z + b->z) / 2; } return least;
}
static void speed_of(const Car *c, float *v) { if (c->crash > 0) { v[0] = c->vel[0]; v[1] = c->vel[2]; } else { const float s = sinf(c->yaw), e = cosf(c->yaw); v[0] = s * c->vf + e * c->vl; v[1] = e * c->vf - s * c->vl; } }
static void nudge(Car *c, float jx, float jz) { const float s = sinf(c->yaw), e = cosf(c->yaw); c->vf += s * jx + e * jz; if (!c->civil) c->vl += e * jx - s * jz; else c->vf = fmaxf(c->vf, 0); }
/* a rival that is hit slides sideways, away from who hit it, and stands askew for a moment: into a wall, or into the traffic. n: from it to the other */
static void shove(Car *c, const Car *by, const float *n, const float *at, float close) {
    if (c == cars || c->crash > 0 || by->crash > 0 || c->shoved > 0 || close < .5f) return; const float s = sinf(c->yaw), e = cosf(c->yaw); float side = -(e * n[0] - s * n[1]); if (fabsf(side) < .25f) side = e * (c->x - at[0]) - s * (c->z - at[1]);
    const float hard = clampf(3.5f + close * .7f, 4, 9), way = side < 0 ? -1 : 1, behind = s * (at[0] - c->x) + e * (at[1] - c->z) < 0 ? -1 : 1; c->vl += way * hard; c->turn = way * behind * clampf(.5f + close * .08f, .6f, 1.4f); c->shoved = .75f;
}
APART void meet(uint32_t *ev, int human) {
    for (int i = 0; i < NCAR; i++) for (int j = i + 1; j < NCAR; j++) {
        Car *a = &cars[i], *b = &cars[j]; if (!a->n || !b->n || (a->civil && b->civil && a->crash <= 0 && b->crash <= 0)) continue; const float dx = b->x - a->x, dz = b->z - a->z, d = dx * dx + dz * dz, reach = a->n->nose - a->n->tail + b->n->nose - b->n->tail;
        if (fabsf(b->y - a->y) > 2.6f || d > reach * reach * .36f + 4) { a->near &= ~(1u << j); continue; } if (a->sore > 0 || b->sore > 0) continue;
        const Box p = box_of(a), q = box_of(b); float n[2], at[2], va[2], vb[2]; const float deep = overlap(&p, &q, n, at); speed_of(a, va); speed_of(b, vb); uint32_t none = 0, *e = i ? &none : ev;
        if (deep > 0) {
            const float ma = weight(a), mb = weight(b), sum = ma + mb, close = (va[0] - vb[0]) * n[0] + (va[1] - vb[1]) * n[1], limit = a->crash > 0 || b->crash > 0 ? PILE_WRECK : b->civil ? CIVIL_WRECK : RIVAL_WRECK, y = fminf(a->y, b->y) + .55f; const int still = a->crash <= 0 || b->crash <= 0;
            const float apart = fminf(deep, .1f + hypotf(va[0] - vb[0], va[1] - vb[1]) * TICK), pa = apart * mb / sum, pb = apart * ma / sum;      /* out of each other as fast as they came, not at a bound */
            a->x -= n[0] * pa; a->z -= n[1] * pa; b->x += n[0] * pb; b->z += n[1] * pb; if (close <= 0) continue; const float J = 1.25f * close * ma * mb / sum;
            if (close > limit && (still || close > 3)) {
                const int old = (a->crash > 0) + (b->crash > 0), mine = i == 0 || cars[0].crash > 0; const float up = still ? 1.5f + close * .07f : 0, dpt = close * .022f; dent(a, at[0], y, at[1], dpt * 2 * mb / sum); dent(b, at[0], y, at[1], dpt * 2 * ma / sum);
                wreck(a, a->civil ? 1e6f : i ? 2.4f : human ? CRASH_TIME : 2.4f); wreck(b, b->civil ? 1e6f : 2.4f); kick(a, at[0], y - .1f, at[1], -n[0] * J / ma, up * clampf(mb / ma, .2f, 1), -n[1] * J / ma); kick(b, at[0], y - .1f, at[1], n[0] * J / mb, up * clampf(ma / mb, .2f, 1), n[1] * J / mb);
                if (i == 0 && old < 2 && a->age == 0) *e |= E_CRASH; else if (mine && old < 2) *ev |= E_PILE; if (mine && old < 2) { const int k = 2 - old - (i == 0 && a->age == 0); g.pile += k < 1 ? 1 : k; g.money += ((int)(close * (ma + mb) * .32f) + 5) * 100; } g.spark[0] = at[0]; g.spark[1] = y; g.spark[2] = at[1];
            } else if (a->crash > 0 && b->crash > 0) { kick(a, at[0], y, at[1], -n[0] * J / ma, 0, -n[1] * J / ma); kick(b, at[0], y, at[1], n[0] * J / mb, 0, n[1] * J / mb); }
            else { if (!b->civil) { shove(a, b, n, at, close); shove(b, a, (float[2]){ -n[0], -n[1] }, at, close); } if (a->crash <= 0) nudge(a, -n[0] * J / ma, -n[1] * J / ma); if (b->crash <= 0) nudge(b, n[0] * J / mb, n[1] * J / mb); if (close > .8f && !i) { *e |= E_HIT; g.spark[0] = at[0]; g.spark[1] = y; g.spark[2] = at[1]; } }
        } else if (!a->civil && b->civil && a->crash <= 0 && b->crash <= 0 && a->vf > 22 && !(a->near >> j & 1)) {
            const float s = fabsf(dx * p.r[0] + dz * p.r[1]) - p.hw - q.hw, f = fabsf(dx * p.f[0] + dz * p.f[1]) - p.hl - q.hl, rel = hypotf(va[0] - vb[0], va[1] - vb[1]); if (s < 1.15f && f < 0 && rel > 12) { a->near |= 1u << j; a->boost = fminf(1, a->boost + (b->way < 0 ? .16f : .1f)); *e |= E_NEAR; }
        }
    }
}
void race_tick(const Input *player) {
    uint32_t ev = 0, none; Input in; g.events = 0;
    if (g.state == S_GRID) { g.count -= TICK; if (g.count <= 0) { g.state = S_DRIVE; g.events = E_GO; } for (int i = NRACER; i < NCAR; i++) if (cars[i].n) civil(&cars[i]); return; }
    g.t += TICK; Car *me = &cars[0]; if (me->crash <= 0 && g.state == S_DRIVE && g.timed) { g.clock -= TICK; if (g.clock <= 0) { g.clock = 0; g.state = S_OVER; ev |= E_OVER; } }
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; if (!c->n) continue; if (c->civil) { civil(c); continue; }
        memset(&in, 0, sizeof in); const int hands = !i && player && !c->done && g.state == S_DRIVE; if (hands) { in = *player; in.human = 1; } else autopilot(c, &in); if (!i && g.state == S_OVER) { in.gas = 0; in.brake = .7f; in.human = 1; }
        if (i) { float gap = c->progress - me->progress; in.gas *= clampf(1 - gap * .0012f, .72f, 1); }
        int lap = c->lap; none = 0; drive(c, &in, i ? &none : &ev); c->laptime += TICK;
        if (c->lap > lap && c->lap > c->seen) { c->seen = c->lap; if (lap >= 1) { if (!c->finish && (!c->best || c->laptime < c->best)) c->best = c->laptime; if (!i) ev |= E_LAP; } c->laptime = 0; if (c->lap > g.laps && !c->finish && g.state != S_OVER) { c->finish = g.t; c->done = 1000; if (!i) { ev |= E_FINISH; g.state = S_FINISH; } } }
    }
    if (g.state == S_DRIVE && me->progress >= g.next * lap_len / NCHECK) { g.given = sector_time(g.next); g.clock += g.given; g.sector = g.t; g.next++; ev |= E_CHECK; }
    if (me->crash <= 0 && g.state == S_DRIVE) {          /* what is worth points, counted while it lasts */
        const float go = me->done ? 0 : fabsf(me->vf) * TICK;        /* nothing counts after the finish */
        if (me->against) { g.against += go; g.score += go * 2; g.chain = 0; } else if (g.against > 0) { g.chain += TICK; if (g.chain > 1.2f) g.against = 0; }
        if (me->drift) { g.drifted += go; g.score += go * 5; } else if (g.drifted > 0 && (g.drifted -= .6f + g.drifted * .02f) < 0) g.drifted = 0; g.score += go * .2f;
    } else g.against = g.drifted = 0;
    if (me->crash <= 0) { if (g.pile) g.lastmoney = g.money; g.pile = g.money = 0; }
    meet(&ev, player != 0 && !me->done); if (ev & E_NEAR && !me->done && g.state == S_DRIVE) g.score += 500;
    for (int i = 0; i < NRACER; i++) { cars[i].place = 1; for (int j = 0; j < NRACER; j++) if (i != j && cars[j].n && (cars[j].finish ? !cars[i].finish || cars[j].finish < cars[i].finish : !cars[i].finish && cars[j].progress > cars[i].progress)) cars[i].place++; }
    g.events = ev;
}
