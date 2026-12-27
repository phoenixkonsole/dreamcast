// Kapitel 8: Neonregen. Ein Gang durch die Stadt, eine Suppe, und dann rechnet
// VESTA zu Ende. Barrikade, Läufer, Flug über die Dächer, der Turm.
#include "game.h"

using namespace neon;

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static bool living(const Soldier &f) { return f.active && f.health > 0; }
static float angle(Vec from, Vec to) { return atan2f(to.y - from.y, to.x - from.x); }
static Vec heading(float a) { return {cosf(a), sinf(a)}; }
constexpr int MIRA = 0, GARDE = 1, GARDES = 6, THEIRS = 7;      // Plätze in foe
// Vier Füße unter den Rumpf: vorn links, vorn rechts, hinten links, hinten rechts
static void plant(Strider &w) {
    const Vec f = heading(w.yaw), l{-f.y, f.x};
    for (int k = 0; k < 4; ++k) w.foot[k] = w.from[k] = w.to[k] = grounded(w.pos + f * (k & 2 ? -2.3f : 2.3f) + l * (k & 1 ? -2.3f : 2.3f));
}
constexpr float SPARK_LIFE = .35f;

namespace neon {
Vec wayAt(float s) {
    const int k = int(clamp(s, 0, WAYPOINTS - 1.001f));
    const float t = clamp(s, 0, WAYPOINTS - 1.f) - k;
    auto at = [](int i) { return FLIGHT[i < 0 ? 0 : i >= WAYPOINTS ? WAYPOINTS - 1 : i]; };
    const Vec a = at(k - 1), b = at(k), c = at(k + 1), d = at(k + 2);
    return (b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * (t * t) + (b * 3 - a - c * 3 + d) * (t * t * t)) * .5f;
}
}  // namespace neon

// ------------------------------------------------------------------ Aufstellung

int Game::machine(Vec at, bool fight) {
    const int k = spare(THEIRS, FOES);
    if (k < 0) return -1;
    Soldier &f = foe[k] = Soldier{};
    f.who = ENEMY;
    f.active = true;
    f.pos = grounded(at);
    f.aim = f.pos;
    f.yaw = angle(f.pos, me.pos);
    f.watch = f.yaw;
    f.fight = f.rally = fight;
    f.health = 66;
    f.phase = random();
    f.look = uint8_t(random() * 4);
    f.cool = 1 + random() * 1.4f;
    return k;
}

static Vec onLink(const Link &l, float t, float side) {
    const Vec a = NODES[l.a], b = NODES[l.b], d = unit(b - a);
    return mix(a, b, t) + Vec{-d.y, d.x} * (side * l.half);
}

// Ein Passant irgendwo auf den Wegen; am Anfang auch in der Nähe, später außer Sicht
bool Game::stroll(int k, bool first) {
    Extra &e = extra[k];
    Walker &w = walker[k];
    for (int n = 0; n < (first ? 60 : 4); ++n) {
        const int l = int(random() * LINK_COUNT) % LINK_COUNT;
        const float side = random() * 2 - 1;
        const Vec at = grounded(onLink(LINKS[l], random(), side));
        const float d = flat(at, me.pos);
        if (d < (first ? 5 : 24) || d > 58 || !walkable(at)) continue;
        if (!first && d < 48 && dot(at - me.pos, forward()) > 0 && clear(eye(), at + Vec{0, 0, 1.4f})) continue;
        e = Extra{};
        w = Walker{};
        w.link = uint8_t(l);
        w.back = random() < .5f;
        w.side = side;
        auto civil = [&] { const float r = random(); return uint8_t(r < .46f ? 0 : r < .84f ? 1 : 2); };      // wenige sehen aus wie Mira
        w.look = crimson > 0 ? random() < .42f ? SERVANT : civil() : random() < .17f ? SERVANT : civil();
        w.cool = random() * 2;
        e.active = true;
        e.pos = at;
        e.post = grounded(onLink(LINKS[l], w.back ? 0 : 1, side));
        e.phase = random();
        e.ours = w.look != SERVANT;
        if (random() < .16f) { e.mode = 1; w.wait = 6 + random() * 20; }
        return true;
    }
    return false;
}

void Game::beginNeon(Stage s) {
    travel(NEON);
    stage = night::OVER;
    vale = valley::NONE;
    lake = ice::NONE;
    town = city::NONE;
    field = war::NONE;
    beach = shore::NONE;
    fate = last::NONE;
    era = s;
    chapter = 8;
    for (Soldier &f : foe) f = Soldier{};
    for (Shaft &a : shaft) a = Shaft{};
    for (Fire &f : fire) f = Fire{};
    for (Blast &b : blast) b = {{}, 9, 0};
    for (Tracer &t : tracer) t = {{}, {}, 9, false};
    for (Rocket &r : rocket) r = Rocket{};
    for (Jet &j : jet) j = Jet{};
    for (Puff &p : puff) p = Puff{};
    for (Trap &t : trap) t = Trap{};
    for (Dino &d : dino) d.active = false;
    for (Soldier &w : squad) w = Soldier{};
    for (Extra &e : extra) e = Extra{};
    for (Walker &w : walker) w = Walker{};
    for (Strider &w : strider) w = Strider{};
    for (Drone &d : drone) d = Drone{};
    for (Missile &m : missile) m = Missile{};
    for (Stone &q : stone) q = Stone{};
    heli = Heli{};
    fires = nextBlast = nextTracer = crumbs = felled = phase = wave = nextMissile = 0;
    shake = flare = heat = white = tearSize = shield = sunk = tilt = deaf = 0;
    aboard = freed = false;
    world.lid = {};
    black = 1;
    saidLines = s == ARRIVE ? 0 : saidLines | 255;
    crimson = s > SUPPER ? 1 : 0;
    outage = 0;
    for (float &r : relay) r = s > SUMMIT ? 0 : 520;

    me = Player{};
    me.arm = shore::RAIL;
    me.armed = s > TURN;
    me.clip = shore::ARMS[shore::RAIL].clip;
    me.spare = 270;
    me.pos = grounded(s == ARRIVE ? START : s <= ALLEYS ? STOOL : s <= WALKERS ? Vec{160.5f, 132} : s == RIDE ? PAD : s == SUMMIT ? TOP : Vec{152, 246});
    me.yaw = s == ARRIVE ? PI / 2 : s <= TURN ? angle(me.pos, {104.3f, 83}) : s == ALLEYS ? .4f : s == FALLOUT ? .8f : PI / 2;
    plotFields();
    squad[WHITLOCK].active = true;
    squad[WHITLOCK].who = WHITLOCK;
    squad[WHITLOCK].kind = Soldier::RIFLEMAN;
    squad[WHITLOCK].ours = true;
    gather();
    if (s <= TURN && s > ARRIVE) { squad[WHITLOCK].pos = grounded(STOOL + Vec{1.9f, .7f}); squad[WHITLOCK].yaw = PI / 2; }
    if (s == ARRIVE) { squad[WHITLOCK].pos = grounded(START + Vec{2, 2}); squad[WHITLOCK].yaw = 1.2f; }

    Soldier &m = foe[MIRA];
    m.who = ENEMY;               // Figuren aus foe; auf welcher Seite, sagt „ours“
    m.active = m.ours = m.woman = true;
    m.health = 100;
    m.pos = m.aim = grounded(s <= TURN ? MIRA_AT : me.pos + Vec{-2, -1});
    m.yaw = m.watch = s <= SUPPER ? -PI / 2 : PI / 2;
    m.fight = s > SUPPER;
    auto garde = [&](int k, Vec at, float watch) {
        Soldier &f = foe[GARDE + k] = Soldier{};
        f.who = ENEMY;
        f.active = f.ours = f.fight = true;
        f.kind = Soldier::OFFICER;
        f.health = 100;
        f.pos = f.aim = grounded(at);
        f.yaw = f.watch = watch;
        f.guard = 1;
        f.phase = random();
        f.cool = random();
    };
    if (s <= WALKERS) for (int k = 0; k < GARDES; ++k) garde(k, {152.2f + k * 3.35f, 140.2f - (k == 2 ? 2.6f : 0)}, PI / 2);
    if (s <= SUPPER) for (const Vec at : {Vec{101.5f, 72}, Vec{106.2f, 83.9f}, Vec{120.2f, 76.5f}, Vec{100.4f, 74.6f}}) {      // Diener auf dem Markt
        const int k = machine(at, false);
        foe[k].yaw = foe[k].watch = angle(at, {110, 77});
    }
    if (s < RIDE) for (int k = 0; k < PEDS; ++k) stroll(k, true);
    enterNeon(s);
}

