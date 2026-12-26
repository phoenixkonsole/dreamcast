// What the soldiers of the computer do: go to a building along the ways of tools/ways.py, fight, blow up, repair.
// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_game.h"

namespace {
enum { ATTACK, DEFEND, REPAIR };

int choose(Actor &a) {
    int own = a.team == GDI ? 0 : 5, other = a.team == GDI ? 5 : 0;
    bool engineer = a.weapons[0] == REPAIR_GUN;
    if (engineer) {                         // what is damaged most?
        int worst = -1;
        float least = .97f;
        for (int i = own; i < own + 5; ++i) {
            float part = match.buildings[i].health / game.buildings[i].health;
            if (match.buildings[i].alive && part < least) { least = part; worst = i; }
        }
        if (worst >= 0) { a.plan = REPAIR; return worst; }
    }
    int me = int(&a - match.actors) / 2;
    if (me % 4 == 3 && !engineer) {         // one of four stays at home
        a.plan = DEFEND;
        for (int tries = 0; tries < 10; ++tries) {
            int i = own + int(random01() * 5);
            if (match.buildings[i].alive) return i;
        }
    }
    a.plan = ATTACK;
    // The whole team wants the same for a while: power first, so that the big gun is silent.
    int wave = int(match.time / 120) + a.team;
    static const int8_t order[4][5] = {{2, 0, 1, 3, 4}, {0, 2, 3, 4, 1}, {4, 2, 1, 0, 3}, {1, 3, 2, 0, 4}};
    for (int i : order[(wave + (me % 3 == 2)) & 3]) if (match.buildings[other + i].alive) return other + i;
    return other;
}

void look(Actor &a, Input &in, Vec to, float dt, float speed) {
    Vec d = to - a.eye();
    float yaw = atan2f(d.y, d.x), pitch = atan2f(d.z, flat(d));
    float most = speed * dt;
    in.yaw = a.yaw + clamp(turned(yaw - a.yaw), -most, most);
    in.pitch = a.pitch + clamp(pitch - a.pitch, -most, most);
}

bool lined(const Actor &a, Vec to, float within) {
    Vec d = unit(to - a.eye());
    return dot(d, ahead(a.yaw, a.pitch)) > cosf(within);
}

void walk(Input &in, const Actor &a, Vec to) {
    Vec d = to - a.body.at;
    float l = flat(d);
    if (l < .05f) return;
    float c = cosf(in.yaw), s = sinf(in.yaw);
    in.forward = (d.x * c + d.y * s) / l;
    in.side = (d.x * s - d.y * c) / l;
}
}

