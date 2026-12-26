#include "moh_hide.h"
#include <cmath>
#include <cstring>
#ifdef __DREAMCAST__
#include <kos.h>
#include <dc/matrix.h>
#include <dc/fmath.h>
#endif

namespace {
constexpr int kWide = 80, kHigh = 56;
constexpr float kFront = 4;             // the near plane
constexpr float kMore = 3;              // cells around a box that must be covered too
constexpr float kCloser = 0.98f;        // signs on a wall are not behind it
float cells[kHigh][kWide];              // 1 / distance of what is nearest, 0: nothing
float view[4][4] __attribute__((aligned(32)));      // rows for x, y, z and 1: to x * w, y * w, -, w in cells

#ifdef __DREAMCAST__
inline void ready() { mat_load(reinterpret_cast<const matrix_t *>(&view)); }
inline Cell place(float x, float y, float z) {
    float w;
    mat_trans_single3_nodivw(x, y, z, w);
    return {x, y, w};
}
inline float over(float w) { return frsqrt(w * w); }        // w > 0
#else
inline void ready() {}
inline Cell place(float x, float y, float z) {
    return {x * view[0][0] + y * view[1][0] + z * view[2][0] + view[3][0],
            x * view[0][1] + y * view[1][1] + z * view[2][1] + view[3][1],
            x * view[0][3] + y * view[1][3] + z * view[2][3] + view[3][3]};
}
inline float over(float w) { return 1 / w; }
#endif

// Cells whose middle lies in the triangle. Corners: x, y on the screen, z = 1 / w.
void fill(const Cell &a, const Cell &b, const Cell &c) {
    float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (fabsf(area) < 0.5f) return;
    const Cell *p[3] = {&a, &b, &c};
    if (p[1]->y < p[0]->y) { const Cell *t = p[0]; p[0] = p[1]; p[1] = t; }
    if (p[2]->y < p[0]->y) { const Cell *t = p[0]; p[0] = p[2]; p[2] = t; }
    if (p[2]->y < p[1]->y) { const Cell *t = p[1]; p[1] = p[2]; p[2] = t; }
    const float top = p[0]->y - 0.5f, middle = p[1]->y - 0.5f, bottom = p[2]->y - 0.5f;
    if (bottom <= 0 || top >= kHigh - 1) return;
    const float over = 1 / area;
    const float dzx = ((b.z - a.z) * (c.y - a.y) - (c.z - a.z) * (b.y - a.y)) * over, dzy = ((c.z - a.z) * (b.x - a.x) - (b.z - a.z) * (c.x - a.x)) * over;
    const float whole = (p[2]->x - p[0]->x) / (bottom - top);
    const float upper = middle > top ? (p[1]->x - p[0]->x) / (middle - top) : 0, lower = bottom > middle ? (p[2]->x - p[1]->x) / (bottom - middle) : 0;
    int y = top <= 0 ? 0 : int(top) + (float(int(top)) < top), end = bottom >= kHigh - 1 ? kHigh - 1 : int(bottom);
    for (; y <= end; ++y) {
        float l = p[0]->x + (y - top) * whole - 0.5f;
        float r = y < middle ? p[0]->x + (y - top) * upper - 0.5f : p[1]->x + (y - middle) * lower - 0.5f;
        if (l > r) { float t = l; l = r; r = t; }
        if (r < 0 || l > kWide - 1) continue;
        int from = l <= 0 ? 0 : int(l) + (float(int(l)) < l), to = r >= kWide - 1 ? kWide - 1 : int(r);
        float z = a.z + (from + 0.5f - a.x) * dzx + (y + 0.5f - a.y) * dzy;
        for (float *at = &cells[y][from], *last = &cells[y][to]; at <= last; ++at, z += dzx) if (z > *at) *at = z;
    }
}

inline Cell onScreen(const Cell &c) { float z = over(c.z); return {c.x * z, c.y * z, z}; }
}

int hideDrawn;

void hideBegin(const float m[4][4], float x, float y, float w, float h) {
    const float across = kWide / w, down = kHigh / h;
    memset(cells, 0, sizeof(cells));
    for (int i = 0; i < 4; ++i) {
        view[i][0] = (m[i][0] - x * m[i][3]) * across;
        view[i][1] = (m[i][1] - y * m[i][3]) * down;
        view[i][2] = m[i][2];
        view[i][3] = m[i][3];
    }
}

