// Dinosaurier und Soldaten: Netze aus art/*.skn an einem Skelett, das jedes
// Bild neu gestellt wird. Rücken, Hals und Schwanz drehen sich Knochen für
// Knochen, Beine und Arme laufen auf Zielpunkte zu (inverse Kinematik).
// Gespeicherte Animationen gibt es nicht.
#include "render.h"
#include "grip.h"
#include <cstring>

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
void ground(const void *who, Vec at, const Skeleton &k, Vec f, Vec l, float a, float b, float shift = 0, bool still = false) {
    Vec foot{at.x, at.y, world.height(at.x, at.y)};
    int state = gfx::castBegin(who, foot, still);
    if (state == 1) { k.shadow(); gfx::castEnd(); }
    if (state) return;
    at = at + f * shift;                            // wer liegt, liegt hinter oder vor seinen Füßen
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
        float middle = d.species == TRIKE ? sole.x : front ? .47f : -.22f;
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
    const bool horned = d.species == TRIKE, four = d.species == LONGNECK || horned;
    float alive = 1 - d.dead, beat = d.phase * 2 * PI;
    float breath = sinf(time * 2.1f + d.orbit * 2);
    // Hals und Kopf: gerade nach vorn, dann dem Blick nach
    Frame a = chest;
    int from = CHEST, top = four ? int(SKULL) : int(HEAD);
    float was = 0;
    for (int q = NECK; q <= top; ++q) {
        float bent = four ? yawOf(k.bone(q)) : 0, share = 1.f / (top - NECK + 1), pitch = 0;
        if (horned) pitch = sinf(time * .4f + d.scale * 20) * .03f - .03f + sinf(beat * 2) * .015f * go;
        else if (four) pitch = sinf(time * .17f + d.scale * 20 + q * .5f) * .09f - .02f;
        else if (q == NECK) pitch = -.42f * stoop - d.flinch * .2f;
        else if (q == HEAD) pitch = .40f * stoop + d.flinch * .25f + breath * .02f + sinf(beat * 2 + 1) * .03f * go;
        float yaw = d.neck * share * .8f * alive + (four ? (horned ? .03f : .07f) * sinf(time * .31f + d.scale * 9 + q * .6f) : 0);
        a = k.hang(a, from, q, was - bent + yaw, pitch * alive - d.dead * .08f);
        was = bent;
        from = q;
        k.set(q, a);
    }
    if (!four) k.set(JAW, k.hang(a, HEAD, JAW, 0, d.species == RAPTOR ? .20f - d.jaw * .55f : -d.jaw * .62f));
}

void tail(Skeleton &k, const Dino &d, const Frame &hips, float time, float stoop, float go) {
    bool four = d.species == LONGNECK || d.species == TRIKE;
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
    const bool raptor = d.species == RAPTOR, tyrant = d.species == TYRANT, horned = d.species == TRIKE, four = d.species == LONGNECK || horned;
    float s = d.scale * (raptor ? 1 : tyrant ? 3.4f : horned ? 1.65f : 4.2f), wide = s * (raptor ? 2.2f : tyrant ? 2.6f : 2.4f);
    if (!gfx::visible(d.pos + Vec{0, 0, s}, wide) || gfx::hidden(d.pos, wide, s * (d.species == LONGNECK ? 2.8f : 1.9f))) return;
    const gfx::Model model = raptor ? gfx::G_RAPTOR : tyrant ? gfx::G_TYRANT : horned ? gfx::G_HORSE : gfx::G_LONGNECK;
    Skeleton k(model, s);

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
    gfx::skin(raptor ? M_RAPTOR : tyrant ? M_TYRANT : horned ? M_HORSE : M_LONGNECK, model,
              far < 3.6f * gfx::ease ? 0 : far < 11 * gfx::ease ? 1 : 2, k.pose, gfx::lightAt(d.pos), gfx::inFront(d.pos + Vec{0, 0, s}, wide));
}

// ------------------------------------------------------------------ Soldaten

