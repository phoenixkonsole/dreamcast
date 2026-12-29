// Zeichnen der Neonstadt, Kapitel 8. Gehört in den namenlosen Raum von render.cpp.
// Häuser und Boden tragen ihr fertiges Licht aus tools/make_neon.py; Umsturz und
// Stromausfall rechnet mooded() hinein. Die Reklame leuchtet additiv und spiegelt
// sich auf dem nassen Asphalt: gespiegelte Punkte, auf den Boden vorgezogen.

struct Sign { float x, y, z, hx, hy, hz, nx, ny, u0, v0, u1, v1; uint32_t c, flags; float a, b; };
enum { FLICKER = 1, SCREENED = 2, TWOSIDED = 4, FACING = 8 };
const Sign *signs8;
int signCount;
Mesh street8[6][3], car8[3], flyer8[3];         // neon::COUPE bis AIRCON, Verkehr, Drohne
constexpr Air NEON_AIR{0xff2c2840, 18, 172, {.92f, .92f, .98f}, {.96f, .98f, 1.04f}};
// Beim Raketenstart steht die dunkle Stadt vor einem brennenden Himmel
inline float blazing(const Game &g) { return g.era == neon::FALLOUT ? int(clamp((g.stageTime - 7) / 9, 0, 1) * 16) / 16.f : 0; }
Air neonAir(const Game &g) {
    Air a = NEON_AIR;
    const float w = int(clamp(g.crimson, 0, 1) * 8) / 8.f, o = int(clamp(g.outage, 0, 1) * 8) / 8.f;
    a.horizon = dim(blend(NEON_AIR.horizon, 0xff401820, w), uint32_t(256 * (1 - .6f * o)));
    a.horizon = blend(a.horizon, 0xff4c2214, blazing(g));
    if (g.era == neon::RIDE) { a.fog = 30; a.far = 190; }
    if (g.era >= neon::SUMMIT) { a.fog = 26; a.far = 185; }
    return a;
}
int neonHour(const Game &g) { return int(blazing(g) * 16) * 1024 + int(clamp(g.crimson, 0, 1) * 8) + 16 * int(clamp(g.outage, 0, 1) * 8) + 256 * (g.era == neon::RIDE) + 512 * (g.era >= neon::SUMMIT); }

// Farbe des Lichts an einem Ort, aus dem Boden abgelesen; in 16 Stufen, damit skin() seine Farbtafeln behält
void setHue(uint32_t c) {
    const uint32_t r = (c >> 16 & 255) * 15 / 255, g = (c >> 8 & 255) * 15 / 255, b = (c & 255) * 15 / 255;
    hueKey = r << 8 | g << 4 | b;
    hue8 = Vec{float(r), float(g), float(b)} * (1.15f / 15);
}
uint32_t lightColor(Vec p) {
    uint32_t c = 0xff7c86a8;
    if (p.z < 30) {
        const int i = int(clamp(p.x / world.cell + .5f, 0, world.n)), j = int(clamp(p.y / world.cell + .5f, 0, world.n));
        const uint32_t s = world.ground[j * (world.n + 1) + i].top;
        auto k = [&](int at, uint32_t base) { const uint32_t v = base + ((s >> at) & 255) * 215 / 256; return (v > 255 ? 255 : v) << at; };
        c = 0xff000000 | k(16, 74) | k(8, 78) | k(0, 96);
    }
    return moody ? mooded(c) : c;
}
// Jeder Passant trägt eine andere Farbe, sonst liefen lauter Doppelgänger herum
constexpr uint32_t DYES[] = {0xffffffff, 0xffe8c0a4, 0xffb0dcd0, 0xffe8dcb4, 0xffc4c0f0, 0xffc4c4c4, 0xfff0b8b8};
uint32_t dye = 0xffffffff;
uint32_t dyed(uint32_t c, uint32_t d) {
    auto k = [&](int at) { return ((c >> at & 255) * (d >> at & 255) / 255) << at; };
    return 0xff000000 | k(16) | k(8) | k(0);
}
uint32_t dyeOf(int k, bool robot) { return robot ? 0xffffffff : DYES[k * 5 % 7]; }
void hueAt(Vec p) { setHue(dye == 0xffffffff ? lightColor(p) : dyed(lightColor(p), dye)); }

void openNeon() {
    size_t size;
    const uint8_t *d = asset("signs.dat", size);
    signCount = 0;
    if (!d) return;
    memcpy(&signCount, d + 4, 4);
    signs8 = reinterpret_cast<const Sign *>(d + 8);
}

__attribute__((noinline, optimize("O2"))) void drawLot8(const Lot &l, bool near, const Blaze *blaze, int count) {
    const uint8_t *d = townData + (near ? l.near : l.far);
    uint32_t parts;
    memcpy(&parts, d, 4);
    d += 4;
    const float deep = air.fog + (air.far - air.fog) * .66f;
    for (uint32_t k = 0; k < parts; ++k) {
        const uint32_t *head = reinterpret_cast<const uint32_t *>(d);
        const uint32_t points = head[1], groups = head[2];
        const MeshVertex *v = reinterpret_cast<const MeshVertex *>(d + 12);
        const Mat mat = Mat(MESH_MAT[head[0]]);
        d = reinterpret_cast<const uint8_t *>(v + points);
        for (uint32_t q = 0, first = 0; q < groups; ++q) {
            const float *n = reinterpret_cast<const float *>(d);
            const uint16_t *size = reinterpret_cast<const uint16_t *>(d + 16);
            const uint32_t end = first + size[1];
            d += 20 + size[0] * 2;
            if (n[0] * view.o.x + n[1] * view.o.y + n[2] * view.o.z <= n[3]) { first = end; continue; }
            bool whole = true;
            for (; first < end; ++first) {
                const MeshVertex &p = v[first];
                Screen s = project({p.x, p.y, p.z});
                if (s.d > deep) {       // Ferne Häuser verschwinden nie ganz: der Dunst nimmt ab hier kaum noch zu
                    const float n = (deep + (s.d - deep) * .02f) / s.d;
                    s.x *= n; s.y *= n; s.d *= n;
                }
                uint32_t c = moody ? mooded(p.c) : p.c;
                float glow = 0;
                for (int b = 0; b < count; ++b) {
                    const float x = p.x - blaze[b].at.x, y = p.y - blaze[b].at.y, z = p.z - blaze[b].at.z, r = 1 - (x * x + y * y + z * z) * blaze[b].r2;
                    if (r > 0) glow += r * r * blaze[b].k;
                }
                if (glow > .01f) c = warmed(c, glow > 1 ? 1 : glow);
                finish(ready[first], s.x, s.y, s.d, p.u, p.v, 0xff000000 | c, whole);
            }
            drawStrips(mat, size + 2, whole);
        }
    }
}

