// Vehicles: they are bought, driven, shot at and blown up; the harvesters drive by themselves.
// Values from objects.ddb; how they move is simpler than in the original (tools/rules.py, VEHICLES).
// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_game.h"

namespace {
constexpr int kBus = 4;                     // so many seats: soldiers ride along
constexpr float kWait = 30;                 // seconds for them to come
constexpr int kPerTeam = 8;                 // with the harvester
constexpr float kBuild = 5, kHarvest = 15, kUnload = 10, kLoad = 300, kNewHarvester = 30;     // seconds, credits
constexpr int kWayDock = 10, kWayField = 12;                // goals of the second net (tools/convert.py)
enum { TO_FIELD, HARVEST, TO_DOCK, TURN, BACK_IN, UNLOAD, OUT };

Mat place(const Ride &r) {
    Vec front = {cosf(r.hull.yaw), sinf(r.hull.yaw), 0}, z = r.hull.up;
    Vec x = unit(front - z * dot(front, z));
    return {x, cross(z, x), z, r.hull.at + z * r.data().rest};
}

int create(int kind, Vec at, float yaw) {
    for (int i = 0; i < kRides; ++i) {
        Ride &r = match.rides[i];
        if (r.used) continue;
        const Vehicle &v = game.vehicles[kind];
        r = {};
        r.used = true;
        r.kind = kind;
        r.team = v.team;
        r.driver = r.buyer = -1;
        r.health = v.health; r.armour = v.armour;
        r.hull = {at, {0, 0, 1}, yaw, 0, 0, v.half.x, v.half.y, v.centre.x, v.rest + v.centre.z + v.half.z, true, 0};
        r.barrel = clamp(0, v.low, v.high);
        for (int k = 0; k < 2; ++k) {
            int w = k ? v.second : v.weapon;
            if (w >= 0) r.clip[k] = game.weapons[w].clip;
            r.sinceFire[k] = 9;
        }
        r.sinceHurt = 99;
        r.awake = 2;
        r.stuckAt = r.aim = at;
        return i;
    }
    return -1;
}

int countOf(int team) {
    int n = 0;
    for (const Ride &r : match.rides) n += r.used && r.data().team == team;
    return n;
}

// forward and side: -1..1
void move(Ride &r, float forward, float side, float dt, bool free = false) {
    const Vehicle &v = r.data();
    Hull &h = r.hull;
    float wanted = forward * v.speed * (1 - (1 - v.bend) * fabsf(side));     // backwards as fast as forwards, slower in a bend
    bool slower = fabsf(wanted) < fabsf(h.speed) || wanted * h.speed < 0;
    float change = v.push * (slower ? 2.2f : 1) * dt;
    if (h.ground) h.speed += clamp(wanted - h.speed, -change, change);
    float turn = v.tracked ? -side * v.turn : -side * v.turn * clamp(h.speed / 5, -1, 1);
    if (!h.ground) turn = 0;
    r.steer += (-side * .5f - r.steer) * clamp(dt * 8, 0, 1);
    r.awake -= dt;
    if (fabsf(h.speed) > .02f || fabsf(turn) > .001f || !h.ground) r.awake = larger(r.awake, .5f);
    if (r.awake <= 0) { h.speed = 0; return; }
    worldDrive(h, turn, dt, free);
    r.roll += h.speed * dt / v.radius;
    if (r.roll > 1000) r.roll -= 2 * kPi * 100;
}

// Bots and harvesters: along the net, returns false at the end.
bool follow(Ride &r, int goal, float &forward, float &side) {
    int p = placeOf(r.hull.at, IN_VEHICLE);
    if (p < 0) { forward = -.5f; side = 0; return true; }
    int next = p;
    const int ahead_ = r.data().tracked ? 5 : 7;
    for (int i = 0; i < ahead_; ++i) { int k = placeNext(next, goal, IN_VEHICLE); if (k < 0) { if (i == 0) return false; break; } next = k; }
    Vec d = placeAt(next, IN_VEHICLE) - r.hull.at;
    // around another one that is in front
    const float c = cosf(r.hull.yaw), s = sinf(r.hull.yaw);
    for (const Ride &o : match.rides) {
        if (!o.used || &o == &r) continue;
        Vec e = o.hull.at - r.hull.at;
        float x = e.x * c + e.y * s, y = e.y * c - e.x * s, need = r.hull.wide + o.hull.wide + 1.2f;
        if (x < 0 || x > r.hull.half + o.hull.half + 9 || fabsf(y) > need || fabsf(e.z) > 3) continue;
        float shift = (need - fabsf(y)) * (y > 0 ? -1 : 1) * 1.5f;
        d += Vec{-s, c, 0} * shift;
    }
    float off = turned(atan2f(d.y, d.x) - r.hull.yaw);
    side = -clamp(off * 2, -1, 1);
    forward = fabsf(off) < .35f ? 1 : fabsf(off) < 1 ? .55f : r.data().tracked ? 0 : .4f;
    return true;
}

// Not further although it wants to: back for a moment. "side" then turns away.
void free(Ride &r, float &forward, float &side, float dt) {
    if (r.back_ > 0) {
        r.back_ -= dt;
        forward = -.6f;
        side = int(&r - match.rides) & 1 ? .7f : -.7f;
        r.stuck = 0; r.stuckAt = r.hull.at;
        return;
    }
    if (fabsf(forward) + fabsf(side) < .2f || length(r.hull.at - r.stuckAt) > 1) { r.stuck = 0; r.stuckAt = r.hull.at; }
    else if ((r.stuck += dt) > 2.5f) r.back_ = 1.2f + random01();
}

void harvest(Ride &r, float dt) {
    const Work &dock = game.works[2 + r.data().team];
    const Vec out = {cosf(dock.yaw), sinf(dock.yaw), 0};
    float forward = 0, side = 0;
    Hull &h = r.hull;
    switch (r.state) {
    case TO_FIELD:
        if (!follow(r, kWayField, forward, side) || flat(h.at - game.works[4].at) < 4) { r.state = HARVEST; r.timer = kHarvest; }
        break;
    case HARVEST:
        if ((r.timer -= dt) < 0) r.state = TO_DOCK;
        break;
    case TO_DOCK:
        if (!follow(r, kWayDock + r.data().team, forward, side)) r.state = TURN;
        break;
    case TURN: {
        float off = turned(dock.yaw - h.yaw);
        side = -clamp(off * 3, -1, 1);
        if (fabsf(off) < .03f) r.state = BACK_IN;
        break;
    }
    case BACK_IN: {
        Vec d = h.at - dock.at;
        float along = d.x * out.x + d.y * out.y, beside = d.x * -out.y + d.y * out.x;
        side = clamp((turned(h.yaw - dock.yaw) - clamp(beside * .2f, -.4f, .4f)) * 2, -1, 1);
        forward = -.6f;
        if (along < .3f) { r.state = UNLOAD; r.timer = kUnload; }
        break;
    }
    case UNLOAD:
        for (int i = 0; i < match.count; ++i) if (match.actors[i].team == r.data().team) match.actors[i].credits += kLoad / kUnload * dt;
        if ((r.timer -= dt) < 0) r.state = OUT;
        break;
    case OUT:
        forward = 1;
        if (flat(h.at - dock.at) > 11) r.state = TO_FIELD;
        break;
    }
    if (r.state == TO_FIELD || r.state == TO_DOCK) free(r, forward, side, dt);
    move(r, forward, side, dt, true);
}

void turret(Ride &r, float dt) {
    const Vehicle &v = r.data();
    if (v.turret < 0) return;
    Mat m = place(r);
    Vec pivot = {0, 0, v.centre.z + v.half.z}, to = back(m, r.aim - m * pivot);
    float yaw = v.turning > 0 ? atan2f(to.y, to.x) : 0, pitch = clamp(atan2f(to.z, flat(to)), v.low, v.high);
    r.turret = turned(r.turret + clamp(turned(yaw - r.turret), -v.turning * dt, v.turning * dt));
    r.barrel += clamp(pitch - r.barrel, -1.5f * dt, 1.5f * dt);
}

void shoot(Ride &r, int which, int me) {
    const Vehicle &v = r.data();
    const int number = which ? v.second : v.weapon;
    const Weapon &w = game.weapons[number];
    Mat bones[48];
    ridePose(r, bones);
    r.ready[which] = 1 / w.rate;
    r.sinceFire[which] = 0;
    if (w.clip > 0 && --r.clip[which] <= 0) r.reloading[which] = w.reload;
    Mat m = place(r);
    const Vec barrel = turn(m, ahead(r.turret, r.barrel));
    const int prey = [&] { float part = 1; Vec from = match.actors[me].eye(); return rideHit(from, r.aim + (r.aim - from) * .02f, int(&r - match.rides), part); }();
    int count = w.count > 1 ? int(w.count) : 1;
    if (number == FLAME_TANK) count = 2;                    // five small flames are two big ones here
    for (int i = 0; i < count; ++i) {
        const int16_t *list = which ? v.muzzle2 : v.muzzle;
        int bone = list[r.side & 1] >= 0 ? list[r.side & 1] : list[0];
        ++r.side;
        Vec from = bone >= 0 ? bones[bone].at : m * Vec{v.half.x, 0, v.half.z};
        Vec root = r.middle() + Vec{0, 0, r.hull.tall * .3f};
        Hit hit;
        if (worldRay(root, from, SOLID_SHOT, &hit)) from = root + (hit.at - root) * .8f;         // the gun is in a wall
        Vec d = unit(r.aim - from);
        if (dot(d, barrel) < .985f) d = barrel;             // the turret is not there yet
        if (w.spread > 0) d = spread(d, number == FLAME_TANK ? .06f : w.spread);
        if (number == FLAME_TANK) event(EV_FLAME, number, me, from, d);
        if (w.speed < 120 && number != FLAME_TANK) {
            if (Shot *s = launch(number, me, from, d); s && w.homing > 0) { s->aim = r.aim; s->prey = prey; if (!s->aim.z) s->aim.z = .01f; }
        } else {
            ray(number, me, from, d, 0);
            if (number == FLAME_TANK) ray(number, me, from, spread(d, .1f), 0);
        }
    }
    if (w.fireSound >= 0 && (number != FLAME_TANK || r.side % 8 == 0)) event(EV_SOUND, w.fireSound, me, r.hull.at);
}

void meet(Ride &a, Ride &b) {               // two vehicles are not in the same place
    Vec d = b.hull.at - a.hull.at;
    if (flat(d) > a.hull.half + b.hull.half + 2 || fabsf(d.z) > 3) return;
    Vec one[kDiscs], two[kDiscs];
    int n = hullDiscs(a.hull, one), m = hullDiscs(b.hull, two);
    float most = 0;
    Vec way = {0, 0, 0};
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < m; ++k) {
            Vec e = two[k] - one[i];
            float l = flat(e), deep = a.hull.wide + b.hull.wide - l;
            if (deep > most) { most = deep; way = l > .01f ? Vec{e.x / l, e.y / l, 0} : Vec{1, 0, 0}; }
        }
    if (most <= 0) return;
    a.hull.at += way * (-most * .5f);
    b.hull.at += way * (most * .5f);
    a.awake = b.awake = 1;
    // who runs into the other becomes as slow as that one
    auto along = [](const Ride &r, Vec w) { return (cosf(r.hull.yaw) * w.x + sinf(r.hull.yaw) * w.y) * r.hull.speed; };
    auto slow = [&](Ride &r, const Ride &o, Vec w) { float s = along(r, w); if (s > .5f && s > along(o, w)) r.hull.speed *= larger(.9f, clamp(along(o, w) / s, 0, 1)); };
    slow(a, b, way);
    slow(b, a, way * -1);
}

