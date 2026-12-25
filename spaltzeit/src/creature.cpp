// Dinosaurier und Soldaten: Netze aus art/*.skn an einem Skelett, das jedes
// Bild neu gestellt wird. Rücken, Hals und Schwanz drehen sich Knochen für
// Knochen, Beine und Arme laufen auf Zielpunkte zu (inverse Kinematik).
// Gespeicherte Animationen gibt es nicht.
#include "render.h"

using gfx::Bind;
using gfx::Pose;

namespace {
constexpr int BONES = 25;

struct Frame {                          // gedrehter Körperteil: x vorn, y links, z oben
    Vec o, f, l, u;
    Vec turn(Vec v) const { return f * v.x + l * v.y + u * v.z; }
    Vec at(Vec v) const { return o + turn(v); }
};

Frame bend(const Frame &a, float yaw, float pitch) {
    float c = cosf(yaw), s = sinf(yaw), k = cosf(pitch), q = sinf(pitch);
    Vec f = a.f * c + a.l * s;
    return {a.o, f * k + a.u * q, a.l * c - a.f * s, a.u * k - f * q};
}

Frame roll(const Frame &a, float r) {
    float c = cosf(r), s = sinf(r);
    return {a.o, a.f, a.l * c + a.u * s, a.u * c - a.l * s};
}

struct Skeleton {
    const Bind *bind;
    int n;
    float s;                            // Meter je Einheit des Netzes
    Pose pose[BONES];

    Skeleton(gfx::Model m, float scale) : s(scale) { bind = gfx::skeleton(m, n); }