void botThink(Actor &a, Input &in, float dt) {
    static const float slow[3] = {.9f, .5f, .25f}, wrong[3] = {.09f, .05f, .025f};
    const int me = int(&a - match.actors);
    a.think -= dt;
    if (a.think <= 0) {
        a.think = .25f + random01() * .1f;
        int before = a.enemy;
        a.enemy = -1;
        float least = a.weapons[0] == SNIPER ? 110 : 65;
        for (int i = (me + 1) % 2; i < match.count; i += 2) {
            const Actor &o = match.actors[i];
            if (!o.active || o.dead > 0) continue;
            Vec d = o.body.at - a.body.at;
            float far = length(d);
            if (far >= least) continue;
            // behind the back only what is near or shoots
            if (i != before && far > 8 && o.sinceFire > .5f && dot(ahead(a.yaw, 0), d) < 0) continue;
            if (!sees(a, o)) continue;
            least = far;
            a.enemy = i;
        }
        if (a.enemy != before) a.seen = 0;
        a.aimError = {random01() - .5f, random01() - .5f, random01() - .5f};
        if (a.goal < 0 || !match.buildings[a.goal].alive || (a.planTime -= .3f) < 0) {
            a.goal = choose(a);
            a.planTime = 40;
        }
        // buys what it can afford after the next start
        if (a.dead <= 0 && a.wanted < 14 && !game.soldiers[a.wanted].price && a.credits > 300)
            a.wanted = (a.team == GDI ? 4 : 11) + int(random01() * (a.credits > 550 ? 3 : 2));
    }
    a.seen += dt;
    a.place = placeOf(a.body.at);
    const BuildingData &goal = game.buildings[a.goal];
    Vec console = goal.console + Vec{0, 0, .8f};
    float toConsole = length(console - a.eye());
    Hit hit;
    // free sight, or what is in between is the terminal itself
    bool there = toConsole < 3 && (!worldRay(a.eye(), console, SOLID_SHOT, &hit) || (hit.owner == a.goal + 1 && (1 - hit.part) * toConsole < .75f));
    bool engineer = a.weapons[0] == REPAIR_GUN;
    // now and then a whole team storms: it shoots, but does not stay
    const float phase = fmodf(match.time + a.team * 100, 200);
    const bool storm = a.plan == ATTACK && phase > 100;
    bool gather = false;                    // before that, who is at home waits for the others
    if (a.plan == ATTACK && phase > 65 && phase <= 100)
        for (int i = 0; i < 5; ++i) gather |= flat(game.buildings[(a.team == GDI ? 0 : 5) + i].console - a.body.at) < 35;
    int hand = 0;
    if (a.enemy >= 0 && !(storm && there && a.clip[2] > 0)) {
        const Actor &o = match.actors[a.enemy];
        const Weapon &w = game.weapons[a.weapons[0]];
        Vec d = o.body.at - a.body.at;
        float far = length(d), range = a.weapons[0] == FLAMES ? 12 : a.weapons[0] == SHOTGUN ? 18 : a.weapons[0] == GRENADES ? 45 : smaller(w.range, 110);
        if (engineer || far > range) hand = 1;
        if (hand == 1 && !engineer && far > 40) hand = 0;
        const Weapon &used = game.weapons[a.weapons[hand]];
        Vec to = o.body.at + Vec{0, 0, o.crouched ? .7f : 1.1f} + a.aimError * (far * wrong[match.skill] * 2);
        if (used.speed < 120) {
            float t = far / used.speed;
            to += o.body.speed * t;
            to.z += used.gravity * 9.8f * .25f * t * t - .5f;
        }
        look(a, in, to, dt, 5);
        if (a.hand == hand && a.seen > slow[match.skill] && lined(a, to, .12f)) {
            a.burst -= dt;
            if (a.burst < -.6f) a.burst = .5f + random01();
            in.fire = a.burst > 0 || used.rate < 3;
        }
        a.strafeTime -= dt;
        if (a.strafeTime <= 0) { a.strafeTime = .5f + random01(); a.strafe = random01() < .5f ? -1 : 1; }
    } else if (there && a.plan != DEFEND) {
        look(a, in, console, dt, 4);
        if (a.plan == ATTACK && a.clip[2] > 0) hand = 2;
        else if (a.plan == ATTACK && engineer) hand = 1;
        if (a.hand == hand && lined(a, console, .2f)) in.fire = true;
        return a.hand != hand && a.entering <= 0 && a.reloading <= 0 && a.ready <= 0 ? void(in.next = true) : void();
    }
    // rockets, grenades and fire also harm a building from outside
    if (a.enemy < 0 && a.plan == ATTACK && hand == 0 && toConsole < 60 && (a.weapons[0] == ROCKETS || a.weapons[0] == GRENADES || a.weapons[0] == FLAMES)) {
        int building;
        if (!gameAim(a, a.weapons[0] == FLAMES ? 12 : 45, building) && building == a.goal && a.hand == 0) in.fire = true;
    }
    if (a.hand != hand && a.entering <= 0 && a.reloading <= 0 && a.ready <= 0) in.next = true;

    // on the way
    if (a.place < 0) { in.forward = 1; in.jump = a.body.ground; in.yaw = a.yaw + dt * 2; return; }
    int next = placeNext(a.place, a.goal);
    bool wait = gather || (a.plan == DEFEND && toConsole < 12);
    if (a.enemy >= 0 && !(there && storm)) {
        float far = length(match.actors[a.enemy].body.at - a.body.at);
        // shoots while walking, but stays when it is close; sideways in both cases
        bool stay = far < (storm ? 0 : 25) && a.weapons[0] != FLAMES;
        if (next >= 0 && !stay) walk(in, a, placeAt(next));
        const Place &p = level.places[a.place];
        if (p.room >= 2 || !stay) in.side = clamp(in.side + a.strafe * .8f, -1, 1);
        if (a.weapons[0] == FLAMES || a.weapons[0] == SHOTGUN) in.forward = far > 5 ? 1 : 0;
    } else if (next >= 0 && !wait) {
        int second = placeNext(next, a.goal);
        Vec to = placeAt(next);
        if (second >= 0 && flat(to - a.body.at) < .5f) to = placeAt(second);
        int further = second;
        for (int i = 0; i < 4 && further >= 0; ++i) { int k = placeNext(further, a.goal); if (k < 0) break; further = k; }
        look(a, in, (further >= 0 ? placeAt(further) : to) + Vec{0, 0, 1.6f}, dt, 6);
        walk(in, a, to);
    } else if (wait) {
        in.yaw = a.yaw + sinf(match.time * .7f + me) * dt;
        in.pitch = a.pitch * .95f;
        in.crouch = me % 3 == 0;
    } else {
        walk(in, a, goal.console);
        look(a, in, console, dt, 4);
    }
    // stuck?
    a.stuck += dt;
    if (a.stuck > 1.2f) {
        bool wants = fabsf(in.forward) + fabsf(in.side) > .5f;
        if (wants && a.enemy < 0 && length(a.body.at - a.stuckAt) < .5f) a.hold = .6f;
        a.stuck = 0;
        a.stuckAt = a.body.at;
    }
    if (a.hold > 0) {
        a.hold -= dt;
        in.jump = a.hold > .3f;
        in.side = a.strafe >= 0 ? 1 : -1;
        if (a.hold <= 0) a.strafe = -a.strafe;
    }
}
