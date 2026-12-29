// Kapitel 9: Der Ring. Ein Gang durch die letzte Stadt der Menschen, ein Schuss im
// Rat, Krieg unter Brüdern. Dann reißt der Himmel auf, und niemand gewinnt mehr.
#include "game.h"

using namespace ring;

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static bool living(const Soldier &f) { return f.active && f.health > 0; }
static float angle(Vec from, Vec to) { return atan2f(to.y - from.y, to.x - from.x); }
static Vec heading(float a) { return {cosf(a), sinf(a)}; }
constexpr short NOBODY_ = -1, ON_PLAYER = -2, ON_MATE = -3;
constexpr float FULL[] = {40, 40, 110, 80, 46, 210, 105, 1100};      // Leben je Unit::Kind
// Seite: 0 Bürger, 1 Rat (hier kämpft der Spieler), 2 Rand, 3 die Fremden
static int sideOf(const Unit &u) { return u.alien() ? 3 : u.kind == Unit::WARD ? 1 : u.kind == Unit::RIM ? 2 : 0; }
static bool foes_(int a, int b, bool truce) { return a != b && (truce ? a == 3 || b == 3 : a && b); }

// ------------------------------------------------------------------ Aufstellung

int Game::raise9(Unit::Kind kind, Vec at, Vec post) {
    for (int n = 0; n < UNITS - CIVIL; ++n) {
        const int k = CIVIL + freshUnit++ % (UNITS - CIVIL);
        Extra &e = extra[k];
        if (e.active && (e.fall < 5 || flat(e.pos, me.pos) < 9)) continue;
        e = Extra{};
        Unit &u = soul[k] = Unit{};
        u.kind = kind;
        u.health = FULL[kind];
        u.cool = 1 + random() * 2;
        u.think = random();
        e.active = true;
        e.ours = kind == Unit::WARD || (kind == Unit::RIM && arc >= TORN);
        e.pos = grounded(at);
        e.post = grounded(post);
        u.yaw = angle(e.pos, e.post);
        e.phase = random();
        return k;
    }
    return -1;
}

static Vec onLink(const Link &l, float t, float side) {
    const Vec a = NODES[l.a], b = NODES[l.b], d = unit(b - a);
    return mix(a, b, t) + Vec{-d.y, d.x} * (side * l.half);
}

// Ein Bürger auf den Wegen; am Anfang auch in der Nähe, später außer Sicht
bool Game::wander(int k, bool first) {
    for (int n = 0; n < (first ? 60 : 4); ++n) {
        const int l = int(random() * LINK_COUNT) % LINK_COUNT;
        const float side = random() * 2 - 1;
        const Vec at = grounded(onLink(LINKS[l], random(), side));
        const float d = flat(at, me.pos);
        if (d < (first ? 5 : 24) || d > 66 || !walkable(at)) continue;
        if (!first && d < 52 && dot(at - me.pos, forward()) > 0 && clear(eye(), at + Vec{0, 0, 1.4f})) continue;
        Extra &e = extra[k] = Extra{};
        Unit &u = soul[k] = Unit{};
        u.kind = random() < .52f ? Unit::MAN : Unit::WOMAN;
        u.link = uint8_t(l);
        u.back = random() < .5f;
        u.side = side;
        u.health = FULL[0];
        u.yaw = random() * 6.28f;
        e.active = e.ours = true;
        e.pos = at;
        e.post = grounded(onLink(LINKS[l], u.back ? 0 : 1, side));
        e.phase = random();
        if (random() < .30f) { e.mode = 1; u.wait = 6 + random() * 20; }
        return true;
    }
    return false;
}

void Game::beginRing(Stage s) {
    travel(RING);
    stage = night::OVER;
    vale = valley::NONE;
    lake = ice::NONE;
    town = city::NONE;
    field = war::NONE;
    beach = shore::NONE;
    fate = last::NONE;
    era = neon::NONE;
    arc = s;
    chapter = 9;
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
    for (Unit &u : soul) u = Unit{};
    for (Glider &q : glider) q = Glider{};
    for (last::Bolt &b : bolts) b = last::Bolt{};
    for (Stone &q : stone) q = Stone{};
    heli = Heli{};
    fires = nextBlast = nextTracer = crumbs = felled = phase = wave = nextBolt = freshCiv = freshUnit = onMe = 0;
    shake = flare = heat = white = tearSize = shield = sunk = tilt = deaf = 0;
    aboard = freed = false;
    gunpost = -1;
    world.lid = {};
    black = 1;
    saidLines = 0;
    gloom = s > TORN ? 1 : 0;
    blaze = s >= CHAINS ? 1 : s == STEPS ? .7f : s == LINE2 ? .4f : s == LINE1 ? .15f : 0;
    tear = {144, -60, 190};
    tearSize = s > TORN ? 1 : 0;

    me = Player{};
    me.arm = shore::PULSE;
    me.armed = s > REVOLT && s < CHAINS;
    me.clip = shore::ARMS[shore::PULSE].clip;
    me.spare = 288;
    me.pos = grounded(s == ARRIVE ? START : s == COUNCIL ? KEEPER + Vec{0, -3} : s <= FRONT ? Vec{140, 196} : s == TORN ? BRIDGE : s == LINE1 ? BARRICADE + Vec{0, 3} : s == LINE2 ? SECOND : s == STEPS ? STAND : s == CHAINS ? Vec{144.8f, 204} : PIT);
    me.yaw = s <= COUNCIL ? PI / 2 : -PI / 2;
    plotFields();
    Soldier &w = squad[WHITLOCK];
    if (s < CHAINS) {
        w.active = true;
        w.who = WHITLOCK;
        w.kind = Soldier::RIFLEMAN;
        w.ours = true;
        w.health = 100;
        gather();
        if (s == ARRIVE) { w.pos = grounded(START + Vec{2, 2}); w.yaw = 1.2f; }
        if (s == LINE1 || s == STEPS) { w.pos = grounded(me.pos + Vec{2.4f, -.4f}); w.yaw = -PI / 2; }
    }
    auto named = [&](int k, uint8_t look, Vec at, float yaw, Soldier::Kind kind) {
        Soldier &f = foe[k] = Soldier{};
        f.who = ENEMY;
        f.active = f.ours = true;
        f.kind = kind;
        f.look = look;
        f.health = 100;
        f.pos = f.aim = grounded(at);
        f.yaw = f.watch = yaw;
        f.phase = random();
    };
    if (s < CHAINS) {
        named(KEEPER_, 4, s < TORN ? KEEPER : s == LINE2 ? Vec{141, 190} : Vec{140.5f, 221}, -PI / 2, Soldier::FOLK);
        named(TALIS, 2, s < REVOLT ? Vec{139.5f, 224} : me.pos + Vec{-3, 1}, -PI / 2, Soldier::RIFLEMAN);
        foe[TALIS].fight = s >= REVOLT;
    }
    if (s < REVOLT) named(VEYD, 0, SPEAKER, -PI / 2, Soldier::FOLK);
    if (s == FRONT || s < REVOLT || s == LINE1 || s == LINE2) named(KESH, 3, s < REVOLT ? Vec{137, 170} : s == FRONT ? Vec{146, 100} : me.pos + Vec{4.5f, .5f}, s < REVOLT ? 1.2f : -PI / 2, Soldier::RIFLEMAN);
    if (s > REVOLT) foe[KESH].fight = true;
    if (s < REVOLT) {
        for (int k = 0; k < CIVIL; ++k) wander(k, true);
        for (int k = 0; k < 22; ++k) {                       // die Garde steht Spalier
            const float x = k & 1 ? 150 : 138;
            const int n = raise9(Unit::WARD, k < 12 ? Vec{x, 153 + (k / 2) * 5.f} : Vec{122 + (k - 12) * 4.9f, 208.6f}, {});
            extra[n].post = extra[n].pos;
            extra[n].mode = 1;
            soul[n].yaw = k < 12 ? k & 1 ? PI : 0 : -PI / 2;
        }
        for (int k = 0; k < 30; ++k) {                       // die vom Rand, dicht beieinander
            const int n = raise9(Unit::RIM, Vec{122 + (k % 6) * 2.1f + random() * .8f, 157 + (k / 6) * 2.2f + random() * .8f}, {});
            extra[n].post = extra[n].pos;
            extra[n].mode = 1;
            soul[n].yaw = 1.0f + random() * .5f;
        }
    } else if (s < ARENA) for (int k = 0; k < CIVIL; ++k) { if (wander(k, true)) soul[k].scared = s < CHAINS; }
    enterRing(s);
}