    Vec bone(int k) const { return bind[k].tail - bind[k].head; }
    // Knochen k starr am Rahmen, der an seinem Anfang liegt
    void set(int k, const Frame &a) {
        Vec x = unit(bone(k));
        Pose &p = pose[k];
        p.o = a.o;
        p.x = a.turn(x) * s;
        p.z = a.turn(bind[k].up) * s;
        p.y = cross(p.z, p.x) * (1 / s);
    }
    // Knochen k von a nach b gespannt; `hint` zeigt, wohin seine Oberseite schaut
    void span(int k, Vec a, Vec b, Vec hint) {
        Vec d = b - a;
        float l = length(d);
        Vec x = l > 1e-4f ? d * (1 / l) : Vec{1, 0, 0}, z = unit(hint - x * dot(hint, x));
        pose[k] = {a, x * (l / bind[k].length), cross(z, x) * s, z * s};
    }
    // Rahmen von Knochen k, der an Knochen `from` hängt
    Frame hang(const Frame &a, int from, int k, float yaw = 0, float pitch = 0) const {
        Frame b = a;
        b.o = a.at((bind[k].head - bind[from].head) * s);
        return bend(b, yaw, pitch);
    }
    void shadow() const {
        for (int k = 0; k < n; ++k) {
            float r = bind[k].thick * s;
            gfx::cast(pose[k].o, r, pose[k].o + pose[k].x * bind[k].length, r * .9f);
        }
    }
};

// Knie oder Ellbogen zwischen a und b, `toward` zeigt grob die Richtung
Vec joint(Vec a, Vec &b, float l1, float l2, Vec toward) {
    Vec d = b - a;
    float l = length(d), most = (l1 + l2) * .995f;
    if (l > most) { b = a + d * (most / l); d = b - a; l = most; }
    Vec n = d * (1 / l);
    float x = (l * l + l1 * l1 - l2 * l2) / (2 * l), y = sqrtf(fmaxf(l1 * l1 - x * x, 0));
    return a + n * x + unit(toward - n * dot(toward, n)) * y;
}

// Schatten: Umriss auf dem Boden oder, wenn dafür kein Platz ist, ein Fleck
void ground(const void *who, Vec at, const Skeleton &k, Vec f, Vec l, float a, float b) {
    Vec foot{at.x, at.y, world.height(at.x, at.y)};
    int state = gfx::castBegin(who, foot);
    if (state == 1) { k.shadow(); gfx::castEnd(); }
    if (state) return;
    Vec c[4] = {at + f * a + l * b, at + f * a - l * b, at - f * a + l * b, at - f * a - l * b};
    Corner q[4];
    for (int i = 0; i < 4; ++i) {
        c[i].z = world.height(c[i].x, c[i].y) + .05f;
        q[i] = {c[i], float(i & 1), float(i >> 1), 0x90000000};
    }
    gfx::strip(M_SHADOW, q, 4);
}

enum { PELVIS, CHEST, NECK, NECK2, HEAD, JAW, TAIL, LEG = TAIL + 5, ARM = LEG + 8 };       // Zweibeiner
enum { NECK3 = 4, SKULL = 5, HIND = 11, FORE = 17 };                                       // Langhals

float yawOf(Vec v) { return atan2f(v.y, v.x); }

void legs2(Skeleton &k, const Dino &d, const Frame &b, const Frame &hips, float go) {
    float duty = .52f, stride = (d.species == TYRANT ? 1.53f : 1.7f) * duty * go;
    float middle = (k.bind[LEG + 3].head.x + k.bind[LEG + 7].head.x) * .5f, s = k.s;
    for (int q = 0; q < 2; ++q) {
        int at = LEG + q * 4, side = q ? -1 : 1;
        float ph = d.phase + q * .5f;
        ph -= floorf(ph);
        float sw = ph < duty ? 0 : (ph - duty) / (1 - duty);
        float x = ph < duty ? stride * (.5f - ph / duty) : stride * (sw - .5f), lift = sinf(sw * PI) * go;
        const Vec toe = k.bind[at + 3].head;
        Vec root = hips.at((k.bind[at].head - k.bind[PELVIS].head) * s);
        Vec foot = b.at(Vec{middle + x + (go < .1f ? side * .06f : 0), toe.y, 0} * s), up{0, 0, 1};
        // hinten hebt sich die Ferse, im Schwung zeigen die Zehen nach unten
        float heel = ph < duty ? clamp(.5f - (.5f - ph / duty) * 1.3f - .55f, 0, 1) * go : (1 - sw) * .7f * go;
        if (d.mood != DEAD) foot.z = world.height(foot.x, foot.y) + (toe.z + lift * .24f) * s + d.lift * .8f;
        else {
            foot = foot + b.f * (s * d.dead * (q ? .25f : -.15f)) + b.u * ((toe.z + .12f * d.dead) * s);
            foot.z = fmaxf(foot.z, world.height(foot.x, foot.y) + .06f * s);
            up = b.u;
        }
        Frame sole{foot, b.f, b.l, up}, instep = bend(sole, 0, -heel * .75f), toes = bend(sole, 0, -lift * .9f);
        Vec ankle = foot - instep.turn(k.bone(at + 2)) * s;
        Vec knee = joint(root, ankle, k.bind[at].length * s, k.bind[at + 1].length * s, b.f);
        k.span(at, root, knee, b.f);
        k.span(at + 1, knee, ankle, b.f);
        k.span(at + 2, ankle, foot, b.f);
        k.set(at + 3, toes);
    }
}

void legs4(Skeleton &k, const Dino &d, const Frame &b, const Frame &hips, const Frame &chest, float go) {
    constexpr float duty = .66f;
    float stride = 1.33f * duty * go, s = k.s;
    for (int q = 0; q < 4; ++q) {
        bool front = q > 1;
        int at = HIND + q * 3;
        float ph = d.phase + (q & 1 ? .5f : 0) + (front ? .25f : 0);
        ph -= floorf(ph);
        float sw = ph < duty ? 0 : (ph - duty) / (1 - duty);
        float x = ph < duty ? stride * (.5f - ph / duty) : stride * (sw - .5f), lift = sinf(sw * PI) * go;
        const Vec sole = k.bind[at + 2].tail;
        Vec root = (front ? chest : hips).at((k.bind[at].head - k.bind[front ? CHEST : PELVIS].head) * s);
        float middle = front ? .47f : -.22f;
        Vec foot = b.at(Vec{middle + x, sole.y, 0} * s);
        foot.z = world.height(foot.x, foot.y) + lift * .14f * s;
        Frame shin = bend({foot, b.f, b.l, {0, 0, 1}}, 0, -lift * .5f);
        Vec ankle = foot - shin.turn(k.bone(at + 2)) * s;
        Vec knee = joint(root, ankle, k.bind[at].length * s, k.bind[at + 1].length * s, b.f * (front ? -1 : 1));
        k.span(at, root, knee, b.f);
        k.span(at + 1, knee, ankle, b.f);
        k.span(at + 2, ankle, foot, b.f);
    }
}

void neck(Skeleton &k, const Dino &d, const Frame &chest, float time, float stoop, float go) {
    bool four = d.species == LONGNECK;
    float alive = 1 - d.dead, beat = d.phase * 2 * PI;
    float breath = sinf(time * 2.1f + d.orbit * 2);
    // Hals und Kopf: gerade nach vorn, dann dem Blick nach
    Frame a = chest;
    int from = CHEST, top = four ? int(SKULL) : int(HEAD);
    float was = 0;
    for (int q = NECK; q <= top; ++q) {
        float bent = four ? yawOf(k.bone(q)) : 0, share = 1.f / (top - NECK + 1), pitch = 0;
        if (four) pitch = sinf(time * .17f + d.scale * 20 + q * .5f) * .09f - .02f;
        else if (q == NECK) pitch = -.42f * stoop - d.flinch * .2f;
        else if (q == HEAD) pitch = .40f * stoop + d.flinch * .25f + breath * .02f + sinf(beat * 2 + 1) * .03f * go;
        float yaw = d.neck * share * .8f * alive + (four ? .07f * sinf(time * .31f + d.scale * 9 + q * .6f) : 0);
        a = k.hang(a, from, q, was - bent + yaw, pitch * alive - d.dead * .08f);
        was = bent;
        from = q;
        k.set(q, a);
    }
    if (!four) k.set(JAW, k.hang(a, HEAD, JAW, 0, d.species == RAPTOR ? .20f - d.jaw * .55f : -d.jaw * .62f));
}

void tail(Skeleton &k, const Dino &d, const Frame &hips, float time, float stoop, float go) {
    bool four = d.species == LONGNECK;
    float alive = 1 - d.dead, beat = d.phase * 2 * PI;
    // Schwanz schwingt nach, Knochen für Knochen später
    Frame a = hips;
    int from = PELVIS;
    float was = 0;
    float rate = four ? .7f : 1.6f;
    for (int q = TAIL; q < TAIL + 5; ++q) {
        float bent = yawOf(k.bone(q) * -1), w = (four ? .10f : .085f) + .05f * go;
        if (d.species == TYRANT && q == TAIL) bent = 0;
        float yaw = sinf(time * rate + beat * go - (q - TAIL) * .75f) * w * alive - d.neck * .07f * alive;
        a = k.hang(a, from, q, was - bent + yaw, sinf(time * rate * .7f - q * .6f) * .02f + stoop * .015f);
        was = bent;
        from = q;
        k.set(q, a);
    }
}
}  // namespace

