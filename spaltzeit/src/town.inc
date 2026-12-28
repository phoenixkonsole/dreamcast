// Zeichnen von Camelot, Kapitel 4. Gehört in den namenlosen Raum von render.cpp.
// Häuser und Mauern kommen aus city.dat (Aufbau: tools/make_city.py). Jeder Punkt
// trägt seine Eigenfarbe und den festen Fackelschein; Tageszeit, Flackern und
// Brände kommen hier dazu.

struct Lot { float lo[3], hi[3]; uint32_t near, far, cover, covers; };
struct Cover { float x, y, c, s, a, b, z; };
struct Torch { float x, y, z, size; };
const uint8_t *townData;
const Lot *lots;
const Cover *townCover;
const Torch *torches;
int lotCount, torchCount;
Mesh engine[3], sweep[3], wares[6][3];          // Tribok und Wurfarm, Dinge aus city::SITES

void openTown() {
    size_t size;
    townData = asset("city.dat", size);
    if (!townData) townData = asset("neon.dat", size);
    if (!townData) townData = asset("ring.dat", size);
    lotCount = torchCount = 0;
    townGlow = nullptr;
    if (!townData) return;
    int h[8];
    memcpy(h, townData, 32);
    const int tiles = h[7] / World::CHUNK * (h[7] / World::CHUNK) + 1;
    size_t at = 32 + (h[1] + h[2]) * 32 + (tiles + tiles % 2 + h[3]) * 2 + h[7] * h[7];
    townGlow = townData + at;
    at = (at + (h[7] + 1) * (h[7] + 1) + 3) & ~size_t(3);
    torches = reinterpret_cast<const Torch *>(townData + at);
    torchCount = h[4];
    lots = reinterpret_cast<const Lot *>(torches + torchCount);
    lotCount = h[5];
    townCover = reinterpret_cast<const Cover *>(lots + lotCount);
}

// Mauern und Häuser als gedrehte Platten auf Traufhöhe. Was hinter der Kamera
// liegt, wird abgeschnitten; je Bildspalte gilt die Tiefe, in der sie die Platte verlässt.
void coverTurned(const Cover &q) {
    if (q.z < view.o.z + .1f) return;
    const float ex = view.o.x - q.x, ey = view.o.y - q.y;
    if (fabsf(ex * q.c + ey * q.s) < q.a + .3f && fabsf(ey * q.c - ex * q.s) < q.b + .3f) return;       // die Kamera steckt darin
    Vec p[4];
    Screen s[6];
    int n = 0;
    for (int k = 0; k < 4; ++k) {
        const float u = k == 1 || k == 2 ? q.a : -q.a, v = k > 1 ? q.b : -q.b;
        p[k] = {q.x + u * q.c - v * q.s, q.y + u * q.s + v * q.c, q.z - .1f};
    }
    for (int k = 0; k < 4; ++k) {
        const Screen a = project(p[k]), b = project(p[(k + 1) & 3]);
        if (a.d >= .5f) s[n++] = a;
        if ((a.d >= .5f) != (b.d >= .5f)) { const float t = (.5f - a.d) / (b.d - a.d); s[n++] = {mix(a.x, b.x, t), mix(a.y, b.y, t), .5f}; }
    }
    if (n < 3) return;
    float x[6], y[6], i[6], x0 = 1e9f, x1 = -1e9f;
    for (int k = 0; k < n; ++k) { i[k] = 1 / s[k].d; x[k] = s[k].x * i[k]; y[k] = s[k].y * i[k]; x0 = fminf(x0, x[k]); x1 = fmaxf(x1, x[k]); }
    if (x1 < 0 || x0 > 640) return;
    // Oberkante und hinterste Tiefe an einer Bildspalte
    auto at = [&](float w, float &top, float &back) {
        top = 480; back = 1e9f;
        for (int k = 0; k < n; ++k) {
            const int m = k + 1 == n ? 0 : k + 1;
            const float l = x[m] - x[k], t = (w - x[k]) / l;
            if (fabsf(l) < .01f || t < 0 || t > 1) continue;
            top = fminf(top, mix(y[k], y[m], t));
            back = fminf(back, mix(i[k], i[m], t));
        }
    };
    const int a = int(ceilf(fmaxf(x0, 0) * (1 / COL))), b = int(clamp(x1, 0, 640) * (1 / COL));
    float ya, da, yb, db;
    if (a < b) at(a * COL, ya, da);
    for (int c = a; c < b; ++c, ya = yb, da = db) {
        at((c + 1) * COL, yb, db);
        float back = fminf(da, db);
        for (int k = 0; k < n; ++k) if (x[k] > c * COL && x[k] < (c + 1) * COL) back = fminf(back, i[k]);
        if (back > 0) cover(c * COL, (c + 1) * COL, fmaxf(ya, yb), 1 / back);
    }
}