void produce(int team, float dt) {
    Factory &f = match.factories[team];
    if (f.kind < 0) return;
    const BuildingState &b = match.buildings[team == GDI ? 4 : 9];
    if (!b.alive) { f.kind = -1; return; }
    if ((f.left -= dt * (b.power ? 1 : .5f)) > 0) return;
    const Work &w = game.works[team];
    for (const Ride &r : match.rides) if (r.used && flat(r.hull.at - w.at) < 6.5f) return;     // the place is taken
    Hit hit;
    Vec at = w.at;
    if (worldRay(at + Vec{0, 0, 2}, at - Vec{0, 0, 6}, SOLID_BODY, &hit)) at = hit.at;
    float yaw = w.yaw;
    if (team == NOD) {                      // on the strip it looks where the way leads, not at the sea
        int place = placeOf(at + Vec{0, 0, .5f}, IN_VEHICLE);
        for (int k = 0, next; k < 14 && place >= 0 && (next = placeNext(place, 0, IN_VEHICLE)) >= 0; ++k) place = next;
        if (place >= 0) { Vec way = placeAt(place, IN_VEHICLE) - at; if (flat(way) > 3) yaw = atan2f(way.y, way.x); }
    }
    int i = create(f.kind, at, yaw);
    if (i >= 0) {
        Ride &r = match.rides[i];
        r.buyer = f.buyer;
        r.leaving = team == GDI ? 14 : 5;   // metres out of the factory
        if (f.buyer >= 0) {
            Actor &a = match.actors[f.buyer];
            if (a.bot && a.dead <= 0 && a.ride < 0 && length(a.body.at - at) < 130) rideEnter(a, i);     // the bots do not walk to theirs
            if (!a.bot) say("Your %s is ready", r.data().name);
        }
    }
    f.kind = -1;
}
}