namespace {
enum { HIPS, SPINE, RIBS, THROAT, FACE, LEFT = 5, RIGHT = 8, THIGH = 11 };

// Arm von der Schulter zum Handgelenk; die Hand zeigt nach `dir`, `up` ist ihre Oberseite
void armTo(Skeleton &k, int at, Vec shoulder, Vec wrist, Vec dir, Vec up, Vec elbow) {
    float s = k.s, reach = length(wrist - shoulder) / ((k.bind[at].length + k.bind[at + 1].length) * s * .99f);
    float more = reach > 1 ? reach : 1;             // lieber etwas längere Arme als eine Hand neben dem Schaft
    Vec bow = joint(shoulder, wrist, k.bind[at].length * s * more, k.bind[at + 1].length * s * more, elbow);
    dir = unit(dir);
    up = unit(up - dir * dot(up, dir));
    // Der Oberarm dreht sich mit dem Ellbogen, der Unterarm zur Hälfte mit der Hand
    Vec front = elbow * -1 + dir * .2f;
    k.span(at, shoulder, bow, front);
    k.span(at + 1, bow, wrist, unit(front - dir * dot(front, dir)) + up * 1.2f);
    k.pose[at + 2] = {wrist, dir * s, cross(up, dir) * s, up * s};
}

// Hände ans Gewehr; `left` und `right` sind die Schultern
void holdRifle(Skeleton &k, const Frame &gun, Vec left, Vec right) {
    armTo(k, RIGHT, right, gun.at(GRIP[1][0]), gun.turn(GRIP[1][1]), gun.turn(GRIP[1][2]), gun.u * -1 - gun.l * .8f);
    armTo(k, LEFT, left, gun.at(GRIP[0][0]), gun.turn(GRIP[0][1]), gun.turn(GRIP[0][2]), gun.u * -1 + gun.l * .45f);
}

// Bogen, Speer oder Stab in den Händen. `eye` ist das Auge, `b` der Körper.
void holdNative(Skeleton &k, const Soldier &m, const Frame &b, const Frame &ribs, Vec left, Vec right, Vec eye, float time, float light, float far) {
    const Vec up{0, 0, 1};
    const float cp = cosf(m.pitch), sp = sinf(m.pitch), ready = m.ready, d = m.draw;
    const Vec aim = b.f * cp + up * sp;
    const bool near = far < 9;
    auto grip = [&](int hand, Vec shoulder, Vec at, Vec dir, Vec back, Vec elbow) { armTo(k, hand, shoulder, at - unit(dir) * .085f, dir, back, elbow); };
    if (m.kind == Soldier::ARCHER) {
        const Vec f = unit(mix(b.f * .75f + b.l * .45f - up * .55f, aim, ready)), l0 = unit(cross(up, f));
        const Vec l = unit(l0 + cross(f, l0) * mix(.9f, .16f, ready)), u = cross(f, l);
        const Vec at = mix(ribs.at({.26f, .24f, -.36f}), mix(left, eye, .35f) + aim * .60f - up * .06f, ready);
        const float t = clamp(d * 5, 0, 1), pull = clamp((d - .15f) / .85f, 0, 1), bend = .45f * pull;
        const Vec o = at - f * .03f + u * .045f, nock = o - f * (.29f + .36f * pull) + u * .02f;
        // Rechts: am Oberschenkel, am Köcher über der Schulter oder an der Sehne
        const Vec idle = mix(ribs.at({.10f, -.30f, -.46f}), ribs.at({-.02f, -.24f, .20f}), ready * clamp(m.cool * .8f, 0, 1) * (1 - t));
        const Vec hand = mix(idle, nock, t), dir = mix(mix(b.f * .4f - up, up, ready * (1 - t)), f, t);
        grip(LEFT, left, at, f, l * .9f - f * .1f, b.l * .7f - up);
        grip(RIGHT, right, hand, dir, b.l * -1 + up * .25f, b.l * -1 + up * (.35f * t) - f * .4f);
        if (far > 40) { gfx::line(at - u * .6f, at + u * .6f, .03f, 0xff3a2a1c); return; }
        const Vec x = f * (1 + bend), z = u * (1 - .10f * pull);
        gfx::piece(near ? gfx::P_BOW : gfx::P_BOW_FAR, o, x, l, z, light);
        if (far < 16) for (int s = -1; s < 2; s += 2) gfx::line(o - x * .275f + z * (s * .615f), d > .05f ? nock : o - f * .29f, .003f, 0xffb0a080);
        if (d > .12f) gfx::piece(near ? gfx::P_ARROW : gfx::P_ARROW_FAR, nock + f * .44f, f, l, u, light);
        if (far < 22) {                             // Köcher auf dem Rücken
            const Vec x = unit(ribs.u * .9f - ribs.l * .38f - ribs.f * .1f), y = unit(cross(ribs.f, x));
            gfx::piece(gfx::P_QUIVER, ribs.at({-.17f, -.02f, .06f}), x, y, cross(x, y), light);
        }
        return;
    }
    if (m.kind == Soldier::SPEAR) {
        const float thrust = m.swing > 0 && d <= 0 ? sinf(m.swing * PI) : 0, high = clamp(d * 3, 0, 1);
        const bool thrown = m.cool > 2.4f && m.fight;           // bis er den nächsten Speer greift
        const Vec rest = ribs.at({.28f, -.30f, -.12f}), low = ribs.at({.10f, -.27f, -.08f}) + aim * (.42f * thrust);
        const Vec back = right + up * .30f - aim * (.10f + .28f * d) - b.l * .06f;
        const Vec f = unit(mix(mix(up * .95f + b.f * .22f, aim + up * .10f, ready), aim + up * .16f, high)), l = unit(cross(mix(b.f * -1, up, clamp(ready * 2, 0, 1)), f)), u = cross(f, l);
        Vec hand = mix(mix(rest, low, ready), back, high);
        if (thrown) hand = mix(right + aim * .5f - up * .1f, ribs.at({.1f, -.32f, -.40f}), clamp((5 - m.cool) * .5f, 0, 1));
        const Vec dir = ready > .5f || high > 0 ? f : unit(b.f + b.l * .3f);
        grip(RIGHT, right, hand, thrown ? aim : dir, high > .3f ? u : b.l * -1, high > .3f ? b.l * -1 - f * .2f : b.l * -1 - up * .6f - f * .5f);
        const float two = ready * (1 - high) * !thrown;
        const Vec fore = mix(mix(ribs.at({.08f, .32f, -.44f}), left + aim * .52f + up * .05f, high), hand + f * .56f, two);
        grip(LEFT, left, fore, two > .5f ? f - l * .5f : mix(b.f * .3f - up, aim, high), two > .5f ? l : b.l, b.l * .8f - up);
        if (thrown) return;
        const Vec o = hand + f * .92f;
        if (far > 40) gfx::line(o - f * 1.8f, o + f * .3f, .03f, 0xff4a3a28);
        else gfx::piece(near ? gfx::P_SPEAR : gfx::P_SPEAR_FAR, o, f, l, u, light);
        return;
    }
    // Hohepriester: der Stab trägt einen Raptorschädel, beim Zaubern glüht er
    const float rise = clamp(fmaxf(d, m.swing), 0, 1), c = rise * rise * (3 - 2 * rise);
    const Vec at = mix(ribs.at({.34f, -.36f, -.06f}), ribs.at({.36f, -.30f, .38f}), c);
    const Vec f = unit(up + b.f * (.10f + .25f * c) + b.l * (.03f * sinf(time * 1.3f))), l = unit(cross(b.f * -1, f)), u = cross(f, l);
    grip(RIGHT, right, at, unit(b.f + b.l * .35f), b.l * -1, b.l * -1 - up * .7f);
    const Vec palm = mix(ribs.at({.24f, .36f, -.30f}), ribs.at({.52f, .30f, .24f + .04f * sinf(time * 9)}), c);
    grip(LEFT, left, palm, unit(mix(b.f - up * .8f, b.f + up * .9f, c)), b.f * -c + b.l * (1 - c), b.l - up * .6f);
    const Vec o = at + f * .88f;
    gfx::piece(gfx::P_SPEAR, o, f, l, u, light);
    const Vec hf = unit(b.f - up * .2f), hl = unit(cross(up, hf));
    const Vec skull = o + f * .36f;
    gfx::piece(gfx::P_HEADDRESS_FAR, skull + hf * .06f, hf * .72f, hl * .72f, cross(hf, hl) * .72f, light);
    const float beat = .5f + .5f * sinf(time * 5);
    gfx::glow(skull + up * .03f, .35f + .9f * c, uint32_t(90 + 40 * beat + 120 * c) << 24 | 0x4890ff);
    if (c > .1f) { gfx::glow(palm + b.f * .15f, .5f * c, 0xff60a8ff); gfx::glow(skull, .3f * c, 0xffffffff); }
}

// ------------------------------------------------------- Nahkampf, Kapitel 3

// Lage der Waffe: Hand und Richtung der Klinge, gemessen von der Schultermitte
constexpr float LOADS = 6;              // Stöße mit dem Ladestock
struct Grasp { Vec hand, dir; };
constexpr Grasp IDLE{{.10f, -.33f, -.52f}, {.80f, -.05f, -.55f}}, READY{{.36f, -.25f, -.32f}, {.50f, .12f, .86f}};
constexpr Grasp CUTS[3][3] = {          // ausgeholt, Treffer, ausgeschwungen
    {{{-.02f, -.52f, .12f}, {-.55f, -.35f, .75f}}, {{.56f, -.12f, -.10f}, {.97f, .15f, -.10f}}, {{.32f, .28f, -.32f}, {.25f, .92f, -.30f}}},
    {{{.24f, .20f, .08f}, {-.35f, .65f, .68f}}, {{.56f, -.12f, -.08f}, {.97f, -.12f, -.08f}}, {{.20f, -.52f, -.28f}, {.15f, -.95f, -.25f}}},
    {{{.04f, -.16f, .40f}, {-.60f, .15f, .78f}}, {{.58f, -.06f, -.02f}, {.93f, .02f, -.36f}}, {{.44f, -.02f, -.42f}, {.62f, .10f, -.78f}}}};

float smooth(float t) { return t * t * (3 - 2 * t); }
Grasp mix(const Grasp &a, const Grasp &b, float t) { return {::mix(a.hand, b.hand, t), unit(::mix(a.dir, b.dir, t))}; }

// Wo im Hieb: -1 ausgeholt, 0 Treffer, 1 ausgeschwungen; `part` sagt, wie viel davon gilt
float arc(const Soldier &m, float &part) {
    if (m.swing > 0) {
        const float t = 1 - m.swing;
        part = t < .65f ? 1 : smooth((1 - t) / .35f);
        return t < .38f ? t / .38f - 1 : t < .65f ? (t - .38f) / .27f : 1;
    }
    part = smooth(clamp(m.draw * 1.25f, 0, 1));
    return -1;
}

void fist(Skeleton &k, int hand, Vec shoulder, Vec at, Vec f, Vec elbow, const Frame &b) {
    const Vec arm = unit(at - shoulder + b.f * .12f + b.u * .10f), dir = unit(arm - f * (dot(arm, f) * .75f));
    const Vec back = hand == RIGHT ? cross(dir, f) : cross(f, dir);
    armTo(k, hand, shoulder, at - dir * .092f + back * .028f, dir, back, elbow);
}

void holdMelee(Skeleton &k, const Soldier &m, const Frame &b, Vec left, Vec right, float light, float far) {
    Frame q = b;
    q.o = (left + right) * .5f;
    float part;
    const float at = arc(m, part), dizzy = clamp(m.stun * 2, 0, 1), ready = m.ready * (1 - dizzy);
    const int near = far < (m.kind == Soldier::KING ? 4 : 2.6f) * gfx::ease ? 0 : far < 9 ? 1 : 2;
    const Vec low = b.l * -.5f - b.u - b.f * .2f;
    if (m.kind == Soldier::PIKE) {
        const float push = at < 0 ? ::mix(-.30f, .42f, smooth(at + 1)) : .42f - .1f * at;
        const Vec tip = q.turn(unit(::mix(Vec{.22f, .05f, .95f}, Vec{1, m.ride ? .06f : .16f, m.ride ? -.03f : .05f}, ready)));
        const Vec hand = q.at(::mix(Vec{.30f, -.26f, -.34f}, m.ride ? Vec{.04f, -.34f, -.34f} : Vec{.04f + push * part, -.30f, -.32f}, ready));
        const Vec l = unit(cross(b.u + b.f * .2f, tip)), u = cross(tip, l), o = hand + tip * (m.ride ? .80f : .88f);
        fist(k, RIGHT, right, hand, tip, low, b);
        if (m.ride) {
            const Vec n = q.turn(unit(Vec{.55f, .8f, 0})), z = unit(b.u - n * dot(b.u, n)), s = q.at({.26f, .26f, -.34f});
            armTo(k, LEFT, left, s + cross(z, n) * .085f, cross(z, n) * -1, n, b.l * .5f - b.u);
            gfx::piece(gfx::Prop(gfx::P_KITE_R + (near ? 2 : 1)), s + n * .07f, n, cross(z, n), z, light);
        } else fist(k, LEFT, left, ::mix(q.at({.08f, .32f, -.55f}), o - tip * .34f, ready), ready > .3f ? tip : b.f, b.l * .8f - b.u, b);
        gfx::piece(gfx::Prop(gfx::P_LANCE + (near > 0)), o, tip, l, u, light);
        return;
    }
    const auto &cut = CUTS[m.cut % 3];
    Grasp g = at < 0 ? mix(cut[0], cut[1], smooth(at + 1)) : mix(cut[1], cut[2], at);
    g = mix(mix(IDLE, READY, ready), g, part * (1 - dizzy));
    const bool axe = m.kind == Soldier::AXE;
    if (axe) {                                      // beide Hände am Stiel, mehr vor der Brust
        g.hand.y = g.hand.y * .55f - .02f;
        if (ready > 0) g = mix(g, {{.44f, -.24f, -.16f}, {.12f, .93f, .35f}}, m.guard * .8f * (1 - part));
    }
    const Vec hand = q.at(g.hand), f = q.turn(g.dir);
    fist(k, RIGHT, right, hand, f, low, b);
    const Vec edge = k.pose[RIGHT + 2].x * (1 / k.s), l = unit(cross(edge, f)), u = cross(f, l);
    if (axe) {
        const Vec o = hand - f * .12f;
        fist(k, LEFT, left, o - f * .26f, f, b.l * .8f - b.u, b);
        gfx::piece(gfx::Prop(gfx::P_AXE + near), o, f, l, u, light);
        return;
    }
    gfx::piece(gfx::Prop(gfx::P_SWORD + near), hand + f * .06f, f, l, u, light);
    const float up = m.guard * ready * (1 - part * .8f);
    const Vec n = q.turn(unit(::mix(Vec{.60f, .80f, 0}, Vec{1, .12f, .10f}, up))), z = unit(b.u + b.l * (.12f * (1 - up)) - n * dot(b.u, n)), s = q.at(::mix(::mix(Vec{.10f, .36f, -.52f}, Vec{.24f, .32f, -.36f}, ready), Vec{.44f, .10f, -.16f}, up));
    const Vec y = cross(z, n);
    armTo(k, LEFT, left, s + y * .085f, y * -1, n, b.l * .5f - b.u);
    const bool own = m.ours, heater = own && !(m.look & 1);
    gfx::piece(gfx::Prop(heater ? gfx::P_HEATER + (near > 0) : (own ? gfx::P_KITE_B : gfx::P_KITE_R) + near), s + n * .07f, n, y, z, light);
}

// Muskete: geschultert, vor der Brust, im Anschlag, beim Laden senkrecht, mit
// aufgepflanztem Bajonett voraus. Der Lauf zeigt nach +x, der Kolben endet bei -.28.
void holdMusket(Skeleton &k, const Soldier &m, const Frame &b, const Frame &ribs, Vec left, Vec right, float light, float far) {
    const Vec up{0, 0, 1};
    const bool charge = m.group == 2 && m.kind == Soldier::MUSKET;
    const float cp = cosf(m.pitch), sp = sinf(m.pitch), ready = charge ? 0 : m.ready, t = charge ? 0 : m.draw;
    const float run = clamp((m.speed - 2.6f) * .8f, 0, 1);
    const Vec aim = b.f * cp + up * sp, eye = k.pose[FACE].o + up * .085f + b.f * .05f;
    auto level = [](Vec o, Vec f, Vec top) { const Vec x = unit(f), l = unit(cross(top, x)); return Frame{o, x, l, cross(x, l)}; };
    auto blend = [&](const Frame &p, const Frame &q, float w) { return level(::mix(p.o, q.o, w), ::mix(p.f, q.f, w), ::mix(p.u, q.u, w)); };
    // geschultert: der Kolben steht in der linken Hand
    const Vec tilt = unit(up * .97f - b.f * .20f + b.l * .05f), butt = ribs.at({.12f, .19f, -.42f});
    const Frame rest = level(butt + tilt * .30f, tilt, b.f);
    const Frame port = level(ribs.at({.24f, -.10f, -.16f}), b.f * .42f + b.l * .60f + up * .62f, up * .7f - b.l * .6f);
    const Frame sight = level(eye + aim * (.24f - m.flash * .5f) - up * .072f - b.l * .035f, aim, up);
    float carry = charge || m.fight || run > 0 || m.ready > 0 || t > 0 || m.guard > .5f ? 0 : 1;
    Frame gun = carry > 0 ? rest : port;
    gun = blend(gun, sight, smooth(ready));
    float stand = 0;
    if (t > 0) {                                    // Kolben am Boden, der Ladestock geht auf und ab
        stand = smooth(clamp(t * 7, 0, 1)) * (1 - smooth(clamp((t - .88f) * 8.5f, 0, 1)));
        const Vec f = unit(up - b.f * .02f + b.l * .10f);
        Vec foot = b.at({.34f, .04f, 0});
        foot.z = world.height(foot.x, foot.y);
        if (m.crouch > .3f) foot = foot + b.l * .2f - up * .10f;
        gun = blend(gun, level(foot + f * .30f, f, b.f), stand);
    }
    if (charge) {                                   // Hüfte, Spitze voraus
        const float s = 1 - m.swing, push = m.swing > 0 ? s < .45f ? -.16f * smooth(s / .45f) : s < .62f ? ::mix(-.16f, .46f, (s - .45f) / .17f) : .46f * (1 - smooth((s - .62f) / .38f)) : 0;
        gun = level(ribs.at({.06f, -.20f, -.20f}) + b.f * push, b.f + b.l * .10f + up * (m.swing > 0 ? .06f : .16f + .10f * run), up - b.l * .2f);
    }
    if (carry > 0 && ready < .01f && t <= 0) {      // links am Kolben, rechts schwingt mit
        const float swing = sinf(m.phase * 2 * PI) * clamp(m.speed / 1.2f, 0, 1);
        armTo(k, LEFT, left, butt - b.f * .07f + b.l * .01f - up * .035f, b.f, up * -1, b.l * .7f - b.f);
        armTo(k, RIGHT, right, ribs.at({.03f + .16f * swing, -.27f, -.50f}), unit(b.f * (.12f + .25f * swing) - up), b.l * -1, b.l * -.5f - b.f * .8f);
    } else if (stand > .5f) {
        fist(k, LEFT, left, gun.at({.62f, 0, -.02f}), gun.f, b.l * .8f - up, b);
        const float beat = t * LOADS, stroke = .5f - .5f * cosf(beat * 2 * PI);
        const bool bite = t < .34f;                 // erst die Patrone abbeißen, dann stopfen
        const Vec mouth = k.pose[FACE].o + b.f * .13f + up * .03f - b.l * .03f, hand = bite ? mouth : gun.at({1.23f + .30f * stroke, -.02f, .03f});
        fist(k, RIGHT, right, hand, bite ? b.f * .4f + up : gun.f, b.l * -1 - up * .5f, b);
        if (!bite && far < 26) gfx::line(gun.at({1.18f, 0, .02f}), hand + gun.f * .10f, .005f, 0xff9a9890);
    } else holdRifle(k, gun, left, right);
    const int near = far < 4.5f * gfx::ease ? 0 : far < 11 * gfx::ease ? 1 : far < 24 * gfx::ease ? 2 : 3;
    if (far > 48) gfx::line(gun.at({-.28f, 0, -.05f}), gun.at({1.5f, 0, .01f}), .028f, 0xff2c241c);
    else gfx::piece(gfx::Prop(gfx::P_BESS + near), gun.o, gun.f, gun.l, gun.u, light);
    if (m.flash > 0) { gfx::muzzle(gun.at({1.30f, 0, .01f}), .9f); gfx::muzzle(gun.at({.05f, -.03f, .06f}), .28f); }
}

// Offizier: Säbel an der Schulter, zum Befehl erhoben, im Kampf geschwungen
void holdSabre(Skeleton &k, const Soldier &m, const Frame &b, Vec left, Vec right, float light, float far) {
    Frame q = b;
    q.o = (left + right) * .5f;
    float part;
    Soldier s = m;
    s.draw = 0;
    const float at = arc(s, part), up = smooth(clamp(m.draw, 0, 1));
    Grasp g = mix(Grasp{{.20f, -.26f, -.40f}, {-.10f, -.05f, .99f}}, Grasp{{.20f, -.30f, .44f}, {.42f, .06f, .90f}}, up);
    if (m.swing > 0) { const auto &cut = CUTS[2]; g = mix(g, at < 0 ? mix(cut[0], cut[1], smooth(at + 1)) : mix(cut[1], cut[2], at), part); }
    const Vec hand = q.at(g.hand), f = q.turn(g.dir);
    fist(k, RIGHT, right, hand, f, b.l * -.6f - b.u, b);
    const Vec edge = k.pose[RIGHT + 2].x * (1 / k.s), l = unit(cross(edge, f)), u = cross(f, l);
    gfx::piece(gfx::Prop(gfx::P_SWORD + (far < 4 * gfx::ease ? 0 : far < 10 ? 1 : 2)), hand + f * .05f, f * .92f, l * .7f, u * .55f, light);
    const float swing = sinf(m.phase * 2 * PI + PI) * clamp(m.speed / 1.2f, 0, 1);
    if (m.ride) armTo(k, LEFT, left, q.at({.34f, .10f, -.42f}), b.f - b.u * .3f, b.u + b.l * .4f, b.l * .8f - b.u);
    else armTo(k, LEFT, left, q.at({-.02f + .16f * swing, .26f, -.52f}), unit(b.f * (.15f + .25f * swing) - b.u), b.l, b.l * .5f - b.f * .8f);
}

// Zauberer: der Stab in der Rechten, die Linke greift in die Luft
void holdStaff(Skeleton &k, const Soldier &m, const Frame &b, const Frame &ribs, Vec left, Vec right, float time, float light) {
    const Vec up{0, 0, 1};
    const float rise = clamp(fmaxf(m.draw, m.swing), 0, 1), c = rise * rise * (3 - 2 * rise);
    const Vec at = ::mix(ribs.at({.36f, -.36f, -.12f}), ribs.at({.42f, -.28f, .24f}), c);
    const Vec f = unit(up + b.f * (.08f + .30f * c) + b.l * (.03f * sinf(time * 1.3f))), l = unit(cross(b.f * -1, f)), u = cross(f, l);
    fist(k, RIGHT, right, at, f, b.l * -1 - up * .7f, b);
    const Vec palm = ::mix(ribs.at({.20f, .34f, -.42f}), ribs.at({.52f, .30f, .20f + .04f * sinf(time * 9)}), c), dir = unit(::mix(b.f * .5f - up, b.f + up * .7f, c));
    armTo(k, LEFT, left, palm - dir * .085f, dir, b.f * -c + b.l * (1 - c), b.l - up * .6f);
    const Vec o = at + f * .30f;
    gfx::piece(gfx::P_LANCE, o, f * .72f, l * 1.3f, u * 1.3f, light);
    const Vec tip = o + f * .56f;
    const uint32_t tone = m.ours ? 0xd0e8ff : 0xa048ff;
    const float beat = .5f + .5f * sinf(time * 5);
    gfx::glow(tip, .45f + 1.1f * c, uint32_t(110 + 30 * beat + 115 * c) << 24 | tone);
    gfx::glow(tip, .14f + .16f * c, 0xffffffff);
    if (c > .1f) gfx::glow(palm + b.f * .15f, .55f * c, 0xff000000 | tone);
}

void leg(Skeleton &k, int at, Vec root, Vec ankle, Vec knee, const Frame &foot) {
    Vec bow = joint(root, ankle, k.bind[at].length * k.s, k.bind[at + 1].length * k.s, knee);
    k.span(at, root, bow, knee);
    k.span(at + 1, bow, ankle, knee);
    Frame f = foot;
    f.o = ankle;
    k.set(at + 2, f);
}
}  // namespace

