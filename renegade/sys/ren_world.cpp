// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_world.h"
#include "ren_data.h"

namespace {
constexpr float kRadius = .35f, kStepUp = .6f, kGravity = 9.8f;
constexpr int kMostNear = 400;
struct Near { Vec a, b, c, n; };
Near around[kMostNear];
int nearby;

inline Vec cornerAt(int i) { const int16_t *p = level.corners.data + i * 3; return {p[0] * kStep, p[1] * kStep, p[2] * kStep}; }

void collect(Vec low, Vec high) {
    int lo[3] = {int(floorf(low.x / kStep)), int(floorf(low.y / kStep)), int(floorf(low.z / kStep))};
    int hi[3] = {int(ceilf(high.x / kStep)), int(ceilf(high.y / kStep)), int(ceilf(high.z / kStep))};
    nearby = 0;
    for (uint32_t i = 0; i < level.nodes.count;) {
        const Node &n = level.nodes[i];
        if (n.low[0] > hi[0] || n.high[0] < lo[0] || n.low[1] > hi[1] || n.high[1] < lo[1] || n.low[2] > hi[2] || n.high[2] < lo[2]) { i = n.next; continue; }
        for (int k = 0; k < n.count; ++k) {
            const Triangle &t = level.triangles[n.first + k];
            if (!(t.flags & SOLID_BODY) || nearby == kMostNear) continue;
            const int16_t *p[3];
            for (int j = 0; j < 3; ++j) p[j] = level.corners.data + t.corner[j] * 3;
            bool out = false;
            for (int j = 0; j < 3; ++j)
                out |= (p[0][j] > hi[j] && p[1][j] > hi[j] && p[2][j] > hi[j]) || (p[0][j] < lo[j] && p[1][j] < lo[j] && p[2][j] < lo[j]);
            if (out) continue;
            Near &m = around[nearby++];
            m.a = cornerAt(t.corner[0]); m.b = cornerAt(t.corner[1]); m.c = cornerAt(t.corner[2]);
            m.n = unit(cross(m.b - m.a, m.c - m.a));
        }
        ++i;
    }
}

Vec closest(const Near &t, Vec p) {
    Vec ab = t.b - t.a, ac = t.c - t.a, ap = p - t.a;
    float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return t.a;
    Vec bp = p - t.b;
    float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return t.b;
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return t.a + ab * (d1 / (d1 - d3));
    Vec cp = p - t.c;
    float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return t.c;
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return t.a + ac * (d2 / (d2 - d6));
    float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return t.b + (t.c - t.b) * ((d4 - d3) / (d4 - d3 + d5 - d6));
    float s = 1 / (va + vb + vc);
    return t.a + ab * (vb * s) + ac * (vc * s);
}

// The highest ground between two heights.
bool groundAt(float x, float y, float top, float bottom, float &z, Vec &normal) {
    bool found = false;
    for (int i = 0; i < nearby; ++i) {
        const Near &t = around[i];
        if (fabsf(t.n.z) < .3f) continue;
        float d = (t.b.x - t.a.x) * (t.c.y - t.a.y) - (t.c.x - t.a.x) * (t.b.y - t.a.y);
        if (fabsf(d) < 1e-7f) continue;
        float u = ((x - t.a.x) * (t.c.y - t.a.y) - (t.c.x - t.a.x) * (y - t.a.y)) / d, v = ((t.b.x - t.a.x) * (y - t.a.y) - (x - t.a.x) * (t.b.y - t.a.y)) / d;
        if (u < -.001f || v < -.001f || u + v > 1.001f) continue;
        float h = t.a.z + u * (t.b.z - t.a.z) + v * (t.c.z - t.a.z);
        if (h > top || h < bottom) continue;
        found = true;
        bottom = z = h;
        normal = t.n.z < 0 ? t.n * -1 : t.n;
    }
    return found;
}

void pushOut(Body &b) {
    float heights[3] = {kStepUp + kRadius * .8f, b.height * .6f, b.height - kRadius};
    for (int round = 0; round < 2; ++round) {
        bool moved = false;
        for (float h : heights) {
            for (int i = 0; i < nearby; ++i) {
                const Near &t = around[i];
                Vec c = {b.at.x, b.at.y, b.at.z + h};
                float plane = dot(t.n, c - t.a);
                if (fabsf(plane) > kRadius) continue;
                Vec d = c - closest(t, c);
                float l = length(d);
                if (l >= kRadius) continue;
                Vec n = l > .001f ? d * (1 / l) : t.n;
                if (fabsf(n.z) > .8f) {                     // ceiling or a slope under the knee
                    if (n.z < 0 && b.speed.z > 0) b.speed.z = 0;
                    continue;
                }
                float f = 1 / flat(n);
                n = {n.x * f, n.y * f, 0};
                b.at += n * (kRadius - l + .002f);
                float into = b.speed.x * n.x + b.speed.y * n.y;
                if (into < 0) { b.speed.x -= n.x * into; b.speed.y -= n.y * into; }
                moved = true;
            }
        }
        if (!moved) break;
    }
}
}

