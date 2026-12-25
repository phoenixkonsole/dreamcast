// Dinosaurier und Soldaten: Ringe entlang einer Wirbelsäule, jedes Bild neu
// gestellt. Beine laufen über Fußpunkte auf dem Boden (inverse Kinematik),
// es gibt keine gespeicherten Animationen. In der Nähe kommen Zwischenringe,
// mehr Seiten und Einzelheiten wie Krallen, Zähne und Finger dazu.
#include "render.h"

namespace {
constexpr Vec SUN{-.5494f, -.3496f, .7592f};
constexpr int SIDES = 12, RINGS = 26;

float ambient = 1;                      // Licht am Ort der Figur
bool ahead;                              // Figur ganz vor der Kamera: kein Beschneiden nötig
bool casting;                           // Glieder melden gerade ihren Schatten

uint32_t shade(Vec n, float k = 1, uint32_t base = 0xffffff) {
    float l = (.44f + .15f * n.z + .66f * fmaxf(dot(n, SUN), 0)) * k * ambient;
    uint32_t s = uint32_t(clamp(l, 0, 1) * 256);
    return 0xff000000 | ((((base & 0xff00ff) * s) >> 8) & 0xff00ff) | ((((base & 0xff00) * s) >> 8) & 0xff00);
}

struct Frame {                          // Körper im Raum: x vorn, y links, z oben
    Vec o, f, l, u;
    Vec at(float x, float y, float z) const { return o + f * x + l * y + u * z; }
};

struct Ring { Vec p; float w, h; };
struct Skin { Mat mat; float u0 = 0, u1 = 1, light = 1; uint32_t color = 0xffffff; };

void loft(const Ring *r, int n, int sides, Vec right, const Skin &s, float v0, float v1) {
    static float co[SIDES + 1][SIDES + 1], si[SIDES + 1][SIDES + 1];
    if (co[sides][0] == 0) for (int q = 0; q <= sides; ++q) {
        co[sides][q] = cosf(2 * PI * q / sides);
        si[sides][q] = sinf(2 * PI * q / sides);
    }
    if (casting && s.mat != M_PLAIN) for (int k = 1; k < n; ++k)
        gfx::cast(r[k - 1].p, (r[k - 1].w + r[k - 1].h) * .5f, r[k].p, (r[k].w + r[k].h) * .5f);
    gfx::Point rows[2][SIDES + 1], z[2 * SIDES + 2];
    alignas(32) gfx::Ready fast[2][SIDES + 1];
    float iv = (v1 - v0) / (n - 1), iu = (s.u1 - s.u0) / sides;
    for (int k = 0; k < n; ++k) {
        Vec t = unit(r[k + 1 < n ? k + 1 : k].p - r[k ? k - 1 : 0].p);
        Vec side = unit(right - t * dot(right, t)), up = cross(side, t);
        gfx::Point *row = rows[k & 1], *last = rows[!(k & 1)];
        float iw = 1 / (r[k].w + .004f), ih = 1 / (r[k].h + .004f);
        for (int q = 0; q <= sides; ++q) {
            float a = si[sides][q], b = co[sides][q];
            Vec nn = unit(side * (a * iw) + up * (b * ih));
            Corner c{r[k].p + side * (a * r[k].w) + up * (b * r[k].h), s.u0 + iu * q, v0 + iv * k, shade(nn, s.light, s.color)};
            if (ahead) gfx::ready(c, fast[k & 1][q]);
            else row[q] = gfx::place(c);
        }
        if (ahead) { if (k) gfx::tube(s.mat, fast[!(k & 1)], fast[k & 1], sides + 1); continue; }
        if (k) {
            for (int q = 0; q <= sides; ++q) { z[q * 2] = last[q]; z[q * 2 + 1] = row[q]; }
            gfx::emit(s.mat, z, 2 * sides + 2);
        }
    }
}

// Weiche Kurve durch alle Ringe mit je einem Ring dazwischen
int refine(const Ring *r, int n, Ring *out) {
    int m = 0;
    for (int k = 0; k + 1 < n; ++k) {
        const Ring &a = r[k ? k - 1 : 0], &b = r[k], &c = r[k + 1], &d = r[k + 2 < n ? k + 2 : n - 1];
        out[m++] = b;
        out[m++] = {(b.p + c.p) * .5625f - (a.p + d.p) * .0625f, fmaxf((b.w + c.w) * .5625f - (a.w + d.w) * .0625f, .001f), fmaxf((b.h + c.h) * .5625f - (a.h + d.h) * .0625f, .001f)};
    }
    out[m++] = r[n - 1];
    return m;
}

void smooth(const Ring *r, int n, int sides, Vec right, const Skin &s, float v0, float v1, bool fine) {
    if (!fine) { loft(r, n, sides, right, s, v0, v1); return; }
    Ring more[RINGS];
    if (casting) for (int k = 1; k < n; ++k)      // für den Schatten reichen die groben Ringe
        gfx::cast(r[k - 1].p, (r[k - 1].w + r[k - 1].h) * .5f, r[k].p, (r[k].w + r[k].h) * .5f);
    bool was = casting;
    casting = false;
    loft(more, refine(r, n, more), sides, right, s, v0, v1);
    casting = was;
}

// Spitz zulaufende Kralle oder Horn
void spike(Vec from, Vec to, Vec bend, float w, Vec right, uint32_t color) {
    Ring r[] = {{from, w, w}, {mix(from, to, .55f) + bend, w * .62f, w * .62f}, {to, w * .08f, w * .08f}};
    loft(r, 3, 4, right, {M_PLAIN, 0, 1, 1.1f, color}, 0, 1);
}

// Knie oder Ellbogen zwischen a und b, `bend` zeigt grob die Richtung
Vec joint(Vec a, Vec &b, float l1, float l2, Vec bend) {
    Vec d = b - a;
    float l = length(d), most = (l1 + l2) * .995f;
    if (l > most) { b = a + d * (most / l); d = b - a; l = most; }
    Vec n = d * (1 / l);
    float x = (l * l + l1 * l1 - l2 * l2) / (2 * l), y = sqrtf(fmaxf(l1 * l1 - x * x, 0));
    return a + n * x + unit(bend - n * dot(bend, n)) * y;
}

struct Spine { float x, z, w, h; };

// Bezugsgröße für alle Arten: Hüfte in etwa 0,85 über dem Boden
constexpr Spine RAPTOR_BODY[] = {{-1.62f, 1.02f, .012f, .010f}, {-1.36f, .99f, .024f, .024f}, {-1.0f, .94f, .042f, .046f}, {-.62f, .90f, .07f, .085f},
    {-.28f, .88f, .112f, .15f}, {.0f, .86f, .145f, .205f}, {.26f, .87f, .152f, .22f}, {.48f, .94f, .13f, .185f}, {.62f, 1.06f, .088f, .122f}, {.71f, 1.2f, .068f, .088f}, {.80f, 1.31f, .06f, .07f}};
constexpr Spine TYRANT_BODY[] = {{-1.65f, .95f, .012f, .014f}, {-1.3f, .94f, .036f, .046f}, {-.95f, .92f, .066f, .09f}, {-.6f, .90f, .102f, .14f},
    {-.28f, .88f, .15f, .205f}, {.0f, .87f, .182f, .255f}, {.26f, .86f, .205f, .275f}, {.48f, .92f, .178f, .245f}, {.62f, 1.04f, .14f, .19f}, {.72f, 1.16f, .118f, .155f}, {.80f, 1.235f, .108f, .13f}};
constexpr Spine LONGNECK_BODY[] = {{-3.0f, .52f, .01f, .01f}, {-2.3f, .62f, .025f, .03f}, {-1.6f, .78f, .06f, .07f}, {-1.0f, .90f, .12f, .14f}, {-.5f, .97f, .22f, .27f},
    {-.05f, .98f, .31f, .39f}, {.42f, 1.0f, .32f, .40f}, {.82f, 1.10f, .22f, .29f}, {1.12f, 1.36f, .125f, .16f}, {1.42f, 1.78f, .085f, .1f}, {1.72f, 2.2f, .065f, .075f}, {1.98f, 2.48f, .055f, .06f}};

// Köpfe: der dritte Ring trägt das Auge, der vorletzte die Nüstern
constexpr int HEAD = 8;
constexpr Spine RAPTOR_HEAD[HEAD] = {{-.06f, .0f, .056f, .062f}, {.02f, .022f, .070f, .066f}, {.08f, .030f, .070f, .064f}, {.14f, .024f, .054f, .050f}, {.20f, .015f, .043f, .041f}, {.27f, .010f, .036f, .036f}, {.325f, .007f, .028f, .030f}, {.355f, .0f, .012f, .014f}};
constexpr Spine TYRANT_HEAD[HEAD] = {{-.06f, .0f, .066f, .074f}, {.02f, .030f, .090f, .090f}, {.08f, .040f, .088f, .088f}, {.14f, .030f, .068f, .072f}, {.20f, .024f, .060f, .064f}, {.27f, .022f, .055f, .060f}, {.33f, .012f, .046f, .050f}, {.362f, -.006f, .022f, .026f}};
constexpr Spine LONGNECK_HEAD[HEAD] = {{-.06f, .0f, .088f, .096f}, {.0f, .020f, .090f, .092f}, {.07f, .038f, .086f, .092f}, {.13f, .052f, .070f, .088f}, {.19f, .028f, .062f, .062f}, {.26f, .006f, .064f, .046f}, {.32f, .0f, .056f, .038f}, {.345f, -.004f, .030f, .018f}};

void eye(Vec c, Vec out, Vec f, Vec u, float s, uint32_t iris, bool slit, bool near) {
    if (!near) {
        Corner q[4] = {{c - f * s, 0, 0, iris}, {c + u * s, 0, 0, iris}, {c - u * s, 0, 0, iris}, {c + f * s, 0, 0, iris}};
        gfx::strip(M_PLAIN, q, 4);
        return;
    }
    // gewölbtes Auge: sechs Dreiecke, außen dunkel, innen hell
    Corner mid{c + out * (s * .55f), 0, 0, iris}, rim[7];
    uint32_t dark = 0xff000000 | ((iris >> 2) & 0x3f3f3f);
    for (int k = 0; k < 7; ++k) {
        float a = k * PI / 3;
        rim[k] = {c + f * (cosf(a) * s) + u * (sinf(a) * s * .85f), 0, 0, dark};
    }
    for (int k = 0; k < 6; ++k) gfx::tri(M_PLAIN, mid, rim[k], rim[k + 1]);
    Vec p = c + out * (s * .66f), a = f * (s * (slit ? .16f : .42f)), b = u * (s * (slit ? .62f : .42f));
    Corner pupil[4] = {{p - a, 0, 0, 0xff080504}, {p + b, 0, 0, 0xff080504}, {p - b, 0, 0, 0xff080504}, {p + a, 0, 0, 0xff080504}};
    gfx::strip(M_PLAIN, pupil, 4);
    Vec g = p + out * (s * .06f) + u * (s * .34f) + f * (s * .22f);
    gfx::tri(M_PLAIN, {g - f * (s * .16f), 0, 0, 0xffffffff}, {g + f * (s * .16f), 0, 0, 0xffffffff}, {g + u * (s * .24f), 0, 0, 0xffffffff});
}

void shadow(Vec at, Vec f, Vec l, float len, float wide) {
    Vec c[4] = {at - f * len + l * wide, at + f * len + l * wide, at - f * len - l * wide, at + f * len - l * wide};
    Corner q[4];
    for (int i = 0; i < 4; ++i) {
        c[i].z = world.height(c[i].x, c[i].y) + .06f;
        q[i] = {c[i], float(i & 1), float(i >> 1), 0x90000000};
    }
    gfx::strip(M_SHADOW, q, 4);
}

// Kopf mit Unterkiefer, Zunge, Zähnen und Augen. `h` ist das Ende des Halses.
void drawHead(const Dino &d, float time, Vec h, Vec f, Vec l, Vec u, float s, const Skin &skin, int sides, bool detail, bool near) {
    const Spine *form = d.species == RAPTOR ? RAPTOR_HEAD : d.species == TYRANT ? TYRANT_HEAD : LONGNECK_HEAD;
    Vec right = l * -1;
    auto on = [&](float x, float y, float z) { return h + f * (x * s) + l * (y * s) + u * (z * s); };
    Ring top[HEAD];
    for (int k = 0; k < HEAD; ++k) top[k] = {on(form[k].x, 0, form[k].z), form[k].w * s, form[k].h * s};
    if (detail) loft(top, HEAD, sides, right, skin, .75f, 1);
    else {
        Ring few[4] = {top[0], top[2], top[4], top[7]};
        loft(few, 4, 4, right, skin, .75f, 1);
    }
    bool plant = d.species == LONGNECK;
    float a = d.jaw * .85f + (plant ? .06f + .05f * sinf(time * 3) : .02f), deep = d.species == TYRANT ? 1.45f : 1;
    Vec jf = f * cosf(a) - u * sinf(a), ju = u * cosf(a) + f * sinf(a), hinge = on(.03f, 0, form[1].z - form[1].h * .92f);
    auto low = [&](float x, float y, float z) { return hinge + jf * (x * s) + l * (y * s) + ju * (z * s); };
    float wide = form[4].w, end = form[6].x - .01f;
    Skin under = skin;
    under.u0 = .28f; under.u1 = .72f; under.light = .92f;
    Ring jaw[] = {{low(-.03f, 0, .0f), wide * 1.15f * s, .026f * deep * s}, {low(.05f, 0, -.004f), wide * 1.2f * s, .028f * deep * s}, {low(.14f, 0, -.003f), wide * .98f * s, .021f * deep * s}, {low(.23f, 0, .0f), wide * .74f * s, .017f * deep * s}, {low(end - .03f, 0, .004f), wide * .3f * s, .010f * deep * s}};
    loft(jaw, 5, sides > 8 ? 8 : sides, right, under, .78f, .98f);
    if (!detail) return;

    uint32_t iris = d.dead > .5f ? 0xff504838 : plant ? 0xff6a4a24 : d.species == TYRANT ? 0xfff0a818 : 0xffffc028;
    for (int side = -1; side <= 1; side += 2) {
        const Spine &e = form[2];
        float c = .60f, n = .80f;
        Vec out = unit(l * (side * n) + u * c);
        Vec at = on(e.x, side * e.w * n * .97f, e.z + e.h * c * .97f), up = unit(u - out * dot(u, out));
        eye(at + out * (.003f * s), out, f, up, (plant ? .017f : .019f) * s, iris, !plant, near);
        if (!near) continue;
        // Wulst über dem Auge
        float big = d.species == TYRANT ? 1.7f : 1;
        Vec b0 = on(e.x - .05f, side * e.w * .72f, e.z + e.h * .80f), b1 = at + up * (.021f * s) + out * (.006f * s), b2 = on(e.x + .055f, side * e.w * .58f, e.z + e.h * .62f);
        Ring brow[] = {{b0, .006f * s, .006f * s}, {b1, .012f * big * s, .009f * big * s}, {b2, .004f * s, .004f * s}};
        loft(brow, 3, 6, right, skin, .78f, .84f);
    }
    if (plant || d.jaw < .05f) return;
    // Rachen, Zunge und Zähne
    Corner roof[6], floor[6];
    for (int k = 0; k < 3; ++k) {
        const Spine &e = form[2 + k * 2];
        uint32_t c = k ? 0xffa03c40 : 0xff401418;
        for (int q = 0; q < 2; ++q) {
            roof[k * 2 + q] = {on(e.x, (q ? .72f : -.72f) * e.w, e.z - e.h * .99f), 0, 0, c};
            floor[k * 2 + q] = {low(.02f + k * .12f, (q ? 1 : -1) * wide * (.8f - k * .17f), .031f * deep - k * .006f), 0, 0, c};
        }
    }
    gfx::strip(M_PLAIN, roof, 6);
    gfx::strip(M_PLAIN, floor, 6);
    float curl = .008f * sinf(time * 7);
    Ring tongue[] = {{low(.03f, 0, .030f * deep), .020f * s, .008f * s}, {low(.12f, 0, .034f * deep + curl), .019f * s, .008f * s}, {low(.21f, 0, .030f * deep + curl * 2), .008f * s, .004f * s}};
    loft(tongue, 3, 6, right, {M_PLAIN, 0, 1, 1, 0xd06a70}, 0, 1);
    int teeth = near ? 11 : 6;
    float big = d.species == TYRANT ? 1.35f : .85f;
    for (int side = -1; side <= 1; side += 2) for (int k = 0; k < teeth; ++k) {
        float t = (k + .5f) / teeth, x = mix(.10f, .335f, t);
        int i = 2;
        while (i < HEAD - 2 && form[i + 1].x < x) ++i;
        float q = (x - form[i].x) / (form[i + 1].x - form[i].x), w = mix(form[i].w, form[i + 1].w, q), z = mix(form[i].z - form[i].h * .62f, form[i + 1].z - form[i + 1].h * .62f, q);
        float len = (.026f + .010f * ((k * 5) % 3)) * big * (1 - .3f * t), half = .13f / teeth * .8f;
        Vec root = on(x, side * w * .80f, z), tip = root - u * (len * s) - f * (.007f * s);
        Corner rim{root - l * (side * half * .8f * s), 0, 0, 0xffc8b898};
        gfx::tri(M_PLAIN, {root - f * (half * s), 0, 0, 0xffe0d4b4}, {root + f * (half * s), 0, 0, 0xfff4ecd4}, {tip, 0, 0, 0xfffffaf0});
        if (!near) continue;
        gfx::tri(M_PLAIN, {root + f * (half * s), 0, 0, 0xffe0d4b4}, rim, {tip, 0, 0, 0xffe8dcc4});
        float jx = mix(.09f, end - .05f, t), jw = wide * mix(1.02f, .38f, t);
        Vec base = low(jx, side * jw * .86f, .010f * deep);
        gfx::tri(M_PLAIN, {base - jf * (half * .8f * s), 0, 0, 0xffd8ccac}, {base + jf * (half * .8f * s), 0, 0, 0xffece4cc}, {base + ju * (len * .72f * s), 0, 0, 0xfffffaf0});
    }
}
}  // namespace