void rideStart() {
    for (Ride &r : match.rides) r.used = false;
    for (int team = 0; team < 2; ++team) {
        const Work &dock = game.works[2 + team];
        match.factories[team] = {-1, -1, 0};
        int i = create(GDI_HARVESTER + team, dock.at, dock.yaw);
        if (i >= 0) match.rides[i].state = OUT;
    }
}

void ridePose(const Ride &r, Mat *bones) {
    const Vehicle &v = r.data();
    const int number = v.model[0];
    if (r.harvester()) {
        float frames = v.anim >= 0 ? game.anims[v.anim].frames - 1 : 0;
        pose(game.models[number].tree, r.state == HARVEST ? v.anim : -1, frames > 0 ? fmodf(match.time * 15, frames) : 0, place(r), bones);
        return;
    }
    const Tree &t = game.trees[game.models[number].tree];
    const Pivot *pivot = game.pivots.data + t.pivot;
    const Mat root = place(r);
    auto about = [](Vec &a, Vec &b, float angle) { float c = cosf(angle), s = sinf(angle); Vec x = a * c + b * s; b = b * c - a * s; a = x; };
    for (int i = 0; i < t.pivots; ++i) {
        bones[i] = (pivot[i].parent < 0 ? root : bones[pivot[i].parent]) * matrix(pivot[i].turn, pivot[i].move);
        if (i == v.turret) about(bones[i].x, bones[i].y, r.turret);
        else if (i == v.barrel) about(bones[i].x, bones[i].z, r.barrel);
        for (int k = 0; k < v.wheels && k < 8; ++k)
            if (i == v.wheel[k]) {
                if (!v.tracked && pivot[i].move.x == 0 && pivot[pivot[i].parent].move.x > 0) about(bones[i].x, bones[i].y, r.steer);
                about(bones[i].x, bones[i].z, -r.roll);
            }
    }
}

