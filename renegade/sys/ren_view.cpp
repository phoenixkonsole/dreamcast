// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_view.h"
#include "ren_sound.h"
#include <cstdio>
#include <cstring>

Options options = {GDI, 6, 1, 20, false, 5, 6};

namespace {
// tools/convert.py: the letters, then HUD
enum { FONT, LOGO, LOGO_NOD, RETICLE, SMOKE, FIRE1, FIRE2, SPARKS, TRACER, GLOW };
constexpr int kLegs = 11, kGunBone = 14, kOwnGunBone = 26, kParticles = 160, kBeams = 24;
enum { STAND, FORWARD, BACKWARD, LEFT, RIGHT, JUMP, CROUCH, CROUCHED };

struct Looks { int anim, before; float frame, frameBefore, blend, smooth; Vec at; } looks[kActors];
struct Particle { Vec at, speed; float size, grow, age, life; uint32_t rgb; uint8_t material, mode; float turned; } particles[kParticles];
struct Beam { Vec from, to; float age, life, wide; uint32_t rgb; bool laser; } beams[kBeams];
int nextParticle, nextBeam, said, icons[32];
float boarded;
int rode;
float doorOpen[32], hurtShown, shake, bob, kick;
char shown[5][64];
int shownCount;
float shownAge[5];
Mat bones[64], gunBones[24];

int styleRow(int style) { return style == 2 ? 1 : style == 3 ? 2 : style == 5 ? 3 : 0; }

Particle &particle(int material, Vec at, Vec speed, float size, float grow, float life, uint32_t rgb, int mode) {
    Particle &p = particles[nextParticle = (nextParticle + 1) % kParticles];
    return p = {at, speed, size, grow, 0, life, rgb, uint8_t(material), uint8_t(mode), random01() * 6};
}
Vec around(float r) { return {(random01() - .5f) * 2 * r, (random01() - .5f) * 2 * r, (random01() - .5f) * 2 * r}; }

void explosion(Vec at, float size) {
    for (int i = 0; i < 5; ++i) particle(i & 1 ? FIRE1 : FIRE2, at + around(size * .25f), around(1), size * .35f, size * .8f, .45f + random01() * .3f, 0xffffff, GLOWING);
    for (int i = 0; i < 4; ++i) particle(SMOKE, at + around(size * .3f), Vec{0, 0, 1.2f} + around(.5f), size * .3f, size * .5f, 1.6f + random01(), 0x605850, BLENDED);
    particle(GLOW, at, {0, 0, 0}, size * 1.1f, 0, .18f, 0xffd8a0, GLOWING);
    float far = length(at - match.actors[0].eye());
    if (far < 25) shake = larger(shake, (1 - far / 25) * .5f);
}

void figure(int number, float dt) {
    Actor &a = match.actors[number];
    Looks &l = looks[number];
    if (!a.active || a.ride >= 0) return;
    Vec at = a.body.at;
    // steps of a stair are smoothed
    if (length(at - l.at) > 2) { l.at = at; l.anim = l.before = -1; }
    l.at = {at.x, at.y, l.at.z + (at.z - l.at.z) * clamp(dt * 14, 0, 1)};
    int wanted;
    float rate = 1;
    if (a.dead > 0) wanted = game.moves[4 * kLegs + a.death];
    else {
        int legs = a.crouched ? CROUCH : STAND;
        float c = cosf(a.yaw), s = sinf(a.yaw), f = a.body.speed.x * c + a.body.speed.y * s, r = a.body.speed.x * s - a.body.speed.y * c, v = flat(a.body.speed);
        if (!a.body.ground && !a.crouched) legs = JUMP;
        else if (v > .6f) {
            legs = (a.crouched ? CROUCHED : FORWARD) + (fabsf(f) >= fabsf(r) ? (f > 0 ? 0 : 1) : (r < 0 ? 2 : 3));
            rate = clamp(v / (a.crouched ? 2.5f : 5.5f), .4f, 1.3f);
        }
        wanted = game.moves[styleRow(a.weapon().style) * kLegs + legs];
    }
    if (wanted != l.anim) { l.before = l.anim; l.frameBefore = l.frame; l.blend = l.anim < 0 ? 1 : 0; l.anim = wanted; l.frame = 0; }
    if (l.anim < 0) return;
    const Anim &anim = game.anims[l.anim];
    l.frame += dt * anim.rate * rate;
    int last = anim.frames - 1;
    if (last < 1) l.frame = 0;
    else if (a.dead > 0) l.frame = smaller(l.frame, last);
    else while (l.frame >= last) l.frame -= last;
    if (l.blend < 1) l.blend += dt * 7;
    if (!drawSees(l.at + Vec{0, 0, .9f}, 1.3f)) return;
    Vec eye = match.actors[0].eye();
    float far = length(l.at - eye);
    int detail = far < 7 ? 0 : far < 16 ? 1 : far < 34 ? 2 : 3;
    const Soldier &kind = a.kind();
    int model = kind.model[detail];
    Mat root = facing(a.yaw, 0, l.at);
    float tilt = a.dead > 0 ? 0 : a.pitch * .8f;
    pose(game.models[model].tree, l.anim, l.frame, root, bones, tilt);
    if (l.blend < 1 && l.before >= 0) {     // from the last movement to this one
        static Mat old[64];
        pose(game.models[model].tree, l.before, smaller(l.frameBefore, game.anims[l.before].frames - 1), root, old, tilt);
        int count = game.trees[game.models[model].tree].pivots;
        for (int i = 0; i < count; ++i) {
            Mat &m = bones[i];
            const Mat &o = old[i];
            float t = l.blend;
            m.x = unit(o.x + (m.x - o.x) * t);
            m.y = o.y + (m.y - o.y) * t;
            m.z = unit(cross(m.x, m.y));
            m.y = cross(m.z, m.x);
            m.at = o.at + (m.at - o.at) * t;
        }
    }
    drawModel(model, bones, false);
    const Weapon &w = a.weapon();
    if (w.held >= 0 && a.dead <= 0 && far < 60) {
        pose(game.models[w.held].tree, -1, 0, bones[kGunBone], gunBones);
        drawModel(w.held, gunBones, a.sinceFire < .05f);
    }
    if (a.sinceFire < .05f && far < 80 && !burns(a.weapons[a.hand]) && a.weapons[a.hand] != TIMED_C4)
        drawSprite(GLOW, bones[kGunBone].at + ahead(a.yaw, a.pitch) * .7f, .35f, 0xc0ffc060, GLOWING);
}

void vehicles(float dt) {
    static float puff;
    const Actor &me = match.actors[0];
    const Vec eye = me.eye();
    bool smokes = (puff += dt) > .09f;
    if (smokes) puff = 0;
    for (const Ride &r : match.rides) {
        if (!r.used || !drawSees(r.middle(), r.hull.half + 2.5f) || rideHidden(r, me)) continue;
        const Vehicle &v = r.data();
        float far = length(r.hull.at - eye);
        ridePose(r, bones);
        drawModel(v.model[far < 22 ? 0 : far < 55 ? 1 : 2], bones, r.sinceFire[0] < .06f || r.sinceFire[1] < .06f);
        if (!smokes || far > 90) continue;
        const Vec back_ = r.hull.at - Vec{cosf(r.hull.yaw), sinf(r.hull.yaw), 0} * r.hull.half;
        if (r.health < v.health * .5f) particle(SMOKE, r.middle() + around(.6f), Vec{0, 0, 1.6f} + around(.3f), .3f, .8f, 1.2f, r.health < v.health * .25f ? 0x282420 : 0x706860, BLENDED);
        if (r.health < v.health * .25f) particle(FIRE1, r.middle() + around(.7f), Vec{0, 0, 1.2f}, .35f, .3f, .4f, 0xffffff, GLOWING);
        if (fabsf(r.hull.speed) > 4 && r.hull.ground) particle(SMOKE, back_ + around(.8f) + Vec{0, 0, .3f}, {0, 0, .5f}, .35f, .9f, .7f, 0xd8dce0, BLENDED);        // snow
    }
}

void ownWeapon(const Camera &c, float dt) {
    Actor &a = match.actors[0];
    const Weapon &w = a.weapon();
    if (a.dead > 0 || w.own < 0) return;
    float moving = a.body.ground ? smaller(flat(a.body.speed) / 5.5f, 1) : 0;
    bob += dt * (1.5f + moving * 9);
    kick = a.sinceFire < .05f ? 1 : larger(0, kick - dt * 8);
    int state = 0;
    float frame = 0;
    auto shown = [&](int s) { return game.anims[w.hands[s]]; };
    if (a.entering > 0 && w.hands[3] >= 0) { state = 3; frame = (1 - a.entering / .4f) * (shown(3).frames - 1); }
    else if (a.reloading > 0 && w.hands[2] >= 0) { state = 2; frame = (1 - a.reloading / w.reload) * (shown(2).frames - 1); }
    else if (w.hands[1] >= 0 && a.sinceFire * shown(1).rate < shown(1).frames - 1) { state = 1; frame = a.sinceFire * shown(1).rate; }
    else if (w.hands[0] >= 0) { float n = shown(0).frames - 1; frame = n > 0 ? fmodf(match.time * shown(0).rate, n) : 0; }
    Mat camera = facing(c.yaw, c.pitch, c.eye);
    Vec offset = w.offset + Vec{-kick * .015f, sinf(bob) * .008f * moving, fabsf(cosf(bob)) * -.01f * moving + sinf(match.time * 1.6f) * .002f};
    camera.at = camera * offset;
    int hands = a.kind().hands;
    pose(game.models[hands].tree, w.hands[state], clamp(frame, 0, 999), camera, bones);
    drawModel(hands, bones, false, true);
    pose(game.models[w.own].tree, w.gun[state], clamp(frame, 0, 999), bones[kOwnGunBone], gunBones);
    drawModel(w.own, gunBones, a.sinceFire < .05f, true);
}

void doors(float dt) {
    for (size_t i = 0; i < game.doors.count && i < 32; ++i) {
        const Door &d = game.doors[i];
        const float *m = d.m;
        Mat place = {{m[0], m[4], m[8]}, {m[1], m[5], m[9]}, {m[2], m[6], m[10]}, {m[3], m[7], m[11]}};
        bool wanted = false;
        for (int k = 0; k < match.count; ++k) wanted |= match.actors[k].dead <= 0 && length(match.actors[k].body.at - place.at) < 3.6f;
        if (wanted && doorOpen[i] == 0) soundPlay(SND_DOOR, place.at, .7f, 25);
        doorOpen[i] = clamp(doorOpen[i] + (wanted ? dt * 3 : -dt * 2), 0, 1);
        if (!drawSees(place.at + Vec{0, 0, 1.5f}, 4) || length(place.at - match.actors[0].body.at) > 90) continue;
        const Model &model = game.models[d.model];
        pose(model.tree, d.anim, doorOpen[i] * (game.anims[d.anim].frames - 1), place, bones);
        drawModel(d.model, bones, false);
    }
}

void shotsAndFire(float dt) {
    for (const Shot &s : match.shots) {
        if (!s.used) continue;
        const Weapon &w = game.weapons[s.weapon];
        const bool shell = s.weapon > OBELISK && w.homing <= 0;
        if (w.missile >= 0) {
            Vec d = s.stuck ? s.speed : unit(s.speed);
            Mat m = facing(atan2f(d.y, d.x), atan2f(d.z, flat(d)), s.at);
            if (s.stuck) m = {m.y, m.z, m.x, m.at};         // flat on the wall
            pose(game.models[w.missile].tree, -1, 0, m, gunBones);
            drawModel(w.missile, gunBones, true);
        }
        if (s.stuck) { if (s.left - floorf(s.left) > .8f) drawSprite(GLOW, s.at + s.speed * .1f, .12f, 0xffff2010, GLOWING); }
        else if (shell) drawSprite(GLOW, s.at, .45f, 0xffffc070, GLOWING);
        else if (s.weapon != TIMED_C4) {
            particle(SMOKE, s.at + around(.05f), around(.2f), .08f, .35f, .6f, 0x909090, BLENDED);
            if (s.weapon != GRENADES) drawSprite(GLOW, s.at, .3f, 0xffffb060, GLOWING);
        }
    }
    for (Particle &p : particles) {
        if (p.age >= p.life) continue;
        p.age += dt;
        p.at += p.speed * dt;
        p.size += p.grow * dt;
        float left = 1 - p.age / p.life;
        if (left > 0) drawSprite(p.material, p.at, p.size, uint32_t(255 * (p.material == SMOKE ? left * .6f : smaller(1, left * 2))) << 24 | p.rgb, p.mode, p.turned);
    }
    for (Beam &b : beams) {
        if (b.age >= b.life) continue;
        b.age += dt;
        float left = clamp(1 - b.age / b.life, 0, 1);
        if (b.laser) {
            drawBeam(-1, b.from, b.to, b.wide * left, uint32_t(255 * left) << 24 | 0xff3018, GLOWING);
            drawBeam(-1, b.from, b.to, b.wide * .35f * left, uint32_t(255 * left) << 24 | 0xffd0c0, GLOWING);
        } else {                            // a short piece flies along
            Vec d = b.to - b.from;
            float far = length(d), at = b.age / b.life * far;
            if (far < 2) continue;
            d = d * (1 / far);
            drawBeam(TRACER, b.from + d * at, b.from + d * smaller(at + 4, far), b.wide, 0xffffffff, GLOWING);
        }
    }
}

uint32_t part(float p) { return p > .66f ? 0xff40e040 : p > .33f ? 0xfff0d020 : 0xfff03020; }

void bar(float x, float y, float w, float h, float value, uint32_t argb) {
    drawBox(x - 1, y - 1, w + 2, h + 2, 0x90000000);
    drawBox(x, y, w * clamp(value, 0, 1), h, argb);
}

void radar(const Actor &a) {
    constexpr float x = 66, y = 66, r = 50;
    static Vec circle[17];
    if (!circle[0].x) for (int i = 0; i < 17; ++i) circle[i] = {cosf(i * kPi / 8), sinf(i * kPi / 8), 0};
    for (int i = 0; i < 8; ++i) {           // a dark disc of stripes
        float h = 2 * r / 8, at = (i + .5f) / 4 - 1, w = sqrtf(1 - at * at) * r;
        drawBox(x - w, y - r + i * h, 2 * w, h, 0x50001808);
    }
    drawBox(x - 1, y - r, 2, 2 * r, 0x3040ff60);
    drawBox(x - r, y - 1, 2 * r, 2, 0x3040ff60);
    float c = cosf(a.yaw), s = sinf(a.yaw);
    auto dot_ = [&](Vec at, uint32_t argb, float size) {
        Vec d = at - a.body.at;
        float f = (d.x * c + d.y * s) * r / 70, side = (d.x * s - d.y * c) * r / 70, l = sqrtf(f * f + side * side);
        if (l > r - 3) { if (size < 5) return; f *= (r - 3) / l; side *= (r - 3) / l; }
        drawBox(x + side - size / 2, y - f - size / 2, size, size, argb);
    };
    for (int i = 0; i < kBuildings; ++i) if (match.buildings[i].alive) dot_(game.buildings[i].console, game.buildings[i].team == GDI ? 0xa0e0b020 : 0xa0e02020, 6);
    for (int i = 1; i < match.count; ++i) {
        const Actor &o = match.actors[i];
        if (o.dead > 0 || o.ride >= 0 || (o.team != a.team && o.sinceFire > 2 && length(o.body.at - a.body.at) > 25)) continue;
        dot_(o.body.at, o.team == GDI ? 0xffffd040 : 0xffff4030, 4);
    }
    for (const Ride &r : match.rides) {
        if (!r.used || (r.driver >= 0 && r.team != a.team && (rideHidden(r, a) || (r.sinceFire[0] > 3 && length(r.hull.at - a.body.at) > 45)))) continue;
        dot_(r.hull.at, r.driver < 0 && !r.harvester() ? 0xffa0a0a0 : r.team == GDI ? 0xffffd040 : 0xffff4030, 6);
    }
    dot_(a.body.at, 0xffffffff, 4);
}

void displays(float dt) {
    const Actor &a = match.actors[0];
    char line[96];
    const uint32_t tone = a.team == GDI ? 0xffffd860 : 0xffff7060;
    // sight, and what is in it
    int building, ride = -1;
    const Ride *own = a.ride >= 0 ? &match.rides[a.ride] : nullptr;
    Actor *other = a.dead > 0 ? nullptr : gameAim(a, own ? 200 : 120, building, ride);
    if (ride >= 0 && rideHidden(match.rides[ride], a)) { ride = -1; other = nullptr; }
    uint32_t sight = 0xc0ffffff;
    if (a.dead <= 0) {
        if (ride >= 0) {
            const Ride &r = match.rides[ride];
            const Vehicle &v = r.data();
            sight = r.driver < 0 && !r.harvester() ? 0xffe0e0e0 : r.team == a.team ? 0xff40ff40 : 0xffff3020;
            drawText(320 - textWide(v.name, .75f) / 2, 286, v.name, sight, .75f);
            bar(270, 308, 100, 5, (r.health + r.armour) / (v.health + v.armour), sight);
        } else if (other) {
            sight = other->team == a.team ? 0xff40ff40 : 0xffff3020;
            const char *name = other->kind().name;
            drawText(320 - textWide(name, .75f) / 2, 286, name, sight, .75f);
            bar(280, 308, 80, 5, (other->health + other->armour) / (other->kind().health + other->kind().armour), sight);
        } else if (building >= 0) {
            const BuildingData &d = game.buildings[building];
            uint32_t c = d.team == a.team ? 0xff40ff40 : 0xffff3020;
            drawText(320 - textWide(d.name, .75f) / 2, 286, d.name, c, .75f);
            bar(260, 308, 120, 5, match.buildings[building].health / d.health, match.buildings[building].alive ? part(match.buildings[building].health / d.health) : 0);
        }
        if (own && !a.guest && own->data().turret >= 0) {   // where the gun points already
            Mat gun[48];
            ridePose(*own, gun);
            const Vehicle &v = own->data();
            const Mat &m = gun[v.barrel >= 0 ? v.barrel : v.turret];
            float x, y;
            if (drawWhere(m.at + m.x * larger(20, length(own->aim - m.at)), x, y)) {
                if (game.weapons[v.weapon].homing > 0) y = 240;         // launchers always look up
                drawBox(x - 7, y - 1, 14, 2, 0xc0ffe080);
                drawBox(x - 1, y - 7, 2, 14, 0xc0ffe080);
            }
        }
        drawImage(RETICLE, 304, 224, 32, 32, sight);
        drawBox(319, 239, 2, 2, sight);
    }
    if (hurtShown > 0) { drawBox(0, 0, 640, 480, uint32_t(hurtShown * 110) << 24 | 0xc00000); hurtShown -= dt * 2; }
    radar(a);
    if (own) {
        const Vehicle &v = own->data();
        drawBox(18, 386, 190, 78, 0x60000000);
        drawText(24, 388, v.name, tone, .8f);
        snprintf(line, sizeof(line), "%d", int(ceilf(own->health)));
        drawText(24, 412, line, 0xffffffff);
        bar(78, 420, 122, 9, own->health / v.health, part(own->health / v.health));
        snprintf(line, sizeof(line), "%d", int(ceilf(own->armour)));
        drawText(24, 438, line, 0xffa0d0ff);
        bar(78, 446, 122, 9, own->armour / v.armour, 0xff4090f0);
        drawBox(452, 410, 170, 54, 0x60000000);
        snprintf(line, sizeof(line), "%d km/h", int(fabsf(own->hull.speed) * 3.6f));
        drawText(462, 412, line, 0xffffffff, .8f);
        if (a.guest) drawText(462, 438, "Passenger", tone, .8f);
        for (int i = 0; i < 2; ++i) {
            const int number = i ? v.second : v.weapon;
            if (number < 0 || a.guest) continue;
            const Weapon &w = game.weapons[number];
            const float y = 442 + i * 11, ready = own->reloading[i] > 0 ? 1 - own->reloading[i] / w.reload : w.clip > 1 ? float(own->clip[i]) / w.clip : 1;
            bar(462, y, 150, 6, ready, own->reloading[i] > 0 ? 0xffb0b0b0 : 0xffffc040);
        }
    } else {
        // health and armour
        drawBox(18, 410, 190, 54, 0x60000000);
        snprintf(line, sizeof(line), "%d", int(ceilf(a.health)));
        drawText(24, 412, line, 0xffffffff);
        bar(78, 420, 122, 9, a.health / a.kind().health, part(a.health / a.kind().health));
        snprintf(line, sizeof(line), "%d", int(ceilf(a.armour)));
        drawText(24, 438, line, 0xffa0d0ff);
        bar(78, 446, 122, 9, a.armour / a.kind().armour, 0xff4090f0);
        // weapon
        const Weapon &w = a.weapon();
        drawBox(452, 410, 170, 54, 0x60000000);
        int icon = icons[a.weapons[a.hand]];
        if (icon >= 0) {
            const float *uv = w.iconUv;         // left, top, right, bottom in points of a picture 128 wide
            drawImage(icon, 456, 412, 84, 50, 0xffffffff, uv[0] / 128, uv[1] / 128, uv[2] / 128, uv[3] / 128);
        }
        if (w.clip > 0) {
            snprintf(line, sizeof(line), "%d", a.clip[a.hand]);
            drawText(546, 410, line, a.clip[a.hand] * 4 < w.clip ? 0xffff6040 : 0xffffffff, 1.1f);
            if (a.stock[a.hand] >= 0) snprintf(line, sizeof(line), "/ %d", a.stock[a.hand]); else snprintf(line, sizeof(line), "/ --");
            drawText(546, 438, line, 0xffb0b0b0, .85f);
        }
        if (a.reloading > 0) bar(280, 330, 80, 5, 1 - a.reloading / w.reload, 0xffe0e0e0);
    }
    // credits, time, buildings
    snprintf(line, sizeof(line), "$%d", int(a.credits));
    drawText(622 - textWide(line), 14, line, tone);
    int left = int(larger(0, match.limit - match.time));
    snprintf(line, sizeof(line), "%d:%02d", left / 60, left % 60);
    drawText(622 - textWide(line, .85f), 38, line, 0xffffffff, .85f);
    snprintf(line, sizeof(line), "%d kills", a.kills);
    drawText(622 - textWide(line, .7f), 60, line, 0xffc0c0c0, .7f);
    for (int team = 0; team < 2; ++team) {
        float x = team == GDI ? 176.f : 338.f;
        drawImage(team == GDI ? LOGO : LOGO_NOD, team == GDI ? x - 28 : x + 112, 10, 24, 24, 0xffffffff);
        for (int i = 0; i < 5; ++i) {
            const BuildingState &b = match.buildings[team * 5 + i];
            bar(x + i * 22, 16, 18, 12, b.alive ? larger(.06f, b.health / game.buildings[team * 5 + i].health) : 0, part(b.health / game.buildings[team * 5 + i].health));
        }
    }
    // messages
    while (said < match.texts) {
        if (shownCount == 5) { memmove(shown, shown + 1, sizeof(shown[0]) * 4); memmove(shownAge, shownAge + 1, sizeof(float) * 4); --shownCount; }
        strcpy(shown[shownCount], match.text[said++ & 7]);
        shownAge[shownCount++] = 0;
    }
    for (int i = 0; i < shownCount; ++i) {
        shownAge[i] += dt;
        if (shownAge[i] < 6) drawText(20, 126 + i * 20, shown[i], uint32_t(255 * clamp(6 - shownAge[i], 0, 1)) << 24 | (tone & 0xffffff), .75f);
    }
    if (a.dead <= 0 && own) { if (match.time - boarded < 6) drawText(320 - textWide("Left: get out", .7f) / 2, 380, "Left: get out", 0xc0ffffff, .7f); }
    else if (int near_ = a.dead <= 0 ? rideNear(a) : -1; near_ >= 0) {
        snprintf(line, sizeof(line), match.rides[near_].driver >= 0 ? "Left: ride along in the %s" : "Left: get into the %s", match.rides[near_].data().name);
        drawText(320 - textWide(line, .7f) / 2, 380, line, 0xffffffff, .7f);
    } else if (a.dead <= 0 && gameAtHome(a)) drawText(320 - textWide("Left: refill    START: buy", .7f) / 2, 380, "Left: refill    START: buy", 0xc0ffffff, .7f);
    if (a.dead > 0) {
        snprintf(line, sizeof(line), "Back in %d", int(kBack + .99f - a.dead));
        drawText(320 - textWide(line) / 2, 330, line, 0xffffffff);
    }
    if (match.winner >= 0) {
        const char *who = match.winner == GDI ? "GDI wins" : "Nod wins";
        drawBox(0, 180, 640, 110, 0xa0000000);
        drawImage(match.winner == GDI ? LOGO : LOGO_NOD, 288, 190, 64, 64, 0xffffffff);
        drawText(320 - textWide(who, 1.3f) / 2, 252, who, 0xffffffff, 1.3f);
    }
}
}