// Verteidiger in zwei Reihen quer über den Weg, Rat und Rand gemischt
void Game::line9(float y0, float y1, float half) {
    int n = 0;
    for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active && extra[k].fall <= 0 && !soul[k].alien()) {
        extra[k].post = grounded({BRIDGE.x + (n % 13 - 6) * half / 6 + (random() - .5f) * .6f, mix(y0, y1, (n / 13 % 3) * .5f) + (random() - .5f)});
        extra[k].mode = 0;
        ++n;
    }
    for (; n < 40; ++n) {
        const Vec at{BRIDGE.x + (n % 13 - 6) * half / 6 + (random() - .5f) * .6f, mix(y0, y1, (n / 13 % 3) * .5f) + (random() - .5f)};
        raise9(n & 1 ? Unit::RIM : Unit::WARD, at, at);
    }
}

void Game::enterRing(Stage s) {
    arc = s;
    stageTime = goalTime = 0;
    phase = wave = 0;
    landed = 0;
    switch (s) {
        case ARRIVE: say(WHERE); break;
        case COUNCIL: {
            say(KEEPER_1);
            int n = 0;
            for (int k = 0; k < CIVIL; ++k) {                // alle kommen zum Platz
                Extra &e = extra[k];
                const float a = -PI / 2 + (random() - .5f) * 2.3f, r = 13 + 20 * sqrtf(random());
                const Vec to = grounded(Vec{SPEAKER.x, 212} + heading(a) * r);
                if (!e.active || !walkable(to) || flat(to, STATUE) < 4) continue;
                e.post = to;
                if (flat(e.pos, to) > 48) e.pos = grounded({SPEAKER.x + (random() - .5f) * 14, 150 + random() * 10});
                e.mode = 4;                                 // Zuhörer
                ++n;
            }
            wave = n;
            break;
        }
        case REVOLT:
            say(FIRED);
            for (Extra &e : extra) if (e.active && e.mode == 1) e.mode = 0;
            for (int k = 0; k < CIVIL; ++k) { soul[k].scared = true; extra[k].mode = random() < .2f ? 2 : 0; soul[k].wait = 4 + random() * 9; }
            foe[VEYD].health = 0;
            foe[TALIS].fight = true;
            foe[KESH].active = false;
            for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active) extra[k].post = grounded(soul[k].kind == Unit::RIM ? Vec{114 + random() * 60, 153 + random() * 16} : Vec{114 + random() * 60, 192 + random() * 16});
            for (int k = 0; k < 34; ++k) raise9(Unit::WARD, {118 + (k % 17) * 3.2f, 207 + (k / 17) * 2.f}, {114 + random() * 60, 190 + random() * 17});
            for (int k = 0; k < 40; ++k) raise9(Unit::RIM, k & 1 ? Vec{133 + random() * 20, 128 + random() * 18} : Vec{k & 2 ? 70 + random() * 30 : 185 + random() * 30, 174 + random() * 7}, {113 + random() * 62, 152 + random() * 18});
            break;
        case FRONT:
            say(TO_BRIDGE);
            for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active && soul[k].kind == Unit::RIM) extra[k].post = grounded({135 + random() * 18, 128 + random() * 18});
            for (int k = 0; k < 26; ++k) raise9(Unit::RIM, {134 + (k % 9) * 2.4f, 97 + (k / 9) * 4.f}, {134 + (k % 9) * 2.4f, 97 + (k / 9) * 4.f});
            for (int k = 0; k < 22; ++k) raise9(Unit::WARD, {134 + (k % 11) * 2.f, 146 + (k / 11) * 3.f}, {134 + (k % 11) * 2.f, 138 + (k / 11) * 3.f});
            if (!living(foe[KESH])) { Soldier &f = foe[KESH] = foe[TALIS]; f.look = 3; f.pos = f.aim = grounded({146, 100}); }
            break;
        case TORN:
            say(SKY);
            for (Extra &e : extra) if (e.active && e.fall <= 0) { e.mode = 1; e.post = e.pos; e.sink = 0; }
            for (int k = 0; k < UNITS; ++k) soul[k].wait = 3 + random() * 2;
            for (Soldier &f : foe) if (living(f)) f.fight = false;
            foe[KEEPER_].pos = foe[KEEPER_].aim = grounded(me.pos + Vec{fabsf(me.pos.x - 146) < 3 ? -3.f : 2.f, 3.5f});
            foe[KESH].pos = foe[KESH].aim = grounded({147.5f, 103});
            foe[TALIS].pos = foe[TALIS].aim = grounded({144.6f, 110});
            break;
        case LINE1:
            say(GUNS);
            gloom = tearSize = 1;
            for (Soldier &f : foe) if (living(f)) f.fight = true;
            for (Extra &e : extra) if (e.active && e.fall <= 0) e.mode = 0;
            for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active) extra[k].ours = true;
            for (int k = 0; k < CIVIL; ++k) soul[k].scared = true;
            line9(119.5f, 126, 9);
            foe[KEEPER_].pos = foe[KEEPER_].aim = grounded({141, 190});
            me.spare = me.spare < 288 ? 288 : me.spare;
            break;
        case LINE2:
            say(BREAK_1);
            line9(154.6f, 160, 11);
            for (int k = 0; k < 4; ++k) { const Vec at{135.f + k * 6, 118}; explode(grounded(at), 2); shed(grounded(at) + Vec{0, 0, .3f}, 1.3f); }
            foe[KESH].aim = grounded({146.8f, 155});
            me.spare = me.spare < 288 ? 288 : me.spare;
            break;
        case STEPS:
            say(BREAK_2);
            line9(212, 223, 13);
            held = 0;
            for (int k = 0; k < 3; ++k) { const Vec at{136.f + k * 8, 152}; explode(grounded(at), 2); shed(grounded(at) + Vec{0, 0, .3f}, 1.3f); }
            foe[KEEPER_].pos = foe[KEEPER_].aim = grounded({140.5f, 221});
            me.spare = me.spare < 324 ? 324 : me.spare;
            break;
        case CHAINS:
            if (held <= 0) held = LAST_WORDS;
            for (Soldier &f : foe) f.active = false;
            squad[WHITLOCK].active = false;
            for (Extra &e : extra) e.active = false;
            for (last::Bolt &b : bolts) b.live = false;
            for (Glider &q : glider) q.active = false;
            me.armed = me.crouched = false;
            me.health = 60;
            me.hurt = 0;
            me.fall = 0;
            me.pos = grounded({144.8f, 204});
            me.yaw = -PI / 2;
            me.pitch = -.12f;
            gunpost = -1;
            black = 1;
            blaze = gloom = 1;
            say(CAUGHT);
            column9(-1);
            break;
        case ARENA:
            for (Extra &e : extra) e.active = false;
            for (Fire &f : fire) f = Fire{};
            me.armed = false;
            me.pos = grounded(PIT + Vec{0, -2});
            me.yaw = PI / 2;
            me.pitch = 0;
            black = 1;
            say(PIT_1);
            for (int k = 0; k < 90; ++k) {                   // die Ränge sind voll
                const int row = k % 3, n = raise9(k % 13 == 0 ? Unit::WARDEN : Unit::IMP, PIT, PIT);
                const float a = k * (6.283f / 90) + random() * .03f, r = PIT_R + 1.2f + row * 2.6f;
                extra[n].pos = extra[n].post = Vec{PIT.x + cosf(a) * r, PIT.y + sinf(a) * r, SOIL + 3.62f + row * 1.3f};
                extra[n].mode = 5;                          // Zuschauer
                soul[n].yaw = a + PI;
            }
            break;
        case DONE: screen = OUTRO; card = 0; screenTime = 0; break;
        default: break;
    }
}

// ------------------------------------------------------------------ Treffer

// Freie Sicht über den Stadtplan: niedrige Deckung stört nicht, Häuser schon. Billiger als clear().
bool Game::sees9(Vec a, Vec b) const {
    const float d = flat(a, b);
    if (d < 3) return true;
    const Vec s = (b - a) * (1 / d);
    int wall = 0;
    for (float t = 1.2f; t < d - 1; t += 1.2f) {
        const Vec p = a + s * t;
        if (walkable(p) || world.land(p.x, p.y) < 1) wall = 0; else if (++wall > 3) return false;
    }
    return true;
}