struct Shown { short lot; bool near, lit; } shown[420];
int shownCount;

void collectTown() {
    shownCount = 0;
    for (int k = 0; k < lotCount; ++k) {
        const Lot &l = lots[k];
        const Vec c{(l.lo[0] + l.hi[0]) * .5f, (l.lo[1] + l.hi[1]) * .5f, (l.lo[2] + l.hi[2]) * .5f}, h{l.hi[0] - c.x, l.hi[1] - c.y, l.hi[2] - c.z};
        const float dx = fmaxf(fabsf(c.x - view.o.x) - h.x, 0), dy = fmaxf(fabsf(c.y - view.o.y) - h.y, 0), d = sqrtf(dx * dx + dy * dy);
        if (d > air.far) continue;
        // Kasten gegen die vier Seiten des Sichtkegels
        const Vec o = c - view.o;
        const float kx = 320 / view.focal, ky = 240 / view.focal;
        auto beyond = [&](Vec n) { return dot(o, n) < -(fabsf(n.x) * h.x + fabsf(n.y) * h.y + fabsf(n.z) * h.z); };
        if (beyond(view.f) || beyond(view.f * kx + view.r) || beyond(view.f * kx - view.r) || beyond(view.f * ky + view.u) || beyond(view.f * ky - view.u)) continue;
        if (hiding && d < STEP * STEPS) for (uint32_t q = 0; q < l.covers; ++q) coverTurned(townCover[l.cover + q]);
        if (shownCount < 420) shown[shownCount++] = {short(k), d < (inNeon ? 28 : 20) * ease, d < (ease > .6f ? 70 : 40)};
    }
}

struct Blaze { Vec at; float k, r2; };
Tint townTint[64];

void drawLot(const Lot &l, bool near, const Blaze *blaze, int count) {
    const uint8_t *d = townData + (near ? l.near : l.far);
    uint32_t parts;
    memcpy(&parts, d, 4);
    d += 4;
    for (uint32_t k = 0; k < parts; ++k) {
        const uint32_t *head = reinterpret_cast<const uint32_t *>(d);
        const uint32_t points = head[1], groups = head[2];
        const MeshVertex *v = reinterpret_cast<const MeshVertex *>(d + 12);
        const Mat mat = Mat(MESH_MAT[head[0]]);
        d = reinterpret_cast<const uint8_t *>(v + points);
        // Eine Wand nach der anderen, jede mit eigenen Punkten: abgewandte kosten nichts
        for (uint32_t q = 0, first = 0; q < groups; ++q) {
            const float *n = reinterpret_cast<const float *>(d);
            const uint16_t *size = reinterpret_cast<const uint16_t *>(d + 16);
            const uint32_t end = first + size[1];
            d += 20 + size[0] * 2;
            if (n[0] * view.o.x + n[1] * view.o.y + n[2] * view.o.z <= n[3]) { first = end; continue; }
            bool whole = true;
            for (; first < end; ++first) {
                const MeshVertex &p = v[first];
                const Screen s = project({p.x, p.y, p.z});
                uint32_t glow = p.c >> 24;
                const uint32_t grey = p.c & 255;
                for (int b = 0; b < count; ++b) {
                    const float x = p.x - blaze[b].at.x, y = p.y - blaze[b].at.y, z = p.z - blaze[b].at.z, r = 1 - (x * x + y * y + z * z) * blaze[b].r2;
                    if (r > 0) glow += uint32_t(r * r * blaze[b].k);
                }
                const Tint &t = townTint[glow > 255 ? 63 : glow >> 2];
                finish(ready[first], s.x, s.y, s.d, p.u, p.v, 0xff000000 | (grey * t.r) >> 8 << 16 | ((grey * t.g) & 0xff00) | (grey * t.b) >> 8, whole);
            }
            drawStrips(mat, size + 2, whole);
        }
    }
}