void viewStart() {
    memset(static_cast<void *>(looks), 0, sizeof(looks));
    for (Looks &l : looks) l.anim = l.before = -1;
    memset(static_cast<void *>(particles), 0, sizeof(particles));
    memset(static_cast<void *>(beams), 0, sizeof(beams));
    memset(doorOpen, 0, sizeof(doorOpen));
    said = shownCount = 0;
    hurtShown = shake = 0;
    for (size_t i = 0; i < game.weapons.count && i < 32; ++i) {
        icons[i] = -1;
        for (size_t m = 0; m < game.materials.count; ++m) if (game.weapons[i].icon != kNone && game.materials[m].texture == game.weapons[i].icon) { icons[i] = int(m); break; }
    }
    soundHere(SND_START);
    soundLoop(SND_WIND, .12f);
    rode = -1;
}

// the own engine in the first place, then the nearest of the others that somebody drives
void engines(const Actor &me) {
    int near[4] = {me.ride, -1, -1, -1};
    float far[4] = {0, 80, 80, 80};
    for (int i = 0; i < int(sizeof(match.rides) / sizeof(match.rides[0])); ++i) {
        const Ride &r = match.rides[i];
        if (!r.used || i == me.ride || (r.driver < 0 && !r.harvester())) continue;
        const float d = length(r.hull.at - me.eye());
        for (int k = 1; k < 4; ++k) {
            if (d >= far[k]) continue;
            for (int n = 3; n > k; --n) { near[n] = near[n - 1]; far[n] = far[n - 1]; }
            near[k] = i; far[k] = d;
            break;
        }
    }
    static int slot[4] = {-1, -1, -1, -1};          // who keeps its voice
    for (int &s : slot) {
        bool on = false;
        for (int n : near) on |= n == s;
        if (!on) s = -1;
    }
    for (int n : near) {
        bool on = n < 0;
        for (int s : slot) on |= s == n;
        if (!on) for (int &s : slot) if (s < 0) { s = n; break; }
    }
    for (int k = 0; k < 4; ++k) {
        if (slot[k] < 0) { soundEngine(k, -1, 0, {}, 0, 1); continue; }
        const Ride &r = match.rides[slot[k]];
        const float part = clamp(fabsf(r.hull.speed) / larger(1, r.data().speed), 0, 1);
        const bool own = slot[k] == me.ride;
        // the owner changes with the vehicle, a place can be used again
        soundEngine(k, slot[k] * 16 + r.kind, r.data().sounds[1], own ? me.eye() : r.hull.at, own ? .34f : .5f, .85f + .4f * part);
    }
}