void Game::struck9(int k, float damage, Vec from, bool mine) {
    Extra &e = extra[k];
    Unit &u = soul[k];
    if (!e.active || e.fall > 0) return;
    u.health -= damage;
    const Vec chest = e.pos + Vec{0, 0, u.kind == Unit::BEAST ? .7f : u.kind == Unit::IMP ? .8f : u.kind == Unit::SHEPHERD ? 2.f : 1.25f};
    if (flat(e.pos, me.pos) < 50) smoke(chest, {random() - .5f, random() - .5f, .5f}, .4f, u.alien() ? .35f : .28f, u.alien() ? 0xff5a3a78 : 0xff8a2418);
    if (u.health > 0) return;
    e.fall = .01f;
    e.sink = 0;
    e.speed = 0;
    u.leap = 0;
    u.back = dot(e.pos - from, heading(u.yaw)) > 0;
    if (mine) ++foesDown;
    if (flat(e.pos, me.pos) < 55 && (mine || random() < .4f))
        sound(u.kind == Unit::BEAST ? YELP : u.kind == Unit::IMP ? SHRIEK : u.kind >= Unit::WARDEN && u.alien() ? GROWL : random() < .5f ? AGONY : SCREAM, e.pos, mine ? .9f : .55f);
}

// Ein Schuss des Spielers. Durch die eigenen Leute geht er hindurch.
void Game::volley9(Vec o, Vec dir) {
    const float power = shore::ARMS[me.arm].power;
    float hit = world.trace(o, dir, 160);
    int which = -1;
    bool head = false;
    const bool truce = arc >= TORN;
    auto ball = [&](Vec c, float r) {
        const float along = dot(c - o, dir);
        if (along < 0 || along > hit || length(c - o - dir * along) > r) return false;
        hit = along;
        return true;
    };
    for (int k = CIVIL; k < UNITS; ++k) {
        const Extra &e = extra[k];
        const Unit &u = soul[k];
        if (!e.active || e.fall > 0 || !foes_(1, sideOf(u), truce)) continue;
        const Vec f = heading(u.yaw);
        switch (u.kind) {
            case Unit::IMP: if (ball(e.pos + Vec{0, 0, .55f}, .38f) || ball(e.pos + Vec{0, 0, 1.05f}, .26f)) { which = k; head = false; } break;
            case Unit::WARDEN: if (ball(e.pos + Vec{0, 0, 1.2f}, .52f)) { which = k; head = false; } if (ball(e.pos + Vec{0, 0, 2.05f}, .24f)) { which = k; head = true; } break;
            case Unit::SHEPHERD: if (ball(e.pos + Vec{0, 0, 1.6f}, .85f) || ball(e.pos + Vec{0, 0, 2.6f}, .55f)) { which = k; head = false; } break;
            case Unit::BEAST: for (int q = -1; q < 2; ++q) if (ball(e.pos + f * (q * .55f) + Vec{0, 0, .75f + u.leap * .3f}, .36f)) { which = k; head = q > 0; } break;
            default: if (ball(e.pos + Vec{0, 0, .7f}, .34f) || ball(e.pos + Vec{0, 0, 1.2f}, .36f)) { which = k; head = false; } if (ball(e.pos + Vec{0, 0, 1.68f}, .20f)) { which = k; head = true; }
        }
    }
    const Vec at = o + dir * hit;
    if (gunpost < 0 || shots++ % 3 == 0) streak(gunpost < 0 ? o + dir * 1.6f + Vec{0, 0, -.12f} : o + dir * 2 - Vec{0, 0, .35f}, at, true);
    if (which >= 0) struck9(which, head ? power * 2 : power, o, true);
    else if (hit < 159) smoke(at, {0, 0, .8f}, .4f, .25f, 0xffa89880);
}

// ------------------------------------------------------------------ Bürger

void Game::civil9(int k, float dt) {
    Extra &e = extra[k];
    Unit &u = soul[k];
    if (e.fall > 0) { e.fall += dt; return; }
    const float away = flat(e.pos, me.pos);
    if (e.mode == 1) {                                       // steht, schaut, redet
        e.speed = 0;
        if ((u.wait -= dt) <= 0 && arc != TORN) e.mode = 0;
        return;
    }
    if (e.mode == 2) { e.speed = 0; if ((u.wait -= dt) <= 0) e.mode = 0; return; }       // kauert
    if (u.taken) {                                           // folgt dem, der ihn geholt hat
        const int c = u.mark;
        if (c < 0 || !extra[c].active || extra[c].fall > 0) { u.taken = false; u.scared = true; return; }
        e.post = extra[c].pos - heading(soul[c].yaw) * 1.6f;
    }
    const float left = flat(e.pos, e.post);
    if (left < .8f) {
        if (e.mode == 4) { e.speed = 0; u.yaw = wrap(u.yaw + clamp(wrap(angle(e.pos, SPEAKER) - u.yaw), -3 * dt, 3 * dt)); return; }
        if (u.taken) { e.speed = 0; return; }
        const int node = u.back ? LINKS[u.link].a : LINKS[u.link].b;
        int pick_ = u.link, seen = 0;
        for (int l = 0; l < LINK_COUNT; ++l) if (l != u.link && (LINKS[l].a == node || LINKS[l].b == node) && random() * ++seen < 1) pick_ = l;
        u.link = uint8_t(pick_);
        u.back = LINKS[pick_].b == node;
        e.post = grounded(onLink(LINKS[pick_], u.back ? 0 : 1, u.back ? -u.side : u.side));
        if (!u.scared && random() < .14f) { e.mode = 1; u.wait = 3 + random() * 9; }
        else if (u.scared && random() < .15f) { e.mode = 2; u.wait = 2 + random() * 6; }
        return;
    }
    const float speed = u.taken ? 1.5f : u.scared ? 4.3f + (k * 7 % 10) * .13f : e.mode == 4 ? 1.7f : 1.05f + (k * 13 % 10) * .06f;
    e.speed = approach(e.speed, speed, dt * 6);
    const Vec d = (e.post - e.pos) * (1 / left), was = e.pos;
    Vec next = e.pos + d * fminf(e.speed * dt, left);
    const float g = flat(next, me.pos);
    if (g < 1.1f && g > .01f) next = next + (next - me.pos) * ((1.1f - g) * 4 * dt / g) + Vec{-d.y, d.x} * (dt * 1.2f);
    next.z = e.pos.z;
    if ((k + frameless) % 3 == 0 || away < 16) { const Vec p = next; world.push(next, .32f); if (flat(p, next) > .002f) next = next + Vec{-d.y, d.x} * ((k & 1 ? 1 : -1) * e.speed * dt * .8f); }
    if (walkable(next)) { e.pos.x = next.x; e.pos.y = next.y; u.wait = 0; }
    else if ((u.wait += dt) > .5f) {                         // hängt an etwas: zurück auf den Weg, wenn keiner hinsieht, sonst seitlich vorbei
        u.wait = 0;
        if (e.mode == 4 || u.taken) e.post = e.pos;
        else if (away > 30) e.active = false;
        else { const Vec s = e.pos + Vec{-d.y, d.x} * (k & 1 ? 1.2f : -1.2f); if (walkable(s)) e.pos = s; else e.pos = e.pos - d * .8f; }
    }
    e.pos.z = world.land(e.pos.x, e.pos.y);
    u.yaw = wrap(u.yaw + clamp(wrap(angle(was, was + d) - u.yaw), -7 * dt, 7 * dt));
    e.phase += flat(was, e.pos) / (e.speed > 3 ? 2.5f : 1.45f);
    e.phase -= floorf(e.phase);
}

// ------------------------------------------------------------------ Kämpfer

