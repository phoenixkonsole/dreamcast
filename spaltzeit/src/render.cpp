unsigned zz[8];
#include "text.h"
#include "render.h"

#include <cstdio>
#include <cstring>
#include <dc/fmath.h>
#include <dc/matrix.h>
#include <dc/pvr.h>
#include <dc/video.h>
#include <kos/fs.h>
#include <kos/timer.h>
#include <malloc.h>

#include "assets.h"

#ifdef SPALT_ALIGN                      // die Prüfung des Compilers sieht nicht in Assembler, siehe align.cpp
void checkAlign(const char *what, const void *p, unsigned need);
#else
#define checkAlign(...) ((void)0)
#endif

namespace gfx {
Stats stats;
bool adapt = false;
const Soldier *closest;
float fine = 1e9f;
bool cramped;
float ease = 1;
bool culling = true;
bool pale, sabres, modern, future, ringed;
float colossal = 0;
float shadowReach = 40;
Vec camera;
float lightAt(Vec p);
bool hidden(Vec c, float r, float height);
bool visible(Vec c, float r);

namespace {
constexpr float NEAR = .12f, FAR = 195;
// Luft und Licht: Tag über der Bucht, Nacht im Vorspiel
struct Air { uint32_t horizon; float fog, far; Vec key, sky; } air;
constexpr Air DAY{0xffc9d6c8, 22, FAR, {.98f, .93f, .80f}, {.94f, .97f, 1.06f}};
constexpr Air LATE{0xffd9c9a4, 24, FAR, {1.02f, .87f, .64f}, {.90f, .90f, 1.02f}};      // spät am Nachmittag, im Tal
constexpr Air WINTER{0xffc6d2de, 34, 190, {1.00f, .90f, .78f}, {.88f, .97f, 1.12f}};
constexpr Air DARK{0xff1a2230, 10, 118, {.30f, .36f, .46f}, {.34f, .42f, .58f}};
constexpr Air ALOFT{0xff1a2230, 26, 165, {.30f, .36f, .46f}, {.34f, .42f, .58f}};
constexpr Air DUSK{0xff8a6a6c, 26, 175, {.66f, .56f, .56f}, {.60f, .60f, .78f}};         // Camelot am Abend und im Sturm
constexpr Air SIEGE{0xff241c26, 24, 165, {.34f, .39f, .52f}, {.36f, .42f, .60f}};
bool inField, onBeach;                  // Kapitel 5 und 6
float bled;                             // 0 vor der Landung, dann färbt sich das Meer rot
bool submerged;                         // die Kamera ist unter Wasser
bool atNight, inTown;
int spareRoom;                          // Eckpunkte, die Figuren für den Rest des Bildes frei lassen
Vec ambient{.40f, .48f, .64f};          // was nachts ohne Feuer bleibt
constexpr Vec SUN{-.5494f, -.3496f, .7592f};

struct Screen { float x, y, d; };       // vor der Teilung durch die Tiefe
struct Point { Screen s; float u, v; uint32_t c; };

pvr_ptr_t texture[T_COUNT];
struct TexInfo { uint32_t size, format, mip, bytes, mean; } info[T_COUNT];
pvr_poly_hdr_t header[M_COUNT];
uint8_t listOf[M_COUNT];

// ---------------------------------------------------------------- Ausgabe

constexpr int VERTEX_BUFFER = 1024 * 1024, HUD_SHARE = 1200;
int budget = VERTEX_BUFFER / 32 - 64;                             // Eckpunkte für das Bild; ein Rest bleibt der Anzeige
struct List {
    pvr_vertex_t *data;
    int used, capacity, mat;
} lists[3];                             // deckend, gestanzt, durchscheinend

pvr_vertex_t *room(Mat m, int n) {
    List &l = lists[listOf[m]];
    // alle Listen zusammen müssen in den Eckpunktspeicher des Grafikchips passen
    if (l.used + n + 1 > l.capacity || (culling && lists[0].used + lists[1].used + lists[2].used + n > budget)) { stats.dropped += n; return nullptr; }
    if (l.mat != m) { memcpy(&l.data[l.used++], &header[m], 32); l.mat = m; }
    pvr_vertex_t *v = l.data + l.used;
    l.used += n;
    return v;
}

inline Screen project(Vec p) {
    Screen s;
    mat_trans_single3_nodiv_nomod(p.x, p.y, p.z, s.x, s.y, s.d);
    return s;
}

inline void put(pvr_vertex_t *v, const Screen &s, float u, float t, uint32_t c, bool last) {
    const float i = frsqrt(s.d * s.d);                  // 1 / d; hier ist d immer >= NEAR
    v->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    v->x = s.x * i;
    v->y = s.y * i;
    v->z = i;
    v->u = u;
    v->v = t;
    v->argb = c;
    v->oargb = 0;
}

uint32_t blend(uint32_t a, uint32_t b, float t) {
    uint32_t k = uint32_t(clamp(t, 0, 1) * 256), q = 256 - k;
    uint32_t rb = ((a & 0xff00ff) * q + (b & 0xff00ff) * k) >> 8, ag = ((a >> 8) & 0xff00ff) * q + ((b >> 8) & 0xff00ff) * k;
    return (rb & 0xff00ff) | (ag & 0xff00ff00);
}

inline uint32_t dim(uint32_t c, uint32_t k) {        // k 0..256
    return (c & 0xff000000) | ((((c & 0xff00ff) * k) >> 8) & 0xff00ff) | ((((c & 0xff00) * k) >> 8) & 0xff00);
}

void clipped(Mat m, const Point &a, const Point &b, const Point &c) {
    const Point *in[3] = {&a, &b, &c};
    Point out[4];
    int n = 0;
    for (int i = 0; i < 3; ++i) {
        const Point &p = *in[i], &q = *in[(i + 1) % 3];
        if (p.s.d >= NEAR) out[n++] = p;
        if ((p.s.d >= NEAR) != (q.s.d >= NEAR)) {
            float t = (NEAR - p.s.d) / (q.s.d - p.s.d);
            out[n++] = {{mix(p.s.x, q.s.x, t), mix(p.s.y, q.s.y, t), NEAR}, mix(p.u, q.u, t), mix(p.v, q.v, t), blend(p.c, q.c, t)};
        }
    }
    if (n < 3) return;
    pvr_vertex_t *v = room(m, n);
    if (!v) return;
    static const int order[2][4] = {{0, 1, 2, 0}, {0, 1, 3, 2}};
    for (int i = 0; i < n; ++i) { const Point &p = out[order[n - 3][i]]; put(v + i, p.s, p.u, p.v, p.c, i == n - 1); }
}

}  // namespace

static void emit(Mat m, const Point *p, int n) {
    int behind = 0;
    // ganz außerhalb des Bildes: nichts übergeben
    int left = 0, right = 0, above = 0, below = 0;
    for (int i = 0; i < n; ++i) {
        const Screen &s = p[i].s;
        behind += s.d < NEAR;
        left += s.x < 0; right += s.x > 640 * s.d;
        above += s.y < 0; below += s.y > 480 * s.d;
    }
    if (behind == n || (!behind && (left == n || right == n || above == n || below == n))) return;
    if (behind) { for (int i = 0; i + 2 < n; ++i) clipped(m, p[i], p[i + 1], p[i + 2]); return; }
    pvr_vertex_t *v = room(m, n);
    if (v) for (int i = 0; i < n; ++i) put(v + i, p[i].s, p[i].u, p[i].v, p[i].c, i == n - 1);
}

static Point place(const Corner &c) { return {project(c.p), c.u, c.v, c.c}; }

static void tri(Mat m, const Corner &a, const Corner &b, const Corner &c) {
    Point t[3] = {place(a), place(b), place(c)};
    emit(m, t, 3);
}

namespace {
// ---------------------------------------------------------------- Kamera

struct View { Vec o, f, r, u; float focal; } view;

void loadMatrix(const View &v, Vec ax = {1, 0, 0}, Vec ay = {0, 1, 0}, Vec az = {0, 0, 1}, Vec at = {}) {
    alignas(32) matrix_t m;
    Vec cols[4] = {ax, ay, az, at - v.o};
    for (int k = 0; k < 4; ++k) {
        float d = dot(cols[k], v.f);
        m[k][0] = dot(cols[k], v.r) * v.focal + 320 * d;
        m[k][1] = -dot(cols[k], v.u) * v.focal + 240 * d;
        m[k][2] = d;
        m[k][3] = k == 3;
    }
    mat_load(&m);
}

// ------------------------------------------------------------ Feuerschein
//
// Nachts beleuchten Feuer und Explosionen Boden, Pflanzen und Figuren: je
// Geländepunkt eine Helligkeit, alle paar Bilder aus der Liste der Feuer neu.

uint8_t *glowMap;
uint32_t frameCount = 100;
const uint8_t *townGlow;                // fester Schein der Fackeln, aus city.dat
float heldGlow = -1;                    // Schein auf den eigenen Händen, sonst gilt der Ort
float flicker = 1, flash;               // Flackern, Blitz einer Explosion

float townGlowOf[256];                  // in Camelot trägt der Schein weiter: Kennlinie statt gerader Skala
float glowAt(float x, float y) {
    int i = int(clamp(x / world.cell + .5f, 0, world.n)), j = int(clamp(y / world.cell + .5f, 0, world.n));
    const uint8_t v = glowMap[j * (world.n + 1) + i];
    return clamp((inTown ? townGlowOf[v] : v * (1 / 255.f)) * flicker + flash, 0, 1);
}

void spreadGlow(const Game &g) {
    // Die Brände ändern sich selten und bleiben liegen; Explosionen kommen obendrauf
    const int n = world.n + 1;
    static uint8_t *still = new uint8_t[n * n], *next = new uint8_t[n * n];
    static int known = 0, scene = -1, turn = -1;       // turn: Neuaufbau läuft ab diesem Feuer
    static Vec last;                                   // jüngstes bekanntes Feuer: anders heißt neu aufgestellt
    static uint32_t since;
    static bool lit;
    bool boom = false, fresh = false;
    const int now = g.stage * 2 + inTown;
    auto blank = [&](uint8_t *map) { if (inTown && townGlow) memcpy(map, townGlow, n * n); else memset(map, 0, n * n); };
    for (const Blast &b : g.blast) boom |= b.age < .9f;
    for (const Stone &s : g.stone) boom |= s.live && s.pos.z < 24;
    auto lamp = [&](uint8_t *map, Vec at, float reach, float bright) {
        float c = 1 / world.cell, r = reach * c, cx = at.x * c, cy = at.y * c, k = 1 / (r * r);
        int i0 = int(clamp(cx - r, 0, n - 1)), i1 = int(clamp(cx + r + 1, 0, n - 1)), j0 = int(clamp(cy - r, 0, n - 1)), j1 = int(clamp(cy + r + 1, 0, n - 1));
        for (int j = j0; j <= j1; ++j) for (int i = i0; i <= i1; ++i) {
            float q = 1 - ((i - cx) * (i - cx) + (j - cy) * (j - cy)) * k;
            if (q <= 0) continue;
            uint8_t &o = map[j * n + i];
            int v = o + int(q * q * bright * 255);
            o = v > 255 ? 255 : v;
        }
    };
    auto fire = [&](uint8_t *map, const Fire &f) { if (f.size > 0) lamp(map, f.pos, 5 + f.size * 5.5f, .30f + f.size * .13f); };
    auto landing = [&](uint8_t *map) { if (g.heli.here && !g.riding()) lamp(map, g.heli.pos + g.heli.l * 5, 17, .55f); };
    if (scene != now || g.fires < known || (known && flat(last, g.fire[(known - 1) % Game::FIRES].pos) > .01f)) {
        blank(still);
        for (const Fire &f : g.fire) fire(still, f);
        landing(still);
        scene = now;
        known = g.fires;
        turn = -1;
        since = frameCount;
        fresh = true;
    }
    for (; known < g.fires; ++known) {                  // neue Brände kommen einzeln dazu
        const int slot = known % Game::FIRES;
        fire(still, g.fire[slot]);
        if (slot < turn) fire(next, g.fire[slot]);
        fresh = true;
    }
    if (known) last = g.fire[(known - 1) % Game::FIRES].pos;
    // Erloschenes und Bewegtes: alle 60 Bilder neu, verteilt auf je vier Feuer
    if (turn < 0 && frameCount - since >= 60) turn = 0;
    if (turn >= 0) {
        if (!turn) blank(next);
        for (int k = 0; k < 4 && turn < Game::FIRES; ++k) fire(next, g.fire[turn++]);
        if (turn == Game::FIRES) { landing(next); uint8_t *t = still; still = next; next = t; turn = -1; since = frameCount; fresh = true; }
    }
    if (!fresh && !boom && !lit) return;
    memcpy(glowMap, still, n * n);
    lit = boom;
    for (const Blast &b : g.blast) if (b.age < .9f) lamp(glowMap, b.pos, 10 + b.size * 6, 1 - b.age);
    for (const Stone &s : g.stone) if (s.live && s.pos.z < 24) lamp(glowMap, s.pos, 17, .75f * (1 - s.pos.z / 26));
}

// Kapitel 8: Stimmung der Stadt, für Farben, in denen das Licht schon steckt, und das Licht am Ort einer Figur
bool inNeon, inRing;                            // inRing: Kapitel 9, dann gilt auch inNeon
uint32_t moodS = 256, moodR, moodG = 256, moodB = 256, moodAll = 256;
bool moody;
float warm8;                                    // 0 Frieden, 1 Umsturz

inline uint32_t mooded(uint32_t c) {
    uint32_t r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    r = ((r * moodS + (g + b) * moodR) >> 8) * moodAll >> 8;
    g = g * moodG >> 8;
    b = b * moodB >> 8;
    return (c & 0xff000000) | (r > 255 ? 255 : r) << 16 | g << 8 | b;
}

Vec hue8{1, 1, 1};
uint32_t hueKey;
void hueAt(Vec p);
void setHue(uint32_t c);
void setMood(const Game &g) {
    moodS = 256;
    const float w = clamp(g.crimson, 0, 1), lit = 1 - .86f * clamp(g.outage, 0, 1);
    warm8 = w;
    moody = w > 0 || g.outage > 0;
    moodAll = uint32_t(lit * 256);
    moodR = uint32_t(w * .26f * 256);
    moodG = uint32_t((1 - .42f * w) * lit * 256);
    moodB = uint32_t((1 - .34f * w) * lit * 256);
}

// Vertexfarbe mal Umgebungslicht plus Feuerschein; Anteile 0..256
struct Tint { uint32_t r, g, b; };
Tint tintOf(float light, float glow) {
    if (inNeon) {
        auto c = [&](float amb, float fire) { return uint32_t(clamp(amb * light * (1 - .5f * glow) + fire * glow, 0, 1) * 256); };
        return {c(hue8.x, 1.02f), c(hue8.y, .60f), c(hue8.z, .27f)};
    }
    if (inTown) {                       // Feuer verdrängt das Himmelslicht, sonst wird Stein grünlich
        auto c = [&](float amb, float fire) { return uint32_t(clamp(amb * light * (1 - .62f * glow) + fire * glow, 0, 1) * 256); };
        return {c(ambient.x, 1.02f), c(ambient.y, .60f), c(ambient.z, .27f)};
    }
    auto c = [&](float amb, float fire) { return uint32_t(clamp(amb * light + fire * glow, 0, 1) * 256); };
    return {c(ambient.x, 1.0f), c(ambient.y, .56f), c(ambient.z, .20f)};
}
inline uint32_t tinted(uint32_t c, const Tint &t) {
    return (c & 0xff000000) | (((c >> 16 & 255) * t.r) >> 8 << 16) | (((c >> 8 & 255) * t.g) & 0xff00) | (((c & 255) * t.b) >> 8);
}
inline uint32_t warmed(uint32_t c, float glow) {    // für Farben, in denen das Mondlicht schon steckt
    uint32_t k = uint32_t(glow * 230), r = (c >> 16 & 255) + k, g = (c >> 8 & 255) + (k * 9 >> 4), b = (c & 255) + (k * 3 >> 4);
    return (c & 0xff000000) | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}

// ---------------------------------------------------------------- Modelle

// Speicher, der mit dem Kapitel oder erst mit dem Programm endet
void *owned[448];
int ownedCount, ownedShared;
template <class T> T *own(size_t n) {
    void *p = ownedCount < int(sizeof owned / sizeof *owned) ? memalign(32, n * sizeof(T) + 32) : nullptr;
    if (!p) { printf("[spaltzeit] Kein Speicher für %u Byte, Stück %d\n", unsigned(n * sizeof(T)), ownedCount); abort(); }
    owned[ownedCount++] = p;
    return static_cast<T *>(p);
}

struct Mesh { const uint8_t *data; uint32_t parts; } palm, tree, fern, tuft, horsetail, boulder, wreck, props[P_COUNT], giant, broadleaf, shrub, logMesh, bamboo, huey[2], things[5][2], sites[valley::KINDS][3], pyramid[4], stairs[2], gate, fir, snag, crag, reed, camp[ice::KINDS][2], castle, autumn[5];
bool meshInside;                        // ganz im Bild: Prüfung je Fläche entfällt
struct MeshPart { uint32_t texture, list, vertices, triangles; };       // oberstes Bit von `triangles`: Streifen, dann Zahl der Wörter
struct MeshVertex { float x, y, z, u, v; uint32_t c; };
constexpr int MESH_MAX = 5000;
const uint8_t MESH_MAT[] = {M_GROUND, M_GRASS, M_ROCK, M_BARK, M_FOLIAGE, M_WATER, M_METAL, M_SOLDIER, M_FOLIAGE2, M_RIFLE, M_HANDS, M_THINGS, M_M60, M_AK, M_STONE, M_FIR, M_SHIELD, M_RUBBLE, M_HOUSE};

bool openMesh(Mesh &m, const char *name) {
    size_t size;
    const uint8_t *d = asset(name, size);
    if (!d || memcmp(d, "SPM1", 4)) return false;
    memcpy(&m.parts, d + 4, 4);
    m.data = d + 8;
    return true;
}

// Netze und Figuren rechnen jeden Punkt einmal fertig aus, genau so, wie ihn der
// PVR haben will. Die Streifen kopieren dann nur noch Blöcke zu 32 Byte.
// Punkte hinter der Kamera bleiben ungeteilt und tragen oargb = 1.
alignas(32) pvr_vertex_t ready[MESH_MAX];

inline void finish(pvr_vertex_t &o, float x, float y, float d, float u, float v, uint32_t c, bool &whole) {
    o.flags = PVR_CMD_VERTEX;
    o.u = u;
    o.v = v;
    o.argb = c;
    if (__builtin_expect(d < NEAR, 0)) { o.x = x; o.y = y; o.z = d; o.oargb = 1; whole = false; return; }
    const float i = frsqrt(d * d);                      // 1 / d, viel schneller als eine Teilung
    o.x = x * i;
    o.y = y * i;
    o.z = i;
    o.oargb = 0;
}

// n fertige Punkte nach Verweisen kopieren. movca.l spart dabei das Laden der
// Zielzeile in den Cache, fmov mit SZ = 1 bewegt je 8 Byte.
inline void copyStrip(pvr_vertex_t *o, const uint16_t *t, int n) {
    int count = n;
    checkAlign("copyStrip o", o, 32);
    checkAlign("copyStrip t", t, 2);
    checkAlign("copyStrip ready", ready, 8);
    asm volatile("fschg\n"
        "1: mov.w @%[t]+, r0\n"
        "   extu.w r0, r0\n"
        "   shll2 r0\n"
        "   shll2 r0\n"
        "   shll r0\n"
        "   add %[v], r0\n"
        "   fmov @r0+, dr0\n"
        "   fmov @r0+, dr2\n"
        "   fmov @r0+, dr4\n"
        "   fmov @r0+, dr6\n"
        "   movca.l r0, @%[o]\n"
        "   add #32, %[o]\n"
        "   fmov dr6, @-%[o]\n"
        "   fmov dr4, @-%[o]\n"
        "   fmov dr2, @-%[o]\n"
        "   dt %[n]\n"
        "   fmov dr0, @-%[o]\n"
        "   bf.s 1b\n"
        "   add #32, %[o]\n"
        "   fschg\n"
        : [o] "+r"(o), [t] "+r"(t), [n] "+r"(count) : [v] "r"(ready)
        : "r0", "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory");
    o[-1].flags = PVR_CMD_VERTEX_EOL;
}

Point raw(int k) {                      // zurück vor die Teilung, zum Beschneiden
    const pvr_vertex_t &r = ready[k];
    const float d = r.oargb ? 1 : 1 / r.z;
    return {{r.x * d, r.y * d, r.oargb ? r.z : d}, r.u, r.v, r.argb};
}

void drawStrips(Mat mat, const uint16_t *t, bool whole) {
    for (int n; (n = *t++); t += n) {
        if (!whole) {
            int behind = 0;
            for (int e = 0; e < n; ++e) behind += ready[t[e]].oargb;
            if (behind) {
                if (behind < n) for (int e = 0; e + 2 < n; ++e) {
                    Point q[3] = {raw(t[e]), raw(t[e + 1]), raw(t[e + 2])};
                    emit(mat, q, 3);
                }
                continue;
            }
        }
        int out = 15;                                   // ganz neben dem Bild?
        for (int e = 0; e < n && out; ++e) {
            const pvr_vertex_t &q = ready[t[e]];
            out &= (q.x < 0) | (q.x > 640) << 1 | (q.y < 0) << 2 | (q.y > 480) << 3;
        }
        if (out) continue;
        if (pvr_vertex_t *o = room(mat, n)) copyStrip(o, t, n);
    }
}

// einzelnes Drei- oder Viereck; was ganz neben dem Bild liegt, fällt weg
inline void drawFace(Mat mat, const uint16_t *t, int n, bool whole) {
    if (!whole) {
        int behind = 0;
        for (int e = 0; e < n; ++e) behind += ready[t[e]].oargb;
        if (behind) {
            Point q[4];
            for (int e = 0; e < n; ++e) q[e] = raw(t[e]);
            emit(mat, q, n);
            return;
        }
    }
    if (!meshInside) {
        int left = 0, right = 0, above = 0, below = 0;
        for (int e = 0; e < n; ++e) {
            const pvr_vertex_t &q = ready[t[e]];
            left += q.x < 0; right += q.x > 640; above += q.y < 0; below += q.y > 480;
        }
        if (left == n || right == n || above == n || below == n) return;
    }
    if (pvr_vertex_t *o = room(mat, n)) copyStrip(o, t, n);
}

// Die Matrix ist schon geladen. `light` 0..256
void drawMesh(const Mesh &m, uint32_t light, uint32_t parts = 9, float glow = 0) {
    const uint8_t *d = m.data;
    const Tint tint = atNight ? tintOf(light * (1 / 256.f), glow) : Tint{};
    for (uint32_t k = 0; k < m.parts && k < parts; ++k) {
        const MeshPart &p = *reinterpret_cast<const MeshPart *>(d);
        const MeshVertex *v = reinterpret_cast<const MeshVertex *>(d + sizeof(MeshPart));
        const uint16_t *t = reinterpret_cast<const uint16_t *>(v + p.vertices);
        const bool strips = p.triangles >> 31;
        d = reinterpret_cast<const uint8_t *>(t) + (strips ? (p.triangles & 0x7fffffff) * 2 : (p.triangles * 6 + 3) & ~3u);
        if (p.vertices > MESH_MAX) continue;
        bool whole = true;
        auto all = [&](auto color) {
            for (uint32_t i = 0; i < p.vertices; ++i) {
                const Screen s = project({v[i].x, v[i].y, v[i].z});
                finish(ready[i], s.x, s.y, s.d, v[i].u, v[i].v, color(v[i].c), whole);
            }
        };
        if (atNight) all([&](uint32_t c) { return tinted(c, tint); });
        else all([&](uint32_t c) { return dim(c, light); });
        const Mat mat = Mat(MESH_MAT[p.texture]);
        if (strips) { drawStrips(mat, t, whole); continue; }
        for (uint32_t i = 0; i < p.triangles; ++i, t += 3) {
            if (i + 1 < p.triangles && t[3] == t[0] && t[4] == t[2]) {        // zwei Dreiecke eines Vierecks
                const uint16_t q[4] = {t[1], t[2], t[0], t[5]};
                drawFace(mat, q, 4, whole);
                ++i;
                t += 3;
            } else drawFace(mat, t, 3, whole);
        }
    }
}

// Figuren: Skelett in Ruhelage, dann je Detailstufe Einflüsse nach Knochen,
// Texturlage und Dreiecksstreifen (Länge, Punkte, am Ende 0).
constexpr int SKIN_MAX = 4600;
struct Influence { int16_t x, y, z, w; int8_t nx, ny, nz, pad; uint16_t point, pad2; };
// Dasselbe zum Rechnen: Fließkomma, eine Cachezeile. Je Knochen stehen vorn die
// Einflüsse, die ihren Punkt als erste treffen; sie setzen, die anderen addieren.
struct Pull { float x, y, z, w, nx, ny, nz; uint32_t to; };
struct Level { uint32_t points; const uint32_t *count; const Pull *pull; const uint16_t *first; const float *uv; const uint16_t *strips; int words; };
struct Rig { int bones, levels; const Bind *bind; Level level[4]; } rig[G_COUNT];

bool openRig(Rig &r, const char *name) {
    size_t size;
    const uint8_t *d = asset(name, size);
    if (!d || memcmp(d, "SPK1", 4)) return false;
    memcpy(&r.bones, d + 4, 4);
    memcpy(&r.levels, d + 8, 4);
    r.bind = reinterpret_cast<const Bind *>(d + 12);
    const uint32_t *w = reinterpret_cast<const uint32_t *>(r.bind + r.bones);
    for (int k = 0; k < r.levels; ++k) {
        uint32_t points = w[0], influences = w[1], words = w[2];
        if (points > SKIN_MAX) return false;
        Level &l = r.level[k];
        l.points = points;
        l.count = w + 3;
        const Influence *in = reinterpret_cast<const Influence *>(l.count + r.bones);
        l.uv = reinterpret_cast<const float *>(in + influences);
        Pull *pull = own<Pull>(influences);
        uint16_t *first = own<uint16_t>(r.bones);
        if (!pull || !first) return false;
        l.pull = pull;
        l.first = first;
        static uint8_t hit[SKIN_MAX];
        memset(hit, 0, points);
        for (int b = 0; b < r.bones; in += l.count[b++]) {
            uint8_t *late = new uint8_t[l.count[b] + 1];
            first[b] = 0;
            for (uint32_t i = 0; i < l.count[b]; ++i) { late[i] = hit[in[i].point]; hit[in[i].point] = 1; first[b] += !late[i]; }
            for (int turn = 0; turn < 2; ++turn) for (uint32_t i = 0; i < l.count[b]; ++i) if (late[i] == turn) {
                const Influence &e = in[i];
                constexpr float q = 1 / 8192.f, k = 1 / 127.f;
                *pull++ = {e.x * q, e.y * q, e.z * q, e.w * q, e.nx * k, e.ny * k, e.nz * k, e.point * 32u};
            }
            delete[] late;
        }
        l.strips = reinterpret_cast<const uint16_t *>(l.uv + points * 2);
        l.words = int(words);
        w = reinterpret_cast<const uint32_t *>(l.strips + words);
    }
    return true;
}

void place(const Mesh &m, Vec at, float yaw, float s, uint32_t light, float bendX = 0, float bendY = 0) {
    float c = cosf(yaw) * s, n = sinf(yaw) * s;
    if (inRing) setHue(moody ? mooded(0xfff0f0f0) : 0xfff0f0f0);      // ihr Licht steht schon in `light`
    else if (inNeon) hueAt(at);
    loadMatrix(view, {c, n, 0}, {-n, c, 0}, {bendX * s, bendY * s, s}, at);
    drawMesh(m, light, 9, atNight ? glowAt(at.x, at.y) : 0);
}

// ---------------------------------------------------------------- Gelände

struct Tile { float lo, hi; uint8_t step; bool seen; };
Tile *tiles;
uint32_t *smallFrom;                    // je Kachel: ab hier nur noch Kleinpflanzen, die nichts verdecken
uint8_t *shaded;                        // je Geländezelle: liegt hier Schatten?
struct Prepared { Tile *tiles; uint32_t *smallFrom, *farColor; uint8_t *shaded; } prepared[Game::ACTS];
bool setAgain;                          // neues Kapitel: setScene muss alles neu greifen
// GCC 15.2 bricht mit -mfsca an manchen großen Funktionen intern ab. Mit eigenen
// Einstellungen wird nichts Fremdes mehr hineingezogen, dann geht es.
#define ALONE __attribute__((noinline))
inline float smooth(float t) { return t * t * (3 - 2 * t); }
inline float smooth(float a, float b, float x) { return smooth(clamp((x - a) / (b - a), 0, 1)); }
bool inDoom, within;                    // Kapitel 7; within: im Schiff, draußen ist nur durch das Fenster etwas zu sehen
float strikeTime = -1;                  // Sekunden in der Szene des Einschlags, sonst -1
float quakeY, quakeH;                   // Bodenwelle: wo ihr Kamm liegt und wie hoch er ist
float gustY = 1e9f;                     // Druckwelle: bis hierher liegt schon alles flach
float heave(float y) {
    const float d = (y - quakeY) * (1 / 15.f), e = d - 2.6f;
    return quakeH * (expf(-d * d) + .5f * expf(-e * e));
}
uint32_t *farColor;                     // Boden, Gras und Fels zu einer Farbe gemischt

// In Kapitel 3 treten Eis und Schnee an die Stelle von Sand und Gras
int wintry(int t) { return t == T_GROUND && texture[T_ICE] ? T_ICE : t == T_GRASS && texture[T_SNOW] ? T_SNOW : t; }
uint32_t texel(Tex t) { return 0xff000000 | info[wintry(t)].mean; }      // Durchschnittsfarbe

uint32_t modulate(uint32_t a, uint32_t over, uint32_t under) {      // a * over / under
    uint32_t out = 0xff000000;
    for (int s = 0; s < 24; s += 8) {
        uint32_t v = ((a >> s) & 255) * ((over >> s) & 255) / (((under >> s) & 255) + 1);
        out |= (v > 255 ? 255 : v) << s;
    }
    return out;
}

void prepareTerrain() {
    uint32_t c = world.chunks, n = world.n;
    tiles = own<Tile>(c * c);
    smallFrom = own<uint32_t>(c * c);
    for (uint32_t k = 0; k < c * c; ++k) {
        uint32_t i = world.first[k];
        auto small = [](uint8_t q) { return q == FERN || q == TUFT || q == BROADLEAF || q == REED || q == WEED; };
        while (i < world.first[k + 1] && !small(world.plants[i].kind)) ++i;
        smallFrom[k] = i;
    }
    farColor = own<uint32_t>((n + 1) * (n + 1));
    for (uint32_t j = 0; j < c; ++j) for (uint32_t i = 0; i < c; ++i) {
        float lo = 1e9f, hi = -1e9f;
        for (int y = 0; y <= World::CHUNK; ++y) for (int x = 0; x <= World::CHUNK; ++x) {
            float h = world.vertex(i * World::CHUNK + x, j * World::CHUNK + y);
            lo = fminf(lo, h);
            hi = fmaxf(hi, h);
        }
        tiles[j * c + i] = {lo, hi, 1, false};
    }
    for (uint32_t k = 0; k < (n + 1) * (n + 1); ++k) {
        const Ground &g = world.ground[k];
        uint32_t col = blend(g.ground, modulate(g.top, texel(T_GRASS), texel(T_GROUND)), g.grass * (1 / 255.f));
        col = blend(col, modulate(g.top, texel(T_ROCK), texel(T_GROUND)), g.rock * (1 / 255.f));
        farColor[k] = 0xff000000 | dim(col, 256 - (g.ground >> 24) * 5 / 8);
    }
}

struct Node { Screen s; float px, py, pz; float z, shade; uint32_t ground, top, far; float grass, rock; };

Tint groundTint[128];                   // Camelot: Ton des Bodens je Fackelschein, für dieses Bild
void drawTile(int ci, int cj) {
    const int C = World::CHUNK, N = world.chunks;
    const Tile &t = tiles[cj * N + ci];
    int step = t.step, m = C / step;
    float cell = world.cell;
    static Node node[9][9];
    bool simple = step > 1;
    auto stepOf = [&](int i, int j) { return i < 0 || j < 0 || i >= N || j >= N ? step : int(tiles[j * N + i].step); };
    int west = stepOf(ci - 1, cj), east = stepOf(ci + 1, cj), south = stepOf(ci, cj - 1), north = stepOf(ci, cj + 1);
    for (int y = 0; y <= m; ++y) for (int x = 0; x <= m; ++x) {
        int i = x * step, j = y * step;
        // Am Rand zu einem gröberen Nachbarn liegt der Punkt auf dessen Kante
        int ns = 1, di = 0, dj = 0;
        if (x == 0 && west > step && j % west) { ns = west; dj = 1; }
        else if (x == m && east > step && j % east) { ns = east; dj = 1; }
        else if (y == 0 && south > step && i % south) { ns = south; di = 1; }
        else if (y == m && north > step && i % north) { ns = north; di = 1; }
        int gi = ci * C + i, gj = cj * C + j;
        const int row = world.n + 1;
        Node &q = node[y][x];
        if (ns > 1) {
            int off = (di ? i : j) % ns;
            float f = float(off) / ns;
            int a = (gj - dj * off) * row + gi - di * off, b = (gj + dj * (ns - off)) * row + gi + di * (ns - off);
            const Ground &A = world.ground[a], &B = world.ground[b];
            q.z = mix(A.h, B.h, f) * (1 / 512.f) - 16;
            q.ground = blend(A.ground, B.ground, f);
            q.top = blend(A.top, B.top, f);
            q.far = blend(farColor[a], farColor[b], f);
            q.grass = mix(A.grass, B.grass, f);
            q.rock = mix(A.rock, B.rock, f);
        } else {
            const Ground &A = world.ground[gj * row + gi];
            q = {{}, 0, 0, 0, A.h * (1 / 512.f) - 16, 0, A.ground, A.top, farColor[gj * row + gi], float(A.grass), float(A.rock)};
        }
        if (quakeH > 0) q.z += heave(gj * cell);
        q.s = project({gi * cell, gj * cell, q.z});
        if (q.s.d >= NEAR) { q.pz = frsqrt(q.s.d * q.s.d); q.px = q.s.x * q.pz; q.py = q.s.y * q.pz; }
        if (atNight) {
            const uint8_t raw = glowMap[gj * row + gi];
            const float glow = inTown ? 0 : clamp(raw * (1 / 255.f) * flicker + flash, 0, 1);
            if (inNeon) {
                if (moody) { if (simple) q.far = mooded(q.far); else { q.ground = mooded(q.ground); q.top = mooded(q.top); } }
                if (const float w = clamp(townGlowOf[raw] * flicker + flash, 0, 1); w > .02f) { q.ground = warmed(q.ground, w * .7f); q.top = warmed(q.top, w * .7f); q.far = warmed(q.far, w * .4f); }
            } else if (inTown) {
                const Tint &t = groundTint[raw >> 1];
                if (simple) q.far = tinted(q.far, t);
                else { q.ground = tinted(q.ground, t); q.top = tinted(q.top, t); }
            } else if (glow > .004f) { q.ground = warmed(q.ground, glow); q.top = warmed(q.top, glow); q.far = warmed(q.far, glow * .5f); }
        }
        float dx = gi * cell - view.o.x, dy = gj * cell - view.o.y;
        // die Schattenkarte blendet dort aus, wo die Ferne ihre gemittelte Farbe hat
        q.shade = simple ? 0 : clamp((50 - sqrtf(dx * dx + dy * dy)) * .06f, 0, 1);
        if (!simple && q.shade < 1 && world.mound) {        // von der Pyramide aus sähe man die Grenze
            const uint32_t k = 256 - uint32_t((q.ground >> 24) * (1 - q.shade)) * 5 / 8;
            q.ground = dim(q.ground, k);
            q.top = dim(q.top, k);
        }
    }
    float ox = ci * C * cell, oy = cj * C * cell;
    for (int y = 0; y < m; ++y) {
        Point p[18];
        int out[4] = {};                              // Reihe ganz außerhalb des Bildes?
        for (int x = 0; x <= m; ++x) for (int k = 0; k < 2; ++k) {
            const Screen &q = node[y + k][x].s;
            out[0] += q.d < NEAR; out[1] += q.x < 0 && q.d > 0; out[2] += q.x > 640 * q.d && q.d > 0; out[3] += q.y > 480 * q.d && q.d > 0;
        }
        const int all = 2 * m + 2;
        if (out[0] == all || out[1] == all || out[2] == all || out[3] == all) continue;
        const bool front = !out[0];
        float gLo = 255, gHi = 0, rLo = 255, rHi = 0;
        if (!simple) for (int x = 0; x <= m; ++x) for (int k = 0; k < 2; ++k) {
            const Node &q = node[y + k][x];
            gLo = fminf(gLo, q.grass); gHi = fmaxf(gHi, q.grass);
            rLo = fminf(rLo, q.rock); rHi = fmaxf(rHi, q.rock);
        }
        const bool snowy = simple && world.lid.at && gLo + gHi > 250;     // sonst läge Eis auf fernen Hängen
        auto pass = [&](Mat mat, int kind, int from = 0, int to = 8) {
            if (to > m) to = m;
            const int count = 2 * (to - from) + 2;
            pvr_vertex_t *v = nullptr;
            if (front && !(v = room(mat, count))) return;
            const float all = 1 / (world.n * cell), k1 = inTown ? .25f : kind ? .3f : .2f, shift = floorf((ox - oy) * .08f);
            const uint32_t keep = kind && mat >= M_GRASS_T ? 0xffffff : 0xffffffff;
            for (int x = from; x <= to; ++x) for (int k = 0; k < 2; ++k) {
                const Node &q = node[y + 1 - k][x];
                float wx = x * step * cell, wy = (y + 1 - k) * step * cell, tu, tv;
                uint32_t c = snowy ? modulate(q.far, texel(T_GROUND), texel(T_GRASS)) : simple ? q.far : kind == 0 ? q.ground | 0xff000000 : q.top;
                if (kind == 2) { tu = (ox + wx - oy - wy) * .08f - shift; tv = -q.z * .11f; }
                else if (kind == 3) { tu = (ox + wx) * all; tv = (oy + wy) * all; c = uint32_t(q.shade * 255) << 24 | 0xffffff; }
                else { tu = wx * k1; tv = wy * k1; }
                if (kind != 3 && keep == 0xffffff) c = (c & keep) | uint32_t(kind == 1 ? q.grass : q.rock) << 24;
                if (v) {
                    v->flags = PVR_CMD_VERTEX;
                    v->x = q.px; v->y = q.py; v->z = q.pz;
                    v->u = tu; v->v = tv;
                    v->argb = c;
                    v->oargb = 0;
                    ++v;
                } else p[(x - from) * 2 + k] = {q.s, tu, tv, c};
            }
            if (v) v[-1].flags = PVR_CMD_VERTEX_EOL;
            else emit(mat, p, count);
        };
        if (simple) pass(snowy ? M_GRASS : M_GROUND, 0);
        else if (gLo > 250) { pass(M_GRASS, 1); if (rHi > 4) pass(M_ROCK_T, 2); }
        else if (rLo > 250) pass(M_ROCK, 2);
        else {
            pass(M_GROUND, 0);
            if (gHi > 4) pass(M_GRASS_T, 1);
            if (rHi > 4) pass(M_ROCK_T, 2);
        }
        if (!simple) {
            const uint8_t *flag = shaded + (cj * C + y) * world.n + ci * C;
            auto need = [&](int x) { return flag[x] && node[y][x].shade + node[y + 1][x].shade + node[y][x + 1].shade + node[y + 1][x + 1].shade > 0; };
            for (int x = 0; x < m; ++x) if (need(x)) {
                int from = x;
                while (x < m && need(x)) ++x;
                pass(M_SHADE, 3, from, x);
            }
        }
    }
}

// Vor den Booten und in der Brandung färbt sich das Meer. Alle Wellen hängen nur von der Spalte
// oder nur von der Zeile ab: einmal je Bild in Tabellen, sonst kostet das Meer 3 ms.
struct SeaX { float wave, foam, patch, ps, pc, boat; } seaX[World::CHUNK * 32 + 1];
struct SeaY { float wave, ps, pc, surf, boat; } seaY[World::CHUNK * 32 + 1];
__attribute__((noinline, optimize("no-tree-vectorize", "no-schedule-insns", "O1"))) void prepareSea(float time) {
    static float last = -1;
    if (time == last) return;
    last = time;
    const int n = world.n < World::CHUNK * 32 ? world.n : World::CHUNK * 32;
    for (int k = 0; k <= n; k += 2) {
        const float w = k * world.cell;
        SeaX &x = seaX[k];
        SeaY &y = seaY[k];
        x.wave = y.wave = 0;
        if (!(k & 3)) { x.wave = .07f * sinf(w * .35f + time * 1.1f); y.wave = .06f * sinf(w * .5f + time * 1.5f); }
        x.foam = .16f * sinf(time * .9f + w * .08f);
        x.patch = sinf(w * .21f + time * .10f);
        x.ps = sinf(w * .05f);
        x.pc = sinf(w * .05f + PI / 2);
        x.boat = expf(-(w - 241) * (w - 241) * .0045f);
        y.ps = sinf(w * .33f - time * .08f);
        y.pc = sinf(w * .33f - time * .08f + PI / 2);
        y.surf = clamp((w - 92) * .06f, 0, 1);
        y.boat = expf(-(w - 111) * (w - 111) * .0045f);
    }
}
__attribute__((noinline)) uint32_t bloody(uint32_t c, const SeaX &x, const SeaY &y) {
    const float patch = .55f + .45f * x.patch * (y.ps * x.pc + y.pc * x.ps);
    return blend(c, 0xff6e1812, clamp(y.surf * patch * .62f + x.boat * y.boat * .8f, 0, .88f) * bled);
}

__attribute__((noinline)) uint32_t canal9(float k) { return mooded(blend(0xff9cc0b8, 0xff3c6c78, k)); }
void drawWater(int ci, int cj, float time) {
    const int C = World::CHUNK, row = world.n + 1;
    int step = tiles[cj * world.chunks + ci].step == 4 ? 4 : 2, m = C / step;
    static Point p[5][5];
    const bool sea = onBeach && !submerged;
    if (sea) prepareSea(time);
    for (int y = 0; y <= m; ++y) for (int x = 0; x <= m; ++x) {
        int gi = ci * C + x * step, gj = cj * C + y * step;
        float wx = gi * world.cell, wy = gj * world.cell, depth = -(world.ground[gj * row + gi].h * (1 / 512.f) - 16);
        float wave = quakeH > 0 ? heave(wy) : (gi & 3) || (gj & 3) ? 0 : sea ? seaX[gi].wave + seaY[gj].wave : .07f * sinf(wx * .35f + time * 1.1f) + .06f * sinf(wy * .5f + time * 1.5f);
        float k = clamp(depth * .22f, 0, 1);
        uint32_t c = submerged ? blend(0xffb8a088, 0xff8c4a38, .5f + .5f * sinf(wx * .9f + time) * sinf(wy * .8f)) : onBeach ? bloody(blend(0xff8c8a78, 0xff44545a, k), seaX[gi], seaY[gj]) : inRing ? canal9(k) : inField ? blend(0xff7c8068, 0xff3c4840, k) : atNight ? warmed(blend(0xff26343c, 0xff1c2c3c, k), glowAt(wx, wy) * .8f) : blend(0xff8fd8c4, 0xff2f7e94, k);
        // Schaum, wo das Wasser flach wird
        float foam = clamp(1 - fabsf(depth - .12f - (sea ? seaX[gi].foam : .16f * sinf(time * .9f + wx * .08f))) * 3.2f, 0, 1);
        c = blend(c, 0xffffffff, foam * (atNight ? .08f : .7f));
        if (submerged) wave = .12f * sinf(wx * 1.3f + time * 2) + .1f * sinf(wy * 1.6f + time * 2.6f);
        uint32_t a = submerged ? 215 : uint32_t(clamp(.42f + depth * .2f + foam * .3f, .3f, .94f) * 255);
        p[y][x] = {project({wx, wy, wave}), wx * .125f - ci * C * world.cell * .125f + time * .021f, wy * .125f - cj * C * world.cell * .125f + time * .034f, (c & 0xffffff) | a << 24};
    }
    for (int y = 0; y < m; ++y) {
        Point s[10];
        for (int x = 0; x <= m; ++x) { s[x * 2] = p[y + 1][x]; s[x * 2 + 1] = p[y][x]; }
        emit(M_WATER, s, 2 * m + 2);
    }
}

// Ferne Pflanzen sind ein Bild, das zur Kamera zeigt. Felder und Maße stehen
// auch in tools/make_assets.py (SLOTS).
struct Kind { const Mesh *mesh; float reach, near, half, height, u, v, us, vs, sway; };
Kind KINDS[] = {
    {&palm, FAR, 25, 4.6f, 9.2f, 0, 0, .25f, .5f, .012f},
    {&tree, FAR, 20, 4.6f, 14.6f, .25f, 0, .25f, .5f, .010f},
    {&fern, 48, 9, 1.15f, 1.2f, .75f, .5f, .25f, .25f, .07f},
    {&boulder, 130, 999, 1.6f, 1.6f, 0, 0, 0, 0, 0},
    {&tuft, 30, 6, .8f, .8f, .75f, .75f, .25f, .25f, .12f},
    {&horsetail, 110, 16, 1.5f, 5.6f, .5f, .5f, .25f, .5f, .02f},
    {&giant, FAR, 30, 9.0f, 21.0f, .5f, 0, .5f, .5f, .004f},
    {&broadleaf, 60, 11, 1.9f, 2.8f, 0, .5f, .25f, .25f, .05f},
    {&shrub, 80, 9, 1.7f, 2.3f, .25f, .5f, .25f, .25f, .03f},
    {&logMesh, 80, 999, 3.6f, 1.4f, 0, 0, 0, 0, 0},
    {&bamboo, FAR, 17, 3.0f, 8.4f, 0, .75f, .5f, .25f, .016f},
    {&fir, FAR, 15, 2.9f, 11.2f, 0, .5f, .25f, .5f, .004f},
    {&snag, FAR, 12, 2.6f, 6.3f, .25f, .5f, .25f, .5f, 0},
    {&crag, 150, 999, 2.6f, 3.0f, 0, 0, 0, 0, 0},
    {&reed, 45, 8, .5f, .85f, .75f, .5f, .25f, .25f, .10f},
    // Kapitel 5: dieselben Felder in tools/make_war.py
    {&autumn[0], FAR, 21, 6.4f, 11.6f, .25f, .3125f, .34375f, .5f, .006f},
    {&autumn[1], FAR, 19, 4.2f, 11.4f, 0, .3125f, .25f, .5f, .007f},
    {&autumn[2], FAR, 19, 3.6f, 11.8f, .59375f, .3125f, .21875f, .5f, .010f},
    {&autumn[3], 75, 7, .95f, 2.5f, .8125f, .3125f, .1875f, .5f, .03f},
    {&autumn[4], 38, 7, .62f, .85f, .3125f, .8125f, .25f, .1875f, .09f},
};
struct Instance { const Plant *plant; bool inside; float grow; } nearby[420];
int nearbyCount;

// ------------------------------------------------------------- Verdeckung
//
// Steht die Kamera über dem Gelände und ist nicht gekippt, dann ist in jedem
// Bildstreifen alles vom unteren Rand bis zur höchsten Geländekante davor
// verdeckt. Dichte Büsche und Felsen stehen auf dem Boden und verlängern
// diesen Bereich nach oben. Je Streifen und Tiefenstufe genügt darum eine
// Zahl: die Zeile, ab der abwärts nichts mehr zu sehen ist. Was in Stufe k
// steht, verdeckt nur Dinge ab Stufe k + 1, die Reihenfolge ist also egal.
constexpr int COLS = 40, STEPS = 32;
constexpr float COL = 640.f / COLS, STEP = 4;
float horizon[STEPS + 1][COLS];
bool hiding;                            // Verdeckung in diesem Bild benutzbar

void coverBegin() {
    hiding = culling && fabsf(view.r.z) < .001f && strikeTime < 0;
    for (auto &row : horizon) for (float &y : row) y = 480;
}

void cover(float x0, float x1, float y, float depth) {
    int k = int(depth * (1 / STEP)) + 1;
    if (k > STEPS || y >= 480) return;
    int a = int(ceilf(fmaxf(x0, 0) * (1 / COL))), b = int(fminf(x1, 640) * (1 / COL));
    for (int c = a; c < b; ++c) horizon[k][c] = fminf(horizon[k][c], y);
}

// Ebene knapp unter der tiefsten Stelle einer Kachel: wer dahinter liegt, liegt
// auch hinter dem Gelände. Lohnt nur für Hänge und Berge.
void coverPlate(float px, float py, float qx, float qy, float lo) {
    if (lo < view.o.z - 1) return;
    float x[4], y[4], far = 0;
    for (int k = 0; k < 4; ++k) {
        Screen q = project({k == 1 || k == 2 ? qx : px, k > 1 ? qy : py, lo - .4f});
        if (q.d < 1) return;
        x[k] = q.x / q.d; y[k] = q.y / q.d;
        far = fmaxf(far, q.d);
    }
    float x0 = fminf(fminf(x[0], x[1]), fminf(x[2], x[3])), x1 = fmaxf(fmaxf(x[0], x[1]), fmaxf(x[2], x[3]));
    auto top = [&](float at) {
        float best = 480;
        for (int k = 0; k < 4; ++k) {
            int n = (k + 1) & 3;
            float w = x[n] - x[k], t = (at - x[k]) / w;
            if (fabsf(w) > .01f && t >= 0 && t <= 1) best = fminf(best, mix(y[k], y[n], t));
        }
        return best;
    };
    int a = int(ceilf(fmaxf(x0, 0) * (1 / COL))), b = int(clamp(x1, 0, 640) * (1 / COL));
    for (int c = a; c < b; ++c) cover(c * COL, (c + 1) * COL, fmaxf(top(c * COL), top((c + 1) * COL)), far);
}

void coverTile(int ci, int cj, float lo) {
    const float s = world.cell * World::CHUNK;
    coverPlate(ci * s, cj * s, (ci + 1) * s, (cj + 1) * s, lo);
}

// Die Pyramide: je Stufe eine Platte auf Höhe ihrer Oberkante
void coverMound() {
    if (!world.mound || !hiding) return;
    const Mound &m = *world.mound;
    for (int k = 0; k < m.tiers; ++k) {
        const float h = m.half(k) - .4f;
        coverPlate(m.x - h, m.y - h, m.x + h, m.y + h, m.ground + (k + 1) * m.height / m.tiers);
    }
}

void coverEnd() {
    for (int k = 1; k <= STEPS; ++k) for (int c = 0; c < COLS; ++c) horizon[k][c] = fminf(horizon[k][c], horizon[k - 1][c]);
}

// Bildrechteck mit Oberkante y, nächster Punkt in Tiefe `depth`
inline bool covered(float x0, float x1, float y, float depth) {
    if (!hiding || depth < STEP) return false;
    int k = int(depth * (1 / STEP));
    const float *row = horizon[k > STEPS ? STEPS : k];
    int a = int(fmaxf(x0, 0) * (1 / COL)), b = int(fminf(x1, 639) * (1 / COL));
    for (int c = a; c <= b; ++c) if (y < row[c]) return false;
    return true;
}

bool coveredBox(Vec lo, Vec hi) {
    if (!hiding) return false;
    float x0 = 1e9f, x1 = -1e9f, y = 1e9f, d = 1e9f;
    for (int k = 0; k < 8; ++k) {
        Screen q = project({k & 1 ? hi.x : lo.x, k & 2 ? hi.y : lo.y, k & 4 ? hi.z : lo.z});
        if (q.d < STEP) return false;
        float i = 1 / q.d;
        x0 = fminf(x0, q.x * i); x1 = fmaxf(x1, q.x * i); y = fminf(y, q.y * i); d = fminf(d, q.d);
    }
    return covered(x0, x1, y, d);
}

// Die Kameramatrix ist geladen. Erst Bäume, Felsen und Büsche sammeln und die
// dichten als Verdecker eintragen, danach zeichnen, was übrig bleibt. Farn und
// Gras verdecken nichts und werden nur in sichtbaren Kacheln angesehen.
struct Candidate { const Plant *plant; Screen base, top; float grow, r; bool model, inside; } candidates[2000];
int candidateCount;
void drawPlant(const Candidate &q);

void collectPlants(uint32_t from, uint32_t end, bool direct) {
    for (uint32_t k = from; k < end; ++k) {
        const Plant &p = world.plants[k];
        const Kind &t = KINDS[p.kind];
        float dx = p.x - view.o.x, dy = p.y - view.o.y, d2 = dx * dx + dy * dy;
        float s = p.scale * .01f;
        const float own = p.kind == BOULDER ? fminf(t.reach, 260 * s) : t.reach;       // ein Kiesel in 100 m ist ein Bildpunkt, kostet aber so viel wie ein Fels
        const float reach = fminf(own, air.far);
        if (d2 > reach * reach) continue;
        float r = fmaxf(t.half, t.height * .5f) * s * 1.2f;
        bool tall = p.kind == TREE || p.kind == GIANT;
        Vec at{p.x, p.y, p.z - (tall ? .5f * s : .05f)};
        if (quakeH > 0) at.z += heave(p.y);
        if (p.y > gustY + 12) continue;                 // steckt schon in der Wolke
        Screen b = project(at);
        float side = fabsf(b.x - 320 * b.d), wide = 320 * b.d, margin = r * view.focal * 1.25f;
        if (b.d < -r || side > wide + margin) continue;
        float d = sqrtf(d2), grow = t.reach < FAR ? clamp((own - d) * (6 / own), 0, 1) : 1;
        // hohes Kraut weicht vor der Kamera zurück, statt das Bild zu füllen
        if (p.kind == BROADLEAF || p.kind == SHRUB) grow *= clamp(d * .35f - .4f, .15f, 1);
        bool model = d < t.near * ease;
        Screen top = project({at.x, at.y, at.z + t.height * s * grow});
        if (p.y > gustY - 45) {                         // der Wind davor legt den Wald um
            const float a = smooth((p.y - gustY + 45) * (1 / 45.f)) * 1.42f, h = t.height * s * grow;
            top = project({at.x, at.y - sinf(a) * h, at.z + cosf(a) * h});
        }
        if (!model && (b.d < NEAR || top.d < NEAR || top.y > 480 * top.d || b.y < 0)) continue;
        const Candidate found{&p, b, top, grow, r, model, b.d > r + NEAR && side + margin < wide};
        if (direct) { drawPlant(found); continue; }
        if (candidateCount == 2000) return;
        candidates[candidateCount++] = found;
        if (hiding && b.d > 1.5f && b.d < STEP * STEPS && ((p.kind == SHRUB && view.focal < 480) || p.kind == BOULDER)) {      // gezoomt sieht man durch Laub
            // Kern: gemessen an den Bildern der Pflanzen, siehe README
            float tall = p.kind == SHRUB ? .68f : .40f, broad = p.kind == SHRUB ? model ? .48f : .60f : .55f;
            Screen q = project({at.x, at.y, at.z + t.height * s * grow * tall});
            float i = 1 / q.d, w = t.half * s * grow * broad * view.focal * i, x = q.x * i;
            cover(x - w, x + w, q.y * i, b.d + r * .5f);
        }
    }
}

void drawPlant(const Candidate &q) {
    const Plant &p = *q.plant;
    const Kind &t = KINDS[p.kind];
    const Screen &b = q.base, &top = q.top;
    if (b.d > STEP + q.r) {
        float i = 1 / b.d, j = 1 / top.d, w = t.half * p.scale * .01f * q.grow * view.focal * (q.model ? 1.5f : 1) * fmaxf(i, j);
        // Modelle ragen etwas über ihr Bild hinaus
        float y = top.y * j - (q.model ? .15f * fabsf(b.y * i - top.y * j) + 2 : 0);
        if (covered(fminf(b.x * i, top.x * j) - w, fmaxf(b.x * i, top.x * j) + w, y, q.model ? b.d - q.r : b.d)) { ++stats.hidden; return; }
    }
    if (q.model) {
        if (nearbyCount < 420) nearby[nearbyCount++] = {&p, q.inside, q.grow};
        return;
    }
    pvr_vertex_t *v = room(p.kind >= FIR ? M_FIR : M_BILLBOARD, 4);
    if (!v) return;
    float w = t.half * p.scale * .01f * q.grow * view.focal, l = t.u + .003f, e = t.u + t.us - .003f + (p.kind == FIR && p.rot & 2 ? .5f : 0), hi = t.v + .003f, lo = t.v + t.vs - .003f;
    if (p.kind == FIR && p.rot & 2) l += .5f;                // zwei Bilder im Wechsel
    if (p.rot & 1) { float o = l; l = e; e = o; }
    uint32_t col = 0xff000000 | p.light * 0x10101u;
    if (inRing) { col |= p.light * 0x10101u; if (moody) col = mooded(col); col = warmed(col, glowAt(p.x, p.y) * .7f); }
    else if (atNight) col = tinted(0xffffffff, tintOf(p.light * (1 / 255.f), glowAt(p.x, p.y)));
    const float i = frsqrt(b.d * b.d), j = frsqrt(top.d * top.d), wi = w * i, wj = w * j, bx = b.x * i, by = b.y * i, tx = top.x * j, ty = top.y * j;
    v[0] = {PVR_CMD_VERTEX, bx - wi, by, i, {{l, lo}}, col, 0};
    v[1] = {PVR_CMD_VERTEX, tx - wj, ty, j, {{l, hi}}, col, 0};
    v[2] = {PVR_CMD_VERTEX, bx + wi, by, i, {{e, lo}}, col, 0};
    v[3] = {PVR_CMD_VERTEX_EOL, tx + wj, ty, j, {{e, hi}}, col, 0};
}

void drawNearby(float time) {
    for (int k = 0; k < nearbyCount; ++k) {
        const Plant &p = *nearby[k].plant;
        const Kind &t = KINDS[p.kind];
        float s = p.scale * .01f * nearby[k].grow, wind = sinf(time * 1.3f + p.x * .3f + p.y * .2f) * t.sway;
        bool tall = p.kind == TREE || p.kind == GIANT;
        meshInside = nearby[k].inside && t.height * s < 3;      // hohe Bäume ragen oben oft hinaus
        place(*t.mesh, {p.x, p.y, p.z - (tall ? .5f * s : 0) + (quakeH > 0 ? heave(p.y) : 0)}, p.rot * (2 * PI / 255), s, p.light + 1, wind, wind * .6f);
    }
    meshInside = false;
}

// ---------------------------------------------------------------- Schatten

const uint8_t *shadeMap;                // 1024 x 1024 Halbbytes, verschränkt

uint32_t spread(uint32_t v) {
    v = (v | v << 8) & 0xff00ff;
    v = (v | v << 4) & 0xf0f0f0f;
    v = (v | v << 2) & 0x33333333;
    return (v | v << 1) & 0x55555555;
}

float shadeAt(float x, float y) {
    if (!shadeMap) return 0;
    float k = 1024 / (world.n * world.cell);
    uint32_t i = uint32_t(clamp(x * k, 0, 1023)), j = uint32_t(clamp(y * k, 0, 1023)), t = spread(j) | spread(i) << 1;
    return ((shadeMap[t >> 1] >> (t & 1 ? 4 : 0)) & 15) * (1 / 15.f);
}

// Figuren: Umriss aus den Gliedern in ein kleines Bild rechnen und dieses auf
// die Geländezellen legen. Drei Sätze, weil der PVR ein Bild später liest.
constexpr int CASTS = M_CAST_END - M_CAST, SIZE = 64, LIMBS = 150;
struct Limb { float ax, ay, bx, by, ra, rb; } limbs[LIMBS];
int limbCount, castSlot;
struct Kept { const void *who; uint32_t seen; int buffer, half; bool still; float x0, y0, x1, y1; } kept[CASTS];
Vec castFoot;
pvr_ptr_t castTexture[3][CASTS];
pvr_poly_hdr_t castHeader[2][3][CASTS]; // 64 und 32 Texel

// ---------------------------------------------------------------- Himmel

void sprite(Mat m, Vec dir, float dist, float size, uint32_t c) {
    Vec o = view.o + dir * dist, r = view.r * size, u = view.u * size;
    Point p[4] = {{project(o - r - u), 0, 1, c}, {project(o - r + u), 0, 0, c}, {project(o + r - u), 1, 1, c}, {project(o + r + u), 1, 0, c}};
    emit(m, p, 4);
}

void drawNightSky(float time) {
    loadMatrix(view);
    struct { float el; uint32_t c; } band[] = {{-.5f, air.horizon}, {.04f, air.horizon}, {.16f, 0xff141c2c}, {.45f, 0xff0c1322}, {1.55f, 0xff060a16}};
    constexpr int SEG = 12;
    for (int b = 0; b < 4; ++b) for (int half = 0; half < 2; ++half) {
        Point p[SEG + 2];
        for (int k = 0; k <= SEG / 2; ++k) for (int q = 0; q < 2; ++q) {
            float a = 2 * PI * (k + half * SEG / 2) / SEG, e = band[b + 1 - q].el;
            Vec dir{cosf(a) * cosf(e), sinf(a) * cosf(e), sinf(e)};
            // brennender Horizont im Süden
            float burn = clamp(-dir.y, 0, 1) * clamp(1 - e * 2.2f, 0, 1) * (.32f + .03f * sinf(time * 2.3f + a * 3)) + flash * .35f;
            p[k * 2 + q] = {project(view.o + dir * 600), 0, 0, warmed(band[b + 1 - q].c, clamp(burn, 0, 1))};
        }
        emit(M_SKY, p, SEG + 2);
    }
    for (int k = 0; k < 90; ++k) {                  // Sterne, gleichmäßig über die Kuppel gestreut
        float a = k * 2.399963f, z = .16f + .8f * float(k * 37 % 90) / 90, r = sqrtf(1 - z * z);
        Vec d{cosf(a) * r, sinf(a) * r, z};
        if (dot(d, view.f) < .5f) continue;
        float twinkle = .55f + .45f * sinf(time * 2 + k * 1.7f);
        sprite(M_GLOW, d, 590, 1.3f + (k % 7 == 0) * 1.4f, uint32_t((70 + 150 * twinkle) * clamp(z * 3, 0, 1)) << 24 | (k % 5 ? 0xd8e4ff : 0xffe4c0));
    }
    const Vec moon = unit(Vec{SUN.x, SUN.y, .42f});
    sprite(M_GLOW, moon, 580, 120, 0x384a68a0);
    sprite(M_GLOW, moon, 580, 34, 0xa0c8d8f0);
    sprite(M_GLOW, moon, 580, 17, 0xffffffff);
    sprite(M_GLOW, moon, 580, 14, 0xffffffff);
}

void drawSky(float time) {
    if (atNight) { if (!inTown) drawNightSky(time); return; }
    loadMatrix(view);
    const uint32_t HORIZON = air.horizon;
    const bool field = inField, late = HORIZON == LATE.horizon || field, grey = onBeach, winter = HORIZON == WINTER.horizon;
    struct { float el; uint32_t c; } band[] = {{-.30f, HORIZON}, {.05f, HORIZON}, {.20f, submerged ? HORIZON : grey ? 0xffa7b0b5 : winter ? 0xffb4c4d6 : late ? 0xffd6c8ac : 0xffb4cfd2}, {.50f, submerged ? HORIZON : grey ? 0xff8b969e : winter ? 0xff93abc6 : late ? 0xff9db4bc : 0xff83b3cc}, {1.55f, submerged ? HORIZON : winter ? 0xff6484a8 : late ? 0xff56809f : 0xff4d86b4}};
    constexpr int SEG = 12;
    for (int b = 0; b < 4; ++b) for (int half = 0; half < 2; ++half) {
        Point p[SEG + 2];
        for (int k = 0; k <= SEG / 2; ++k) for (int q = 0; q < 2; ++q) {
            float a = 2 * PI * (k + half * SEG / 2) / SEG, e = band[b + 1 - q].el;
            Vec dir{cosf(a) * cosf(e), sinf(a) * cosf(e), sinf(e)};
            float glow = clamp(dot(dir, unit({SUN.x, SUN.y, .3f})), 0, 1);
            p[k * 2 + q] = {project(view.o + dir * 600), 0, 0, blend(band[b + 1 - q].c, 0xfffff0cc, glow * glow * glow * (grey ? .25f : .55f))};
        }
        emit(M_SKY, p, SEG + 2);
    }
    if (submerged) return;
    if (grey) {                                         // Wolkenbänke ziehen, dahinter ein heller Fleck
        sprite(M_GLOW, SUN, 590, 200, 0x50fff4e0);
        for (int k = 0; k < 14; ++k) {
            const float a = k * .449f + time * .0016f, e = .10f + .11f * (k * 5 % 7);
            const Vec d{cosf(a) * cosf(e), sinf(a) * cosf(e), sinf(e)};
            if (dot(d, view.f) < .3f) continue;
            const Vec o = view.o + d * 560, r = Vec{-sinf(a), cosf(a), 0} * (150 + k * 13 % 60), u{0, 0, 30.f + k * 7 % 22};
            const uint32_t c = k & 1 ? 0x68747e86 : 0x60d0d4d4;
            const Point p[4] = {{project(o - r - u), 0, 1, c}, {project(o - r + u), 0, 0, c}, {project(o + r - u), 1, 1, c}, {project(o + r + u), 1, 0, c}};
            emit(M_SMOKE, p, 4);
        }
        return;
    }
    if (field) {                                        // der Nebel zieht auch den Himmel zu
        sprite(M_GLOW, SUN, 590, 210, 0x90fff0d0);
        sprite(M_GLOW, SUN, 590, 60, 0xc0fff8e4);
        return;
    }
    // Ferne Bergketten im Norden, in zwei Schichten; ein Vulkan raucht
    for (int layer = 0; layer < 2; ++layer) {
        uint32_t c = winter ? layer ? 0xffaebfd0 : 0xffdce6ee : late ? layer ? 0xffb0a88e : 0xffc4b898 : layer ? 0xffa3b8b4 : 0xffb6c8c2;
        Point p[26];
        for (int part = 0; part < (winter ? 10 : 4); ++part) {
            for (int k = 0; k <= 12; ++k) {
                int i = part * 12 + k;
                float a = winter ? i * (2 * PI / 120) : -.35f + i * (3.85f / 48), dist = layer ? 480 : 540;
                float h = .085f + .035f * sinf(i * 1.3f + layer * 2) + .022f * sinf(i * 2.9f + layer) - layer * .03f;
                if (winter) h = layer ? .06f + .045f * fabsf(sinf(a * 5)) + .022f * fabsf(sinf(a * 13 + 1)) + .012f * fabsf(sinf(a * 31)) : .10f + .085f * fabsf(sinf(a * 3 + .5f)) + .045f * fabsf(cosf(a * 8)) + .026f * fabsf(sinf(a * 19)) + .012f * (i & 1);
                else if (!layer) { float v = fabsf(a - 1.95f); if (v < .30f) h = fmaxf(h, .235f - fmaxf(v, .035f) * .62f); }
                if (!winter) h *= clamp((a + .35f) * 3, 0, 1) * clamp((3.5f - a) * 3, 0, 1);
                Vec d{cosf(a), sinf(a), 0};
                p[k * 2] = {project(view.o + (d + Vec{0, 0, h}) * dist), 0, 0, c};
                p[k * 2 + 1] = {project(view.o + (d + Vec{0, 0, -.04f}) * dist), 0, 0, HORIZON};
            }
            emit(M_SKY, p, 26);
        }
    }
    if (!winter) for (int k = 0; k < 6; ++k) {
        float t = time * .012f + k / 6.f;
        t -= floorf(t);
        Vec d{cosf(1.95f + t * .22f), sinf(1.95f + t * .22f), .215f + t * .2f};
        sprite(M_SMOKE, d, 530, 22 + 60 * t, uint32_t(150 * (1 - t) * clamp(t * 8, 0, 1)) << 24 | 0x8c9698);
    }
    sprite(M_GLOW, SUN, 590, 170, 0x80fff0c8);
    sprite(M_GLOW, SUN, 590, 48, 0xfffffbe8);
    if (winter) return;
    // Flugsaurier kreisen über der Bucht
    for (int k = 0; k < 5; ++k) {
        float a = time * (.09f + k * .008f) + k * 1.4f, rad = 50 + k * 11;
        Vec o{235 + cosf(a) * rad, 200 + k * 16 + sinf(a) * rad, 52 + k * 5.f + 4 * sinf(time * .3f + k)};
        Vec f{-sinf(a), cosf(a), 0}, l{-f.y, f.x, .25f};
        float flap = sinf(time * 2.2f + k * 2) * clamp(sinf(time * .35f + k) + .4f, 0, 1) * .5f;
        uint32_t c = 0xff4a4a48;
        Vec up{0, 0, 1};
        Corner w[] = {{o + l * 3.4f + up * (flap * 3) - f * .5f, 0, 0, c}, {o + l * 1.5f + up * (flap * 1.6f) + f * .5f, 0, 0, c}, {o + f * .5f, 0, 0, c}};
        tri(M_PLAIN, w[0], w[1], {o - f * .5f, 0, 0, c});
        tri(M_PLAIN, w[1], w[2], {o - f * .5f, 0, 0, c});
        Corner v[] = {{o - l * 3.4f + up * (flap * 3 + 1.7f) - f * .5f, 0, 0, c}, {o - l * 1.5f + up * (flap * 1.6f + .75f) + f * .5f, 0, 0, c}};
        tri(M_PLAIN, v[0], v[1], {o - f * .5f, 0, 0, c});
        tri(M_PLAIN, v[1], w[2], {o - f * .5f, 0, 0, c});
        tri(M_PLAIN, {o + f * 1.5f + up * .1f, 0, 0, c}, {o + l * .16f, 0, 0, c}, {o - l * .16f, 0, 0, c});
    }
}

void drawSea(float time) {
    // offenes Meer jenseits des Kartenrands
    loadMatrix(view);
    float w = world.n * world.cell;
    const float deep = onBeach ? -470 : -260;
    const uint32_t tone = onBeach ? 0xff44545a : 0xff2f7e94;
    for (int k = 0; k < 6; ++k) {
        Point p[4];
        for (int q = 0; q < 4; ++q) {
            float x = -200 + (w + 400) * (k + (q >> 1)) / 6, y = q & 1 ? deep : 12;
            p[q] = {project({x, y, -.15f}), x * .125f - k * 18 + time * .021f, y * .125f + time * .034f, tone};
        }
        emit(M_SEA, p, 4);
    }
}

// ---------------------------------------------------------------- Effekte

// Zum Betrachter gedreht: Rechts und oben sind im Bildraum feste Richtungen, darum
// genügen ein Punkt und eine Teilung. Geladen ist dabei stets die Matrix der Kamera.
void billboard(Mat m, Vec at, float size, uint32_t c, float spin = 0) {
    const Screen s = project(at);
    if (s.d < NEAR) return;
    const float i = frsqrt(s.d * s.d), k = size * view.focal * i, cs = spin == 0 ? k : cosf(spin) * k, sn = spin == 0 ? 0 : sinf(spin) * k, x = s.x * i, y = s.y * i;
    const float e = fabsf(cs) + fabsf(sn);
    if (x + e < 0 || x - e > 640 || y + e < 0 || y - e > 480) return;
    pvr_vertex_t *v = room(m, 4);
    if (!v) return;
    v[0] = {PVR_CMD_VERTEX, x - cs + sn, y + sn + cs, i, 0, 1, c, 0};
    v[1] = {PVR_CMD_VERTEX, x - cs - sn, y + sn - cs, i, 0, 0, c, 0};
    v[2] = {PVR_CMD_VERTEX, x + cs + sn, y - sn + cs, i, 1, 1, c, 0};
    v[3] = {PVR_CMD_VERTEX_EOL, x + cs - sn, y - sn - cs, i, 1, 0, c, 0};
}

void drawRift(const Game &g) {
    const bool vale = g.act == Game::VALLEY;
    if (inField ? g.tearSize <= 0 : !vale && g.goal < story::REACH_RIFT) return;
    const Vec RIFT = inField ? war::RIFT : vale ? valley::RIFT : story::RIFT;
    loadMatrix(view);
    float t = g.time, z = world.height(RIFT.x, RIFT.y);
    Vec at{RIFT.x, RIFT.y, z + 3.7f};
    if (!vale) at.z = z + 3.4f;
    // Lichtsäule als Wegweiser, weit über den Fels hinaus
    Vec side = unit(Vec{view.r.x, view.r.y, 0});
    for (int k = 0; k < 2; ++k) {
        float w = (k ? .9f : 2.8f) * (1 + .12f * sinf(t * 5 + k));
        uint32_t c = k ? 0x70d8fff0 : 0x5040a8d0, e = c & 0xffffff;
        Point p[6] = {{project(at - side * w), 0, .5f, c}, {project(at - side * w + Vec{0, 0, 130}), 0, .5f, e}, {project(at), .5f, .5f, c}, {project(at + Vec{0, 0, 130}), .5f, .5f, e}, {project(at + side * w), 1, .5f, c}, {project(at + side * w + Vec{0, 0, 130}), 1, .5f, e}};
        emit(M_BEAM, p, 6);
    }
    if (length(at - view.o) > 170) return;
    // Riss: gezackte Mandel, zur Schlucht hin offen
    constexpr int R = 9;
    for (int layer = 0; layer < 2; ++layer) {
        Point p[2 * R];
        for (int k = 0; k < R; ++k) {
            float v = float(k) / (R - 1), w = sinf(v * PI) * (layer ? 1.25f : 1.9f) * (1 + .1f * sinf(t * 3 + k * 2.1f)) + .03f;
            float jag = .35f * sinf(k * 2.7f) + .08f * sinf(t * 7 + k * 5);
            Vec c = at + Vec{jag, -.2f * layer, (v - .5f) * 7.2f};
            uint32_t col = layer ? 0xffffffff : 0xff70b8d8;
            p[k * 2] = {project(c - Vec{w, 0, 0}), 0 + t * .07f, v * 2 - t * .3f, col};
            p[k * 2 + 1] = {project(c + Vec{w, 0, 0}), 1 + t * .07f, v * 2 - t * .3f, col};
        }
        emit(M_RIFT, p, 2 * R);
    }
    billboard(M_GLOW, at, 6 + .4f * sinf(t * 6), 0x9080e0ff);
    for (int k = 0; k < 14; ++k) {
        float q = t * .5f + k * .37f;
        q -= floorf(q);
        float a = k * 2.4f + t;
        billboard(M_GLOW, at + Vec{cosf(a), sinf(a) * .7f, sinf(a * 1.7f)} * ((1 - q) * 5), .16f, uint32_t(q * 255) << 24 | 0xb0f0ff);
    }
}

void drawRifle(const Game &g) {
    const Player &m = g.me;
    if (!m.armed) return;
    float z = m.zoom * m.zoom * (3 - 2 * m.zoom), re = m.reload > 0 ? sinf(clamp(m.reload / 1.7f, 0, 1) * PI) : 0;
    float bx = sinf(m.bob) * .012f * (1 - z), bz = -fabsf(cosf(m.bob)) * .012f * (1 - z);
    View v = view;
    v.o = {0, 0, 0}; v.f = {1, 0, 0}; v.r = {0, -1, 0}; v.u = {0, 0, 1};
    v.focal = 430;
    Vec at{mix(.33f, .375f, z) - m.kick * .035f, mix(-.125f, 0, z) + bx + m.sway * .02f, mix(-.155f, -.0725f, z) + bz - re * .16f - clamp(m.pitch, -1, 1) * .012f};
    float yaw = mix(.045f, 0, z) + m.sway * .05f, pitch = m.kick * .025f - re * .45f + mix(.03f, 0, z), c = cosf(yaw), s = sinf(yaw);
    Vec ax = unit(Vec{c, s, pitch}), up = unit(Vec{0, -re * .5f, 1}), ay = unit(cross(up, ax)), az = cross(ax, ay);
    float light = clamp(lightAt(m.pos) + (m.flash > 0 ? .3f : 0), 0, 1), glow = atNight ? fmaxf(glowAt(m.pos.x, m.pos.y), m.flash > 0 ? .5f : .12f) : 0;
    View world = view;
    view = v;
    auto part = [&](Prop p, Vec o) { loadMatrix(view, ax, ay, az, o); drawMesh(props[p], uint32_t(256 * light), 9, glow); };
    part(P_RIFLE, at);
    part(P_RIFLE_R, at);
    // beim Nachladen holt die linke Hand das Magazin: weg nach unten und zurück
    float t = m.reload > 0 ? clamp(1 - m.reload / 1.7f, 0, 1) : 0, reach = sinf(clamp((t - .12f) / .3f, 0, 1) * PI) + .8f * sinf(clamp((t - .46f) / .34f, 0, 1) * PI);
    part(P_RIFLE_L, at + (az * -.26f - ax * .10f + ay * .06f) * reach);
    if (m.flash > 0) {
        Vec tip = at + ax * .84f + az * .034f;
        for (int k = 0; k < 2; ++k) {
            float q = k ? .05f : .13f;
            uint32_t c = k ? 0xfffff8d8 : 0xffffa040;
            Point p[4] = {{project(tip + Vec{0, q, -q}), 0, 1, c}, {project(tip + Vec{0, q, q}), 0, 0, c}, {project(tip + Vec{0, -q, -q}), 1, 1, c}, {project(tip + Vec{0, -q, q}), 1, 0, c}};
            emit(M_GLOW, p, 4);
        }
    }
    view = world;
    loadMatrix(view);
}

// Das MG des Türschützen: hängt im Blick, wird im Rohr rot, wenn es heiß läuft
void drawGun(const Game &g) {
    const Player &m = g.me;
    View v = view, keep = view;
    v.o = {0, 0, 0}; v.f = {1, 0, 0}; v.r = {0, -1, 0}; v.u = {0, 0, 1};
    v.focal = 400;
    view = v;
    float z = m.zoom, jolt = m.kick * (.5f + .5f * sinf(g.shots * 2.3f));
    Vec at{mix(.44f, .40f, z) - jolt * .022f, mix(-.10f, -.055f, z) + m.sway * .02f, mix(-.215f, -.175f, z) - jolt * .004f - m.reload * .02f};
    float yaw = m.sway * .05f + mix(.03f, 0, z);
    Vec ax = unit(Vec{1, yaw, .015f - fminf(m.reload, 1) * .12f + jolt * .008f}), ay = unit(cross({0, 0, 1}, ax)), az = cross(ax, ay);
    float glow = m.flash > 0 ? .5f : .2f + flash;
    for (Prop p : {P_M60, P_M60_R, P_M60_L}) { loadMatrix(view, ax, ay, az, at); drawMesh(props[p], 256, 9, glow); }
    loadMatrix(view);
    auto quad = [&](Vec o, float q, uint32_t c) {
        Point p[4] = {{project(o + Vec{0, q, -q}), 0, 1, c}, {project(o + Vec{0, q, q}), 0, 0, c}, {project(o + Vec{0, -q, -q}), 1, 1, c}, {project(o + Vec{0, -q, q}), 1, 0, c}};
        emit(M_GLOW, p, 4);
    };
    if (g.heat > .35f) for (int k = 0; k < 4; ++k) quad(at + ax * (.50f + k * .07f) + az * .035f, .035f, uint32_t((g.heat - .35f) * 200) << 24 | 0xff3808);
    if (m.flash > 0) { quad(at + ax * .84f + az * .035f, .19f, 0xffff9838); quad(at + ax * .84f + az * .035f, .08f, 0xfffff4d0); }
    view = keep;
    loadMatrix(view);
}

// ---------------------------------------------------------------- Vorspiel

// Flamme: aufrechtes Bild, eins von sechzehn, zwei überlagert
void flame(Vec at, float w, float h, float frame, uint32_t c) {
    Vec r = unit(Vec{view.r.x, view.r.y, 0}) * w;
    int k = int(frame) & 15;
    float u = (k & 3) * .25f + .004f, v = (k >> 2) * .25f + .004f, e = .242f;
    Vec up{0, 0, h};
    Point p[4] = {{project(at - r), u, v + e, c}, {project(at - r + up), u, v, c}, {project(at + r), u + e, v + e, c}, {project(at + r + up), u + e, v, c}};
    emit(M_FIRE, p, 4);
}

void segment(Mat m, Vec a, Vec b, float w, uint32_t c, uint32_t d) {      // Strich quer zum Blick
    Vec s = unit(cross(b - a, a - view.o)) * w;
    Point p[4] = {{project(a - s), 0, .5f, c}, {project(a + s), 1, .5f, c}, {project(b - s), 0, .5f, d}, {project(b + s), 1, .5f, d}};
    emit(m, p, 4);
}

void drawHeli(const Game &g) {
    const Heli &h = g.heli;
    if (!h.here && g.stage != night::FALL) return;
    const bool inside = g.riding();
    float d = length(h.pos - view.o), glow = atNight ? inside ? .16f + flash : glowAt(h.pos.x, h.pos.y) * .8f + .05f : 0;
    if (d > air.far || (!inside && !visible(h.pos + h.u * 1.5f, 8))) return;
    loadMatrix(view, h.f * 1, h.l, h.u, h.pos);
    drawMesh(huey[d < 26 ? 0 : 1], 256, 9, glow);
    loadMatrix(view);
    // Rotor: zwei verwischte Blätter, dazu die Scheibe
    const Vec hub = h.at({-.05f, 0, 3.05f});
    for (int k = 0; k < 4; ++k) {
        float a = h.rotor + k * PI * .5f + (k & 1) * 1.2f, w = k & 1 ? .32f : .16f;
        Vec x = h.f * cosf(a) + h.l * sinf(a), y = h.l * cosf(a) - h.f * sinf(a);
        uint32_t c = (k & 1 ? 0x28000000u : 0x70000000u) | (atNight ? 0x141820 : 0x303430);
        Point p[4] = {{project(hub - y * w), 0, 0, c}, {project(hub + x * 6.8f - y * w * 2.4f), 0, 0, c}, {project(hub + y * w), 0, 0, c}, {project(hub + x * 6.8f + y * w * 2.4f), 0, 0, c}};
        emit(M_BLUR, p, 4);
    }
    if (!inside) {
        Vec t = h.at({-6.85f, .25f, 2.35f});
        for (int k = 0; k < 2; ++k) {
            float a = h.rotor * 2.2f + k * PI * .5f;
            Vec x = h.f * cosf(a) + h.u * sinf(a), y = h.u * cosf(a) - h.f * sinf(a);
            Point p[4] = {{project(t - x * 1.1f - y * .12f), 0, 0, 0x60101418}, {project(t + x * 1.1f - y * .12f), 0, 0, 0x60101418}, {project(t - x * 1.1f + y * .12f), 0, 0, 0x60101418}, {project(t + x * 1.1f + y * .12f), 0, 0, 0x60101418}};
            emit(M_BLUR, p, 4);
        }
        if (atNight && sinf(g.time * 6) > .6f) billboard(M_GLOW, h.at({-4.5f, 0, 2.3f}), .8f, 0xffff3020);
        // Pilot; wer mitfliegt, sieht ihn nicht
        Soldier p;
        p.who = KOWALSKI; p.active = p.ride = p.sitting = true; p.pos = {1.5f, -.45f, .55f};
        drawSoldier(p, g.time, h);
    }
    if (g.stage == night::HIT || g.stage == night::FALL) {
        Vec t = h.at({-4.8f, 0, 1.6f});
        for (int k = 0; k < 3; ++k) flame(t - h.f * (k * .7f) - Vec{0, 0, .6f}, 1.1f, 2.2f, g.time * 18 + k * 5, 0xe0ffffff);
        billboard(M_GLOW, t, 3.5f, 0xb0ff8030);
    }
}

void drawHomes() {
    for (int k = 0; k < night::SITE_COUNT; ++k) {
        const night::Site &s = night::SITES[k];
        float d = flat({s.x, s.y}, view.o), big = s.kind < 2 ? 6 : 2.5f;
        if (d > (s.kind < 3 ? air.far : 45) || !visible({s.x, s.y, world.height(s.x, s.y) + big * .4f}, big)) continue;
        place(things[s.kind][d > 26 && s.kind < 2], {s.x, s.y, world.height(s.x, s.y) - .06f}, s.yaw, 1, 256);
    }
    loadMatrix(view);
}

void drawTraps(const Game &g) {
    for (const Trap &t : g.trap) {
        if (flat(t.pos, view.o) > 45) continue;
        Vec along{cosf(t.yaw), sinf(t.yaw), 0}, side{-along.y, along.x, 0};
        if (t.kind == WHIP) {
            // Der Arm sitzt links am Weg und schwingt über ihn hinweg in die Brust
            float q = t.sprung ? clamp(t.t / .16f, 0, 1) : 0, a = mix(1.75f, 0, q * q) + (t.sprung ? .10f * expf(-t.t * 2.5f) * sinf(t.t * 26) : 0);
            if (t.sprung && t.t < .16f) a += .02f;
            Vec x = side * -cosf(a) - along * sinf(a), y = along * -cosf(a) + side * sinf(a), foot = t.pos + side * 3.25f + along * .55f + Vec{0, 0, 1.12f};
            loadMatrix(view, x, y, {0, 0, 1}, foot);
            drawMesh(props[P_WHIP], 256, 9, glowAt(t.pos.x, t.pos.y));
            loadMatrix(view);
            segment(M_PLAIN, foot - Vec{0, 0, 1.2f}, foot + Vec{0, 0, .5f}, .05f, 0xff3c4428, 0xff3c4428);
        } else if (t.kind == WIRE && !t.sprung) {
            Vec a = t.pos + side * 2.2f, b = t.pos - side * 2.2f;
            a.z = world.height(a.x, a.y) + .26f;
            b.z = world.height(b.x, b.y) + .26f;
            for (Vec e : {a, b}) segment(M_PLAIN, e - Vec{0, 0, .4f}, e + Vec{0, 0, .22f}, .025f, 0xff5a6038, 0xff5a6038);
            float w = fmaxf(.005f, length(t.pos - view.o) * .0011f);
            segment(M_PLAIN, a, b, w, 0xffa8b0b0, 0xffa8b0b0);
            float q = g.time * .7f - floorf(g.time * .7f);          // Lichtreflex läuft am Draht entlang
            billboard(M_GLOW, mix(a, b, q), .16f, 0xc0d8e8ff);
            billboard(M_GLOW, a - Vec{0, 0, .1f}, .12f, 0x80ffb060);
        }
    }
}

void drawJets(const Game &g) {
    for (const Jet &j : g.jet) if (j.live) {
        Vec f = unit(j.vel), l = unit(cross({0, 0, 1}, f)), u = cross(f, l);
        auto at = [&](float x, float y, float z) { return Corner{j.pos + f * x + l * y + u * z, 0, 0, 0xff10141c}; };
        for (float s : {-1.f, 1.f}) {
            tri(M_PLAIN, at(3, 0, 0), at(-4.5f, s * 5.6f, .3f), at(-5.5f, 0, 0));         // Flügel, Höhen- und Seitenleitwerk
            tri(M_PLAIN, at(-6.5f, 0, .1f), at(-9.4f, s * 2.7f, -.5f), at(-9, 0, .1f));
            tri(M_PLAIN, at(9, 0, .1f), at(2, s * .9f, .5f), at(2, 0, -.7f));
            tri(M_PLAIN, at(2, s * .9f, .5f), at(-8.5f, s * .7f, .4f), at(2, 0, -.7f));
            billboard(M_GLOW, j.pos - f * 9.3f + l * (s * .6f), 1.7f, 0xffff9040);
            segment(M_GLOW, j.pos - f * 9 + l * (s * .6f), j.pos - f * 19 + l * (s * .6f), .8f, 0xe060a0ff, 0x00ff8030);
        }
        tri(M_PLAIN, at(-5, 0, .6f), at(-9.6f, 0, 3.0f), at(-9, 0, .4f));
    }
}

void drawPlanes(const Game &g);
void drawWarfare(const Game &g) {
    if (onBeach) drawPlanes(g); else drawJets(g);
    for (const Fire &f : g.fire) if (f.size > 0) {
        float d = length(f.pos - view.o);
        if (d > air.far * 1.15f || !visible(f.pos + Vec{0, 0, f.size * .7f}, f.size * 1.4f)) continue;
        float grow = clamp(f.age * 2.5f, 0, 1), s = f.size * (.35f + .65f * grow), seed = f.pos.x * 7;
        uint32_t c = uint32_t(clamp(1.25f - d / (air.far * 1.15f), 0, 1) * 235) << 24 | 0xffffff;
        flame(f.pos - Vec{0, 0, .15f}, s * .8f, s * 1.7f, g.time * 13 + seed, c);
        if (d < 34 && s > 1) flame(f.pos + view.r * (s * .45f) - Vec{0, 0, .1f}, s * .5f, s * 1.0f, g.time * 15 + seed + 7, c);
        if (d < 80) billboard(M_GLOW, f.pos + Vec{0, 0, s * .6f}, s * 2.1f, uint32_t(48 * flicker) << 24 | 0xff7020);
    }
    for (const Blast &b : g.blast) if (b.age < .85f) {
        float t = b.age / .85f, s = b.size * (.5f + 1.3f * sqrtf(t));
        uint32_t a = uint32_t((1 - t) * 255) << 24;
        const bool magic = g.act == Game::VALLEY, dark = inTown && b.size < 2.3f && g.town >= city::COURT;
        const uint32_t hot = magic ? 0x50a0ff : dark ? 0xa050ff : 0xffa050;
        billboard(M_GLOW, b.pos, s * 2.6f * (1 - t * .5f), a | hot);
        for (int k = 0; k < 5; ++k) {
            float q = k * 1.2566f + b.pos.x;
            flame(b.pos + view.r * (cosf(q) * s * .55f) + Vec{0, 0, sinf(q) * s * .3f - s * .5f}, s * .75f, s * 1.5f, t * 13 + k * 3, a | (magic ? 0x60a8ff : dark ? 0xb070ff : 0xffffff));
        }
        if (t < .3f) billboard(M_GLOW, b.pos, s * 1.4f, 0xffffffff);
    }
    for (const Tracer &t : g.tracer) if (t.age < .5f) {
        Vec d = t.b - t.a;
        float l = length(d), from = t.age * 260, to = fminf(from + 7, l);
        if (from >= l || l < 1) continue;
        d = d * (1 / l);
        Vec a = t.a + d * from, b = t.a + d * to;
        const float near = fminf(length(a - view.o), length(b - view.o));
        if (near < 1.5f) continue;
        float w = clamp(near * .0022f, .008f, .2f);
        if (inNeon && !inRing && t.ours) {                         // Schienengewehr: der ganze Weg leuchtet kurz nach
            const float k = 1 - t.age / .22f;
            if (k <= 0) continue;
            segment(M_GLOW, t.a + d * fminf(1.2f, l * .5f), t.b, .05f + near * .002f, uint32_t(k * 90) << 24 | 0x40c8ff, uint32_t(k * 230) << 24 | 0x60d8ff);
            segment(M_GLOW, t.a + d * fminf(1.2f, l * .5f), t.b, .014f + near * .0007f, uint32_t(k * 120) << 24 | 0xffffff, uint32_t(k * 255) << 24 | 0xffffff);
            continue;
        }
        uint32_t c = inRing ? t.ours ? 0xff50b8ff : 0xffff7830 : inNeon ? 0xffff3048 : t.ours ? 0xffff6a30 : 0xff70ff80;
        segment(M_GLOW, a, b, w * 2.4f, (c & 0xffffff) | 0x60000000, c);
        segment(M_GLOW, mix(a, b, .4f), b, w, 0xffffffff, 0xffffffff);
    }
    for (const Rocket &r : g.rocket) if (r.live) {
        Vec d = unit(r.vel);
        segment(M_PLAIN, r.pos, r.pos + d * 1.1f, .07f, 0xff202418, 0xff202418);
        billboard(M_GLOW, r.pos, 1.5f, 0xffff9a40);
        billboard(M_GLOW, r.pos, .5f, 0xffffffff);
        segment(M_GLOW, r.pos, r.pos - d * 6, .35f, 0xffffb060, 0x00ff6020);
    }
}

// Der Spalt am Nachthimmel: derselbe Riss, haushoch; am Strand mannshoch
void drawTear(const Game &g, float scale = 1, const Vec *where = nullptr) {
    if (g.tearSize <= 0) return;
    const Vec tear = where ? *where : g.tear;
    constexpr int R = 9;
    float t = g.time, k0 = g.tearSize * scale;
    Vec side = unit(Vec{view.r.x, view.r.y, 0});
    billboard(M_GLOW, tear, 75 * k0, 0xa060c8ff);
    for (int layer = 0; layer < 2; ++layer) {
        Point p[2 * R];
        for (int k = 0; k < R; ++k) {
            float v = float(k) / (R - 1), w = (sinf(v * PI) * (layer ? 8 : 13) * (1 + .12f * sinf(t * 3 + k * 2.1f)) + .3f) * k0;
            Vec c = tear + side * ((3.5f * sinf(k * 2.7f) + sinf(t * 7 + k * 5)) * k0) + Vec{0, 0, (v - .5f) * 62 * k0};
            uint32_t col = layer ? 0xffffffff : 0xff70b8d8;
            p[k * 2] = {project(c - side * w), t * .07f, v * 2 - t * .3f, col};
            p[k * 2 + 1] = {project(c + side * w), 1 + t * .07f, v * 2 - t * .3f, col};
        }
        emit(M_RIFT, p, 2 * R);
    }
    for (int k = 0; k < 8; ++k) {                      // Blitze aus dem Riss
        float a = k * .785f + floorf(t * 9 + k * .4f) * 1.9f, l = (18 + 22 * fabsf(sinf(a * 5))) * k0;
        Vec d = side * cosf(a) + Vec{0, 0, sinf(a)}, m = tear + d * (l * .5f) + side * (sinf(t * 31 + k * 4) * 3 * k0);
        segment(M_GLOW, tear, m, .6f * scale, 0xffffffff, 0xffa0e8ff);
        segment(M_GLOW, m, tear + d * l, .5f * scale, 0xffa0e8ff, 0x0060b0ff);
    }
}

// ---------------------------------------------------------------- Kapitel 2

void drawPyramid() {
    const Mound &m = *world.mound;
    if (flat({m.x, m.y}, view.o) - m.base > air.far || !visible({m.x, m.y, m.ground + 17}, 62)) return;
    loadMatrix(view);
    // eine Seite ist nur von außen zu sehen, von oben alle Absätze
    const bool above = view.o.z > m.ground + m.height / m.tiers;
    const float out[4] = {m.y - view.o.y, view.o.x - m.x, view.o.y - m.y, m.x - view.o.x};
    static constexpr Vec to[4] = {{0, -1, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}};
    for (int k = 0; k < 4; ++k) if ((above || out[k] > m.top) && visible(Vec{m.x, m.y, m.ground + 12} + to[k] * 26, 43)) drawMesh(pyramid[k], 256);
    const float dx = fmaxf(fabsf(view.o.x - m.x) - m.stair, 0), dy = fmaxf(fmaxf(m.foot - view.o.y, view.o.y - (m.y - m.top)), 0);
    if (out[0] > m.top - 1 || above) drawMesh(stairs[dx * dx + dy * dy > 42 * 42], 256);
    if (visible({m.x, m.y, m.ground + m.height + 5}, 17)) drawMesh(gate, 256);
}

void drawValley(const Game &g) {
    drawPyramid();
    for (int k = 0; k < valley::SITE_COUNT; ++k) {
        const valley::Site &s = valley::SITES[k];
        // Größe, Grenzen der drei Stufen, Sichtweite
        static constexpr struct { float big, near, mid, reach; } size[] = {{3, 13, 34, 150}, {2, 11, 28, 130}, {.6f, 999, 999, 70}, {.7f, 6, 16, 55}, {1, 8, 22, 100}, {.9f, 10, 24, 100}, {.9f, 8, 20, 70}, {2, 999, 999, 150}};
        const auto &q = size[s.kind];
        const float d = flat({s.x, s.y}, view.o), z = world.height(s.x, s.y);
        if (d > q.reach || !visible({s.x, s.y, z + q.big * .6f}, q.big)) continue;
        if (hidden({s.x, s.y, z}, q.big, q.big * 1.8f)) continue;
        // die Gesichter an der Treppe schauen dem Besucher entgegen
        place(sites[s.kind][(d > q.near * ease) + (d > q.mid * ease)], {s.x, s.y, z - .04f}, s.yaw, 1, uint32_t(256 * lightAt({s.x, s.y, z + 1})));
        loadMatrix(view);                                   // die nächste Prüfung rechnet wieder in Weltkoordinaten
        if (s.kind == valley::BASKET && !g.basket[k] && g.me.bow && d < 40) {
            for (int n = 0; n < 5; ++n) {                   // Pfeile ragen heraus
                const Vec up = unit(Vec{.18f * sinf(n * 2.3f + k), .18f * cosf(n * 1.7f + k), 1}), l = unit(cross(up, {1, 0, 0}));
                piece(P_ARROW_FAR, Vec{s.x + .05f * sinf(n * 3.f), s.y + .05f * cosf(n * 3.f), z + .62f}, up * -1, l, cross(up * -1, l), 1);
            }
            billboard(M_GLOW, {s.x, s.y, z + .7f}, .55f + .1f * sinf(g.time * 4), 0x48ffe0a0);
        }
    }
    if (g.vale < valley::SNEAK && flat(valley::BOW, view.o) < 60) {     // der Bogen lehnt am Feuer
        const Vec at = Vec{valley::BOW.x, valley::BOW.y, world.height(valley::BOW.x, valley::BOW.y) + .56f};
        const Vec up = unit(Vec{.35f, .3f, 1}), f = unit(cross(up, {.6f, -.8f, 0}));
        piece(P_BOW, at, f, cross(up, f), up, 1);
        piece(P_QUIVER, at + Vec{.35f, -.1f, -.25f}, up, unit(cross({1, 0, 0}, up)), unit(cross(up, unit(cross({1, 0, 0}, up)))), 1);
        if (g.vale == valley::TAKE_BOW) billboard(M_GLOW, at, .8f + .1f * sinf(g.time * 4), 0x70ffe0a0);
    }
}

void drawShafts(const Game &g) {
    for (const Shaft &s : g.shaft) {
        if (!s.live) continue;
        Vec at = s.pos, d = s.stuck ? s.vel : unit(s.vel);
        if (s.stuck && s.in >= 0) {                         // steckt in einem Gegner
            const Soldier &f = g.foe[s.in];
            const float c = cosf(f.yaw), q = sinf(f.yaw);
            at = f.pos + Vec{at.x * c - at.y * q, at.x * q + at.y * c, at.z};
            d = {d.x * c - d.y * q, d.x * q + d.y * c, d.z};
        }
        const float far = length(at - view.o);
        if (far > (s.stuck ? 45 : 140) || !visible(at, 1.5f)) continue;
        if (s.kind == Shaft::BOLT) {
            const float w = 1 + .25f * sinf(g.time * 60 + s.roll);
            const bool dark = inTown && !s.ours;            // Mabons Feuer ist violett, zurückgeworfen weiß
            billboard(M_GLOW, at, (inTown ? 1.6f : 1.1f) * w, dark ? 0xff9038ff : 0xff3878ff);
            billboard(M_GLOW, at, .42f * w, 0xffe8f4ff);
            segment(M_GLOW, at, at - d * 2.6f, .22f, dark ? 0xc0a060ff : 0xc060a0ff, dark ? 0x006020ff : 0x002040ff);
            for (int k = 0; k < 4; ++k) {                   // zuckende Funken
                const float a = k * 1.57f + floorf(g.time * 20) * 2.1f;
                const Vec e = at + view.r * (cosf(a) * .7f) + view.u * (sinf(a) * .7f);
                segment(M_GLOW, at, e, .05f, 0xffd0e8ff, 0x0060a0ff);
            }
            continue;
        }
        const bool lance = s.kind == Shaft::LANCE;
        if (far > 30) { segment(M_PLAIN, at, at - d * (lance ? 2.1f : .76f), fmaxf(.012f, far * .0009f), 0xff4a3a28, 0xff4a3a28); continue; }
        const Vec l = unit(cross(fabsf(d.z) < .95f ? Vec{0, 0, 1} : Vec{1, 0, 0}, d));
        const float quiver = s.stuck && s.age < .5f ? sinf(s.age * 70) * .03f * (1 - s.age * 2) : 0;
        piece(lance ? P_SPEAR : far < 8 ? P_ARROW : P_ARROW_FAR, at - d * .30f, unit(d + l * quiver), l, cross(d, l), lightAt(at));
        if (!lance) {                                       // Federn, zwei gekreuzte Flächen
            const Vec e = at - d * 1.04f, u = cross(d, l);
            for (Vec w : {l * .030f, u * .030f}) for (int q = -1; q < 2; q += 2) {
                const uint32_t c = 0xffc8b890;
                tri(M_PLAIN, {e, 0, 0, c}, {e + d * .15f, 0, 0, c}, {e + w * float(q) + d * .02f, 0, 0, c});
            }
        } else if (s.stuck) continue;
        if (s.stuck && s.kind == Shaft::ARROW && s.in < 0 && far < 25 && g.me.bow) billboard(M_GLOW, at - d * .8f, .16f + .03f * sinf(g.time * 5), 0x50ffe8b0);
    }
}

// Bogen in der Ich-Ansicht. Lage wie in tools/import_hands.py: x vorn, die Hände
// liegen fertig am Griff und an der Kerbe des Pfeils.
void drawBow(const Game &g) {
    const Player &m = g.me;
    const float z = m.draw * m.draw * (3 - 2 * m.draw), bx = sinf(m.bob) * .010f * (1 - z), bz = -fabsf(cosf(m.bob)) * .010f * (1 - z);
    const float after = m.cool > 0 ? clamp(m.cool / .42f, 0, 1) : 0, tremble = m.draw >= 1 ? .0012f * sinf(g.time * 31) : 0;
    View v = view, keep = view;
    v.o = {0, 0, 0}; v.f = {1, 0, 0}; v.r = {0, -1, 0}; v.u = {0, 0, 1};
    v.focal = 430;
    view = v;
    const Vec at{mix(.68f, .80f, z), mix(-.05f, -.005f, z) + bx + m.sway * .02f + tremble, mix(-.265f, -.115f, z) + bz - clamp(m.pitch, -1, 1) * .012f - m.kick * .015f + tremble};
    const float cant = mix(.80f, .30f, z), yaw = mix(.05f, .0f, z) + m.sway * .05f;
    const Vec f = unit(Vec{1, yaw, .02f * m.kick}), r0{0, -sinf(cant), cosf(cant)}, l = unit(cross(r0, f)), u = cross(f, l);
    const float bend = .45f * z, light = clamp(lightAt(m.pos), 0, 1);
    piece(P_BOW, at, f * (1 + bend), l, u * (1 - .10f * z), light);
    piece(P_BOW_L, at, f, l, u, light);
    // Die Rechte greift nach dem Schuss hinter den Rücken und legt den nächsten Pfeil auf
    const float reach = sinf(after * PI);
    const Vec nock = at - f * mix(.30f, .44f, z) + u * .03f;
    const Vec hand = nock - u * (reach * .30f) - f * (reach * .14f) - l * (reach * .10f);
    const bool loaded = m.arrows > 0 && (after < .45f || m.draw > 0);
    if (loaded) piece(P_ARROW, hand + f * .44f, f, l, u, light);
    piece(P_NOCK_R, hand, f, l, u, light);
    const Vec string = after > .5f || !loaded ? at - f * .29f + u * .03f : nock;
    for (int s = -1; s < 2; s += 2) {
        const Vec tip = at - f * (.275f * (1 + bend)) + u * (s * .615f * (1 - .10f * z)) + (s < 0 ? Vec{} : l * .0f);
        segment(M_PLAIN, tip, string, .0016f, 0xffb8a888, 0xffb8a888);
    }
    view = keep;
    loadMatrix(view);
}

// ---------------------------------------------------------------- Kapitel 3

// Feld auf dem Bogen der Dinge, in Bildpunkten von 1024
struct Field { float u, v, s; };
constexpr Field FLAGS[2] = {{512 / 1024.f, 512 / 1024.f, .25f}, {768 / 1024.f, 512 / 1024.f, .25f}}, TIMBER{768 / 1024.f, 768 / 1024.f, .125f};

void drawBanner(Vec at, float yaw, bool red, float time) {
    if (!visible(at + Vec{0, 0, 2.6f}, 2.8f)) return;
    const float light = lightAt(at), far = flat(at, view.o);
    const uint32_t pole = 0xff000000 | uint32_t(230 * light) * 0x10101u;
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * .05f, r{cosf(yaw + PI / 2), sinf(yaw + PI / 2), 0}, out{cosf(yaw), sinf(yaw), 0};
    const Corner p[4] = {{at - side, TIMBER.u + .01f, TIMBER.v + .11f, pole}, {at + side, TIMBER.u + .03f, TIMBER.v + .11f, pole}, {at - side + Vec{0, 0, 4.9f}, TIMBER.u + .01f, TIMBER.v + .01f, pole}, {at + side + Vec{0, 0, 4.9f}, TIMBER.u + .03f, TIMBER.v + .01f, pole}};
    strip(M_THINGS, p, 4);
    // Das Tuch hängt am Querholz und schwingt unten am weitesten
    const int rows = far < 25 ? 5 : 2;
    const Field &f = FLAGS[red];
    Corner c[12];
    for (int half = 0; half < 2; ++half) {
        for (int k = 0; k <= rows; ++k) for (int q = 0; q < 2; ++q) {
            const float v = float(k) / rows, u = (half + q) * .5f, w = v * v * .5f, a = sinf(time * 2.3f + v * 3.2f - u * 1.6f + at.x) * w + .22f * w;
            const float shade = light * (.80f + .24f * cosf(time * 2.3f + v * 3.2f - u * 1.6f + at.x));
            c[k * 2 + q] = {at + r * ((u - .5f) * 1.5f) + out * (a + .06f) + Vec{0, 0, 4.75f - v * 2.3f}, f.u + (.02f + .96f * u) * f.s, f.v + (.02f + .96f * v) * f.s, 0xff000000 | uint32_t(clamp(shade, 0, 1) * 255) * 0x10101u};
        }
        strip(M_THINGS, c, rows * 2 + 2);
    }
    const Vec bar = at + Vec{0, 0, 4.75f};
    const Corner b[4] = {{bar - r * .8f - Vec{0, 0, .04f}, TIMBER.u + .01f, TIMBER.v + .01f, pole}, {bar - r * .8f + Vec{0, 0, .04f}, TIMBER.u + .03f, TIMBER.v + .01f, pole}, {bar + r * .8f - Vec{0, 0, .04f}, TIMBER.u + .01f, TIMBER.v + .11f, pole}, {bar + r * .8f + Vec{0, 0, .04f}, TIMBER.u + .03f, TIMBER.v + .11f, pole}};
    strip(M_THINGS, b, 4);
}

// Dünnes Eis: ganze Schollen schließen bündig an, gebrochene kippen und treiben
void drawSlabs(const Game &g) {
    using namespace ice;
    const Vec middle{THIN_X + ACROSS * SLAB_X * .5f, THIN_Y + DOWN * SLAB_Y * .5f};
    if (!visible(middle, 46)) return;
    auto tone = [](Vec p, float k) {
        const int i = int(clamp(p.x / world.cell + .5f, 0, world.n)), j = int(clamp(p.y / world.cell + .5f, 0, world.n));
        return 0xff000000 | dim(world.ground[j * (world.n + 1) + i].ground, uint32_t(256 * k));
    };
    if (g.cracks > 0) for (int j = 0; j < 4; ++j) {     // schwarzes Wasser darunter
        Corner c[18];
        for (int i = 0; i <= 8; ++i) for (int q = 0; q < 2; ++q) {
            const Vec p{THIN_X + ACROSS * SLAB_X * i / 8.f, THIN_Y + DOWN * SLAB_Y * (j + 1 - q) / 4.f, -.24f + .05f * sinf(g.time * 1.7f + i * 1.3f + (j + 1 - q) * 2.1f)};
            c[i * 2 + q] = {p, p.x * .125f + g.time * .02f, p.y * .125f, 0xf0486878};
        }
        strip(M_WATER, c, 18);
    }
    for (int k = 0; k < SLABS; ++k) {
        const int i = k % ACROSS, j = k / ACROSS;
        Vec q[4] = {corner(i, j), corner(i + 1, j), corner(i, j + 1), corner(i + 1, j + 1)};
        const Vec c = (q[0] + q[1] + q[2] + q[3]) * .25f;
        const float since = g.cracks > 0 ? g.cracks - g.crackAt[k] : -1;
        if (!visible(c, 7)) continue;
        if (since > 0) {
            const float t = clamp(since * 1.2f, 0, 1), a = k * 2.4f, tilt = t * (.05f + .16f * expf(-since * .35f)) + .012f * sinf(g.time * 1.3f + k);
            const Vec lean{cosf(a) * tilt, sinf(a) * tilt};
            for (Vec &p : q) {
                p = c + (p - c) * (1 - .10f * t);
                p.z = -.10f * t - .10f * (k % 3 == 0) * t + (p.x - c.x) * lean.x + (p.y - c.y) * lean.y + .03f * t * sinf(g.time * 1.6f + k * 1.7f);
            }
            static constexpr int ring[5] = {0, 1, 3, 2, 0};
            Corner e[10];                               // Bruchkante
            for (int n = 0; n < 5; ++n) {
                const Vec p = q[ring[n]];
                e[n * 2] = {p, n * .5f, 0, 0xffb8d8e4};
                e[n * 2 + 1] = {p - Vec{0, 0, .34f}, n * .5f, .12f, 0xff5890a8};
            }
            strip(M_GROUND, e, 10);
        }
        Corner s[4];
        for (int n = 0; n < 4; ++n) s[n] = {q[n], q[n].x * .2f, q[n].y * .2f, tone(q[n], 1)};
        strip(M_GROUND, s, 4);
        // Vor dem Bruch laufen weiße Risse über das Eis
        if (g.cracks > 0 && since < 0 && since > -1.2f) for (int n = 0; n < 5; ++n) {
            const float a = n * 1.26f + k, l = 4.2f * (1 + since / 1.2f);
            const Vec m = c + Vec{cosf(a), sinf(a)} * (l * .5f) + Vec{sinf(a * 3), cosf(a * 5), .02f} * .4f, e = c + Vec{cosf(a + .25f), sinf(a + .25f), .02f} * l;
            segment(M_PLAIN, c + Vec{0, 0, .02f}, m, .05f, 0xffffffff, 0xffffffff);
            segment(M_PLAIN, m, e, .03f, 0xffffffff, 0xffd0e4f0);
        }
    }
}

void drawIce(const Game &g) {
    loadMatrix(view);
    drawSlabs(g);
    for (const ice::Site &s : ice::SITES) {
        static constexpr struct { float big, near, reach; } size[] = {{3.4f, 20, 170}, {2.8f, 16, 150}, {2.6f, 0, 150}, {2.6f, 0, 150}, {1.8f, 14, 90}, {2.6f, 0, 120}, {1.0f, 0, 60}, {.9f, 0, 60}};
        const auto &q = size[s.kind];
        const float d = flat({s.x, s.y}, view.o);
        const Vec at{s.x, s.y, world.height(s.x, s.y)};
        if (d > q.reach || !visible(at + Vec{0, 0, q.big * .7f}, q.big) || hidden(at, q.big * .7f, q.big * 1.8f)) continue;
        if (s.kind == ice::BANNER || s.kind == ice::BANNER_RED) { drawBanner(at, s.yaw, s.kind == ice::BANNER_RED, g.time); continue; }
        const float light = lightAt(at + Vec{0, 0, 1});
        if (s.kind == ice::SHIELDS) {                   // drei Lanzen als Bock, Schilde daran
            for (int k = 0; k < 3; ++k) {
                const float a = s.yaw + k * 2.1f;
                const Vec foot = at + Vec{cosf(a) * .42f, sinf(a) * .42f}, x = unit(at + Vec{0, 0, 1.75f} - foot), y = unit(cross(x, {cosf(a), sinf(a), .2f}));
                piece(Prop(P_LANCE + (d > 9)), foot + x * 1.2f, x, y, cross(x, y), light);
                if (k == 2) continue;
                const Vec n = unit(Vec{cosf(a), sinf(a), .35f}), u = unit(Vec{0, 0, 1} - n * n.z);
                piece(Prop((s.y < 300 ? P_KITE_B : P_KITE_R) + (d > 9)), foot + Vec{0, 0, .62f} + n * .08f, n, cross(u, n), u, light);
            }
            continue;
        }
        place(camp[s.kind][d > q.near * ease], at - Vec{0, 0, .05f}, s.yaw, s.kind == ice::PAVILION ? 1.3f : 1, uint32_t(256 * light));
        loadMatrix(view);
    }
    const Vec keep{ice::CASTLE.x, ice::CASTLE.y, world.height(ice::CASTLE.x, ice::CASTLE.y)};
    if (flat(keep, view.o) < air.far && visible(keep + Vec{0, 0, 10}, 30) && !hidden(keep, 14, 24)) { place(castle, keep, -1.015f, 1, 256); loadMatrix(view); }
    if (g.lake == ice::CHOOSE) {                        // das Schwert steckt im Schnee, der Schild lehnt daneben
        const Vec at = {ice::SWORD.x, ice::SWORD.y, world.height(ice::SWORD.x, ice::SWORD.y)};
        piece(P_SWORD, at + Vec{0, 0, .74f}, unit(Vec{.10f, .06f, -1}), unit(Vec{.7f, .7f, .1f}), unit(cross(unit(Vec{.10f, .06f, -1}), unit(Vec{.7f, .7f, .1f}))), 1);
        const Vec n = unit(Vec{.5f, .7f, .45f}), u = unit(Vec{0, 0, 1} - n * n.z);
        piece(P_HEATER, at + Vec{-.5f, .1f, .34f}, n, cross(u, n), u, 1);
        billboard(M_GLOW, at + Vec{0, 0, .7f}, .8f + .1f * sinf(g.time * 4), 0x60ffe8b0);
    }
}

// Reiter und das ferne Fußvolk, dieses als Bilder aus tools/make_crowd.py
void drawHosts(const Game &g) {
    for (const Rider &r : g.rider) if (r.active && flat(r.pos, view.o) < air.far) drawRider(r, g.time);
    loadMatrix(view);
    const bool back = g.lake == ice::RETREAT || g.lake == ice::BREAKING;
    const Vec side = unit(Vec{view.r.x, view.r.y, 0}) * 1.175f;
    for (const Extra &e : g.extra) {
        if (!e.active) continue;
        const float d = flat(e.pos, view.o);
        const bool lying = e.fall > .5f;
        if (d < (lying ? 1.5f : 6.f) || d > air.far || !visible(e.pos + Vec{0, 0, 1}, 1.3f)) continue;
        const float yaw = e.ours && !(back && e.speed > .5f) ? PI / 2 : -PI / 2, rel = wrap(atan2f(view.o.y - e.pos.y, view.o.x - e.pos.x) - yaw), a = fabsf(rel);
        const float p = e.phase;
        const int number = int(&e - g.extra), col = lying ? number & 7 : e.speed > .5f ? int(p * 3) % 3 : p < .35f ? 3 : p < .5f ? 4 : p < .6f ? 5 : p < .7f ? 6 : 7, row = lying ? e.ours ? 6 : 7 : (a < 1.08f ? 0 : a < 2.1f ? 1 : 2) + (e.ours ? 0 : 3);
        float u = col * .125f + .002f, w = u + .121f;
        const float v = row * .125f + .002f;
        if (rel < 0 && !lying) { const float o = u; u = w; w = o; }
        const uint32_t c = 0xff000000 | uint32_t(250 * lightAt(e.pos)) * 0x10101u;
        const Vec at = e.pos - Vec{0, 0, .12f}, up{0, 0, 2.35f};
        const Corner q[4] = {{at - side, u, v + .121f, c}, {at - side + up, u, v, c}, {at + side, w, v + .121f, c}, {at + side + up, w, v, c}};
        strip(M_CROWD, q, 4);
        // Im Getümmel stehen neben jedem noch bis zu zwei weitere, mit eigener Haltung
        if (g.lake == ice::MELEE && d < 62) for (int n = 0; n < (d < 34 ? 2 : 1); ++n) {
            const float turn = number * 2.4f + n * 3.3f;
            const Vec o{(1.7f + .5f * n) * cosf(turn), 2.3f * sinf(turn), 0};
            const float away = flat(e.pos + o, view.o);
            if (away < 12.5f) continue;
            const bool ours = n ? e.ours : !e.ours, flip = ours == (view.r.x > 0);
            const float t = p + number * .37f + n * .5f + g.time * .45f, f = t - floorf(t);
            const int pose = f < .35f ? 3 : f < .5f ? 4 : f < .6f ? 5 : f < .7f ? 6 : 7;
            const float x = pose * .125f + .002f, y = ((fabsf(view.f.x) > .7f ? ours == (view.f.y < 0) ? 0 : 2 : 1) + (ours ? 0 : 3)) * .125f + .002f, l = flip ? x : x + .121f, r = flip ? x + .121f : x;
            const Corner k[4] = {{at + o - side, l, y + .121f, c}, {at + o - side + up, l, y, c}, {at + o + side, r, y + .121f, c}, {at + o + side + up, r, y, c}};
            strip(M_CROWD, k, 4);
        }
        if (d < 34 && e.sink <= 0 && !lying) {                    // Fleck statt Schatten
            const Vec o = e.pos + Vec{-SUN.x * .8f, -SUN.y * .8f, .03f}, l = unit(Vec{SUN.x, SUN.y, 0}), n{-l.y, l.x, 0};
            const Corner s[4] = {{o - l - n * .35f, 0, 0, 0x60101828}, {o + l - n * .35f, 1, 0, 0x60101828}, {o - l + n * .35f, 0, 1, 0x60101828}, {o + l + n * .35f, 1, 1, 0x60101828}};
            strip(M_SHADOW, s, 4);
        }
    }
}

void drawHail(const Game &g);
void drawWinter(const Game &g) {
    drawHail(g);
    // Atem der Kämpfer
    auto breath = [&](const Soldier &f) {
        const float d = flat(f.pos, view.o), t = g.time * .45f + f.phase * .3f + f.pos.x - floorf(g.time * .45f + f.phase * .3f + f.pos.x);
        if (!f.active || f.health <= 0 || d > 11 || t > .6f) return;
        const Vec o = f.pos + Vec{cosf(f.yaw), sinf(f.yaw)} * (.24f + t * .5f) + Vec{0, 0, 1.62f + t * .12f - f.crouch * .36f};
        billboard(M_SMOKE, o, .07f + .26f * t, uint32_t((1 - t / .6f) * 90) << 24 | 0xf4f8ff, t);
    };
    for (const Soldier &f : g.foe) breath(f);
    breath(g.squad[WHITLOCK]);
    for (const Spark &s : g.spark) if (s.age < .28f) {
        const float t = s.age / .28f;
        const uint32_t a = uint32_t((1 - t) * 255) << 24;
        billboard(M_GLOW, s.pos, .34f * (1 - t) + .08f, a | 0xffe0a0);
        for (int k = 0; k < 7; ++k) {
            const float q = k * .9f + s.pos.x * 5;
            const Vec d = view.r * cosf(q) + view.u * (sinf(q) + .3f), o = s.pos + d * (t * (.35f + .1f * (k % 3))) - Vec{0, 0, t * t * .3f};
            segment(M_GLOW, o, o + d * (.10f * (1 - t) + .02f), .012f, a | 0xffd080, a | 0xfff4d0);
        }
    }
    if (g.lake == ice::ROAD && view.o.y < 125) {        // violettes Licht über dem Nordturm
        const Vec at{ice::CASTLE.x + 3, ice::CASTLE.y + 9, world.height(ice::CASTLE.x, ice::CASTLE.y) + 24};
        const float k = clamp((g.points - 5.5f) * .4f, 0, 1);
        billboard(M_GLOW, at, (7 + sinf(g.time * 3)) * k, uint32_t(k * 200) << 24 | 0xa050ff);
        billboard(M_GLOW, at, 2.2f * k, uint32_t(k * 255) << 24 | 0xf0d8ff);
        segment(M_BEAM, at, at + Vec{0, 0, 70}, 1.6f * k, uint32_t(k * 140) << 24 | 0xa060ff, 0x00a060ff);
    }
    if (inTown) return;                                 // dort fällt er anders, siehe town.inc
    // Schneefall: ein Kasten Flocken, der mit der Kamera wandert
    constexpr float BOX = 18, HIGH = 9;
    for (int k = 0; k < 130; ++k) {
        const float a = k * 12.9898f, b = k * 78.233f, c = k * 37.719f;
        auto in = [](float v, float o, float size) { v = (v - o) / size + .5f; return o + (v - floorf(v) - .5f) * size; };
        const Vec p{in(a * 3.1f + g.time * (1.3f + .3f * (k % 5)) + .4f * sinf(g.time + a), view.o.x, BOX), in(b * 2.7f - g.time * .5f + .3f * sinf(g.time * 1.3f + b), view.o.y, BOX), in(c - g.time * (1.1f + .15f * (k % 7)), view.o.z + 1.5f, HIGH)};
        const float d = dot(p - view.o, view.f);
        if (d < .5f) continue;
        billboard(M_SHADOW, p, .022f + .010f * (k % 3), uint32_t(clamp((BOX * .5f - d) * .4f, 0, 1) * 225) << 24 | 0xffffff);
    }
}

// Schwert und Schild der Ich-Ansicht: x vorn, y links, z oben, die Hände liegen
// aus tools/import_hands.py fertig an Griff und Riemen.
void drawBlade(const Game &g) {
    struct Hold { Vec at, dir; };
    static constexpr Hold REST{{.58f, -.25f, -.27f}, {.52f, .13f, .84f}};
    static constexpr Hold CUTS[3][3] = {
        {{{.46f, -.40f, -.12f}, {.10f, -.40f, .90f}}, {{.62f, -.10f, -.20f}, {.52f, .78f, .34f}}, {{.50f, .24f, -.34f}, {.25f, .95f, -.12f}}},
        {{{.50f, .16f, -.20f}, {.10f, .74f, .66f}}, {{.62f, .02f, -.22f}, {.55f, -.72f, .42f}}, {{.50f, -.36f, -.34f}, {.25f, -.95f, -.05f}}},
        {{{.46f, -.16f, .00f}, {-.30f, .16f, .93f}}, {{.64f, -.10f, -.18f}, {.74f, .26f, .60f}}, {{.56f, -.04f, -.44f}, {.86f, .22f, -.40f}}}};
    static Hold now = REST;
    static Vec shieldAt{.50f, .34f, -.40f}, shieldOut{.8f, .5f, .1f};
    static float last;
    const Player &m = g.me;
    const float dt = clamp(g.time - last, 0, .1f);
    last = g.time;
    auto between = [](const Hold &a, const Hold &b, float t) { t = clamp(t, 0, 1); t = t * t * (3 - 2 * t); return Hold{mix(a.at, b.at, t), unit(mix(a.dir, b.dir, t))}; };
    Hold want = REST;
    float bash = 0;
    if (m.swing > 0 && m.cut < 3) {
        const float hit = m.cut == 2 ? .42f : .36f, t = m.swing;
        const Hold *k = CUTS[m.cut];
        want = t < hit * .35f ? k[0] : t < hit ? between(k[0], k[1], (t - hit * .35f) / (hit * .65f)) : t < .62f ? between(k[1], k[2], (t - hit) / (.62f - hit)) : between(k[2], REST, (t - .62f) / .38f);
    } else if (m.swing > 0) bash = sinf(clamp(m.swing / .8f, 0, 1) * PI);
    else if (m.load > 0) want = between(REST, m.load > .42f ? CUTS[2][0] : CUTS[m.cut == 0][0], m.load > .42f ? (m.load - .42f) * 6 + .3f : m.load * 5);
    const float bx = sinf(m.bob) * .012f, bz = -fabsf(cosf(m.bob)) * .012f, fast = clamp(dt * 34, 0, 1), limp = m.stagger > 0 ? .10f : 0;
    now.at = mix(now.at, want.at, fast);
    now.dir = unit(mix(now.dir, want.dir, fast));
    const float up = m.guard;
    shieldAt = mix(shieldAt, mix(mix(Vec{.62f, .45f, -.50f}, Vec{.70f, .15f, -.27f}, up), Vec{.92f, .08f, -.18f}, bash) - Vec{.10f * m.kick * up, 0, limp}, fast);
    shieldOut = unit(mix(shieldOut, mix(mix(Vec{.80f, .55f, .10f}, Vec{1, .10f, .08f}, up), Vec{1, 0, .15f}, bash), fast));
    View v = view, keep = view;
    v.o = {0, 0, 0}; v.f = {1, 0, 0}; v.r = {0, -1, 0}; v.u = {0, 0, 1};
    v.focal = 430;
    view = v;
    const float light = clamp(lightAt(m.pos), 0, 1);
    const Vec sway{0, bx + m.sway * .02f, bz - clamp(m.pitch, -1, 1) * .012f};
    const Vec at = now.at + sway - Vec{0, 0, limp}, f = now.dir, w{-.4f, -.65f, -.65f}, e = unit(w - f * dot(w, f)), l = e * -.945f + cross(f, e) * .328f, u = cross(f, l);     // der Unterarm kommt stets von rechts unten
    heldGlow = atNight ? glowAt(m.pos.x, m.pos.y) * .9f + .04f : -1;
    piece(P_SWORD, at, f, l, u, light);
    piece(P_SWORD_R, at, f, l, u, light);
    const Vec n = shieldOut, z = unit(Vec{0, .10f * (1 - up), 1} - n * n.z), s = shieldAt + sway * .7f;
    piece(P_SHIELD, s, n, cross(z, n), z, light * .9f);
    piece(P_SHIELD_L, s, n, cross(z, n), z, light);
    heldGlow = -1;
    view = keep;
    loadMatrix(view);
}

// ---------------------------------------------------------------- Anzeige

#include "town.inc"
#include "field.inc"
#include "strand.inc"

struct Glyph { uint8_t x, y, w, advance; };
Glyph glyph[256];

void rect(Mat m, float x, float y, float w, float h, float z, uint32_t c, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1) {
    pvr_vertex_t *v = room(m, 4);
    if (!v) return;
    for (int i = 0; i < 4; ++i)
        v[i] = {i == 3 ? uint32_t(PVR_CMD_VERTEX_EOL) : uint32_t(PVR_CMD_VERTEX), x + (i >> 1) * w, y + !(i & 1) * h, z, i >> 1 ? u1 : u0, i & 1 ? v0 : v1, c, 0};
}

const Glyph *next(const char *&s) {      // UTF-8, nur was die Schrift enthält
    uint32_t c = uint8_t(*s++);
    if (c >= 0xe0) { c = (c & 15) << 12 | (s[0] & 63) << 6 | (s[1] & 63); s += 2; }
    else if (c >= 0xc0) { c = (c & 31) << 6 | (s[0] & 63); s += 1; }
    return &glyph[c < 256 ? c : c >> 8 == 0x20 ? 0x80 | (c & 31) : '?'];
}

float width(const char *s, float k) {
    float w = 0;
    while (*s && *s != '\n') w += next(s)->advance * k;
    return w;
}

void text(float x, float y, const char *s, uint32_t c, float k = 1, bool center = false) {
    s = text::tr(s);
    while (*s) {
        float at = center ? x - width(s, k) / 2 : x;
        while (*s && *s != '\n') {
            const Glyph &g = *next(s);
            if (g.w > 2) {
                float u = g.x / 256.f, v = g.y / 256.f, e = (g.x + g.w) / 256.f, f = (g.y + 23) / 256.f;
                rect(M_TEXT, at + 1.5f, y + 1.5f, g.w * k, 23 * k, 101, (c >> 25) << 24, u, v, e, f);
                rect(M_TEXT, at, y, g.w * k, 23 * k, 102, c, u, v, e, f);
            }
            at += g.advance * k;
        }
        if (*s) { ++s; y += 27 * k; }
    }
}

// Zeile eines Menüs: die gewählte liegt auf einem Balken, mit Pfeilen, wo links und rechts etwas ändern
void option(float y, const char *s, bool on, float k, bool less = false, bool more = false, float time = 0) {
    s = text::tr(s);
    const float half = width(s, k) / 2, sway = 2 * sinf(time * 5);
    if (on) rect(M_FILL, 320 - half - 40, y - 2, half * 2 + 80, 27 * k + 1, 100, 0xa0583010);
    text(320, y, s, on ? 0xffffe8a0 : 0xb8ffffff, k, true);
    if (on && less) text(320 - half - 22 - sway, y, "<", 0xffffe8a0, k, true);
    if (on && more) text(320 + half + 22 + sway, y, ">", 0xffffe8a0, k, true);
}

// Seite „Steuerung“: Belegung des Geräts, mit dem zuletzt gespielt wurde, und die Einstellungen
void panel(const Game &g) {
    static const char *const HELP[][3] = {
        {"Stick", "Maus oder Pfeiltasten", "umsehen"},
        {"Y / A", "W / S", "vor und zurück"},
        {"X / B", "A / D", "nach links und rechts"},
        {"R", "Linke Maustaste", "schießen, schlagen"},
        {"L", "Rechte Maustaste", "zielen, Schild heben"},
        {"Steuerkreuz oben", "Leertaste", "springen"},
        {"Steuerkreuz unten", "C", "ducken und aufstehen"},
        {"Steuerkreuz links", "Umschalt halten", "laufen"},
        {"Steuerkreuz rechts", "R", "nachladen, Schildstoß"},
        {"START", "Esc", "Pausenmenü"}};
    rect(M_FILL, 0, 0, 640, 480, 98, 0xb0000000);
    text(320, 32, "Steuerung", 0xffffe8b0, 1.4f, true);
    float y = 88;
    for (const auto &h : HELP) {
        const char *key = text::tr(h[g.keys]);
        text(296 - width(key, .72f), y, key, 0xffffe8a0, .72f);
        text(320, y, h[2], 0xffffffff, .72f);
        y += 23;
    }
    char line[64];
    snprintf(line, sizeof line, "%s: %d", text::tr("Empfindlichkeit"), g.handling.sense);
    option(334, line, g.slot == Game::SLOT_SENSE, .85f, g.handling.sense > 1, g.handling.sense < Handling::MOST, g.time);
    option(363, g.handling.flip ? text::tr("Hoch und runter umkehren: an") : text::tr("Hoch und runter umkehren: aus"), g.slot == Game::SLOT_FLIP, .85f, true, true, g.time);
    option(392, "Zurück", g.slot == Game::SLOT_BACK, .85f);
    text(320, 432, g.keys ? "Pfeiltasten: wählen und ändern   ESC: zurück" : "Steuerkreuz: wählen und ändern   B: zurück", 0xc0ffffff, .62f, true);
}

void subtitle(const Game &g) {
    if (g.lineTime > 0) {
        uint32_t a = uint32_t(clamp(g.lineTime * 2, 0, 1) * 255) << 24;
        text(320, 344, g.line.who, a | 0xffd070, .8f, true);
        // Lange Zeilen an Leerzeichen umbrechen, alle etwa gleich lang, damit kein
        // Wort allein steht. Nur neu rechnen, wenn der Text wechselt.
        static char b[160];
        static const char *last;
        if (const char *line = text::tr(g.line.text); line != last) {
            last = line;
            auto wrapAt = [&](float most) {
                snprintf(b, sizeof b, "%s", line);
                int lines = 1;
                for (char *s = b; width(s, .85f) > most; ++lines) {
                    char *cut = nullptr;
                    for (char *q = s; *q; ++q) if (*q == ' ') { *q = 0; bool fits = width(s, .85f) <= most; *q = ' '; if (!fits) break; cut = q; }
                    if (!cut) return 99;
                    *cut = '\n';
                    s = cut + 1;
                }
                return lines;
            };
            const int lines = wrapAt(540);
            if (lines > 1 && lines < 99) {
                float most = width(line, .85f) / lines;
                while (most < 540 && wrapAt(most) > lines) most += 8;
                if (most >= 540) wrapAt(540);
            }
        }
        text(320, 366, b, a | 0xffffff, .85f, true);
    }
}

#include "impact.inc"
#include "neon.inc"
inline bool gloomy(const Game &g) { return g.gloom > .5f; }
#include "ring.inc"

const char *const CHAPTERS[] = {"", "Kapitel 1: Der Spalt", "Kapitel 2: Die Pyramide", "Kapitel 3: Das Eis", "Kapitel 4: Camelot", "Kapitel 5: Rauch und Musketen", "Kapitel 6: Der Strand", "Kapitel 7: Der letzte Tag", "Kapitel 8: Neonregen", "Kapitel 9: Der Ring"};

void hud(const Game &g) {
    const Player &m = g.me;
    char line[48];
    if (m.hurt > 0 || m.health < 30) {
        float k = fmaxf(m.hurt * .45f, m.health < 30 ? .16f + .06f * sinf(g.time * 5) : 0);
        rect(M_FILL, 0, 0, 640, 480, 90, uint32_t(k * 255) << 24 | 0x900808);
    }
    if (onBeach && g.sunk > shore::FLIGHT) rect(M_FILL, 0, 0, 640, 480, 90, uint32_t(clamp((g.sunk - shore::FLIGHT) * 5, .2f, 1) * (submerged ? 58 : 40)) << 24 | (submerged ? 0x7a1408 : 0x601008));
    else if (onBeach && g.beach == shore::LANDING && g.stageTime > shore::THROWN + shore::SURFACE && g.stageTime < shore::THROWN + shore::SURFACE + 3)      // Blut und Salz in den Augen
        rect(M_FILL, 0, 0, 640, 480, 90, uint32_t((shore::THROWN + shore::SURFACE + 3 - g.stageTime) * 22) << 24 | 0x701008);
    if (g.white > 0) rect(M_FILL, 0, 0, 640, 480, 95, uint32_t(g.white * 255) << 24 | 0xf0fffa);
    if (g.black > 0) rect(M_FILL, 0, 0, 640, 480, 96, uint32_t(clamp(g.black, 0, 1) * 255) << 24);
    const char *goal = inRing ? ring::GOALS[g.arc] : inNeon ? neon::GOALS[g.era] : inDoom ? last::GOALS[g.fate] : onBeach ? shore::GOALS[g.beach] : inField ? war::GOALS[g.field] : g.act == Game::CITY ? city::GOALS[g.town] : g.prologue() ? night::GOALS[g.stage] : g.act == Game::VALLEY ? valley::GOALS[g.vale] : g.act == Game::ICE ? ice::GOALS[g.lake] : story::GOALS[g.goal];
    if (g.paused) {                                     // im Menü stört die Anzeige, aber die Aufgabe hilft
        if (!g.panel && *goal) text(320, 112, goal, 0xfff4e8b0, .9f, true);
        return;
    }
    if (onBeach && g.beach == shore::LANDING && (g.sunk > 0 || g.stageTime < shore::THROWN)) { subtitle(g); return; }      // wie im Film: nichts im Bild
    if (strikeTime >= 0) {                              // der Einschlag gehört ganz dem Bild
        if (shot) { rect(M_FILL, 0, 0, 640, 46, 94, 0xff000000); rect(M_FILL, 0, 434, 640, 46, 94, 0xff000000); }
        subtitle(g);
        return;
    }
    if (g.riding()) {
        if (inNeon && !inRing) rideHud(g);
        if (g.stage == night::FLY) {
            text(36, 408, "Rumpf", 0xc0e8e4c8, .7f);
            rect(M_FILL, 36, 432, 154, 12, 100, 0x80101410);
            rect(M_FILL, 38, 434, 150 * clamp(g.heli.hull, 0, 100) / 100, 8, 101, g.heli.hull < 30 ? 0xffd04028 : 0xffc8d090);
            text(450, 408, m.reload > 0 ? "Rohr zu heiß!" : "Rohr", m.reload > 0 ? 0xfff09060 : 0xc0e8e4c8, .7f);
            rect(M_FILL, 450, 432, 154, 12, 100, 0x80101410);
            rect(M_FILL, 452, 434, 150 * g.heat, 8, 101, g.heat > .7f ? 0xffe05028 : 0xffd8b060);
            float gap = 12 + m.kick * 8;
            for (int k = 0; k < 4; ++k) {
                float dx = k == 0 ? -gap - 10 : k == 1 ? gap : -1, dy = k == 2 ? -gap - 10 : k == 3 ? gap : -1;
                rect(M_FILL, 320 + dx, 240 + dy, k < 2 ? 10 : 2, k < 2 ? 2 : 10, 100, 0xc0ffd890);
            }
            if (g.stageTime < 8) text(320, 34, night::GOALS[g.stage], uint32_t(clamp(8 - g.stageTime, 0, 1) * 255) << 24 | 0xf4e8b0, 1, true);
        }
        subtitle(g);
        return;
    }
    rect(M_FILL, 36, 432, 154, 12, 100, 0x80101410);
    rect(M_FILL, 38, 434, 150 * m.health / 100, 8, 101, m.health < 30 ? 0xffd04028 : 0xffc8d090);
    if (m.hidden) text(38, 404, "Versteckt", 0xffb8e098, .8f);
    if (m.armed && !m.bow && !m.musket && !(onBeach && m.gunner)) {
        snprintf(line, sizeof line, "%d / %d", m.clip, m.spare);
        text(604 - width(line, 1.1f), 422, line, m.clip < 5 ? 0xfff09060 : 0xfff0f0d8, 1.1f);
        if (m.zoom < .5f) {
            float gap = 7 + m.kick * 6;
            for (int k = 0; k < 4; ++k) {
                float dx = k == 0 ? -gap - 7 : k == 1 ? gap : -1, dy = k == 2 ? -gap - 7 : k == 3 ? gap : -1;
                rect(M_FILL, 320 + dx, 240 + dy, k < 2 ? 7 : 2, k < 2 ? 2 : 7, 100, 0xb0f0f0e0);
            }
        }
    }
    if (inField && (m.musket || m.gunner)) {
        const float left = m.gunner ? g.gunLoad / Game::LOADING : m.clip ? 0 : m.reload > 0 ? m.reload / war::RELOAD_TIME : 1;
        const char *s = text::tr(left > 0 ? m.gunner ? "Whitlock lädt …" : "Lädt …" : "Geladen");
        text(604 - width(s, .75f), 404, s, left > 0 ? 0xfff0b070 : 0xfff0f0d8, .75f);
        rect(M_FILL, 480, 434, 124, 10, 100, 0x80101410);
        rect(M_FILL, 482, 436, 120 * (1 - left), 6, 101, left > 0 ? 0xffd8a050 : 0xffc8d090);
        if (m.gunner || m.zoom < .5f) {
            const float gap = (m.gunner ? 14 : 9) + m.kick * 10;
            const uint32_t c = left > 0 ? 0x70f0c090 : 0xb0f0f0e0;
            for (int k = 0; k < 4; ++k) {
                const float dx = k == 0 ? -gap - 7 : k == 1 ? gap : -1, dy = k == 2 ? -gap - 7 : k == 3 ? gap : -1;
                rect(M_FILL, 320 + dx, 240 + dy, k < 2 ? 7 : 2, k < 2 ? 2 : 7, 100, c);
            }
            rect(M_FILL, 319, 239, 2, 2, 100, c);
        }
        if (g.field == war::HOLD && g.stageTime > 1 && g.stageTime < 17) {
            const uint32_t a = uint32_t(clamp(fminf(g.stageTime - 1, 17 - g.stageTime), 0, 1) * 230) << 24;
            text(320, 78, g.keys ? "Maus links: schießen, ganz nah zustechen\nMaus rechts: zielen      C: ducken" : "R: schießen, ganz nah zustechen\nL: zielen      Steuerkreuz runter: ducken", a | 0xf0f0e0, .7f, true);
        }
    }
    const Soldier &colonel = g.foe[Game::HIGH];
    if (inField && g.field == war::VILLAGE && colonel.active && colonel.fight) {
        text(320, 408, "Colonel Ashcombe", 0xffe8d0c8, .75f, true);
        rect(M_FILL, 200, 434, 240, 10, 100, 0x80101410);
        rect(M_FILL, 202, 436, 236 * clamp(colonel.health / 220, 0, 1), 6, 101, 0xffb03028);
    }
    if (m.bow) {
        snprintf(line, sizeof line, text::tr(m.arrows == 1 ? "%d Pfeil" : "%d Pfeile"), m.arrows);
        text(604 - width(line, 1.f), 422, line, m.arrows < 4 ? 0xfff09060 : 0xfff0f0d8, 1.f);
        const float gap = mix(16, 5, m.draw) + m.kick * 5;                  // zieht sich beim Spannen zusammen
        const uint32_t c = m.draw >= 1 ? 0xf0ffe090 : 0xb0f0f0e0;
        for (int k = 0; k < 4; ++k) {
            float dx = k == 0 ? -gap - 7 : k == 1 ? gap : -1, dy = k == 2 ? -gap - 7 : k == 3 ? gap : -1;
            rect(M_FILL, 320 + dx, 240 + dy, k < 2 ? 7 : 2, k < 2 ? 2 : 7, 100, c);
        }
        rect(M_FILL, 319, 239, 2, 2, 100, c);
    }
    if (onBeach && m.gunner) {
        const char *s = text::tr(m.reload > 0 ? "Zu heiß …" : "MG 42");
        text(604 - width(s, .75f), 404, s, m.reload > 0 ? 0xfff0b070 : 0xfff0f0d8, .75f);
        rect(M_FILL, 480, 434, 124, 10, 100, 0x80101410);
        rect(M_FILL, 482, 436, 120 * clamp(g.heat, 0, 1), 6, 101, g.heat > .75f ? 0xffe05828 : 0xffd8b070);
    }
    const Soldier &falk = g.foe[Game::HIGH];
    if (onBeach && g.beach == shore::BATTERY && falk.active && falk.fight && falk.health > 0) {
        text(320, 408, "Leutnant Falk", 0xffd8d8d0, .75f, true);
        rect(M_FILL, 200, 434, 240, 10, 100, 0x80101410);
        rect(M_FILL, 202, 436, 236 * clamp(falk.health / 240, 0, 1), 6, 101, 0xffb03028);
    }
    const Soldier &high = g.foe[Game::HIGH];
    if (g.act == Game::VALLEY && g.vale == valley::PRIEST && high.active) {
        text(320, 408, "Hohepriester", 0xffe8d8b0, .75f, true);
        rect(M_FILL, 200, 434, 240, 10, 100, 0x80101410);
        rect(M_FILL, 202, 436, 236 * clamp(high.health / 600, 0, 1), 6, 101, g.shield > .3f ? 0xff60a0e0 : 0xffc04028);
        for (int k = 1; k < 3; ++k) rect(M_FILL, 201 + 236 * k / 3.f, 434, 2, 10, 102, 0xff101410);
    }
    if (m.blade) {
        rect(M_FILL, 36, 448, 154, 7, 100, 0x80101410);
        rect(M_FILL, 38, 449, 150 * clamp(m.stamina, 0, 100) / 100, 5, 101, m.stamina < 24 ? 0xffd88838 : 0xff88b0d8);
        rect(M_FILL, 319, 239, 2, 2, 100, 0xb0f0f0e0);
        if (g.lake == ice::MELEE && g.stageTime > 1 && g.stageTime < 16) {
            const uint32_t a = uint32_t(clamp(fminf(g.stageTime - 1, 16 - g.stageTime), 0, 1) * 230) << 24;
            text(320, 78, g.keys ? "Maus links: zuschlagen, halten für den Hieb von oben\nMaus rechts: Schild      R: Schildstoß" : "R: zuschlagen, halten für den Hieb von oben\nL: Schild      Steuerkreuz rechts: Schildstoß", a | 0xf0f0e0, .7f, true);
        }
    }
    const Soldier &king = g.foe[Game::KING];
    if (g.act == Game::ICE && g.lake == ice::DUEL && king.active) {
        text(320, 408, "König Morcant", 0xffd8dce8, .75f, true);
        rect(M_FILL, 200, 434, 240, 10, 100, 0x80101410);
        rect(M_FILL, 202, 436, 236 * clamp(king.health / 420, 0, 1), 6, 101, king.stun > 0 ? 0xffffd060 : 0xffb03028);
    }
    const Soldier &mabon = g.foe[Game::HIGH];
    if (g.act == Game::CITY && g.town == city::COURT && mabon.active) {
        text(320, 408, "Mabon", 0xffd8c0f0, .75f, true);
        rect(M_FILL, 200, 434, 240, 10, 100, 0x80101410);
        rect(M_FILL, 202, 436, 236 * clamp((mabon.health - 90) / 730, 0, 1), 6, 101, 0xff9048d0);
    }
    if (inDoom) drawBarsAndClock(g);
    if (inRing) ringBars(g);
    else if (inNeon) neonBars(g);
    const float since = g.prologue() ? g.stageTime : g.goalTime;
    if (*goal && since < 9) text(36, 34, goal, uint32_t(clamp(9 - since, 0, 1) * 255) << 24 | 0xf4e8b0);
    // Zielmarke am oberen Rand
    Vec to = g.target() - m.pos;
    float dist = sqrtf(to.x * to.x + to.y * to.y);
    if (dist > 6 && !m.gunner && !(inDoom && (g.fate == last::LOOSE || g.fate == last::LIFT)) && !(inField && g.field == war::HOLD) && !(onBeach && g.beach <= shore::BOAT) && !(g.act == Game::CITY && (g.town == city::FEAST || g.town == city::RAMPART || g.town == city::COURT || (g.town == city::MERLIN && !g.freed))) && !(g.act == Game::VALLEY && g.vale == valley::PRIEST) && !(g.act == Game::ICE && (g.lake == ice::LANDING || g.lake == ice::MELEE || g.lake == ice::BREAKING || g.lake == ice::DUEL))) {
        float a = wrap(m.yaw - atan2f(to.y, to.x)), x = 320 + clamp(a / .65f, -1, 1) * 190;
        text(x, 62, fabsf(a) > .65f ? a > 0 ? ">" : "<" : "v", 0xffffd060, .9f, true);
        snprintf(line, sizeof line, "%d m", int(dist));
        text(x, 82, line, 0xc0ffe8b0, .65f, true);
    }
    subtitle(g);
}

void cards(const Game &g) {
    uint32_t a = uint32_t(clamp(fminf(g.screenTime * 2, (4.2f - g.screenTime) * 2), 0, 1) * 255) << 24;
    const bool two = g.chapter == 2, three = g.chapter == 3, four = g.chapter == 4, five = g.chapter == 5, six = g.chapter == 6, seven = g.chapter == 7, eight = g.chapter == 8, nine = g.chapter == 9;
    bool final = g.screen == Game::OUTRO && g.card == int(nine ? sizeof ring::OUTRO / sizeof *ring::OUTRO : eight ? sizeof neon::OUTRO / sizeof *neon::OUTRO : seven ? sizeof last::OUTRO / sizeof *last::OUTRO : six ? sizeof shore::OUTRO / sizeof *shore::OUTRO : five ? sizeof war::OUTRO / sizeof *war::OUTRO : four ? sizeof city::OUTRO / sizeof *city::OUTRO : three ? sizeof ice::OUTRO / sizeof *ice::OUTRO : two ? sizeof valley::OUTRO / sizeof *valley::OUTRO : sizeof story::OUTRO / sizeof *story::OUTRO) - 1;
    if (final) a = 0xff000000;
    bool light = g.screen == Game::OUTRO;
    rect(M_FILL, 0, 0, 640, 480, 90, light ? 0xffe8f4f2 : 0xff060806);
    const char *s = (light ? nine ? ring::OUTRO : eight ? neon::OUTRO : seven ? last::OUTRO : six ? shore::OUTRO : five ? war::OUTRO : four ? city::OUTRO : three ? ice::OUTRO : two ? valley::OUTRO : story::OUTRO : nine ? ring::INTRO : eight ? neon::INTRO : seven ? last::INTRO : six ? shore::INTRO : five ? war::INTRO : four ? city::INTRO : three ? ice::INTRO : two ? valley::INTRO : night::INTRO)[g.card].text;
    char held[160];
    if (nine && *s == '@') { snprintf(held, sizeof held, text::tr(s) + 1, int(g.held) / 60, int(g.held) % 60); s = held; }
    if (nine && light) {                                // nach diesem Kapitel wird es nicht mehr hell
        rect(M_FILL, 0, 0, 640, 480, 91, 0xff000000);
        const bool over = g.card == 0;
        text(320, over ? 206 : 196, s, a | (over ? 0xc02818 : 0xb8b0a4), over ? 2.6f : 1.1f, true);
        return;
    }
    text(320, 196, s, a | (light ? 0x203438 : 0xe8e4c8), 1.1f, true);
}

// ---------------------------------------------------------------- Aufbau

void lookAt(const Game &g) {
    const Player &m = g.me;
    float yaw = m.yaw, pitch = m.pitch;
    view.o = g.eye();
    if (g.screen == Game::TITLE) {
        float a = g.time * .05f;
        view.o = {239 + 7 * sinf(a), 110, 0};
        view.o.z = world.height(view.o.x, view.o.y) + 2.6f;
        yaw = -1.57f - .16f * sinf(a);
        pitch = .10f;
    } else if (g.screen == Game::FALLEN) pitch += .4f;
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    view.f = {cy * cp, sy * cp, sp};
    view.r = {sy, -cy, 0};
    view.u = cross(view.r, view.f);
    if (g.screen == Game::FALLEN) { Vec r = view.r * .8f + view.u * .6f; view.u = view.u * .8f - view.r * .6f; view.r = r; }
    if (g.tilt != 0 && g.screen == Game::PLAY) { const float c = cosf(g.tilt), s = sinf(g.tilt); const Vec r = view.r * c + view.u * s; view.u = view.u * c - view.r * s; view.r = r; }
    view.focal = mix(400, 720, m.zoom * m.zoom);
    if (g.riding()) {                       // der Blick hängt am Hubschrauber
        const Heli &h = g.heli;
        view.f = g.forward();
        view.r = unit(cross(view.f, h.u));
        view.u = cross(view.r, view.f);
    }
    if (g.shake > 0 && !g.paused) {
        float k = g.shake * g.shake * .05f, t = g.time * 41;
        view.f = unit(view.f + view.r * (sinf(t) * k) + view.u * (sinf(t * 1.31f + 1) * k));
        view.r = unit(cross(view.f, view.u) + view.u * (g.riding() ? sinf(t * .77f) * k : 0));
        view.u = cross(view.r, view.f);
    }
    camera = view.o;
}

// Karte, Luft und Licht zum Spielstand
void setScene(const Game &g) {
    static const Air *was;
    static int hour = -1;
    inRing = ringed = g.act == Game::RING;
    inNeon = future = g.act == Game::NEON || inRing;
    inTown = g.act == Game::CITY || inNeon;
    inField = sabres = g.act == Game::WAR;
    onBeach = g.act == Game::DDAY;
    modern = onBeach || inDoom;
    submerged = onBeach && g.screen == Game::PLAY && g.eye().z < 0;
    bled = !onBeach || g.beach < shore::LANDING ? 0 : g.beach == shore::LANDING ? clamp((g.stageTime - .8f) * .35f, 0, 1) : 1;
    // In der Schlacht muss der Speicher für alle reichen, beim Hohepriester auch für Feuer, Blitze und Rauch
    spareRoom = g.act == Game::VALLEY && g.vale == valley::PRIEST ? 10000 : inDoom || g.act == Game::ICE || g.act == Game::VALLEY || inField || onBeach ? 7500 : inTown ? 5500 : 2500;
    atNight = g.act == Game::NIGHT || inTown;
    const bool moved = !setAgain;
    if (inRing) { if (hour != ringHour(g)) { hour = ringHour(g); setMood9(g); mooded9(); setAgain = true; } }
    else if (inNeon) { setMood(g); if (hour != neonHour(g)) { hour = neonHour(g); setAgain = true; } }
    else if (inTown && hour != int(g.dusk * 24)) { hour = int(g.dusk * 24); setAgain = true; }
    if (inField && hour != int(g.mist * 40)) { hour = int(g.mist * 40); setAgain = true; }
    const Air *now = inDoom ? within ? &INSIDE7 : &OUTSIDE7 : submerged ? &MURK : onBeach ? &OVERCAST : inField ? &LATE : inRing ? &RING_AIR : inNeon ? &NEON_AIR : inTown ? &DUSK : !atNight ? g.act == Game::ICE ? &WINTER : g.act == Game::VALLEY ? &LATE : &DAY : g.riding() ? &ALOFT : &DARK;
    if (inDoom && hour != hourOf()) { hour = hourOf(); setAgain = true; }
    if (was == now && !setAgain) return;
    const bool drifts = (was == now && moved) || strikeTime >= 0;    // nur eine Stufe weiter: das laufende Bild darf sie schon zeigen, Warten kostete bis zu 16 ms
    was = now;
    setAgain = false;
    air = *now;
    ambient = {.40f, .48f, .64f};
    if (inField) air = fieldAir(g.mist);
    if (inDoom) air = doomAir();
    if (inNeon) { air = inRing ? ringAir(g) : neonAir(g); for (int q = 0; q < 256; ++q) townGlowOf[q] = fminf(1.1f * powf(q / 255.f, .7f), 1); }
    else if (inTown) {
        const float k = g.dusk;
        air = {blend(SIEGE.horizon, DUSK.horizon, k), mix(SIEGE.fog, DUSK.fog, k), mix(SIEGE.far, DUSK.far, k), mix(SIEGE.key, DUSK.key, k), mix(SIEGE.sky, DUSK.sky, k)};
        ambient = mix(Vec{.34f, .40f, .54f}, Vec{.64f, .60f, .74f}, k);
        for (int q = 0; q < 256; ++q) townGlowOf[q] = fminf(1.15f * powf(q / 255.f, mix(.48f, .64f, k)), 1);     // im Sturm tragen die Fackeln weiter
    }
    const Prepared &p = prepared[g.act];
    tiles = p.tiles; smallFrom = p.smallFrom; farColor = p.farColor; shaded = p.shaded;
    if (!drifts) pvr_wait_render_done();
    pvr_fog_table_color(1, ((air.horizon >> 16) & 255) / 255.f, ((air.horizon >> 8) & 255) / 255.f, (air.horizon & 255) / 255.f);
    pvr_fog_table_linear(air.fog, air.far);
}

struct Seen { short i, j; float d; };
Seen seen[576];
}  // namespace

bool visible(Vec c, float r) {
    Vec p = c - view.o;
    float d = dot(p, view.f);
    if (d < -r || d > 620 + r) return false;
    float x = fabsf(dot(p, view.r)), y = fabsf(dot(p, view.u)), kx = 320 / view.focal, ky = 240 / view.focal;
    return x < d * kx + r * 1.35f && y < d * ky + r * 1.3f;
}

bool inFront(Vec c, float r) { return dot(c - view.o, view.f) - r > NEAR; }


bool hidden(Vec c, float r, float height) {
    return coveredBox(c - Vec{r, r, 0}, c + Vec{r, r, height}) && ++stats.hidden;
}

void strip(Mat m, const Corner *c, int n) {
    Point p[18];
    if (n > 18) return;
    for (int i = 0; i < n; ++i) p[i] = place(c[i]);
    emit(m, p, n);
}

float lightAt(Vec p) {
    if (within) return .97f;
    if (atNight) return inTown ? 1 : .9f;
    if (world.mound && p.z > world.land(p.x, p.y) + .8f && world.onMound(p.x, p.y)) return 1;
    float dark = 0;
    for (int k = 0; k < 4; ++k) dark += shadeAt(p.x + (k & 1 ? .5f : -.5f), p.y + (k & 2 ? .5f : -.5f));
    int i = int(clamp(p.x / world.cell + .5f, 0, world.n)), j = int(clamp(p.y / world.cell + .5f, 0, world.n));
    float open = ((world.ground[j * (world.n + 1) + i].top >> 8) & 255) * (1 / 255.f);
    return clamp(.42f + .62f * open, 0, 1) * (1 - .09f * dark);
}

void drawCast(int slot) {
    const Kept &q = kept[slot];
    const float x0 = q.x0 + castFoot.x, y0 = q.y0 + castFoot.y, x1 = q.x1 + castFoot.x, y1 = q.y1 + castFoot.y, kx = 1 / (x1 - x0), ky = 1 / (y1 - y0);
    Mat m = Mat(M_CAST + slot);
    header[m] = castHeader[q.half][q.buffer][slot];
    // im Schatten der Bäume wirft niemand mehr einen eigenen
    float fade = clamp((38 - flat(castFoot, view.o)) * .15f, 0, 1) * clamp(lightAt(castFoot) * 1.9f - .85f, .25f, 1);
    uint32_t c = uint32_t(150 * fade) << 24 | 0x040a14;
    if (world.onMound(castFoot.x, castFoot.y) && castFoot.z > world.land(castFoot.x, castFoot.y) + .3f) {        // auf Absatz oder Treppe: eine Ebene
        const Mound &w = *world.mound;
        const bool steps = fabsf(castFoot.x - w.x) < w.stair && castFoot.y < w.y - w.top;
        Point p[4];
        for (int k = 0; k < 4; ++k) {
            const Vec v{k & 1 ? x1 : x0, k & 2 ? y1 : y0};
            p[k] = {project({v.x, v.y, castFoot.z + (steps ? (v.y - castFoot.y) * w.slope() + .22f : .03f)}), float(k & 1), float(k >> 1), c};
            p[k].s.x *= .996f; p[k].s.y *= .996f; p[k].s.d *= .996f;
        }
        emit(m, p, 4);
        return;
    }
    if ((world.lid.at && ice::slabAt(castFoot) >= 0) || (world.deckCount && castFoot.z > world.land(castFoot.x, castFoot.y) + .3f)) {       // auf der Scholle: der Boden darunter liegt tiefer
        Point p[4];
        for (int k = 0; k < 4; ++k) {
            p[k] = {project({k & 1 ? x1 : x0, k & 2 ? y1 : y0, castFoot.z + .02f}), float(k & 1), float(k >> 1), c};
            p[k].s.x *= .997f; p[k].s.y *= .997f; p[k].s.d *= .997f;
        }
        emit(m, p, 4);
        return;
    }
    float cell = world.cell;
    int ci = int(clamp(x0 / cell, 0, world.n - 1)), ce = int(clamp(x1 / cell, 0, world.n - 1)) + 1, cj = int(clamp(y0 / cell, 0, world.n - 1)), cf = int(clamp(y1 / cell, 0, world.n - 1)) + 1;
    for (int j = cj; j < cf; ++j) for (int from = ci; from < ce; from += 8) {
        Point p[18];
        int n = 0;
        for (int i = from; i <= ce && i <= from + 8; ++i) for (int k = 1; k >= 0; --k) {
            Vec v{i * cell, (j + k) * cell, world.vertex(i, j + k)};
            Point &o = p[n++];
            o = {project(v), (v.x - x0) * kx, (v.y - y0) * ky, c};
            o.s.x *= .997f; o.s.y *= .997f; o.s.d *= .997f;       // knapp vor dem Boden, gleiche Bildstelle
        }
        emit(m, p, n);
    }
}

int castBegin(const void *who, Vec foot, bool still) {
    float d = flat(foot, view.o);
    if (d > 38 || view.o.z > foot.z + 9) return 0;       // aus der Luft sieht man sie nicht
    int slot = -1;
    for (int k = 0; k < CASTS; ++k) if (kept[k].who == who) slot = k;
    bool fresh = slot < 0;
    if (fresh) {
        for (int k = 0; k < CASTS; ++k) if (frameCount - kept[k].seen > 3 && (slot < 0 || kept[k].seen < kept[slot].seen)) slot = k;
        if (slot < 0) return 0;
    }
    Kept &q = kept[slot];
    fresh |= frameCount - q.seen > 3;
    q.who = who;
    q.seen = frameCount;
    castFoot = foot;
    // Der Umriss wird nur jedes zweite Bild neu gerechnet, in der Ferne jedes
    // vierte. Dazwischen wandert er mit der Figur.
    // Der Schatten eines Toten bleibt, wie er ist.
    if (!fresh && ((still && q.still) || (frameCount + slot) % (d > 14 ? 4 : 2))) { drawCast(slot); return 2; }
    q.still = still;
    castSlot = slot;
    limbCount = 0;
    return 1;
}

void cast(Vec a, float ra, Vec b, float rb) {
    if (limbCount >= LIMBS) return;
    float ka = fmaxf(a.z - castFoot.z, 0) / SUN.z, kb = fmaxf(b.z - castFoot.z, 0) / SUN.z;
    limbs[limbCount++] = {a.x - SUN.x * ka, a.y - SUN.y * ka, b.x - SUN.x * kb, b.y - SUN.y * kb, ra, rb};
}

void castEnd() {
    if (!limbCount) return;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int k = 0; k < limbCount; ++k) {
        const Limb &l = limbs[k];
        x0 = fminf(x0, fminf(l.ax - l.ra, l.bx - l.rb)); x1 = fmaxf(x1, fmaxf(l.ax + l.ra, l.bx + l.rb));
        y0 = fminf(y0, fminf(l.ay - l.ra, l.by - l.rb)); y1 = fmaxf(y1, fmaxf(l.ay + l.ra, l.by + l.rb));
    }
    // Kleine Figuren kommen mit 32 x 32 aus, die Filterung macht den Rand weich
    const int size = x1 - x0 + y1 - y0 > 11 && flat(castFoot, view.o) < 20 ? SIZE : SIZE / 2;
    // zwei leere Texel als Rand, dort endet der Schatten
    float padX = (x1 - x0) * (2.5f / (size - 5)), padY = (y1 - y0) * (2.5f / (size - 5));
    x0 -= padX; x1 += padX; y0 -= padY; y1 += padY;
    float kx = size / (x1 - x0), ky = size / (y1 - y0), px = 1 / kx, py = 1 / ky, soft = 1.1f * fmaxf(px, py), is = 15 / (2 * soft);
    alignas(32) static uint16_t image[SIZE * SIZE];
    const int bytes = size * size * 2;
    memset(image, 0, bytes);
    for (int k = 0; k < limbCount; ++k) {
        const Limb &l = limbs[k];
        float big = fmaxf(l.ra, l.rb), r = big + soft, dx = l.bx - l.ax, dy = l.by - l.ay, len2 = dx * dx + dy * dy, q = 1 / (len2 + 1e-6f);
        if (big < px * .6f && len2 < px * px * 2) continue;       // Krallen und Zähne: kleiner als ein Texel
        int i0 = int(clamp((fminf(l.ax, l.bx) - r - x0) * kx, 1, size - 2)), i1 = int(clamp((fmaxf(l.ax, l.bx) + r - x0) * kx, 1, size - 2));
        int j0 = int(clamp((fminf(l.ay, l.by) - r - y0) * ky, 1, size - 2)), j1 = int(clamp((fmaxf(l.ay, l.by) + r - y0) * ky, 1, size - 2));
        for (int j = j0; j <= j1; ++j) {
            float wy = y0 + (j + .5f) * py - l.ay;
            for (int i = i0; i <= i1; ++i) {
                uint16_t &o = image[j * size + i];
                if (o == 0xf000) continue;
                float wx = x0 + (i + .5f) * px - l.ax, t = clamp((wx * dx + wy * dy) * q, 0, 1);
                float ex = wx - dx * t, ey = wy - dy * t, in = l.ra + (l.rb - l.ra) * t + soft, e2 = ex * ex + ey * ey;
                if (e2 >= in * in) continue;
                uint32_t a = uint32_t(fminf((in - sqrtf(e2)) * is, 15));
                if (a << 12 > o) o = a << 12;
            }
        }
    }
    Kept &out = kept[castSlot];
    out.buffer = (out.buffer + 1) % 3;
    out.half = size != SIZE;
    out.x0 = x0 - castFoot.x; out.y0 = y0 - castFoot.y; out.x1 = x1 - castFoot.x; out.y1 = y1 - castFoot.y;
    pvr_txr_load(image, castTexture[out.buffer][castSlot], bytes);
    drawCast(castSlot);
}