void viewEvents() {
    const Actor &me = match.actors[0];
    soundListener(me.eye(), me.yaw);
    static float before;
    engines(me);
    if (me.ride != rode) {
        rode = me.ride;
        boarded = match.time;
        before = 0;
    }
    float now = rode >= 0 ? match.rides[rode].health + match.rides[rode].armour : me.health + me.armour;
    if (now < before - .5f && me.dead <= 0) hurtShown = clamp(hurtShown + (before - now) * .02f, .25f, 1);
    before = now;
    for (int i = 0; i < match.eventCount; ++i) {
        const Event &e = match.events[i];
        switch (e.kind) {
        case EV_SOUND:
            if (e.who == 0) soundHere(e.number, e.number >= SND_STEP1 && e.number <= SND_STEP3 ? .25f : .8f);
            else soundPlay(e.number, e.from, e.number >= SND_STEP1 && e.number <= SND_STEP3 ? .3f : 1, e.number >= SND_STEP1 && e.number <= SND_STEP3 ? 18 : 110);
            break;
        case EV_SPEECH: soundSay(e.number); break;
        case EV_SHOT: {
            if (e.number == REPAIR_GUN) { particle(SPARKS, e.to, {0, 0, .5f}, .2f, .5f, .2f, 0x80c0ff, GLOWING); break; }
            if (burns(e.number)) break;
            Vec from = e.from;
            if (e.who == 0 && me.ride < 0) from += Vec{sinf(me.yaw) * .12f, -cosf(me.yaw) * .12f, -.12f};
            float far = length(e.to - from);
            beams[nextBeam = (nextBeam + 1) % kBeams] = {from, e.to, 0, larger(.03f, far / 350), .035f, 0xffffff, false};
            break;
        }
        case EV_FLAME: {
            if (e.number == FLAME_TANK) {
                for (int k = 0; k < 2; ++k) particle(k ? FIRE1 : FIRE2, e.from, e.to * 30 + around(1.5f), .25f, 2.6f, .8f, 0xffd0a0, GLOWING);
                break;
            }
            Vec from = e.from + e.to * .9f + Vec{sinf(match.actors[e.who].yaw) * .15f, -cosf(match.actors[e.who].yaw) * .15f, -.2f};
            for (int k = 0; k < 2; ++k) particle(k ? FIRE1 : FIRE2, from, e.to * 22 + around(1.2f), .12f, 1.8f, .55f, 0xffd0a0, GLOWING);
            break;
        }
        case EV_LASER: beams[nextBeam = (nextBeam + 1) % kBeams] = {e.from, e.to, 0, .5f, .35f, 0xff3018, true}; break;
        case EV_IMPACT:
            if (e.number == REPAIR_GUN) break;
            if (random01() < .5f) soundPlay(burns(e.number) ? -1 : random01() < .5f ? int(SND_DIRT) : int(SND_CLANG), e.from, .4f, 30);
            particle(SPARKS, e.from + e.to * .05f, e.to, .12f, .6f, .15f, 0xffe0b0, GLOWING);
            particle(SMOKE, e.from + e.to * .05f, e.to * .6f, .06f, .5f, .5f, 0xa09880, BLENDED);
            break;
        case EV_HIT:
            if (e.number != REPAIR_GUN) { soundPlay(SND_FLESH, e.from, .5f, 30); particle(SMOKE, e.from, {0, 0, .2f}, .06f, .6f, .25f, 0x901010, BLENDED); }
            break;
        case EV_BLAST: {
            const Weapon &w = game.weapons[e.number];
            explosion(e.from, e.number == WRECK ? 6 : e.number > OBELISK ? 3 : w.blastRadius > 0 ? w.blastRadius * .55f : 1);
            soundPlay(random01() < .5f ? SND_EXPLOSION : SND_EXPLOSION2, e.from, 1.2f, 160);
            break;
        }
        }
    }
    match.eventCount = 0;
}