void Game::fighter9(int k, float dt) {
    Extra &e = extra[k];
    Unit &u = soul[k];
    e.sink = fmaxf(e.sink - dt, 0);
    if (e.fall > 0) {
        if ((e.fall += dt) > 14 && flat(e.pos, me.pos) > 30) e.active = false;
        return;
    }
    const bool truce = arc >= TORN, still = arc < REVOLT || arc == TORN || arc == ARENA;
    if (still) {
        e.speed = 0;
        if (arc == TORN) u.yaw = wrap(u.yaw + clamp(wrap(-PI / 2 - u.yaw), -1.6f * dt, 1.6f * dt));      // alle sehen nach Süden
        return;
    }
    const int side = sideOf(u);
    const bool big = u.kind == Unit::SHEPHERD;
    const float far = u.kind == Unit::IMP ? 34.f : big ? 50.f : 44.f;
    // Ein Ziel suchen: ein paar zufällige Gegner ansehen, den nächsten nehmen
    if ((u.think -= dt) <= 0) {
        u.think = .7f + random() * .9f;
        u.mark = NOBODY_;
        float best = far;
        const Vec o = e.pos;
        auto consider = [&](Vec p, float d, short name) { if (d < best && sees9(o, p)) { best = d; u.mark = name; } };
        if (foes_(side, 1, truce) && me.health > 0 && onMe < (arc == STEPS && stageTime > LAST_WORDS ? 14 : 6)) consider(me.pos, flat(o, me.pos) * .9f, ON_PLAYER);
        if (foes_(side, 1, truce) && living(squad[WHITLOCK])) consider(squad[WHITLOCK].pos, flat(o, squad[WHITLOCK].pos) * 1.1f, ON_MATE);
        for (int n = 0; n < 16; ++n) {
            const int q = (side == 3 && n < 3 ? 0 : CIVIL) + int(random() * (side == 3 && n < 3 ? CIVIL : UNITS - CIVIL));
            if (q >= UNITS || !extra[q].active || extra[q].fall > 0 || soul[q].taken || !foes_(side, sideOf(soul[q]), truce)) continue;
            const float d = flat(o, extra[q].pos) * (soul[q].kind == Unit::SHEPHERD ? .7f : 1);
            if (d < best) consider(extra[q].pos, d, short(q));
        }
    }
    Vec at;
    bool aimed_ = false;
    if (u.mark == ON_PLAYER) { at = me.pos; aimed_ = me.health > 0; }
    else if (u.mark == ON_MATE) { at = squad[WHITLOCK].pos; aimed_ = living(squad[WHITLOCK]); }
    else if (u.mark >= 0) { at = extra[u.mark].pos; aimed_ = extra[u.mark].active && extra[u.mark].fall <= 0; if (!aimed_) u.think = fminf(u.think, .25f); }
    const float left = flat(e.pos, e.post);
    // vorrücken, zwischendurch stehen und schießen
    const bool go = left > .9f && (!aimed_ || u.cool > .7f || u.wait > 0 || (side != 3 && left > 7));
    u.wait = fmaxf(u.wait - dt, 0);
    if (go) {
        const float speed = u.kind == Unit::IMP ? 2.9f : big ? 1.5f : u.kind == Unit::WARDEN ? 2.1f : left > 7 ? 5.2f : 2.6f;
        e.mode = 0;
        e.speed = approach(e.speed, speed, dt * 7);
        const Vec d = (e.post - e.pos) * (1 / left), was = e.pos;
        Vec next = e.pos + d * fminf(e.speed * dt, left);
        next.z = e.pos.z;
        if ((k + frameless) % 3 == 0 || flat(e.pos, me.pos) < 14) { const Vec p = next; world.push(next, big ? .7f : .34f); if (flat(p, next) > .002f) next = next + Vec{-d.y, d.x} * ((k & 1 ? 1 : -1) * e.speed * dt); }
        if (walkable(next)) { e.pos.x = next.x; e.pos.y = next.y; u.side = 0; }
        else if ((u.side += dt) > .4f) { u.side = 0; const Vec s = e.pos + Vec{-d.y, d.x} * (k & 1 ? 1.3f : -1.3f); if (walkable(s)) e.pos = s; else e.post = e.pos; }
        e.pos.z = world.land(e.pos.x, e.pos.y);
        e.phase += flat(was, e.pos) / (u.kind == Unit::IMP ? 1.f : big ? 2.6f : e.speed > 3 ? 2.5f : 1.45f);
        e.phase -= floorf(e.phase);
        if (!aimed_ || left > 7) { u.yaw = wrap(u.yaw + clamp(wrap(angle(was, e.post) - u.yaw), -7 * dt, 7 * dt)); u.cool -= dt * .6f; if (side != 3 || left > 14) return; }
    } else e.speed = approach(e.speed, 0, dt * 12);
    u.cool -= dt;
    if (!aimed_) { if (!go) e.mode = 3; return; }
    if (!go) e.mode = 3;
    const float want = angle(e.pos, at), gap = flat(e.pos, at);
    u.yaw = wrap(u.yaw + clamp(wrap(want - u.yaw), -6 * dt, 6 * dt));
    if (u.cool > 0 || fabsf(wrap(want - u.yaw)) > .25f) return;
    const bool near = flat(e.pos, me.pos) < 62;
    // Die Fremden nehmen Bürger mit, statt sie zu erschießen
    if (side == 3 && u.mark >= 0 && u.mark < CIVIL && gap < 7) {
        soul[u.mark].taken = true;
        soul[u.mark].mark = short(k);
        extra[u.mark].mode = 0;
        if (near) sound(SCREAM, at, .7f);
        e.post = grounded({e.pos.x, 60});
        u.wait = 9;
        u.cool = 2;
        return;
    }
    const float high = u.kind == Unit::IMP ? .86f : big ? 2.3f : u.kind == Unit::WARDEN ? 1.55f : 1.42f;
    const Vec o = e.pos + Vec{0, 0, high} + heading(u.yaw) * .8f;
    e.sink = .08f;
    u.cool = u.kind == Unit::IMP ? 1.3f + random() * 1.6f : big ? .5f + random() * .4f : u.kind == Unit::WARDEN ? .8f + random() * 1.2f : (++u.leap, int(u.leap) % 3) ? .16f : 1.2f + random() * 1.6f;
    if (side == 3) {
        if (u.mark == ON_PLAYER || near) {                   // sichtbare Kugeln aus Plasma, man kann ihnen ausweichen
            last::Bolt &b = bolts[nextBolt++ % last::PLASMAS];
            const float wide = (u.mark == ON_PLAYER ? .045f : .02f) * (me.crouched ? 1.3f : 1);
            const Vec d = unit(at + Vec{0, 0, 1.1f} - o) + Vec{random() - .5f, random() - .5f, (random() - .5f) * .6f} * (2 * wide);
            b = {o, unit(d) * (u.kind == Unit::IMP ? 19.f : 26.f), 0, u.mark != ON_PLAYER, true, u.kind != Unit::IMP};
            if (random() < .6f) sound(ZAP, o, u.kind == Unit::IMP ? .6f : .9f);
        }
    } else if (near) {
        streak(o, at + Vec{random() - .5f, random() - .5f, .7f + random() * .7f} + unit(at - o) * 5, side == 1 || truce);
        if (random() < .5f) sound(PULSESHOT, o, .5f);
    }
    if (u.mark == ON_PLAYER) {
        if (side != 3 && random() < clamp(.42f - gap * .007f, .07f, .32f) * (me.crouched ? .55f : 1) * (stageTime < 3 ? 0 : 1) && clear(o, eye() - Vec{0, 0, .15f})) hurt(8);
    } else if (u.mark >= 0) {
        const float chance = u.kind == Unit::IMP ? .20f : big ? .5f : .28f;
        if (random() < chance) struck9(u.mark, u.kind == Unit::IMP ? 26 : u.kind == Unit::WARDEN ? 45 : big ? 70 : 36, e.pos, false);
    }
}