void prop(Prop p, Vec at, Vec f, Vec u, float light) {
    if (inNeon) hueAt(at);
    Vec l = unit(cross(u, f));
    loadMatrix(view, f, l, cross(f, l), at);
    drawMesh(props[p], uint32_t(256 * clamp(light, 0, 1)), 9, atNight ? glowAt(at.x, at.y) : 0);
    loadMatrix(view);
}

void piece(Prop p, Vec at, Vec x, Vec y, Vec z, float light) {
    if (inNeon) hueAt(at);
    loadMatrix(view, x, y, z, at);
    drawMesh(props[p], uint32_t(256 * clamp(light, 0, 1)), 9, !atNight ? 0 : heldGlow >= 0 ? heldGlow : glowAt(at.x, at.y) * .95f + .03f);
    loadMatrix(view);
}

void glow(Vec at, float size, uint32_t color) { billboard(M_GLOW, at, size, color); }

void line(Vec a, Vec b, float width, uint32_t color) { segment(M_PLAIN, a, b, width, color, color); }

void muzzle(Vec at, float size) {
    billboard(M_GLOW, at, size, 0xffffb060);
    billboard(M_GLOW, at, size * .45f, 0xfffff4d0);
}

// ------------------------------------------------------- Netze mit Skelett

const Bind *skeleton(Model m, int &bones) { bones = rig[m].bones; return rig[m].bind; }