void Game::enterNeon(Stage s) {
    era = s;
    stageTime = goalTime = 0;
    phase = wave = 0;
    switch (s) {
        case ARRIVE: say(WHERE); break;
        case SUPPER: say(MIRA_1); break;
        case TURN: {
            crimson = 1;
            outage = 0;
            say(KILLING);
            sound(CHIME, me.pos, 1, false);
            int n = 0;
            for (Soldier &f : foe) if (living(f) && !f.ours) { f.fight = f.rally = true; f.cool = .6f + random(); ++n; }
            for (const Vec at : {Vec{101.5f, 72}, Vec{110, 87}, Vec{120.2f, 76.5f}, Vec{122, 70}}) if (n < 4) { machine(at, true); ++n; }
            wave = 4;
            foe[MIRA].fight = true;
            break;
        }
        case ALLEYS: me.armed = true; say(GUARDS); break;
        case BARRICADE: {
            say(HOLD_1);
            for (Soldier &f : foe) if (living(f) && !f.ours && flat(f.pos, me.pos) > 25) f.active = false;
            for (int k = 0; k < HORDE; ++k) {
                Extra &e = extra[PEDS + k] = Extra{};
                e.active = true;
                e.mode = 1;
                e.pos = grounded({153.2f + (k % 9) * 1.75f + random() * .6f, 188 + (k / 9) * 3.0f + random() * .8f});
                e.post = {e.pos.x, 148 + random() * 26};
                e.phase = (k / 9 % 2) * .5f + random() * .06f;      // Gleichschritt, Reihe um Reihe
                e.wait = 0;
            }
            me.spare = fmaxf(me.spare, 270);
            break;
        }
        case WALKERS: {
            say(GROUND);
            Strider &w = strider[0] = Strider{};
            w.active = true;
            w.health = 1500;
            w.pos = grounded({160.5f, 232});
            w.yaw = -PI / 2;
            w.cool = 8;
            plant(w);
            me.spare = me.spare < 270 ? 270 : me.spare;
            break;
        }
        case RIDE:
            say(CLIMB_IN);
            heli = Heli{};
            heli.here = true;
            heli.pos = wayAt(0);
            heli.yaw = -PI / 2;
            heli.turn();
            me.yaw = me.pitch = 0;
            me.armed = true;
            me.reload = 0;
            me.health = 100;
            me.spare = 900;
            squad[WHITLOCK].ride = foe[MIRA].ride = true;
            for (Soldier &f : foe) if (!f.ours) f.active = false;
            sound(HOVER, me.pos, 1, false);
            for (int k = 0; k < 2; ++k) {                // sie stapfen unten weiter
                Strider &w = strider[k] = Strider{};
                w.active = true;
                w.health = 1e6f;
                w.pos = grounded({160.5f, 205.f - k * 36});
                w.yaw = -PI / 2;
                plant(w);
            }
            break;
        case SUMMIT:
            for (Extra &e : extra) e.active = false;
            for (Strider &w : strider) w.active = false;
            for (Drone &d : drone) d.active = false;
            for (int k = GARDE; k < FOES; ++k) foe[k].active = false;
            heli.here = false;
            me.pos = grounded(TOP);
            me.yaw = PI / 2;
            me.pitch = 0;
            me.fall = 0;
            me.grounded = true;
            me.health = 100;
            me.spare = 360;
            squad[WHITLOCK].ride = foe[MIRA].ride = false;
            squad[WHITLOCK].pos = grounded(TOP + Vec{2.4f, -.6f});
            foe[MIRA].pos = foe[MIRA].aim = grounded(TOP + Vec{-2.4f, -.4f});
            crumbs = 0;
            plotFields();
            say(LANDING);
            black = fmaxf(black, .6f);
            break;
        case FALLOUT:
            for (Soldier &f : foe) if (living(f) && !f.ours) { f.health = 0; f.side = random() < .5f ? 1 : -1; }      // ohne VESTA fallen sie um
            for (Drone &d : drone) d.health = fminf(d.health, 0);
            sound(CHIME, me.pos, 1, false);
            say(SILENT);
            break;
        case DONE: screen = OUTRO; card = 0; screenTime = 0; break;
        default: break;
    }
}

// ------------------------------------------------------------------ Treffer

void Game::sparks(Vec at, int count) {
    for (int k = 0; k < count; ++k) smoke(at, {random() * 3 - 1.5f, random() * 3 - 1.5f, random() * 2.6f}, SPARK_LIFE + random() * .3f, .09f, k & 1 ? 0xffffd080 : 0xff80e0ff);
}

void Game::scrap(Soldier &f, bool mine) {
    f.health = 0;
    if (mine) ++foesDown;
    sound(SCRAP, f.pos, .9f);
    sparks(f.pos + Vec{0, 0, 1.2f}, 5);
    smoke(f.pos + Vec{0, 0, 1.1f}, {0, 0, .8f}, 1.2f, .5f, 0xff201e24);
}