void drawLots(const Game &g) {
    for (int k = 0; k < 64; ++k) townTint[k] = tintOf(1, clamp(townGlowOf[k * 255 / 63] * flicker + flash * .5f, 0, .88f));
    for (int k = 0; k < shownCount; ++k) {
        const Lot &l = lots[shown[k].lot];
        const Vec lo{l.lo[0], l.lo[1], l.lo[2]}, hi{l.hi[0], l.hi[1], l.hi[2]};
        if (coveredBox(lo, hi)) { ++stats.hidden; continue; }
        // Brände in Reichweite, höchstens vier
        Blaze blaze[4];
        int count = 0;
        const int most = !shown[k].lit ? 0 : shown[k].near && ease > .6f ? 3 : ease > .6f ? 2 : 1;       // ferne Häuser: nur der nächste Brand
        auto add = [&](Vec at, float bright, float reach) {
            const float x = fmaxf(fmaxf(lo.x - at.x, at.x - hi.x), 0), y = fmaxf(fmaxf(lo.y - at.y, at.y - hi.y), 0), z = fmaxf(fmaxf(lo.z - at.z, at.z - hi.z), 0);
            if (count < most && x * x + y * y + z * z < reach * reach) blaze[count++] = {at, bright * 255 * flicker, 1 / (reach * reach)};
        };
        for (const Blast &b : g.blast) if (b.age < .8f) add(b.pos, 1.3f * (1 - b.age), 8 + b.size * 3);
        for (const Stone &s : g.stone) if (s.live) add(s.pos, .8f, 14);
        for (const Fire &f : g.fire) if (f.size > 0) add(f.pos + Vec{0, 0, .8f}, .75f + .15f * f.size, 5.5f + f.size * 4);
        drawLot(l, shown[k].near, blaze, count);
    }
}

// Abendrot im Westen, später brennt der Horizont im Süden
void drawTownSky(const Game &g) {
    loadMatrix(view);
    const float eve = g.dusk, time = g.time;
    const uint32_t low = blend(0xff241c26, 0xff8a6a6c, eve);
    struct { float el; uint32_t c; } band[] = {{-.5f, low}, {.02f, low}, {.16f, blend(0xff1a1826, 0xff6c5c7c, eve)}, {.45f, blend(0xff0e1220, 0xff3a4468, eve)}, {1.55f, blend(0xff070a14, 0xff1c2644, eve)}};
    constexpr int SEG = 16;
    for (int b = 0; b < 4; ++b) for (int half = 0; half < 2; ++half) {
        Point p[SEG + 2];
        for (int k = 0; k <= SEG / 2; ++k) for (int q = 0; q < 2; ++q) {
            const float a = 2 * PI * (k + half * SEG / 2) / SEG, e = band[b + 1 - q].el;
            const Vec dir{cosf(a) * cosf(e), sinf(a) * cosf(e), sinf(e)};
            const float west = clamp(-dir.x * .9f + .1f, 0, 1) * clamp(1 - e * 2.0f, 0, 1) * eve * .55f, south = clamp(-dir.y, 0, 1) * clamp(1 - e * 1.7f, 0, 1) * (1 - eve) * (.34f + .03f * sinf(time * 2.3f + a * 3));
            p[k * 2 + q] = {project(view.o + dir * 600), 0, 0, warmed(band[b + 1 - q].c, clamp(west + south + flash * .3f, 0, 1))};
        }
        emit(M_SKY, p, SEG + 2);
    }
    for (int layer = 0; layer < 2; ++layer) {           // Berge ringsum
        const uint32_t c = blend(layer ? 0xff15131c : 0xff1c1a26, layer ? 0xff4a4660 : 0xff6a6078, eve);
        for (int part = 0; part < 10; ++part) {
            Point p[26];
            for (int k = 0; k <= 12; ++k) {
                const int i = part * 12 + k;
                const float a = i * (2 * PI / 120), dist = layer ? 480 : 540;
                const float h = layer ? .05f + .04f * fabsf(sinf(a * 5)) + .02f * fabsf(sinf(a * 13 + 1)) + .010f * fabsf(sinf(a * 31)) : .08f + .075f * fabsf(sinf(a * 3 + .5f)) + .04f * fabsf(cosf(a * 8)) + .022f * fabsf(sinf(a * 19)) + .01f * (i & 1);
                const Vec d{cosf(a), sinf(a), 0};
                p[k * 2] = {project(view.o + (d + Vec{0, 0, h}) * dist), 0, 0, c};
                p[k * 2 + 1] = {project(view.o + (d + Vec{0, 0, -.04f}) * dist), 0, 0, low};
            }
            emit(M_SKY, p, 26);
        }
    }
    for (int k = 0; k < 90; ++k) {
        const float a = k * 2.399963f, z = .16f + .8f * float(k * 37 % 90) / 90, r = sqrtf(1 - z * z);
        const Vec d{cosf(a) * r, sinf(a) * r, z};
        if (dot(d, view.f) < .5f) continue;
        sprite(M_GLOW, d, 590, 1.3f + (k % 7 == 0) * 1.4f, uint32_t((70 + 150 * (.55f + .45f * sinf(time * 2 + k * 1.7f))) * clamp(z * 3, 0, 1) * (1 - eve * .7f)) << 24 | (k % 5 ? 0xd8e4ff : 0xffe4c0));
    }
    const Vec moon = unit(Vec{-.45f, -.55f, .45f});
    sprite(M_GLOW, moon, 580, 110, 0x384a68a0);
    sprite(M_GLOW, moon, 580, 30, 0xa0c8d8f0);
    sprite(M_GLOW, moon, 580, 15, 0xffffffff);
    if (g.town < city::DONE && g.town != city::MERLIN) {     // violettes Licht über Mabons Turm
        const Vec at{city::TOWER.x, city::TOWER.y, 33};
        const float k = (g.town >= city::BREACH ? 1.f : .45f) * (.9f + .1f * sinf(time * 3));
        billboard(M_GLOW, at, 9 * k, uint32_t(170 * k) << 24 | 0xa050ff);
        billboard(M_GLOW, at, 2.6f * k, uint32_t(255 * k) << 24 | 0xf0d8ff);
        segment(M_BEAM, at, at + Vec{0, 0, 90}, 2.2f * k, uint32_t(130 * k) << 24 | 0xa060ff, 0x00a060ff);
    }
}