ALONE void drawLots8(const Game &g) {
    for (int k = 0; k < shownCount; ++k) {
        const Lot &l = lots[shown[k].lot];
        const Vec lo{l.lo[0], l.lo[1], l.lo[2]}, hi{l.hi[0], l.hi[1], l.hi[2]};
        if (coveredBox(lo, hi)) { ++stats.hidden; continue; }
        Blaze blaze[3];
        int count = 0;
        const int most = !shown[k].lit ? 0 : shown[k].near && ease > .6f ? 3 : 1;
        auto add = [&](Vec at, float bright, float reach) {
            const float x = fmaxf(fmaxf(lo.x - at.x, at.x - hi.x), 0), y = fmaxf(fmaxf(lo.y - at.y, at.y - hi.y), 0), z = fmaxf(fmaxf(lo.z - at.z, at.z - hi.z), 0);
            if (count < most && x * x + y * y + z * z < reach * reach) blaze[count++] = {at, bright * flicker, 1 / (reach * reach)};
        };
        for (const Blast &b : g.blast) if (b.age < .8f) add(b.pos, 1.3f * (1 - b.age), 8 + b.size * 3);
        for (const Fire &f : g.fire) if (f.size > 0) add(f.pos + Vec{0, 0, .8f}, .6f + .15f * f.size, 5.5f + f.size * 4);
        drawLot8(l, shown[k].near, blaze, count);
    }
}

// Smog über der Stadt, dahinter Türme bis zum Rand der Welt
ALONE void drawNeonSky(const Game &g) {
    loadMatrix(view);
    const float w = warm8, off = clamp(g.outage, 0, 1), lit8 = blazing(g);
    const uint32_t low = air.horizon, k = moodAll;
    const struct { float el; uint32_t c; } band[] = {{-.6f, low}, {.03f, low}, {.20f, dim(blend(0xff201e34, 0xff34121a, w), k)}, {.55f, dim(blend(0xff12131f, 0xff1c0a10, w), k)}, {1.55f, dim(blend(0xff080a12, 0xff0c0508, w), k)}};
    constexpr int SEG = 16;
    const float bolt = sinf(g.time * .37f) * sinf(g.time * 1.31f + 1), storm = bolt > .93f ? (.5f + .5f * sinf(g.time * 57)) * (bolt - .93f) * 9 : 0;      // Wetterleuchten
    for (int b = 0; b < 4; ++b) for (int half = 0; half < 2; ++half) {
        Point p[SEG + 2];
        for (int q = 0; q <= SEG / 2; ++q) for (int e = 0; e < 2; ++e) {
            const float a = 2 * PI * (q + half * SEG / 2) / SEG, el = band[b + 1 - e].el;
            const float burn = clamp(1 - fabsf(el) * 1.9f, 0, 1) * (.10f + .10f * w) * (.8f + .2f * sinf(a * 3 + 1)) * (1 - off) + flash * .25f + lit8 * clamp(1 - fabsf(el) * .8f, 0, 1) * (.42f + .14f * sinf(a * 4 + g.time * .7f));
            uint32_t c = warmed(band[b + 1 - e].c, clamp(burn, 0, 1));
            if (storm > 0) c = blend(c, 0xff9098c8, storm * .5f * (.5f + .5f * sinf(a + g.time * .1f)));
            p[q * 2 + e] = {project(view.o + dirOf(a, el) * 600), 0, 0, c};
        }
        emit(M_SKY, p, SEG + 2);
    }
    for (int q = 0; q < 34; ++q) {
        const float r1 = fabsf(sinf(q * 12.9898f)) * 43.7585f, r2 = fabsf(sinf(q * 78.233f)) * 24.634f, r3 = fabsf(sinf(q * 39.425f)) * 13.758f;
        const float a = q * (2 * PI / 34) + (r1 - floorf(r1)) * .12f, d = 250 + 190 * (r2 - floorf(r2)), wide = 16 + 26 * (r3 - floorf(r3)), high = 60 + d * (.16f + .40f * (r1 - floorf(r1)));
        const Vec o{160.5f + cosf(a) * d, 150 + sinf(a) * d, -20}, s = Vec{-sinf(a), cosf(a), 0} * wide;
        if (!visible(o + Vec{0, 0, high * .5f}, high * .6f + wide)) continue;
        const uint32_t dark = dim(blend(0xff8a88a2, 0xff9a5058, w), k), light = dim(blend(0xffc0b8d8, 0xffd07070, w), k);
        const float u = floorf(wide / 15) + .5f, t = floorf(high / 32) + .5f, depth = air.fog + (air.far - air.fog) * (.72f + .07f * (r2 - floorf(r2)));
        // Vorgezogen auf eine Tiefe, in der der Dunst sie noch nicht ganz verschluckt
        auto at = [&](Vec v) { Screen q = project(v); if (q.d > NEAR) { const float n = depth / d; q.x *= n; q.y *= n; q.d *= n; } return q; };
        const Point p[4] = {{at(o - s), 0, t, light}, {at(o - s + Vec{0, 0, high}), 0, 0, dark}, {at(o + s), u, t, light}, {at(o + s + Vec{0, 0, high}), u, 0, dark}};
        emit(M_TOWERS, p, 4);
        if (off < .5f && q % 2) billboard(M_GLOW, o + Vec{0, 0, high + 2}, 3.2f, sinf(g.time * 2 + q) > .2f ? 0xe0ff3028 : 0x40ff3028);
    }
    if (off < .5f) for (int q = 0; q < 4; ++q) {        // Scheinwerfer im Smog
        const float a = q * 1.7f + .4f * sinf(g.time * .21f + q * 2), e = .9f + .25f * sinf(g.time * .17f + q);
        const Vec o{160.5f + 200 * cosf(q * 1.6f + .6f), 150 + 200 * sinf(q * 1.6f + .6f), 30};
        segment(M_BEAM, o, o + dirOf(a, e) * 320, 7, w > .5f ? 0x50ff5040 : 0x4890b0ff, 0);
    }
}

