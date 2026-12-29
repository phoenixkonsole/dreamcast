#include "world.h"
#include <cstring>
#include "ice.h"
#include "story.h"

World world, maps[10];

static_assert(sizeof(Ground) == 12 && sizeof(Plant) == 16, "Dateiformat");

bool World::load(const uint8_t *d, size_t size) {
    uint32_t count;
    if (size < 16 || memcmp(d, "SPW1", 4)) return false;
    memcpy(&n, d + 4, 4); memcpy(&cell, d + 8, 4); memcpy(&count, d + 12, 4);
    if (n == 0 || n > 512 || n % CHUNK) return false;
    chunks = n / CHUNK;
    size_t points = (n + 1) * (n + 1) * sizeof(Ground), index = (chunks * chunks + 1) * 4;
    if (size != 16 + points + index + count * sizeof(Plant)) return false;
    ground = reinterpret_cast<const Ground *>(d + 16);
    first = reinterpret_cast<const uint32_t *>(d + 16 + points);
    plants = reinterpret_cast<const Plant *>(d + 16 + points + index);
    return true;
}

float Mound::at(float px, float py) const {
    const float dx = fabsf(px - x), d = fmaxf(dx, fabsf(py - y));
    float z = -100;
    if (d < base) {
        int k = 0;
        while (k + 1 < tiers && d < half(k + 1)) ++k;
        z = ground + (k + 1) * height / tiers;
    }
    if (dx < stair && py > foot && py < y) z = fmaxf(z, ground + fminf((py - foot) * slope(), height));
    return z;
}

float World::height(float x, float y) const {
    if (lid.at) if (const int k = ice::slabAt({x, y}); k >= 0) return lid.cracks > lid.at[k] ? -1.1f : 0;
    const float h = land(x, y);
    if (deckCount) return fmaxf(h, deck(x, y));
    return mound ? fmaxf(h, mound->at(x, y)) : h;
}

bool World::passable(Vec from, Vec to) const {
    const float d = flat(from, to), h = height(to.x, to.y);
    if (h < -1.5f) return false;
    if (deckCount && (deck(to.x, to.y) > -50 || deck(from.x, from.y) > -50)) return h - from.z < .5f;      // Stufen ja, Mauern nein
    if (onMound(to.x, to.y)) {              // die Wangen der Treppe halten auf, von außen kommt man hinein
        const bool side = fabsf(from.x - mound->x) < mound->stair && fabsf(to.x - mound->x) >= mound->stair;
        if (side && to.y > mound->foot + 1.5f && to.y < mound->y - mound->top - .5f) return false;
        return h - from.z < .45f;
    }
    return !(d > 1e-4f && h - from.z > .35f && normal(to.x, to.y).z < .72f) && !(d > 1e-4f && normal(to.x, to.y).z < .66f && h > from.z);
}

float World::land(float x, float y) const {
    float fx = clamp(x / cell, 0, n - .001f), fy = clamp(y / cell, 0, n - .001f);
    int i = int(fx), j = int(fy);
    float u = fx - i, v = fy - j;
    // dieselbe Diagonale wie beim Zeichnen
    float a = vertex(i, j), b = vertex(i + 1, j), c = vertex(i, j + 1), d = vertex(i + 1, j + 1);
    return v > u ? a + (c - a) * v + (d - c) * u : a + (b - a) * u + (d - b) * v;
}

Vec World::normal(float x, float y) const {
    float e = 1.2f;
    return unit({height(x - e, y) - height(x + e, y), height(x, y - e) - height(x, y + e), 2 * e});
}

template <class F> static void nearPlants(const World &w, Vec p, float r, F f) {
    float s = w.cell * World::CHUNK;
    int x0 = int(clamp((p.x - r) / s, 0, w.chunks - 1)), x1 = int(clamp((p.x + r) / s, 0, w.chunks - 1));
    int y0 = int(clamp((p.y - r) / s, 0, w.chunks - 1)), y1 = int(clamp((p.y + r) / s, 0, w.chunks - 1));
    for (int j = y0; j <= y1; ++j) for (int i = x0; i <= x1; ++i)
        for (uint32_t k = w.first[j * w.chunks + i]; k < w.first[j * w.chunks + i + 1]; ++k) f(w.plants[k]);
}

static float trunk(const Plant &p) {
    float s = p.scale * .01f;
    switch (p.kind) {
        case PALM: return .28f * s;
        case TREE: return .55f * s;
        case GIANT: return .95f * s;
        case HORSETAIL: return .14f * s;
        case BAMBOO: return .34f * s;
        case BOULDER: return 1.15f * s;
        case FIR: return .26f * s;
        case SNAG: return .30f * s;
        case CRAG: return 1.2f * s;
        case OAK: return .60f * s;
        case MAPLE: return .30f * s;
        case BIRCH: return .20f * s;
        default: return 0;
    }
}