void drawDino(const Dino &d, float time) {
    float s = d.scale * (d.species == RAPTOR ? 1 : d.species == TYRANT ? 3.4f : 4.2f);
    if (!gfx::visible(d.pos + Vec{0, 0, s}, s * (d.species == LONGNECK ? 3 : 1.9f)) || gfx::hidden(d.pos, s * (d.species == LONGNECK ? 3 : 1.9f), s * (d.species == LONGNECK ? 4 : 2))) return;
    float far = length(d.pos - gfx::camera) / s;
    bool near = far < 3.4f, detail = far < 7.5f;
    int sides = near ? 10 : far < 5 ? 8 : far < 12 ? 6 : 4, limb = near ? 6 : far < 6 ? 5 : 4;
    Skin skin{d.species == RAPTOR ? M_RAPTOR : d.species == TYRANT ? M_TYRANT : M_LONGNECK};
    const Spine *body = d.species == RAPTOR ? RAPTOR_BODY : d.species == TYRANT ? TYRANT_BODY : LONGNECK_BODY;
    int n = d.species == LONGNECK ? 12 : 11, hip = 5, chest = 7;

    float roll = d.dead * d.dead * 1.45f, c = cosf(d.yaw), si = sinf(d.yaw);
    float go = clamp(d.speed / (d.species == RAPTOR ? 3.f : 1.f), 0, 1), beat = d.phase * 2 * PI;
    float bounce = sinf(beat * 2) * (d.species == LONGNECK ? .008f : .028f) * go;
    float breath = sinf(time * 2.1f + d.orbit * 2) * .014f;
    Frame b;
    b.f = {c, si, 0};
    Vec left{-si, c, 0}, up{0, 0, 1};
    b.l = left * cosf(roll) + up * sinf(roll);
    b.u = up * cosf(roll) - left * sinf(roll);
    Vec right = b.l * -1;
    float sink = d.dead * d.dead * (d.species == LONGNECK ? .5f : .06f);
    b.o = d.pos + up * (d.lift + s * (bounce + sink * .3f)) + left * (roll * -.1f * s);
    ambient = gfx::lightAt(d.pos);
    ahead = gfx::inFront(d.pos + Vec{0, 0, s}, s * (d.species == LONGNECK ? 3.4f : 2.2f));
    int state = gfx::castBegin(&d, {d.pos.x, d.pos.y, world.height(d.pos.x, d.pos.y)});
    casting = state == 1;
    if (!state) shadow(d.pos, b.f, left, s * 1.15f, s * .42f);
    struct Finish { ~Finish() { if (casting) gfx::castEnd(); casting = false; ambient = 1; } } finish;

    // Wirbelsäule: Schwanz pendelt, Hals folgt dem Blick
    Ring r[12];
    float rate = d.species == LONGNECK ? .7f : 1.6f;
    float pull = d.flinch * .1f;
    Vec hf = b.f, hl = b.l;
    for (int k = 0; k < n; ++k) {
        float y = 0, x = body[k].x, z = body[k].z;
        if (k < hip) {
            float t = x - body[hip].x;
            y = t * t * .16f * sinf(time * rate + beat * go + t * 1.4f) * (1 - d.dead);
            z += t * t * .02f * sinf(time * rate * .7f);
        }
        if (k > chest) {
            float t = float(k - chest) / (n - 1 - chest), a = d.neck * t * .8f * (1 - d.dead);
            float px = x - body[chest].x;
            if (d.species == LONGNECK) {
                a += t * .28f * sinf(time * .31f + d.scale * 9);
                float dip = t * t * (.35f + .35f * sinf(time * .17f + d.scale * 20));
                z -= dip; px += dip * .45f;
            }
            y = px * sinf(a);
            x = body[chest].x + px * cosf(a) - pull * t;
            z -= d.dead * t * .28f + (d.mood == CHARGE || d.mood == BITE ? t * .16f : 0);
            hf = b.f * cosf(a) + b.l * sinf(a);
            hl = b.l * cosf(a) - b.f * sinf(a);
        }
        float fat = k >= hip - 1 && k <= chest ? 1 + breath : 1;
        r[k] = {b.at(x * s, y * s, z * s), body[k].w * s * fat, body[k].h * s * fat};
    }
    smooth(r, n, sides, right, skin, 0, .73f, near);
    float hs = s * (d.species == TYRANT ? 1.72f : d.species == LONGNECK ? .66f : 1.05f);
    Vec hd = unit(hf - b.u * (d.species == LONGNECK ? .42f : .16f)), hu = cross(hl * -1, hd);
    drawHead(d, time, r[n - 1].p, hd, hl, hu, hs, skin, sides, detail, near);

    if (detail && d.species == RAPTOR) {
        // Schwanzfächer: je Seite eine Reihe Federn, die nach hinten zeigt
        for (int side = -1; side <= 1; side += 2) {
            Corner fan[10];
            for (int k = 0; k < 5; ++k) {
                float t = k / 4.f;
                Vec root = mix(r[0].p, r[3].p, t * .85f), out = b.l * (side * (.05f + .13f * t)) - b.f * (.30f - .10f * t) + b.u * .015f;
                uint32_t col = shade(unit(b.u + b.l * (side * .3f)), 1, 0xb87448);
                fan[k * 2] = {root, t, .98f, col};
                fan[k * 2 + 1] = {root + out * s, t, .02f, col};
            }
            gfx::strip(M_FEATHER, fan, 10);
        }
        // Kamm vom Hinterkopf bis zwischen die Schultern, stellt sich beim Angriff auf
        float rise = d.mood == CHARGE || d.mood == BITE ? 1 : .55f;
        for (int row = -1; row <= 1; row += 2) {
            Corner crest[10];
            for (int k = 0; k < 5; ++k) {
                const Ring &q = r[n - 1 - k];
                Vec t = unit(r[n - 1 - (k ? k - 1 : 0)].p - r[n - 2 - k].p), top = cross(right, t);
                float len = (.12f - .012f * k) * s;
                Vec root = q.p + top * (q.h * .92f) + b.l * (row * .012f * s);
                uint32_t col = shade(top, .95f, k & 1 ? 0xa05430 : 0xb86c40);
                crest[k * 2] = {root, k * .24f, .98f, col};
                crest[k * 2 + 1] = {root + (top * rise - t * (1.15f - rise * .4f) + b.l * (row * .18f)) * len, k * .24f, .02f, col};
            }
            gfx::strip(M_FEATHER, crest, 10);
        }
    } else if (detail) {
        // Knochenplatten oder kurze Stacheln entlang des Rückens
        int to = d.species == TYRANT ? 9 : 10, each = near ? 3 : 1;
        float tall = d.species == TYRANT ? .060f : .036f;
        for (int k = 1; k < to; ++k) for (int q = 0; q < each; ++q) {
            float t = (q + .5f) / each, size = tall * s * clamp((k + t) * .30f, .3f, 1);
            Vec dir = unit(r[k + 1].p - r[k].p), top = cross(right, dir), p = mix(r[k].p, r[k + 1].p, t) + top * (mix(r[k].h, r[k + 1].h, t) * .97f);
            Vec tip = p + top * size - dir * (size * .5f);
            float v = .73f * (k + t) / (n - 1);
            Corner a{p - dir * (size * .7f), .02f, v, shade(top, .8f)}, e{p + dir * (size * .7f), .02f, v + .02f, shade(top, .8f)}, z{tip, .10f, v, shade(top, 1.2f)};
            for (int side = -1; side <= 1; side += 2) {
                Vec o = b.l * (side * size * .35f);
                gfx::tri(skin.mat, a, {p + o, .06f, v, shade(b.l * side, .9f)}, z);
                gfx::tri(skin.mat, {p + o, .06f, v, shade(b.l * side, .9f)}, e, z);
            }
        }
    }

    // Beine
    bool four = d.species == LONGNECK;
    float duty = four ? .66f : .52f, stride = (four ? 1.33f : d.species == TYRANT ? 1.53f : 1.7f) * duty * go;
    constexpr uint32_t CLAW = 0x4a4038;
    for (int k = 0; k < (four ? 4 : 2); ++k) {
        int side = k & 1 ? 1 : -1;
        bool front = k > 1;
        float ph = d.phase + (k & 1 ? .5f : 0) + (front ? .25f : 0);
        ph -= floorf(ph);
        float sw = ph < duty ? 0 : (ph - duty) / (1 - duty);
        float x = ph < duty ? stride * (.5f - ph / duty) : stride * (sw - .5f), lift = sinf(sw * PI) * go;
        float baseX = front ? .55f : four ? -.1f : .06f, wide = four ? .2f : d.species == TYRANT ? .14f : .11f;
        Vec root = b.at(baseX * s, side * wide * s, (four ? .82f : .84f) * s);
        Vec foot = b.at((baseX + x) * s, side * (wide + .015f) * s, 0);
        if (d.mood != DEAD) {
            foot.z = world.height(foot.x, foot.y) + (lift * (four ? .14f : .24f)) * s + d.lift * .8f;
        } else {
            foot = foot + b.f * (s * d.dead * (k & 1 ? .25f : -.15f)) + b.u * (.12f * s * d.dead);
            float g = world.height(foot.x, foot.y);
            if (foot.z < g) foot.z = g;
        }
        if (four) {
            Vec ankle = foot + up * (.1f * s), knee = joint(root, ankle, .40f * s, .40f * s, b.f * (front ? -1 : 1));
            Ring leg[] = {{root, .15f * s, .20f * s}, {mix(root, knee, .55f), .128f * s, .15f * s}, {knee, .096f * s, .104f * s}, {mix(knee, ankle, .5f), .082f * s, .088f * s}, {ankle, .078f * s, .082f * s}, {foot + up * (.02f * s), .098f * s, .102f * s}, {foot - up * (.03f * s), .100f * s, .106f * s}};
            smooth(leg, 7, limb, right, skin, .3f, .7f, near);
            if (detail) for (int toe = -1; toe <= 1; ++toe) {
                Vec dir = unit(b.f + b.l * (toe * .62f)), at = foot + dir * (.086f * s);
                spike(at + up * (.040f * s), at + dir * (.036f * s) - up * (.012f * s), dir * (.008f * s), .022f * s, right, 0xa89c84);
            }
            continue;
        }
        float mt = d.species == TYRANT ? .23f : .25f, tip = -.09f - .13f * lift;
        Vec ankle = foot + b.f * (tip * s) + b.u * (mt * s);
        Vec knee = joint(root, ankle, .38f * s, .40f * s, b.f);
        float w = (d.species == TYRANT ? 1.35f : 1) * s;
        Vec calf = unit(ankle - knee), rear = unit(b.f * -1 + calf * dot(b.f, calf));
        Ring leg[] = {{root + b.u * (.03f * s), .075f * w, .14f * w}, {mix(root, knee, .28f) + rear * (.02f * w), .088f * w, .150f * w}, {mix(root, knee, .66f), .070f * w, .108f * w}, {knee, .050f * w, .066f * w},
                      {mix(knee, ankle, .26f) + rear * (.014f * w), .048f * w, .064f * w}, {mix(knee, ankle, .66f), .029f * w, .036f * w}, {ankle, .027f * w, .033f * w}, {mix(ankle, foot, .5f), .021f * w, .024f * w}, {foot + b.u * (.03f * s), .028f * w, .025f * w}};
        smooth(leg, 9, limb, right, skin, .30f, .70f, near);
        if (!detail) continue;
        Skin dark = skin;
        dark.light = .72f;
        for (int toe = -1; toe <= 1; ++toe) {
            Vec dir = unit(b.f + b.l * (toe * .42f));
            bool sickle = d.species == RAPTOR && toe == -side;       // innere Zehe trägt die Sichelkralle
            Vec a = foot + b.u * (.028f * s), m1 = foot + dir * (.07f * w) + b.u * ((sickle ? .075f : .036f) * s), e = foot + dir * (.135f * w) + b.u * ((sickle ? .082f : .018f + lift * .03f) * s);
            Ring bone[] = {{a, .023f * w, .022f * w}, {m1, .018f * w, .018f * w}, {e, .014f * w, .014f * w}};
            loft(bone, 3, near ? 6 : 4, right, dark, .1f, .16f);
            if (sickle) spike(e, e + dir * (.075f * s) - b.u * (.055f * s), dir * (.030f * s) + b.u * (.020f * s), .015f * w, right, CLAW);
            else spike(e, foot + dir * (.195f * w) + b.u * (.003f * s), b.u * (.008f * s), .012f * w, right, CLAW);
        }
        if (near) spike(foot - b.f * (.02f * w) + b.u * (.04f * s), foot - b.f * (.075f * w) + b.u * (.006f * s), {}, .011f * w, right, CLAW);
    }
    if (four || !detail) return;
    // Arme mit Krallen; beim gefiederten Räuber mit Schwungfedern
    for (int side = -1; side <= 1; side += 2) {
        float k = s * (d.species == TYRANT ? .58f : 1), spread = d.lift > 0 || d.mood == CHARGE ? .16f : .03f;
        Vec sh = b.at(.47f * s, side * (d.species == TYRANT ? .155f : .11f) * s, .86f * s), el = sh + (b.f * -.10f + b.u * -.13f + b.l * (side * (.05f + spread * .5f))) * k;
        Vec wr = el + (b.f * .17f + b.u * (-.05f + spread * .4f) + b.l * (side * spread)) * k;
        Ring arm[] = {{sh, .040f * k, .055f * k}, {mix(sh, el, .5f), .032f * k, .040f * k}, {el, .024f * k, .028f * k}, {mix(el, wr, .4f), .023f * k, .026f * k}, {wr, .014f * k, .016f * k}};
        smooth(arm, 5, near ? 8 : 4, right, skin, .55f, .7f, near);
        int fingers = d.species == TYRANT ? 2 : 3;
        Vec fw = unit(wr - el);
        for (int q = 0; q < fingers; ++q) {
            Vec dir = unit(fw + b.l * ((q - (fingers - 1) * .5f) * .34f) - b.u * .15f), e = wr + dir * (.055f * k);
            Ring bone[] = {{wr, .010f * k, .010f * k}, {mix(wr, e, .5f) + b.u * (.006f * k), .009f * k, .009f * k}, {e, .007f * k, .007f * k}};
            loft(bone, 3, 4, right, skin, .6f, .62f);
            spike(e, e + dir * (.026f * k) - b.u * (.030f * k), dir * (.010f * k), .0075f * k, right, CLAW);
        }
        if (d.species != RAPTOR) continue;
        Vec back = b.f * -.40f + b.u * (-.10f + spread * 1.5f) + b.l * (side * (.05f + spread * 1.4f));
        if (casting) gfx::cast(el, .10f * s, el + back * (s * .8f), .06f * s);
        Vec roots[4] = {mix(sh, el, .35f), el, mix(el, wr, .5f), wr};
        for (int row = 0; row < (near ? 2 : 1); ++row) {              // lange Schwingen, darüber kurze Deckfedern
            Corner wing[8];
            Vec off = b.l * (side * (.012f + row * .014f) * s);
            uint32_t col = shade(unit(b.l * side + b.u * .6f), 1.05f, row ? 0xa45c34 : 0xbc8058);
            for (int q = 0; q < 4; ++q) {
                float len = row ? .40f + .04f * q : .62f + .17f * q;
                wing[q * 2] = {roots[q] + off, q / 3.f, .98f, col};
                wing[q * 2 + 1] = {roots[q] + off + back * (s * len), q / 3.f, .02f, col};
            }
            gfx::strip(M_FEATHER, wing, 8);
        }
    }
}