// Bodenpunkt, an dem man p gespiegelt sieht
inline Screen mirrored(Vec p, float eye) {
    const float h = p.z - neon::SOIL, k = eye / (eye + h) * .985f;
    Screen s = project({p.x, p.y, neon::SOIL - h});
    s.x *= k; s.y *= k; s.d *= k;
    return s;
}

ALONE void drawSigns8(const Game &g) {
    loadMatrix(view);
    const float t = g.time, eye = view.o.z - neon::SOIL, off = clamp(g.outage, 0, 1);
    const bool wet = !inRing && eye > .3f && eye < 12;
    if (off >= 1) return;
    const Vec side = unit(Vec{view.r.x, view.r.y, 0});
    for (int k = 0; k < signCount; ++k) {
        const Sign &q = signs8[k];
        const float dx = view.o.x - q.x, dy = view.o.y - q.y, dz = view.o.z - q.z, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > air.far * air.far) continue;
        if (!(q.flags & (TWOSIDED | FACING)) && dx * q.nx + dy * q.ny <= 0) continue;
        const float d = sqrtf(d2), half = q.flags & FACING ? q.hx : fabsf(q.hx) + fabsf(q.hy), r = half + q.hz;
        const Vec at{q.x, q.y, q.z}, base{q.x, q.y, neon::SOIL};
        const bool seen = visible(at, r), gleam = wet && d < 58 && q.z - q.hz < neon::SOIL + 20 && visible(base, 3 + r);
        if (!seen && !gleam) continue;
        if (d > 7) { const Vec b{half, half, q.hz}; if (coveredBox(at - b, at + b)) continue; }
        float on = 1 - off;
        if (q.flags & FLICKER || (warm8 > 0 && k * 37 % 10 < 3)) on *= sinf(t * 13 + k * 7) + sinf(t * 29.3f + k) > (warm8 > 0 ? .2f : -1.1f) ? 1 : .18f;
        if (q.flags & SCREENED) on *= .84f + .16f * sinf(t * 1.9f + k);
        on *= clamp(1.12f - d / air.far, 0, 1);
        uint32_t c = q.c & 0xffffff;
        if (warm8 > 0) c = blend(c, mooded(q.c | 0x300000), warm8) & 0xffffff;
        const uint32_t a = uint32_t(on * 255) << 24;
        const float turned = q.flags & TWOSIDED && dx * q.hy - dy * q.hx < 0 ? -1 : 1;      // Fahnen liest man von beiden Seiten richtig herum
        const Vec h = q.flags & FACING ? side * q.hx : Vec{q.hx, q.hy, 0} * turned, z{0, 0, q.hz};
        if (seen) {
            const Point p[4] = {{project(at - h - z), q.u0, q.v1, a | c}, {project(at - h + z), q.u0, q.v0, a | c}, {project(at + h - z), q.u1, q.v1, a | c}, {project(at + h + z), q.u1, q.v0, a | c}};
            emit(M_NEON, p, 4);
            if (d < 80 || r > 3) billboard(M_GLOW, at + Vec{q.nx * .25f, q.ny * .25f, 0}, fminf(r * 1.5f, 16), uint32_t(on * (r > 6 ? 58 : 74)) << 24 | c);
        }
        if (gleam) {
            const float lo = fmaxf(q.z - q.hz - neon::SOIL, 0) * .5f, hi = (q.z + q.hz - neon::SOIL) * 1.3f + .4f, fade = on * clamp(1.2f - d / 58, 0, 1);
            const Vec w = side * (fminf(half, 4) * 1.15f + .12f + d * .006f);
            const uint32_t b = uint32_t(fade * 105) << 24 | c;
            const Point p[4] = {{mirrored(base - w + Vec{0, 0, lo}, eye), 0, 0, b}, {mirrored(base - w + Vec{0, 0, hi}, eye), 0, 1, b}, {mirrored(base + w + Vec{0, 0, lo}, eye), 1, 0, b}, {mirrored(base + w + Vec{0, 0, hi}, eye), 1, 1, b}};
            emit(M_GLOW, p, 4);
            if (d < 30) {
                const uint32_t e = uint32_t(fade * 84) << 24 | c;
                const Vec o1 = side * (.10f * sinf(t * 2.7f + k)), o2 = side * (.10f * sinf(t * 3.3f + k * 2));
                const Point f[4] = {{mirrored(at - h - z + o1, eye), q.u0, q.v1, e}, {mirrored(at - h + z + o2, eye), q.u0, q.v0, e}, {mirrored(at + h - z + o1, eye), q.u1, q.v1, e}, {mirrored(at + h + z + o2, eye), q.u1, q.v0, e}};
                emit(M_NEON, f, 4);
            }
        }
    }
}

void vehicle(const Mesh &m, Vec at, Vec f, Vec l, Vec u, float s) {
    hueAt(at);
    loadMatrix(view, f * s, l * s, u * s, at);
    drawMesh(m, 256, 9, glowAt(at.x, at.y));
    loadMatrix(view);
}

void lamps(Vec at, Vec f, Vec l, float s, float bright) {       // vorn weiß, hinten rot, unten blau
    const bool away = dot(f, view.o - at) < 0;
    for (int q = -1; q < 2; q += 2) billboard(M_GLOW, at + f * (away ? -2.3f * s : 2.3f * s) + l * (.7f * s * q) + Vec{0, 0, .55f * s}, (away ? .55f : .9f) * s, uint32_t(230 * bright) << 24 | (away ? 0xff2818 : 0xd8ecff));
    billboard(M_GLOW, at, 1.7f * s, uint32_t(100 * bright) << 24 | 0x40a0ff);
}

