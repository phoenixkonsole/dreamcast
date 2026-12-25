#include "world.h"
#include <cstring>
#include "story.h"

World world, maps[2];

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

float World::height(float x, float y) const {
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
    for (int k = 0; k < blockCount; ++k) {          // zur nächsten Wand hinaus
        const Block &q = blocks[k];
        float dx = p.x - q.x, dy = p.y - q.y, u = dx * q.c + dy * q.s, v = dy * q.c - dx * q.s;
        float a = q.a + radius - fabsf(u), b = q.b + radius - fabsf(v);
        if (a <= 0 || b <= 0) continue;
        if (a < b) u += u < 0 ? -a : a; else v += v < 0 ? -b : b;
        p.x = q.x + u * q.c - v * q.s;
        p.y = q.y + u * q.s + v * q.c;
    }
}

bool World::cover(Vec p) const {
    int found = 0;
    nearPlants(*this, p, 2.2f, [&](const Plant &q) {
        if (q.kind != FERN && q.kind != TUFT && q.kind != BROADLEAF && q.kind != SHRUB) return;
        float dx = q.x - p.x, dy = q.y - p.y;
        found += dx * dx + dy * dy < 2.2f * 2.2f;
    });
    return found > 0;
}

float World::trace(Vec o, Vec d, float range) const {
    float hit = range;
    for (float t = 1; t < range; t += t < 30 ? .7f : 2) {
        Vec p = o + d * t;
        float ground = height(p.x, p.y);
        if (p.z < ground) { hit = t; break; }
        bool wall = false;
        for (int k = 0; k < blockCount && !wall; ++k) {
            const Block &q = blocks[k];
            float dx = p.x - q.x, dy = p.y - q.y;
            wall = p.z < ground + q.h && fabsf(dx * q.c + dy * q.s) < q.a && fabsf(dy * q.c - dx * q.s) < q.b;
        }
        if (wall) { hit = t; break; }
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
            float top = (q.kind == BOULDER ? 1.0f : q.kind == TREE ? 11.f : q.kind == GIANT ? 16.f : 6.f) * q.scale * .01f;
            if (off < r && z < top) hit = along;
        });
    return hit;
}