// Ein Balken aus vier Seiten, für Fallgatter, Torflügel und Leitern
void beam(Vec a, Vec b, Vec side, float w, float h, float light) {
    const Vec s = unit(side) * w, t = unit(cross(b - a, side)) * h;
    const float glow = glowAt((a.x + b.x) * .5f, (a.y + b.y) * .5f);
    const Vec c[5] = {s + t, s - t, s * -1 - t, t - s, s + t};
    for (int k = 0; k < 4; ++k) {
        const Vec n = c[k] + c[k + 1];
        if (dot(n, view.o - a - n * .5f) <= 0) continue;
        const uint32_t col = tinted(0xffd8d8d8, tintOf(light * (k & 1 ? .75f : 1), glow));
        const float u = TIMBER.u + .012f, v = TIMBER.v + .012f, e = TIMBER.s - .024f;
        const Corner q[4] = {{a + c[k], u, v, col}, {a + c[k + 1], u + e * .3f, v, col}, {b + c[k], u, v + e, col}, {b + c[k + 1], u + e * .3f, v + e, col}};
        strip(M_THINGS, q, 4);
    }
}

void drawGates(const Game &g) {
    using namespace city;
    if (flat(GATE, view.o) < 90 && visible({GATE.x, GATE.y, 4}, 5)) {
        const float up = g.gateBroken ? 0 : clamp(g.gate, 0, 1) * 3.4f, y = GATE.y - .9f;
        for (int k = 0; k < 6; ++k) {
            const float x = GATE.x - 2.3f + k * .92f;
            if (g.gateBroken) {                             // verbogene Reste
                if (k != 0 && k != 5) continue;
                beam({x, y, 2}, {x + (k ? .5f : -.4f), y + .8f, 3.6f + k * .2f}, {1, 0, 0}, .07f, .07f, .6f);
                continue;
            }
            beam({x, y, 2.05f + up}, {x, y, 6.3f + up * .4f}, {1, 0, 0}, .07f, .07f, .6f);
        }
        if (!g.gateBroken) for (int k = 0; k < 4; ++k) beam({GATE.x - 2.5f, y - .05f, 2.5f + k * .95f + up}, {GATE.x + 2.5f, y - .05f, 2.5f + k * .95f + up}, {0, 0, 1}, .06f, .05f, .55f);
    }
    const Vec k{KEEP_GATE.x, KEEP_GATE.y, world.land(KEEP_GATE.x, KEEP_GATE.y)};
    if (flat(k, view.o) < 60 && visible(k + Vec{0, 0, 2}, 4)) {       // zwei Flügel an ihren Angeln
        const float open = clamp(g.keep, 0, 1) * 1.45f;
        for (int q = -1; q < 2; q += 2) {
            const Vec hinge = k + Vec{q * 2.4f, .3f}, along{-q * cosf(open), sinf(open), 0};
            const uint32_t c = tinted(0xffc0c0c0, tintOf(1, glowAt(k.x, k.y)));
            // Bohlen aus dem Band „plank“ des Häuserblatts
            const Corner w[4] = {{hinge, 0, 766 / 1024.f, c}, {hinge + Vec{0, 0, 4.1f}, 0, 642 / 1024.f, c}, {hinge + along * 2.4f, .4f, 766 / 1024.f, c}, {hinge + along * 2.4f + Vec{0, 0, 4.1f}, .4f, 642 / 1024.f, c}};
            strip(M_HOUSE, w, 4);
        }
    }
}