// Verkehr über den Straßen, allein aus der Zeit
ALONE void drawTraffic(const Game &g) {
    struct Lane { Vec a, b, c; float speed; };
    static constexpr Lane LANES[] = {
        {{24, 118, 22}, {150, 118, 24}, {264, 118, 22}, 15}, {{264, 112, 28}, {150, 112, 30}, {24, 112, 28}, 17}, {{60, 180, 25}, {150, 180, 27}, {240, 180, 25}, 14}, {{240, 174, 33}, {150, 174, 34}, {60, 174, 33}, 19},
        {{165, 20, 17}, {165, 166, 21}, {236, 176, 20}, 13}, {{66, 177, 38}, {156, 166, 37}, {156, 20, 35}, 18}, {{24, 115, 44}, {150, 115, 46}, {264, 115, 44}, 24}};
    if (g.era >= neon::SUMMIT) return;
    const bool war = warm8 > .5f;
    int lane = 0;
    for (const Lane &n : LANES) {
        ++lane;
        const float l1 = length(n.b - n.a), l2 = length(n.c - n.b), all = l1 + l2;
        for (int k = 0; k < 6; ++k) {
            if (war && (k + lane) % 3) continue;
            const float w = g.time * n.speed * (war ? 1.6f : 1) / all + k / 6.f + .03f * sinf(k * 5.f + lane), s = (w - floorf(w)) * all;
            const Vec d = s < l1 ? (n.b - n.a) * (1 / l1) : (n.c - n.b) * (1 / l2);
            Vec at = s < l1 ? n.a + d * s : n.b + d * (s - l1);
            at.z += .5f * sinf(g.time * 1.3f + k * 3 + lane);
            const float r = length(at - view.o);
            if (r > air.far || !visible(at, 3) || hidden(at, 2, 1.5f)) continue;
            const float ends = clamp(fminf(s, all - s) * .1f, 0, 1);
            if (r < 75 && ends > .5f) { const Vec f = unit(d), left = unit(cross({0, 0, 1}, f)); vehicle(car8[r < 22 ? 1 : 2], at, f, left, cross(f, left), 1); }
            lamps(at, d, unit(cross({0, 0, 1}, d)), 1 + r * .008f, ends * clamp(1.2f - r / air.far, 0, 1));
        }
    }
}

// Das Lichtbild über dem Platz: sie lächelt, bis VESTA fertig gerechnet hat
ALONE void drawHologram(const Game &g) {
    if (g.era >= neon::SUMMIT || g.outage > .5f) return;
    const Vec at{160.5f, 226, 9};
    const float d = flat(at, view.o);
    if (d > 165 || !visible(at + Vec{0, 0, 12}, 15) || hidden(at, 5, 24)) return;
    static Soldier m;
    m = Soldier{};
    m.who = ENEMY; m.active = m.ours = m.woman = true; m.kind = Soldier::FOLK; m.look = 2; m.pos = at;
    m.yaw = -PI / 2 + .35f * sinf(g.time * .23f);
    const float glitch = sinf(g.time * 1.7f) * sinf(g.time * 5.3f + 2);
    const float k = (glitch > .82f || (warm8 > 0 && sinf(g.time * 37) > .7f) ? .35f : .95f) * clamp(1.3f - d / 150, 0, 1);
    setHue(warm8 > .5f ? 0xff000000 | uint32_t(255 * k) << 16 | uint32_t(34 * k) << 8 | uint32_t(30 * k) : 0xff000000 | uint32_t(105 * k) << 16 | uint32_t(200 * k) << 8 | uint32_t(255 * k));
    colossal = 13.5f;
    drawSoldier(m, g.time, g.heli);
    colossal = 0;
    loadMatrix(view);
    const uint32_t c = warm8 > .5f ? 0xff3020 : 0x40b8ff;
    billboard(M_GLOW, at + Vec{0, 0, 13}, 17, uint32_t(60 * k) << 24 | c);
    segment(M_BEAM, at - Vec{0, 0, 7}, at + Vec{0, 0, 24}, 6.5f, uint32_t(110 * k) << 24 | c, 0);
    for (int q = 0; q < 5; ++q) {                       // Zeilen laufen durch das Bild
        const float w = g.time * .11f + q * .2f, z = (w - floorf(w)) * 25;
        const Vec o = at + Vec{0, 0, z}, s = unit(Vec{view.r.x, view.r.y, 0}) * 5.5f;
        const uint32_t e = uint32_t(60 * k) << 24 | c;
        const Point p[4] = {{project(o - s), 0, .5f, e}, {project(o - s + Vec{0, 0, .16f}), 0, .5f, e}, {project(o + s), 1, .5f, e}, {project(o + s + Vec{0, 0, .16f}), 1, .5f, e}};
        emit(M_GLOW, p, 4);
    }
}

void post8(Vec at, float w, float h, uint32_t c, float top = 1) {      // Mast aus drei sichtbaren Seiten
    for (int k = 0; k < 4; ++k) {
        const Vec n = k == 0 ? Vec{1, 0, 0} : k == 1 ? Vec{0, 1, 0} : k == 2 ? Vec{-1, 0, 0} : Vec{0, -1, 0}, s{-n.y * w, n.x * w, 0};
        if (dot(n, view.o - at - n * w) <= 0) continue;
        const uint32_t b = dim(c, k & 1 ? 255 : 170);
        const Vec o = at + n * w, u = at + n * (w * top) + Vec{0, 0, h};
        const Corner q[4] = {{o - s, 0, 0, b}, {u - s * top, 0, 0, b}, {o + s, 0, 0, b}, {u + s * top, 0, 0, b}};
        strip(M_PLAIN, q, 4);
    }
}