bool rideHidden(const Ride &r, const Actor &from) {
    return r.kind == STEALTH && r.team != from.team && r.driver >= 0 && r.sinceFire[0] > 3 && r.sinceHurt > 2 && length(r.hull.at - from.body.at) > 18;
}

bool rideBuy(Actor &a, int kind) {
    const Vehicle &v = game.vehicles[kind];
    Factory &f = match.factories[a.team];
    if (v.team != a.team || !v.price || a.credits < v.price || !match.buildings[a.team == GDI ? 4 : 9].alive || f.kind >= 0 || countOf(a.team) >= kPerTeam || !gameAtHome(a)) return false;
    a.credits -= v.price;
    f = {kind, int(&a - match.actors), kBuild};
    return true;
}

int rideFree(const Ride &r) {
    int n = r.data().seats - (r.driver >= 0);
    for (int i = 0; i < match.count; ++i) n -= match.actors[i].guest && &match.rides[match.actors[i].ride] == &r;
    return n;
}

bool rideWaits(const Ride &r) {
    if (!r.used || r.driver < 0 || r.data().seats < kBus || r.leaving > 0 || rideFree(r) <= 0 || fabsf(r.hull.speed) > 1) return false;
    if (match.actors[r.driver].bot) return r.wait > 0;
    return gameHome(r.hull.at, r.team);     // the player waits at home
}

bool rideThere(const Ride &r) {
    const bool burning = r.health + r.armour < (r.data().health + r.data().armour) * .5f;       // then better on foot
    if (!burning && fabsf(r.hull.speed) > 3) return false;
    for (int i = 0; i < kBuildings; ++i)
        if (game.buildings[i].team != r.team && match.buildings[i].alive && flat(game.buildings[i].console - r.hull.at) < (burning ? 35 : 18)) return true;
    return false;
}

int rideNear(const Actor &a) {
    int best = -1;
    float least = 2.2f;
    for (int i = 0; i < kRides; ++i) {
        const Ride &r = match.rides[i];
        if (!r.used || r.harvester() || r.leaving > 0 || (r.driver >= 0 && (r.team != a.team || rideFree(r) <= 0))) continue;
        Vec d = a.body.at - r.hull.at;
        if (fabsf(d.z) > 3) continue;
        float c = cosf(r.hull.yaw), s = sinf(r.hull.yaw), x = fabsf(d.x * c + d.y * s - r.hull.middle) - r.hull.half, y = fabsf(d.y * c - d.x * s) - r.hull.wide;
        float far = larger(x, y);
        if (far < least) { least = far; best = i; }
    }
    return best;
}