// Innerste Schleife der Figuren: `set` Einflüsse schreiben ihren Punkt, `add`
// weitere kommen dazu. Matrix geladen, lx..lz ist das Licht im Raum des Knochens.
void gather(const Pull *&pull, int set, int add, float lx, float ly, float lz) {
    checkAlign("gather", pull, 4);           // vor den festen Registern, ein Aufruf überschriebe sie
    register float a asm("fr8") = lx, b asm("fr9") = ly, c asm("fr10") = lz, z asm("fr11") = 0;
#define PULL "1: fmov.s @%[i]+, fr0\n fmov.s @%[i]+, fr1\n fmov.s @%[i]+, fr2\n fmov.s @%[i]+, fr3\n" \
             "   fmov.s @%[i]+, fr4\n ftrv xmtrx, fv0\n fmov.s @%[i]+, fr5\n fmov.s @%[i]+, fr6\n fldi0 fr7\n" \
             "   mov.l @%[i]+, r0\n fipr fv8, fv4\n pref @%[i]\n"
    if (set) asm volatile(PULL
        "   add %[v], r0\n"
        "   add #16, r0\n"
        "   fmov.s fr2, @-r0\n"
        "   fmov.s fr1, @-r0\n"
        "   dt %[n]\n"
        "   fmov.s fr0, @-r0\n"
        "   bf.s 1b\n"
        "   fmov.s fr7, @-r0\n"
        : [i] "+r"(pull), [n] "+r"(set) : [v] "r"(ready), "f"(a), "f"(b), "f"(c), "f"(z)
        : "r0", "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory");
    if (add) asm volatile(PULL
        "   add %[v], r0\n"
        "   fmov.s @r0+, fr3\n"
        "   fadd fr3, fr7\n"
        "   fmov.s @r0+, fr3\n"
        "   fadd fr3, fr0\n"
        "   fmov.s @r0+, fr3\n"
        "   fadd fr3, fr1\n"
        "   fmov.s @r0+, fr3\n"
        "   fadd fr3, fr2\n"
        "   fmov.s fr2, @-r0\n"
        "   fmov.s fr1, @-r0\n"
        "   dt %[n]\n"
        "   fmov.s fr0, @-r0\n"
        "   bf.s 1b\n"
        "   fmov.s fr7, @-r0\n"
        : [i] "+r"(pull), [n] "+r"(add) : [v] "r"(ready), "f"(a), "f"(b), "f"(c), "f"(z)
        : "r0", "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory");
#undef PULL
}