void drawEngines(const Game &g) {
    using namespace city;
    if (g.town < ALARM || g.town > STREET) return;
    for (int k = 0; k < TREBUCHETS; ++k) {
        const Vec at{TREBUCHET[k].x, TREBUCHET[k].y, world.land(TREBUCHET[k].x, TREBUCHET[k].y)};
        const float d = flat(at, view.o);
        if (d > air.far || !visible(at + Vec{0, 0, 6}, 11) || hidden(at, 5, 14)) continue;
        const int level = d < 20 ? 0 : d < 55 ? 1 : 2;
        const float glow = .45f;
        loadMatrix(view, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, at);
        drawMesh(engine[level], 256, 9, glow);
        // Der Arm: gespannt hängt das lange Ende hinten unten, beim Wurf schnellt es über die Achse
        const float s = g.sling[k], a = s <= 0 ? mix(.55f, -.95f, clamp((s + 6) * .3f, 0, 1)) : s < .62f ? mix(-.95f, .75f, (s / .62f) * (s / .62f)) : .75f + (s - .62f) * .35f * expf(-(s - .62f) * 2) * cosf((s - .62f) * 6);
        const Vec x{0, cosf(a), -sinf(a)}, z{0, sinf(a), cosf(a)};
        loadMatrix(view, x, {-1, 0, 0}, z, at + Vec{0, 3.08f, 6.74f});
        drawMesh(sweep[level], 256, 9, glow);
        loadMatrix(view);
        if (s < 0 && s > -2.2f) billboard(M_GLOW, at + Vec{0, -4, 1.2f}, 2.2f, 0xc0ff8030);          // das Geschoss brennt schon
        flame(at + Vec{3.4f, 1, 0}, .5f, 1.4f, g.time * 13 + k * 5, 0xffffffff);
        billboard(M_GLOW, at + Vec{3.4f, 1, .8f}, 3.4f, 0x70ff8030);
    }
    for (const Stone &s : g.stone) if (s.live) {
        const float d = length(s.pos - view.o);
        const Vec back = unit(s.vel) * -1;
        for (int k = 0; k < 3; ++k) billboard(M_FIRE, s.pos + back * (k * .55f), 1.05f - k * .2f, 0xffffffff, g.time * 9 + k * 2);
        billboard(M_GLOW, s.pos, 4.2f + .5f * sinf(g.time * 30), 0xb0ff7828);
        billboard(M_GLOW, s.pos, 1.3f, 0xffffe8b0);
        segment(M_GLOW, s.pos, s.pos + back * fminf(9, 3 + d * .1f), .8f, 0xe0ff9030, 0x00ff4010);
    }
}