namespace {
struct Extent { float left, right, top, bottom, nearest; };

// The box on the screen. False: part of it is in front of the near plane.
inline bool extent(const float low[3], const float high[3], Extent &e) {
    float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f, nearest = 0;
    for (int i = 0; i < 8; ++i) {
        const Cell c = place((i & 1 ? high : low)[0], (i & 2 ? high : low)[1], (i & 4 ? high : low)[2]);
        if (c.z < kFront) return false;
        const float z = over(c.z), x = c.x * z, y = c.y * z;
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
        if (z > nearest) nearest = z;
    }
    e = {left, right, top, bottom, nearest};
    return true;
}

bool covered(const Extent &e) {
    // one cell more on every side, as the middle of a cell speaks for all of it, and more for the step to the next picture
    const int x0 = e.left < kMore ? 0 : int(e.left - kMore), x1 = e.right > kWide - 1 - kMore ? kWide - 1 : int(e.right + kMore);
    const int y0 = e.top < kMore ? 0 : int(e.top - kMore), y1 = e.bottom > kHigh - 1 - kMore ? kHigh - 1 : int(e.bottom + kMore);
    if (x0 > x1 || y0 > y1 || x1 < 0 || y1 < 0) return false;       // beside the view: not our matter
    const float nearest = e.nearest * (1 / kCloser);
    for (int y = y0; y <= y1; ++y) for (const float *at = &cells[y][x0], *last = &cells[y][x1]; at <= last; ++at) if (*at < nearest) return false;
    return true;
}

void draw(const Map &map, const Surface &s, bool both) {
    static Cell flat[320], raw[320];        // on the screen; before the division, for what crosses the near plane
    if (s.verts > 320) return;
    const Vertex *v = map.vertex(s.vert);
    ++hideDrawn;
    bool cut = false;
    for (int i = 0; i < s.verts; ++i) {
        const Cell c = place(v[i].p[0] * 0.25f, v[i].p[1] * 0.25f, v[i].p[2] * 0.25f);
        raw[i] = c;
        if (c.z < kFront) { cut = true; flat[i].z = -1; } else flat[i] = onScreen(c);
    }
    const uint16_t *index = &map.indexes[s.index];
    for (int i = 0, start = 0; i < s.indexes; ++i) {
        if (i >= start + 2) {
            const int k[3] = {index[i - 2] & 0x7fff, index[i - 1] & 0x7fff, index[i] & 0x7fff};
            const Cell *c = nullptr;
            Cell out[4];
            int n = 3;
            if (cut && (flat[k[0]].z < 0 || flat[k[1]].z < 0 || flat[k[2]].z < 0)) {
                n = 0;
                for (int j = 0; j < 3; ++j) {
                    const Cell &a = raw[k[j]], &b = raw[k[j == 2 ? 0 : j + 1]];
                    if (a.z >= kFront) out[n++] = flat[k[j]];
                    if ((a.z >= kFront) != (b.z >= kFront)) {
                        const float t = (kFront - a.z) / (b.z - a.z);
                        out[n++] = onScreen({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, kFront});
                    }
                }
                c = out;
            }
            if (n >= 3) {
                const Cell &p = c ? out[0] : flat[k[0]], &q = c ? out[1] : flat[k[1]], &r = c ? out[2] : flat[k[2]];
                const float turn = (q.x - p.x) * (r.y - p.y) - (r.x - p.x) * (q.y - p.y);
                if (both || ((i - start) & 1 ? -turn : turn) > 0) {
                    fill(p, q, r);
                    if (n == 4) fill(p, r, out[3]);
                }
            }
        }
        if (index[i] & 0x8000) start = i + 1;
    }
}
}

void hideDraw(const Map &map, const Surface &s, bool both) {
    ready();
    draw(map, s, both);
}

bool hidden(const Surface &s) {
    const float low[3] = {s.low[0] * 0.25f, s.low[1] * 0.25f, s.low[2] * 0.25f}, high[3] = {s.high[0] * 0.25f, s.high[1] * 0.25f, s.high[2] * 0.25f};
    return hidden(low, high);
}

bool hidden(const float low[3], const float high[3]) {
    Extent e;
    ready();
    return extent(low, high, e) && covered(e);
}