// Jeder Einfluss ist ein Punkt im Raum seines Knochens, schon mal Gewicht
// genommen. Alle Einflüsse eines Knochens laufen durch eine Matrix, die Teile
// addieren sich im Bildraum. Das spart die Mischung von Matrizen je Punkt.
void skin(Mat mat, Model m, int level, const Pose *pose, float light, bool ahead) {
    const Rig &r = rig[m];
    if (level >= r.levels) level = r.levels - 1;
    // Wird der Eckpunktspeicher knapp, lieber gröber als gar nicht
    const int left = budget - lists[0].used - lists[1].used - lists[2].used;
    if (culling) while (level < r.levels - 1 && r.level[level].words > left - spareRoom) ++level;
    const Level &l = r.level[level];
    const Pull *i = l.pull;
    for (int b = 0; b < r.bones; ++b) {
        const int n = l.count[b];
        if (!n) continue;
        const Pose &p = pose[b];
        loadMatrix(view, p.x, p.y, p.z, p.o);
        gather(i, l.first[b], n - l.first[b], dot(unit(p.x), SUN), dot(unit(p.y), SUN), dot(unit(p.z), SUN));
    }
    // Die Farbtafel hängt nur von Feuerschein und Licht ab: In 64 Stufen gerundet, brauchen
    // Kopf, Rumpf und Nachbarn meist dieselbe. Jede neue kostet so viel wie 300 Eckpunkte.
    struct Tones { uint32_t key = ~0u, used = 0, tone[64]; };
    static Tones table[8];
    static uint32_t airs;
    const uint32_t sky = air.horizon ^ uint32_t(air.key.x * 4096) << 8 ^ uint32_t(air.sky.z * 4096);
    if (airs != sky) { airs = sky; for (Tones &t : table) t.key = ~0u; }
    const uint32_t wq = atNight ? uint32_t(clamp(glowAt(pose->o.x, pose->o.y) * (inTown ? 1.15f : .95f) + .03f, 0, 1.98f) * 32 + .5f) : 0, lq = uint32_t(clamp(light, 0, 3.9f) * 64 + .5f);
    if (inNeon && colossal <= 0) hueAt(pose->o);
    const uint32_t key = wq | lq << 8 | (inNeon ? hueKey << 16 : 0) | uint32_t(inTown) << 30 | uint32_t(pale) << 31;
    Tones *use = table;
    for (Tones &t : table) { if (t.key == key) { use = &t; break; } if (t.used < use->used) use = &t; }
    uint32_t *const tone = use->tone;
    use->used = frameCount;
    if (use->key != key) {
        use->key = key;
        const float warm = wq * (1 / 32.f), light = lq * (1 / 64.f);
        for (int k = 0; k < 64; ++k) {                  // Sonne warm, Schatten kühl
            float n = (k - 31.5f) / 31.5f, sun = fmaxf(n * .80f + .12f, 0), sky = .46f + .10f * n;
            // In Camelot löst das Feuer das Himmelslicht ab, statt dazuzukommen: helle Gewänder überstrahlen sonst
            const float cool = inTown ? 1 - .6f * clamp(warm, 0, 1) : 1, near = inTown ? warm * (.66f + .22f * n) : warm;
            auto c = [&](float a, float b, float f) { return uint32_t(clamp(((sun * a + sky * b) * cool + near * f) * light, 0, 1) * 255); };
            const Vec h = inNeon ? hue8 : Vec{1, 1, 1};
            tone[k] = 0xff000000 | c(air.key.x * h.x, air.sky.x * h.x, 1) << 16 | c(air.key.y * h.y, air.sky.y * h.y, .58f) << 8 | c(air.key.z * h.z, air.sky.z * h.z, .24f);
            if (pale) tone[k] = 0xff000000 | (tone[k] >> 16 & 255) * 150 >> 8 << 16 | ((tone[k] >> 8 & 255) * 220 & 0xff00) | (tone[k] & 255) * 235 >> 8;
        }
    }
    loadMatrix(view);
    bool whole = true;
    const float *uv = l.uv;
    for (pvr_vertex_t *q = ready, *end = q + l.points; q < end; ++q, uv += 2) {
        float n;                                        // gather() legt die Helligkeit im ersten Feld ab
        memcpy(&n, &q->flags, 4);
        int k = int(n * 31.5f + 32);
        finish(*q, q->x, q->y, q->z, uv[0], uv[1], tone[k < 0 ? 0 : k > 63 ? 63 : k], whole);
    }
    drawStrips(mat, l.strips, whole || ahead);
}