// Raubtiere: laufen auf allen vieren in die Reihen und springen
void Game::beast9(int k, float dt) {
    Extra &e = extra[k];
    Unit &u = soul[k];
    if (e.fall > 0) { if ((e.fall += dt) > 14 && flat(e.pos, me.pos) > 30) e.active = false; return; }
    if (arc == TORN) return;
    u.cool = fmaxf(u.cool - dt, 0);
    if ((u.think -= dt) <= 0 && u.leap <= 0) {
        u.think = .6f + random() * .8f;
        u.mark = NOBODY_;
        float best = 60;
        const float mine = flat(e.pos, me.pos);
        if (me.health > 0 && onMe < 7 && mine < 26) { best = mine; u.mark = ON_PLAYER; }
        for (int n = 0; n < 14; ++n) {
            const int q = int(random() * UNITS) % UNITS;
            if (!extra[q].active || extra[q].fall > 0 || soul[q].alien() || soul[q].taken) continue;
            const float d = flat(e.pos, extra[q].pos);
            if (d < best && sees9(e.pos, extra[q].pos)) { best = d; u.mark = short(q); }
        }
    }
    const bool hunt = u.mark == ON_PLAYER || (u.mark >= 0 && extra[u.mark].active && extra[u.mark].fall <= 0);
    Vec to = u.mark == ON_PLAYER ? me.pos : hunt ? extra[u.mark].pos : e.post;
    const float gap = flat(e.pos, to);
    if (u.mark == ON_PLAYER && gap > 5) to = steer(e.pos, to, true);
    if (hunt && (u.leap > 0 || (gap < 2.6f && u.cool <= 0))) {
        const float before = u.leap;
        if (before <= 0 && flat(e.pos, me.pos) < 40) sound(GNARL, e.pos, .9f);
        u.leap += dt * 2.4f;
        if (before < .45f && u.leap >= .45f && gap < 2.2f) {
            if (u.mark == ON_PLAYER) { if (fabsf(me.pos.z - e.pos.z) < 1.6f) { hurt(16); shake = fmaxf(shake, .6f); tilt = k & 1 ? .2f : -.2f; } }
            else struck9(u.mark, 90, e.pos, false);
        }
        if (u.leap >= 1) { u.leap = 0; u.cool = .8f + random() * .8f; }
    }
    if (u.cool > .4f && gap < 5) to = to + heading(angle(to, e.pos) + (k & 1 ? .9f : -.9f)) * 3.4f;
    const float want = hunt || flat(e.pos, e.post) > 2 ? gap < 1.1f && u.leap <= 0 ? 0 : 8.4f : 0;
    e.speed = approach(e.speed, want, dt * 15);
    if (e.speed < .1f) return;
    u.yaw = wrap(u.yaw + clamp(wrap(angle(e.pos, to) - u.yaw), -6 * dt, 6 * dt));
    Vec next = e.pos + heading(u.yaw) * (e.speed * dt);
    next.z = e.pos.z;
    world.push(next, .45f);
    const Vec was = e.pos;
    if (walkable(next)) { e.pos.x = next.x; e.pos.y = next.y; }
    if (flat(was, e.pos) < e.speed * dt * .3f) { if ((u.wait += dt) > .5f) { u.wait = 0; u.yaw += (k & 1 ? 1.2f : -1.2f); const Vec s = e.pos + heading(u.yaw) * 1.4f; if (walkable(s)) e.pos = s; } }
    e.pos.z = world.land(e.pos.x, e.pos.y);
    e.phase += flat(was, e.pos) / 3.1f;
    e.phase -= floorf(e.phase);
    if (random() < dt * .12f && flat(e.pos, me.pos) < 45) sound(random() < .5f ? GNARL : SCREECH, e.pos, .7f);
}

void Game::hosts9(float dt) {
    onMe = 0;
    int them = 0;
    for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active && extra[k].fall <= 0) {
        onMe += soul[k].mark == ON_PLAYER;
        them += foes_(1, sideOf(soul[k]), arc >= TORN);
    }
    int tries = 0;
    for (int k = 0; k < CIVIL; ++k) {
        const float away = flat(extra[k].pos, me.pos);
        if (!extra[k].active || (away > 72 && extra[k].mode != 4) || (extra[k].fall > 9 && away > 35)) { if (arc < STEPS && tries < 3) { ++tries; if (wander(k, false)) soul[k].scared = arc >= REVOLT; } continue; }
        civil9(k, dt);
    }
    for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active) { if (soul[k].kind == Unit::BEAST) beast9(k, dt); else fighter9(k, dt); }
    wave = them;
    ++frameless;
}

// ------------------------------------------------------------------ Die mit Namen

void Game::named9(Soldier &f, int self, float dt) {
    f.flash = fmaxf(f.flash - dt, 0);
    f.pos.z = mix(f.pos.z, world.height(f.pos.x, f.pos.y), clamp(dt * 16, 0, 1));
    if (f.health <= 0) { f.fall = fminf(f.fall + dt * 2.2f, 1); f.speed = 0; f.ready = approach(f.ready, 0, dt * 3); return; }
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    const float left = flat(f.pos, f.aim);
    if (left > (f.speed > .2f ? .5f : 1.4f)) {
        const Vec was = f.pos, to = steer(f.pos, f.aim, flat(f.aim, me.pos) < 5);
        march(f, to, left > 6 ? 5.6f : 2.6f, dt);
        f.stuck = f.speed > 1 && flat(was, f.pos) < f.speed * dt * .25f ? f.stuck + dt : fmaxf(f.stuck - dt, 0);
        if (f.stuck > 1.5f) { f.stuck = 0; f.pos = grounded(steer(f.pos, f.aim, true)); }
        face(angle(was, to), 8);
        f.ready = approach(f.ready, 0, dt * 4);
        return;
    }
    f.speed = approach(f.speed, 0, dt * 10);
    if (!f.fight) { f.ready = approach(f.ready, 0, dt * 3); face(f.watch, 2); return; }
    // schießt auf den nächsten Gegner
    if ((f.rethink -= dt) <= 0) {
        f.rethink = .5f + random() * .5f;
        aimAt[self < 0 ? FOES : self] = -1;
        float best = 48;
        for (int k = CIVIL + (self & 1); k < UNITS; k += 2) if (extra[k].active && extra[k].fall <= 0 && foes_(1, sideOf(soul[k]), arc >= TORN)) {
            const float d = flat(f.pos, extra[k].pos);
            if (d < best && sees9(f.pos, extra[k].pos)) { best = d; aimAt[self < 0 ? FOES : self] = short(k); }
        }
    }
    const int q = aimAt[self < 0 ? FOES : self];
    f.cool -= dt;
    f.crouch = approach(f.crouch, f.guard > .5f && f.cool > .5f ? 1 : 0, dt * 4);
    if (q < 0 || !extra[q].active || extra[q].fall > 0) { f.ready = approach(f.ready, .4f, dt * 2); f.mark = -1; if (self >= 0) face(f.watch, 3); return; }
    f.mark = PLAYER - 1;                                     // hat ein Ziel
    const Vec o = f.pos + Vec{0, 0, 1.42f}, at = extra[q].pos + Vec{0, 0, .95f}, to = at - o;
    face(atan2f(to.y, to.x), 6);
    f.pitch = approach(f.pitch, clamp(atan2f(to.z, flat(o, at)), -.7f, .7f), dt * 3);
    f.ready = approach(f.ready, 1, dt * 3);
    if (f.ready < 1 || f.cool > 0 || fabsf(wrap(atan2f(to.y, to.x) - f.yaw)) > .2f) return;
    f.cool = ++f.burst % 3 ? .15f : .8f + random() * 1.1f;
    f.flash = .06f;
    sound(PULSESHOT, f.pos, .55f);
    streak(o + unit(to) * .9f, at + unit(to) * 4 + Vec{random() - .5f, random() - .5f, random() * .5f}, true);
    if (random() < .34f) struck9(q, 38, f.pos, false);
}

void Game::comrade9(const Input &in, float dt) {
    Soldier &w = squad[WHITLOCK];
    if (!w.active) return;
    if (w.health <= 0) { w.fall = fminf(w.fall + dt * 1.6f, 1); w.speed = 0; return; }
    const float gap = flat(w.pos, me.pos);
    w.fight = me.armed && arc >= REVOLT && arc != TORN;
    if (arc == COUNCIL) { w.speed = approach(w.speed, 0, dt * 9); if (gap < 7) { w.yaw = wrap(w.yaw + clamp(wrap(angle(w.pos, stageTime < 16 ? foe[KEEPER_].pos : SPEAKER) - w.yaw), -2 * dt, 2 * dt)); return; } }
    if (w.fight && gap < 12) {
        w.aim = w.pos;
        named9(w, -1, dt);
        if (w.mark == PLAYER - 1) return;
    } else { w.flash = fmaxf(w.flash - dt, 0); w.ready = approach(w.ready, 0, dt * 3); }
    w.crouch = approach(w.crouch, in.crouch ? 1 : 0, dt * 4);
    float want = gap > (w.speed > .1f ? 2.1f : 3.4f) ? gap > 7 ? 7.2f : gap > 4 ? 5 : 2.8f : 0;
    if (arc == ARRIVE && gap < 9) want = fminf(want, 3.6f);
    if (in.crouch && gap < 6) want = fminf(want, 2.2f);
    follow(w, in, want, gap, false, dt);
}