// Pfeile eines Hagels: jeder hat seine eigene Bahn, allein aus Zeit und Nummer
void drawHail(const Game &g) {
    for (const Hail &h : g.hail) {
        if (h.time <= 0 || h.age > h.time + 1) continue;
        const float l = flat(h.a, h.b), rise = l * .24f;
        for (int k = 0; k < 28; ++k) {
            const float r1 = sinf(k * 12.99f + h.a.x) * 43758.5f, r2 = sinf(k * 78.23f + h.b.x) * 24634.6f, r3 = sinf(k * 39.4f + h.a.y) * 13758.5f;
            const float p = (r1 - floorf(r1)) * 2 - 1, q = (r2 - floorf(r2)) * 2 - 1, w = r3 - floorf(r3), t = (h.age - w * .7f) / h.time;
            if (t < 0 || t > 1) continue;
            const Vec a = h.a + Vec{p * h.wide, q * 2.5f, 1.6f}, b = h.b + Vec{q * h.wide, p * h.wide * .6f, 0};
            auto on = [&](float v) { return mix(a, b, v) + Vec{0, 0, rise * 4 * v * (1 - v)}; };
            const Vec at = on(t), tail = at - unit(on(t + .02f) - at) * .85f;
            const float d = length(at - view.o);
            if (d > air.far || d < 1) continue;
            segment(M_PLAIN, at, tail, fmaxf(.012f, d * .0011f), atNight ? 0xff1c1814 : 0xff3a3028, atNight ? 0xff2c2620 : 0xff5a5040);
            if (h.fire) { billboard(M_GLOW, at, .5f, 0xe0ff9838); segment(M_GLOW, at, tail - unit(at - tail) * 1.3f, .10f, 0xffffc060, 0x00ff5010); }
        }
    }
}

void drawLadders(const Game &g) {
    using namespace city;
    for (int k = 0; k < LADDERS; ++k) if (g.ladder[k] > 0 && flat(LADDER[k], view.o) < 80) {
        const float a = mix(.15f, 1.21f, g.ladder[k]);              // richtet sich auf
        const Vec foot{LADDER[k].x, 92.9f, world.land(LADDER[k].x, 92.9f)}, up{0, cosf(a), sinf(a)}, x{.30f, 0, 0};
        if (!visible(foot + up * 3.6f, 4.2f)) continue;
        for (int q = -1; q < 2; q += 2) beam(foot + x * float(q), foot + x * float(q) + up * 7.7f, {1, 0, 0}, .045f, .055f, .8f);
        for (int r = 0; r < 14; ++r) { const Vec o = foot + up * (.4f + r * .54f); beam(o - x, o + x, up, .03f, .03f, .7f); }
    }
}

void drawTorches(const Game &g) {
    for (int k = 0; k < torchCount; ++k) {
        const Torch &t = torches[k];
        const Vec at{t.x, t.y, t.z};
        const float d = length(at - view.o);
        if (d > air.far || !visible(at, 1.2f)) continue;
        if (d > STEP) { const Screen s = project(at + Vec{0, 0, .3f}); const float i = 1 / s.d; if (s.d > STEP && covered(s.x * i - 3, s.x * i + 3, s.y * i, s.d - .6f)) continue; }
        const float beat = .88f + .12f * sinf(g.time * 9 + k * 2.1f);
        if (d < 48) flame(at - Vec{0, 0, .10f}, .17f + .09f * t.size, .42f + .22f * t.size, g.time * 14 + k * 5, 0xffffffff);
        billboard(M_GLOW, at + Vec{0, 0, .2f}, (d < 48 ? .85f : 1.2f) * (.6f + .5f * t.size) * beat, d < 48 ? 0x78ff8838 : 0xb0ffa050);
        if (d >= 48) billboard(M_GLOW, at + Vec{0, 0, .2f}, .22f * t.size, 0xffffe0a0);
    }
}

void drawWares() {
    using namespace city;
    for (const Site &s : SITES) if (s.kind <= CHANDELIER) {
        static constexpr struct { float near, reach, r, lift; } size[] = {{13, 60, 2, 0}, {13, 70, 2, 0}, {6, 30, .7f, 0}, {9, 55, .8f, 0}, {9, 40, 1.4f, 0}, {8, 40, 1.4f, 5.0f}};
        const auto &q = size[s.kind];
        const float d = flat({s.x, s.y}, view.o);
        const Vec at{s.x, s.y, world.land(s.x, s.y) + q.lift};
        if (d > q.reach || !visible(at + Vec{0, 0, q.r * .6f}, q.r) || hidden(at, q.r * .8f, q.r * 1.5f)) continue;
        const int level = d < q.near * ease ? 0 : d < q.near * 2.6f || !wares[s.kind][2].parts ? 1 : 2;
        place(wares[s.kind][level], at, s.yaw, s.kind == BRAZIER ? 1.5f : 1, 240);
        loadMatrix(view);
    }
}