static uint64_t submit() {
    // Fester Takt von 30 Bildern: die Zeit steckt in den Figuren, und ein
    // gleichmäßiges Bild wirkt ruhiger als ein Wechsel zwischen 30 und 60.
    static int shown;
    while (pvr_get_vbl_count() - shown < 2) vid_waitvbl();
    pvr_wait_ready();
    const int at = pvr_get_vbl_count();
    stats.beat = at - shown;
    shown = at;
    const uint64_t ready = timer_us_gettime64();
    pvr_scene_begin();
    static const pvr_list_t kind[3] = {PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY};
    stats.vertices = 0;
    for (int k = 0; k < 3; ++k) {
        if (!lists[k].used) continue;
        pvr_list_begin(kind[k]);
        pvr_prim(lists[k].data, lists[k].used * 32);
        pvr_list_finish();
        stats.vertices += lists[k].used;
        stats.list[k] = lists[k].used;
    }
    pvr_scene_finish();
    return ready;
}

void frame(const Game &g) {
    uint64_t begin = timer_us_gettime64(), lap = begin;
    int sum = 0;
    auto mark = [&](Part p) {
        const uint64_t t = timer_us_gettime64();
        const int now = lists[0].used + lists[1].used + lists[2].used;
        stats.part[p] = unsigned(t - lap); lap = t;
        stats.points[p] = now - sum; sum = now;
    };
    stats.dropped = stats.hidden = 0;
    const bool bare = g.act == Game::DDAY && g.screen == Game::PLAY && g.beach == shore::LANDING && g.stageTime < shore::SURFACE;
    budget = VERTEX_BUFFER / 32 - 64 - (bare ? 0 : HUD_SHARE);          // bei der Landung gibt es keine Anzeige
    for (List &l : lists) { l.used = 0; l.mat = -1; }
    ++frameCount;
    inDoom = g.act == Game::DOOMSDAY;
    strikeTime = inDoom && g.screen == Game::PLAY && g.fate == last::IMPACT ? g.stageTime : -1;
    shot = strikeTime >= 0 ? shotAt(strikeTime) : 0;
    within = inDoom && g.aboard && !shot;
    quakeH = 0;
    gustY = 1e9f;
    if (inDoom) heat = heatOf(g);
    vista = within && (strikeTime >= 0 || (g.screen == Game::PLAY && g.me.pos.y > 172 && sinf(g.me.yaw) > -.4f));
    if (vista || strikeTime >= 0) {
        flight = last::flightAt(fmaxf(strikeTime, 0));
        hull7 = axesOf(flight);
        if (strikeTime > last::QUAKE && strikeTime < last::QUAKE + 6) { quakeY = last::quakeAt(strikeTime); quakeH = 6.5f; }
        if (strikeTime > last::WALL_AT - 3) gustY = last::wallAt(strikeTime);
    }
    setScene(g);
    lookAt(g);
    const View inside = view;
    if (shot) lookShot();
    else if (vista) lookOutside();
    if (atNight) {
        flicker = .86f + .09f * sinf(g.time * 11) + .05f * sinf(g.time * 23.7f);
        flash = g.flare * .55f;
        if (inTown) for (int k = 0; k < 128; ++k) groundTint[k] = tintOf(1, clamp(townGlowOf[k * 2] * flicker + flash, 0, 1));
        spreadGlow(g);
    }

    mark(PREPARE);
    bool scene = g.screen != Game::INTRO && g.screen != Game::OUTRO;
    if (scene) {
        const int N = inDoom && !overLand() ? 0 : world.chunks;
        const float s = world.cell * World::CHUNK;
        cramped = onBeach && g.beach <= shore::LANDING && flat(g.me.pos, g.boat[0].pos) < 9;
        int count = 0;
        for (int j = 0; j < N; ++j) for (int i = 0; i < N; ++i) {
            Tile &t = tiles[j * N + i];
            Vec c{(i + .5f) * s, (j + .5f) * s, (t.lo + t.hi) * .5f};
            float d = flat(c, view.o);
            t.step = d < (inTown ? 35 : 42) ? 1 : d < 96 ? 2 : 4;
            if (cramped) t.step = t.hi < -.4f || d >= 96 ? 4 : 2;           // Meeresgrund, und davor steht die Bordwand
            if (strikeTime >= 0) { t.step = d < 100 ? 2 : 4; if (j * s > gustY + 30) continue; }
            if (d > air.far + s || !visible(c, s * .72f + (t.hi - t.lo) * .5f)) continue;
            seen[count++] = {short(i), short(j), d};
        }
        loadMatrix(view);
        coverBegin();
        candidateCount = nearbyCount = 0;
        for (int k = 0; k < count; ++k) {
            if (hiding && seen[k].d < STEP * STEPS + s) coverTile(seen[k].i, seen[k].j, tiles[seen[k].j * N + seen[k].i].lo);
            uint32_t c = seen[k].j * N + seen[k].i;
            collectPlants(world.first[c], smallFrom[c], false);
        }
        coverMound();
        if (inTown) collectTown();
        coverEnd();
        for (int k = 0; k < candidateCount; ++k) drawPlant(candidates[k]);

        mark(PLANTS);
        for (int k = 0; k < count; ++k) {
            const Tile &t = tiles[seen[k].j * N + seen[k].i];
            Vec lo{seen[k].i * s, seen[k].j * s, fmaxf(t.lo, -1)};
            Vec hi{lo.x + s, lo.y + s, fmaxf(t.hi, .2f)};
            bool ground = coveredBox(lo, hi);
            if (const Mound *m = world.mound) ground |= lo.x > m->x - m->base + 3 && hi.x < m->x + m->base - 3 && lo.y > m->y - m->base + 3 && hi.y < m->y + m->base - 3;
            if (!ground) drawTile(seen[k].i, seen[k].j);
            if (seen[k].d < 60 + s * .72f && !(ground && coveredBox(lo - Vec{2, 2, 0}, hi + Vec{2, 2, 4}))) {
                uint32_t c = seen[k].j * N + seen[k].i;
                collectPlants(smallFrom[c], world.first[c + 1], true);
            }
            if (ground) { ++stats.hidden; seen[k].d = -1; }
        }
        for (int k = 0; k < count; ++k) if (seen[k].d >= 0 && g.act != Game::ICE && (!inTown || inRing) && tiles[seen[k].j * N + seen[k].i].lo < .1f) drawWater(seen[k].i, seen[k].j, g.time);

        mark(TERRAIN);
        drawNearby(g.time);
        if (inTown) { loadMatrix(view); if (inNeon) drawLots8(g); else drawLots(g); }
        mark(MODELS);

        if (!inDoom) drawSky(g.time);
        else if (!within || vista) { drawDoomSky(g); drawLastDay(g); }
        if (within) { view = inside; camera = view.o; quakeH = 0; drawAboard(g); }
        if (inRing) drawRingSky(g);
        else if (inNeon) drawNeonSky(g);
        else if (inTown) drawTownSky(g);
        using namespace story;
        if (inRing) drawRing(g);
        else if (inNeon) drawNeon(g);
        else if (inTown) drawTown(g);
        else if (atNight) { drawHomes(); drawTraps(g); }
        else if (g.act == Game::BAY || onBeach) drawSea(g.time);
        if (g.act == Game::NIGHT || g.stage == night::FALL) drawHeli(g);
        const bool vale = g.act == Game::VALLEY, cold = g.act == Game::ICE, bay = !g.prologue() && !vale && !cold && !inTown && !inField && !onBeach && !inDoom;
        if (vale) drawValley(g);
        if (cold) drawIce(g);
        if (inField) drawSites(g);
        if (onBeach) drawBeach(g);
        Vec w{WRECK.x, WRECK.y, world.height(WRECK.x, WRECK.y) - .12f};
        if (bay && visible(w, 14) && flat(w, view.o) < 150) place(wreck, w, WRECK_YAW, 1, 256);
        if (bay && g.goal <= GET_RIFLE && flat(RIFLE, view.o) < 60) {
            float z = world.height(RIFLE.x, RIFLE.y);
            loadMatrix(view, {.8f, .6f, 0}, {0, 0, 1}, {.6f, -.8f, 0}, {RIFLE.x, RIFLE.y, z + .05f});
            drawMesh(props[P_RIFLE], 256);
            loadMatrix(view);
            billboard(M_GLOW, {RIFLE.x, RIFLE.y, z + .2f}, .5f + .1f * sinf(g.time * 4), 0x60ffe0a0);
        }
        loadMatrix(view);

        mark(SKY);
        if ((cold || inTown) && g.me.blade && g.screen == Game::PLAY) drawBlade(g);        // zuerst: die eigene Hand darf nie fehlen
        if (inField && g.me.musket && g.screen == Game::PLAY) drawMusket(g);
        if (onBeach && g.screen == Game::PLAY) { if (g.me.gunner) drawGun(g); else drawArm(g); }
        if ((inNeon || (inDoom && strikeTime < 0)) && g.screen == Game::PLAY) drawArm(g);
        for (const Soldier &m : g.squad) if (!shot && m.active && (m.ride || flat(m.pos, view.o) < air.far)) drawSoldier(m, g.time, g.heli);
        float least = 1e9f;
        closest = nullptr;
        for (const Soldier &m : g.foe) if (m.active && flat(m.pos, view.o) < least) { least = flat(m.pos, view.o); closest = &m; }
        // Im Nahkampf stehen viele dicht am Spieler: nur die drei vordersten im Bild zeigen alle Feinheiten
        float third[3] = {1e9f, 1e9f, 1e9f};
        auto rank = [&](Vec p) {
            float d = flat(p, view.o);
            if (dot(p - view.o, view.f) > 0) for (float &t : third) if (d < t) { const float o = t; t = d; d = o; }
        };
        if (inField) { pickClose(g, int(STANDINS * clamp(ease * 1.25f, 0, 1))); for (int k = 0; k < stood; ++k) rank(g.extra[close5[k].k].pos); }
        if (onBeach) { pickNear(g, int(STANDINS * clamp(ease * 1.25f, 0, 1))); for (int k = 0; k < stood; ++k) rank(g.extra[close5[k].k].pos); }
        if (inNeon) { (inRing ? pick9 : pickFolk)(g, int(STANDINS * clamp(ease * 1.25f, inRing ? .75f : 0, 1))); for (int k = 0; k < stood; ++k) rank(g.extra[close5[k].k].pos); }
        if (cold || inTown || inField || onBeach) for (const Soldier &m : g.foe) if (m.active) rank(m.pos);
        if (cold) for (const Rider &r : g.rider) if (r.active) rank(r.pos);
        fine = third[2];
        shadowReach = inTown ? 5 + 20 * ease : inField || onBeach ? 6 + 26 * ease : inDoom ? 8 + 26 * ease : 40;
        // Im Geschützbunker verdecken die Wände fast alle: Kopf und beide Seiten müssen dahinter liegen
        const bool boxed = onBeach && fabsf(view.o.x - shore::GUN_AT.x) < 9 && fabsf(view.o.y - 319) < 8;
        auto walled = [&](Vec p) {
            const float d = flat(p, view.o);
            if (d < 2.5f) return false;
            const Vec side = Vec{view.o.y - p.y, p.x - view.o.x, 0} * (.8f / d);
            for (int n = -1; n < 2; ++n) for (float z = .4f; z < 2; z += 1.3f) {
                const Vec to = p + side * float(n) + Vec{0, 0, z} - view.o;
                const float l = length(to);
                if (world.trace(view.o, to * (1 / l), l) > l - .3f) return false;
            }
            return true;
        };
        static bool behind[Game::FOES];                     // reihum vier je Bild, die Strahlen kosten sonst 8 ms
        static bool was = false;
        if (boxed) for (int k = 0; k < Game::FOES; ++k) if (const Soldier &m = g.foe[k]; !was || (k + frameCount) % 5 == 0) behind[k] = m.active && walled(m.pos);
        was = boxed;
        if (atNight || vale || cold || inField || onBeach) for (const Soldier &m : g.foe) if (m.active && flat(m.pos, view.o) < air.far && !(inRing ? false : inNeon ? distant8(m) : inTown && distant(m)) && !(boxed && (visible(m.pos + Vec{0, 0, 1}, 1.6f) ? behind[&m - g.foe] : true))) drawSoldier(m, g.time, g.heli);

        if (inDoom && !shot) drawSwarm(g);
        if (inDoom && !shot) for (int k = 0; k < last::IMPS; ++k) {
            const last::Imp &q = g.imp[k];
            if (!q.active || (within ? fabsf(q.pos.y - view.o.y) > 48 || q.pos.z < 20 : flat(q.pos, view.o) > fminf(air.far, 150))) continue;
            drawImp(q, g.time, k == last::CHIEF && q.big ? 1.18f : 1);
        }
        if (inDoom && !shot) for (const Dino &d : g.dino) if (d.active && (within ? d.pos.z > 20 && view.o.y < 98 : flat(d.pos, view.o) < fminf(air.far, FAR))) drawDino(d, g.time);
        for (const Dino &d : g.dino) if ((bay || vale) && d.active && flat(d.pos, view.o) < FAR) drawDino(d, g.time);
        if (cold) drawHosts(g);
        if (inField) { drawStandins(g); drawRanks(g); }
        if (onBeach) { drawNearMen(g); drawTorn(g); drawMasses(g); }
        if (inRing) { draw9(g); drawCrowd9(g); }
        else if (inNeon) { drawFolk(g); drawCrowd8(g); }
        else if (inTown) { loadMatrix(view); drawLegion(g); }
        mark(FIGURES);
        for (const Puff &p : g.puff) if (p.age < p.life) {
            float k = p.age / p.life;
            if (submerged) {                                // im Wasser zieht Blut in weichen Schwaden
                for (int n = 0; n < 3; ++n) billboard(M_SMOKE, p.pos + Vec{.3f * sinf(n * 2.1f + p.pos.x * 9), .1f * n, .22f * cosf(n * 2.1f + p.pos.y * 7)} * (p.size * (.5f + k)), p.size * (.7f + 1.4f * k + .2f * n), uint32_t((1 - k) * clamp(k * 5, 0, 1) * 92) << 24 | (p.color & 0xffffff), n * 2.f + p.pos.x * 5 + k);
                continue;
            }
            billboard(M_SMOKE, p.pos, p.size * (.4f + 1.5f * k), uint32_t((1 - k) * clamp(k * 6, 0, 1) * 215) << 24 | (inRing ? warmed(mooded(p.color | 0xff000000), glowAt(p.pos.x, p.pos.y) * .4f) & 0xffffff : atNight ? warmed(tinted(p.color, {120, 130, 150}), glowAt(p.pos.x, p.pos.y) * .4f) & 0xffffff : p.color & 0xffffff), p.pos.x * 3 + k);
        }
        if (inRing) { drawSigns8(g); drawWarfare(g); drawPlasma(g); drawRingAir(g); drawTear(g, 1.1f); }
        else if (inNeon) { drawSigns8(g); drawWarfare(g); drawNeonAir(g); drawTear(g, .085f); }
        else if (inTown) { drawTorches(g); drawWarfare(g); drawShafts(g); drawWinter(g); drawTownAir(g); }
        else if (atNight) { drawWarfare(g); drawTear(g); }
        else if (vale) { drawWarfare(g); drawShafts(g); drawRift(g); }
        else if (inField) { drawWarfare(g); drawSmoke(g); drawRift(g); }
        else if (onBeach) { drawGore(g); drawWarfare(g); if (!submerged) drawFountains(g); drawTear(g, .07f); }
        else if (inDoom) { if (!shot) { loadMatrix(view); if (strikeTime < 0) drawWarfare(g); drawPlasma(g); } }
        else if (bay) drawRift(g);
        else if (cold) { drawWarfare(g); drawWinter(g); }

        if (g.screen == Game::PLAY) {
            if (g.stage == night::FLY || g.stage == night::HIT) { if (atNight && !inTown) drawGun(g); }
            else if (g.stage != night::FALL) { if (g.me.blade || inField || onBeach || inDoom || inNeon) {} else if (g.me.bow) drawBow(g); else drawRifle(g); }
            if (!bare) budget += HUD_SHARE;
            hud(g);
        }
        if (g.screen == Game::TITLE && g.panel) panel(g);
        else if (g.screen == Game::TITLE) {
            text(320, 84, "SPALTZEIT", 0xfffff0c8, 2.6f, true);
            text(320, 156, "Vietnam, 1968", 0xffffffff, .9f, true);
            const int top = g.resumable() ? Game::CONTINUE : Game::CHAPTER;
            float y = 308 - (Game::CHAPTER - top) * 29;
            for (int row = top; row <= Game::CONTROLS; ++row, y += 29) {
                const bool on = row == g.row;
                char line[80];
                const char *s = CHAPTERS[row == Game::CONTINUE ? g.saved.chapter : g.pick];
                if (row == Game::CONTINUE) { snprintf(line, sizeof line, "%s – %s", text::tr("Weiterspielen"), text::tr(s)); s = line; }
                if (row == Game::LANGUAGE) s = "Sprache: Deutsch";
                if (row == Game::CONTROLS) s = "Steuerung";
                option(y, s, on, .85f, row == Game::LANGUAGE || (row == Game::CHAPTER && g.pick > 1), row == Game::LANGUAGE || (row == Game::CHAPTER && g.pick < Game::CHAPTERS), g.time);
            }
            if (sinf(g.time * 3) > -.4f) text(320, 401, g.keys ? "ENTER drücken" : "START drücken", 0xffffe8a0, .8f, true);
            text(320, 443, "A Dreamcast game by Pascal Papara", 0xe0ffffff, .62f, true);
            if (g.notice == Game::NO_CARD) text(320, 426, "Keine Memory Card: Der Spielstand wird nicht gesichert", 0xb0ffffff, .55f, true);
        }
        if (g.screen == Game::FALLEN) {
            rect(M_FILL, 0, 0, 640, 480, 90, uint32_t(clamp(g.screenTime * .5f, 0, .75f) * 255) << 24 | 0x200404);
            text(320, 200, "Du bist gefallen", 0xffe8c0a0, 1.5f, true);
            if (g.screenTime > 1.5f) text(320, 262, g.keys ? "ENTER: noch einmal versuchen" : "START: noch einmal versuchen", 0xffffffff, .9f, true);
        }
        if (g.paused && g.panel) panel(g);
        else if (g.paused) {
            rect(M_FILL, 0, 0, 640, 480, 97, 0x90000000);
            text(320, 146, "Pause", 0xffffe8b0, 1.6f, true);
            option(216, "Weiter", g.choice == Game::RESUME, .95f);
            option(248, "Steuerung", g.choice == Game::SETUP, .95f);
            option(280, "Zum Titelbild", g.choice == Game::QUIT, .95f);
            if (g.choice == Game::QUIT) text(320, 318, "Der letzte Abschnitt beginnt dann von vorn", 0xc0ffffff, .65f, true);
        }
    } else cards(g);
    if (g.notice >= Game::WRITING && g.noticeTime > 0 && !(onBeach && g.screen == Game::PLAY && g.beach == shore::LANDING)) {
        static const char *const says[] = {"Speichert …", "Gesichert", "Memory Card voll: 2 Blöcke nötig", "Speichern misslungen"};
        const char *s = text::tr(says[g.notice - Game::WRITING]);
        text(604 - width(s, .7f), 458, s, uint32_t(clamp(g.noticeTime * 2, 0, 1) * 220) << 24 | (g.notice >= Game::CARD_FULL ? 0xff9060 : g.screen == Game::OUTRO ? 0x405850 : 0xe8e4c8), .7f);
    }
    mark(EFFECTS);
    uint64_t built = timer_us_gettime64();

    const uint64_t ready = submit();
    stats.part[SEND] = unsigned(timer_us_gettime64() - ready);
    stats.buildUs = unsigned(built - begin + (timer_us_gettime64() - ready));
    stats.waitUs = unsigned(ready - built);
    if (adapt) {
        const unsigned t = stats.buildUs;
        const bool tight = t > (inTown ? 25500u : 28000u) || stats.vertices > (onBeach ? 26000 : 28500);
        const float step = t > 32500 || stats.dropped || (onBeach && stats.vertices > 29500) ? -.3f : t > 30000 || stats.vertices > (onBeach ? 27500 : 29500) ? -.15f : tight ? -.05f : t < (inTown ? 21500u : 23000u) && stats.vertices < (onBeach ? 23500 : 25500) ? .01f : 0;
        // Wo gleich viele Figuren auf einmal ins Bild kommen, fängt die Regelung nicht bei voller Feinheit an
        const bool crowd = g.act == Game::CITY ? g.town == city::RAMPART || g.town == city::BREACH : g.act == Game::RING ? g.arc >= ring::LINE1 && g.arc <= ring::CHAINS : g.act == Game::VALLEY && g.vale == valley::HUNTERS;
        const bool dug = onBeach && g.beach >= shore::TRENCHES_;      // Bunker und Gegenangriff: Dutzende tauchen zugleich auf
        const bool surf = onBeach && g.beach == shore::LANDING;      // Rampe und Auftauchen: alles steht mit einem Schlag im Bild
        ease = clamp(ease + step, .35f, surf ? .4f : crowd || cramped || dug ? .7f : 1);
    }
}