// Ein Schuss aus dem Schienengewehr: Diener, Marschkolonne, Drohnen, Läufer, Relais
void Game::volley8(Vec o, Vec dir) {
    const float power = shore::ARMS[me.arm].power;
    float hit = world.trace(o, dir, 160);
    enum { NOTHING, ROBOT, RANK, WALKER_, DRONE_, EYE, HULL_, RELAY_ } what = NOTHING;
    int which = 0;
    bool head = false;
    auto ball = [&](Vec c, float r) {
        const float along = dot(c - o, dir);
        if (along < 0 || along > hit || length(c - o - dir * along) > r) return false;
        hit = along;
        return true;
    };
    const float lax = riding() ? .25f : 0;
    for (int k = THEIRS; k < FOES; ++k) if (living(foe[k]) && !foe[k].ours) {
        const Vec p = foe[k].pos;
        if (ball(p + Vec{0, 0, .6f}, .32f) || ball(p + Vec{0, 0, 1.2f}, .34f)) { what = ROBOT; which = k; head = false; }
        if (ball(p + Vec{0, 0, 1.68f}, .19f)) { what = ROBOT; which = k; head = true; }
    }
    for (int k = 0; k < PEDS + HORDE; ++k) {
        const Extra &e = extra[k];
        if (!e.active || e.fall > 0 || (k < PEDS && (walker[k].look != SERVANT || crimson <= 0))) continue;
        if (ball(e.pos + Vec{0, 0, .95f}, .44f + lax) || ball(e.pos + Vec{0, 0, 1.6f}, .22f)) { what = k < PEDS ? WALKER_ : RANK; which = k; }
    }
    for (int k = 0; k < DRONES; ++k) if (drone[k].active && drone[k].health > 0 && ball(drone[k].pos, .55f + lax * 2)) { what = DRONE_; which = k; }
    for (int k = 0; k < STRIDERS; ++k) if (strider[k].active && strider[k].health > 0) {
        const Strider &w = strider[k];
        if (ball(w.pos + Vec{0, 0, w.tall}, 1.75f)) { what = HULL_; which = k; }
        const Vec c = w.eye();                          // das Auge liegt vor der Hülle
        const float along = dot(c - o, dir);
        if (along > 0 && along < hit + 2.2f && length(c - o - dir * along) < .85f && dot(dir, heading(w.yaw)) < 0) { hit = fminf(hit, along); what = EYE; which = k; }
    }
    if (era == SUMMIT) for (int k = 0; k < RELAYS; ++k) if (relay[k] > 0 && ball(RELAY[k], .95f)) { what = RELAY_; which = k; }
    const Vec at = o + dir * hit;
    streak(o + dir * 1.6f + Vec{0, 0, -.12f}, at, true);
    switch (what) {
        case ROBOT: {
            Soldier &f = foe[which];
            f.health -= head ? power * 2.2f : power;
            f.stun = .16f;
            f.side = dot(dir, heading(f.yaw)) < 0 ? 1 : -1;
            sparks(at, 3);
            if (f.health <= 0) scrap(f, true);
            break;
        }
        case RANK: case WALKER_: extra[which].fall = .01f; ++foesDown; sparks(at, 3); sound(SCRAP, at, .7f); break;
        case DRONE_: {
            Drone &d = drone[which];
            d.health -= power;
            sparks(at, 3);
            if (d.health <= 0) { ++foesDown; explode(d.pos, .8f); }
            break;
        }
        case EYE: case HULL_: {
            Strider &w = strider[which];
            const bool bare = what == EYE && w.open;
            w.health -= power * (bare ? 1.f : .04f);
            w.hit = bare ? 1 : .3f;
            sparks(at, bare ? 6 : 2);
            if (w.health <= 0) { w.fall = .001f; w.open = false; w.burst = 0; ++foesDown; say(DOWNED); sound(GROAN, w.pos, 1); }
            break;
        }
        case RELAY_:
            relay[which] -= power;
            sparks(at, 5);
            if (relay[which] <= 0) {
                relay[which] = 0;
                explode(RELAY[which], 1.6f);
                shake = 1;
                int left = 0;
                for (float r : relay) left += r > 0;
                if (left == 2) say(PLEA); else if (left == 1) say(LAST_ONE);
            }
            break;
        default: if (hit < 159) smoke(at, {0, 0, .8f}, .4f, .25f, 0xff8a94a8);
    }
}

// ------------------------------------------------------------------ Diener und Gardisten