// Kämpfer in der Ferne als Bild: spart Haltung und Netz. Liefert falsch, wo es kein Bild gibt
bool distant(const Soldier &m) {
    const float d = flat(m.pos, view.o);
    if (d < 34 * fmaxf(ease, .42f) || !m.melee() || m.kind == Soldier::KING || m.fall > 0 || m.climb > 0) return false;
    if (!visible(m.pos + Vec{0, 0, 1}, 1.3f) || hidden(m.pos, .5f, 2)) return true;
    const float rel = wrap(atan2f(view.o.y - m.pos.y, view.o.x - m.pos.x) - m.yaw), a = fabsf(rel);
    const int col = m.speed > .5f ? int(m.phase * 3) % 3 : m.guard > .5f ? 7 : m.swing > .3f ? 5 : m.draw > .4f ? 4 : 3, row = (a < 1.08f ? 0 : a < 2.1f ? 1 : 2) + (m.ours ? 0 : 3);
    float u = (col < 0 ? 0 : col) * .125f + .002f, w = u + .121f;
    const float v = row * .125f + .002f, glow = glowAt(m.pos.x, m.pos.y);
    if (rel < 0) { const float o = u; u = w; w = o; }
    Tint t = tintOf(1.25f, glow);
    if (m.undead) t.r = t.r * 150 >> 8;
    const uint32_t c = tinted(0xffffffff, t);
    const Vec at = m.pos - Vec{0, 0, .12f}, up{0, 0, 2.35f}, side = unit(Vec{view.r.x, view.r.y, 0}) * 1.175f;
    const Corner q[4] = {{at - side, u, v + .121f, c}, {at - side + up, u, v, c}, {at + side, w, v + .121f, c}, {at + side + up, w, v, c}};
    loadMatrix(view);
    strip(M_CROWD, q, 4);
    return true;
}

// Das Heer der Ertrunkenen: Bilder aus dem Kapitel davor, kalt gefärbt, dazwischen Fackeln
void drawLegion(const Game &g) {
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * 1.175f;
    const Tint cold[2] = {{uint32_t(95), uint32_t(140), uint32_t(155)}, {uint32_t(180), uint32_t(160), uint32_t(120)}};
    const float depth = g.town == city::ALARM || g.town == city::RAMPART ? 1 : 0;       // auf dem Feld steht hinter jedem noch einer
    constexpr float WALL = 94;
    const bool inside = view.o.y > 100 && view.o.z < 8, above = view.o.z > 8;      // von der Mauer herab verdeckt nichts
    const uint32_t tone[2] = {tinted(0xffffffff, cold[0]), tinted(0xffffffff, cold[1])};
    for (int k = 0; k < Game::EXTRAS; ++k) {
        const Extra &e = g.extra[k];
        if (!e.active) continue;
        // Von innen sieht man das Feld nur durch das Tor: Der Blick muss die Mauerlinie dort kreuzen
        if (inside && e.pos.y < WALL && fabsf(view.o.x + (e.pos.x - view.o.x) * (view.o.y - WALL) / (view.o.y - e.pos.y) - city::GATE.x) > 4) continue;
        const float d = flat(e.pos, view.o);
        if (d < 1.5f || d > air.far || !visible(e.pos + Vec{0, 0, 1}, 1.3f) || (d > 12 && !above && hidden(e.pos, .5f, 2))) continue;
        const bool lying = e.fall > .5f;
        const float a = (view.o.y - e.pos.y) / d, p = e.phase;        // alle blicken nach Norden
        const int col = lying ? k & 7 : e.speed > .5f ? int(p * 3) % 3 : 3, row = lying ? 7 : 3 + (a > .47f ? 0 : a > -.50f ? 1 : 2);
        float u = col * .125f + .002f, w = u + .121f;
        const float v = row * .125f + .002f;
        if (k & 1 && !lying && row != 4) { const float o = u; u = w; w = o; }
        const bool torch = k % 4 == 1 && !lying;
        const uint32_t c = tone[torch || k % 4 == 2];
        const Vec at = e.pos - Vec{0, 0, .12f}, up{0, 0, 2.35f};
        const Corner q[4] = {{at - side, u, v + .121f, c}, {at - side + up, u, v, c}, {at + side, w, v + .121f, c}, {at + side + up, w, v, c}};
        strip(M_CROWD, q, 4);
        if (depth > 0 && d > 14 && !lying && k * 37 % 100 < ease * 110) {       // wird es eng, lichten sich die hinteren Reihen
            const Vec o{.9f * sinf(k * 1.7f), -11.5f - 1.3f * sinf(k * 2.3f), 0};
            Corner r[4];
            for (int n = 0; n < 4; ++n) { r[n] = q[n]; r[n].p = r[n].p + o; }
            strip(M_CROWD, r, 4);
            if (k % 6 == 0) billboard(M_GLOW, e.pos + o + Vec{0, 0, 2.2f}, .8f, 0x90ff8830);
        }
        if (torch) {
            const Vec o = e.pos + Vec{.35f, .1f, 2.05f + .05f * sinf(p * 6.28f)};
            if (d < 28) flame(o, .20f, .5f, g.time * 14 + k * 3, 0xffffffff);
            billboard(M_GLOW, o + Vec{0, 0, .2f}, .9f + .1f * sinf(g.time * 8 + k), 0x90ff8830);
        } else if (d < 30 && !lying && (k & 1)) billboard(M_GLOW, e.pos + Vec{0, 0, 1.72f}, .10f, 0xc060ffe0);
    }
}