// Was auf der Straße steht, Wagen, Läufer, Drohnen, Relais
ALONE void drawNeon(const Game &g) {
    using namespace neon;
    loadMatrix(view);
    static constexpr struct { float near, reach, r, scale; } size[6] = {{12, 90, 2.6f, 1}, {12, 90, 2.8f, 1}, {7, 60, 1.4f, 1}, {14, 90, 5.5f, .6f}, {15, 90, 6, .62f}, {8, 55, 1.2f, 1}};
    for (const Site &s : SITES) if (s.kind <= AIRCON && s.kind != NOODLES) {
        const auto &q = size[s.kind];
        const float d = flat({s.x, s.y}, view.o);
        const Vec at{s.x, s.y, s.y > 240 ? ROOF : SOIL};
        if (d > q.reach || fabsf(at.z - view.o.z) > 60 || !visible(at + Vec{0, 0, q.r * .4f}, q.r) || hidden(at, q.r * .8f, s.kind == GATEWAY ? 5 : q.r)) continue;
        const Mesh *m = street8[s.kind];
        const int level = d < q.near * ease || !m[1].parts ? 0 : d < q.near * 3 || !m[2].parts ? 1 : 2;
        const float c = cosf(s.yaw), n = sinf(s.yaw);
        vehicle(m[level], at, {c, n, 0}, {-n, c, 0}, {0, 0, 1}, q.scale);
        if (s.kind == VENDING && g.outage < .5f) billboard(M_GLOW, at + Vec{c * .3f, n * .3f, 1.2f}, 1.5f, 0x6040c0ff);
    }
    const Heli &h = g.heli;
    if (h.here) {
        const float d = length(h.pos - view.o);
        if (g.riding() || (d < air.far && visible(h.pos, 4))) {
            vehicle(street8[ATRA][d < 14 ? 0 : 1], h.pos, h.f, h.l, h.u, 1);
            if (!g.riding()) lamps(h.pos, h.f, h.l, 1, 1);
            else for (int k = -1; k < 2; k += 2) billboard(M_GLOW, h.at({-1.7f, .9f * k, .1f}), 1.1f, 0x8050b0ff);
        }
    }
    for (int n = 0; n < STRIDERS; ++n) {
        const Strider &w = g.strider[n];
        if (!w.active || flat(w.pos, view.o) > air.far) continue;
        hueAt(w.pos);
        drawStrider(w, g.time);
        loadMatrix(view);
        const Vec e = w.eye();
        if (w.fall <= 0) {
            const float c = clamp(w.charge, 0, 1), s = w.burst > 0 ? 2.4f : w.open ? .7f + 1.5f * c : .45f;
            billboard(M_GLOW, e, s * (1 + .12f * sinf(g.time * 40)), w.open ? 0xffff3820 : 0xc0ff2010);
            if (w.open) billboard(M_GLOW, e, s * .4f, 0xffffd8c0);
            if (w.charge > .12f) {                      // der Zielstrahl verrät, wo es gleich brennt
                const Vec m{w.mark.x, w.mark.y, world.land(w.mark.x, w.mark.y) + .1f};
                segment(M_GLOW, e, m, .03f + .05f * c, 0xc0ff3020, 0xc0ff3020);
                billboard(M_GLOW, m, 1.2f + .4f * sinf(g.time * 22), uint32_t(120 + 110 * c) << 24 | 0xff3020);
            }
            if (w.burst > 0) {
                const Vec m{w.mark.x, w.mark.y, world.land(w.mark.x, w.mark.y) + .1f};
                segment(M_BEAM, e, m, .75f, 0xffff2818, 0xffff4020);
                segment(M_BEAM, e, m, .28f, 0xffffb090, 0xffffe0c0);
                billboard(M_GLOW, m, 3.4f, 0xffff6030);
                billboard(M_GLOW, m, 1.2f, 0xffffffff);
            }
            if (g.era == RIDE && sinf(g.time * 9 + n * 4) > .3f) billboard(M_GLOW, e - Vec{0, 0, 1.4f}, 2, 0xc0ff6040);
        }
    }
    for (int k = 0; k < DRONES; ++k) {
        const Drone &d = g.drone[k];
        if (!d.active) continue;
        const float r = length(d.pos - view.o);
        if (r > air.far || !visible(d.pos, 1.3f)) continue;
        const Vec to = (g.riding() ? h.pos + Vec{0, 0, 1} : g.eye()) - d.pos, f = unit(Vec{to.x, to.y, to.z * .4f}), l0 = unit(cross({0, 0, 1}, f)), u0 = cross(f, l0);
        const float c = cosf(d.roll), s = sinf(d.roll);
        vehicle(flyer8[r < 9 ? 0 : r < 24 ? 1 : 2], d.pos, f, l0 * c + u0 * s, u0 * c - l0 * s, 1.5f);
        if (d.health > 0) billboard(M_GLOW, d.pos + f * .7f, .45f + r * .006f, 0xffff2820);
        else { flame(d.pos - Vec{0, 0, .4f}, .6f, 1.4f, g.time * 15 + k * 4, 0xffffffff); billboard(M_GLOW, d.pos, 1.8f, 0xa0ff8030); }
    }
    if (view.o.z > 60) for (int k = 0; k < RELAYS; ++k) {
        const Vec &q = RELAY[k];
        if (!visible(q, 4)) continue;
        const float d = length(q - view.o);
        const bool alive = g.relay[k] > 0;
        const uint32_t c = tinted(0xffa8a8b8, tintOf(1, 0));
        post8({q.x, q.y, ROOF}, .42f, q.z - ROOF - .8f, c, .55f);
        post8({q.x, q.y, q.z - .8f}, .60f, .22f, c);
        if (alive) {
            const float beat = .8f + .2f * sinf(g.time * 6 + k * 2);
            post8({q.x, q.y, q.z + .55f}, .5f, .16f, c, .4f);
            for (int s = 0; s < 4; ++s) { const Vec o{q.x + (s & 1 ? .42f : -.42f), q.y + (s & 2 ? .42f : -.42f), q.z - .6f}; segment(M_PLAIN, o, o + Vec{0, 0, 1.2f}, .04f, c, c); }
            billboard(M_GLOW, q, 2.0f * beat, 0xffff2818);
            billboard(M_GLOW, q, .75f, 0xffffc8b0);
            segment(M_BEAM, q, q + Vec{0, 0, 70}, 1.1f, 0xa0ff3020, 0x00ff3020);
        } else for (int s = 0; s < 4; ++s) {
            float t = g.time * .3f + s * .25f + k * .1f;
            t -= floorf(t);
            if (d < 60) billboard(M_SMOKE, q + Vec{t, t * .5f, 5 * t}, .5f + 1.6f * t, uint32_t((1 - t) * clamp(t * 8, 0, 1) * 170) << 24 | 0x2a282c, s + t);
        }
    }
    drawTraffic(g);
    drawHologram(g);
}

// ------------------------------------------------------------ Menschen und Diener

struct Look { float yaw; int who; bool robot; };
Look lookOf(const Game &g, int k) {
    const Extra &e = g.extra[k];
    const int who = k < neon::PEDS ? g.walker[k].look : int(neon::SERVANT);
    float yaw = k * 1.3f;
    if (e.fall <= 0 && e.mode != 1 && e.mode != 2 && flat(e.post, e.pos) > .05f) yaw = atan2f(e.post.y - e.pos.y, e.post.x - e.pos.x);
    if (k >= neon::PEDS && (e.mode == 3 || e.speed < .3f)) yaw = atan2f(g.me.pos.y - e.pos.y, g.me.pos.x - e.pos.x);
    if (e.sink > 0) yaw = atan2f(g.me.pos.y - e.pos.y, g.me.pos.x - e.pos.x);
    return {yaw, who, who == neon::SERVANT};
}