static const char *const TEXTURES[T_COUNT] = {"ground", "grass", "rock", "bark", "foliage", "water", "metal", "raptor", "longneck", "tyrant", "soldier", "ruiz", "rifle", "billboard", "smoke", "glow", "rift", "font", "foliage2", "shadow", "enemy", "hands", "things", "m60", "ak", "fire", "stone", "warrior", "warrior2", "priest", "knight", "norman", "artus", "morcant", "horse", "snow", "ice", "fir", "crowd", "shield", "man", "woman", "mabon", "merlin", "rubble", "house", "neon",
        "head_whitlock", "head_ruiz", "head_kowalski", "head_dale", "head_miller", "head_enemy_a", "head_enemy_b", "head_warrior_a", "head_warrior_b", "head_priest"};

static bool shared[T_COUNT];
// Texturen kommen einzeln vorbei, auf dem Weg von der Disc in den Texturspeicher
bool pass(const char *name, const uint8_t *d, size_t size) {
    const char *dot = strrchr(name, '.');
    if (!dot || strcmp(dot, ".tex") || size < 32) return false;
    for (int t = 0; t < T_COUNT; ++t) if (!strncmp(TEXTURES[t], name, dot - name) && !TEXTURES[t][dot - name]) {
        memcpy(&info[t], d, sizeof *info);
        const uint32_t bytes = info[t].bytes;
        if (texture[t] && !shared[t]) { pvr_mem_free(texture[t]); texture[t] = nullptr; }      // zweiter Anlauf nach einem Lesefehler
        if (size < 32 + bytes || !(texture[t] = pvr_mem_malloc(bytes))) printf("[spaltzeit] Kein Platz für %s\n", name);
        else pvr_txr_load(d + 32, texture[t], bytes);
        return true;
    }
    return false;
}

