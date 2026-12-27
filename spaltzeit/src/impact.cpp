// Kapitel 7: der letzte Tag. Herden auf der Flucht, das kleine Volk und sein
// Schiff, und am Ende der Einschlag.
#include "game.h"

using namespace last;

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static float angle(Vec from, Vec to) { return atan2f(to.y - from.y, to.x - from.x); }
static Vec heading(float a) { return {cosf(a), sinf(a)}; }
static bool stands(const Imp &q) { return q.active && q.health > 0; }
static constexpr float TORSO = .82f;

namespace last {
static float smooth(float a, float b, float t) { t = clamp((t - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }

Flight flightAt(float t) {
    Flight f{{228, 66, 58}, PI / 2, -.10f, 0};
    f.pos = f.pos + Vec{6 * sinf(t * .21f), 0, 1.6f * sinf(t * .5f)};
    const float hit = clamp(1 - fabsf(t - WALL_AT - 6.2f) / 2.6f, 0, 1), quake = clamp(1 - fabsf(t - QUAKE - 2.5f) / 2.5f, 0, 1);
    f.roll = .02f * sinf(t * .7f) + hit * .34f * sinf(t * 4.1f) + quake * .03f * sinf(t * 17);
    f.pitch += hit * .16f * sinf(t * 5.3f + 1) + .05f * smooth(STRIKE - 3, STRIKE, t);
    const float up = clamp((t - CLIMB) / (ORBIT - CLIMB), 0, 1);
    f.pos.z += up * up * 900;
    f.pos.y -= up * up * 160;
    f.pitch += .34f * smooth(CLIMB, CLIMB + 4, t) - .62f * smooth(CLIMB + 9, ORBIT, t);
    return f;
}

float starAt(float time, int stage, float stageTime) {
    const float base = stage <= ARRIVE ? .12f : stage <= HERDS ? .16f : stage <= WEAPON ? .22f : stage <= TRACKS ? .30f : stage <= LANDING_FIELD ? .40f : stage <= LOOSE ? .5f : .62f;
    return base + .01f * sinf(time * 3) + (stage == RUN ? fminf(stageTime / WARNING, 1) * .38f : stage == LIFT ? .38f : 0);
}
}  // namespace last

// Wände des Schiffs: um jeden Raum vier, mit Lücken für die Gänge. Die drei Sperren stehen am Ende der Liste.
void Game::embarkShip(int opened) {
    static Block wall[96];
    static Deck floor[ROOM_COUNT];
    static int fixed = 0;
    if (!fixed) {
        auto put = [&](float x0, float y0, float x1, float y1, float h) { wall[fixed++] = {(x0 + x1) / 2, (y0 + y1) / 2, 1, 0, fabsf(x1 - x0) / 2, fabsf(y1 - y0) / 2, h}; };
        for (int k = 0; k < ROOM_COUNT; ++k) {
            const Room &r = ROOMS[k];
            floor[k] = {(r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2, 1, 0, (r.x1 - r.x0) / 2 + 1.2f, (r.y1 - r.y0) / 2 + (k & 1 ? -.5f : 1.2f), DECK, DECK};
            if (k & 1) {                                // Gang zwischen zwei Räumen
                const float a = ROOMS[k - 1].y1, b = ROOMS[k + 1].y0;
                put(r.x0 - 1, a, r.x0, b, r.h);
                put(r.x1, a, r.x1 + 1, b, r.h);
                continue;
            }
            put(r.x0 - 1, r.y0 - 1, r.x0, r.y1 + 1, r.h);
            put(r.x1, r.y0 - 1, r.x1 + 1, r.y1 + 1, r.h);
            for (int end = 0; end < 2; ++end) {
                const float y = end ? r.y1 : r.y0 - 1;
                const int way = end ? k + 1 : k - 1;
                if (way < 0 || way >= ROOM_COUNT) { put(r.x0, y, r.x1, y + 1, r.h); continue; }
                put(r.x0, y, ROOMS[way].x0, y + 1, r.h);
                put(ROOMS[way].x1, y, r.x1, y + 1, r.h);
            }
        }
        static constexpr float half[KINDS][3] = {{1.5f, 1.5f, 2.6f}, {}, {.2f, .2f, 4}, {.62f, .5f, .95f}, {.6f, .6f, 1.35f}, {}, {1.3f, .55f, 1.05f}};
        for (const Site &q : ABOARD) wall[fixed++] = {q.x, q.y, cosf(q.yaw), sinf(q.yaw), half[q.kind][0], half[q.kind][1], half[q.kind][2]};
        wall[fixed++] = {REACTOR.x, REACTOR.y, .7071f, .7071f, 2.5f, 2.5f, 12};
        for (int k = 5; k > 0; k -= 2) put(ROOMS[k].x0, ROOMS[k - 1].y1 + .2f, ROOMS[k].x1, ROOMS[k - 1].y1 + .8f, 4);
        fixed -= 3;
    }
    aboard = true;
    gates = opened;
    world.blocks = wall;
    world.blockCount = fixed + 3 - opened;
    world.decks = floor;
    world.deckCount = ROOM_COUNT;
}

void Game::muster(int group, bool awake) {
    for (const Post &p : POSTS) if (p.group == group) {
        int slot = -1;
        for (int k = 0; k < IMPS && slot < 0; ++k) if (!imp[k].active) slot = k;
        for (int k = 0; k < IMPS && slot < 0; ++k) if (imp[k].health <= 0 && imp[k].fall > 3) slot = k;
        if (slot < 0) return;
        Imp &q = imp[slot] = Imp{};
        q.active = true;
        q.pos = q.home = q.aim = grounded({p.x, p.y});
        q.yaw = p.yaw;
        q.group = p.group;
        q.big = p.big;
        q.look = uint8_t(slot % 4);
        q.health = p.big ? 330 : 44;
        q.phase = random();
        q.voice = 1 + random() * 5;
        q.cool = 1 + random() * 1.5f;
        q.awake = awake;
        q.nerve = .8f + random() * .4f;
        if (awake) q.mode = Imp::TAKE_COVER, q.wait = 0;
    }
}

int Game::rabble(int group) const {
    int n = 0;
    for (const Imp &q : imp) n += stands(q) && q.group == group;
    return n;
}

void Game::rouse(int group) {
    bool first = true;
    for (Imp &q : imp) if (stands(q) && q.group == group && !q.awake) {
        q.awake = true;
        q.mode = Imp::TAKE_COVER;
        q.lift = .001f;                                 // springt vor Schreck
        q.wait = .25f + random() * .5f;
        q.cool = .9f + random() * 1.4f;
        if (first || random() < .4f) sound(q.big ? GROWL : SHRIEK, q.pos, 1);
        first = false;
    }
}

void Game::beginLast(Stage s) {
    travel(DOOMSDAY);
    stage = night::OVER;
    vale = valley::NONE;
    lake = ice::NONE;
    town = city::NONE;
    field = war::NONE;
    beach = shore::NONE;
    chapter = 7;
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
    for (Imp &q : imp) q = Imp{};
    for (Bolt &b : bolts) b = Bolt{};
    for (Rock &r : rocks) r = Rock{};
    heli = Heli{};
    fires = nextBlast = nextTracer = crumbs = felled = phase = wave = nextBolt = nextRock = gates = 0;
    shake = flare = heat = white = tearSize = shield = sunk = tilt = deaf = doom = 0;
    aboard = freed = false;
    world.lid = {};
    black = 1;
    if (s == ARRIVE) saidLines = 0;

    me = Player{};
    me.armed = true;
    me.arm = s > WEAPON ? shore::PLASMA : shore::THOMPSON;
    me.clip = shore::ARMS[me.arm].clip;
    me.spare = s > WEAPON ? 200 : 90;
    const Vec at = s == ARRIVE ? START : s == HERDS ? PATH[4] : s == STRANGERS ? PATH[6] : s <= TRACKS ? CAMP : s <= LOOSE ? PATH[10] : s <= LIFT ? LEVER + Vec{-2.5f, 0}
                 : s == CARGO ? INSIDE : s == BROOD ? Vec{410, 88} : s == ENGINES ? Vec{410, 131} : s == BRIDGE ? Vec{410, 176} : CONSOLE + Vec{0, -1.6f};
    leg = s == ARRIVE ? 1 : s == HERDS ? 5 : s == STRANGERS ? 7 : s <= TRACKS ? 8 : s <= LOOSE ? AT_FIELD : AT_FIELD + 1;
    if (s >= CARGO) embarkShip(s == CARGO ? 0 : s == BROOD ? 1 : s == ENGINES ? 2 : 3);
    me.pos = grounded(at);
    me.yaw = s >= CARGO ? PI / 2 : angle(me.pos, PATH[leg]);
    squad[WHITLOCK].active = true;
    squad[WHITLOCK].who = WHITLOCK;
    gather();

    if (s <= HERDS) {                                   // nördlich vom Wechsel weiden sie noch
        static constexpr float herd[][3] = {{226, 206, 1}, {246, 212, 1}, {206, 210, 1}, {218, 196, 3}, {232, 194, 3}, {240, 202, 3}, {252, 204, 3}, {211, 200, 3}, {222, 212, 3}, {202, 222, 0}, {238, 226, 0}, {256, 222, 0}, {216, 228, 0}};
        int k = 0;
        for (const auto &h : herd) {
            spawn(k, Species(int(h[2])), {h[0], h[1]}, ROAM);
            dino[k].yaw = PI / 2 + random() - .5f;      // alle schauen zum Stern
            if (h[2] == 0) dino[k].active = false;
            ++k;
        }
    }
    if (s >= STRANGERS && s <= LIFT) { spawn(13, TYRANT, {347, 322}, ROAM); dino[13].yaw = -2.6f; }
    if (s >= TRACKS && s < CARGO) for (int k = 0; k < 14; ++k) ignite({300 + random() * 60, 360 + random() * 60}, 2 + random() * 2);
    enterLast(s);
}

void Game::enterLast(Stage s) {
    fate = s;
    stageTime = goalTime = 0;
    auto clean = [&](int keep) { for (Imp &q : imp) if (q.group != keep && (q.health <= 0 ? q.fall > 2 : flat(q.pos, me.pos) > 22)) q.active = false; };
    auto caged = [&](int slot, Vec at, float scale) { spawn(slot, RAPTOR, at, ROAM); dino[slot].scale = scale; dino[slot].tame = true; };
    switch (s) {
        case HERDS: say(HERD); sound(CALL, {226, 206, 4}, 1); break;
        case STRANGERS:
            muster(0, false);
            caged(0, {279, 222}, .9f); caged(1, {287, 226}, 1); caged(2, {296, 210}, .85f);
            break;
        case WEAPON: say(TAKE_IT); break;
        case TRACKS:
            clean(0);
            muster(1, false);
            say(WARM);
            break;
        case LANDING_FIELD:
            clean(1);
            muster(2, false);
            say(VESSEL);
            caged(3, {312, 300}, .9f); caged(4, {334, 340}, 1); caged(5, {330, 288}, .95f);
            me.spare = me.spare < 160 ? 160 : me.spare;
            phase = 0;
            break;
        case LOOSE: {
            freed = true;
            say(FREE);
            Dino &t = dino[13];
            t.mood = CHARGE;
            t.timer = 0;
            sound(ROAR, t.pos, 1);
            sound(CREAK, LEVER, 1);
            shake = .6f;
            break;
        }
        case RUN: {
            say(SIREN);
            sound(KLAXON, me.pos, 1, false);
            doom = WARNING;
            nextRock = 0;
            heat = 0;
            for (Imp &q : imp) if (stands(q)) { q.mode = Imp::FLEE; q.awake = true; q.side = random() * 5 - 2.5f; q.left = q.pos.x > 300 ? AT_FIELD : AT_FIELD + 1; }
            int slot = 0;
            for (int k = AT_FIELD - 1; k < PATHS - 1; ++k) for (int n = 0; n < 5; ++n) {     // sie strömen aus dem ganzen Wald zum Schiff
                while (slot < IMPS && imp[slot].active && (stands(imp[slot]) || flat(imp[slot].pos, me.pos) < 40)) ++slot;
                if (slot >= IMPS) break;
                Imp &q = imp[slot] = Imp{};
                const Vec a = mix(PATH[k], PATH[k + 1], random());
                q.active = q.awake = true;
                q.mode = Imp::FLEE;
                q.health = 44;
                q.look = uint8_t(slot % 4);
                q.pos = q.home = grounded(a + Vec{random() * 12 - 6, random() * 12 - 6});
                q.side = random() * 5 - 2.5f;
                q.left = k + 1;
                q.phase = random();
                q.group = 2;
                q.voice = random() * 3;
            }
            break;
        }
        case LIFT: {
            say(UP);
            sound(HUM, me.pos, 1, false);
            Dino &t = dino[13];                          // der alte Freund schaut ihnen nach
            t.active = true;
            t.pos = grounded(BEAM + Vec{17, -13});
            t.yaw = angle(t.pos, BEAM);
            t.mood = SEARCH;
            t.speed = 0;
            for (Rock &r : rocks) r.live = false;
            break;
        }
        case CARGO:
            for (Imp &q : imp) q = Imp{};
            for (Dino &d : dino) d.active = false;
            for (Fire &f : fire) f = Fire{};
            for (Puff &p : puff) p = Puff{};
            for (Rock &r : rocks) r = Rock{};
            embarkShip(0);
            me.pos = grounded(INSIDE);
            me.fall = 0;
            me.yaw = PI / 2;
            me.pitch = 0;
            me.health = fmaxf(me.health, 90);
            me.spare = me.spare < 200 ? 200 : me.spare;
            tilt = 0;
            gather();
            muster(3, false);
            caged(0, {396.5f, 56}, .95f); caged(1, {396.5f, 65}, .8f); caged(2, {423.5f, 56}, .9f); caged(3, {423.5f, 65}, 1);
            for (int k = 0; k < 4; ++k) dino[k].yaw = k < 2 ? .1f : PI - .1f;
            say(HOLD_TIGHT);
            break;
        case BROOD: clean(3); embarkShip(1); sound(GATEHUM, {410, 78, DECK}, 1); muster(4, false); break;
        case ENGINES: clean(4); embarkShip(2); sound(GATEHUM, {410, 126, DECK}, 1); muster(5, false); break;
        case BRIDGE: {
            clean(5);
            embarkShip(3);
            sound(GATEHUM, {410, 170, DECK}, 1);
            muster(6, false);
            Imp &c = imp[CHIEF] = Imp{};
            c.active = c.big = true;
            c.group = 6;
            c.look = 3;
            c.health = 700;
            c.pos = c.home = c.aim = grounded({410, 194});
            c.yaw = -PI / 2;
            c.cool = 2;
            phase = 0;
            me.spare = me.spare < 200 ? 200 : me.spare;
            break;
        }
        case IMPACT: {
            for (Imp &q : imp) q.active = false;
            Imp &p = imp[0] = Imp{};
            p.active = true;
            p.mode = Imp::SERVE;
            p.health = 44;
            p.armed = false;
            p.pos = p.home = grounded(CONSOLE + Vec{.2f, -.3f});
            p.yaw = PI / 2;
            for (Bolt &b : bolts) b.live = false;
            say(SHAKING);
            break;
        }
        case DONE:
            screen = OUTRO;
            card = 0;
            screenTime = 0;
            break;
        default: break;
    }
}

// ------------------------------------------------------------------ das kleine Volk

void Game::spit(Imp &q, Vec at) {
    Bolt &b = bolts[nextBolt++ % PLASMAS];
    const float tall = q.big ? 1.55f : .86f;
    const Vec from = q.pos + heading(q.yaw) * (q.big ? .9f : .55f) + Vec{0, 0, tall};
    const float far = length(at - from), wide = q.big ? .035f : .06f;
    Vec d = unit(at - from) + Vec{(random() - .5f), (random() - .5f), (random() - .5f) * .6f} * (2 * wide);
    if (far > 30) d.z += .02f;
    b = {from, unit(d) * (q.big ? 25.f : 17.f), 0, false, true, q.big};
    q.flash = .08f;
    sound(ZAP, from, q.big ? 1 : .7f);
}

void Game::felledImp(Imp &q, Vec from, bool mine) {
    q.health = 0;
    q.fall = .01f;
    q.speed = 0;
    const Vec d = q.pos - from;
    q.side = d.x * cosf(q.yaw) + d.y * sinf(q.yaw) > 0 ? -1 : 1;         // fällt vom Schuss weg
    if (mine) ++foesDown;
    sound(q.big ? GROWL : SHRIEK, q.pos, 1);
    for (int k = 0; k < (q.big ? 5 : 2); ++k) smoke(q.pos + Vec{0, 0, q.big ? 1.2f : .7f}, {random() - .5f, random() - .5f, .7f}, .6f, q.big ? .7f : .4f, 0xff5a3a78);
    const bool led = [&] { for (const Imp &o : imp) if (stands(o) && o.big && o.group == q.group) return true; return false; }();
    for (Imp &o : imp) if (stands(o) && !o.big && o.mode != Imp::FLEE && o.group == q.group && flat(o.pos, q.pos) < (q.big ? 60 : 8)) {
        o.nerve -= q.big ? 2 : led ? .12f : .42f;
        if (!o.awake) { o.awake = true; o.mode = Imp::TAKE_COVER; }
    }
    if (q.big) once(9, BRAVE);
}

void Game::rabbleMind(Imp &q, float dt) {
    q.flash = fmaxf(q.flash - dt, 0);
    if (q.lift > 0 && fate != LIFT) { q.lift += dt; if (q.lift > .38f) q.lift = 0; }
    if (q.health <= 0) {
        if ((q.fall += dt) > 45 && flat(q.pos, me.pos) > 25) q.active = false;
        return;
    }
    const Vec foeAt_ = me.pos;
    const float gap = flat(q.pos, foeAt_);
    auto face = [&](float want, float rate) { q.yaw = wrap(q.yaw + clamp(wrap(want - q.yaw), -rate * dt, rate * dt)); };
    auto go = [&](Vec to, float speed) {
        const float a = angle(q.pos, to);
        face(a, q.big ? 4 : 9);
        q.speed = approach(q.speed, speed, dt * 14);
        Vec next = q.pos + heading(q.yaw) * (q.speed * dt);
        for (const Imp &o : imp) if (&o != &q && stands(o)) {
            const float d = flat(o.pos, next), r = q.big || o.big ? 1.3f : .8f;
            if (d > .01f && d < r) { next.x += (next.x - o.pos.x) / d * dt * 2.4f; next.y += (next.y - o.pos.y) / d * dt * 2.4f; }
        }
        world.push(next, q.big ? .55f : .34f);
        const float moved = flat(next, q.pos);
        const bool wall = !world.passable(q.pos, next) || (!aboard && world.height(next.x, next.y) < -.5f);
        if (!wall) { q.pos.x = next.x; q.pos.y = next.y; }
        q.phase += q.speed * dt / (q.big ? 1.9f : q.speed > 2.5f ? 1.15f : .8f);
        q.phase -= floorf(q.phase);
        return !wall && moved > q.speed * dt * .3f;
    };
    q.pos.z = mix(q.pos.z, world.height(q.pos.x, q.pos.y), clamp(dt * 16, 0, 1));
    if ((q.voice -= dt) <= 0) {
        q.voice = q.mode == Imp::PANIC || q.mode == Imp::FLEE ? .9f + random() * 1.4f : q.awake ? 2 + random() * 3 : 3.5f + random() * 6;
        if (gap < 45) sound(q.big ? GROWL : q.mode == Imp::PANIC || q.mode == Imp::FLEE ? SHRIEK : YAP, q.pos, q.mode == Imp::WORK ? .6f : .9f);
    }
    if (q.trip > 0) { q.trip = fmaxf(q.trip - dt, 0); q.speed = 0; q.ready = 0; return; }

    if (q.mode == Imp::FLEE) {                          // nur weg, den Weg entlang zum Strahl
        q.ready = 0;
        const Vec leg_ = PATH[q.left], prev = PATH[q.left - 1], along = unit(leg_ - prev);
        Vec to = leg_ + Vec{-along.y, along.x} * (q.left == PATHS - 1 ? q.side * .5f : q.side);
        if (flat(q.pos, to) < 3) {
            if (q.left < PATHS - 1) ++q.left;
            else if (fate == RUN) {                     // einer nach dem anderen wird hinaufgezogen, neue kommen nach
                q.wait += dt;
                q.pos.z += q.wait * q.wait * 9;
                q.speed = 0;
                if (q.wait > 2.4f) { q.wait = 0; q.left = AT_FIELD + 1 + int(random() * 2); q.pos = grounded(PATH[q.left - 1] + Vec{random() * 8 - 4, random() * 8 - 4}); q.active = flat(q.pos, me.pos) > 30; }
                return;
            }
        }
        if (fate == LIFT) return;
        const bool moved = go(to, 4.9f + (q.look & 3) * .35f);
        q.stuck = moved ? 0 : q.stuck + dt;
        if (q.stuck > .8f) { q.side = -q.side; q.pos = q.pos + (to - q.pos) * fminf(dt * 2, 1); }
        if (random() < dt * .05f) { q.trip = 1.5f; sound(SHRIEK, q.pos, 1); }
        return;
    }
    if (q.mode == Imp::SERVE) { q.speed = 0; return; }

    if (!q.awake) {                                     // trippelt umher, trägt Dinge, schnattert
        q.ready = approach(q.ready, 0, dt);
        if (!q.big && (q.wait -= dt) <= 0) { q.wait = 2.5f + random() * 4; q.aim = q.home + Vec{random() * 5 - 2.5f, random() * 5 - 2.5f}; }
        if (flat(q.pos, q.aim) > .5f && !q.big) { if (!go(q.aim, 1.3f)) q.aim = q.pos; } else { q.speed = approach(q.speed, 0, dt * 8); if (q.big) face(q.yaw + sinf(time * .4f + q.home.x) * .3f, .4f); }
        const float sense = me.hidden ? 6 : me.crouched ? 13 : aboard ? 19 : 24;
        if (gap < sense && fabsf(wrap(angle(q.pos, me.pos) - q.yaw)) < 1.9f && clear(q.pos + Vec{0, 0, 1}, eye())) rouse(q.group);
        else if (noise > 60 && gap < 42) rouse(q.group);
        return;
    }

    // Wen nimmt er aufs Korn?
    const Soldier &w = squad[WHITLOCK];
    const bool mate = q.look == 1 && flat(q.pos, w.pos) < gap + 6;
    const Vec mark = mate ? w.pos + Vec{0, 0, 1.2f} : eye() - Vec{0, 0, .28f};
    if (!q.big && q.mode != Imp::PANIC) {
        if (gap < 4.2f) q.nerve -= dt * 1.3f;
        else q.nerve = fminf(q.nerve + dt * .05f, 1);
        if (q.nerve <= 0) {
            q.mode = Imp::PANIC;
            q.wait = 3.5f + random() * 3;
            q.voice = 0;
            q.left = 0;
        }
    }
    switch (q.mode) {
        case Imp::PANIC: {                              // Arme hoch und schreiend im Zickzack davon
            q.ready = approach(q.ready, 0, dt * 6);
            q.wait -= dt;
            if ((q.cool -= dt) <= 0) {
                q.cool = .5f + random() * .7f;
                const float a = angle(me.pos, q.pos) + (random() - .5f) * 2.4f;
                q.aim = q.pos + heading(a) * 7;
                if (random() < .10f) { q.trip = 1.3f; sound(SHRIEK, q.pos, .9f); }
            }
            if (!go(q.aim, 5.2f)) q.aim = q.pos + heading(q.yaw + 1.6f + random()) * 5;
            if (q.wait <= 0) { q.mode = Imp::TAKE_COVER; q.nerve = .75f; q.wait = 0; q.cool = 1; }
            break;
        }
        case Imp::TAKE_COVER: {
            if (q.wait > 0) { q.wait -= dt; q.speed = 0; face(angle(q.pos, me.pos), 6); if (q.wait <= 0) q.left = 0; break; }
            if (q.left <= 0) {                          // einen Platz suchen: am liebsten hinter etwas
                float best = -1e9f;
                Vec found = q.pos;
                for (int k = 0; k < 7; ++k) {
                    const Vec p = grounded(q.pos + heading(random() * 2 * PI) * (2 + random() * (q.big ? 5 : 8)));
                    const float d = flat(p, me.pos), home = flat(p, q.home);
                    float good = random() * 2 - fmaxf(home - 11, 0) - fabsf(d - (q.big ? 11 : 16)) * .3f;
                    if (d < 6) good -= 8;
                    if (!world.passable(q.pos, p) || p.z < -.3f || !clear(q.pos + Vec{0, 0, .6f}, p + Vec{0, 0, .6f})) continue;
                    if (!q.big && !clear(p + Vec{0, 0, .7f}, eye())) good += 3;
                    if (good > best) { best = good; found = p; }
                }
                q.aim = found;
                q.left = 1;
                q.stuck = 0;
            }
            q.ready = approach(q.ready, q.big ? .7f : .2f, dt * 4);
            const bool moved = go(q.aim, q.big ? 2.7f : 4.3f);
            q.stuck = moved ? 0 : q.stuck + dt;
            if (flat(q.pos, q.aim) < .7f || q.stuck > .6f) { q.mode = Imp::SHOOT; q.left = q.big ? 5 : 2 + int(random() * 3); q.wait = 2.5f + random() * 2; q.cool = fmaxf(q.cool, .35f + random() * .8f); }
            break;
        }
        default: {
            q.wait -= dt;
            q.cool -= dt;
            face(angle(q.pos, mark), q.big ? 4 : 7);
            const Vec o = q.pos + Vec{0, 0, q.big ? 1.7f : 1.0f};
            if ((frameless + int(&q - imp)) % 4 == 0) q.seen = gap < 60 && clear(o, mark);
            const bool seen = q.seen;
            if (seen || q.big) q.ready = approach(q.ready, 1, dt * 3);
            if (!seen && !q.big) {                      // schleicht seitlich heraus
                const Vec d = unit(Vec{mark.x - q.pos.x, mark.y - q.pos.y});
                go(q.pos + Vec{-d.y, d.x} * (q.look & 1 ? 2.f : -2.f) + d, 1.6f);
            } else if (q.big && gap > 9) go(me.pos, 1.7f);
            else q.speed = approach(q.speed, 0, dt * 10);
            if (seen && q.ready > .9f && q.cool <= 0 && q.left > 0 && fabsf(wrap(angle(q.pos, mark) - q.yaw)) < .3f && stageTime > 1.5f) {
                // zielt ein Stück voraus, aber nicht genau: Wer sich bewegt, weicht aus
                spit(q, mark);
                --q.left;
                q.cool = q.big ? .20f : .34f;
            }
            if ((q.left <= 0 || q.wait <= 0) && q.cool <= 0) { q.mode = Imp::TAKE_COVER; q.left = 0; q.wait = q.big ? .8f : .1f; q.cool = q.big ? .9f : .6f + random(); }
        }
    }
}

void Game::plasma(float dt) {
    for (Bolt &b : bolts) if (b.live) {
        b.age += dt;
        const Vec was = b.pos;
        b.pos = b.pos + b.vel * dt;
        const Vec step = b.pos - was;
        const float l = length(step);
        auto struck = [&](Vec c, float r) { const float t = clamp(dot(c - was, step) / (l * l), 0, 1); return length(c - was - step * t) < r; };
        bool gone = b.age > 3.2f || world.solid(b.pos);
        if (gone && b.age < 3) smoke(b.pos, {0, 0, .6f}, .4f, .4f, 0xff70e0b0);
        if (!gone && (struck(eye() - Vec{0, 0, .25f}, .42f) || struck(me.pos + Vec{0, 0, me.eye * .45f}, .40f))) { hurt(b.heavy ? 14 : 8); gone = true; }
        const Soldier &w = squad[WHITLOCK];
        if (!gone && struck(w.pos + Vec{0, 0, 1.1f}, .5f)) { smoke(b.pos, {0, 0, .5f}, .3f, .3f, 0xff70e0b0); gone = true; }
        if (gone) b.live = false;
    }
}

// Glühende Brocken, die dem großen Stück vorausfliegen
void Game::embers(float dt) {
    const bool rain = fate == RUN, some = fate == TRACKS || fate == LANDING_FIELD || fate == LOOSE;
    if (rain || some) {
        const float every = rain ? mix(1.5f, .75f, clamp(stageTime / 45, 0, 1)) : 7;
        if ((heat += dt / every) > 1) {
            heat = 0;
            for (Rock &r : rocks) if (!r.live) {
                const Vec d = heading(me.yaw), n{-d.y, d.x};
                const float side = (random() < .5f ? -1 : 1) * (rain ? 5.5f + random() * 12 : 18 + random() * 20);
                Vec to = me.pos + d * (rain ? 10 + random() * 26 : 25 + random() * 45) + n * side;
                to = grounded({clamp(to.x, 14, 466), clamp(to.y, 14, 466)});
                if (some && to.y < 200) break;
                r.size = rain ? .7f + random() * .8f : 1;
                r.vel = Vec{-9 - random() * 8, -34, -52};
                r.pos = to - r.vel * 1.5f;
                r.age = 0;
                r.live = true;
                sound(FALLIN, to, 1);
                break;
            }
        }
    }
    for (Rock &r : rocks) if (r.live) {
        r.age += dt;
        r.pos = r.pos + r.vel * dt;
        if (r.pos.z > world.height(r.pos.x, r.pos.y)) continue;
        r.live = false;
        const Vec at = grounded(r.pos);
        explode(at + Vec{0, 0, .8f}, 2.6f + r.size * 1.6f);
        for (int k = 0; k < 4; ++k) ignite(at + Vec{random() * 6 - 3, random() * 6 - 3}, 1.4f + random() * 2);
        const float d = flat(at, me.pos), reach = 4.2f + r.size;
        if (d < reach && fate <= RUN) hurt(38 * (1 - d / reach) + 6);
        for (Imp &q : imp) if (stands(q) && flat(q.pos, at) < reach) { felledImp(q, at, false); q.lift = 0; }
    }
}

// Herden, Räuber und der alte Bekannte aus der Bucht
void Game::beasts(float dt) {
    for (int k = 0; k < DINOS; ++k) {
        Dino &d = dino[k];
        if (!d.active) continue;
        d.timer -= dt;
        d.flinch = fmaxf(d.flinch - dt * 4, 0);
        d.pos.z = mix(d.pos.z, world.height(d.pos.x, d.pos.y), clamp(dt * 12, 0, 1));
        if (d.mood == DEAD) { d.dead = fminf(d.dead + dt * (d.species == RAPTOR ? 2.6f : 1), 1); continue; }
        if (d.tame) {                                   // im Käfig: dreht sich, faucht
            d.speed = 0;
            d.yaw = wrap(d.yaw + sinf(time * .7f + k * 2) * .5f * dt);
            d.jaw = clamp(sinf(time * 1.3f + k * 1.7f) * 2 - 1.2f, 0, .8f);
            d.neck = .5f * sinf(time * .9f + k);
            if (random() < dt * .05f && flat(d.pos, me.pos) < 40) sound(BARK, d.pos, .8f);
            continue;
        }
        if (d.species == TYRANT && fate < LOOSE) {
            d.speed = 0;
            d.neck = .4f * sinf(time * .6f);
            d.jaw = clamp(sinf(time * .5f) * 3 - 2, 0, .8f);
            if (random() < dt * .06f && flat(d.pos, me.pos) < 90) { sound(ROAR, d.pos, .8f); shake = fmaxf(shake, .2f); }
            continue;
        }
        if (d.species == TYRANT) {                      // frei: jagt die kleinen Wärter
            if (fate == LIFT) { d.jaw = .5f + .4f * sinf(time * 1.4f); d.neck = 0; continue; }
            Imp *prey_ = nullptr;
            float near = 70;
            for (Imp &q : imp) if (stands(q) && q.mode != Imp::SERVE && flat(q.pos, d.pos) < near && q.lift < .5f) { near = flat(q.pos, d.pos); prey_ = &q; }
            if (d.mood == BITE) {
                d.jaw = approach(d.jaw, .9f, dt * 6);
                if (d.timer <= 0) d.mood = CHARGE;
                walk(d, d.aim, 1.5f, 1.6f, dt);
                continue;
            }
            d.jaw = approach(d.jaw, .5f, dt * 3);
            if (!prey_) { walk(d, PATH[AT_FIELD + 1], 3, 1, dt); continue; }
            d.aim = prey_->pos;
            walk(d, d.aim, 7.2f, 2.0f, dt);
            if (near < 5.2f) {
                felledImp(*prey_, d.pos, false);
                prey_->lift = 0;
                d.mood = BITE;
                d.timer = .85f;
                if (random() < .45f) sound(ROAR, d.pos, 1);
                shake = fmaxf(shake, .3f);
                for (int n = 0; n < 3; ++n) smoke(d.aim + Vec{0, 0, 1}, {random() * 2 - 1, random() * 2 - 1, 1.4f}, .8f, .6f, 0xff5a3a78);
            }
            continue;
        }
        if (d.mood == ROAM) {
            d.speed = approach(d.speed, 0, dt * 2);
            d.neck = .3f * sinf(time * .3f + k);
            if (random() < dt * .02f) sound(CALL, d.pos, .8f);
            continue;
        }
        // Stampede: quer über den Wechsel nach Süden, alles was laufen kann
        const float speed = d.species == RAPTOR ? 9.2f : d.species == LONGNECK ? 6.2f : 7.8f;
        d.jaw = d.species == RAPTOR ? .4f : 0;
        const Vec was = d.pos;
        walk(d, d.aim, speed, 1.8f, dt);
        if (int(time * 5 + k) != int((time - dt) * 5 + k) && flat(d.pos, me.pos) < 70) smoke(d.pos + Vec{0, 0, .4f}, {random() - .5f, random() - .5f, .8f}, 1.6f, d.species == RAPTOR ? .8f : 1.8f, 0xff9a8460);
        const float reach = d.species == RAPTOR ? .7f : d.species == LONGNECK ? 2.4f : 1.9f;
        if (flat(d.pos, me.pos) < reach && me.hurt < .5f && fate == HERDS) { hurt(d.species == RAPTOR ? 8 : 30); const float a = angle(d.pos, me.pos); Vec p = me.pos + heading(a) * 1.6f; world.push(p, .4f); me.pos.x = p.x; me.pos.y = p.y; shake = .7f; }
        if (d.species != RAPTOR && flat(d.pos, me.pos) < 30) shake = fmaxf(shake, .22f);
        if (d.pos.y < 92 || flat(was, d.pos) < 1e-5f) { d.active = d.timer > -14 && d.pos.y >= 92; }
    }
}

void Game::comrade7(const Input &in, float dt) {
    Soldier &w = squad[WHITLOCK];
    w.flash = fmaxf(w.flash - dt, 0);
    if (fate == LIFT) { w.pos = me.pos + Vec{1.6f * cosf(stageTime * .5f), 1.6f * sinf(stageTime * .5f), -.8f}; w.speed = 0; w.ready = 0; return; }
    const float gap = flat(w.pos, me.pos);
    w.fight = true;
    Imp *mark = nullptr;
    float best = 34;
    if (fate != RUN && fate != IMPACT && gap < 14) for (Imp &q : imp) if (stands(q) && q.awake && q.mode != Imp::FLEE) {
        const float d = flat(q.pos, w.pos);
        if (d < best && ((frameless + int(&q - imp)) % 5 || clear(w.pos + Vec{0, 0, 1.4f}, q.pos + Vec{0, 0, TORSO}))) { best = d; mark = &q; }
    }
    ++frameless;
    w.crouch = approach(w.crouch, in.crouch ? 1 : 0, dt * 4);
    const bool aim_ = mark && gap < 9;
    w.ready = approach(w.ready, aim_ ? 1 : 0, dt * 3);
    if (aim_) {
        const Vec o = w.pos + Vec{0, 0, 1.42f}, to = mark->pos + Vec{0, 0, mark->big ? 1.4f : TORSO} - o;
        const float want = atan2f(to.y, to.x);
        w.yaw = wrap(w.yaw + clamp(wrap(want - w.yaw), -7 * dt, 7 * dt));
        w.pitch = clamp(atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)), -.7f, .7f);
        w.speed = approach(w.speed, 0, dt * 12);
        w.pos.z = mix(w.pos.z, world.height(w.pos.x, w.pos.y), clamp(dt * 16, 0, 1));
        if ((w.cool -= dt) <= 0 && w.ready > .95f && fabsf(wrap(want - w.yaw)) < .15f && clear(o, o + to)) {
            w.cool = .7f + random() * .9f;
            w.flash = .06f;
            sound(GARANDSHOT, w.pos, .7f);
            if (random() < .55f) { mark->health -= 24; smoke(mark->pos + Vec{0, 0, TORSO}, {0, 0, .4f}, .35f, .3f, 0xff5a3a78); if (mark->health <= 0) felledImp(*mark, w.pos, false); }
        }
        return;
    }
    float want = gap > (w.speed > .1f ? 1.9f : 3.2f) ? gap > 7 ? 7.4f : gap > 4 ? 5 : 2.8f : 0;
    if (in.crouch && gap < 6) want = fminf(want, 2.2f);
    follow(w, in, want, gap, false, dt);
}

void Game::stepLast(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    const float t = stageTime;
    if (fate == LIFT) {                                 // der Strahl zieht hinauf, umsehen geht
        me.yaw = wrap(me.yaw - in.turn * 1.8f * dt - in.turnBy);
        me.pitch = clamp(me.pitch + in.look * 1.2f * dt + in.lookBy, -1.3f, 1.3f);
        const float k = clamp(t / 8, 0, 1);
        const Vec c = grounded(BEAM);
        me.pos.x = mix(me.pos.x, BEAM.x + 1.2f * sinf(t * .8f), clamp(dt * 1.5f, 0, 1));
        me.pos.y = mix(me.pos.y, BEAM.y + 1.2f * cosf(t * .8f), clamp(dt * 1.5f, 0, 1));
        me.pos.z = c.z + k * k * (SHIP.z - 8 - c.z);
        me.hurt = fmaxf(me.hurt - dt, 0);
        tilt = .06f * sinf(t * .9f) * k;
        for (int n = 0; n < IMPS; ++n) if (Imp &q = imp[n]; stands(q) && q.mode == Imp::FLEE && flat(q.pos, BEAM) < 9) {
            q.lift += dt;
            const float a = n * 2.4f + t * .6f, r = 1.8f + (n % 4) * .7f;
            q.pos = {BEAM.x + cosf(a) * r, BEAM.y + sinf(a) * r, me.pos.z + sinf(n * 1.7f) * 4 - 1.5f};
            q.yaw = a;
        }
    } else movePlayer(in, dt);
    if (t < 1 && fate > ARRIVE) me.health = fmaxf(me.health, 60);
    for (Imp &q : imp) if (q.active) rabbleMind(q, dt);
    plasma(dt);
    embers(dt);
    beasts(dt);
    if (!aboard || fate != IMPACT) trail();
    comrade7(in, dt);
    if (fate <= RUN && leg < PATHS && flat(me.pos, PATH[leg]) < 9 && (leg < AT_FIELD + 1 || fate == RUN) && !(fate <= WEAPON && leg >= AT_CAMP)) ++leg;

    switch (fate) {
        case ARRIVE:
            if (t > 2) once(0, BACK);
            if (t > 9) once(1, SUNS);
            if (leg > 2) once(2, QUIET);
            if (leg > 4) enterLast(HERDS);
            break;
        case HERDS: {
            if (me.pos.x > 196 && !phase) {             // der erste Brocken schlägt ein, und alles rennt
                phase = 1;
                cue = 0;
                say(RUNNING);
                explode({236, 252, 6}, 9);
                sound(THUNDER, {236, 300, 10}, 1);
                white = .35f;
                for (int k = 0; k < 10; ++k) ignite({224 + random() * 26, 238 + random() * 22}, 2 + random() * 2);
                for (int k = 0; k < DINOS; ++k) if (Dino &d = dino[k]; k < 13) {
                    if (d.species == RAPTOR) d.active = true;
                    d.mood = FLEE;
                    d.timer = 0;
                    d.aim = {d.pos.x + (random() - .5f) * 30 + 6, 70};
                    d.yaw = wrap(d.yaw + PI * (d.species == RAPTOR ? .9f : .35f));
                    sound(d.species == RAPTOR ? SCREECH : CALL, d.pos, .9f);
                }
            }
            if (phase) {
                cue += dt;
                if (cue > 5) once(3, HUNTERS);
                int near = 0;
                for (int k = 0; k < 13; ++k) near += dino[k].active && dino[k].pos.y > 120;
                if (cue > 9 && (!near || cue > 26)) {
                    for (int k = 0; k < 13; ++k) if (dino[k].pos.y > 120) dino[k].active = false;
                    spawn(13, TYRANT, {347, 322}, ROAM);
                    dino[13].yaw = -2.6f;
                    enterLast(STRANGERS);
                }
            }
            white = fmaxf(white - dt * .8f, 0);
            break;
        }
        case STRANGERS: {
            const float gap = flat(me.pos, CAMP);
            if (gap < 38) once(4, WHAT);
            if (gap < 26 && lineTime < 1.5f) once(5, CAGES);
            int calm = 0, left = 0;
            for (const Imp &q : imp) if (stands(q)) { ++left; calm += !q.awake; }
            if (!calm && t > 4 && lineTime < 1) once(6, NOISY);
            if (left <= 1) {
                for (Imp &q : imp) if (stands(q)) { q.mode = Imp::PANIC; q.wait = 30; }
                enterLast(WEAPON);
            }
            break;
        }
        case WEAPON:
            if (flat(me.pos, ARMS_AT) < 1.9f || t > 60) {
                me.arm = shore::PLASMA;
                me.clip = shore::ARMS[shore::PLASMA].clip;
                me.spare = 200;
                me.reload = .8f;
                sound(RELOAD, me.pos, 1, false);
                leg = AT_CAMP + 1;
                enterLast(TRACKS);
            }
            break;
        case TRACKS: {
            if (t > 7) once(7, FALLING);
            bool woke = false;
            for (const Imp &q : imp) woke |= stands(q) && q.group == 1 && q.awake;
            if (woke) once(8, AMBUSH);
            if (leg >= AT_FIELD || flat(me.pos, PATH[AT_FIELD - 1]) < 8) enterLast(LANDING_FIELD);
            break;
        }
        case LANDING_FIELD: {
            if (t > 7 && flat(me.pos, FIELD) < 34) once(10, IDEA);
            const int up = rabble(2);
            if (up && t > 2 && wave < 2 && up < 5) {    // aus den Fähren kommt Nachschub
                ++wave;
                for (int k = 0; k < 6; ++k) for (Imp &q : imp) if (!q.active || (q.health <= 0 && q.fall > 4)) {
                    const Vec door = wave == 1 ? Vec{321, 330} : Vec{352, 299};
                    q = Imp{};
                    q.active = q.awake = true;
                    q.pos = grounded(door + Vec{random() * 4 - 2, random() * 4 - 2});
                    q.home = q.aim = mix(q.pos, FIELD, .5f);
                    q.mode = Imp::TAKE_COVER;
                    q.health = 44;
                    q.group = 2;
                    q.look = uint8_t(k % 4);
                    q.cool = 1 + random();
                    q.voice = random();
                    break;
                }
                sound(YAP, FIELD, 1);
            }
            if (flat(me.pos, LEVER) < 1.8f) enterLast(LOOSE);
            break;
        }
        case LOOSE:
            if (t > 6) once(11, GOOD);
            if (t > 15 || (t > 8 && !rabble(2))) enterLast(RUN);
            break;
        case RUN: {
            doom -= dt;
            if (int(t / 3.2f) != int((t - dt) / 3.2f)) sound(KLAXON, SHIP, 1, false);
            if (t > 7) once(12, TOGETHER);
            if (leg > AT_FIELD + 2) once(13, HURRY);
            shake = fmaxf(shake, .06f + .10f * clamp(t / 60, 0, 1));
            if (int(time * 6) != int((time - dt) * 6)) {   // der Wald brennt links und rechts
                const Vec d = heading(me.yaw), n{-d.y, d.x};
                const Vec p = me.pos + d * (18 + random() * 45) + n * ((random() < .5f ? -1 : 1) * (9 + random() * 22));
                if (p.x > 20 && p.y > 20 && p.x < 460 && p.y < 460) ignite(p, 2 + random() * 3);
            }
            if (flat(me.pos, BEAM) < 4.6f) { enterLast(LIFT); break; }
            if (doom < 6) once(14, LATE);
            if (doom <= 0) { flare = 1; me.health = 0; }
            break;
        }
        case LIFT:
            shake = fmaxf(shake, .05f);
            white = clamp((t - 7) * 1.0f, 0, 1);
            if (t > 8.2f) { enterLast(CARGO); white = 1; }
            break;
        case CARGO:
            white = fmaxf(white - dt * .9f, 0);
            if (t > 2 && !rabble(3)) enterLast(BROOD);
            break;
        case BROOD:
            if (me.pos.y > 97) once(15, BABIES);
            if (me.pos.y > 97 && !rabble(4)) enterLast(ENGINES);
            break;
        case ENGINES:
            if (me.pos.y > 139) once(16, HEART);
            if (me.pos.y > 139 && !rabble(5)) enterLast(BRIDGE);
            break;
        case BRIDGE: {
            Imp &c = imp[CHIEF];
            if (me.pos.y > 181) once(17, CAPTAIN);
            if (stands(c)) {
                shield = approach(shield, c.awake && fmodf(t, 11) < 3.2f ? 1 : 0, dt * 2);       // alle elf Sekunden ein Schild
                if (phase < 2 && c.health < (phase ? 230 : 460)) {
                    ++phase;
                    sound(GROWL, c.pos, 1);
                    int n = 0;
                    for (Imp &q : imp) if (n < 3 && &q != &c && (!q.active || q.health <= 0)) {
                        q = Imp{};
                        q.active = q.awake = true;
                        q.pos = q.home = q.aim = grounded({396.f + n * 14, 199});
                        q.mode = Imp::TAKE_COVER;
                        q.group = 6;
                        q.health = 44;
                        q.look = uint8_t(n);
                        q.cool = 1.5f;
                        ++n;
                    }
                }
                cue = 0;
            } else {
                shield = 0;
                for (Imp &q : imp) if (stands(q)) { q.nerve = 0; q.armed = false; if (q.mode != Imp::PANIC) q.mode = Imp::PANIC; q.wait = 9; }
                if ((cue += dt) > 2) once(18, PLEASE);
                if (cue > 6) enterLast(IMPACT);
            }
            break;
        }
        case IMPACT: {
            auto at = [&](float when) { return t >= when && t - dt < when; };
            shake = fmaxf(shake, .03f);
            if (t > 5) once(19, THERE);
            if (at(STRIKE)) { white = 1; flare = 1; }
            if (t > STRIKE + 3) once(20, SILENT);
            if (at(QUAKE)) { sound(RUMBLE, me.pos, 1, false); }
            if (t > QUAKE && t < QUAKE + 5) shake = fmaxf(shake, .35f);
            if (t > QUAKE + 1) once(21, GROUND);
            if (at(WALL_AT - 1)) sound(RUMBLE, me.pos, 1, false);
            if (t > WALL_AT - .5f) once(22, WAVE);
            if (at(WALL_AT + 5.6f)) { sound(THUNDER, me.pos, 1, false); shake = 1; }
            if (t > WALL_AT + 3) once(23, WOODS);
            if (t > WALL_AT + 3 && t < WALL_AT + 10) shake = fmaxf(shake, .7f);
            if (t > CLIMB + 6) once(24, CLIMBING);
            if (at(CLIMB + 3) || at(CLIMB + 9)) sound(KLAXON, me.pos, .8f, false);
            if (t > ORBIT + 1) once(25, ALL);
            if (t > JUMP - 5) once(26, LEAP);
            if (at(JUMP)) sound(TEARING, me.pos, 1, false);
            tearSize = clamp((t - JUMP + 4) / 8, 0, 1);
            white = t < STRIKE ? 0 : t < OVER - 2.4f ? fmaxf(white - dt * .42f, 0) : clamp((t - OVER + 2.4f) / 2.2f, 0, 1);
            if (t > OVER) enterLast(DONE);
            break;
        }
        default: break;
    }
}