// Liegen, Knien am Verletzten, am Spieß hängen: alles aus derselben Haltung
// gerechnet, damit Übergänge weich bleiben.
// Krone oder Helm, hängt am Kopf
void crest(const Soldier &m, const Frame &head, float far, float light) {
    const Frame t = bend(head, 0, .05f);
    if (m.kind == Soldier::KING) gfx::piece(m.ours ? gfx::P_CROWN : far < 6 ? gfx::P_CROWN2 : gfx::P_CROWN2_FAR, t.at(m.ours ? Vec{.02f, 0, .20f} : Vec{.02f, 0, .125f}), t.f, t.l, t.u, light);
    else if (m.ours && m.look & 2) gfx::piece(gfx::Prop(gfx::P_HELM + (far > 2.6f * gfx::ease)), t.at({.025f, 0, -.055f}), t.f, t.l, t.u, light);
}

// Die Waffe fällt neben ihn
void dropped(const Soldier &m, Vec forward, float light) {
    const Vec l{-forward.y, forward.x, 0};
    Vec p = m.pos + l * .8f;
    p.z = world.height(p.x, p.y) + .05f;
    const Vec x = unit(forward + l * .5f);
    if (m.kind == Soldier::MUSKET) gfx::piece(gfx::Prop(gfx::P_BESS + (length(p - gfx::camera) < 5 ? 1 : 2)), p, x, Vec{-x.y, x.x, 0}, {0, 0, 1}, light);
    else if (m.kind == Soldier::SWORD || m.kind == Soldier::KING || m.kind == Soldier::OFFICER) gfx::piece(gfx::Prop(gfx::P_SWORD + 1), p, x, Vec{-x.y, x.x, 0}, {0, 0, 1}, light);
    else if (m.kind == Soldier::AXE) gfx::piece(gfx::Prop(gfx::P_AXE + 1), p, x, {0, 0, 1}, Vec{x.y, -x.x, 0}, light);
    else if (m.kind == Soldier::PIKE) gfx::piece(gfx::Prop(gfx::P_LANCE + 1), p, x, Vec{-x.y, x.x, 0}, {0, 0, 1}, light);
    else if (m.kind == Soldier::ARCHER) gfx::piece(gfx::P_BOW_FAR, p, Vec{-x.y, x.x, 0}, {0, 0, 1}, x, light);
    else gfx::piece(gfx::P_SPEAR_FAR, p + x * .8f, x, Vec{-x.y, x.x, 0}, {0, 0, 1}, light);
}

// Wer tot liegt, rührt sich nicht mehr: Seine Haltung wird einmal gerechnet und
// aufgehoben, bis sich etwas an ihm ändert. In der Belagerung liegen viele.
struct Rest {
    struct Key {
        const Soldier *who = nullptr;
        gfx::Model model{};
        float v[11]{};
        bool operator==(const Key &o) const { return who == o.who && model == o.model && !memcmp(v, o.v, sizeof v); }
    } key;
    Pose pose[17];
    Frame head;
} resting[12];
int restNext;

Rest::Key restKey(const Soldier &m, gfx::Model model) {
    return {&m, model, {m.pos.x, m.pos.y, m.pos.z, m.yaw, m.side, m.speed, m.phase, m.warn, m.draw, m.swing, m.stun}};
}

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }

// Rotröcke, Kontinentale und Bauern teilen sich ein Netz
Mat uniform(const Soldier &m, gfx::Model model) {
    if (gfx::modern) return M_KNIGHT;
    if (!gfx::future && (m.kind == Soldier::MUSKET || m.kind == Soldier::OFFICER)) return !m.ours ? M_KNIGHT : m.look & 1 ? M_ARTUS : M_NORMAN;
    return Mat(int(M_KNIGHT) + int(model) - int(gfx::G_KNIGHT));
}