// ------------------------------------------------------------------ Die Fremden kommen

void Game::gliders(float dt) {
    for (int k = 0; k < GLIDERS; ++k) {
        Glider &q = glider[k];
        if (!q.active) continue;
        q.age += dt;
        const Vec over = q.to + Vec{0, 0, 7};
        if (q.wait > 0) {                                    // schwebt, unten springen sie heraus
            const float was = q.wait;
            q.wait -= dt;
            q.pos = over + Vec{0, 0, .25f * sinf(time * 3 + k)};
            if (q.full && was > 1.2f && q.wait <= 1.2f) {
                q.full = false;
                for (int n = 0; n < 7; ++n) raise9(n == 3 ? Unit::WARDEN : Unit::IMP, q.to + Vec{(random() - .5f) * 7, (random() - .5f) * 5}, {BRIDGE.x + (random() - .5f) * 19, landed});
                sound(YAP, q.to, 1);
            }
            continue;
        }
        const Vec goal = q.full ? over : Vec{BRIDGE.x + (k & 1 ? 80.f : -80.f), -90, 90};
        const Vec to = goal - q.pos;
        const float d = length(to), speed = fminf(q.full ? fminf(34, 5 + d * .9f) : fminf(40, 6 + q.age * 3), 40);
        q.pos = q.pos + to * (fminf(speed * dt, d) / fmaxf(d, .01f));
        q.yaw = wrap(q.yaw + clamp(wrap(atan2f(to.y, to.x) - q.yaw), -1.6f * dt, 1.6f * dt));
        if (d < 1.2f) { if (q.full) { q.wait = 2.6f; q.age = 0; } else q.active = false; }
    }
}

// Nachschub: `rate` je Sekunde, von Süden bei y = south, sie rücken bis zwischen from und to vor
void Game::invade(float rate, float south, float from, float to) {
    landed = (from + to) / 2;
    if (random() >= rate) return;
    int there = 0, beasts_ = 0;
    for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active && extra[k].fall <= 0 && soul[k].alien()) { ++there; beasts_ += soul[k].kind == Unit::BEAST; }
    if (there > (arc == STEPS ? 110 : 84)) return;
    const Vec at{BRIDGE.x + (random() - .5f) * 20, south - random() * 8};
    const float kind = random();
    if (stageTime > (arc == LINE1 ? 26 : 4) && beasts_ < 7 && kind < .12f) { raise9(Unit::BEAST, at, {at.x, from}); return; }
    raise9(kind < .24f ? Unit::WARDEN : Unit::IMP, at, {BRIDGE.x + (random() - .5f) * (from > 160 ? 46 : 20), mix(from, to, random())});
}

// Zug der Gefangenen: zwei Reihen, links und rechts die Aufseher. dt < 0 stellt ihn auf.
void Game::column9(float dt) {
    constexpr int MEN = 52, GUARDS = 14;
    if (dt < 0) {
        for (int k = 0; k < MEN; ++k) {
            Extra &e = extra[k] = Extra{};
            Unit &u = soul[k] = Unit{};
            u.kind = k % 5 == 0 ? Unit::RIM : k % 7 == 0 ? Unit::WARD : k % 2 ? Unit::WOMAN : Unit::MAN;
            u.taken = true;
            u.health = 1;
            u.side = (k & 1 ? 1.5f : -.1f) + (random() - .5f) * .35f;
            const int row = k / 2;
            e.pos = grounded({BRIDGE.x + u.side, me.pos.y + 14 - row * 1.75f - (k & 1) * .7f});
            if (fabsf(e.pos.y - me.pos.y) < 2.2f) e.pos.x += k & 1 ? .7f : -1.9f;      // Platz für den Spieler
            u.side = e.pos.x;
            e.phase = random();
            e.active = true;
            u.yaw = -PI / 2;
        }
        for (int k = 0; k < GUARDS; ++k) {
            const int n = raise9(k % 7 == 3 ? Unit::SHEPHERD : k % 3 == 0 ? Unit::BEAST : Unit::WARDEN, {BRIDGE.x + (k & 1 ? 5.2f : -4.2f), me.pos.y + 14 - k * 4.6f}, {});
            soul[n].side = extra[n].pos.x + (random() - .5f) * .8f;
            soul[n].yaw = -PI / 2;
        }
        for (int k = 0; k < 40; ++k) {                       // Kleine am Rand, einer davon ist „der Kleine“
            const float y = 200 - k * 3.1f, x = BRIDGE.x + (k & 1 ? 8.6f : -8.f) + (random() - .5f);
            const int n = raise9(Unit::IMP, {x, y}, {x, y});
            extra[n].mode = 5;
            soul[n].yaw = k & 1 ? PI : 0;
            if (k == 24) { extra[n].pos = grounded({140.2f, 122}); soul[n].side = 7; soul[n].yaw = .4f; }
        }
        for (int k = 0; k < 26; ++k) shed(grounded({BRIDGE.x + (k & 1 ? 1 : -1) * (8.5f + random() * 4), 208 - k * 5.f}) + Vec{0, 0, .1f}, .7f + random() * 1.4f);
        return;
    }
    const float pace = 1.75f;
    for (int k = 0; k < UNITS; ++k) {
        Extra &e = extra[k];
        Unit &u = soul[k];
        if (!e.active) continue;
        if (e.mode == 5) {
            if (u.side == 7) {                               // sieht herüber, dann weg
                const float want = flat(e.pos, me.pos) < 13 && me.pos.y > 118 ? angle(e.pos, me.pos) : 2.6f;
                u.yaw = wrap(u.yaw + clamp(wrap(want - u.yaw), -2.4f * dt, 2.4f * dt));
            } else u.yaw = wrap((k & 1 ? PI : 0) + .4f * sinf(time * .7f + k));
            continue;
        }
        const bool lead_ = u.kind == Unit::BEAST;
        const float sway = .18f * sinf(time * .9f + k * 2.1f);
        e.speed = pace;
        const Vec was = e.pos;
        e.pos.y -= pace * dt * (1 + .05f * sinf(time * .5f + k));
        e.pos.x = approach(e.pos.x, u.side + sway * (lead_ ? 3 : 1), dt * .8f);
        e.pos.z = world.land(e.pos.x, e.pos.y);
        u.yaw = -PI / 2 + sway * .5f;
        e.phase += flat(was, e.pos) / (lead_ ? 1.6f : u.kind == Unit::SHEPHERD ? 2.6f : 1.35f);
        e.phase -= floorf(e.phase);
        if (e.pos.y < 60) e.active = false;
    }
    if (random() < dt * 1.4f) sound(CHAIN, me.pos + heading(random() * 6.28f) * 3, .6f);
    if (random() < dt * .3f) sound(random() < .5f ? GNARL : AGONY, me.pos + heading(random() * 6.28f) * 14, .5f);
}

// ------------------------------------------------------------------ Ablauf