void viewFrame(const Input &in, float dt, bool still, const Camera *other) {
    Actor &a = match.actors[0];
    static float high;
    Vec eye = a.eye();
    if (fabsf(eye.z - high) > 1.5f) high = eye.z;
    high += (eye.z - high) * clamp(dt * 16, 0, 1);
    eye.z = high;
    Camera c = {eye, in.yaw, in.pitch, 0, 75 * kPi / 180};
    if (a.ride >= 0) {                      // behind and above, what is ahead stays the aim
        const Hull &h = match.rides[a.ride].hull;
        const Vec back_ = ahead(in.yaw, in.pitch) * -(h.half * 1.3f + 3.5f);
        Hit hit;
        c.eye = eye + back_ * (worldRay(eye, eye + back_, SOLID_BODY, &hit) ? hit.part * .9f : 1);
    } else if (a.weapons[a.hand] == SNIPER && in.crouch && a.dead <= 0) c.fov = 24 * kPi / 180;
    if (a.dead > 0) {                       // looks at itself from above
        Vec back_ = ahead(a.yaw, 0) * -3.5f;
        c.eye = a.body.at + Vec{back_.x, back_.y, 2.6f};
        Hit hit;
        if (worldRay(a.body.at + Vec{0, 0, 1}, c.eye, SOLID_BODY, &hit)) c.eye = a.body.at + Vec{0, 0, 1} + (c.eye - a.body.at - Vec{0, 0, 1}) * (hit.part * .9f);
        c.yaw = a.yaw; c.pitch = -.5f;
    }
    if (shake > 0) { c.yaw += (random01() - .5f) * .05f * shake; c.pitch += (random01() - .5f) * .05f * shake; shake -= dt; }
    if (other) c = *other;
    drawBegin(c);
    if (still) dt = 0;
    for (int i = other || a.dead > 0 ? 0 : 1; i < match.count; ++i) figure(i, dt);
    vehicles(dt);
    doors(dt);
    shotsAndFire(dt);
    if (!other) { if (a.ride < 0) ownWeapon(c, dt); if (!still) displays(dt); }
}