void rideEnter(Actor &a, int number) {
    Ride &r = match.rides[number];
    int me = int(&a - match.actors);
    a.ride = number;
    a.crouched = false;
    a.place = -1;
    if (!a.bot) { a.yaw = r.hull.yaw; a.pitch = -.12f; }
    if ((a.guest = r.driver >= 0)) {
        if (!a.bot) say("You ride along");
        event(EV_SOUND, SND_DOOR, me, r.hull.at);
        return;
    }
    r.driver = me;
    r.bus = r.data().seats >= kBus && a.bot && gameHome(r.hull.at, a.team);
    r.wait = r.bus ? kWait : 0;
    r.team = a.team;                        // also one of the others
    r.stuck = r.back_ = 0;
    r.stuckAt = r.hull.at;
    event(EV_SOUND, r.data().sounds[0], me, r.hull.at);
}

void rideLeave(Actor &a) {
    if (a.ride < 0) return;
    Ride &r = match.rides[a.ride];
    const Hull &h = r.hull;
    float c = cosf(h.yaw), s = sinf(h.yaw);
    Vec best = h.at + Vec{0, 0, h.tall + .2f};
    for (int n = 0; n < 4; ++n) {           // not all at the same side
        const int i = (n + (a.guest ? int(&a - match.actors) / 2 : 0)) & 3;
        float x = i < 2 ? 0 : (i == 2 ? -1 : 1) * (h.half + .7f), y = i < 2 ? (i ? -1 : 1) * (h.wide + .7f) : 0;
        Vec to = h.at + Vec{c * x - s * y, s * x + c * y, 1};
        Hit hit;
        if (worldRay(h.at + Vec{0, 0, 1.2f}, to, SOLID_BODY) || !worldRay(to, to - Vec{0, 0, 3}, SOLID_BODY, &hit)) continue;
        best = hit.at + Vec{0, 0, .1f};
        break;
    }
    a.body = {best, {0, 0, 0}, false, 1.8f};
    a.ride = -1;
    a.goal = -1;
    a.pitch = 0;
    if (a.guest) {
        a.guest = false;
        event(EV_SOUND, SND_DOOR, int(&a - match.actors), h.at);
        return;
    }
    r.driver = -1;
    r.lost = 0;
    for (int i = 0; i < match.count && r.used && r.driver < 0; ++i) {         // somebody else takes the wheel
        Actor &o = match.actors[i];
        if (!o.guest || &match.rides[o.ride] != &r) continue;
        o.guest = false;
        o.goal = -1;
        r.driver = i;
        if (!o.bot) say("You drive now");
    }
    event(EV_SOUND, r.data().sounds[2], int(&a - match.actors), h.at);
}

int rideHit(Vec from, Vec to, int except, float &part) {
    int best = -1;
    for (int i = 0; i < kRides; ++i) {
        const Ride &r = match.rides[i];
        if (!r.used || i == except) continue;
        // far from the line?
        Vec d = to - from, m = r.middle() - from;
        float t = clamp(dot(m, d) / larger(dot(d, d), 1e-6f), 0, 1), reach = r.hull.half + 1.5f;
        Vec off = m - d * t;
        if (dot(off, off) > reach * reach) continue;
        const Vehicle &v = r.data();
        Mat p = place(r);
        Vec a = back(p, from - p.at) - v.centre, b = back(p, d);
        float enter = 0, leave = part;
        const float *o = &a.x, *w = &b.x;
        Vec half = {v.half.x, v.half.y, v.half.z + .3f};
        const float *h = &half.x;
        for (int k = 0; k < 3; ++k) {
            if (fabsf(w[k]) < 1e-6f) { if (fabsf(o[k]) > h[k]) leave = -1; continue; }
            float x = (-h[k] - o[k]) / w[k], y = (h[k] - o[k]) / w[k];
            enter = larger(enter, smaller(x, y));
            leave = smaller(leave, larger(x, y));
        }
        if (enter > leave || enter >= part) continue;
        part = enter;
        best = i;
    }
    return best;
}