void Game::stepRing(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    auto at = [&](float t) { return stageTime >= t && stageTime - dt < t; };
    white = arc == ARENA ? white : fmaxf(white - dt * .5f, 0);
    tilt = approach(tilt, 0, dt * .5f);
    if (arc == CHAINS || arc == ARENA) {                     // gefangen: nur der Blick ist noch frei
        me.yaw = wrap(me.yaw - in.turn * 1.6f * dt - in.turnBy * .7f);
        me.pitch = clamp(me.pitch + in.look * 1.1f * dt + in.lookBy * .7f, -.9f, .9f);
        me.eye = approach(me.eye, 1.62f, dt);
        me.hurt = fmaxf(me.hurt - dt, 0);
        if (arc == CHAINS) {
            const float pace = stageTime < 1.5f ? 0 : 1.75f;
            me.pos.y -= pace * dt;
            me.pos.x = 145.2f + .15f * sinf(time * .8f);
            me.pos.z = world.height(me.pos.x, me.pos.y);
            const float was = me.bob;
            me.bob += pace * dt * 2.1f;
            if (int(was / PI) != int(me.bob / PI)) sound(STEP, me.pos, .4f, false);
            column9(stageTime < 1.5f ? 0 : dt);
            gliders(dt);
            if (at(9)) say(CHAIN_1);
            if (at(19)) say(CHAIN_2);
            if (at(41)) say(CHAIN_3);
            if (at(47.5f)) say(CHAIN_4);
            if (random() < dt * .4f) explode(grounded({BRIDGE.x + (random() < .5f ? -1 : 1) * (30 + random() * 50), me.pos.y - 40 + random() * 60}) + Vec{0, 0, 14}, 2 + random() * 2);
            if (stageTime > CHAIN_TIME - 2) black = clamp((stageTime - CHAIN_TIME + 2) / 1.6f, 0, 1);
            if (stageTime > CHAIN_TIME) enterRing(ARENA);
            return;
        }
        static constexpr float GATES[] = {.785f, 2.356f, 3.927f, 5.498f};
        if (at(1)) sound(CHEER, PIT, .9f);
        if (at(7)) sound(HORN, PIT, .8f);
        if (at(11)) say(PIT_2);
        if (at(20)) say(PIT_3);
        if (at(15)) sound(CREAK, PIT, 1);
        if (at(17)) for (int k = 0; k < 4; ++k) {            // sie kommen aus den Toren und kreisen
            const int n = raise9(Unit::BEAST, PIT + heading(GATES[k]) * 11.5f, PIT);
            soul[n].side = GATES[k];
            sound(GNARL, extra[n].pos, 1);
        }
        for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active && soul[k].kind == Unit::BEAST) {
            Extra &e = extra[k];
            Unit &u = soul[k];
            const float t = stageTime - 17, r = stageTime > 34 ? mix(6.2f, 1.6f, clamp((stageTime - 34) / 2.4f, 0, 1)) : 11.5f - 5.3f * clamp(t / 9, 0, 1), turn = t < 1.5f ? 0 : .42f;
            u.side += turn * dt;
            const Vec was = e.pos, to = grounded(me.pos + heading(u.side) * r);
            e.pos = to;
            e.speed = flat(was, to) / fmaxf(dt, .001f);
            u.yaw = wrap(stageTime > 34 || turn == 0 ? angle(to, me.pos) : u.side + PI / 2 + .5f);
            e.phase += flat(was, to) / 1.7f;
            e.phase -= floorf(e.phase);
            u.leap = stageTime > 35.6f && k % 2 ? clamp((stageTime - 35.6f) * 1.2f, 0, .6f) : 0;
        } else if (extra[k].active) extra[k].sink = 0;
        if (random() < dt * 1.1f) sound(random() < .6f ? YAP : CHEER, PIT + heading(random() * 6.28f) * 15, .6f);
        if (at(27) || at(33)) sound(SCREECH, me.pos + heading(random() * 6.28f) * 5, 1);
        if (at(PIT_TIME - 3.6f)) sound(GNARL, me.pos, 1, false);       // einmal, nicht in jedem Bild
        if (stageTime > PIT_TIME - 3.6f) black = 1;        // mehr zeigt das Spiel nicht
        if (stageTime > PIT_TIME) enterRing(DONE);
        return;
    }
    pathfind();
    Input still = in;
    if (arc == COUNCIL && stageTime < 15) { still.run = still.jump = false; still.forward *= .5f; still.side *= .5f; }
    const Vec before = me.pos;
    // hinter dem Geschütz: dessen Rohr, dessen Munition
    int near = -1;
    if (arc == LINE1 || arc == STEPS) for (int k = 0; k < SENTRIES; ++k) if (flat(me.pos, SENTRY[k] + Vec{0, 1.9f}) < 1.15f && (arc == LINE1) == (k < 2)) near = k;
    if (near != gunpost) {
        if (gunpost < 0) ownClip = me.clip;
        if (near >= 0 && gunpost < 0) { me.arm = shore::SENTRY; me.clip = shore::ARMS[shore::SENTRY].clip; sound(RELOAD, me.pos, .8f, false); }
        if (near < 0) { me.arm = shore::PULSE; me.clip = ownClip; }
        me.reload = 0;
        gunpost = near;
    }
    if (gunpost >= 0) { me.spare += 90; }
    movePlayer(still, dt);
    if (gunpost >= 0) me.spare -= 90;
    if (flat(before, me.pos) > 1.5f) me.pos = before;
    trail();
    comrade9(in, dt);
    hosts9(dt);
    plasma(dt);
    gliders(dt);
    if (me.spare < 108 && me.armed) me.spare = 108;

    for (int k = 0; k < 4; ++k) if (foe[k].active) named9(foe[k], k, dt);
    Soldier &t = foe[TALIS], &q = foe[KESH], &m = foe[KEEPER_];
    if (arc >= REVOLT && arc != TORN && living(t) && flat(t.pos, me.pos) > 9) t.aim = me.pos - heading(me.yaw + .7f) * 3.2f;
    if (living(t) && flat(t.pos, me.pos) > 45 && crumbs > 3) t.pos = grounded(crumb[0]);
    if (arc == LINE1 && living(q) && flat(q.pos, me.pos) > 12) q.aim = me.pos + Vec{3.6f, .6f};
    // Krieg in der ganzen Stadt
    if (arc >= REVOLT && arc != TORN) {
        if (random() < dt * 1.5f) sound(random() < .4f ? PULSESHOT : random() < .5f ? SCREAM : BOOM, me.pos + heading(random() * 6.28f) * (35 + random() * 25), .45f);
        if (random() < dt * (gloom > 0 ? .5f : .12f)) explode(me.pos + heading(random() * 6.28f) * (60 + random() * 50) + Vec{0, 0, 16}, 2.5f + random() * 1.5f);
    }

    switch (arc) {
        case ARRIVE:
            if (stageTime > 7) once(8, ARCH);
            if (me.pos.y > 63) once(9, PEACE);
            if (lineTime < 1) for (int k = 0; k < TALK_COUNT; ++k) if (flat(me.pos, {TALKS[k].x, TALKS[k].y}) < TALKS[k].reach && !(saidLines >> k & 1)) { once(k, TALK[k]); break; }
            m.watch = angle(m.pos, me.pos);
            if (flat(me.pos, KEEPER) < 3.4f) enterRing(COUNCIL);
            break;
        case COUNCIL:
            m.watch = stageTime < 16 ? angle(m.pos, me.pos) : angle(m.pos, SPEAKER);
            if (at(5)) say(KEEPER_2);
            if (at(10)) say(KEEPER_3);
            if (at(16)) sound(GONG, SPEAKER, 1);
            if (at(17.5f)) say(VEYD_1);
            if (at(23.5f)) say(VEYD_2);
            if (at(29)) { say(KESH_1); q.watch = angle(q.pos, SPEAKER); sound(SHOUT, {128, 162}, 1); }
            if (at(34.5f)) say(KEEPER_4);
            if (at(SHOT_AT)) { sound(PULSESHOT, {126, 164}, 1); streak(grounded({126, 164}) + Vec{0, 0, 1.4f}, SPEAKER + Vec{0, 0, world.height(SPEAKER.x, SPEAKER.y) + 1.3f}, false); foe[VEYD].health = 0; foe[VEYD].side = 1; sound(SCREAM, SPEAKER, 1); }
            if (stageTime > SHOT_AT + 1.2f) enterRing(REVOLT);
            break;
        case REVOLT: {
            if (at(3)) say(TALIS_1);
            if (!me.armed && stageTime > 4.2f) { me.armed = true; me.reload = 0; sound(RELOAD, me.pos, .9f, false); }
            m.aim = {150, 226};
            if (stageTime > 12) once(16, WHO);
            if (stageTime > 18) once(17, NOBODY);
            if (stageTime > 34) once(18, SAME);
            if (stageTime < 40 && random() < dt * 2.2f) raise9(random() < .5f ? Unit::RIM : Unit::WARD, random() < .5f ? Vec{133 + random() * 20, 134} : Vec{140, 214}, {});
            for (int k = CIVIL; k < UNITS; ++k) if (extra[k].active && extra[k].post.x < 1) extra[k].post = grounded(soul[k].kind == Unit::RIM ? Vec{114 + random() * 60, 153 + random() * 24} : Vec{114 + random() * 60, 184 + random() * 22});
            if (stageTime > 54 || (stageTime > 26 && wave < 9)) enterRing(FRONT);
            break;
        }
        case FRONT: {
            static constexpr struct { Vec at, from[3]; } ambush[] = {
                {{92, 177}, {{66, 174}, {64, 180}, {69, 170}}}, {{66, 156}, {{63, 130}, {67, 134}, {65, 126}}}, {{66, 116}, {{66, 92}, {63, 88}, {72, 90}}}, {{76, 90}, {{102, 87}, {106, 96}, {98, 90}}}, {{108, 90}, {{134, 88}, {136, 96}, {131, 92}}},
                {{196, 177}, {{222, 174}, {224, 180}, {219, 170}}}, {{222, 156}, {{225, 130}, {221, 134}, {223, 126}}}, {{222, 116}, {{222, 92}, {225, 88}, {216, 90}}}, {{212, 90}, {{186, 87}, {182, 96}, {190, 90}}}};
            for (int k = 0; k < int(sizeof ambush / sizeof *ambush); ++k) if (!(phase >> (k + 4) & 1) && flat(me.pos, ambush[k].at) < 9) {
                phase |= 1 << (k + 4);
                for (const Vec &p : ambush[k].from) { raise9(Unit::RIM, p, mix(p, ambush[k].at, .3f)); raise9(Unit::RIM, p + Vec{1.4f, 1.2f}, mix(p, ambush[k].at, .5f)); }
            }
            if (flat(me.pos, {66, 177}) < 7) phase |= 1;
            if (flat(me.pos, {66, 90}) < 7 || me.pos.y < 126) phase |= 3;
            if (stageTime > 14) once(19, BROTHERS);
            if (stageTime < 60 && random() < dt * .8f) { const bool rim = random() < .5f; raise9(rim ? Unit::RIM : Unit::WARD, rim ? Vec{144, 84} : Vec{144, 158}, {134 + random() * 20, rim ? 96 + random() * 30 : 134 + random() * 12}); }
            if (fabsf(me.pos.x - BRIDGE.x) < 12 && me.pos.y < 124 && me.pos.y > 84) enterRing(TORN);
            break;
        }
        case TORN: {
            tearSize = clamp((stageTime - 1.5f) / 5, 0, 1);
            gloom = clamp((stageTime - 9) / 12, 0, 1);
            if (at(1)) sound(TEARING, me.pos, 1, false);
            if (at(8)) { say(KNOWN); sound(ALIENHORN, me.pos, 1, false); }
            if (stageTime > 6 && stageTime < 22) shake = fmaxf(shake, .10f);
            m.watch = angle(m.pos, me.pos);
            if (at(14.5f)) say(FOLLOWED);
            if (at(20.5f)) say(HUNGER);
            if (at(24)) sound(ALIENHORN, me.pos, 1, false);
            if (stageTime > 24 && random() < dt * 1.3f) { const float a = random() * 6.28f; explode(grounded(me.pos + heading(a) * (45 + random() * 50)) + Vec{0, 0, 10 + random() * 8}, 3); }
            q.watch = angle(q.pos, t.pos);
            t.watch = angle(t.pos, q.pos);
            if (at(27)) say(TRUCE_1);
            if (at(33)) say(TRUCE_2);
            if (at(30)) for (int k = 0; k < 4; ++k) { glider[k] = Glider{}; glider[k].active = glider[k].full = true; glider[k].pos = {120.f + k * 16, -70.f - k * 9, 80}; glider[k].to = grounded({136.f + k * 5, 62.f - k * 3}); glider[k].yaw = PI / 2; landed = 100; }
            if (stageTime > TORN_TIME) enterRing(LINE1);
            break;
        }
        case LINE1:
            blaze = fmaxf(blaze, .15f);
            invade(dt * clamp(1.4f + stageTime * .06f, 0, 5.5f), 66, 92, 110);
            if (int(stageTime / 13) != int((stageTime - dt) / 13)) for (int k = 0; k < GLIDERS; ++k) if (!glider[k].active) {
                glider[k] = Glider{};
                glider[k].active = glider[k].full = true;
                glider[k].pos = {120.f + random() * 48, -60, 70};
                glider[k].to = grounded({137 + random() * 14, 74 + random() * 10});
                glider[k].yaw = PI / 2;
                break;
            }
            if (random() < dt * .55f) raise9(random() < .5f ? Unit::RIM : Unit::WARD, {138 + random() * 12, 148}, {135 + random() * 18, 119.5f + random() * 6});
            if (stageTime > 28) once(20, BEASTS);
            if (stageTime > 48) once(21, TAKEN);
            if (random() < dt * .4f) { const Vec p{136 + random() * 16, 106 + random() * 22}; explode(grounded(p), 1.2f); if (flat(p, me.pos) < 3.5f) hurt(18); }
            if (stageTime > LINE1_TIME) enterRing(LINE2);
            break;
        case LINE2:
            blaze = fmaxf(blaze, clamp(.15f + stageTime * .005f, 0, .45f));
            invade(dt * clamp(3.2f + stageTime * .05f, 0, 6), 112, 128, 146);
            if (at(18)) { raise9(Unit::SHEPHERD, {144, 116}, {144, 141}); say(ring::GIANT); sound(ROAR, {144, 116}, 1); }
            if (random() < dt * .4f) raise9(random() < .5f ? Unit::RIM : Unit::WARD, {138 + random() * 12, 196}, {133 + random() * 22, 155 + random() * 6});
            if (random() < dt * .4f) { const Vec p{130 + random() * 28, 148 + random() * 18}; explode(grounded(p), 1.3f); if (flat(p, me.pos) < 3.5f) hurt(18); }
            if (stageTime < 12 && me.pos.y < 140 && random() < dt * .5f) hurt(6);          // wer vorn bleibt, wird überrannt
            if (at(LINE2_TIME - 7)) say(KESH_2);
            if (stageTime > LINE2_TIME) { q.health = 0; sound(AGONY, q.pos, .8f); enterRing(STEPS); }
            break;
        case STEPS: {
            blaze = fmaxf(blaze, clamp(.45f + stageTime * .006f, 0, .9f));
            held = stageTime;
            const bool alone = stageTime > LAST_WORDS;
            invade(dt * clamp(4 + stageTime * .07f, 0, 9), stageTime < 4 ? 158 : 152, mix(176, 205, clamp(stageTime / 70, 0, 1)), mix(198, 219, clamp(stageTime / 70, 0, 1)));
            if (random() < dt * .8f) { const bool west = random() < .5f; raise9(random() < .25f ? Unit::WARDEN : Unit::IMP, {west ? 90.f : 198.f, 177}, {west ? 118 + random() * 12 : 158 + random() * 12, 184 + random() * 20}); }
            if (at(24) || at(64)) { raise9(Unit::SHEPHERD, {144, 150}, {140, 196}); sound(ROAR, {144, 150}, 1); }
            if (at(6)) say(KEEPER_5);
            if (at(22)) say(ENDLESS);
            if (!alone && random() < dt * .35f) raise9(random() < .5f ? Unit::RIM : Unit::WARD, {138 + random() * 12, 236}, {132 + random() * 24, 212 + random() * 11});
            if (at(LAST_WORDS - 8)) {
                Soldier &w = squad[WHITLOCK];
                w.health = 0;
                w.side = 1;
                say(LAST_1);
                sound(AGONY2, w.pos, 1);
                smoke(w.pos + Vec{0, 0, 1.2f}, {0, 0, .4f}, .6f, .5f, 0xff8a2418);
            }
            if (at(LAST_WORDS - 1)) say(LAST_2);
            if (at(LAST_WORDS + 6)) { say(LAST_3); m.aim = m.pos; }
            if (at(LAST_WORDS + 11)) { m.active = false; flare = .8f; sound(TEARING, m.pos, .6f); }
            if (at(LAST_WORDS + 18)) { t.health = 0; sound(AGONY, t.pos, 1); }
            if (random() < dt * .5f) { const Vec p{124 + random() * 40, 196 + random() * 26}; explode(grounded(p), 1.3f); if (flat(p, me.pos) < 3.5f) hurt(18); }
            if (stageTime > LAST_WORDS + 16) me.health -= dt * clamp((stageTime - LAST_WORDS - 16) * .3f, 0, 16);      // die Kraft geht zu Ende
            break;
        }
        default: break;
    }
}