gfx::Model citizen(int look) {            // neon::Walker::look
    static constexpr gfx::Model who[] = {gfx::G_MAN, gfx::G_ARTUS, gfx::G_WOMAN, gfx::G_NORMAN, gfx::G_KNIGHT};
    if (gfx::ringed) return look == 4 ? gfx::G_MERLIN : look == 3 ? gfx::G_MORCANT : look == 2 ? gfx::G_ARTUS : look ? gfx::G_WOMAN : gfx::G_MAN;      // ring::Unit::look
    return who[look % 5];
}

// Läufer: der Rumpf hängt zwischen vier Beinen, deren Füße neon.cpp setzt.
// Das Netz ist im Maßstab der Vorlage; auf die Höhe des Spiels wird es gestreckt.
void drawStrider(const neon::Strider &w, float time) {
    const float s = 1.42f, far = length(w.pos - gfx::camera), t = w.fall;
    const float down = t <= 0 ? 0 : t < 1.9f ? .55f * (t / 1.9f) * (t / 1.9f) + .06f * sinf(t * 17) : 1;
    const float drop = down * (w.tall - 1.7f);
    if (!gfx::visible(w.pos + Vec{0, 0, w.tall * .6f}, 7) || gfx::hidden(w.pos, 3, w.tall + 2)) return;
    Skeleton k(gfx::G_HORSE, s);
    const float c = cosf(w.yaw), n = sinf(w.yaw), hum = sinf(time * 2.1f);
    Frame b{w.pos + Vec{0, 0, w.tall - drop}, {c, n, 0}, {-n, c, 0}, {0, 0, 1}};
    b = roll(bend(b, 0, (w.burst > 0 ? .10f : .02f * hum) - w.hit * .06f - down * .32f), down * .38f + .02f * sinf(time * 1.3f));
    const Vec mid = (k.bind[0].head + k.bind[0].tail) * .5f;
    Frame hull = b;
    hull.o = b.at((k.bind[0].head - mid) * s);
    k.set(0, hull);
    for (int q = 0; q < 2; ++q) {                        // die beiden Gewehre ziehen nach
        Frame g = b;
        g.o = b.at((k.bind[1 + q].head - mid) * s);
        k.set(1 + q, bend(g, 0, -.12f + .05f * sinf(time * 3 + q)));
    }
    for (int q = 0; q < 4; ++q) {
        const int at = 3 + q * 2;
        // Reihenfolge im Netz: vorn links, vorn rechts, hinten links, hinten rechts, wie in Strider::foot
        const Vec root = b.at((k.bind[at].head - mid) * s);
        Vec foot = w.foot[q] + unit(w.foot[q] - w.pos) * (down * 1.6f);
        const Vec out = unit(Vec{foot.x - w.pos.x, foot.y - w.pos.y, 0}), knee = joint(root, foot, k.bind[at].length * s, k.bind[at + 1].length * s, out * (1 - .5f * down) + Vec{0, 0, 1.15f});
        k.span(at, root, knee, out + Vec{0, 0, 1});
        k.span(at + 1, knee, foot, out);
    }
    const float light = gfx::lightAt(w.pos) * (w.fall > 1.9f ? .35f : 1);
    ground(&w, w.pos, k, b.f, {-n, c, 0}, 3, 3);
    gfx::skin(M_HORSE, gfx::G_HORSE, far < 22 * gfx::ease ? 0 : far < 55 * gfx::ease ? 1 : 2, k.pose, light, far > 12);
}