void Game::trooper8(Soldier &f, int self, float dt) {
    f.flash = fmaxf(f.flash - dt, 0);
    f.stun = fmaxf(f.stun - dt, 0);
    if (f.ride) return;
    f.pos.z = mix(f.pos.z, world.height(f.pos.x, f.pos.y), clamp(dt * 16, 0, 1));
    if (f.health <= 0) {
        f.fall = fminf(f.fall + dt * 2.2f, 1);
        f.ready = approach(f.ready, 0, dt * 3);
        f.speed = 0;
        if (!f.ours && random() < dt * 1.5f && f.down < 8) sparks(f.pos + Vec{0, 0, .4f}, 2);
        if ((f.down += dt) > 40 && flat(f.pos, me.pos) > 25) f.active = false;
        return;
    }
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    if (!f.fight) {                                     // im Frieden: steht, dient, dreht den Kopf
        f.speed = approach(f.speed, 0, dt * 8);
        f.ready = 0;
        face(f.watch + .35f * sinf(time * .5f + self), 1);
        return;
    }
    const Vec o = f.pos + Vec{0, 0, 1.42f};
    if ((f.rethink -= dt) <= 0) {
        f.rethink = .4f + random() * .4f;
        f.mark = -1;
        float best = 62;
        if (!f.ours) {
            const float d = flat(f.pos, me.pos) * .8f;
            if (d < best && me.health > 0 && clear(o, eye() - Vec{0, 0, .15f})) { best = d; f.mark = PLAYER; }
            const Soldier &w = squad[WHITLOCK];
            const float m = flat(f.pos, w.pos);
            if (m < best && clear(o, w.pos + Vec{0, 0, 1.2f})) { best = m; f.mark = MATE; }
        }
        for (int k = 0; k < FOES; ++k) if (living(foe[k]) && foe[k].ours != f.ours) {
            const float d = flat(f.pos, foe[k].pos);
            if (d < best && clear(o, foe[k].pos + Vec{0, 0, 1.2f})) { best = d; f.mark = int8_t(k); }
        }
        if (f.ours && f.mark < 0) for (int k = self & 3; k < PEDS + HORDE; k += 4) {        // sonst in die Kolonne
            const Extra &e = extra[k];
            if (!e.active || e.fall > 0 || (k < PEDS && walker[k].look != SERVANT)) continue;
            const float d = flat(f.pos, e.pos);
            if (d < best && clear(o, e.pos + Vec{0, 0, 1.2f})) { best = d; f.mark = RANKS; f.lost = 0; aimAt[self < 0 ? FOES : self] = short(k); }
        }
        if (f.ours && f.mark < 0) for (int k = 0; k < STRIDERS; ++k) if (strider[k].active && strider[k].health > 0 && strider[k].health < 1e5f && flat(strider[k].pos, f.pos) < 80) { f.mark = TOWERING; aimAt[self < 0 ? FOES : self] = short(k); }
    }
    Vec at;
    bool aimed_ = foeAt(f.mark, at);
    const int slot = aimAt[self < 0 ? FOES : self];
    if (f.mark == RANKS) { at = extra[slot].pos; aimed_ = extra[slot].active && extra[slot].fall <= 0; }
    if (f.mark == TOWERING) { at = strider[slot].pos + Vec{0, 0, strider[slot].tall - 1.1f}; aimed_ = strider[slot].health > 0; }
    const float gap = aimed_ ? flat(f.pos, at) : 99;
    // Diener kommen näher, bis sie freie Sicht haben; sie rennen nicht, sie gehen
    const bool chase = !f.ours && f.rally;
    if (chase) f.aim = me.pos;
    const float left = flat(f.pos, f.aim);
    const bool go = f.stun <= 0 && (chase ? !aimed_ || gap > 9 + (self % 4) * 2.5f || (gap > 5 && f.cool > .5f && self % 2) : left > (f.speed > .2f ? .5f : 1.3f));
    if (go) {
        const Vec was = f.pos, to = steer(f.pos, f.aim, chase || flat(f.aim, me.pos) < 3);
        march(f, to, f.ours ? left > 6 ? 5.4f : 3 : aimed_ ? 1.9f : left > 24 ? 4.6f : 2.6f, dt);
        f.stuck = f.speed > 1 && flat(was, f.pos) < f.speed * dt * .25f ? f.stuck + dt : fmaxf(f.stuck - dt, 0);
        if (f.stuck > 2) { f.stuck = 0; f.pos = grounded(steer(f.pos, f.aim, chase)); }
        if (!aimed_ || f.ours) { f.ready = approach(f.ready, f.ours ? 0 : .4f, dt * 4); f.crouch = approach(f.crouch, 0, dt * 4); face(angle(was, to), 8); f.cool -= dt * .5f; if (f.ours && !aimed_) return; if (left > 6) return; }
    } else f.speed = approach(f.speed, 0, dt * 14);
    f.cool -= dt;
    f.crouch = approach(f.crouch, f.guard > .5f && (!aimed_ || f.cool > .5f) ? 1 : 0, dt * 4);
    if (!aimed_) { f.ready = approach(f.ready, .4f, dt * 2); if (!go) face(f.watch, 3); f.pitch = approach(f.pitch, 0, dt * 2); return; }
    const Vec to = at + Vec{0, 0, 1.1f} - o;
    const float d = length(to);
    face(atan2f(to.y, to.x), 6);
    f.pitch = approach(f.pitch, clamp(atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)), -.7f, .7f), dt * 3);
    f.ready = approach(f.ready, 1, dt * 3);
    if (f.ready < 1 || f.cool > 0 || f.stun > 0 || fabsf(wrap(atan2f(to.y, to.x) - f.yaw)) > .2f) return;
    f.cool = f.ours ? .35f + random() * .8f : ++f.burst % 3 ? .22f : 1.5f + random() * 1.5f;
    f.flash = .06f;
    const Vec dir = to * (1 / d), miss{random() * 2 - 1, random() * 2 - 1, random() * 1.2f - .4f};
    sound(f.ours ? RAILSHOT : LASER, f.pos, .55f);
    streak(o + dir * .9f, at + Vec{0, 0, 1.1f} + miss * (f.ours ? .7f : 1) + dir * 6, f.ours);
    if (f.mark == PLAYER) {
        const float chance = clamp(.40f - d * .006f, .08f, .34f) * (me.crouched ? .6f : 1) * (noise > 20 ? .6f : 1) * (stageTime < 2.5f ? 0 : 1);
        if (random() < chance && clear(o, eye() - Vec{0, 0, .15f})) hurt(11);
    } else if (f.mark == RANKS) {
        if (random() < .3f) { extra[slot].fall = .01f; sparks(at + Vec{0, 0, 1.2f}, 2); }
    } else if (f.mark >= 0 && f.mark < FOES && random() < (f.ours ? .30f : .16f)) {
        Soldier &q = foe[f.mark];
        q.health -= f.ours ? 34 : 20;
        q.side = dot(dir, heading(q.yaw)) < 0 ? 1 : -1;
        if (f.mark == MIRA) q.health = 100;
        if (!q.ours) { sparks(q.pos + Vec{0, 0, 1.2f}, 2); if (q.health <= 0) scrap(q, false); }
        else { smoke(q.pos + Vec{0, 0, 1.2f}, {0, 0, .4f}, .35f, .3f, 0xff8a2418); if (q.health <= 0) sound(AGONY, q.pos, .7f); }
    }
}

// ------------------------------------------------------------------ Leute auf der Straße

void Game::townsfolk(float dt) {
    const bool war = crimson > 0;
    int tries = 0;
    for (int k = 0; k < PEDS; ++k) {
        Extra &e = extra[k];
        Walker &w = walker[k];
        const float away = flat(e.pos, me.pos);
        if (!e.active || away > 64 || (e.fall > 9 && away > 40)) { if (tries < 3) { ++tries; stroll(k, false); } continue; }
        if (e.fall > 0) { e.fall += dt; e.speed = 0; continue; }
        const bool robot = w.look == SERVANT;
        w.cool -= dt;
        e.sink = fmaxf(e.sink - dt, 0);                  // Mündungsfeuer
        float speed = robot ? 1.05f : 1.1f + (k * 13 % 10) * .06f;
        if (war && !robot) speed = 4.4f + (k * 7 % 10) * .14f;
        if (war && robot) {                              // sucht den nächsten Menschen
            speed = 1.5f;
            if (w.cool <= 0) {
                w.cool = .8f + random() * 1.2f;
                int prey_ = -1;
                float best = 13;
                for (int q = 0; q < PEDS; ++q) if (extra[q].active && extra[q].fall <= 0 && walker[q].look != SERVANT) { const float d = flat(extra[q].pos, e.pos); if (d < best) { best = d; prey_ = q; } }
                const Vec o = e.pos + Vec{0, 0, 1.4f};
                if (away < 17 && era >= TURN && stageTime > 4 && random() < .5f && clear(o, eye() - Vec{0, 0, .1f})) {
                    e.post = e.pos + (me.pos - e.pos) * .02f;
                    e.sink = .08f;
                    streak(o, eye() + Vec{random() - .5f, random() - .5f, -.1f}, false);
                    sound(LASER, o, .5f);
                    if (random() < .3f) hurt(7);
                } else if (prey_ >= 0) {
                    Extra &v = extra[prey_];
                    e.sink = .08f;
                    if (away < 60) { streak(o, v.pos + Vec{0, 0, 1.2f}, false); sound(LASER, o, .4f); }
                    if (random() < .55f) { v.fall = .01f; if (away < 45 && random() < .5f) sound(random() < .5f ? SCREAM : AGONY, v.pos, .6f); smoke(v.pos + Vec{0, 0, 1.2f}, {0, 0, .4f}, .35f, .3f, 0xff8a2418); }
                }
            }
            if (e.sink > 0) { e.speed = 0; continue; }
        }
        if (e.mode == 1) {                               // steht, schaut, redet
            e.speed = 0;
            if ((w.wait -= dt) <= 0 || war) { e.mode = 0; if (war && !robot && random() < .25f) { e.mode = 2; w.wait = 4 + random() * 8; } }
            continue;
        }
        if (e.mode == 2) { e.speed = 0; if ((w.wait -= dt) <= 0) e.mode = 0; continue; }        // kauert
        const float left = flat(e.pos, e.post);
        if (left < .8f) {                                // nächste Straße
            const int node = w.back ? LINKS[w.link].a : LINKS[w.link].b;
            int pick_ = w.link, seen = 0;
            for (int l = 0; l < LINK_COUNT; ++l) if (l != w.link && (LINKS[l].a == node || LINKS[l].b == node) && random() * ++seen < 1) pick_ = l;
            w.link = uint8_t(pick_);
            w.back = LINKS[pick_].b == node;
            e.post = grounded(onLink(LINKS[pick_], w.back ? 0 : 1, w.back ? -w.side : w.side));
            if (!war && random() < .08f) { e.mode = 1; w.wait = 3 + random() * 9; }
            continue;
        }
        e.speed = approach(e.speed, speed, dt * 6);
        const Vec d = (e.post - e.pos) * (1 / left), was = e.pos;
        Vec next = e.pos + d * fminf(e.speed * dt, left);
        // dem Spieler und Hindernissen ausweichen
        const float g = flat(next, me.pos);
        if (g < 1.1f && g > .01f) next = next + (next - me.pos) * ((1.1f - g) * 4 * dt / g) + Vec{-d.y, d.x} * (dt * 1.2f);
        next.z = e.pos.z;
        if ((k + frameless) % 3 == 0 || away < 20) { const Vec p = next; world.push(next, .32f); if (flat(p, next) > .002f) next = next + Vec{-d.y, d.x} * ((k & 1 ? 1 : -1) * e.speed * dt * .8f); }
        if (walkable(next)) { e.pos.x = next.x; e.pos.y = next.y; }
        else { w.wait += dt; if (w.wait > .6f) { w.wait = 0; e.post = grounded(NODES[w.back ? LINKS[w.link].a : LINKS[w.link].b]); if (flat(e.pos, e.post) < 2) e.active = false; else e.pos = e.pos + d * .3f; } }
        e.phase += flat(was, e.pos) / (e.speed > 3 ? 2.5f : 1.45f);
        e.phase -= floorf(e.phase);
    }
    ++frameless;
}