namespace {
int row, buyRow, padRow;
bool controls;                              // the page is open
void choice(int number, int now, float y, const char *name, const char *value) {
    uint32_t c = number == now ? 0xffffd860 : 0xffd0d0d0;
    if (number == now) drawBox(140, y - 2, 360, 28, 0x60806020);
    drawText(156, y, name, c);
    drawText(484 - textWide(value), y, value, c);
}
int step(int v, unsigned keys, int low, int high) {
    if (keys & KEY_LEFT) --v;
    if (keys & (KEY_RIGHT | KEY_YES)) ++v;
    return v < low ? high : v > high ? low : v;
}
void settings(int number, int now, float y, unsigned keys) {        // two rows: turning, look
    if (now == number) options.speed = step(options.speed, keys, 1, 10);
    if (now == number + 1) options.inverted = step(options.inverted, keys, 0, 1);
    char text[8];
    snprintf(text, sizeof(text), "%d", options.speed);
    choice(number, now, y, "Turning", text);
    choice(number + 1, now, y + 30, "Look", options.inverted ? "Inverted" : "Normal");
}
void help(float y, const char *text) { drawText(320 - textWide(text, .7f) / 2, y, text, 0xffa0a0a0, .7f); }

void menuControls(unsigned keys) {
    static const char *const lines[][3] = {{"", "On foot", "In a vehicle"}, {"Stick", "look", "aim"}, {"Y, A", "forwards, back", "drive, reverse"},
        {"X, B", "left, right", "steer left, right"}, {"R", "fire, repair, place C4", "fire"}, {"L", "crouch, sniper: zoom", "second weapon"},
        {"Up", "jump", ""}, {"Down", "reload", ""}, {"Left", "refill, get in", "get out"}, {"Right", "next weapon", ""}, {"START", "buy, menu", "menu"}};
    if (keys & KEY_UP) padRow = (padRow + 2) % 3;
    if (keys & KEY_DOWN) padRow = (padRow + 1) % 3;
    if (keys) soundHere(SND_MENU, .5f);
    drawBox(60, 34, 520, 412, 0xb8000000);
    drawText(320 - textWide("Controls") / 2, 42, "Controls", 0xffffd860);
    float y = 72;
    for (auto &line : lines) {
        const bool head = !*line[0];
        drawText(80, y, line[0], 0xffffd860, .8f);
        drawText(164, y, line[1], head ? 0xffffffff : 0xffd0d0d0, .8f);
        drawText(392, y, line[2], head ? 0xffffffff : 0xffd0d0d0, .8f);
        y += 23;
    }
    settings(0, padRow, 332, keys);
    choice(2, padRow, 392, "Back", "");
    help(424, "D-pad: choose and change    B: back");
    if (keys & (KEY_NO | KEY_START) || (padRow == 2 && keys & KEY_YES)) controls = false;
}
}