bool worldRay(Vec from, Vec to, int mask, Hit *hit, int ignore) {
    constexpr float s = 1 / kStep;
    Vec o = from * s, d = (to - from) * s;
    Vec inverse = {1 / (fabsf(d.x) > 1e-6f ? d.x : 1e-6f), 1 / (fabsf(d.y) > 1e-6f ? d.y : 1e-6f), 1 / (fabsf(d.z) > 1e-6f ? d.z : 1e-6f)};
    float best = 1;
    bool found = false;
    Vec normal{0, 0, 1};
    int owner = 0;
    for (uint32_t i = 0; i < level.nodes.count;) {
        const Node &n = level.nodes[i];
        float a = (n.low[0] - 1 - o.x) * inverse.x, b = (n.high[0] + 1 - o.x) * inverse.x;
        float enter = smaller(a, b), leave = larger(a, b);
        a = (n.low[1] - 1 - o.y) * inverse.y; b = (n.high[1] + 1 - o.y) * inverse.y;
        enter = larger(enter, smaller(a, b)); leave = smaller(leave, larger(a, b));
        a = (n.low[2] - 1 - o.z) * inverse.z; b = (n.high[2] + 1 - o.z) * inverse.z;
        enter = larger(enter, smaller(a, b)); leave = smaller(leave, larger(a, b));
        if (leave < 0 || enter > leave || enter > best) { i = n.next; continue; }
        for (int k = 0; k < n.count; ++k) {
            const Triangle &t = level.triangles[n.first + k];
            if (!(t.flags & mask) || (ignore && t.owner == ignore)) continue;
            const int16_t *p = level.corners.data + t.corner[0] * 3, *q = level.corners.data + t.corner[1] * 3, *r = level.corners.data + t.corner[2] * 3;
            Vec e = {float(q[0] - p[0]), float(q[1] - p[1]), float(q[2] - p[2])}, f = {float(r[0] - p[0]), float(r[1] - p[1]), float(r[2] - p[2])};
            Vec h = cross(d, f);
            float det = dot(e, h);
            if (fabsf(det) < 1e-3f) continue;
            float inv = 1 / det;
            Vec g = {o.x - p[0], o.y - p[1], o.z - p[2]};
            float u = dot(g, h) * inv;
            if (u < 0 || u > 1) continue;
            Vec w = cross(g, e);
            float v = dot(d, w) * inv;
            if (v < 0 || u + v > 1) continue;
            float at = dot(f, w) * inv;
            if (at < 0 || at >= best) continue;
            best = at;
            found = true;
            if (!hit) return true;
            normal = cross(e, f);
            owner = t.owner;
        }
        ++i;
    }
    if (hit) {
        normal = unit(normal);
        if (dot(normal, d) > 0) normal = normal * -1;
        *hit = {best, from + (to - from) * best, normal, owner};
    }
    return found;
}

void worldMove(Body &b, float seconds) {
    Vec go = {b.speed.x * seconds, b.speed.y * seconds, 0};
    float far = flat(go);
    collect({b.at.x - far - .6f, b.at.y - far - .6f, b.at.z - 1.2f - fabsf(b.speed.z) * seconds}, {b.at.x + far + .6f, b.at.y + far + .6f, b.at.z + b.height + .8f});
    int steps = 1 + int(far / .2f);
    float part = seconds / steps;
    for (int i = 0; i < steps; ++i) {
        b.at.x += b.speed.x * part;
        b.at.y += b.speed.y * part;
        if (!b.ground) {
            b.speed.z -= kGravity * part;
            b.at.z += b.speed.z * part;
        }
        pushOut(b);
        float z;
        Vec n{0, 0, 1};
        // on the ground: up a step or down one; in the air: only what is under the feet
        float below = b.ground ? .5f : larger(0, -b.speed.z * part) + .02f;
        if (b.speed.z <= 0 && groundAt(b.at.x, b.at.y, b.at.z + kStepUp, b.at.z - below, z, n)) {
            if (n.z < .6f) {                // too steep: slides down
                b.at.x += n.x * 3 * part;
                b.at.y += n.y * 3 * part;
            }
            b.at.z = z;
            b.ground = true;
            b.speed.z = 0;
        } else b.ground = false;
    }
    if (b.at.z < -60) { b.at.z = -60; b.ground = true; b.speed.z = 0; }
}

Vec placeAt(int i) { const Place &p = level.places[i]; return {p.p[0] / 64.f, p.p[1] / 64.f, p.p[2] / 64.f}; }

static int inColumn(int x, int y, float z, float up, float down) {
    const Ways &w = level.ways[0];
    if (x < 0 || y < 0 || x >= w.wide || y >= w.deep) return -1;
    const uint16_t *cell = level.cells.data + y * w.wide + x;
    int best = -1;
    float least = 1e9f;
    for (int i = cell[0]; i < cell[1]; ++i) {
        float d = level.places[i].p[2] / 64.f - z;
        if (d > up || d < -down) continue;
        if (fabsf(d) < least) { least = fabsf(d); best = i; }
    }
    return best;
}

int placeOf(Vec at) {
    const Ways &w = level.ways[0];
    int x = int(floorf(at.x - w.x)), y = int(floorf(at.y - w.y));
    int i = inColumn(x, y, at.z, 1.3f, 1.6f);
    if (i >= 0) return i;
    float least = 1e9f;
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
            int k = inColumn(x + dx, y + dy, at.z, 1.6f, 3);
            if (k < 0) continue;
            Vec d = placeAt(k) - at;
            float l = dot(d, d);
            if (l < least) { least = l; i = k; }
        }
    return i;
}

int placeNext(int place, int goal) {
    static const int8_t dx[8] = {1, 1, 0, -1, -1, -1, 0, 1}, dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    const Ways &w = level.ways[0];
    int d = level.goals[size_t(goal) * w.places + place];
    if (d > 7) return -1;
    Vec p = placeAt(place);
    return inColumn(int(floorf(p.x - w.x)) + dx[d], int(floorf(p.y - w.y)) + dy[d], p.z, 1.2f, 2.6f);
}