void drawSoldier(const Soldier &m, float time, const Heli &heli) {
    const bool enemy = m.who == ENEMY, lying = m.fall > 0, ride = m.ride && !gfx::modern, aboard = m.ride && gfx::modern, still = lying || ride, cyber = gfx::future && enemy, gi = gfx::modern && enemy && m.ours, fritz = gfx::modern && enemy && !m.ours, falk = fritz && m.kind == Soldier::OFFICER;
    // In Kapitel 8 geht jeder mit hängenden Armen, solange er nicht kämpft
    const auto kind = gfx::modern ? Soldier::RIFLEMAN : cyber ? m.kind == Soldier::FOLK || !m.fight ? Soldier::FOLK : Soldier::RIFLEMAN : m.kind;
    const Vec at = ride ? heli.at(m.pos) : m.pos;
    if (!(ride ? gfx::visible(at + heli.u * .45f + heli.f * .15f, .75f) : gfx::visible(at + Vec{0, 0, .9f}, 1.6f)) || (!ride && gfx::hidden(at, 1, 2.2f))) return;
    const bool sitting = m.sitting, hurt = sitting && !ride;
    const bool melee = (!gfx::modern && !cyber && m.melee()), mage = kind == Soldier::MAGE, folk = kind == Soldier::FOLK, whole = fritz || cyber || (enemy && kind >= Soldier::SWORD);      // whole: ein Netz samt Kopf
    const bool line = kind == Soldier::MUSKET || kind == Soldier::OFFICER, charge = line && m.group == 2;
    const bool native = enemy && kind > Soldier::RIFLEMAN && kind < Soldier::SWORD, high = kind == Soldier::PRIEST;
    const gfx::Model model = cyber ? m.kind == Soldier::FOLK ? citizen(m.look) : gfx::ringed ? m.look == 3 ? gfx::G_MORCANT : gfx::G_ARTUS : !m.ours ? gfx::G_KNIGHT : m.woman ? gfx::G_WOMAN : gfx::G_NORMAN : falk ? gfx::G_NORMAN : fritz ? gfx::G_KNIGHT : gi ? gfx::G_ARTUS : line && enemy ? gfx::G_KNIGHT : high ? gfx::G_PRIEST : folk ? m.woman ? gfx::G_WOMAN : gfx::G_MAN : mage ? m.ours ? gfx::G_MERLIN : gfx::G_MABON : melee && enemy ? kind == Soldier::KING ? m.ours ? gfx::G_ARTUS : gfx::G_MORCANT : m.ours ? gfx::G_KNIGHT : gfx::G_NORMAN : native ? gfx::G_WARRIOR : enemy ? gfx::G_ENEMY : gfx::G_SOLDIER;
    Skeleton k(model, 1);
    const bool rests = (melee || line || fritz || cyber) && whole && m.fall >= 1 && m.pain == 0 && !m.lost && k.n == 17;
    if (rests) for (const Rest &r : resting) if (r.key == restKey(m, model)) {
        memcpy(k.pose, r.pose, sizeof r.pose);
        const float far = length(at - gfx::camera), light = gfx::lightAt(at) * (1 - .62f * m.burnt) * (far > 25 && !cyber ? fritz ? 1.25f : 1.6f : 1);
        const Vec f{cosf(m.yaw), sinf(m.yaw), 0};
        if (!m.pinned && flat(at, gfx::camera) < gfx::shadowReach) ground(&m, at, k, f, {-f.y, f.x, 0}, .8f, .45f, m.side * -1.3f, true);
        const int level = far < (kind == Soldier::KING ? 3.6f : 2.4f) * gfx::ease && &m == gfx::closest ? 0 : far < 6.5f * gfx::ease && (far <= gfx::fine || (cyber && gfx::ease > .9f)) ? 1 : far < (model == gfx::G_NORMAN || line || fritz ? 14 : 30) * gfx::ease ? 2 : 3;
        gfx::pale = m.undead;
        gfx::skin(uniform(m, model), model, far > 28 ? 3 : level, k.pose, light, gfx::inFront(at + Vec{0, 0, .5f}, 1.6f));
        gfx::pale = false;
        if (melee && far < 26) crest(m, r.head, far, light);
        if (far < 24 && !(cyber && folk)) { if (fritz || cyber) gfx::prop(gfx::P_AK_FAR, grounded(m.pos + Vec{-f.y, f.x, 0} * .75f + f * .3f) + Vec{0, 0, .06f}, unit(f + Vec{-f.y, f.x, 0} * .6f), Vec{f.y, -f.x, .15f}, light); else dropped(m, f, light); }
        return;
    }
    float c = cosf(m.yaw), s = sinf(m.yaw), breath = sinf(time * (hurt ? 2.6f : 1.7f));
    float go = clamp(m.speed / 1.2f, 0, 1), run = clamp((m.speed - 1.8f) / 3, 0, 1), beat = m.phase * 2 * PI;
    float ready = m.ready * (1 - m.fall), dead = m.fall * (1 - m.pain), writhe = m.pain * m.fall * sinf(time * 5.3f + m.yaw);
    Frame b{at, {c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    if (ride) b = {at, heli.f * c + heli.l * s, heli.l * c - heli.f * s, heli.u};
    const Vec flatForward = b.f;
    if (lying) {                                    // kippt um die Füße, federt nicht, liegt etwas gedreht
        float q = m.fall * m.fall * (3 - 2 * m.fall);
        b = bend(b, 0, m.side * q * 1.50f);
        b.o = at + b.u * 0 - flatForward * (m.side * q * .55f) + Vec{0, 0, .13f * q};
        b = roll(b, q * (.25f * sinf(m.yaw * 9) + writhe * .35f));
    }
    const Vec up = b.u;

    // Rumpf: im Anschlag steht die linke Schulter vorn
    const float stance = kind == Soldier::ARCHER ? -1.05f : high || mage || kind == Soldier::OFFICER ? -.12f : folk ? 0 : kind == Soldier::SPEAR ? -.62f - .5f * m.draw + .5f * m.swing : -.62f;
    float side = stance * ready * (1 - run * .6f), lean = 0;
    if (charge) side = -.62f, lean = m.swing > 0 && m.swing < .55f ? .12f : 0;
    if (melee) {                                    // der Rumpf dreht sich in den Hieb
        float part;
        const float at = arc(m, part), turn = kind == Soldier::PIKE ? .25f : m.cut == 2 ? 0 : m.cut ? -.55f : .55f;
        side = (-.42f + turn * at * part) * ready * (1 - run * .4f);
        lean = (m.cut == 2 || kind == Soldier::PIKE ? .14f : .04f) * -at * part - (at > -1) * .06f * part;
        lean += .10f * m.warn + clamp(m.stun, 0, 1) * (.12f + .06f * sinf(time * 7 + m.phase * 5));
    }
    float hip = k.bind[HIPS].head.z, slump = m.pinned ? 1 : 0;
    float low = sitting ? hip - .13f : .015f + m.crouch * (1 - m.fall) * .36f + run * .05f - fabsf(sinf(beat)) * (.03f + .03f * run) * go + slump * .16f;
    Frame hips = b;
    hips.o = b.at({sitting ? -.05f : -m.crouch * (1 - m.fall) * .10f, 0, hip - low});
    hips = bend(hips, side * .45f + sinf(beat) * .08f * go, hurt ? .30f : ride ? .05f : -.03f - .10f * run - m.crouch * .22f * (1 - m.fall) - slump * .12f + lean * .5f);
    k.set(HIPS, hips);
    float curl = m.pain * m.fall * (-.28f - .12f * sinf(time * 3.1f)) * (m.lost & 1 ? 1 : -.35f), sag = slump * -.18f;
    Frame a = k.hang(hips, HIPS, SPINE, side * .3f - sinf(beat) * .08f * go + writhe * .15f, (hurt ? -.12f : -.03f * ready - .04f * run - m.crouch * .06f) + breath * .006f * (1 - dead) + curl + sag + lean);
    k.set(SPINE, a);
    Frame ribs = k.hang(a, SPINE, RIBS, side * .25f - sinf(beat) * .05f * go, (hurt ? -.16f : -.05f * ready) + breath * .008f * (1 - dead) + curl + sag);
    k.set(RIBS, ribs);
    // Der Kopf hält den Blick, auch wenn sich der Rumpf dreht
    float look = sitting ? sinf(time * .45f) * .25f : -side * .5f + (1 - ready) * (1 - m.fall) * sinf(time * .45f) * .28f + dead * .5f * m.side + writhe * .5f;
    float nod = hurt ? .04f : ride ? .03f : m.crouch * .13f * (1 - m.fall) + .02f + .07f * run - slump * .42f - dead * .1f + m.pain * m.fall * .25f * sinf(time * 4.1f);
    a = k.hang(ribs, RIBS, THROAT, look * .4f, nod);
    const float cheek = kind == Soldier::RIFLEMAN || kind == Soldier::MUSKET ? ready : 0;
    a = roll(a, .10f * cheek);                      // Wange an den Kolben
    k.set(THROAT, a);
    a = roll(k.hang(a, THROAT, FACE, look * .6f, nod + m.pitch * ready * .7f - .06f * cheek), .12f * cheek);
    k.set(FACE, a);
    const Frame head = a;

    float stride = mix(1.4f, 2.5f, run) * go, duty = mix(.6f, .42f, run);
    Vec knees[2];
    for (int q = 0; q < 2; ++q) {
        int l = THIGH + q * 3, sgn = q ? -1 : 1;
        Vec root = hips.at(k.bind[l].head - k.bind[HIPS].head), rest = k.bind[l + 2].head;
        if (ride) {                               // Unterschenkel hängen senkrecht
            leg(k, l, root, melee || line ? b.at({.20f, sgn * .36f, -.56f}) : b.at({.46f, sgn * .16f, -.30f}), b.f + up * .3f + b.l * (melee || line ? sgn * .5f : 0), b);
        } else if (hurt) {
            Vec foot = b.at({q ? .68f : .50f, sgn * .15f, .09f});
            leg(k, l, root, foot, q ? up + b.f * .2f : up, bend(b, q ? -.35f : .1f, q ? .75f : 0));
        } else if (lying) {                         // Beine folgen dem Körper, im Schmerz zieht er sie an
            float draw = m.pain * (.22f + .16f * sinf(time * 4.3f + q * 2)) + dead * (q ? .10f : .02f);
            leg(k, l, root, b.at({rest.x + draw * 1.1f, rest.y + sgn * .10f * m.fall, rest.z + draw}), b.f + b.l * (sgn * .4f), bend(b, sgn * .3f * m.fall, -.5f * m.fall));
        } else {
            float ph = m.phase + q * .5f;
            ph -= floorf(ph);
            float sw = ph < duty ? 0 : (ph - duty) / (1 - duty), lift = sinf(sw * PI) * go;
            float x = (ph < duty ? .5f - ph / duty : sw - .5f) * stride * duty;
            x += (1 - go) * (sgn * .13f * ready + m.crouch * (sgn * .24f)) - slump * (q ? .22f : .08f);
            Vec foot = b.at({rest.x + x, rest.y * (1 - .3f * run), 0});
            if (m.climb > 0) {                          // Sprosse um Sprosse
                const float step = m.phase * 2 - floorf(m.phase * 2), high = (int(m.phase * 2) + q) & 1 ? .30f : .30f - .30f * step;
                leg(k, l, root, at + flatForward * .16f + b.l * (sgn * .13f) + Vec{0, 0, high + rest.z}, b.f + b.l * (sgn * .5f), b);
                knees[q] = k.pose[l + 1].o;
                continue;
            }
            foot.z = (aboard ? m.pos.z : world.height(foot.x, foot.y)) + rest.z + lift * mix(.12f, .30f, run) + (1 - go) * m.crouch * (q ? .10f : 0);
            float toe = ph < duty ? clamp(ph / duty - .6f, 0, 1) * 1.1f * go : (1 - sw * 1.3f) * .8f * go;
            if (q) toe = mix(toe, .8f, m.crouch * (1 - go));
            leg(k, l, root, foot, b.f, bend(b, (1 - go) * sgn * .18f, -toe));
        }
        knees[q] = k.pose[l + 1].o;
    }

    // Gewehr: im Anschlag vor dem Auge, sonst schräg vor dem Bauch
    Vec left = ribs.at(k.bind[LEFT].head - k.bind[RIBS].head), right = ribs.at(k.bind[RIGHT].head - k.bind[RIBS].head);
    Frame gun{};
    const bool old = kind != Soldier::RIFLEMAN && !lying && !hurt && !m.pinned;     // Bogen, Speer, Stab
    bool armed = !hurt && !(aboard && m.who == WHITLOCK && !m.look) && !(ride && m.who == KOWALSKI) && !old;
    const float reach = length(at - gfx::camera);
    const bool maimed = ((m.lost & 4) || (gfx::future && !enemy && !m.fight)) && !lying;         // irrt umher, die Waffe ist fort
    if (maimed) armed = false;
    if (m.climb > 0 || ((folk || maimed) && !lying)) for (int q = 0; q < 2; ++q) {
        const float sgn = q ? -1 : 1, swing = sinf(beat + (q ? 0 : PI)), scared = folk ? clamp((m.speed - 3) * .5f, 0, 1) : 0;
        const Vec shoulder = q ? right : left;
        if (m.climb > 0) { armTo(k, q ? RIGHT : LEFT, shoulder, at + flatForward * .34f + b.l * (sgn * .22f) + Vec{0, 0, 1.52f + .22f * swing}, up + b.f * .3f, b.f * -1, b.l * sgn - up); continue; }
        const Vec down = ribs.at({.06f + .20f * swing * go, sgn * .30f, -.52f + .05f * fabsf(swing) * go}), high = ribs.at({.26f + .08f * swing, sgn * .24f, .28f});      // auf der Flucht über dem Kopf
        const Vec hand = mix(down, high, scared), dir = unit(mix(b.f * (.25f + .3f * swing * go) - up, up + b.f * .4f, scared));
        armTo(k, q ? RIGHT : LEFT, shoulder, hand, dir, b.l * sgn, b.l * (sgn * .5f) - b.f * .8f);
    } else if (old && line) kind == Soldier::OFFICER ? holdSabre(k, m, b, left, right, gfx::lightAt(at), reach) : holdMusket(k, m, b, ribs, left, right, gfx::lightAt(at), reach);
    else if (old && mage) holdStaff(k, m, b, ribs, left, right, time, gfx::lightAt(at));
    else if (old && melee) holdMelee(k, m, b, left, right, gfx::lightAt(at), reach);
    else if (old) holdNative(k, m, b, ribs, left, right, k.pose[FACE].o + up * .085f + b.f * .05f, time, gfx::lightAt(at), reach);
    else if (hurt) {
        Vec thigh = k.pose[THIGH + 3].o + k.pose[THIGH + 3].x * (k.bind[THIGH].length * .62f);
        Vec d = unit(b.f * .7f + b.l * .3f - up * .25f), e = unit(b.f * .6f + b.l * .5f - up * .35f);
        armTo(k, RIGHT, right, thigh + up * .13f - b.f * .02f - d * .09f, d, up, b.l * -1 - b.f * .4f);
        armTo(k, LEFT, left, b.at({.06f, .36f, .07f}) - e * .09f, e, up, b.l - b.f * .8f);
    } else if (!armed) {                            // Pilot: Knüppel und Hebel
        armTo(k, RIGHT, right, b.at({.40f, -.06f, .34f}), b.f - up * .4f, up - b.l * .3f, b.l * -1 - up);
        armTo(k, LEFT, left, b.at({.26f, .30f, .16f}), b.f - up * .5f, up, b.l - up * .6f);
    } else if (lying || m.pinned) {
        // Waffe liegt daneben; Hände am Stumpf, am Gesicht oder schlaff
        armed = !m.pinned && m.pain == 0 && m.fall < .5f;
        float q = m.pinned ? 1 : m.fall;
        for (int h = 0; h < 2; ++h) {
            float sgn = h ? -1 : 1;
            Vec shoulder = h ? right : left;
            Vec limp = m.pinned ? shoulder - Vec{0, 0, .50f} + b.f * .10f : ribs.at({.10f + h * .16f, sgn * (.52f - h * .1f), .22f - h * .3f});
            Vec grab = m.lost & 1 ? knees[1] + b.f * .10f + up * (h * .06f) : k.pose[FACE].o + b.f * .20f + up * .07f + b.l * (sgn * .06f);
            Vec to = mix(ribs.at({.30f, sgn * .06f, -.10f}), mix(limp, grab + b.f * (.05f * sinf(time * 7 + h * 2)), m.pinned ? 0 : m.pain), q);
            armTo(k, h ? RIGHT : LEFT, shoulder, to, m.pinned ? Vec{0, 0, -1} : unit(to - shoulder), m.pinned ? b.l * sgn : b.f, b.l * sgn - b.f * .3f);
        }
    }
    if (armed) {
        float cp = cosf(m.pitch), sp = sinf(m.pitch);
        Vec aim = b.f * cp + up * sp, eye = k.pose[FACE].o + up * .085f + b.f * .05f;
        Vec rest = ride ? b.f * .35f + b.l * .5f + up * .8f : b.f * .62f + b.l * .62f - up * (.42f - .2f * run);
        Vec f = unit(mix(rest, aim, ready)), l = unit(cross(mix(up * .9f - b.l * .15f, up, ride ? 0 : ready), f));
        gun = {{}, f, l, cross(f, l)};
        gun.o = mix(ribs.at({.20f, -.12f, .02f}), eye + aim * (.25f - m.flash * .5f) - gun.u * .105f - gun.l * .045f, ready);
        if (!lying) holdRifle(k, gun, left, right);
    }

    // Abgerissene Glieder: Knochen auf einen Punkt zusammengezogen, darüber der Stumpf
    struct { int bit, bone, parts; } limb[] = {{1, THIGH + 3, 2}, {2, THIGH, 2}, {4, LEFT, 2}};
    float far = length(at - gfx::camera), light = gfx::lightAt(at) * (1 - .62f * m.burnt) * (enemy && !gi && !cyber && far > 25 && !folk && !mage ? fritz ? 1.25f : native ? 1.15f : 1.6f : 1);     // fern heller, damit man sie findet
    for (auto &q : limb) if (m.lost & q.bit) {
        const Pose stump = k.pose[q.bone + 1];
        for (int e = 1; e <= q.parts; ++e) k.pose[q.bone + e] = {stump.o, stump.x * .02f, stump.y * .02f, stump.z * .02f};
        if (far < 30) gfx::prop(gfx::P_STUMP, stump.o - unit(k.pose[q.bone].x) * .015f, unit(k.pose[q.bone].x), unit(k.pose[q.bone].z), light);
    }

    if ((m.lost || m.pinned) && far < 40) {         // Blut unter den Verletzten
        Vec o = m.pinned ? at : k.pose[m.lost & 1 ? THIGH + 3 : LEFT].o, r = flatForward * .8f, t = Vec{-s, c, 0} * .6f;
        Corner q[4];
        for (int i = 0; i < 4; ++i) {
            Vec e = o + r * (i & 1 ? 1 : -1) + t * (i & 2 ? 1 : -1);
            e.z = world.height(e.x, e.y) + .035f;
            q[i] = {e, float(i & 1), float(i >> 1), 0xd0400404};
        }
        gfx::strip(M_SHADOW, q, 4);
    }
    static const char ids[24] = {};
    if (!ride && !aboard && !m.pinned && flat(at, gfx::camera) < gfx::shadowReach) ground(enemy ? static_cast<const void *>(&m) : &ids[int(m.who)], at, k, flatForward, {-s, c, 0}, sitting || lying ? .8f : .45f, .45f, m.fall * m.side * -1.3f);
    const int level = gfx::ringed && cyber ? far < 2.2f * gfx::ease && &m == gfx::closest ? 0 : far < (gfx::ease > .9f ? 6.5f : 3.4f * gfx::ease) ? 1 : far < fmaxf(7.5f * gfx::ease, 6) ? 2 : 3 : gi && gfx::cramped && lying ? far < 3 ? 2 : 3 : gi ? !gfx::cramped && far < 2 * gfx::ease && &m == gfx::closest ? 0 : far < (gfx::cramped ? 1.8f : 4.5f) * gfx::ease && far <= gfx::fine ? 1 : far < (gfx::cramped ? 3.6f : 9) * gfx::ease ? 2 : 3 : whole ? far < (kind == Soldier::KING ? 3.6f : 2.4f) * gfx::ease && &m == gfx::closest ? 0 : far < 6.5f * gfx::ease && (far <= gfx::fine || (cyber && gfx::ease > .9f)) ? 1 : far < (model == gfx::G_NORMAN || folk || line || fritz || cyber ? 14 : 30) * gfx::ease ? 2 : 3 : far < (native ? 3 : enemy ? 5 : melee ? 1.9f : 3.6f) * gfx::ease && (!native || &m == gfx::closest) ? 0 : far < (native ? 10 : 12) * gfx::ease ? 1 : 2;
    const bool ahead = gfx::inFront(at + Vec{0, 0, still ? .5f : .9f}, 1.6f);
    const int kin = int(reinterpret_cast<uintptr_t>(&m) / sizeof(Soldier) & 1);
    if (gfx::colossal > 0) {                           // als Lichtbild über den Dächern
        const float g = gfx::colossal;
        for (int q = 0; q < k.n; ++q) { Pose &p = k.pose[q]; p = {at + (p.o - at) * g, p.x * g, p.y * g, p.z * g}; }
        gfx::skin(M_HOLO, model, 1, k.pose, light, false);
        return;
    }
    gfx::pale = m.undead;
    gfx::skin(gi ? M_ARTUS : whole ? uniform(m, model) : high ? M_PRIEST : native ? Mat(M_WARRIOR + kin) : enemy ? M_ENEMY : m.who == RUIZ ? M_RUIZ : M_SOLDIER, model, enemy && far > 28 ? 3 : level, k.pose, light, ahead);
    gfx::pale = false;
    if (m.undead && far < 45 && m.fall < .6f) for (int q = -1; q < 2; q += 2) gfx::glow(head.at({.115f, q * .033f, .085f}), far < 8 ? .045f : .09f, 0xff60ffe0);
    // Jeder hat sein eigenes Gesicht, die Gegner zwei im Wechsel
    const int face = gi ? 1 + ((m.look + kin) & 3) : high ? 9 : native ? 7 + kin : enemy ? int(ENEMY) + kin : int(m.who);
    if (melee && enemy && far < 26) crest(m, head, far, light);
    if (far < (gi ? 30 : 60) && !whole) gfx::skin(Mat(M_HEAD + face), gfx::Model(gfx::G_HEAD + face), level, k.pose, light, ahead);
    if (hurt) {
        const Pose &t = k.pose[THIGH + 3];
        gfx::prop(gfx::P_BANDAGE, t.o + t.x * (k.bind[THIGH].length * .62f), unit(t.x), unit(t.z), light);
        gfx::prop(gfx::P_RADIO, b.at({.02f, .62f, 0}), b.f * .9f + b.l * .43f, up, light);
    }
    if (native && !melee && far < 22) {                       // Kopfschmuck: Raptorschädel oder Federn
        if (high) gfx::piece(far < 5 * gfx::ease ? gfx::P_HEADDRESS : gfx::P_HEADDRESS_FAR, head.at({.035f, 0, .165f}), bend(head, 0, .12f).f * 1.02f, head.l * 1.25f, bend(head, 0, .12f).u * .95f, light);
        for (int n = high ? -3 : -kin; n <= (high ? 3 : kin); ++n) {
            const Vec x = unit(head.u * (high ? 1.f : .9f) - head.f * .55f + head.l * (n * (high ? .30f : .22f))), y = unit(cross(head.f, x));
            gfx::piece(gfx::P_FEATHER, head.at({-.085f, n * .022f, high ? .20f : .155f}) + x * (high ? .13f : .04f), x * (high ? 1.1f : .72f), cross(x, y) * .8f, y * (high ? 1.1f : .9f), light);
        }
    }
    const bool close = far < (fritz ? 7 * gfx::ease * gfx::ease : 7);      // im Bunker stehen ein Dutzend auf einmal da, jedes Gewehr zählt
    // Die Augen der Diener: blau, solange sie dienen
    if (cyber && !gfx::ringed && model == gfx::G_KNIGHT && !lying && far < 60) gfx::glow(head.at({.13f, 0, .10f}), far < 8 ? .10f : .10f + far * .004f, m.fight || m.warn > 0 ? 0xffff2818 : 0xff50c8ff);
    if (kind != Soldier::RIFLEMAN) {
        if (lying && far < 24 && !folk && !mage) dropped(m, flatForward, light);
        if (rests) {
            Rest &r = resting[restNext++ % 12];
            r.key = restKey(m, model);
            memcpy(r.pose, k.pose, sizeof r.pose);
            r.head = head;
        }
        return;
    }
    const bool tommy = gi && (m.look + kin) % 5 == 2;
    const gfx::Prop weapon = gfx::modern && !fritz ? tommy ? gfx::Prop(gfx::P_SWORD + !close) : gfx::Prop(gfx::P_BESS + (!gfx::cramped && far < 3 * gfx::ease && &m == gfx::closest ? 0 : far < (gfx::cramped ? 1.8f : 4.5f) * gfx::ease && far <= gfx::fine ? 1 : 2)) : enemy || gfx::future ? close ? gfx::P_AK : gfx::P_AK_FAR : close ? gfx::P_RIFLE : gfx::P_RIFLE_FAR;
    if (armed && !lying) {
        if (far > 24) gfx::line(gun.o - gun.f * .3f, gun.o + gun.f * .6f, .03f, 0xff181410);     // nur noch ein Strich
        else gfx::prop(weapon, gfx::modern ? gun.o + gun.u * .03f : gun.o, gun.f, gun.u, light);
        if (m.flash > 0 && cyber) { gfx::glow(gun.o + gun.f * .5f + gun.u * .034f, .8f, m.ours ? 0xff50d8ff : 0xffff4028); gfx::glow(gun.o + gun.f * .5f + gun.u * .034f, .3f, 0xffffffff); }
        else if (m.flash > 0) gfx::muzzle(gun.o + gun.f * .84f + gun.u * .034f, enemy ? .7f : .5f);
    } else if ((lying || m.pinned) && far < 24) {   // fallen gelassen
        Vec p = m.pos + Vec{-s, c, 0} * .75f + flatForward * .3f;
        p.z = world.height(p.x, p.y) + .06f;
        gfx::prop(weapon, p, unit(flatForward + Vec{-s, c, 0} * .6f), Vec{s, -c, .15f}, light);
    }
    if (rests) {
        Rest &r = resting[restNext++ % 12];
        r.key = restKey(m, model);
        memcpy(r.pose, k.pose, sizeof r.pose);
        r.head = head;
    }
}

// Ein Glied für sich: alle anderen Knochen schrumpfen auf den Stumpf
void drawLimb(Vec at, Vec x, Vec z, int kind, float light) {
    Skeleton k(gfx::G_ARTUS, 1);
    const int bone = kind ? LEFT + 1 : THIGH + 4;
    for (int q = 0; q < k.n; ++q) k.pose[q] = {at, x * .02f, cross(z, x) * .02f, z * .02f};
    const Frame a{at, x, cross(z, x), z};
    // Der Knochen liegt entlang x, das Ende schließt an wie in der Ruhestellung
    const Vec along = unit(k.bone(bone)), up = k.bind[bone].up, across = cross(up, along);
    k.pose[bone] = {at, x, a.l, z};
    const Vec v = k.bind[bone + 1].head - k.bind[bone].head, w = unit(k.bone(bone + 1)), n = k.bind[bone + 1].up;
    auto turn = [&](Vec q) { return x * dot(q, along) + a.l * dot(q, across) + z * dot(q, up); };
    const Vec f = turn(w), u = turn(n);
    k.pose[bone + 1] = {at + turn(v), f, cross(u, f), u};
    gfx::skin(M_ARTUS, gfx::G_ARTUS, length(at - gfx::camera) < 9 ? 1 : 2, k.pose, light, gfx::inFront(at, .7f));
    gfx::prop(gfx::P_STUMP, at + x * .015f, x * -1, z, light);
}

// Wachhund: Galopp, Sprung an die Kehle, Sturz. Dieselbe Knochenfolge wie beim Pferd.
void drawDog(const shore::Dog &d, float time) {
    if (!gfx::visible(d.pos + Vec{0, 0, .5f}, 1)) return;
    Skeleton k(gfx::G_HORSE, 1);
    const float c = cosf(d.yaw), s = sinf(d.yaw), beat = d.phase * 2 * PI, go = clamp(d.speed / 5, 0, 1) * (d.leap > 0 ? .2f : 1), dead = d.health <= 0 ? smooth(clamp(d.fall * 2.6f, 0, 1)) : 0;
    const float air = d.leap > 0 ? sinf(clamp(d.leap, 0, 1) * PI) : 0, bark = d.wait > 0 ? fmaxf(sinf(time * 11), 0) : 0;
    const float rock = sinf(beat) * .17f * go, tall = k.bind[PELVIS].head.z;
    Frame b{d.pos, {c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    const Vec foot = b.o;
    b.o.z += .09f * (.5f + .5f * sinf(beat + 1.2f)) * go + air * .34f;
    b = bend(b, 0, rock * (1 - air) + air * .26f - bark * .03f);
    if (dead > 0) { b = roll(b, dead * 1.45f * d.side); b.o = b.o + Vec{0, 0, .12f * dead} - b.l * 0; }
    Frame hips = b;
    hips.o = b.at(k.bind[PELVIS].head);
    hips = bend(hips, 0, -rock * 1.1f);
    k.set(PELVIS, hips);
    const Frame chest = k.hang(hips, PELVIS, CHEST, 0, rock * 1.5f);      // der Rücken arbeitet mit
    k.set(CHEST, chest);
    Frame a = chest;
    int from = CHEST;
    for (int q = NECK; q <= SKULL; ++q) {
        a = k.hang(a, from, q, dead * .12f, -rock * .38f - .13f * go + (q == SKULL ? .28f * go + .12f * bark : 0) - .10f * dead);
        from = q;
        k.set(q, a);
    }
    a = hips;
    from = PELVIS;
    for (int q = TAIL; q < TAIL + 5; ++q) { a = k.hang(a, from, q); from = q; k.set(q, a); }
    const float reach = tall * 1.15f;
    for (int q = 0; q < 4; ++q) {
        const bool front = q > 1;
        const int at = HIND + q * 3;
        constexpr float when[4] = {0, .10f, .46f, .58f}, duty = .28f;
        float ph = d.phase + when[q];
        ph -= floorf(ph);
        const float sw = ph < duty ? 0 : (ph - duty) / (1 - duty), swing = smooth(sw);
        float x = (ph < duty ? .5f - ph / duty : swing - .5f) * reach * go, lift = sinf(sw * PI) * go * tall * (front ? .42f : .34f);
        const Vec sole = k.bind[at + 2].tail, root = (front ? chest : hips).at(k.bind[at].head - k.bind[front ? CHEST : PELVIS].head);
        if (front) { x += air * tall * .75f; lift += air * tall * .5f; } else x -= air * tall * .5f;
        x += dead * (front ? .12f : -.08f) * (q & 1 ? 1.f : .3f);
        Vec paw = b.at({sole.x + x, sole.y, sole.z + lift + dead * .06f});
        if (dead <= 0 && air <= 0) paw.z = foot.z + sole.z + lift;
        const Frame shin = bend({paw, b.f, b.l, b.u}, 0, -lift / tall * (front ? 2.4f : 1.8f));
        Vec ankle = paw - shin.turn(k.bone(at + 2));
        // Ellbogen nach hinten, Knie nach vorn; das Sprunggelenk steckt im untersten Knochen
        const Vec toward = b.f * (front ? -1.f : 1.f), knee = joint(root, ankle, k.bind[at].length, k.bind[at + 1].length, toward);
        k.span(at, root, knee, b.f);
        k.span(at + 1, knee, ankle, b.f);
        k.set(at + 2, {ankle, shin.f, shin.l, shin.u});
    }
    const float far = length(d.pos - gfx::camera), light = gfx::lightAt(d.pos);
    ground(&d, d.pos, k, b.f, Vec{-s, c, 0}, .62f, .24f);
    gfx::skin(M_HORSE, gfx::G_HORSE, far < 3 * gfx::ease ? 0 : far < 8 * gfx::ease ? 1 : far < 20 * gfx::ease ? 2 : 3, k.pose, light, gfx::inFront(d.pos + Vec{0, 0, .5f}, 1));
}

// Pferd im Galopp, darauf ein Reiter mit eingelegter Lanze. Im brechenden Eis
// sinkt das Pferd mit der Hinterhand zuerst und schlägt mit den Vorderbeinen.
void drawRider(const Rider &r, float time) {
    if (!gfx::visible(r.pos + Vec{0, 0, 1.4f}, 2.2f)) return;
    Skeleton k(gfx::G_HORSE, 1);
    const float c = cosf(r.yaw), s = sinf(r.yaw), beat = r.phase * 2 * PI, go = clamp(r.speed / 6, 0, 1), sink = clamp(r.sink * 1.6f, 0, 1);
    const float rock = sinf(beat) * .10f * go;
    Frame b{r.pos, {c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    if (r.sink <= 0) b.o.z = world.height(r.pos.x, r.pos.y);
    b.o.z += .10f * (.5f + .5f * sinf(beat + 1.2f)) * go;
    const Vec foot = b.o;
    b = roll(bend(b, 0, rock + sink * .55f), sink * r.side * .35f);
    Frame hips = b;
    hips.o = b.at(k.bind[PELVIS].head);
    hips = bend(hips, 0, -rock * .5f);
    k.set(PELVIS, hips);
    const Frame chest = k.hang(hips, PELVIS, CHEST, 0, rock * .9f);
    k.set(CHEST, chest);
    Frame a = chest;
    int from = CHEST;
    const float wild = sink * sinf(time * 11 + r.phase * 6);
    for (int q = NECK; q <= SKULL; ++q) {           // der Hals gleicht das Schaukeln aus
        a = k.hang(a, from, q, wild * .12f, -rock * .38f - .05f * go + sink * (q == SKULL ? -.1f : .12f));
        from = q;
        k.set(q, a);
    }
    a = hips;
    from = PELVIS;
    for (int q = TAIL; q < TAIL + 5; ++q) {
        a = k.hang(a, from, q, .10f * sinf(time * 5 - q * .8f), .16f * go - .05f * sinf(beat - q * .5f) * go);
        from = q;
        k.set(q, a);
    }
    for (int q = 0; q < 4; ++q) {
        const bool front = q > 1;
        const int at = HIND + q * 3;
        constexpr float when[4] = {0, .12f, .42f, .56f}, duty = .30f;
        float ph = r.phase + when[q];
        ph -= floorf(ph);
        const float sw = ph < duty ? 0 : (ph - duty) / (1 - duty), swing = smooth(sw);
        float x = (ph < duty ? .5f - ph / duty : swing - .5f) * 1.25f * go, lift = sinf(sw * PI) * go;
        if (sink > 0) { x = mix(x, .5f * sinf(time * 9 + q * 1.8f), sink); lift = mix(lift, front ? 1.5f : .2f, sink); }
        const Vec sole = k.bind[at + 2].tail, root = (front ? chest : hips).at(k.bind[at].head - k.bind[front ? CHEST : PELVIS].head);
        Vec hoof = b.at({sole.x + x, sole.y, 0});
        if (sink <= 0) hoof.z = foot.z;
        hoof.z += lift * (front ? .52f : .38f);
        const Frame shin = bend({hoof, b.f, b.l, b.u}, 0, -lift * (front ? 1.3f : .9f));
        Vec ankle = hoof - shin.turn(k.bone(at + 2));
        const Vec toward = b.f * (front ? 1.f : -1.f), knee = joint(root, ankle, k.bind[at].length, k.bind[at + 1].length, toward);
        k.span(at, root, knee, b.f);
        k.span(at + 1, knee, ankle, b.f);
        k.set(at + 2, {ankle, shin.f, shin.l, shin.u});
    }
    const float far = length(r.pos - gfx::camera), light = gfx::lightAt(r.pos);
    if (r.sink <= 0) ground(&r, r.pos, k, b.f, b.l, 1.3f, .45f);
    gfx::skin(M_HORSE, gfx::G_HORSE, far < 3.2f * gfx::ease ? 0 : far < 12 * gfx::ease && far <= gfx::fine + 1.5f ? 1 : far < 32 * gfx::ease ? 2 : 3, k.pose, light, gfx::inFront(r.pos + Vec{0, 0, 1}, 2.2f));
    if (gfx::sabres && r.hit) return;               // das Pferd läuft leer weiter
    // Der Reiter sitzt wie sonst jemand im Hubschrauber: sein Ort gilt im Sattel
    Heli saddle;
    const Frame seat = bend(b, 0, -rock * .6f - .06f * go);
    saddle.pos = b.at((k.bind[PELVIS].head + k.bind[CHEST].head) * .5f + Vec{.02f, 0, .02f}) + b.u * (.04f * sinf(beat + 2.2f) * go);
    saddle.f = seat.f; saddle.l = seat.l; saddle.u = seat.u;
    Soldier m;
    m.who = ENEMY;
    m.kind = gfx::sabres ? Soldier::OFFICER : r.king ? Soldier::KING : Soldier::PIKE;
    m.active = m.ride = m.sitting = true;
    m.ready = r.king ? .8f : 1 - sink;
    m.stun = sink;
    m.draw = gfx::sabres ? .9f : r.king ? .8f : 0;
    m.cut = 2;
    m.look = uint8_t(r.phase * 4);
    drawSoldier(m, time, saddle);
}

// Das kleine Volk und seine Aufseher in Kapitel 7. Knochen wie beim Menschen,
// die Kleinen haben dahinter noch drei für den Schwanz. `size`: der Kapitän ist größer.
void drawImp(const last::Imp &m, float time, float size) {
    const bool big = m.big, dead = m.health <= 0;
    const float seed = m.look * 1.7f + m.side * 3, s = (big ? 1.f : 1.14f) * size, tall = big ? 2.4f * s : 1.1f * s;
    if (!gfx::visible(m.pos + Vec{0, 0, tall * .5f}, tall) || gfx::hidden(m.pos, tall * .6f, tall)) return;
    const gfx::Model model = m.herd ? gfx::G_MABON : big ? gfx::G_NORMAN : gfx::G_KNIGHT;
    Skeleton k(model, s);
    const float c = cosf(m.yaw), n = sinf(m.yaw), beat = m.phase * 2 * PI;
    const float go = clamp(m.speed / (big ? 1.2f : .9f), 0, 1), run = clamp((m.speed - 2) / 2.4f, 0, 1);
    const float down = dead ? smooth(clamp(m.fall * 2.6f, 0, 1)) : m.trip > 0 ? smooth(clamp(fminf(1.45f - m.trip, m.trip) * 5, 0, 1)) : 0;
    const bool panic = !dead && (m.mode == last::Imp::PANIC || m.mode == last::Imp::FLEE), serve = m.mode == last::Imp::SERVE;
    const float ready = m.ready * (1 - down), land = world.height(m.pos.x, m.pos.y), hop = m.lift > 0 && m.lift < .38f ? sinf(m.lift / .38f * PI) * .32f : 0;
    const bool flying = m.pos.z > land + .3f;            // im Strahl nach oben
    const float crouch = !dead && !panic && m.awake && !big && m.speed < .4f ? .5f * (1 - m.ready) : 0, tremble = serve || panic ? sinf(time * 31 + seed) * .012f : 0;
    const Vec flatForward{c, n, 0};
    Frame b{m.pos + Vec{0, 0, hop}, flatForward, {-n, c, 0}, {0, 0, 1}};
    b = roll(b, sinf(beat) * (big ? .025f : .10f) * go + tremble);       // watschelt
    if (flying) b = roll(bend(b, 0, .35f * sinf(time * 1.7f + seed)), .5f * sinf(time * 2.3f + seed * 2));
    if (down > 0) {
        const float side = dead ? m.side : -1;           // wer stolpert, fällt aufs Gesicht
        b = bend(b, 0, side * down * 1.5f);
        b.o = b.o - flatForward * (side * down * .25f * tall) + Vec{0, 0, (big ? .24f : .17f) * s * down};
        b = roll(b, down * .3f * sinf(seed * 5));
    }
    const float leg0 = k.bind[THIGH].head.z * s, breath = sinf(time * (panic ? 9 : 2.4f) + seed);
    Frame hips = b;
    hips.o = b.at(Vec{k.bind[HIPS].head.x, 0, k.bind[HIPS].head.z} * s - Vec{0, 0, crouch * leg0 * .5f + (big ? .05f : .015f) - fabsf(sinf(beat)) * .10f * leg0 * go});
    const float lean = down > 0 ? 0 : -(big ? .04f : .06f) - (big ? .16f : .24f) * run - crouch * .3f - (serve ? .10f : 0) + (m.flash > 0 ? .06f : 0);
    const float turn = big ? -.40f * ready : -.18f * ready;
    hips = bend(hips, turn * .4f + sinf(beat) * .12f * go, lean * .5f);
    k.set(HIPS, hips);
    Frame a = k.hang(hips, HIPS, SPINE, turn * .3f - sinf(beat) * .12f * go, lean * .3f + breath * .008f);
    k.set(SPINE, a);
    const Frame ribs = k.hang(a, SPINE, RIBS, turn * .3f - sinf(beat) * .10f * go, lean * .2f + breath * .012f);
    k.set(RIBS, ribs);
    // Die Kleinen schauen ruckartig umher und werfen beim Schnattern den Kopf
    const float glance = floorf(time * 1.3f + seed), look = down > 0 ? .4f * sinf(seed * 7) * down : ready > .5f ? -turn * .8f : (big ? .35f * sinf(time * .6f + seed) : .55f * sinf(glance * 12.9f)) * (panic ? 1.3f : 1);
    const float yell = !dead && !big ? fmaxf(sinf(time * 13 + seed * 3), 0) * (panic ? .22f : m.voice > 2.4f && m.awake ? .12f : .03f) : 0, nod = down > 0 ? .2f * down : -lean * .8f + yell;
    a = k.hang(ribs, RIBS, THROAT, look * .4f, nod * .5f);
    k.set(THROAT, a);
    a = k.hang(a, THROAT, FACE, look * .6f, nod * .5f);
    k.set(FACE, a);

    const float cycle = big ? 1.9f : m.speed > 2.5f ? 1.15f : .8f, duty = big ? mix(.58f, .42f, run) : mix(.46f, .30f, run);
    for (int q = 0; q < 2; ++q) {
        const int l = THIGH + q * 3;
        const float sgn = q ? -1.f : 1.f;
        const Vec root = hips.at((k.bind[l].head - k.bind[HIPS].head) * s), rest = k.bind[l + 2].head * s;
        if (down > 0 || flying) {                       // strampelt noch ein wenig
            const float kick = flying || !dead ? sinf(time * 14 + q * PI) : sinf(time * 17 + q * 2) * clamp(1.2f - m.fall, 0, 1);
            leg(k, l, root, b.at({rest.x + (.10f + .22f * kick) * leg0, rest.y * 1.3f, rest.z + .15f * leg0}), b.f, bend(b, sgn * .3f, -.4f));
            continue;
        }
        float ph = m.phase + q * .5f;
        ph -= floorf(ph);
        const float sw = ph < duty ? 0 : (ph - duty) / (1 - duty), up = sinf(sw * PI) * go;
        const float x = (ph < duty ? .5f - ph / duty : sw - .5f) * cycle * duty * go + (1 - go) * sgn * (big ? .16f * ready : .05f);
        Vec foot = b.at({rest.x + x, rest.y, 0});
        foot.z = world.height(foot.x, foot.y) + hop + rest.z + up * leg0 * mix(.22f, .42f, run);
        const float toe = ph < duty ? clamp(ph / duty - .6f, 0, 1) * go : (1 - sw * 1.3f) * .7f * go;
        leg(k, l, root, foot, b.f, bend(b, sgn * .2f * (1 - go), -toe));
    }

    const float far = length(m.pos - gfx::camera), light = gfx::lightAt(m.pos);
    const Vec shoulder[2] = {ribs.at((k.bind[LEFT].head - k.bind[RIBS].head) * s), ribs.at((k.bind[RIGHT].head - k.bind[RIBS].head) * s)};
    const float palm_ = k.bind[LEFT + 2].length * s * .55f;
    auto reach = [&](int q, Vec at, Vec dir, Vec up, Vec elbow) { dir = unit(dir); armTo(k, q ? RIGHT : LEFT, shoulder[q], at - dir * palm_, dir, up, elbow); };
    if (m.armed && !panic && down <= 0 && !flying) {
        const float lower = 1 - ready;
        const Vec f = unit(mix(b.f * .7f + b.l * .55f - b.u * .45f, flatForward + b.u * .02f, ready)), l = unit(cross({0, 0, 1}, f)), u = cross(f, l);
        const float kick = m.flash * (big ? .9f : .6f);
        const Vec o = ribs.at((big ? Vec{.46f, -.16f, .02f} : Vec{.30f, -.06f, -.10f}) * s) - f * kick - Vec{0, 0, lower * (big ? .16f : .05f)};
        if (big) {
            reach(1, o - u * .04f - f * .02f, f + u * .25f, l * -1, b.l * -1 - b.u * .7f);
            reach(0, o + f * .24f - u * .05f, f + l * -.35f, l, b.l * .7f - b.u);
            if (far < 40) gfx::piece(far < 5 && !gfx::ringed ? gfx::P_PLASMA : gfx::P_PLASMA_FAR, o, f * 1.35f, l * 1.5f, u * 1.35f, light);
        } else {
            reach(1, o + u * .05f - f * .06f, f + u * .2f, l * -1, b.l * -1 - b.u * .5f);
            reach(0, o + f * .13f + u * .05f, f - l * .3f, l, b.l * .8f - b.u * .6f);
            if (far < 30) gfx::prop(gfx::ringed ? gfx::Prop(gfx::P_SWORD + (far > 4)) : far < 4 ? gfx::P_AK : gfx::P_AK_FAR, o, f, u, light);
        }
        if (m.flash > 0) gfx::glow(o + f * (big ? .75f : .30f) + u * .1f, big ? .85f : .5f, big ? 0xffe060ff : 0xff70ffa0);
    } else for (int q = 0; q < 2; ++q) {
        const float sgn = q ? -1.f : 1.f, wave = sinf(time * 15 + q * 2.1f + seed), swing = sinf(beat + (q ? 0 : PI)) * go;
        const float w = big ? .34f : .30f, arm = (k.bind[LEFT].length + k.bind[LEFT + 1].length) * s;
        if (down > 0) reach(q, shoulder[q] + b.l * (sgn * arm * .9f) + b.u * (arm * .5f) + Vec{0, 0, dead ? 0 : .05f * wave}, b.l * sgn + b.u * .4f, b.f, b.f * -1);
        else if (serve) {                                // drückt zitternd Knöpfe
            const float tap = fmaxf(sinf(time * 4.1f + q * 2.6f), 0);
            reach(q, b.at({.46f, sgn * (.16f + .08f * sinf(time * 1.7f + q)), .56f + .09f * tap}), b.f - b.u * .3f, b.u, b.l * sgn - b.u * .4f);
        } else if (panic || flying) reach(q, shoulder[q] + b.u * (arm * (.85f + .1f * wave)) + b.l * (sgn * w * (.5f + .3f * wave)) + b.f * .06f, b.u + b.l * (sgn * .4f * wave), b.f * -1, b.l * sgn);
        else reach(q, shoulder[q] - b.u * (arm * .85f) + b.f * (.05f + .16f * swing) * s + b.l * (sgn * .10f * s), b.f * (.4f + .3f * swing) - b.u, b.l * sgn, b.l * (sgn * .5f) - b.f);
    }
    if (dead && m.armed && far < 18) {                   // die Waffe liegt daneben
        Vec p = m.pos + b.l * (.7f * tall);
        p.z = world.height(p.x, p.y) + .05f;
        gfx::prop(big ? gfx::P_PLASMA_FAR : gfx::ringed ? gfx::Prop(gfx::P_SWORD + 1) : gfx::P_AK_FAR, p, unit(flatForward + Vec{-n, c, 0} * .7f), Vec{n, -c, .2f}, light);
    }

    int from = HIPS;
    a = down > 0 ? bend(hips, 0, (dead ? m.side : -1) * down * -1.45f) : hips;      // wer liegt, dem liegt auch der Schwanz
    for (int q = 17; q < k.n; ++q) {                     // Schwanz: hält das Gleichgewicht, peitscht in der Angst
        a = k.hang(a, from, q, sinf(time * (panic ? 9 : 2.2f) + beat * go - (q - 17) * .8f + seed) * (panic ? .30f : .16f) * (1 - (dead ? down : 0)), (q == 17 ? -lean * .6f - .12f * crouch : .04f) + (down > 0 ? 0 : .03f * breath));
        from = q;
        k.set(q, a);
    }
    if (!flying) ground(&m, m.pos, k, flatForward, {-n, c, 0}, big ? .7f * s : .5f * s, big ? .5f * s : .30f * s, down * m.side * -.4f * tall, dead && m.fall > 1.4f);
    const float near = far / size;
    const int level = big ? near < 2.6f * gfx::ease ? 0 : near < 8 * gfx::ease ? 1 : near < 19 * gfx::ease ? 2 : 3 : near < 1.7f * gfx::ease ? 0 : near < 5 * gfx::ease ? 1 : near < 12 * gfx::ease ? 2 : 3;
    gfx::skin(m.herd ? M_MABON : big ? M_NORMAN : M_KNIGHT, model, level, k.pose, light, gfx::inFront(m.pos + Vec{0, 0, tall * .5f}, tall));
}