// Was zum alten Kapitel gehört, freigeben. Die gemeinsamen Texturen tragen `shared`.
void clear() {
    pvr_wait_render_done();
    for (int t = 0; t < T_COUNT; ++t) if (texture[t] && !shared[t]) { pvr_mem_free(texture[t]); texture[t] = nullptr; }
    while (ownedCount > ownedShared) free(owned[--ownedCount]);
    for (Prepared &p : prepared) p = Prepared{};
    shadeMap = nullptr;
}

static void bindTextures() {
    enum { FOG = 1, NOFOG = 2, ADD = 4, NOWRITE = 8, ALWAYS = 16 };
    struct Desc { int list; int tex; int flags; };
    static const Desc desc[M_COUNT] = {
        {0, T_GROUND, FOG}, {0, T_GRASS, FOG}, {0, T_ROCK, FOG}, {0, T_BARK, FOG}, {0, T_METAL, FOG}, {0, T_RAPTOR, FOG}, {0, T_LONGNECK, FOG}, {0, T_TYRANT, FOG}, {0, T_SOLDIER, FOG}, {0, T_RUIZ, FOG}, {0, T_RIFLE, FOG},
        {0, T_ENEMY, FOG}, {0, T_HANDS, FOG}, {0, T_THINGS, FOG}, {0, T_M60, FOG}, {0, T_AK, FOG},
        {0, T_STONE, FOG}, {0, T_WARRIOR, FOG}, {0, T_WARRIOR2, FOG}, {0, T_PRIEST, FOG},
        {0, T_KNIGHT, FOG}, {0, T_NORMAN, FOG}, {0, T_ARTUS, FOG}, {0, T_MORCANT, FOG}, {0, T_HORSE, FOG}, {0, T_MAN, FOG}, {0, T_WOMAN, FOG}, {0, T_MABON, FOG}, {0, T_MERLIN, FOG}, {0, T_SHIELD, FOG}, {0, T_RUBBLE, FOG}, {0, T_HOUSE, FOG},
        {0, T_HEAD + 0, FOG}, {0, T_HEAD + 1, FOG}, {0, T_HEAD + 2, FOG}, {0, T_HEAD + 3, FOG}, {0, T_HEAD + 4, FOG}, {0, T_HEAD + 5, FOG}, {0, T_HEAD + 6, FOG}, {0, T_HEAD + 7, FOG}, {0, T_HEAD + 8, FOG}, {0, T_HEAD + 9, FOG},
        {0, -1, FOG}, {0, -1, NOFOG}, {0, T_WATER, FOG}, {0, T_STONE, FOG},
        {1, T_FOLIAGE, FOG}, {1, T_BILLBOARD, FOG}, {1, T_FOLIAGE2, FOG}, {1, T_FIR, FOG}, {1, T_CROWD, FOG},
        {2, T_GRASS, FOG}, {2, T_ROCK, FOG}, {2, T_SHADOW, FOG | NOWRITE},
        {2, -1, 0}, {2, -1, 0}, {2, -1, 0}, {2, -1, 0}, {2, -1, 0}, {2, -1, 0},      // Schatten der Figuren, siehe castHeader
        {2, T_WATER, FOG}, {2, T_SMOKE, NOFOG | NOWRITE}, {2, T_GLOW, NOFOG | ADD | NOWRITE}, {2, T_FIRE, NOFOG | NOWRITE}, {2, T_GLOW, NOFOG | ADD | NOWRITE}, {2, -1, FOG | NOWRITE},
        {2, T_GLOW, FOG | NOWRITE}, {2, T_RIFT, NOFOG | ADD | NOWRITE}, {2, T_NEON, NOFOG | ADD | NOWRITE}, {2, T_WOMAN, NOFOG | ADD | NOWRITE}, {2, T_FONT, NOFOG | ALWAYS}, {2, -1, NOFOG | ALWAYS}};
    static const pvr_list_t kind[3] = {PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY};
    static const int formats[4] = {PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB1555, PVR_TXRFMT_ARGB4444, PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_4BPP_PAL(0)};
    for (int m = 0; m < M_COUNT; ++m) {
        Desc d = desc[m];
        d.tex = wintry(d.tex);
        pvr_poly_cxt_t c;
        if (d.tex >= 0 && texture[d.tex]) {
            const TexInfo &t = info[d.tex];
            pvr_poly_cxt_txr(&c, kind[d.list], formats[t.format & 7] | PVR_TXRFMT_TWIDDLED | (t.format & 8 ? PVR_TXRFMT_VQ_ENABLE : 0), t.size, t.size, texture[d.tex], PVR_FILTER_BILINEAR);
            c.txr.mipmap = t.mip ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE;
            c.txr.env = PVR_TXRENV_MODULATEALPHA;
            c.txr.alpha = PVR_TXRALPHA_ENABLE;
        } else pvr_poly_cxt_col(&c, kind[d.list]);
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = d.flags & FOG ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
        c.gen.alpha = PVR_ALPHA_ENABLE;
        if (d.flags & ADD) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
        if (d.flags & NOWRITE) c.depth.write = PVR_DEPTHWRITE_DISABLE;
        if (d.flags & ALWAYS) c.depth.comparison = PVR_DEPTHCMP_ALWAYS;
        pvr_poly_compile(&header[m], &c);
        listOf[m] = d.list;
    }
}