void pickFolk(const Game &g, int most) {
    stood = 0;
    const float near = 10 * ease;
    for (int k = 0; k < neon::PEDS + neon::HORDE; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active) continue;
        const float dx = e.pos.x - view.o.x, dy = e.pos.y - view.o.y, d2 = dx * dx + dy * dy;
        if (d2 > near * near || !visible(e.pos + Vec{0, 0, 1}, 1.2f)) continue;
        const float d = sqrtf(d2) + (e.fall > 1 ? 4 : 0);
        int at = stood < most ? stood++ : most;
        if (at == most && (!most || close5[most - 1].d <= d)) continue;
        if (at == most) --at;
        while (at > 0 && close5[at - 1].d > d) { close5[at] = close5[at - 1]; --at; }
        close5[at] = {d, k};
    }
}

void drawFolk(const Game &g) {
    for (int q = 0; q < stood; ++q) {
        const int k = close5[q].k;
        const Extra &e = g.extra[k];
        const Look l = lookOf(g, k);
        const bool armed = l.robot && (warm8 > 0 || k >= neon::PEDS);
        Soldier &m = standin[k % STANDINS];
        m = Soldier{};
        m.who = ENEMY;
        m.kind = armed ? Soldier::RIFLEMAN : Soldier::FOLK;
        m.fight = armed;
        m.active = true;
        m.pos = e.pos;
        m.yaw = l.yaw;
        m.speed = e.fall > 0 ? 0 : e.speed;
        m.phase = e.phase;
        m.look = uint8_t(l.who);
        m.ours = !l.robot;
        m.woman = l.who == 2;
        m.fall = clamp(e.fall * 2.2f, 0, 1);
        m.side = k & 1 ? 1 : -1;
        m.crouch = e.mode == 2 ? 1 : 0;
        m.ready = e.sink > 0 || e.mode == 3 ? 1 : 0;
        m.flash = e.sink > 0 ? .05f : 0;
        dye = dyeOf(k, l.robot);
        drawSoldier(m, g.time, g.heli);
        dye = 0xffffffff;
    }
}

// Ein Bild aus tools/make_crowd.py 8: je Gestalt zehn Felder, dahinter die Diener im Anschlag
void image8(Vec at, int cell, bool flip, uint32_t c, const Vec &side) {
    float u = (cell & 7) * .125f + .002f, w = u + .121f;
    const float v = (cell >> 3) * .125f + .002f;
    if (flip) { const float o = u; u = w; w = o; }
    const Vec o = at - Vec{0, 0, .12f}, up{0, 0, 2.4f};
    const Corner q[4] = {{o - side, u, v + .121f, c}, {o - side + up, u, v, c}, {o + side, w, v + .121f, c}, {o + side + up, w, v, c}};
    strip(M_CROWD, q, 4);
}

int cellOf(int who, float rel, float phase, bool walks, bool aims, bool lying, bool panic) {
    const float a = fabsf(rel);
    const int face = a < 1.08f ? 0 : a < 2.1f ? 1 : 2;
    if (lying) return who * 10 + 9;
    if (aims) return (who == 3 ? 59 : 50) + face;
    if (panic && who < 3) return who ? 62 : 63;
    if (!walks) return who * 10 + face * 3 + 2;
    const int step = int(phase * 4) & 3;
    if (who == neon::SERVANT && step & 1) return 53 + face * 2 + (step >> 1);
    return who * 10 + face * 3 + (who == neon::SERVANT ? step >> 1 : int(phase * 2) & 1);
}

ALONE void drawCrowd8(const Game &g) {
    loadMatrix(view);
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * 1.2f;
    const bool deep = (g.era == neon::BARRICADE || g.era == neon::WALKERS);
    for (int k = 0; k < neon::PEDS + neon::HORDE; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active) continue;
        const float dx = e.pos.x - view.o.x, dy = e.pos.y - view.o.y, d2 = dx * dx + dy * dy;
        if (d2 < 3.2f || d2 > air.far * air.far || (d2 < 121 && isClose(k)) || !visible(e.pos + Vec{0, 0, 1}, 1.4f)) continue;
        const float d = sqrtf(d2);
        if (d > 9 && hidden(e.pos, .5f, 2)) continue;
        const Look l = lookOf(g, k);
        const bool lying = e.fall > .4f, war = warm8 > 0 && l.robot;
        const float rel = wrap(atan2f(-dy, -dx) - l.yaw);
        const uint32_t s = dyed(lightColor(e.pos), dyeOf(k, l.robot)), c = 0xff000000 | warmed(s, glowAt(e.pos.x, e.pos.y) * .6f);
        image8(e.pos, cellOf(l.who, rel, e.phase, e.speed > .3f, e.sink > 0 || e.mode == 3, lying, e.mode == 2), rel < 0 && !lying, c, side);
        if (deep && k >= neon::PEDS && !lying && d > 16 && k * 37 % 100 < ease * 120) for (int n = 1; n < 3; ++n) {      // dahinter kommen noch mehr
            const Vec o = e.pos + Vec{1.1f * sinf(k * 1.7f + n), 21.f * n + 1.3f * sinf(k * 2.3f), 0};
            if (o.y > 236 || !visible(o + Vec{0, 0, 1}, 1.4f)) continue;
            image8(o, cellOf(4, rel, e.phase + k * .1f, true, false, false, false), rel < 0, 0xff000000 | lightColor(o), side);
            if (k & 1) billboard(M_GLOW, o + Vec{0, 0, 1.68f}, .22f, 0xffff2010);
        }
        if (l.robot && !lying && d < 70) billboard(M_GLOW, e.pos + Vec{0, 0, 1.68f}, .10f + d * .004f, war || k >= neon::PEDS ? 0xffff2010 : 0xc050c0ff);
        if (e.sink > 0) { const Vec o = e.pos + Vec{cosf(l.yaw) * .8f, sinf(l.yaw) * .8f, 1.4f}; billboard(M_GLOW, o, .9f, 0xffff4028); billboard(M_GLOW, o, .35f, 0xffffffff); }
        if (d < 24 * ease && !lying) {
            const Vec o{e.pos.x, e.pos.y, e.pos.z + .04f};
            const Corner q[4] = {{o + Vec{-.5f, -.5f, 0}, 0, 0, 0x90000008}, {o + Vec{.5f, -.5f, 0}, 1, 0, 0x90000008}, {o + Vec{-.5f, .5f, 0}, 0, 1, 0x90000008}, {o + Vec{.5f, .5f, 0}, 1, 1, 0x90000008}};
            strip(M_SHADOW, q, 4);
        }
    }
}