void World::push(Vec &p, float radius) const {
    auto away = [&](float x, float y, float r) {
        float dx = p.x - x, dy = p.y - y, d2 = dx * dx + dy * dy;
        r += radius;
        if (d2 >= r * r) return;
        float d = sqrtf(d2);
        if (d < .001f) { p.x += r; return; }
        p.x = x + dx * r / d; p.y = y + dy * r / d;
    };
    nearPlants(*this, p, radius + 3.5f, [&](const Plant &q) {
        float r = trunk(q);
        if (r > 0) away(q.x, q.y, r);
        if (q.kind == LOG) {                          // liegender Stamm: Kreise entlang der Achse
            float a = q.rot * (2 * PI / 255), s = q.scale * .01f;
            for (float t = -3; t < 3.1f; t += .75f) away(q.x + cosf(a) * t * s, q.y + sinf(a) * t * s, .42f * s);
        }
    });
    nearBlocks(p, [&](const Block &q) {             // zur nächsten Wand hinaus
        if (p.z > q.top - .6f) return;
        float dx = p.x - q.x, dy = p.y - q.y, u = dx * q.c + dy * q.s, v = dy * q.c - dx * q.s;
        float a = q.a + radius - fabsf(u), b = q.b + radius - fabsf(v);
        if (a <= 0 || b <= 0) return;
        if (a < b) u += u < 0 ? -a : a; else v += v < 0 ? -b : b;
        p.x = q.x + u * q.c - v * q.s;
        p.y = q.y + u * q.s + v * q.c;
    });
}

bool World::cover(Vec p) const {
    int found = 0;
    nearPlants(*this, p, 2.2f, [&](const Plant &q) {
        if (q.kind != FERN && q.kind != TUFT && q.kind != BROADLEAF && q.kind != SHRUB && q.kind != CORN && q.kind != WEED) return;
        float dx = q.x - p.x, dy = q.y - p.y;
        found += dx * dx + dy * dy < 2.2f * 2.2f;
    });
    return found > 0;
}

bool World::solid(Vec p) const {
    const float ground = height(p.x, p.y);
    if (p.z < ground) return true;
    bool hit = false;
    nearBlocks(p, [&](const Block &q) {
        const float dx = p.x - q.x, dy = p.y - q.y;
        hit |= p.z < fminf(ground + q.h, q.top) && fabsf(dx * q.c + dy * q.s) < q.a && fabsf(dy * q.c - dx * q.s) < q.b;
    });
    if (hit) return true;
    nearPlants(*this, p, 1.6f, [&](const Plant &q) {
        const float r = trunk(q), dx = p.x - q.x, dy = p.y - q.y;
        hit |= r > 0 && dx * dx + dy * dy < r * r && p.z < q.z + (q.kind == BOULDER ? 1.0f : q.kind == CRAG ? 2.2f : 9.f) * q.scale * .01f;
    });
    return hit;
}

float World::trace(Vec o, Vec d, float range) const {
    float hit = range;
    // Kästen genau schneiden: auch eine dünne Mauer darf keine Kugel durchlassen
    for (int k = 0; k < blockCount; ++k) {
        const Block &q = blocks[k];
        const float dx = o.x - q.x, dy = o.y - q.y, r = q.a + q.b + .01f, off = dx * d.y - dy * d.x;
        if (off * off > r * r) continue;
        const float u = dx * q.c + dy * q.s, v = dy * q.c - dx * q.s, du = d.x * q.c + d.y * q.s, dv = d.y * q.c - d.x * q.s;
        float in = .05f, out = hit;
        auto slab = [&](float at, float dir, float half) {
            if (fabsf(dir) < 1e-5f) { if (fabsf(at) > half) out = -1; return; }
            const float a = (-half - at) / dir, b = (half - at) / dir;
            in = fmaxf(in, fminf(a, b));
            out = fminf(out, fmaxf(a, b));
        };
        slab(u, du, q.a);
        slab(v, dv, q.b);
        if (in >= out) continue;
        const Vec p = o + d * in, e = o + d * out;
        const float top = fminf(height(q.x, q.y) + q.h, q.top);
        if (p.z < top) hit = in;
        else if (e.z < top && d.z < 0) hit = in + (p.z - top) / -d.z;
    }
    for (float t = 1; t < hit; t += t < 30 ? .7f : 2) {
        const Vec p = o + d * t;
        if (p.z < height(p.x, p.y)) { hit = t; break; }
    }
    float s = cell * CHUNK, flat2 = d.x * d.x + d.y * d.y;
    if (flat2 < 1e-4f) return hit;
    for (float t = 0; t < hit + s; t += s)
        nearPlants(*this, o + d * t, s * .6f, [&](const Plant &q) {
            float r = trunk(q);
            if (r <= 0) return;
            float dx = q.x - o.x, dy = q.y - o.y, along = (dx * d.x + dy * d.y) / flat2;
            if (along < .3f || along > hit) return;
            float off = fabsf(dx * d.y - dy * d.x) / sqrtf(flat2), z = o.z + d.z * along - q.z;
            float top = (q.kind == BOULDER ? 1.0f : q.kind == CRAG ? 2.2f : q.kind == TREE ? 11.f : q.kind == GIANT ? 16.f : 6.f) * q.scale * .01f;
            if (off < r && z < top) hit = along;
        });
    return hit;
}