void rideHurt(int number, float damage, int warhead, int by) {
    Ride &r = match.rides[number];
    const Vehicle &v = r.data();
    if (!r.used) return;
    Actor *who = by >= 0 && by < match.count ? &match.actors[by] : nullptr;
    int team = who ? who->team : by <= -10 ? game.buildings[-10 - by].team : -1;
    if (damage < 0) {
        if (team != r.team) return;
        float heal = -damage * scale(v.skin, warhead), part = smaller(heal, v.health - r.health);
        r.health += part;
        r.armour = smaller(v.armour, r.armour + heal - part);
        return;
    }
    if (team == r.team && r.driver != by) return;
    if (team == r.team) damage *= .5f;
    float shield = damage * scale(v.shield, warhead), before = r.health + r.armour;
    if (shield <= r.armour) r.armour -= shield;
    else {
        r.health -= damage * (1 - (shield > 0 ? r.armour / shield : 0)) * scale(v.skin, warhead);
        r.armour = 0;
    }
    r.sinceHurt = 0;
    if (r.driver >= 0 && by >= 0 && match.actors[r.driver].enemy < 0) match.actors[r.driver].enemy = by;
    if (who && who->team != r.team) {
        float worth = (before - larger(0, r.health) - r.armour) * v.worth * 2;
        who->score += int(worth); who->credits += worth;
        match.score[who->team] += worth;
    }
    if (r.health > 0) return;
    // the end
    Vec at = r.middle();
    r.used = false;
    for (int i = 0; i < match.count; ++i) if (match.actors[i].ride == number) rideLeave(match.actors[i]);
    const char *side = v.team == GDI ? "GDI" : "Nod";
    if (who && who->team != r.team) {
        who->score += int(v.kill * 5); who->credits += v.kill * 2;
        match.score[who->team] += v.kill * 5;
        if (!who->bot) say("You destroyed a %s %s", side, v.name);
    }
    if (r.harvester()) say("The %s harvester is destroyed", side);
    event(EV_SOUND, game.weapons[WRECK].fireSound, -1, at);
    blast(game.weapons[WRECK], WRECK, at, by, -1);
}

void rideBlast(const Weapon &w, Vec at, int by, int except) {
    for (int i = 0; i < kRides; ++i) {
        Ride &r = match.rides[i];
        if (!r.used || i == except) continue;
        Mat p = place(r);
        const Vehicle &v = r.data();
        Vec o = back(p, at - p.at) - v.centre;
        o = {larger(0, fabsf(o.x) - v.half.x), larger(0, fabsf(o.y) - v.half.y), larger(0, fabsf(o.z) - v.half.z)};
        float far = length(o);
        if (far > w.blastRadius || (far > 1 && worldRay(at, r.middle(), SOLID_SHOT))) continue;
        rideHurt(i, w.blastDamage * (1 - far / w.blastRadius), w.blastWarhead, by);
    }
}

void ridePush(Actor &a) {
    for (Ride &r : match.rides) {
        if (!r.used) continue;
        Vec d = a.body.at - r.hull.at;
        if (fabsf(d.x) + fabsf(d.y) > 12 || d.z > r.hull.tall || d.z < -1.8f) continue;
        float c = cosf(r.hull.yaw), s = sinf(r.hull.yaw), x = d.x * c + d.y * s - r.hull.middle, y = d.y * c - d.x * s;
        float ox = r.hull.half + .35f - fabsf(x), oy = r.hull.wide + .35f - fabsf(y);
        if (ox <= 0 || oy <= 0) continue;
        if (r.team != a.team && r.driver >= 0 && fabsf(r.hull.speed) > r.data().squish && ox < oy + 1 && x * r.hull.speed > 0) {
            hurt(a, 1000, 1, r.driver);     // run over
            continue;
        }
        if (oy < ox) { float m = y < 0 ? -oy : oy; a.body.at.x -= s * m; a.body.at.y += c * m; }
        else { float m = x < 0 ? -ox : ox; a.body.at.x += c * m; a.body.at.y += s * m; }
    }
}