static bool heldRig[G_COUNT];
static void openMeshes() {
    struct { Mesh *mesh; const char *name; } all[] = {
        {&palm, "palm.msh"},
        {&tree, "tree.msh"},
        {&fern, "fern.msh"},
        {&tuft, "tuft.msh"},
        {&horsetail, "horsetail.msh"},
        {&boulder, "boulder.msh"},
        {&wreck, "wreck.msh"},
        {&props[P_RIFLE], "rifle0.msh"},
        {&props[P_RIFLE_FAR], "rifle1.msh"},
        {&props[P_RIFLE_L], "rifle_l.msh"},
        {&props[P_RIFLE_R], "rifle_r.msh"},
        {&props[P_M60], "m60.msh"},
        {&props[P_M60_L], "m60_l.msh"},
        {&props[P_M60_R], "m60_r.msh"},
        {&props[P_AK], "ak.msh"},
        {&props[P_AK_FAR], "ak_far.msh"},
        {&props[P_STUMP], "stump.msh"},
        {&props[P_WHIP], "whip.msh"},
        {&bamboo, "bamboo.msh"},
        {&huey[0], "huey0.msh"},
        {&huey[1], "huey1.msh"},
        {&things[0][0], "hut_a0.msh"},
        {&things[0][1], "hut_a1.msh"},
        {&things[1][0], "hut_b0.msh"},
        {&things[1][1], "hut_b1.msh"},
        {&things[2][0], "bunker0.msh"},
        {&things[3][0], "crate0.msh"},
        {&things[4][0], "pots0.msh"},
        {&props[P_RADIO], "radio.msh"},
        {&props[P_BANDAGE], "bandage.msh"},
        {&giant, "giant.msh"},
        {&broadleaf, "broadleaf.msh"},
        {&shrub, "shrub.msh"},
        {&logMesh, "log.msh"},
        {&sites[valley::TENT][0], "tent0.msh"}, {&sites[valley::TENT][1], "tent1.msh"}, {&sites[valley::TENT][2], "tent2.msh"},
        {&sites[valley::TOTEM][0], "totem0.msh"}, {&sites[valley::TOTEM][1], "totem1.msh"}, {&sites[valley::TOTEM][2], "totem2.msh"},
        {&sites[valley::FIREPLACE][0], "logs0.msh"},
        {&sites[valley::BASKET][0], "basket0.msh"}, {&sites[valley::BASKET][1], "basket1.msh"}, {&sites[valley::BASKET][2], "basket2.msh"},
        {&sites[valley::COLUMN][0], "column0.msh"}, {&sites[valley::COLUMN][1], "column1.msh"}, {&sites[valley::COLUMN][2], "column2.msh"},
        {&sites[valley::FACESTONE][0], "face0.msh"}, {&sites[valley::FACESTONE][1], "face1.msh"}, {&sites[valley::FACESTONE][2], "face2.msh"},
        {&sites[valley::SKULLS][0], "skulls0.msh"}, {&sites[valley::SKULLS][1], "skulls1.msh"}, {&sites[valley::SKULLS][2], "skulls2.msh"},
        {&sites[valley::PILLAR][0], "pillar.msh"},
        {&pyramid[0], "pyr_s.msh"}, {&pyramid[1], "pyr_e.msh"}, {&pyramid[2], "pyr_n.msh"}, {&pyramid[3], "pyr_w.msh"},
        {&stairs[0], "stairs0.msh"}, {&stairs[1], "stairs1.msh"}, {&gate, "gate.msh"},
        {&props[P_BOW], "bow0.msh"}, {&props[P_BOW_FAR], "bow1.msh"},
        {&props[P_ARROW], "arrow0.msh"}, {&props[P_ARROW_FAR], "arrow1.msh"},
        {&props[P_SPEAR], "spear0.msh"}, {&props[P_SPEAR_FAR], "spear1.msh"},
        {&props[P_QUIVER], "quiver0.msh"}, {&props[P_FEATHER], "feather0.msh"},
        {&props[P_HEADDRESS], "headdress0.msh"}, {&props[P_HEADDRESS_FAR], "headdress1.msh"},
        {&props[P_BOW_L], "bow_l.msh"}, {&props[P_NOCK_R], "nock_r.msh"},
        {&fir, "fir.msh"}, {&snag, "snag1.msh"}, {&crag, "crag1.msh"}, {&reed, "reed.msh"}, {&castle, "castle.msh"},
        {&camp[ice::TENT][0], "tent30.msh"}, {&camp[ice::TENT][1], "tent31.msh"}, {&camp[ice::PAVILION][0], "tent30.msh"}, {&camp[ice::PAVILION][1], "tent31.msh"},
        {&camp[ice::CART][0], "cart0.msh"}, {&camp[ice::CART][1], "cart1.msh"}, {&camp[ice::CATAPULT][0], "catapult0.msh"}, {&camp[ice::CATAPULT][1], "catapult0.msh"},
        {&camp[ice::CAMPFIRE][0], "pyre0.msh"}, {&camp[ice::CAMPFIRE][1], "pyre0.msh"},
        {&props[P_SWORD], "sword0.msh"}, {&props[P_SWORD + 1], "sword1.msh"}, {&props[P_SWORD + 2], "sword2.msh"},
        {&props[P_AXE], "axe0.msh"}, {&props[P_AXE + 1], "axe1.msh"}, {&props[P_AXE + 2], "axe2.msh"},
        {&props[P_KITE_R], "kite_r0.msh"}, {&props[P_KITE_R + 1], "kite_r1.msh"}, {&props[P_KITE_R + 2], "kite_r2.msh"},
        {&props[P_KITE_B], "kite_b0.msh"}, {&props[P_KITE_B + 1], "kite_b1.msh"}, {&props[P_KITE_B + 2], "kite_b2.msh"},
        {&props[P_HEATER], "heater0.msh"}, {&props[P_HEATER + 1], "heater1.msh"}, {&props[P_LANCE], "lance0.msh"}, {&props[P_LANCE + 1], "lance1.msh"},
        {&props[P_HELM], "helm0.msh"}, {&props[P_HELM + 1], "helm2.msh"}, {&props[P_CROWN], "crown0.msh"}, {&props[P_CROWN2], "crown20.msh"}, {&props[P_CROWN2_FAR], "crown21.msh"},
        {&props[P_SWORD_R], "sword_r.msh"}, {&props[P_SHIELD_L], "heater_l.msh"}, {&props[P_SHIELD], "shield.msh"},
        {&autumn[0], "oak.msh"}, {&autumn[1], "maple.msh"}, {&autumn[2], "birch.msh"}, {&autumn[3], "corn.msh"}, {&autumn[4], "weed.msh"},
        {&built[war::FARMHOUSE][0], "farmhouse0.msh"}, {&built[war::FARMHOUSE][1], "farmhouse1.msh"}, {&built[war::BARN][0], "barn0.msh"}, {&built[war::BARN][1], "barn1.msh"}, {&built[war::HOUSE][0], "house50.msh"}, {&built[war::HOUSE][1], "house51.msh"},
        {&built[war::CHURCH_][0], "church0.msh"}, {&built[war::CHURCH_][1], "church1.msh"}, {&built[war::BRIDGE_][0], "bridge0.msh"}, {&built[war::BRIDGE_][1], "bridge1.msh"}, {&built[war::STONEWALL][0], "stonewall0.msh"}, {&built[war::STONEWALL][1], "stonewall1.msh"},
        {&built[war::FENCE][0], "fence0.msh"}, {&built[war::FENCE][1], "fence1.msh"}, {&built[war::HAY][0], "haybale0.msh"}, {&built[war::HAY][1], "haybale1.msh"}, {&built[war::CART5][0], "cart50.msh"}, {&built[war::CANNON][0], "cannon0.msh"}, {&built[war::CANNON][1], "cannon1.msh"},
        {&built[war::CRATES][0], "kegs0.msh"}, {&built[war::CAMP5][0], "camp50.msh"}, {&built[war::LOGS5][0], "logs50.msh"},
        {&beachMesh[shore::HEDGEHOG][0], "hedgehog0.msh"}, {&beachMesh[shore::HEDGEHOG][1], "hedgehog1.msh"}, {&beachMesh[shore::LOG][0], "shlog0.msh"}, {&beachMesh[shore::TANK][0], "sherman0.msh"}, {&beachMesh[shore::TANK][1], "sherman1.msh"},
        {&beachMesh[shore::BAGS][0], "shbags0.msh"}, {&beachMesh[shore::BAGS][1], "shbags1.msh"}, {&beachMesh[shore::SEAWALL][0], "seawall0.msh"}, {&beachMesh[shore::SEAWALL][1], "seawall1.msh"}, {&beachMesh[shore::WIRE][0], "wire0.msh"},
        {&beachMesh[shore::PILLBOX][0], "pillbox0.msh"}, {&beachMesh[shore::PILLBOX][1], "pillbox1.msh"}, {&beachMesh[shore::REVET][0], "revet0.msh"}, {&beachMesh[shore::REVET][1], "revet1.msh"}, {&beachMesh[shore::CRATES][0], "shcrates0.msh"}, {&beachMesh[shore::CRATES][1], "shcrates1.msh"},
        {&beachMesh[shore::GUN][0], "fieldgun0.msh"}, {&beachMesh[shore::GUN][1], "fieldgun1.msh"}, {&beachMesh[shore::SIGN][0], "shsign0.msh"}, {&beachMesh[shore::POST][0], "shpost0.msh"}, {&beachMesh[shore::STEELGATE][0], "steelgate0.msh"}, {&beachMesh[shore::STEELGATE][1], "steelgate1.msh"},
        {&casemate[0], "casemate0.msh"}, {&casemate[1], "casemate1.msh"}, {&casemate[2], "casemate2.msh"}, {&craft[0], "craft0.msh"}, {&craft[1], "craft1.msh"}, {&craft[2], "craft2.msh"}, {&bowRamp, "bowramp0.msh"}, {&plane[0], "p470.msh"}, {&plane[1], "p471.msh"},
        {&props[P_BESS], "brownbess0.msh"}, {&props[P_BESS + 1], "brownbess1.msh"}, {&props[P_BESS + 2], "brownbess2.msh"}, {&props[P_BESS + 3], "brownbess3.msh"}, {&props[P_BESS_L], "brownbess_l.msh"}, {&props[P_BESS_R], "brownbess_r.msh"},
        {&mother[0], "mother0.msh"}, {&mother[1], "mother1.msh"}, {&mother[2], "mother2.msh"}, {&heart, "reactor0.msh"}, {&hoop, "ring0.msh"},
        {&gear[last::CAGE][0], "cage0.msh"}, {&gear[last::BIGCAGE][0], "bigcage0.msh"}, {&gear[last::LAMP][0], "lamp0.msh"}, {&gear[last::CHEST][0], "chest0.msh"}, {&gear[last::POD][0], "pod0.msh"}, {&gear[last::DESK][0], "desk0.msh"},
        {&gear[last::CAGE][1], "cage0.msh"}, {&gear[last::BIGCAGE][1], "bigcage0.msh"}, {&gear[last::LAMP][1], "lamp0.msh"}, {&gear[last::CHEST][1], "chest0.msh"}, {&gear[last::POD][1], "pod1.msh"}, {&gear[last::DESK][1], "desk1.msh"},
        {&chamber[0], "room0.msh"}, {&chamber[1], "room1.msh"}, {&chamber[2], "room2.msh"}, {&chamber[3], "room3.msh"}, {&chamber[4], "room4.msh"}, {&chamber[5], "room5.msh"}, {&chamber[6], "room6.msh"},
        {&bird[0][0], "flyer0.msh"}, {&bird[0][1], "flyer1.msh"}, {&bird[1][0], "wingl0.msh"}, {&bird[1][1], "wingl1.msh"}, {&bird[2][0], "wingr0.msh"}, {&bird[2][1], "wingr1.msh"},
        {&props[P_PLASMA], "plasma0.msh"}, {&props[P_PLASMA_FAR], "plasma1.msh"}, {&props[P_PLASMA_L], "plasma_l.msh"}, {&props[P_PLASMA_R], "plasma_r.msh"},
        {&street8[0][0], "coupe0.msh"}, {&street8[0][1], "coupe1.msh"}, {&street8[0][2], "coupe2.msh"}, {&street8[1][0], "atra0.msh"}, {&street8[1][1], "coupe1.msh"}, {&street8[1][2], "coupe2.msh"}, {&street8[2][0], "vending0.msh"}, {&street8[2][1], "vending1.msh"},
        {&street8[4][0], "archway0.msh"}, {&street8[4][1], "archway1.msh"}, {&street8[5][0], "aircon0.msh"}, {&street8[5][1], "aircon1.msh"},
        {&car8[0], "car80.msh"}, {&car8[1], "car81.msh"}, {&car8[2], "car82.msh"}, {&flyer8[0], "drone0.msh"}, {&flyer8[1], "drone1.msh"}, {&flyer8[2], "drone2.msh"},
        {&statue9[0], "figure0.msh"}, {&statue9[1], "figure1.msh"}, {&statue9[2], "figure2.msh"}, {&sentry9[0], "sentry0.msh"}, {&sentry9[1], "sentry1.msh"}, {&sentry9[2], "sentry2.msh"}, {&tower9[0], "helix0.msh"}, {&tower9[1], "helix1.msh"},
        {&engine[0], "treb0.msh"}, {&engine[1], "treb1.msh"}, {&engine[2], "treb2.msh"}, {&sweep[0], "trebarm0.msh"}, {&sweep[1], "trebarm1.msh"}, {&sweep[2], "trebarm2.msh"},
        {&wares[0][0], "stall0.msh"}, {&wares[0][1], "stall1.msh"}, {&wares[1][0], "haycart0.msh"}, {&wares[1][1], "haycart1.msh"}, {&wares[1][2], "haycart2.msh"},
        {&wares[2][0], "anvil0.msh"}, {&wares[2][1], "anvil1.msh"}, {&wares[3][0], "brazier0.msh"}, {&wares[3][1], "brazier1.msh"}, {&wares[3][2], "brazier2.msh"},
        {&wares[4][0], "throne0.msh"}, {&wares[4][1], "throne1.msh"}, {&wares[5][0], "chandelier0.msh"}, {&wares[5][1], "chandelier1.msh"},
    };
    for (auto &m : all) if (!openMesh(*m.mesh, m.name)) *m.mesh = Mesh{};
    static const char *const rigs[G_COUNT] = {"raptor.skn", "tyrant.skn", "longneck.skn", "soldier.skn", "enemy.skn", "warrior.skn", "priest.skn", "knight.skn", "norman.skn", "artus.skn", "morcant.skn", "horse.skn", "man.skn", "woman.skn", "mabon.skn", "merlin.skn",
        "head_whitlock.skn", "head_ruiz.skn", "head_kowalski.skn", "head_dale.skn", "head_miller.skn", "head_enemy_a.skn", "head_enemy_b.skn", "head_warrior_a.skn", "head_warrior_b.skn", "head_priest.skn"};
    for (int k = 0; k < G_COUNT; ++k) {
        if (heldRig[k]) continue;
        if (!openRig(rig[k], rigs[k])) rig[k] = Rig{};
        else if (!ownedShared) heldRig[k] = true;
    }
}

bool init() {
    pvr_init_params_t params{};
    params.opb_sizes[0] = PVR_BINSIZE_32;
    params.opb_sizes[2] = PVR_BINSIZE_32;
    params.opb_sizes[4] = PVR_BINSIZE_32;
    params.vertex_buf_size = VERTEX_BUFFER;
    params.opb_overflow_count = 3;
    if (pvr_init(&params) < 0) return false;
    pvr_set_bg_color(0, 0, 0);

    pvr_set_pal_format(PVR_PAL_ARGB8888);
    for (int k = 0; k < 16; ++k) pvr_set_pal_entry(k, uint32_t(k * 9.6f) << 24 | 0x040a14);
    for (int set = 0; set < 3; ++set) for (int k = 0; k < CASTS; ++k) {
        if (!(castTexture[set][k] = pvr_mem_malloc(SIZE * SIZE * 2))) return false;
        for (int half = 0; half < 2; ++half) {
        pvr_poly_cxt_t c;
        pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, SIZE >> half, SIZE >> half, castTexture[set][k], PVR_FILTER_BILINEAR);
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = PVR_FOG_TABLE;
        c.gen.alpha = PVR_ALPHA_ENABLE;
        c.txr.env = PVR_TXRENV_MODULATEALPHA;
        c.txr.uv_clamp = PVR_UVCLAMP_UV;
        c.depth.write = PVR_DEPTHWRITE_DISABLE;
        pvr_poly_compile(&castHeader[half][set][k], &c);
        }
    }
    static const int capacity[3] = {34000, 9000, 9000};
    for (int k = 0; k < 3; ++k) {
        lists[k].data = static_cast<pvr_vertex_t *>(aligned_alloc(32, capacity[k] * 32));
        lists[k].capacity = capacity[k];
        if (!lists[k].data) return false;
    }

    return true;
}

void common() {                         // nach dem gemeinsamen Paket, vor dem ersten Kapitel
    size_t size;
    for (int t = 0; t < T_COUNT; ++t) shared[t] = texture[t];
    bindTextures();
    const uint8_t *f = asset("font.tab", size);
    if (!f) return;
    uint32_t count;
    memcpy(&count, f, 4);
    for (uint32_t k = 0; k < count; ++k) {
        const uint8_t *q = f + 4 + k * 6;
        uint32_t c = q[0] | q[1] << 8;
        Glyph g{q[2], q[3], q[4], q[5]};
        glyph[c < 256 ? c : 0x80 | (c & 31)] = g;         // Strich, Punkte und Anführung liegen auf freien Plätzen
    }
    glyph[' '].w = 0;
    openMeshes();
    glowMap = own<uint8_t>(193 * 193);
    memset(glowMap, 0, 193 * 193);
    ownedShared = ownedCount;
}

void chapter() {
    size_t size;
    // Die Schattenkarte braucht auch die CPU, darum liegt sie bei dem, was bleibt
    if (const uint8_t *shadow = asset("shadow.tex", size)) { pass("shadow.tex", shadow, size); shadeMap = shadow + 32; }
    bindTextures();
    openMeshes();
    openTown();
    openNeon();
    // Hecke, Eiche, verbrannter Stamm und Strandhafer stehen auf den Plätzen der Herbstbäume
    static const Kind autumnal[4] = {KINDS[15], KINDS[16], KINDS[17], KINDS[19]};
    const bool coast = asset("shore.bin", size);
    KINDS[15] = autumnal[0]; KINDS[16] = autumnal[1]; KINDS[17] = autumnal[2]; KINDS[19] = autumnal[3];
    if (coast) {
        KINDS[16].half = 3.0f; KINDS[16].height = 3.8f; KINDS[16].near = 17; KINDS[16].sway = .012f;
        KINDS[17].half = 1.7f; KINDS[17].height = 7.4f; KINDS[17].near = 16; KINDS[17].sway = 0;
        for (int k : {15, 16, 17}) KINDS[k].reach = 262;
        KINDS[19].reach = 46;
    }
    setAgain = true;
    for (int act = 0; act < Game::ACTS; ++act) if (maps[act].n) {
        world = maps[act];
        shaded = own<uint8_t>(world.n * world.n);
        memset(shaded, 0, world.n * world.n);
        float texel = world.n * world.cell / 1024;
        if (shadeMap && act != Game::NIGHT) for (uint32_t j = 0; j < uint32_t(world.n); ++j) for (uint32_t i = 0; i < uint32_t(world.n); ++i) {
            float most = 0;                               // samt einem Texel Rand, wegen der Filterung
            for (float y = -texel; y <= world.cell + texel; y += texel) for (float x = -texel; x <= world.cell + texel; x += texel)
                most = fmaxf(most, shadeAt(i * world.cell + x, j * world.cell + y));
            shaded[j * world.n + i] = most > .1f;
        }
        prepareTerrain();
        prepared[act] = {tiles, smallFrom, farColor, shaded};
    }
}

// Ladebild: Titel des Kapitels und ein Balken
void loading(const char *title, float done) {
    for (List &l : lists) { l.used = 0; l.mat = -1; }
    rect(M_FILL, 0, 0, 640, 480, 90, 0xff060806);
    text(320, 196, title, 0xffe8e4c8, 1.1f, true);
    rect(M_FILL, 200, 330, 240, 4, 91, 0xff2a2c24);
    rect(M_FILL, 200, 330, 240 * clamp(done, 0, 1), 4, 92, 0xffd8b060);
    submit();
}
}  // namespace gfx