void menuBackground(float time) {
    Camera c = {{-45 + sinf(time * .05f) * 8, -108 + cosf(time * .05f) * 8, 19}, time * .06f, -.08f, 0, 70 * kPi / 180};
    drawBegin(c);
}

bool menuMain(unsigned keys) {
    if (controls) { menuControls(keys); return false; }
    char text[32];
    if (keys & KEY_UP) row = (row + 8) % 9;
    if (keys & KEY_DOWN) row = (row + 1) % 9;
    if (keys & ~(KEY_START | KEY_NO)) soundHere(SND_MENU, .5f);
    if (row == 0) options.team = step(options.team, keys, 0, 1);
    if (row == 1) options.soldiers = step(options.soldiers, keys, 2, 10);
    if (row == 2) options.skill = step(options.skill, keys, 0, 2);
    if (row == 3) options.minutes = step(options.minutes / 5, keys, 2, 12) * 5;
    if (row == 6) options.music = step(options.music, keys, 0, 10);
    drawBox(120, 24, 400, 406, 0xb0000000);
    drawText(320 - textWide("Command & Conquer", 1) / 2, 36, "Command & Conquer", 0xffd0d0d0, 1);
    drawText(320 - textWide("RENEGADE", 1.7f) / 2, 58, "RENEGADE", 0xffffd860, 1.7f);
    drawText(320 - textWide("C&C mode with bots - map Under", .75f) / 2, 102, "C&C mode with bots - map Under", 0xffa0a0a0, .75f);
    choice(0, row, 134, "Team", options.team == GDI ? "GDI" : "Nod");
    snprintf(text, sizeof(text), "%d against %d", options.soldiers, options.soldiers);
    choice(1, row, 164, "Soldiers", text);
    static const char *skills[] = {"Easy", "Normal", "Hard"};
    choice(2, row, 194, "Bots", skills[options.skill]);
    snprintf(text, sizeof(text), "%d min", options.minutes);
    choice(3, row, 224, "Time", text);
    settings(4, row, 254, keys);
    if (options.music) snprintf(text, sizeof(text), "%d", options.music); else strcpy(text, "Off");
    choice(6, row, 314, "Music", text);
    choice(7, row, 344, "Controls", "");
    choice(8, row, 376, "Start the match", "");
    help(408, "D-pad: choose and change    START: begin");
    drawText(320 - textWide("Dreamcast Port by Pascal Papara", .8f) / 2, 435, "Dreamcast Port by Pascal Papara", 0xffffffff, .8f);
    drawImage(options.team == GDI ? LOGO : LOGO_NOD, 440, 38, 56, 56, 0xffffffff);
    if (row == 7 && keys & KEY_YES) { controls = true; padRow = 2; }
    return (keys & KEY_START) || (row == 8 && (keys & KEY_YES));
}