void rideControl(Actor &a, const Input &in, float dt) {
    int me = int(&a - match.actors), number = a.ride;
    Ride &r = match.rides[number];
    a.yaw = turned(in.yaw);
    a.pitch = clamp(in.pitch, -.9f, .8f);
    a.sinceHurt = r.sinceHurt;
    a.sinceFire += dt;
    if (a.guest) {                          // only looks out
        a.body.at = r.hull.at + Vec{0, 0, r.hull.tall + 1.1f - 1.65f};
        a.body.speed = Vec{cosf(r.hull.yaw), sinf(r.hull.yaw), 0} * r.hull.speed;
        a.body.ground = true;
        if (in.use) rideLeave(a);
        return;
    }
    if (r.leaving > 0) {                    // out of the factory first
        move(r, .7f, 0, dt);
        r.leaving -= fabsf(r.hull.speed) * dt + .4f * dt;
    } else move(r, clamp(in.forward, -1, 1), clamp(in.side, -1, 1), dt);
    // the driver sees over the roof, and what is in the middle of the picture is the aim
    a.body.at = r.hull.at + Vec{0, 0, r.hull.tall + 1.1f - 1.65f};
    a.body.speed = Vec{cosf(r.hull.yaw), sinf(r.hull.yaw), 0} * r.hull.speed;
    a.body.ground = true;
    Vec from = a.eye(), to = from + ahead(a.yaw, a.pitch) * 200;
    Hit hit;
    float part = worldRay(from, to, SOLID_SHOT, &hit) ? hit.part : 1.f;
    rideHit(from, to, number, part);
    r.aim = from + (to - from) * larger(part, .02f);
    turret(r, dt);
    for (int i = 0; i < 2; ++i) {
        int w = i ? r.data().second : r.data().weapon;
        if (w < 0) continue;
        r.sinceFire[i] += dt;
        if (r.ready[i] > 0) r.ready[i] -= dt;
        if (r.reloading[i] > 0) { if ((r.reloading[i] -= dt) <= 0) r.clip[i] = game.weapons[w].clip; }
        else if ((i ? in.crouch : in.fire) && r.ready[i] <= 0) { shoot(r, i, me); a.sinceFire = 0; }
    }
    if (in.use) rideLeave(a);
}

void rideTick(float dt) {
    for (int team = 0; team < 2; ++team) produce(team, dt);
    static float missing[2];
    for (int team = 0; team < 2; ++team) {  // a new harvester
        bool there = false;
        for (const Ride &r : match.rides) there |= r.used && r.kind == GDI_HARVESTER + team;
        if (there || !match.buildings[team == GDI ? 3 : 8].alive || !match.buildings[team == GDI ? 4 : 9].alive) { missing[team] = 0; continue; }
        if ((missing[team] += dt) > kNewHarvester && match.factories[team].kind < 0) { match.factories[team] = {GDI_HARVESTER + team, -1, kBuild}; missing[team] = 0; }
    }
    for (Ride &r : match.rides) {
        if (!r.used) continue;
        r.sinceHurt += dt;
        if (r.driver >= 0) continue;
        if (r.leaving > 0) {
            move(r, .7f, 0, dt, r.harvester());
            r.leaving -= fabsf(r.hull.speed) * dt + .4f * dt;
        } else if (r.harvester()) harvest(r, dt);
        else {
            move(r, 0, 0, dt);
            if ((r.lost += dt) > 120) { r.lost = 0; rideHurt(int(&r - match.rides), 1e6f, 1, -1); }     // nobody wants it
        }
    }
    for (int i = 0; i < kRides; ++i)
        for (int k = i + 1; k < kRides; ++k)
            if (match.rides[i].used && match.rides[k].used) meet(match.rides[i], match.rides[k]);
}

namespace {
// Alone against the big gun of a base no vehicle lasts: until there are some, they fight around the tiberium.
int rideGoal(Actor &a) {
    const int gun = a.team == GDI ? 5 : 0;
    const BuildingState &b = match.buildings[gun];
    if (!b.alive || !b.power) return botGoal(a);
    return botPhase(a.team) > -20 ? gun : kWayField;       // together with the soldiers
}
}

// The big gun first: at its foot it hits nobody.
int busGoal(Actor &a) {
    const int gun = a.team == GDI ? 5 : 0;
    return match.buildings[gun].alive && match.buildings[gun].power ? gun : botGoal(a);
}

constexpr float kNear = 15;                 // metres: an enemy so near is more urgent than the building