// Die Kolonne: Reihe um Reihe im Gleichschritt die Allee herab
void Game::horde8(float dt) {
    int standing_ = 0;
    for (int k = PEDS; k < PEDS + HORDE; ++k) {
        Extra &e = extra[k];
        if (!e.active) continue;
        e.sink = fmaxf(e.sink - dt, 0);
        if (e.fall > 0) {
            e.speed = 0;
            if ((e.fall += dt) > 5 && era == BARRICADE && stageTime < 66 && k % 4) {      // hinten kommen neue
                e.fall = 0;
                e.pos = grounded({153.2f + ((k - PEDS) % 9) * 1.75f + random() * .6f, 233 + random() * 5});
                e.post = {e.pos.x, 148 + random() * 26};
                e.mode = 1;
                e.phase = fmodf(time * .9f, 1);
            }
            continue;
        }
        ++standing_;
        const float left = flat(e.pos, e.post);
        if (left < .6f) {
            e.speed = 0;
            e.mode = 3;
            if ((e.wait -= dt) <= 0) {
                e.wait = 1.4f + random() * 3;
                e.sink = .08f;
                const Vec o = e.pos + Vec{0, 0, 1.35f};
                streak(o, me.pos + Vec{random() * 9 - 4.5f, random() * 2 - 1, 1 + random() * 1.4f}, false);
                sound(LASER, o, .4f);
                if (random() < (me.crouched ? .03f : .10f) && clear(o, eye() - Vec{0, 0, .1f})) hurt(9);
                if (random() < .12f) { const int g = GARDE + int(random() * GARDES); if (living(foe[g])) { foe[g].health -= 14; if (foe[g].health <= 0) sound(AGONY, foe[g].pos, .8f); } }
                if (random() < .16f && e.post.y > 149) e.post.y -= 5;
            }
            continue;
        }
        e.mode = 1;
        e.speed = 1.75f;
        const Vec d = (e.post - e.pos) * (1 / left);
        e.pos.x += d.x * fminf(e.speed * dt, left);
        e.pos.y += d.y * fminf(e.speed * dt, left);
        e.pos.z = world.land(e.pos.x, e.pos.y);
        const float before = e.phase;
        e.phase += e.speed * dt / 1.45f;
        if (e.phase >= 1) e.phase -= 1;
        if (k % 30 == 0 && (before < .5f) != (e.phase < .5f) && flat(e.pos, me.pos) < 60) sound(SERVO, e.pos, .6f);
    }
    wave = standing_;
}

// ------------------------------------------------------------------ Läufer, Drohnen, Raketen

void Game::striders(float dt) {
    for (int n = 0; n < STRIDERS; ++n) {
        Strider &w = strider[n];
        if (!w.active) continue;
        w.hit = fmaxf(w.hit - dt * 3, 0);
        if (w.fall > 0) {                                // knickt ein, schlägt auf, explodiert
            const float was = w.fall;
            w.fall += dt;
            w.open = false;
            if (random() < dt * 9) sparks(w.pos + Vec{random() * 3 - 1.5f, random() * 3 - 1.5f, fmaxf(w.tall - w.fall * 2.4f, 1)}, 4);
            if (was < 1.9f && w.fall >= 1.9f) { explode(w.pos + Vec{0, 0, 1}, 3.2f); shake = 1; for (int k = 0; k < 3; ++k) ignite(w.pos + Vec{random() * 4 - 2, random() * 4 - 2}, .8f + random()); }
            continue;
        }
        const bool far = era == RIDE;
        const float gap = flat(w.pos, me.pos);
        const Vec goal = far ? w.pos + Vec{0, -10} : Vec{160.5f + 3 * sinf(time * .13f + n), 168 + 14.f * n};
        const float want = far ? -PI / 2 : angle(w.pos, me.pos);
        w.yaw = wrap(w.yaw + clamp(wrap(want - w.yaw), -.5f * dt, .5f * dt));
        const float left = flat(w.pos, goal);
        const bool walking = left > 2 && w.charge <= 0 && w.burst <= 0;
        const Vec vel = walking ? unit(Vec{goal.x - w.pos.x, goal.y - w.pos.y}) * (far ? 2.2f : 3.4f) : Vec{};
        w.pos = w.pos + vel * dt;
        w.pos.z = 2;
        if (far && w.pos.y < 70) w.pos.y = 225;
        // Füße: je zwei über Kreuz, die anderen beiden tragen
        const Vec f = heading(w.yaw), l{-f.y, f.x};
        auto rest = [&](int k) { return grounded(w.pos + f * (k & 2 ? -2.3f : 2.3f) + l * (k & 1 ? -2.3f : 2.3f) + vel * .45f); };
        bool busy = false;
        for (int k = 0; k < 4; ++k) if (w.step[k] < 1) {
            busy = true;
            if ((w.step[k] += dt / .46f) >= 1) {
                w.step[k] = 1;
                w.foot[k] = w.to[k];
                sound(STOMP, w.foot[k], 1);
                if (!far && gap < 60) shake = fmaxf(shake, .28f * (1 - gap / 60));
                smoke(w.foot[k], {0, 0, .5f}, .7f, .6f, 0xff303848);
            } else { const float t = w.step[k]; w.foot[k] = mix(w.from[k], w.to[k], t * t * (3 - 2 * t)) + Vec{0, 0, sinf(t * PI) * 1.5f}; }
        }
        if (!busy) {
            const int a = w.next ? 0 : 1, b = w.next ? 3 : 2;
            if (flat(w.foot[a], rest(a)) > .7f || flat(w.foot[b], rest(b)) > .7f) for (int k : {a, b}) { w.from[k] = w.foot[k]; w.to[k] = rest(k); w.step[k] = .001f; }
            w.next ^= 1;
        }
        w.tall = mix(w.tall, 5.6f + .22f * sinf(time * 2.1f + n) - (w.burst > 0 ? .4f : 0), clamp(dt * 4, 0, 1));
        if (far || era != WALKERS || me.health <= 0) continue;
        // Angriff: zwei Gewehre, dann öffnet sich das Auge und sammelt Licht
        if (w.burst > 0) {                               // der Strahl zieht eine Naht über die Straße
            const Vec was = w.mark;
            w.burst -= dt;
            const Vec side = unit(Vec{w.mark.y - w.pos.y, w.pos.x - w.mark.x});
            w.mark = w.mark + side * ((n & 1 ? -1 : 1) * 7 * dt);
            if (int(w.burst * 9) != int((w.burst + dt) * 9)) { explode(grounded(w.mark), .9f); const float d = flat(w.mark, me.pos); if (d < 3) hurt(26 * (1 - d / 3) + 5); }
            for (int k = 0; k <= GARDES; ++k) if (k != MIRA && living(foe[k]) && flat(foe[k].pos, was) < 1.6f) { foe[k].health = 0; sound(SCREAM, foe[k].pos, 1); }
            if (w.burst <= 0) { w.open = false; w.cool = 3.4f + random() * 2; }
            continue;
        }
        if (w.charge > 0) {
            w.charge += dt / 2.3f;
            if (w.charge < .72f) w.mark = me.pos - unit(Vec{w.pos.y - me.pos.y, me.pos.x - w.pos.x}) * 3.4f;      // ab hier steht das Ziel fest: ausweichen!
            if (w.charge >= 1) { w.charge = 0; w.burst = 1; sound(BEAMSHOT, w.pos, 1); }
            continue;
        }
        w.cool -= dt;
        if (w.cool <= 0 && gap < 75 && clear(w.eye() + heading(w.yaw), eye())) { w.charge = .001f; w.open = true; sound(CHARGE8, w.pos, 1); once(12, TALL); continue; }
        if ((w.gun -= dt) <= 0 && gap < 70) {
            w.gun = w.cool > 1.2f ? .13f : .5f;
            const Vec o = w.pos + f * 1.6f + l * (int(++w.pitch) & 1 ? 1.5f : -1.5f) + Vec{0, 0, w.tall - 1.6f};
            streak(o, me.pos + Vec{random() * 6 - 3, random() * 6 - 3, random() * 1.6f}, false);
            if (int(w.pitch) % 3 == 0) sound(LASER, o, .8f);
            if (random() < (me.crouched ? .03f : .08f) && clear(o, eye())) hurt(8);
        }
    }
}