void drawDino(const Dino &d, float time) {
    bool raptor = d.species == RAPTOR, tyrant = d.species == TYRANT, four = d.species == LONGNECK;
    float s = d.scale * (raptor ? 1 : tyrant ? 3.4f : 4.2f), wide = s * (raptor ? 2.2f : tyrant ? 2.6f : 2.4f);
    if (!gfx::visible(d.pos + Vec{0, 0, s}, wide) || gfx::hidden(d.pos, wide, s * (four ? 2.8f : 1.9f))) return;
    Skeleton k(raptor ? gfx::G_RAPTOR : tyrant ? gfx::G_TYRANT : gfx::G_LONGNECK, s);

    float fall = d.dead * d.dead, c = cosf(d.yaw), si = sinf(d.yaw);
    float go = clamp(d.speed / (raptor ? 3.f : 1.f), 0, 1), beat = d.phase * 2 * PI;
    float bounce = sinf(beat * 2) * (four ? .006f : .022f) * go, breath = sinf(time * 2.1f + d.orbit * 2);
    Frame b = roll({{}, {c, si, 0}, {-si, c, 0}, {0, 0, 1}}, fall * 1.45f);
    b.o = d.pos + Vec{0, 0, d.lift + s * (bounce + fall * (four ? .3f : .14f))} - Vec{-si, c, 0} * (fall * .1f * s);

    bool attack = d.mood == CHARGE || d.mood == BITE;
    float stoop = attack ? 1 : d.mood == STALK ? .6f : 0;
    Frame hips = b;
    hips.o = b.at(k.bind[PELVIS].head * s);
    hips = bend(hips, sinf(beat) * .05f * go, -.05f * stoop - sinf(beat * 2 + .6f) * .02f * go);
    k.set(PELVIS, hips);
    Frame chest = k.hang(hips, PELVIS, CHEST, -sinf(beat) * .07f * go, breath * .008f + stoop * .02f);
    k.set(CHEST, chest);

    neck(k, d, chest, time, stoop, go);
    tail(k, d, hips, time, stoop, go);
    if (four) legs4(k, d, b, hips, chest, go);
    else {
        legs2(k, d, b, hips, go);
        for (int q = 0; q < 2; ++q) {
            int at = ARM + q * 3, side = q ? -1 : 1;
            float swing = sinf(beat + q * PI) * .22f * go, open = d.lift > 0 || attack ? 1 : 0;
            Frame up = k.hang(chest, CHEST, at, side * .18f * open, swing + .35f * open), low = k.hang(up, at, at + 1, 0, .5f - .35f * open), hand = k.hang(low, at + 1, at + 2, 0, .55f * open);
            k.set(at, up);
            k.set(at + 1, low);
            k.set(at + 2, hand);
        }
    }
    ground(&d, d.pos, k, b.f, {-si, c, 0}, s * 1.15f, s * .42f);
    float far = length(d.pos - gfx::camera) / s;
    gfx::skin(raptor ? M_RAPTOR : tyrant ? M_TYRANT : M_LONGNECK, raptor ? gfx::G_RAPTOR : tyrant ? gfx::G_TYRANT : gfx::G_LONGNECK,
              far < 3.6f ? 0 : far < 11 ? 1 : 2, k.pose, gfx::lightAt(d.pos), gfx::inFront(d.pos + Vec{0, 0, s}, wide));
}