// Ferne Kämpfer als Bild, wie distant() in Kapitel 4
bool distant8(const Soldier &m) {
    const float d = flat(m.pos, view.o);
    if (d < 30 * fmaxf(ease, .5f) || (m.ours && m.woman) || (m.fall > 0 && m.fall < 1) || m.ride) return false;
    if (!visible(m.pos + Vec{0, 0, 1}, 1.4f) || hidden(m.pos, .5f, 2)) return true;
    const float rel = wrap(atan2f(view.o.y - m.pos.y, view.o.x - m.pos.x) - m.yaw);
    loadMatrix(view);
    image8(m.pos, cellOf(m.ours ? 3 : 4, rel, m.phase, m.speed > .4f, m.fight && m.speed <= .4f, m.fall >= 1, false), rel < 0 && m.fall <= 0, 0xff000000 | lightColor(m.pos), unit(Vec{view.r.x, view.r.y, 0}) * 1.2f);
    if (!m.ours && m.fall <= 0) billboard(M_GLOW, m.pos + Vec{0, 0, 1.68f}, .10f + d * .004f, 0xffff2010);
    if (m.flash > 0) billboard(M_GLOW, m.pos + Vec{cosf(m.yaw) * .8f, sinf(m.yaw) * .8f, 1.4f}, .9f, m.ours ? 0xff50d8ff : 0xffff4028);
    return true;
}

// ------------------------------------------------------------ Luft: Regen, Dampf, Raketen

ALONE void drawRain(const Game &g) {
    const float t = g.time;
    const bool roofed = flat(g.me.pos, neon::STOOL) < 3 && view.o.z < 10, ride = g.riding();
    const uint32_t tone = blend(0xffb8d0f0, 0xffff9080, warm8 * .7f) & 0xffffff;
    const float land = world.land(view.o.x, view.o.y);
    const Vec wind = ride ? g.heli.vel * -.8f + Vec{0, 0, -13} : Vec{1.6f, .9f, -15};
    const float len = length(wind);
    const int count = int(170 * clamp(ease * 1.2f, .5f, 1));
    constexpr float W = 15, H = 10;
    auto part = [](float v) { return v - floorf(v); };
    for (int k = 0; k < count; ++k) {
        const float r1 = part(sinf(k * 12.9898f) * 43.7f), r2 = part(sinf(k * 78.233f) * 57.1f), r3 = part(sinf(k * 39.425f) * 31.3f);
        const Vec o{view.o.x + (part(r1 + (wind.x * t - view.o.x) / W) - .5f) * W, view.o.y + (part(r2 + (wind.y * t - view.o.y) / W) - .5f) * W, view.o.z + (part(r3 + (wind.z * t - view.o.z) / H) - .5f) * H};
        if (o.z < land) continue;
        const Vec d = o - view.o;
        const float f = dot(d, view.f);
        if (f < 1 || (roofed && f < 4) || (ride && f < 3)) continue;
        segment(M_BEAM, o, o - wind * (.55f / len + (ride ? .4f / len : 0)), .005f + f * .0011f, 0x78000000 | tone, 0x18000000 | tone);
    }
    if (ride || view.o.z > land + 9) return;
    for (int k = 0; k < 46; ++k) {                      // Ringe, wo die Tropfen aufschlagen
        const float life = .42f, q = t / life + k * .37f, n = floorf(q), a = q - n;
        const float r1 = part(sinf(n * 12.9898f + k * 4.1f) * 43.7f), r2 = part(sinf(n * 78.233f + k * 9.7f) * 57.1f), dist = 1.5f + 10 * r1, turn = atan2f(view.f.y, view.f.x) + (r2 - .5f) * 1.7f;
        const Vec o{view.o.x + cosf(turn) * dist, view.o.y + sinf(turn) * dist, land + .03f};
        if (roofed && dist < 4) continue;
        const float s = .03f + .10f * a;
        const uint32_t c = uint32_t((1 - a) * 150) << 24 | tone;
        const Point p[4] = {{project(o + Vec{-s, -s, 0}), 514 / 1024.f, 898 / 1024.f, c}, {project(o + Vec{-s, s, 0}), 514 / 1024.f, 1022 / 1024.f, c}, {project(o + Vec{s, -s, 0}), 638 / 1024.f, 898 / 1024.f, c}, {project(o + Vec{s, s, 0}), 638 / 1024.f, 1022 / 1024.f, c}};
        emit(M_NEON, p, 4);
    }
}