int menuMatch(unsigned keys) {
    if (controls) { menuControls(keys); return MENU_STAY; }
    static bool vehicles_;
    Actor &a = match.actors[0];
    const bool home = gameAtHome(a);
    const int first = vehicles_ ? (a.team == GDI ? HUMVEE : BUGGY) : a.team == GDI ? 0 : 7, count = vehicles_ ? (a.team == GDI ? 5 : 6) : 7, rows = count + 3;
    if (buyRow >= rows) buyRow = rows - 1;
    if (keys & KEY_UP) buyRow = (buyRow + rows - 1) % rows;
    if (keys & KEY_DOWN) buyRow = (buyRow + 1) % rows;
    if (keys & (KEY_NO | KEY_START)) return MENU_BACK;
    if (keys & (KEY_LEFT | KEY_RIGHT)) { vehicles_ = !vehicles_; buyRow = 0; soundHere(SND_MENU, .5f); return MENU_STAY; }
    if (keys & KEY_YES) {
        if (buyRow == count) return MENU_BACK;
        if (buyRow == count + 1) { controls = true; padRow = 2; soundHere(SND_MENU, .5f); return MENU_STAY; }
        if (buyRow == count + 2) return MENU_END;
        bool good = a.ride < 0 && (vehicles_ ? rideBuy(a, first + buyRow) : gameBuy(a, first + buyRow));
        soundHere(good ? SND_AMMO : SND_BACK);
        if (good) {
            if (vehicles_) say("The %s is being built", game.vehicles[first + buyRow].name);
            else if (!home) say("%s after the next start", game.soldiers[first + buyRow].name);
            return MENU_BACK;
        }
    } else if (keys) soundHere(SND_MENU, .5f);
    drawBox(120, 44, 400, 402, 0xb8000000);
    const char *title = vehicles_ ? "Vehicles" : home ? "Soldiers" : "For the next start", *other = vehicles_ ? "< Soldiers >" : "< Vehicles >";
    drawText(156, 54, title, 0xffffffff);
    drawText(484 - textWide(other, .75f), 58, other, 0xffa0a0a0, .75f);
    char text[48];
    const bool works = match.buildings[(a.team == GDI ? 1 : 6) + (vehicles_ ? 3 : 0)].alive;
    for (int i = 0; i < count; ++i) {
        const int price = vehicles_ ? game.vehicles[first + i].price : game.soldiers[first + i].price;
        if (!price) strcpy(text, "free"); else if (!works) strcpy(text, "--"); else snprintf(text, sizeof(text), "$%d", price);
        choice(i, buyRow, 84 + i * 30, vehicles_ ? game.vehicles[first + i].name : game.soldiers[first + i].name, text);
    }
    choice(count, buyRow, 304, "Back to the match", "");
    choice(count + 1, buyRow, 334, "Controls", "");
    choice(count + 2, buyRow, 364, "End the match", "");
    const bool busy = match.factories[a.team].kind >= 0;
    if (vehicles_ && !home) snprintf(text, sizeof(text), "$%d - only at a terminal", int(a.credits));
    else if (vehicles_ && busy) snprintf(text, sizeof(text), "$%d - the factory is busy", int(a.credits));
    else snprintf(text, sizeof(text), "You have $%d", int(a.credits));
    drawText(156, 398, text, 0xffffd860, .8f);
    help(424, "A: choose    B: back    Left, right: list");
    return MENU_STAY;
}