// ------------------------------------------------------------------ Soldaten

namespace {
enum { HIPS, SPINE, RIBS, THROAT, FACE, LEFT = 5, RIGHT = 10, THIGH = 15 };

// Hände ans Gewehr; `l` und `r` sind die Schultern
void armTo(Skeleton &k, int at, Vec shoulder, Vec knuckle, Vec dir, Vec back, Vec elbow, float curl) {
    float s = k.s;
    dir = unit(dir);
    back = unit(back - dir * dot(back, dir));
    Vec wrist = knuckle - dir * (k.bind[at + 2].length * s);
    float reach = length(wrist - shoulder) / ((k.bind[at].length + k.bind[at + 1].length) * s * .99f);
    float more = reach > 1 ? reach : 1;             // lieber etwas längere Arme als eine Hand neben dem Schaft
    Vec bow = joint(shoulder, wrist, k.bind[at].length * s * more, k.bind[at + 1].length * s * more, elbow);
    k.span(at, shoulder, bow, elbow * -1 + dir * .2f);
    k.span(at + 1, bow, wrist, back);
    k.span(at + 2, wrist, knuckle, back);
    for (int q = 1; q <= 2; ++q) {                  // zwei Fingerglieder, jedes weiter gebeugt
        float a = curl * q * (q > 1 ? .9f : 1);
        Vec tip = knuckle + (dir * cosf(a) - back * sinf(a)) * (k.bind[at + 2 + q].length * s);
        k.span(at + 2 + q, knuckle, tip, back * cosf(a) + dir * sinf(a));
        knuckle = tip;
    }
}

void holdRifle(Skeleton &k, const Frame &gun, Vec left, Vec right) {
    armTo(k, RIGHT, right, gun.at({.035f, -.028f, -.030f}), gun.f * .85f + gun.u * .25f + gun.l * .15f, gun.l * -1 + gun.u * .35f, gun.u * -1 - gun.l * .8f, 1.5f);
    armTo(k, LEFT, left, gun.at({.36f, .022f, -.040f}), gun.f * .75f - gun.l * .30f + gun.u * .25f, gun.u * -.85f + gun.l * .65f, gun.u * -1 + gun.l * .45f, 1.45f);
}

// Stoffknochen zeigen mit der Vorderseite nach vorn, darum reicht `set`
void leg(Skeleton &k, int at, Vec root, Vec ankle, Vec knee, const Frame &foot) {
    Vec bow = joint(root, ankle, k.bind[at].length * k.s, k.bind[at + 1].length * k.s, knee);
    k.span(at, root, bow, knee);
    k.span(at + 1, bow, ankle, knee);
    Frame f = foot;
    f.o = ankle;
    k.set(at + 2, f);
}
}  // namespace