ALONE void drawNeonAir(const Game &g) {
    using namespace neon;
    loadMatrix(view);
    static constexpr Vec VENT[] = {{106.3f, 82.6f, 1.2f}, {58, 58}, {48, 70}, {68, 72.5f}, {84, 69}, {104, 73}, {112.5f, 95}, {118, 113}, {137, 76}, {153, 66}, {168, 84}, {154, 100}, {166, 119}, {128.5f, 142}, {155, 152}, {166, 172}, {158, 198}, {202, 140}, {206, 80}, {42.7f, 96}, {86.2f, 48}};
    if (view.o.z < 40) for (const Vec &v : VENT) {
        const Vec o = v + Vec{0, 0, SOIL};
        const float d = flat(o, view.o);
        if (d > 60 || !visible(o + Vec{0, 0, 2}, 3) || (d > 8 && hidden(o, 1, 4))) continue;
        const uint32_t c = lightColor(o) & 0xffffff;
        for (int k = 0; k < 4; ++k) {
            float t = g.time * .22f + k * .25f + v.x * .37f;
            t -= floorf(t);
            billboard(M_SMOKE, o + Vec{t * 1.4f, t * .8f, .2f + 3.6f * t}, .35f + 1.5f * t, uint32_t((1 - t) * clamp(t * 6, 0, 1) * 78) << 24 | c, v.x + k + t);
        }
    }
    for (const Missile &r : g.missile) if (r.age >= 0) {
        if (r.age > 12 || !visible(r.pos - Vec{0, 0, 20}, 40)) continue;
        const Vec tail{0, 0, -1};
        segment(M_PLAIN, r.pos, r.pos + Vec{0, 0, 3.4f}, .32f, 0xffa8a8b0, 0xffd8d8e0);
        segment(M_GLOW, r.pos, r.pos + tail * 9, 1.1f, 0xffffe0a0, 0x00ff6010);
        billboard(M_GLOW, r.pos, 9, 0x90ff9040);
        billboard(M_GLOW, r.pos, 2.6f, 0xffffffff);
        for (int k = 1; k < 7; ++k) billboard(M_SMOKE, r.pos + tail * (k * 7.f), 1.2f + k * .8f, uint32_t(150 - k * 20) << 24 | (k < 3 ? 0xc89060 : 0x605860), k + r.pos.x);
    }
    if (g.era == FALLOUT) {
        for (int k = 0; k < 150 && g.stageTime > 7; ++k) {       // ringsum am Horizont steigen sie auf, Welle um Welle
            const float s = g.stageTime - 7 - sqrtf(k * 1.9f) - .3f * (k % 7);
            if (s < 0) continue;
            const float lean = .05f * sinf(k * 7.3f), a = k * 2.39996f, near = .6f + .4f * sinf(k * 3.1f);
            auto way = [&](float t) { t = fmaxf(t, 0); const float e = .01f + (.030f * t + .0042f * t * t) * (.7f + .5f * near); return dirOf(a + lean * e * e * 6, e); };
            const Vec d = way(s);
            if (d.z > .97f || dot(d, view.f) < .3f) continue;
            const float big = .7f + .8f * near;
            sprite(M_GLOW, d, 500, 9 * big, 0xffffb868);
            sprite(M_GLOW, d, 499, 3 * big, 0xffffffff);
            const Vec p1 = way(s - 1.1f), p2 = way(s - 2.6f), p3 = way(s - 4.6f);
            segment(M_BEAM, view.o + d * 500, view.o + p1 * 500, 2.1f * big, 0xe0ffc080, 0x90d08050);
            segment(M_BEAM, view.o + p1 * 500, view.o + p2 * 500, 2.6f * big, 0x90d08050, 0x50906048);
            segment(M_BEAM, view.o + p2 * 500, view.o + p3 * 500, 3.2f * big, 0x50906048, 0x00604840);
        }
        static constexpr struct { float at, a; } HIT[] = {{29, .5f}, {31, 2.6f}, {32.6f, 1.45f}, {34, -1.2f}, {35.2f, 3.6f}};
        for (const auto &h : HIT) {                      // die ersten schlagen hinter dem Horizont ein
            const float s = g.stageTime - h.at;
            if (s < 0) continue;
            const Vec d = dirOf(h.a, .03f + .012f * s);
            if (dot(d, view.f) < -.2f) continue;
            const float f = expf(-s * .9f);
            sprite(M_GLOW, d, 500, 160 + 240 * f, uint32_t(90 + 160 * f) << 24 | 0xffd0a0);
            const float up = .20f * (1 - expf(-s * .55f)), wide = .10f * (1 - expf(-s * .5f));      // Stiel und Hut
            const uint32_t thick = uint32_t(clamp(s * 1.5f, 0, 1) * 225) << 24;
            for (int k = 0; k < 6; ++k) sprite(M_SMOKE, dirOf(h.a + .006f * sinf(k * 2.f + s), .005f + up * k / 6), 495, 11 + 2.5f * (k == 0) * wide * 60, thick | (blend(0xffd07840, 0xff7a4438, k / 6.f) & 0xffffff));
            for (int k = 0; k < 11; ++k) {
                const float q = k * .5712f + s * .2f;
                sprite(M_SMOKE, dirOf(h.a + wide * sinf(q), up + wide * .38f * cosf(q) + .012f), 492 + 6 * cosf(q * 2), 15 + 190 * wide, thick | (cosf(q) > .2f ? 0xe89a68 : 0x984c34));
            }
            sprite(M_GLOW, d, 490, 40 * f + 10, 0xffffffff);
        }
    }
    drawRain(g);
}

void rideHud(const Game &g) {
    const Player &m = g.me;
    text(36, 408, "Wagen", 0xc0e8e4c8, .7f);
    rect(M_FILL, 36, 432, 154, 12, 100, 0x80101410);
    rect(M_FILL, 38, 434, 150 * clamp(g.heli.hull, 0, 100) / 100, 8, 101, g.heli.hull < 30 ? 0xffd04028 : 0xff70c8e8);
    char line[24];
    snprintf(line, sizeof line, "%d", m.clip);
    text(604 - width(line, 1.1f), 422, line, m.clip < 5 ? 0xfff09060 : 0xfff0f0d8, 1.1f);
    const float gap = 8 + m.kick * 7;
    for (int k = 0; k < 4; ++k) {
        const float dx = k == 0 ? -gap - 8 : k == 1 ? gap : -1, dy = k == 2 ? -gap - 8 : k == 3 ? gap : -1;
        rect(M_FILL, 320 + dx, 240 + dy, k < 2 ? 8 : 2, k < 2 ? 2 : 8, 100, 0xc080e0ff);
    }
    if (g.stageTime < 9) text(320, 34, neon::GOALS[neon::RIDE], uint32_t(clamp(9 - g.stageTime, 0, 1) * 255) << 24 | 0xf4e8b0, 1, true);
}

void neonBars(const Game &g) {
    using namespace neon;
    auto bar = [&](const char *name, float v, uint32_t c) {
        text(320, 408, name, 0xffe8c8c0, .75f, true);
        rect(M_FILL, 200, 434, 240, 10, 100, 0x80101410);
        rect(M_FILL, 202, 436, 236 * clamp(v, 0, 1), 6, 101, c);
    };
    if (g.era == WALKERS && g.strider[0].active && g.strider[0].fall <= 0) bar("Läufer", g.strider[0].health / 1500, g.strider[0].open ? 0xffffa040 : 0xffb03028);
    if (g.era == SUMMIT) {
        text(320, 408, "Relais", 0xffe8c8c0, .75f, true);
        for (int k = 0; k < RELAYS; ++k) {
            rect(M_FILL, 200 + k * 82.f, 434, 76, 10, 100, 0x80101410);
            rect(M_FILL, 202 + k * 82.f, 436, 72 * clamp(g.relay[k] / 520, 0, 1), 6, 101, 0xffd03828);
        }
    }
}