// ------------------------------------------------------------------ Soldaten

namespace {
// Felder der Textur „trooper“
struct Patch { float u0, v0, u1, v1; };
constexpr Patch JACKET{0, 0, .5f, .5f}, TROUSERS{0, .5f, .5f, .75f}, HELMET{0, .75f, .5f, 1}, FACE[2] = {{.5f, 0, 1, .375f}, {.5f, .375f, 1, .75f}},
    BOOT{.5f, .75f, .75f, 1}, HAND{.77f, .77f, .98f, .98f}, WEB{.02f, .385f, .2f, .42f}, CLOTH{.02f, .66f, .10f, .74f};

Skin wear(const Patch &p, float light = 1, uint32_t color = 0xffffff) { return {M_TROOPER, p.u0 + .004f, p.u1 - .004f, light, color}; }

void box(const Frame &b, Vec c, Vec half, const Patch &p, float light = 1, uint32_t color = 0xffffff) {
    const Vec axis[3] = {b.f * half.x, b.l * half.y, b.u * half.z};
    const Vec dir[3] = {b.f, b.l, b.u};
    for (int k = 0; k < 3; ++k) for (int sign = -1; sign <= 1; sign += 2) {
        Vec m = c + axis[k] * float(sign), a = axis[(k + 1) % 3], e = axis[(k + 2) % 3];
        uint32_t col = shade(dir[k] * float(sign), light, color);
        Corner q[4] = {{m - a - e, p.u0, p.v1, col}, {m + a - e, p.u1, p.v1, col}, {m - a + e, p.u0, p.v0, col}, {m + a + e, p.u1, p.v0, col}};
        gfx::strip(M_TROOPER, q, 4);
    }
}

// Handfläche, vier gebeugte Finger und Daumen. `f` zeigt vom Unterarm weg,
// `palm` zur Innenseite, `side` zum Daumen.
void hand(Vec at, Vec f, Vec palm, Vec thumb, float curl, uint32_t color, bool near) {
    Skin skin = wear(HAND, 1.05f, color);
    Ring flesh[] = {{at - f * .035f, .026f, .021f}, {at, .036f, .020f}, {at + f * .045f, .040f, .018f}, {at + f * .062f, .034f, .012f}};
    loft(flesh, 4, near ? 8 : 4, thumb, skin, HAND.v1, HAND.v0);
    if (!near) return;
    for (int k = 0; k < 4; ++k) {
        Vec a = at + f * .055f + thumb * (.030f - k * .020f);
        float l = k == 0 ? .9f : k == 3 ? .78f : 1;
        Vec d1 = f * cosf(curl) + palm * sinf(curl), d2 = f * cosf(curl * 2.1f) + palm * sinf(curl * 2.1f);
        Vec m = a + d1 * (.034f * l), e = m + d2 * (.036f * l);
        Ring bone[] = {{a, .0098f, .0098f}, {m, .0092f, .0094f}, {mix(m, e, .7f), .0080f, .0082f}, {e, .0035f, .0035f}};
        loft(bone, 4, 5, thumb, skin, HAND.v1, HAND.v0);
    }
    Vec a = at + thumb * .030f, m = a + unit(thumb * .8f + f * .7f + palm * .3f) * .034f, e = m + unit(f + palm * .6f) * .030f;
    Ring bone[] = {{a - f * .012f, .013f, .013f}, {m, .0108f, .0108f}, {e, .0050f, .0050f}};
    loft(bone, 3, 5, palm, skin, HAND.v1, HAND.v0);
}
// Maße und Haltung, die alle Teile eines Soldaten brauchen. In kleine
// Funktionen geteilt: an einer großen bricht GCC 15.2 für SH-4 intern ab.
struct Man {
    Frame b;
    Vec right;
    float hip, lean, sway, br, time;
    int sides, limb;
    bool near, detail, sitting;
    uint32_t tone;
    Vec torso(float t, float z) const { return b.at(lean * t, sway * t, hip + z); }
};

__attribute__((noinline)) void soldierHead(const Man &m, Trooper who) {
    const auto &[b, right, hip, lean, sway, br, time, sides, limb, near, detail, sitting, tone] = m;
    (void)right; (void)hip; (void)lean; (void)sway; (void)br; (void)time; (void)sides; (void)limb; (void)near; (void)detail; (void)sitting; (void)tone;
    // Kopf: Mitte der Textur liegt vorn
    float look = sinf(time * .45f) * .22f, nod = sitting ? .12f + .05f * sinf(time * .8f) : .03f * sinf(time * .7f);
    Vec hl = b.l * cosf(look) - b.f * sinf(look), h0 = b.f * cosf(look) + b.l * sinf(look);
    Vec hf = h0 * cosf(nod) - b.u * sinf(nod), hu = b.u * cosf(nod) + h0 * sinf(nod), h = m.torso(1, .60f + br) + b.f * .015f;
    auto on = [&](float x, float y, float z) { return h + hf * x + hl * y + hu * z; };
    Ring head[] = {{on(-.012f, 0, -.075f), .054f, .058f}, {on(-.004f, 0, -.030f), .054f, .066f}, {on(.014f, 0, .000f), .050f, .080f}, {on(.012f, 0, .040f), .064f, .090f}, {on(.008f, 0, .080f), .073f, .094f}, {on(.004f, 0, .120f), .076f, .096f}, {on(.0f, 0, .160f), .075f, .096f}, {on(-.004f, 0, .200f), .066f, .086f}};
    const Patch &face = FACE[who];
    loft(head, 8, sides, hl * -1, wear(face, 1.08f), face.v1 - .004f, face.v0 + .004f);
    float uc = (face.u0 + face.u1) / 2;
    auto skinAt = [&](float dx, float t) { return Vec{uc + dx, mix(face.v1, face.v0, t), 0}; };
    if (detail) {
        // Nase
        Vec bridge = on(.100f, 0, .112f), tip = on(.126f, 0, .068f), under = on(.100f, 0, .056f);
        Vec t0 = skinAt(0, .68f), t1 = skinAt(0, .56f), t2 = skinAt(.02f, .60f);
        for (int side = -1; side <= 1; side += 2) {
            Vec wing = on(.096f, side * .019f, .062f);
            gfx::tri(M_TROOPER, {bridge, t0.x, t0.y, shade(hf, 1.05f)}, {tip, t1.x, t1.y, shade(hf, 1.12f)}, {wing, t2.x, t2.y, shade(unit(hl * side + hf), .95f)});
            gfx::tri(M_TROOPER, {tip, t1.x, t1.y, shade(hf)}, {under, t2.x, t2.y, shade(hu * -1, .7f)}, {wing, t2.x, t2.y, shade(hl * side, .8f)});
            // Ohr und Kinnriemen
            Ring ear[] = {{on(-.012f, side * .078f, .062f), .006f, .012f}, {on(-.018f, side * .086f, .088f), .008f, .019f}, {on(-.014f, side * .080f, .116f), .005f, .013f}};
            loft(ear, 3, near ? 6 : 4, hl * -1, wear(HAND, 1, tone), HAND.v0, HAND.v1);
            Vec st[4] = {on(.026f, side * .086f, .164f), on(.034f, side * .076f, .060f), on(.050f, side * .056f, .010f), on(.060f, 0, -.014f)};
            Corner strap[8];
            for (int k = 0; k < 4; ++k) for (int q = 0; q < 2; ++q)
                strap[k * 2 + q] = {st[k] + hf * (q ? .012f : 0), q ? WEB.u1 : WEB.u0, mix(WEB.v0, WEB.v1, k / 3.f), shade(unit(hl * side + hf), .75f)};
            gfx::strip(M_TROOPER, strap, 8);
        }
    }
    // Helm mit Rand
    Ring helmet[] = {{on(-.008f, 0, .160f), .104f, .118f}, {on(-.008f, 0, .154f), .118f, .138f}, {on(-.010f, 0, .178f), .116f, .134f}, {on(-.012f, 0, .216f), .109f, .125f}, {on(-.013f, 0, .252f), .087f, .101f}, {on(-.013f, 0, .275f), .051f, .060f}, {on(-.013f, 0, .283f), .003f, .003f}};
    smooth(helmet, 7, sides, hl * -1, wear(HELMET, .95f), HELMET.v1 - .004f, HELMET.v0 + .004f, near);
}

__attribute__((noinline)) void soldierGear(const Man &m) {
    const auto &[b, right, hip, lean, sway, br, time, sides, limb, near, detail, sitting, tone] = m;
    (void)right; (void)hip; (void)lean; (void)sway; (void)br; (void)time; (void)sides; (void)limb; (void)near; (void)detail; (void)sitting; (void)tone;
// Ausrüstung am Koppel und auf dem Rücken
    for (int side = -1; side <= 1; side += 2) {
        box(b, b.at(.120f + lean * .15f, side * .085f, hip + .045f), {.026f, .036f, .050f}, WEB, .95f);
        box(b, b.at(.128f + lean * .17f, side * .085f, hip + .080f), {.030f, .040f, .018f}, WEB, 1.15f);
    }
    Ring canteen[] = {{b.at(-.055f, -.165f, hip - .055f), .030f, .045f}, {b.at(-.055f, -.172f, hip - .01f), .036f, .055f}, {b.at(-.055f, -.168f, hip + .055f), .032f, .048f}, {b.at(-.055f, -.165f, hip + .085f), .014f, .016f}};
    loft(canteen, 4, limb, right, wear(CLOTH, .9f), CLOTH.v1, CLOTH.v0);
    if (!sitting) {
        box(b, b.at(-.175f, sway * .6f, hip + .30f), {.075f, .150f, .170f}, CLOTH, .95f);
        box(b, b.at(-.180f, sway * .6f, hip + .455f), {.088f, .160f, .028f}, WEB, 1.05f);
        box(b, b.at(-.262f, sway * .6f, hip + .23f), {.028f, .090f, .070f}, CLOTH, 1.1f);
        Ring roll[] = {{b.at(-.175f, -.19f, hip + .525f), .052f, .052f}, {b.at(-.175f, .19f, hip + .525f), .052f, .052f}};
        loft(roll, 2, limb, b.f, wear(CLOTH, 1, 0xd8d0b0), CLOTH.v0, CLOTH.v1);
    }
}

__attribute__((noinline)) void soldierRadio(const Man &m) {
    const auto &[b, right, hip, lean, sway, br, time, sides, limb, near, detail, sitting, tone] = m;
    (void)right; (void)hip; (void)lean; (void)sway; (void)br; (void)time; (void)sides; (void)limb; (void)near; (void)detail; (void)sitting; (void)tone;
    // Funkgerät neben ihm, mit Antenne und Hörer
    box(b, b.at(-.02f, -.46f, .20f), {.075f, .150f, .200f}, CLOTH, .9f);
    box(b, b.at(-.02f, -.46f, .415f), {.070f, .145f, .016f}, WEB, .8f);
    for (int k = 0; k < 3; ++k) {
        Vec p = b.at(-.02f + (k & 1) * .03f, -.38f - k * .06f, .43f);
        Ring knob[] = {{p, .014f, .014f}, {p + b.u * .022f, .013f, .013f}, {p + b.u * .024f, .002f, .002f}};
        loft(knob, 3, limb, right, {M_PLAIN, 0, 1, 1, 0x303028}, 0, 1);
    }
    Vec foot = b.at(-.06f, -.56f, .43f), sw = b.l * (.05f * sinf(time * 1.9f));
    Ring antenna[] = {{foot, .007f, .007f}, {foot + b.u * .55f + sw * .3f, .004f, .004f}, {foot + b.u * 1.1f + sw, .002f, .002f}};
    loft(antenna, 3, 4, right, {M_PLAIN, 0, 1, 1, 0x4a4c40}, 0, 1);
}

__attribute__((noinline)) void soldierLeg(const Man &m, int k) {
    const auto &[b, right, hip, lean, sway, br, time, sides, limb, near, detail, sitting, tone] = m;
    (void)right; (void)hip; (void)lean; (void)sway; (void)br; (void)time; (void)sides; (void)limb; (void)near; (void)detail; (void)sitting; (void)tone;
    // Beine mit Kniefalten, in die Stiefel gesteckt
    Vec root = b.at(0, k * .085f, hip), foot = sitting ? b.at(k > 0 ? .86f : .55f, k * .14f, .07f) : b.at(k * .06f, k * .12f, .07f);
    Vec knee = joint(root, foot, .45f, .44f, sitting ? b.u : b.f), toe = unit(b.f + b.l * (k * .25f));
    Vec boot = foot + (knee - foot) * .42f;
    Ring leg[] = {{root, .086f, .100f}, {mix(root, knee, .4f), .080f, .090f}, {mix(root, knee, .85f), .062f, .068f}, {knee, .062f, .070f}, {mix(knee, boot, .45f), .061f, .070f}, {mix(knee, boot, .9f), .064f, .070f}, {boot, .048f, .052f}};
    smooth(leg, 7, limb, right, wear(TROUSERS), TROUSERS.v0 + .004f, TROUSERS.v1 - .004f, near);
    Ring shaft[] = {{boot, .048f, .052f}, {mix(boot, foot, .6f), .042f, .047f}, {foot + b.u * .01f, .044f, .056f}, {foot + toe * .06f - b.u * .020f, .046f, .046f}, {foot + toe * .13f - b.u * .032f, .048f, .036f}, {foot + toe * .185f - b.u * .040f, .040f, .027f}, {foot + toe * .205f - b.u * .046f, .012f, .012f}};
    smooth(shaft, 7, limb, right, wear(BOOT, 1.1f), BOOT.v0 + .004f, BOOT.v1 - .01f, near);
    if (detail) box({foot, toe, unit(cross(b.u, toe)), b.u}, foot + toe * .065f - b.u * .062f, {.125f, .046f, .010f}, BOOT, .45f);
    if (sitting && k > 0) {            // Verband am verletzten Bein
        Ring wrap[] = {{mix(root, knee, .42f), .086f, .096f}, {mix(root, knee, .56f), .083f, .092f}, {mix(root, knee, .72f), .076f, .084f}};
        loft(wrap, 3, limb, right, {M_PLAIN, 0, 1, 1.05f, 0xd8d0bc}, 0, 1);
        Vec p = mix(root, knee, .57f) + b.u * .097f, a = unit(knee - root);
        gfx::tri(M_PLAIN, {p - a * .03f, 0, 0, 0xff7c201c}, {p + a * .035f, 0, 0, 0xff7c201c}, {p + b.l * .030f, 0, 0, 0xff902c24});
        gfx::tri(M_PLAIN, {p - a * .03f, 0, 0, 0xff7c201c}, {p + a * .035f, 0, 0, 0xff7c201c}, {p - b.l * .026f, 0, 0, 0xff902c24});
    }
}

__attribute__((noinline)) void soldierArm(const Man &m, int k) {
    const auto &[b, right, hip, lean, sway, br, time, sides, limb, near, detail, sitting, tone] = m;
    (void)right; (void)hip; (void)lean; (void)sway; (void)br; (void)time; (void)sides; (void)limb; (void)near; (void)detail; (void)sitting; (void)tone;
    Vec root = b.at(0, k * .085f, hip), foot = sitting ? b.at(k > 0 ? .86f : .55f, k * .14f, .07f) : b.at(k * .06f, k * .12f, .07f);
    Vec knee = joint(root, foot, .45f, .44f, sitting ? b.u : b.f);
    // Arme mit hochgekrempelten Ärmeln
    Vec sh = m.torso(.95f, .465f + br) + b.l * (k * .185f), palm = b.l * float(-k), to;
    if (sitting) to = k > 0 ? mix(root, knee, .52f) + b.u * .125f : b.at(.16f, -.32f, .06f);
    else to = k > 0 ? b.at(.40f, .06f, 1.13f + br) : b.at(.17f, -.15f, 1.06f + br);
    Vec el = joint(sh, to, .29f, .27f, b.l * (k * .8f) - b.u * 1.1f - b.f * .3f), fw = unit(to - el), cuff = mix(el, to, .16f);
    Ring sleeve[] = {{sh + b.l * (k * -.035f) + b.u * .022f, .050f, .054f}, {sh, .066f, .070f}, {mix(sh, el, .4f), .056f, .060f}, {mix(sh, el, .85f), .049f, .052f}, {cuff, .047f, .049f}};
    smooth(sleeve, 5, limb, right, wear({.02f, .52f, .48f, .74f}), .52f, .74f, near);
    Ring roll[] = {{cuff - fw * .022f, .050f, .052f}, {cuff + fw * .012f, .052f, .054f}, {cuff + fw * .014f, .040f, .042f}};
    loft(roll, 3, limb, right, wear(CLOTH, 1.1f), CLOTH.v0, CLOTH.v1);
    Ring fore[] = {{cuff, .038f, .040f}, {mix(cuff, to, .35f), .038f, .040f}, {mix(cuff, to, .9f), .026f, .029f}};
    loft(fore, 3, limb, right, wear(HAND, 1.05f, tone), HAND.v0, HAND.v1);
    if (sitting) palm = b.u * -1;
    else if (k > 0) palm = b.u;
    Vec thumb = unit(cross(palm, fw)) * float(sitting || k > 0 ? -k : k);
    if (!sitting && k < 0) thumb = b.u;
    thumb = unit(thumb - fw * dot(thumb, fw));
    hand(to, fw, unit(palm - fw * dot(palm, fw)), thumb, sitting ? .28f : .85f, tone, near);
}

}  // namespace