// A bot at the wheel.
void rideThink(Actor &a, Input &in, float dt) {
    static const float wrong[3] = {.05f, .025f, .012f};
    const int me = int(&a - match.actors);
    Ride &r = match.rides[a.ride];
    if (a.guest) {
        in.yaw = r.hull.yaw;
        in.pitch = -.1f;
        in.use = rideThere(r);
        return;
    }
    if (r.bus && r.leaving <= 0) {
        if (r.wait > 0) {
            r.wait = rideFree(r) > 0 ? r.wait - dt : 0;
            if (r.wait <= 0 && rideFree(r) == r.data().seats - 1) r.bus = false;        // nobody came
            r.stuck = 0;
            return;
        }
        if (rideThere(r) || rideFree(r) == r.data().seats - 1) { in.use = rideThere(r); r.bus = false; if (in.use) return; }
    }
    const Weapon &w = game.weapons[r.data().weapon];
    const float range = r.data().weapon == FLAME_TANK ? 32 : w.range > 150 ? 130 : smaller(w.range, 90);
    a.think -= dt;
    if (a.think <= 0) {
        a.think = .3f + random01() * .1f;
        a.enemy = a.prey = -1;
        float least = range;
        for (int i = (me + 1) % 2; i < match.count; i += 2) {
            const Actor &o = match.actors[i];
            if (!o.active || o.dead > 0) continue;
            float far = length(o.body.at - a.body.at) * (o.ride >= 0 ? .6f : 1);
            if (o.ride < 0 && far > kNear && botPhase(a.team) > 0) continue;       // in an assault others care for soldiers on foot
            if (far >= least || !sees(a, o)) continue;
            least = far;
            a.enemy = i;
        }
        if (a.enemy < 0)
            for (int i = 0; i < kRides; ++i) {
                const Ride &o = match.rides[i];
                if (o.used && o.harvester() && o.team != a.team && length(o.hull.at - r.hull.at) < range && !worldRay(a.eye(), o.middle(), SOLID_SHOT)) a.prey = i;
            }
        a.aimError = {random01() - .5f, random01() - .5f, (random01() - .5f) * .5f};
        if (a.goal < 0 || (a.goal < kBuildings && !match.buildings[a.goal].alive) || (a.planTime -= .35f) < 0) { a.goal = r.bus ? busGoal(a) : rideGoal(a); a.planTime = r.bus ? 90 : 20; }
    }
    // the building is in sight?
    const BuildingData &goal = game.buildings[a.goal < kBuildings ? a.goal : 0];
    bool enemys = a.goal < kBuildings && goal.team != a.team, seesGoal = false;
    Vec middle = {(goal.low.x + goal.high.x) / 2, (goal.low.y + goal.high.y) / 2, (goal.low.z + goal.high.z) / 2};
    Vec d = middle - a.eye();
    if (enemys && length(d) < range + 12) {
        Hit hit;
        seesGoal = worldRay(a.eye(), middle, SOLID_SHOT, &hit) && hit.owner == a.goal + 1 && length(hit.at - a.eye()) < range;
    }
    if (seesGoal && a.enemy >= 0 && length(match.actors[a.enemy].body.at - a.body.at) > kNear) a.enemy = -1;
    if (seesGoal) a.prey = -1;
    bool hold = seesGoal && !r.bus;
    if (a.enemy >= 0 || a.prey >= 0) {
        Vec to = a.enemy >= 0 ? aimAt(match.actors[a.enemy]) : match.rides[a.prey].middle(), moving = a.enemy >= 0 ? match.actors[a.enemy].body.speed : Vec{0, 0, 0};
        float far = length(to - a.eye());
        const bool onFoot = a.enemy >= 0 && match.actors[a.enemy].ride < 0 && w.blastRadius > 0;      // shells are not for soldiers
        to += a.aimError * (far * wrong[match.skill] * (onFoot ? 9 : 2));
        if (w.speed < 120) to += moving * (far / w.speed);
        botLook(a, in, to, dt, 3);
        in.fire = botLined(a, to, .06f);
        if (r.data().second >= 0 && far < game.weapons[r.data().second].range) in.crouch = in.fire;
        hold = !r.bus && a.enemy >= 0 && far < range * .6f && (w.homing <= 0 || r.data().turning > 0);
    } else if (seesGoal) {
        botLook(a, in, middle, dt, 3);
        in.fire = botLined(a, middle, .1f);
        if (r.data().second >= 0 && length(d) < 40) in.crouch = in.fire;
    } else botLook(a, in, a.eye() + Vec{cosf(r.hull.yaw), sinf(r.hull.yaw), 0} * 20, dt, 2);
    if (r.bus && flat(game.buildings[a.goal].console - r.hull.at) < 15) in.forward = 0;
    else if (!hold && follow(r, a.goal, in.forward, in.side)) free(r, in.forward, in.side, dt);
    else if (r.data().turning <= 0) {       // the whole vehicle aims
        in.side = -clamp(turned(a.yaw - r.hull.yaw) * 2, -1, 1);
        in.forward = 0;
    }
    if (r.data().turning <= 0 && in.fire && fabsf(turned(a.yaw - r.hull.yaw)) > .25f) in.fire = false;
}
