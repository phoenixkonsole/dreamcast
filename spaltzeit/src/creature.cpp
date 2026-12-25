// Dinosaurier und Soldaten: Ringe entlang einer Wirbelsäule, jedes Bild neu
// gestellt. Beine laufen über Fußpunkte auf dem Boden (inverse Kinematik),
// es gibt keine gespeicherten Animationen.
#include "render.h"

namespace {
constexpr Vec SUN{-.5494f, -.3496f, .7592f};

uint32_t shade(Vec n, float k = 1, uint32_t base = 0xffffff) {
    float l = (.46f + .12f * n.z + .62f * fmaxf(dot(n, SUN), 0)) * k;
    if (l > 1) l = 1;
    uint32_t s = uint32_t(l * 256);
    return 0xff000000 | ((((base & 0xff00ff) * s) >> 8) & 0xff00ff) | ((((base & 0xff00) * s) >> 8) & 0xff00);
}

struct Frame {                          // Körper im Raum: x vorn, y links, z oben
    Vec o, f, l, u;
    Vec at(float x, float y, float z) const { return o + f * x + l * y + u * z; }
};

struct Ring { Vec p; float w, h; };

struct Skin { Mat mat; float u0 = 0, u1 = 1, light = 1; uint32_t color = 0xffffff; };

void loft(const Ring *r, int n, int sides, Vec right, const Skin &s, float v0, float v1) {
    static const float C8[] = {1, .7071f, 0, -.7071f, -1, -.7071f, 0, .7071f, 1}, S8[] = {0, .7071f, 1, .7071f, 0, -.7071f, -1, -.7071f, 0};
    static const float C6[] = {1, .5f, -.5f, -1, -.5f, .5f, 1}, S6[] = {0, .866f, .866f, 0, -.866f, -.866f, 0};
    static const float C4[] = {1, 0, -1, 0, 1}, S4[] = {0, 1, 0, -1, 0};
    const float *co = sides == 8 ? C8 : sides == 6 ? C6 : C4, *si = sides == 8 ? S8 : sides == 6 ? S6 : S4;
    Corner rows[2][9];
    for (int k = 0; k < n; ++k) {
        Vec t = unit(r[k + 1 < n ? k + 1 : k].p - r[k ? k - 1 : 0].p);
        Vec side = unit(right - t * dot(right, t)), up = cross(side, t);
        Corner *row = rows[k & 1];
        float iw = 1 / (r[k].w + .004f), ih = 1 / (r[k].h + .004f);
        for (int q = 0; q <= sides; ++q) {
            Vec nn = unit(side * (si[q] * iw) + up * (co[q] * ih));
            row[q] = {r[k].p + side * (si[q] * r[k].w) + up * (co[q] * r[k].h),
                      mix(s.u0, s.u1, float(q) / sides), mix(v0, v1, float(k) / (n - 1)), shade(nn, s.light, s.color)};
        }
        if (k) {
            Corner z[18];
            for (int q = 0; q <= sides; ++q) { z[q * 2] = rows[!(k & 1)][q]; z[q * 2 + 1] = row[q]; }
            gfx::strip(s.mat, z, 2 * sides + 2);
        }
    }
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
constexpr Spine RAPTOR_BODY[] = {{-1.62f, 1.02f, .13f, .008f}, {-1.36f, .99f, .12f, .02f}, {-1.0f, .94f, .05f, .05f}, {-.62f, .90f, .075f, .085f},
    {-.28f, .88f, .115f, .15f}, {.0f, .86f, .15f, .205f}, {.26f, .87f, .155f, .215f}, {.48f, .94f, .13f, .18f}, {.62f, 1.06f, .085f, .115f}, {.71f, 1.2f, .065f, .08f}, {.80f, 1.31f, .06f, .07f}};
constexpr Spine TYRANT_BODY[] = {{-1.65f, .93f, .015f, .02f}, {-1.3f, .93f, .04f, .05f}, {-.95f, .92f, .07f, .09f}, {-.6f, .90f, .105f, .135f},
    {-.28f, .88f, .15f, .2f}, {.0f, .86f, .185f, .255f}, {.26f, .86f, .2f, .27f}, {.48f, .93f, .165f, .235f}, {.63f, 1.04f, .125f, .175f}, {.74f, 1.16f, .11f, .145f}, {.83f, 1.24f, .1f, .12f}};
constexpr Spine LONGNECK_BODY[] = {{-3.0f, .52f, .01f, .01f}, {-2.3f, .62f, .025f, .03f}, {-1.6f, .78f, .06f, .07f}, {-1.0f, .90f, .12f, .14f}, {-.5f, .97f, .22f, .27f},
    {-.05f, .98f, .31f, .39f}, {.42f, 1.0f, .32f, .40f}, {.82f, 1.10f, .22f, .29f}, {1.12f, 1.36f, .125f, .16f}, {1.42f, 1.78f, .085f, .1f}, {1.72f, 2.2f, .065f, .075f}, {1.98f, 2.48f, .055f, .06f}};

void quad(Vec c, Vec a, Vec b, uint32_t color) {
    Corner q[4] = {{c - a, 0, 0, color}, {c + b, 0, 0, color}, {c - b, 0, 0, color}, {c + a, 0, 0, color}};
    gfx::strip(M_PLAIN, q, 4);
}

void eyes(Vec head, Vec f, Vec l, Vec u, float s, float back, float wide, float high, uint32_t color) {
    for (int side = -1; side <= 1; side += 2) {
        Vec c = head + f * (back * s) + l * (side * wide * s) + u * (high * s);
        Vec a = f * (.024f * s), b = u * (.018f * s), out = l * (side * .004f * s);
        quad(c, a, b, color);
        c = c + out; a = a * .4f; b = b * .9f;
        quad(c, a, b, 0xff080604);
    }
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
}

void drawDino(const Dino &d, float time) {
    float s = d.scale * (d.species == RAPTOR ? 1 : d.species == TYRANT ? 3.4f : 4.2f);
    if (!gfx::visible(d.pos + Vec{0, 0, s}, s * (d.species == LONGNECK ? 3 : 1.9f))) return;
    float far = length(d.pos - gfx::camera) / s;
    int sides = far < 11 ? 8 : far < 26 ? 6 : 4;
    bool detail = far < 20;
    Skin skin{d.species == RAPTOR ? M_RAPTOR : d.species == TYRANT ? M_TYRANT : M_LONGNECK};
    const Spine *body = d.species == RAPTOR ? RAPTOR_BODY : d.species == TYRANT ? TYRANT_BODY : LONGNECK_BODY;
    int n = d.species == LONGNECK ? 12 : 11, hip = 5, chest = 7;

    float roll = d.dead * d.dead * 1.45f, c = cosf(d.yaw), si = sinf(d.yaw);
    float go = clamp(d.speed / (d.species == RAPTOR ? 3.f : 1.f), 0, 1), beat = d.phase * 2 * PI;
    float bounce = sinf(beat * 2) * (d.species == LONGNECK ? .008f : .028f) * go;
    float breath = sinf(time * 2.1f + d.orbit * 2) * .012f;
    Frame b;
    b.f = {c, si, 0};
    Vec left{-si, c, 0}, up{0, 0, 1};
    b.l = left * cosf(roll) + up * sinf(roll);
    b.u = up * cosf(roll) - left * sinf(roll);
    float sink = d.dead * d.dead * (d.species == LONGNECK ? .5f : .06f);
    b.o = d.pos + up * (d.lift + s * (bounce + sink * .3f)) + left * (roll * -.1f * s);
    shadow(d.pos, b.f, left, s * 1.15f, s * .42f);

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
    loft(r, n, sides, b.l * -1, skin, 0, .86f);

    // Kopf: Oberkiefer und Unterkiefer
    Vec h = r[n - 1].p;
    float hs = s * (d.species == TYRANT ? 1.75f : d.species == LONGNECK ? .62f : 1.05f);
    Vec hd = unit(hf - b.u * (d.species == LONGNECK ? .42f : .16f)), hu = cross(hl * -1, hd);
    auto on = [&](float x, float z) { return h + hd * (x * hs) + hu * (z * hs); };
    Ring top[] = {{on(-.04f, .0f), .058f * hs, .062f * hs}, {on(.05f, .028f), .075f * hs, .062f * hs}, {on(.15f, .024f), .058f * hs, .048f * hs}, {on(.26f, .012f), .038f * hs, .034f * hs}, {on(.34f, .0f), .018f * hs, .014f * hs}};
    loft(top, 5, sides == 8 ? 6 : 4, hl * -1, skin, .86f, 1);
    float ja = d.jaw * .8f + (d.species == LONGNECK ? .06f + .05f * sinf(time * 3) : 0);
    Vec jd = hd * cosf(ja) - hu * sinf(ja), ju = hu * cosf(ja) + hd * sinf(ja), jo = on(.02f, -.034f);
    auto low = [&](float x, float z) { return jo + jd * (x * hs) + ju * (z * hs); };
    Skin jaw = skin;
    jaw.u0 = .25f; jaw.u1 = .75f; jaw.light = .9f;
    Ring bottom[] = {{low(0, 0), .05f * hs, .024f * hs}, {low(.14f, -.004f), .04f * hs, .018f * hs}, {low(.29f, .004f), .014f * hs, .009f * hs}};
    loft(bottom, 3, 4, hl * -1, jaw, .5f, .6f);
    if (detail) {
        eyes(h + hu * (.012f * hs), hd, hl, hu, hs, .085f, .068f, .045f, d.dead > .5f ? 0xff403828 : d.species == LONGNECK ? 0xff3a2c18 : 0xfff0b020);
        if (d.species != LONGNECK && d.jaw > .05f) for (int side = -1; side <= 1; side += 2) for (int k = 0; k < 6; ++k) {
            float x = .11f + k * .036f, w = .05f - k * .0055f;
            Vec a = on(x, -.012f) + hl * (side * w * hs), e = a + hd * (.022f * hs), t = a + hd * (.008f * hs) - hu * (.03f * hs);
            gfx::tri(M_PLAIN, {a, 0, 0, 0xffe8dcc0}, {e, 0, 0, 0xffe8dcc0}, {t, 0, 0, 0xffb8a888});
        }
        if (d.species == TYRANT) for (int side = -1; side <= 1; side += 2) {      // Knochenkamm über den Augen
            Ring horn[] = {{on(.03f, .085f) + hl * (side * .045f * hs), .016f * hs, .02f * hs}, {on(.12f, .08f) + hl * (side * .045f * hs), .012f * hs, .018f * hs}, {on(.18f, .06f) + hl * (side * .038f * hs), .003f * hs, .004f * hs}};
            loft(horn, 3, 4, hl * -1, skin, .9f, .95f);
        }
    }

    // Beine
    bool four = d.species == LONGNECK;
    float duty = four ? .66f : .52f, stride = (four ? 1.33f : d.species == TYRANT ? 1.53f : 1.7f) * duty * go;
    for (int k = 0; k < (four ? 4 : 2); ++k) {
        int side = k & 1 ? 1 : -1;
        bool front = k > 1;
        float ph = d.phase + (k & 1 ? .5f : 0) + (front ? .25f : 0);
        ph -= floorf(ph);
        float sw = ph < duty ? 0 : (ph - duty) / (1 - duty);
        float x = ph < duty ? stride * (.5f - ph / duty) : stride * (sw - .5f), lift = sinf(sw * PI) * go;
        float baseX = front ? .55f : four ? -.1f : .06f, wide = four ? .2f : d.species == TYRANT ? .14f : .115f;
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
            Ring leg[] = {{root, .15f * s, .19f * s}, {mix(root, knee, .6f), .125f * s, .14f * s}, {knee, .095f * s, .1f * s}, {ankle, .075f * s, .08f * s}, {foot - up * (.03f * s), .095f * s, .1f * s}};
            loft(leg, 5, sides > 6 ? 6 : 4, b.l * -1, skin, .3f, .7f);
            continue;
        }
        float mt = d.species == TYRANT ? .23f : .25f, tip = -.09f - .13f * lift;
        Vec ankle = foot + b.f * (tip * s) + b.u * (mt * s);
        Vec knee = joint(root, ankle, .38f * s, .40f * s, b.f);
        float w = d.species == TYRANT ? 1.35f : 1;
        Ring leg[] = {{root, .085f * w * s, .15f * w * s}, {mix(root, knee, .55f), .075f * w * s, .12f * w * s}, {knee, .05f * w * s, .065f * w * s}, {mix(knee, ankle, .45f), .042f * w * s, .052f * w * s}, {ankle, .024f * w * s, .03f * w * s}, {foot + b.u * (.03f * s), .026f * w * s, .024f * w * s}};
        loft(leg, 6, sides > 6 ? 6 : 4, b.l * -1, skin, .32f, .72f);
        if (detail) for (int toe = -1; toe <= 1; ++toe) {
            Vec dir = unit(b.f + b.l * (toe * .42f));
            Ring claw[] = {{foot + b.u * (.028f * s), .024f * w * s, .022f * s}, {foot + dir * (.11f * w * s) + b.u * ((.018f + lift * .03f) * s), .017f * w * s, .015f * s}, {foot + dir * (.19f * w * s) + b.u * (.004f * s), .002f * s, .002f * s}};
            Skin dark = skin;
            dark.light = .62f;
            loft(claw, 3, 4, b.l * -1, dark, .1f, .14f);
        }
    }
    if (four || !detail) return;
    // Arme; beim gefiederten Räuber mit Schwungfedern
    for (int side = -1; side <= 1; side += 2) {
        float k = d.species == TYRANT ? .55f : 1, spread = d.lift > 0 || d.mood == CHARGE ? .16f : .03f;
        Vec sh = b.at(.47f * s, side * .115f * s, .86f * s), el = sh + (b.f * -.10f + b.u * -.13f + b.l * (side * (.05f + spread * .5f))) * (s * k);
        Vec wr = el + (b.f * .17f + b.u * (-.05f + spread * .4f) + b.l * (side * spread)) * (s * k);
        Ring arm[] = {{sh, .034f * s * k, .045f * s * k}, {el, .023f * s * k, .027f * s * k}, {wr, .012f * s * k, .014f * s * k}, {wr + (b.f * .07f - b.u * .03f) * (s * k), .003f * s, .003f * s}};
        loft(arm, 4, 4, b.l * -1, skin, .55f, .7f);
        if (d.species == RAPTOR) {
            Vec back = b.f * -.30f + b.u * (-.02f + spread) + b.l * (side * (.05f + spread));
            Corner wing[] = {{sh, .1f, .3f, 0xffd0c8c0}, {sh + back * (s * .55f), .1f, .5f, 0xff907868}, {el, .1f, .34f, 0xffe8e0d8}, {el + back * s, .1f, .62f, 0xff786050}, {wr, .1f, .4f, 0xfff0e8e0}, {wr + back * (s * .95f), .1f, .7f, 0xff685040}};
            gfx::strip(M_RAPTOR, wing, 6);
        }
    }
}

void drawSoldier(Vec at, float yaw, bool sitting, float time) {
    if (!gfx::visible(at + Vec{0, 0, .9f}, 1.4f)) return;
    int sides = length(at - gfx::camera) < 14 ? 8 : 4;
    float c = cosf(yaw), s = sinf(yaw), br = sinf(time * 1.7f) * .008f;
    Frame b{at, {c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    Vec right = b.l * -1;
    shadow(at, b.f, b.l, sitting ? .8f : .45f, .45f);
    Skin cloth{M_SOLDIER, .04f, .46f}, skin{M_SOLDIER, .54f, .96f}, boot{M_SOLDIER, .04f, .46f, .45f}, hat{M_SOLDIER, .04f, .46f, .85f};
    float hip = sitting ? .16f : .93f, lean = sitting ? -.16f : .02f;
    Ring torso[] = {{b.at(0, 0, hip - .06f), .15f, .10f}, {b.at(lean * .3f, 0, hip + .12f), .155f, .105f}, {b.at(lean * .7f, 0, hip + .34f + br), .19f, .125f}, {b.at(lean, 0, hip + .50f + br), .175f, .10f}, {b.at(lean, 0, hip + .56f + br), .065f, .06f}};
    loft(torso, 5, sides, right, cloth, 0, .8f);
    float hz = hip + .60f + br, look = sinf(time * .45f) * .3f;
    Vec hf = b.f * cosf(look) + b.l * sinf(look), hl = b.l * cosf(look) - b.f * sinf(look), h = b.at(lean + .015f, 0, hz);
    Ring head[] = {{h - b.u * .06f, .055f, .055f}, {h + b.u * .02f + hf * .012f, .062f, .078f}, {h + b.u * .1f + hf * .01f, .076f, .094f}, {h + b.u * .19f, .07f, .088f}};
    loft(head, 4, sides, hl * -1, skin, 0, .5f);
    Ring helmet[] = {{h + b.u * .125f, .118f, .138f}, {h + b.u * .19f, .112f, .13f}, {h + b.u * .25f, .08f, .095f}, {h + b.u * .275f, .01f, .01f}};
    loft(helmet, 4, sides, hl * -1, hat, 0, .4f);
    for (int k = -1; k <= 1; k += 2) {
        Vec root = b.at(0, k * .085f, hip), foot = sitting ? b.at(k > 0 ? .86f : .55f, k * .14f, .07f) : b.at(k * .06f, k * .12f, .07f);
        Vec knee = joint(root, foot, .45f, .44f, sitting ? b.u : b.f);
        Ring leg[] = {{root, .085f, .09f}, {knee, .06f, .065f}, {foot + (knee - foot) * .2f, .045f, .05f}};
        loft(leg, 3, sides > 4 ? 6 : 4, right, cloth, 0, 1);
        Ring shoe[] = {{foot + (knee - foot) * .25f, .05f, .055f}, {foot, .052f, .06f}, {foot + b.f * .1f - b.u * .03f, .045f, .035f}, {foot + b.f * .19f - b.u * .045f, .02f, .015f}};
        loft(shoe, 4, 4, right, boot, 0, .3f);
        Vec sh = b.at(lean, k * .19f, hip + .47f + br), hand = sitting ? b.at(.34f, k * .16f, .26f) : b.at(.30f, k * .07f, 1.08f + k * .06f + br);
        Vec el = joint(sh, hand, .28f, .26f, b.l * (k * .8f) - b.u);
        Ring arm[] = {{sh, .06f, .062f}, {el, .045f, .047f}, {mix(el, hand, .8f), .036f, .037f}};
        loft(arm, 3, sides > 4 ? 6 : 4, right, cloth, 0, .6f);
        Ring fist[] = {{mix(el, hand, .78f), .03f, .032f}, {hand, .038f, .042f}, {hand + unit(hand - el) * .06f, .015f, .02f}};
        loft(fist, 3, 4, right, skin, 0, .2f);
    }
}