void Game::drones8(float dt) {
    const Vec heart = riding() ? heli.pos + Vec{0, 0, 1} : eye();
    for (int k = 0; k < DRONES; ++k) {
        Drone &d = drone[k];
        if (!d.active) continue;
        d.age += dt;
        if (d.health <= 0) {                             // trudelt brennend ab
            d.vel.z -= 12 * dt;
            d.pos = d.pos + d.vel * dt;
            d.roll += dt * 14;
            if (random() < dt * 20) smoke(d.pos, {0, 0, .5f}, .9f, .4f, 0xff282428);
            if (d.pos.z < world.land(d.pos.x, d.pos.y) || d.age > 60) d.active = false;
            continue;
        }
        const Vec a = heart + (riding() ? heli.l * d.aim.x + heli.f * d.aim.y + Vec{0, 0, d.aim.z} : Vec{d.aim.x * cosf(time * .3f + k), d.aim.x * sinf(time * .3f + k * 1.7f), d.aim.z})
                    + Vec{sinf(time * 1.3f + k * 2), cosf(time * 1.1f + k), sinf(time * 1.7f + k * 3) * .7f} * 1.6f;
        const Vec to = a - d.pos;
        const Vec want = (riding() ? heli.vel : Vec{}) + to * fminf(1.7f, 20 / fmaxf(length(to), .1f));
        d.vel = d.vel + (want - d.vel) * clamp(dt * 3, 0, 1);
        d.pos = d.pos + d.vel * dt;
        d.roll = approach(d.roll, clamp(-dot(d.vel - (riding() ? heli.vel : Vec{}), {0, 1, 0}) * .04f, -.5f, .5f), dt * 2);
        if ((d.cool -= dt) > 0 || length(to) > 14) continue;
        d.cool = ++d.shot % 4 ? .16f : 1.6f + random() * 1.4f;
        streak(d.pos, heart + Vec{random() * 2 - 1, random() * 2 - 1, random() * 1.6f - .6f}, false);
        sound(LASER, d.pos, .5f);
        if (riding()) { if (random() < .36f) { heli.hull -= 2.4f; me.hurt = fmaxf(me.hurt, .5f); shake = fmaxf(shake, .25f); if (random() < .3f) sparks(heli.at({random() - .5f, 1.1f, 1}), 3); } }
        else if (random() < .16f && clear(d.pos, eye())) hurt(7);
    }
}

void Game::swarm(int count) {
    for (int k = 0; k < DRONES && count > 0; ++k) if (!drone[k].active) {
        Drone &d = drone[k] = Drone{};
        d.active = true;
        d.health = 58;
        d.cool = 1.5f + random() * 1.5f;
        if (riding()) {
            d.aim = {11 + random() * 13, random() * 20 - 8, random() * 7 - 3};
            d.pos = heli.pos + heli.l * (48 + random() * 20) + heli.f * (random() * 50 - 10) + Vec{0, 0, random() * 14 - 4};
        } else {
            d.aim = {9 + random() * 8, 0, 4 + random() * 4};
            const float a = random() * 6.28f;
            d.pos = me.pos + Vec{cosf(a) * 40, sinf(a) * 40, 18};
        }
        d.vel = riding() ? heli.vel : Vec{};
        --count;
    }
}

void Game::comrade8(const Input &in, float dt) {
    Soldier &w = squad[WHITLOCK];
    if (w.ride) return;
    const float gap = flat(w.pos, me.pos);
    if (era == SUPPER) { w.speed = 0; w.yaw = angle(w.pos, foe[MIRA].pos); return; }
    w.fight = era >= TURN && era < FALLOUT;
    w.guard = 0;
    w.aim = w.pos;
    if (w.fight && gap < 14) {
        w.health = 60;
        trooper8(w, -1, dt);
        Vec at;
        if (foeAt(w.mark, at) || w.mark == RANKS || w.mark == TOWERING) return;
    } else { w.flash = fmaxf(w.flash - dt, 0); w.ready = approach(w.ready, 0, dt * 3); }
    w.crouch = approach(w.crouch, in.crouch ? 1 : 0, dt * 4);
    float want = gap > (w.speed > .1f ? 2.1f : 3.4f) ? gap > 7 ? 7.2f : gap > 4 ? 5 : 2.8f : 0;
    if (era == ARRIVE && gap < 9) want = fminf(want, 3.6f);
    if (in.crouch && gap < 6) want = fminf(want, 2.2f);
    follow(w, in, want, gap, false, dt);
}