void drawSoldier(const Soldier &m, float time) {
    if (!gfx::visible(m.pos + Vec{0, 0, .9f}, 1.4f) || gfx::hidden(m.pos, 1, 2.2f)) return;
    bool sitting = m.who == RUIZ;
    Skeleton k(gfx::G_SOLDIER, 1);
    float c = cosf(m.yaw), s = sinf(m.yaw), breath = sinf(time * (sitting ? 2.6f : 1.7f));
    float go = clamp(m.speed / 1.2f, 0, 1), run = clamp((m.speed - 1.8f) / 3, 0, 1), beat = m.phase * 2 * PI;
    const Vec up{0, 0, 1};
    Frame b{m.pos, {c, s, 0}, {-s, c, 0}, up};

    // Rumpf: im Anschlag steht die linke Schulter vorn
    float side = -.62f * m.ready * (1 - run * .6f), hip = k.bind[HIPS].head.z;
    float low = sitting ? hip - .13f : .015f + m.crouch * .36f + run * .05f - fabsf(sinf(beat)) * (.03f + .03f * run) * go;
    Frame hips = b;
    hips.o = b.at({sitting ? -.05f : -m.crouch * .10f, 0, hip - low});
    hips = bend(hips, side * .45f + sinf(beat) * .08f * go, sitting ? .30f : -.03f - .10f * run - m.crouch * .22f);
    k.set(HIPS, hips);
    Frame a = k.hang(hips, HIPS, SPINE, side * .3f - sinf(beat) * .08f * go, sitting ? -.12f : -.03f * m.ready - .04f * run - m.crouch * .06f + breath * .006f);
    k.set(SPINE, a);
    Frame ribs = k.hang(a, SPINE, RIBS, side * .25f - sinf(beat) * .05f * go, sitting ? -.16f : -.05f * m.ready + breath * .008f);
    k.set(RIBS, ribs);
    // Der Kopf hält den Blick, auch wenn sich der Rumpf dreht
    float look = sitting ? sinf(time * .45f) * .25f : -side * .5f + (1 - m.ready) * sinf(time * .45f) * .28f, nod = sitting ? .04f : m.crouch * .13f + .02f + .07f * run;
    a = k.hang(ribs, RIBS, THROAT, look * .4f, nod);
    k.set(THROAT, a);
    a = k.hang(a, THROAT, FACE, look * .6f, nod + m.pitch * m.ready * .7f - .06f * m.ready);
    k.set(FACE, a);

    float stride = mix(1.4f, 2.5f, run) * go, duty = mix(.6f, .42f, run);
    for (int q = 0; q < 2; ++q) {
        int at = THIGH + q * 3, sgn = q ? -1 : 1;
        Vec root = hips.at(k.bind[at].head - k.bind[HIPS].head), rest = k.bind[at + 2].head;
        if (sitting) {
            Vec foot = b.at({q ? .68f : .50f, sgn * .15f, .09f});
            leg(k, at, root, foot, q ? up + b.f * .2f : up, bend(b, q ? -.35f : .1f, q ? .75f : 0));
            continue;
        }
        float ph = m.phase + q * .5f;
        ph -= floorf(ph);
        float sw = ph < duty ? 0 : (ph - duty) / (1 - duty), lift = sinf(sw * PI) * go;
        float x = (ph < duty ? .5f - ph / duty : sw - .5f) * stride * duty;
        x += (1 - go) * (sgn * .13f * m.ready + m.crouch * (sgn * .24f));
        Vec foot = b.at({rest.x + x, rest.y * (1 - .3f * run), 0});
        foot.z = world.height(foot.x, foot.y) + rest.z + lift * mix(.12f, .30f, run) + (1 - go) * m.crouch * (q ? .10f : 0);
        float toe = ph < duty ? clamp(ph / duty - .6f, 0, 1) * 1.1f * go : (1 - sw * 1.3f) * .8f * go;
        if (q) toe = mix(toe, .8f, m.crouch * (1 - go));
        leg(k, at, root, foot, b.f, bend(b, (1 - go) * sgn * .18f, -toe));
    }

    // Gewehr: im Anschlag vor dem Auge, sonst schräg vor dem Bauch
    Vec left = ribs.at(k.bind[LEFT].head - k.bind[RIBS].head), right = ribs.at(k.bind[RIGHT].head - k.bind[RIBS].head);
    Frame gun{};
    if (sitting) {
        Vec thigh = k.pose[THIGH + 3].o + k.pose[THIGH + 3].x * (k.bind[THIGH].length * .62f);
        armTo(k, RIGHT, right, thigh + up * .11f - b.f * .02f, b.f * .7f + b.l * .3f - up * .25f, up, b.l * -1 - b.f * .4f, .35f);
        armTo(k, LEFT, left, b.at({.06f, .36f, .06f}), b.f * .6f + b.l * .5f - up * .35f, up, b.l - b.f * .8f, .15f);
    } else {
        float cp = cosf(m.pitch), sp = sinf(m.pitch);
        Vec aim = b.f * cp + up * sp, eye = k.pose[FACE].o + up * .085f + b.f * .05f;
        Vec rest = b.f * .62f + b.l * .62f - up * (.42f - .2f * run);
        Vec f = unit(mix(rest, aim, m.ready)), l = unit(cross(mix(up * .9f - b.l * .15f, up, m.ready), f));
        gun = {{}, f, l, cross(f, l)};
        gun.o = mix(ribs.at({.20f, -.12f, .02f}), eye + aim * (.22f - m.flash * .5f) - gun.u * .078f, m.ready);
        holdRifle(k, gun, left, right);
    }
    static const char ids[8] = {};
    ground(&ids[int(m.who) & 7], m.pos, k, b.f, b.l, sitting ? .8f : .45f, .45f);
    float far = length(m.pos - gfx::camera), light = gfx::lightAt(m.pos);
    gfx::skin(sitting ? M_RUIZ : M_SOLDIER, gfx::G_SOLDIER, far < 5 ? 0 : far < 16 ? 1 : 2, k.pose, light, gfx::inFront(m.pos + up * .9f, 1.5f));
    if (sitting) {
        const Pose &t = k.pose[THIGH + 3];
        gfx::prop(gfx::P_BANDAGE, t.o + t.x * (k.bind[THIGH].length * .62f), unit(t.x), unit(t.z), light);
        gfx::prop(gfx::P_RADIO, b.at({.02f, .62f, 0}), b.f * .9f + b.l * .43f, up, light);
    } else {
        gfx::cast(gun.o - gun.f * .3f, .04f, gun.o + gun.f * .8f, .02f);
        gfx::prop(far < 7 ? gfx::P_RIFLE : gfx::P_RIFLE_FAR, gun.o, gun.f, gun.u, light);
        if (m.flash > 0) gfx::muzzle(gun.o + gun.f * .84f + gun.u * .034f, .5f);
    }
}

// Eigene Arme, im Raum der Kamera: x vorn, y links, z oben
void drawArms(Vec at, Vec f, Vec u, float light) {
    Skeleton k(gfx::G_ARMS, 1);
    Vec l = unit(cross(u, f));
    Frame gun{at, unit(f), l, cross(unit(f), l)}, body{{-.1f, 0, -.9f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int q = 0; q < k.n; ++q) k.set(q, body);
    holdRifle(k, gun, at + Vec{-.02f, .30f, -.16f}, at + Vec{-.34f, -.14f, -.16f});
    gfx::skin(M_SOLDIER, gfx::G_ARMS, 0, k.pose, light, false);
}