void drawSoldier(Vec at, float yaw, Trooper who, float time) {
    if (!gfx::visible(at + Vec{0, 0, .9f}, 1.4f) || gfx::hidden(at, 1, 2.2f)) return;
    float far = length(at - gfx::camera);
    bool near = far < 6, detail = far < 18, sitting = who == RUIZ;
    int sides = near ? 12 : detail ? 8 : 4, limb = near ? 8 : detail ? 6 : 4;
    float c = cosf(yaw), s = sinf(yaw), br = sinf(time * (sitting ? 2.6f : 1.7f)) * .008f, sway = sitting ? 0 : sinf(time * .6f) * .012f;
    uint32_t tone = sitting ? 0xd0b0a0 : 0xffffff;
    Frame b{at, {c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    Vec right = b.l * -1;
    ambient = gfx::lightAt(at);
    ahead = gfx::inFront(at + Vec{0, 0, .9f}, 1.5f);
    static const char ids[8] = {};
    int state = gfx::castBegin(&ids[int(who) & 7], at);
    casting = state == 1;
    if (!state) shadow(at, b.f, b.l, sitting ? .8f : .45f, .45f);
    struct Finish { ~Finish() { if (casting) gfx::castEnd(); casting = false; ambient = 1; } } finish;

    // Rumpf: Hüfte, Taille, Brust, Schultern
    float hip = sitting ? .16f : .93f, lean = sitting ? -.17f : .02f;
    const Man m{b, right, hip, lean, sway, br, time, sides, limb, near, detail, sitting, tone};
    auto torso = [&](float t, float z) { return m.torso(t, z); };
    Ring trunk[] = {{torso(0, -.07f), .150f, .108f}, {torso(.1f, .02f), .158f, .114f}, {torso(.3f, .13f), .150f, .108f}, {torso(.55f, .27f + br), .176f, .124f + br}, {torso(.8f, .40f + br), .196f, .124f + br}, {torso(.95f, .49f + br), .178f, .098f}, {torso(1, .545f + br), .095f, .070f}, {torso(1, .575f + br), .064f, .062f}};
    smooth(trunk, 8, sides, right, wear(JACKET), JACKET.v1 - .01f, JACKET.v0 + .004f, near);

    soldierHead(m, who);

    if (detail) soldierGear(m);
    if (sitting) soldierRadio(m);
    for (int k = -1; k <= 1; k += 2) { soldierLeg(m, k); soldierArm(m, k); }
    if (!sitting && detail) {
        Vec grip = b.at(.20f, -.11f, 1.06f + br), guard = b.at(.44f, .10f, 1.17f + br), f = unit(guard - grip);
        if (casting) gfx::cast(grip - f * .3f, .04f, grip + f * .85f, .02f);
        gfx::weapon(grip + b.u * .085f, f, b.u);
    }
}