// Am offenen Dach des Wagens: die Straße zieht vorbei, die Drohnen kommen von links
void Game::ride8(const Input &in, float dt) {
    const float rate = mix(2.1f, 1.1f, in.aim ? 1 : 0);
    me.yaw = clamp(me.yaw - in.turn * rate * dt - in.turnBy * rate / 2.1f, -1.35f, 1.35f);
    me.pitch = clamp(me.pitch + in.look * rate * .7f * dt + in.lookBy * rate / 2.1f, -1.0f, .6f);
    me.zoom = approach(me.zoom, in.aim ? 1 : 0, dt * 6);
    me.sway = mix(me.sway, clamp(in.turn + in.turnBy * 8, -1, 1), clamp(dt * 8, 0, 1));
    me.hurt = fmaxf(me.hurt - dt * 1.4f, 0);
    me.kick = fmaxf(me.kick - dt * 7, 0);
    me.flash = fmaxf(me.flash - dt, 0);
    me.cool -= dt;
    if (me.reload > 0) { if ((me.reload -= dt) <= 0) { const int n = shore::ARMS[me.arm].clip - me.clip; me.clip += n; me.spare -= n; } }
    else if (me.clip == 0 || (in.reload && me.clip < shore::ARMS[me.arm].clip)) { me.reload = shore::ARMS[me.arm].reload; sound(RELOAD, me.pos, .8f, false); }
    if (in.fire && me.clip > 0 && me.reload <= 0 && me.cool <= 0) shoot();

    static float whole = 0;
    if (whole <= 0) for (float s = 0; s < WAYPOINTS - 1; s += .05f) whole += length(wayAt(s + .05f) - wayAt(s));
    const float pace = whole / RIDE_TIME * clamp(stageTime * .4f, .15f, 1) * 1.06f * (heli.way > WAYPOINTS - 1.7f ? fmaxf((WAYPOINTS - 1 - heli.way) / .7f, .25f) : 1);
    const Vec p = wayAt(heli.way), q = wayAt(heli.way + .02f);
    heli.way += pace * dt * .02f / fmaxf(length(q - p), .02f);
    const Vec now = wayAt(heli.way), next = wayAt(heli.way + .14f);
    const float diff = wrap((flat(now, next) > .3f ? angle(now, next) : heli.yaw) - heli.yaw);
    heli.vel = (now - heli.pos) * (1 / fmaxf(dt, 1e-4f));
    heli.pos = now;
    heli.yaw = wrap(heli.yaw + diff * clamp(dt * 1.6f, 0, 1));
    heli.roll = mix(heli.roll, clamp(-diff * .45f, -.26f, .26f) + sinf(time * 1.7f) * .015f, clamp(dt * 1.8f, 0, 1));
    heli.pitch = mix(heli.pitch, clamp((next.z - now.z) * .02f, -.12f, .16f), clamp(dt, 0, 1));
    heli.turn();
    me.pos = heli.pos;
    if (heli.hull <= 0) { me.health = 0; explode(heli.pos, 2.5f); return; }
    if (heli.hull < 40) once(13, HULL);
    me.health = fmaxf(heli.hull, 1);
    // Wellen
    static constexpr struct { float at; int count; } waves[] = {{5, 3}, {13, 4}, {22, 4}, {31, 5}, {40, 5}, {49, 4}};
    if (wave < int(sizeof waves / sizeof *waves) && stageTime > waves[wave].at) { swarm(waves[wave].count); if (!wave) say(SWARM); ++wave; }
    if (stageTime > 17) once(14, BURNING);
    if (stageTime > 28) once(15, OCEAN);
    if (random() < dt * .9f) explode(grounded(heli.pos + heli.l * (50 + random() * 60) + heli.f * (random() * 90 - 45)) + Vec{0, 0, random() < .5f ? 1.f : 24.f}, 2 + random() * 2);
    if (heli.way >= WAYPOINTS - 1.03f) enterNeon(SUMMIT);
}

// ------------------------------------------------------------------ Ablauf