void drawTownAir(const Game &g) {
    // Schnee am Abend, in der Schlacht treibt Glut dazwischen
    constexpr float BOX = 18, HIGH = 9;
    const bool roof = fabsf(view.o.x - city::HALL.x) < city::HALL_SIZE.x && fabsf(view.o.y - city::HALL.y) < city::HALL_SIZE.y;
    if (!roof) for (int k = 0; k < 110; ++k) {
        const float a = k * 12.9898f, b = k * 78.233f, c = k * 37.719f;
        auto in = [](float v, float o, float size) { v = (v - o) / size + .5f; return o + (v - floorf(v) - .5f) * size; };
        const bool ember = g.dusk < .1f && g.town < city::MERLIN && k % 3 == 0;
        const Vec p{in(a * 3.1f + g.time * (ember ? 1.6f : .7f) + .4f * sinf(g.time + a), view.o.x, BOX), in(b * 2.7f + g.time * .5f + .3f * sinf(g.time * 1.3f + b), view.o.y, BOX), in(c + g.time * (ember ? .8f + .1f * (k % 7) : -.8f - .12f * (k % 7)), view.o.z + 1.5f, HIGH)};
        const float d = dot(p - view.o, view.f);
        if (d < .6f) continue;
        const uint32_t alpha = uint32_t(clamp((BOX * .5f - d) * .4f, 0, 1) * (ember ? 255 : 150)) << 24;
        if (ember) billboard(M_GLOW, p, .045f + .02f * sinf(g.time * 7 + a), alpha | 0xff8830);
        else billboard(M_SHADOW, p, .020f + .009f * (k % 3), alpha | 0xc8d0e0);
    }
    if (g.freed && g.tearSize > 0) {                        // der Spalt im Burghof
        const float t = g.time, k0 = g.tearSize, z = world.land(city::RIFT.x, city::RIFT.y);
        const Vec at{city::RIFT.x, city::RIFT.y, z + 2.6f}, side = unit(Vec{view.r.x, view.r.y, 0});
        constexpr int R = 9;
        segment(M_BEAM, at, at + Vec{0, 0, 80}, 2.4f * k0, 0x7060b0e0, 0x0060b0e0);
        for (int layer = 0; layer < 2; ++layer) {
            Point p[2 * R];
            for (int k = 0; k < R; ++k) {
                const float v = float(k) / (R - 1), w = (sinf(v * PI) * (layer ? .9f : 1.4f) * (1 + .1f * sinf(t * 3 + k * 2.1f)) + .03f) * k0;
                const Vec c = at + side * ((.28f * sinf(k * 2.7f) + .06f * sinf(t * 7 + k * 5)) * k0) + Vec{0, 0, (v - .5f) * 5.0f * k0};
                const uint32_t col = layer ? 0xffffffff : 0xff70b8d8;
                p[k * 2] = {project(c - side * w), t * .07f, v * 2 - t * .3f, col};
                p[k * 2 + 1] = {project(c + side * w), 1 + t * .07f, v * 2 - t * .3f, col};
            }
            emit(M_RIFT, p, 2 * R);
        }
        billboard(M_GLOW, at, (4.5f + .3f * sinf(t * 6)) * k0, 0x9080e0ff);
    }
}

void drawTown(const Game &g) {
    drawGates(g);
    drawLadders(g);
    drawWares();
    drawEngines(g);
}