void Game::stepNeon(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    for (Missile &m : missile) if (m.age >= 0) m.age += dt;
    if (era == RIDE) {
        ride8(in, dt);
        drones8(dt);
        striders(dt);
        return;
    }
    pathfind();
    const bool held = era == SUPPER;
    Input still = in;
    if (held) { still.forward = still.side = 0; still.jump = still.run = still.crouch = false; me.pos.x = mix(me.pos.x, STOOL.x, clamp(dt * 3, 0, 1)); me.pos.y = mix(me.pos.y, STOOL.y, clamp(dt * 3, 0, 1)); }
    if (era == ARRIVE) still.run = in.run;
    const Vec before = me.pos;
    movePlayer(still, dt);
    if (flat(before, me.pos) > 1.5f) me.pos = before;
    trail();
    comrade8(in, dt);
    if (era < RIDE) townsfolk(dt);
    if (era == BARRICADE || era == WALKERS) horde8(dt);
    striders(dt);
    drones8(dt);

    // Mira bleibt in der Nähe, die Garde an ihrer Mauer
    Soldier &m = foe[MIRA];
    if (era >= TURN) {
        const Vec post = era == BARRICADE || era == WALKERS ? Vec{157.6f, 139.6f} : me.pos - heading(me.yaw + .7f) * 2.6f;
        if (flat(m.pos, me.pos) > 5 || era == BARRICADE) m.aim = post; else if (flat(m.pos, m.aim) < 1) m.aim = m.pos;
        m.guard = era == BARRICADE ? 1 : 0;
        m.health = 100;
        if (flat(m.pos, me.pos) > 40 && crumbs > 3) m.pos = grounded(crumb[0]);
    } else m.watch = angle(m.pos, me.pos);
    int them = 0;
    for (int k = 0; k < FOES; ++k) if (foe[k].active) {
        trooper8(foe[k], k, dt);
        them += living(foe[k]) && !foe[k].ours;
        if (living(foe[k])) for (int q = 0; q < k; ++q) if (living(foe[q])) {
            const float g = flat(foe[k].pos, foe[q].pos);
            if (g > .01f && g < .9f) { const Vec d = (foe[k].pos - foe[q].pos) * (dt / g); foe[k].pos.x += d.x; foe[k].pos.y += d.y; foe[q].pos.x -= d.x; foe[q].pos.y -= d.y; }
        }
    }
    // Krieg in der ganzen Stadt: fernes Feuer, Schreie, hinter den Dächern blitzt es
    if (crimson > 0 && era < FALLOUT) {
        if (random() < dt * 1.6f) { const Vec at = me.pos + heading(random() * 6.28f) * (35 + random() * 25); sound(random() < .5f ? LASER : random() < .5f ? RAILSHOT : era < SUMMIT ? SCREAM : BOOM, at, .5f); }
        if (random() < dt * .22f) { const float a = random() * 6.28f; explode(me.pos + heading(a) * (70 + random() * 40) + Vec{0, 0, era == SUMMIT ? -40.f : 26.f}, 3); }
    }

    switch (era) {
        case ARRIVE:
            if (stageTime > 6.5f) once(8, UPWARDS);
            if (flat(me.pos, {57.7f, 70}) < 9) once(9, HUNGRY);
            if (stageTime > 34) once(10, PEOPLE);
            if (lineTime < 1) for (int k = 0; k < TALK_COUNT; ++k) if (flat(me.pos, {TALKS[k].x, TALKS[k].y}) < TALKS[k].reach && !(saidLines >> k & 1)) { once(k, TALK[k]); break; }
            if (flat(me.pos, STOOL) < 2.6f) enterNeon(SUPPER);
            break;
        case SUPPER: {
            auto at = [&](float t) { return stageTime >= t && stageTime - dt < t; };
            if (at(6)) say(MIRA_2);
            if (at(11)) say(MIRA_3);
            if (at(17)) say(MIRA_4);
            if (at(21.5f)) say(MIRA_5);
            outage = stageTime > 25.5f ? clamp((stageTime - 25.5f) * 3, 0, 1) : 0;
            if (at(25.5f)) { sound(CHARGE8, me.pos, .8f, false); lineTime = fminf(lineTime, .4f); }
            if (stageTime > WAR_AT) { outage = 0; crimson = clamp((stageTime - WAR_AT) * 2, 0.01f, 1); }
            if (at(WAR_AT)) { say(VESTA_1); sound(CHIME, me.pos, 1, false); }
            if (at(WAR_AT + 5.5f)) say(VESTA_2);
            if (stageTime > WAR_AT + 10) enterNeon(TURN);
            break;
        }
        case TURN:
            if (!me.armed && stageTime > 2.4f) { me.armed = true; me.reload = 0; sound(RELOAD, me.pos, .9f, false); say(CATCH); }
            if (stageTime > 9) once(16, HEADS);
            if (them < 3 && wave < 11 && stageTime > 5) {
                static constexpr Vec door[] = {{101, 70}, {123, 75}, {112.5f, 98}, {96, 71}};
                const Vec at = door[wave % 4];
                if (flat(at, me.pos) > 9) machine(at, true);
                ++wave;
            }
            if (stageTime > 18) once(17, DYING);
            if (wave >= 11 && !them) enterNeon(ALLEYS);
            break;
        case ALLEYS: {
            static constexpr struct { Vec at; Vec from[3]; } ambush[] = {
                {{112.5f, 96}, {{112.5f, 113}, {106, 116}, {119, 116}}}, {{136, 75}, {{154, 66}, {158, 84}, {162, 76}}},
                {{120, 115.5f}, {{141, 112}, {141, 119}, {147, 115}}}, {{157, 84}, {{160, 106}, {154, 111}, {167, 103}}}, {{146, 116}, {{160, 101}, {166, 110}, {158, 93}}}};
            for (int k = 0; k < 5; ++k) if (!(phase >> k & 1) && flat(me.pos, ambush[k].at) < 9) { phase |= 1 << k; for (const Vec &p : ambush[k].from) machine(p, true); }
            if (me.pos.y > 126 && fabsf(me.pos.x - 160.5f) < 11) enterNeon(BARRICADE);
            break;
        }
        case BARRICADE:
            if (stageTime > 7) once(18, HOLD_2);
            if (stageTime > 34) once(19, HOLD_3);
            if (stageTime > 14 && them < 3 && stageTime < 66 && random() < dt * .5f) machine({random() < .5f ? 154.f : 167.f, 172}, true);
            if (stageTime > 26 && phase < 1) { phase = 1; swarm(3); }
            if (stageTime > 50 && phase < 2) { phase = 2; swarm(3); }
            if (random() < dt * .3f) { const Vec at{150 + random() * 21, 144 + random() * 34}; explode(grounded(at), 1.4f); for (int k = PEDS; k < PEDS + HORDE; ++k) if (extra[k].active && extra[k].fall <= 0 && flat(extra[k].pos, at) < 3.4f) extra[k].fall = .01f; }
            if (me.spare < 90) me.spare = 90;
            if (stageTime > 78 || (stageTime > 40 && wave < 12)) enterNeon(WALKERS);
            break;
        case WALKERS:
            if (me.spare < 90) me.spare = 90;
            if (stageTime > 5.6f && !phase) once(12, TALL);
            if (phase == 0 && strider[0].fall > 3.4f) {
                phase = 1;
                say(MORE);
                for (int n = 1; n < 3; ++n) {
                    Strider &w = strider[n] = Strider{};
                    w.active = true;
                    w.health = 5000;
                    w.pos = grounded({n == 1 ? 155.5f : 165.5f, 226.f + n * 6});
                    w.yaw = -PI / 2;
                    w.cool = 9 + n * 3;
                    plant(w);
                }
                heli = Heli{};
                heli.here = true;
                heli.yaw = -PI / 2;
                sound(HOVER, PAD, 1);
            }
            if (phase) {                                 // der Wagen sinkt herab
                heli.pos = PAD + Vec{0, 0, 2.5f + 16 * clamp(1 - (goalTime - wakeAt) / 3, 0, 1)};
                heli.turn();
                if (goalTime - wakeAt > 2.4f && flat(me.pos, PAD) < 3) enterNeon(RIDE);
            } else wakeAt = goalTime;
            break;
        case SUMMIT: {
            int left = 0;
            for (float r : relay) left += r > 0;
            if (stageTime > 4) once(20, RELAYS_1);
            if (left == 2 && lineTime < .3f) once(21, ANSWER);
            if (me.spare < 90) me.spare = 90;
            if (left && them < 5 && stageTime > 3 && random() < dt * .5f) machine(random() < .5f ? Vec{142, 268} : Vec{179, 268}, true);
            if (left && random() < dt * .10f) { int n = 0; for (const Drone &d : drone) n += d.active && d.health > 0; if (n < 3) swarm(1); }
            if (!left) enterNeon(FALLOUT);
            break;
        }
        case FALLOUT: {
            auto at = [&](float t) { return stageTime >= t && stageTime - dt < t; };
            crimson = fmaxf(1 - stageTime * .5f, 0);
            outage = clamp(stageTime * .5f, 0, .85f);
            if (at(5)) { say(TOO_LATE); sound(CHIME, me.pos, 1, false); }
            if (stageTime > 6.5f && stageTime < 26 && random() < dt * 3.4f) {
                Missile &r = missile[nextMissile++ % MISSILES];
                const float a = random() * 6.28f, d = 55 + random() * 110;
                r = {me.pos + Vec{cosf(a) * d, sinf(a) * d, -45}, 0};
                sound(WHOOSH, r.pos + Vec{0, 0, 45}, 1);
            }
            if (at(10)) say(LAUNCHED);
            if (at(14)) { say(RIFTING); sound(TEARING, RIFT, 1); }
            tear = RIFT + Vec{0, 0, ROOF + 2.6f};
            tearSize = clamp((stageTime - 14) / 2.5f, 0, 1);
            if (at(18)) say(COME);
            if (at(22)) say(STAY);
            if (at(27)) say(LATE);
            if (at(24)) { flare = 1; sound(THUNDER, me.pos, .8f, false); }
            if (stageTime > 24) shake = fmaxf(shake, .12f);
            const float d = flat(me.pos, RIFT);
            white = fmaxf(tearSize > .5f ? clamp(1 - (d - 1.2f) / 3, 0, 1) : 0, clamp((stageTime - LAST_CALL - 3) / 1.5f, 0, 1));
            if (tearSize > .8f && d < 1.5f) { ++felled; enterNeon(DONE); }
            else if (stageTime > LAST_CALL + 5) me.health = 0;
            break;
        }
        default: break;
    }
}
