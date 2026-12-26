// Kapitel 6: die Landung in der Normandie. Boot, Strand unter MG-Feuer, Ufermauer,
// Minenfeld, Graben, Geschützbunker und der Gegenangriff am erbeuteten MG.
#include "game.h"

using namespace shore;

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static bool living(const Soldier &f) { return f.active && f.health > 0; }
static float angle(Vec from, Vec to) { return atan2f(to.y - from.y, to.x - from.x); }
static Vec heading(float a) { return {cosf(a), sinf(a)}; }
// Plätze in foe: 0..7 Kameraden, dann Moreno und der Leutnant, 10..16 Verteidiger (im Boot noch Kameraden), zuletzt Falk
constexpr int MORENO = 8, CALLAHAN = 9, THEIRS = 10, FALK_AT = Game::HIGH;
constexpr float BOOM_TIME = 4, BUNKER_TIME = 8, BOAT_SPEED = 5.8f;
constexpr Vec ABOARD{-.9f, -.15f};                      // Platz des Spielers im Boot
// Sitzordnung: x zum Bug, y nach links
constexpr Vec SEATS[] = {{4.35f, -.6f}, {4.4f, .55f}, {3.4f, -.55f}, {3.45f, .62f}, {2.35f, -.66f}, {2.4f, .6f}, {1.3f, -.7f}, {1.25f, .72f}, {.1f, -.78f}, {.35f, .74f}, {-1.95f, -.7f}, {-1.9f, .7f}, {-2.75f, -.6f}, {-2.7f, .62f}};

bool Game::clear(Vec a, Vec b) const {
    const Vec to = b - a;
    const float d = length(to);
    return d < 1.5f || world.trace(a, to * (1 / d), d) > d - .6f;
}

void Game::burst(Vec at, float size) {
    const float ground = world.height(at.x, at.y);
    const bool wet = ground < -.15f;
    at.z = wet ? 0 : ground;
    fount[nextFount++ % FOUNTS] = {at, 0, size, wet};
    explode(at, size * (wet ? .55f : .8f));
    const float d = flat(at, me.pos);
    if (d < 1.6f + size * 1.5f && beach != BOAT) hurt(55 * (1 - d / (2.2f + size * 1.7f)));
    for (int k = 0; k < GIS + GRENADIERS; ++k) {
        Extra &e = extra[k];
        if (!e.active || !e.mode || e.fall > 0 || fabsf(e.pos.x - at.x) > size * 2.2f || fabsf(e.pos.y - at.y) > size * 2.2f) continue;
        e.fall = .01f;
        if (!e.ours || flat(e.pos, at) > size * 1.4f) continue;
        e.sink = 1 + k % 3;                             // zerfetzt
        if (d < 45) fling(e.pos, 2);
    }
    for (int k = THEIRS; k < FOES; ++k) if (living(foe[k]) && !foe[k].ours && k != FALK_AT && flat(foe[k].pos, at) < size * 2) foe[k].health = 0;
    if (beach == BEACH) for (int k = 0; k < FOES; ++k) if (living(foe[k]) && foe[k].ours && k != MORENO && flat(foe[k].pos, at) < size * 1.2f) { mangle(foe[k], 1 + k % 3); fling(foe[k].pos, 3); }
}

// ------------------------------------------------------------------ was Kugeln und Granaten anrichten

void Game::spatter(Vec at) {
    const float ground = world.height(at.x, at.y);
    const bool wet = ground < -.05f;
    spurt[nextSpurt++ % SPURTS] = {{at.x, at.y, wet ? 0 : ground}, 0, wet};
}

void Game::pierce(Vec chest) {
    int k = -1;
    for (int i = 0; i < NESTS; ++i) if (nest[i].alive && (k < 0 || fabsf(nest[i].at.x - chest.x) < fabsf(nest[k].at.x - chest.x))) k = i;
    if (k < 0) return;
    const Vec muzzle = nest[k].at + Vec{0, -3.4f, 1.75f}, d = unit(chest - muzzle);
    nest[k].cool = .06f;
    const float down = d.z < -.02f ? fminf((chest.z - fmaxf(world.height(chest.x, chest.y), 0)) / -d.z, 26) : 12;
    const Vec end = chest + d * down;
    streak(muzzle, end, false);
    smoke(chest, d * -.6f + Vec{0, 0, .5f}, .45f, .34f, 0xff8a1a12);
    smoke(chest + d * .35f, d * 3.2f + Vec{0, 0, .4f}, .6f, .55f, 0xff74140e);      // hinten kommt sie wieder heraus
    spatter(end);
}

void Game::fling(Vec at, int count) {
    for (int k = 0; k < count; ++k) {
        const float a = random() * 6.28f, out = 1.6f + random() * 3.4f;
        chunk[nextChunk % CHUNKS] = {at + Vec{0, 0, .8f}, {cosf(a) * out, sinf(a) * out, 5.5f + random() * 4}, random() * 6.28f, 0, uint8_t(nextChunk % 3), false};
        ++nextChunk;
    }
    for (int k = 0; k < 4; ++k) smoke(at + Vec{0, 0, .6f + k * .3f}, {random() * 3 - 1.5f, random() * 3 - 1.5f, 2.4f + k}, .9f, .8f, k & 1 ? 0xff5a120c : 0xff7a1a12);
}

void Game::mangle(Soldier &f, int lost) {
    f.health = 0;
    f.lost = uint8_t(lost);
    f.fall = fmaxf(f.fall, .05f);
    f.down = 0;
}

// Trümmer, Kugeleinschläge und Ohrensausen
void Game::carnage(float dt) {
    for (Spurt &q : spurt) q.age += dt;
    for (Trail &q : trails) q.age += dt;
    if (sunk <= 0) deaf = fmaxf(deaf - dt * .28f, 0);
    if (sunk <= 0) tilt = approach(tilt, 0, dt * .9f);
    for (Chunk &q : chunk) if (q.age < 60) {
        q.age += dt;
        if (q.still) continue;
        q.vel.z -= 11 * dt;
        q.pos = q.pos + q.vel * dt;
        q.turn += 7 * dt;
        if (int(q.age * 14) != int((q.age - dt) * 14)) smoke(q.pos, q.vel * .15f, .5f, .22f, 0xff6a140e);
        const float floor = world.height(q.pos.x, q.pos.y);
        if (q.vel.z < 0 && q.pos.z < fmaxf(floor, 0) + .09f) { spatter(q.pos); q.still = true; q.pos.z = fmaxf(floor + .09f, -.05f); }
    }
    for (Soldier &f : foe) if (f.active && f.pain > 0) {        // die Verwundeten schreien, bis sie still werden
        f.pain = approach(f.pain, 0, dt * .055f);
        if (int(time * .45f) != int((time - dt) * .45f)) sound(AGONY2, f.pos, .7f * f.pain);
    }
}

// Die Rampe liegt, und das MG hält hinein: Reihe um Reihe fällt
void Game::massacre(float dt) {
    const float t = stageTime;
    auto due = [&](float when) { return t >= when && t - dt < when; };
    if (t > .5f && sunk <= 0) {                             // die Garbe in der offenen Kiste
        if ((spray -= dt) <= 0) {
            spray = .075f;
            const Vec at = heli.at({3.8f - random() * 7, random() * 2.4f - 1.2f, FLOOR + .3f + random() * 1.3f}), muzzle = nest[sweep++ & 1 ? 1 : 2].at + Vec{0, -3.4f, 1.75f};
            streak(muzzle, at, false);
            if (sweep % 3 == 0) smoke(at, {0, -.5f, .8f}, .3f, .22f, sweep % 2 ? 0xffc8b890 : 0xff8a2018);
            if (sweep % 5 == 0) spatter(boat[0].pos + Vec{(sweep & 1 ? 1 : -1) * (1.9f + random() * 2.4f), random() * 9 - 2});
            if (sweep % 7 == 0) sound(MGBURST, muzzle + (me.pos - muzzle) * .5f, 1);
            nest[1].cool = nest[2].cool = .06f;
        }
    }
    for (int k = 0; k < 14; ++k) {
        Soldier &f = foe[k];
        if (!f.active || !f.ride) continue;
        const bool row = k < MORENO, lieutenant = k == CALLAHAN;
        const float when = row ? .55f + k * .27f : lieutenant ? 2.95f : 3.3f + (k % 5) * .2f;
        if (!due(when)) continue;
        if (row || lieutenant) {
            f.health = 0;
            f.side = k % 3 == 1 ? -1 : 1;
            for (int n = 0; n < 2; ++n) pierce(f.pos + Vec{random() * .2f - .1f, 0, 1.05f + n * .3f});
            sound(k & 1 ? SCREAM : AGONY, f.pos, .9f);
            shake = fmaxf(shake, .22f);
            continue;
        }
        const float side = k & 1 ? -1 : 1;                 // die Hinteren stürzen sich über die Bordwand
        f.ride = false;
        f.rally = true;
        f.pos = grounded(boat[0].pos + Vec{side * 3.1f, 1.5f + (k % 3) * 1.6f});
        spatter(f.pos);
        sound(SPLASH, f.pos, .7f);
        f.aim = grounded(k == MORENO ? Vec{230.6f, 212.3f} : Vec{226.f + (k * 7 % 28), 134.f + k * 2});
        f.cool = 9;
    }
    if (due(2.95f)) shake = .45f;
    if (due(3.25f)) say(OUT);
    if (due(3.9f)) { Soldier &w = squad[WHITLOCK]; w.ride = false; w.pos = grounded({238.9f, 114.2f}); crumbs = 0; }
    if (due(4.05f)) sound(SHELL, me.pos, 1, false);
    if (due(THROWN)) {
        burst(boat[0].pos + Vec{-3.6f, .8f}, 1.7f);
        shake = 1;
        flare = .6f;
        deaf = .8f;
        sunk = .001f;
        cue = me.pos.z + me.eye;
    }
}

// Der Spieler geht über Bord und sinkt zwischen die Toten
void Game::overboard(const Input &in, float dt) {
    const float was = sunk;
    sunk += dt;
    auto due = [&](float when) { return sunk >= when && was < when; };
    aimed = 0;
    me.zoom = 0;
    me.crouched = false;
    me.hurt = fmaxf(me.hurt - dt, 0);
    const Vec from = BEACHED + Vec{.15f, -.9f};
    float yaw, pitch, lean, high;
    if (sunk < FLIGHT) {                                    // in hohem Bogen hinaus
        const float t = sunk / FLIGHT;
        const Vec p = mix(from, DEEP, t);
        me.pos.x = p.x; me.pos.y = p.y;
        high = mix(cue, -.3f, t * t) + 1.1f * sinf(t * PI);
        yaw = PI / 2 - .5f * t; pitch = -.75f * t; lean = 1.0f * t;
    } else {
        const float t = clamp((sunk - RISE) / (SURFACE - RISE), 0, 1), up = t * t * (3 - 2 * t);
        const Vec p = mix(DEEP, OUT_AT, up);
        me.pos.x = p.x + .15f * sinf(sunk * 1.1f); me.pos.y = p.y;
        high = mix(mix(-.3f, -2.05f, clamp((sunk - FLIGHT) * .8f, 0, 1)) + .06f * sinf(sunk * 1.7f), .62f, up);
        const float look = clamp((sunk - 1.25f) * .8f, 0, 1);
        yaw = mix(PI / 2 - .5f, PI / 2 + .12f * sinf(sunk * .8f), look);
        pitch = mix(-.75f, mix(.42f, .12f, up), look);
        lean = mix(1.0f + .1f * sinf(sunk * 2), .25f * sinf(sunk * 1.3f), look) * (1 - up);
    }
    me.eye = 1.62f;
    me.pos.z = high - me.eye;
    me.yaw = wrap(me.yaw + wrap(yaw - me.yaw) * clamp(dt * 5, 0, 1) - in.turn * 1.1f * dt - in.turnBy * .5f);
    me.pitch = clamp(me.pitch + (pitch - me.pitch) * clamp(dt * 5, 0, 1) + in.look * .8f * dt + in.lookBy * .4f, -1.2f, 1.2f);
    tilt = mix(tilt, lean, clamp(dt * 7, 0, 1));
    deaf = sunk > FLIGHT ? 1 : .6f;
    // Die aus den ersten Reihen treiben mit ihm hinunter
    static constexpr struct { Vec at; float sink, yaw, fall; } BODY[] = {{{243.2f, 109.4f}, .30f, .6f, .50f}, {{245.9f, 108.7f}, .42f, 2.6f, .62f}, {{244.5f, 111.4f}, .26f, 4.1f, .42f}, {{247.2f, 110.7f}, .34f, 5.3f, .7f}};
    if (due(FLIGHT)) {
        lineTime = 0;                                       // hier unten hört er niemanden
        sound(SPLASH, me.pos, 1, false);
        sound(BENEATH, me.pos, 1, false);
        spatter(DEEP);
        for (int k = 0; k < 4; ++k) { foe[k].aim = BODY[k].at; foe[k].pos = BODY[k].at + Vec{0, 0, -.5f}; foe[k].ride = true; foe[k].pain = k == 2 ? 1 : 0; foe[k].side = k & 1 ? -1 : 1; }
        for (int k = 0; k < 7; ++k) smoke(DEEP + Vec{random() * 1.6f - .8f, 1 + random() * 1.8f, -.4f - random()}, {0, .1f, .5f}, 1.1f, .5f, 0xffd8dcd8);
    }
    if (sunk > FLIGHT) for (int k = 0; k < 4; ++k) {
        Soldier &f = foe[k];
        f.fall = BODY[k].fall + .06f * sinf(sunk * 1.4f + k);
        f.yaw = BODY[k].yaw + sunk * .12f;
        f.pos = BODY[k].at + Vec{.12f * sinf(sunk + k), 0, -.55f - BODY[k].sink * (sunk - FLIGHT)};
        f.pos.z = fmaxf(f.pos.z, world.height(f.pos.x, f.pos.y) + .1f);
        if (int(sunk * 3 + k * .4f) != int(was * 3 + k * .4f)) smoke(f.pos + Vec{0, 0, .7f}, {.08f * sinf(k * 2.f), .05f, .10f}, 3.4f, .75f, k & 1 ? 0xff5c0f0a : 0xff741610);      // Blut zieht in Wolken
    }
    if (sunk > FLIGHT + .3f && sunk < SURFACE - .5f && int(sunk * 5.5f) != int(was * 5.5f)) {        // Kugeln ziehen Fäden aus Blasen
        const int n = nextTrail++;
        const bool hit = n % 4 == 2;
        const Soldier &f = foe[n / 4 % 4];
        const Vec a = hit ? f.pos + Vec{.25f, 1.9f, 1.9f} : Vec{241.6f + random() * 6, 109.2f + random() * 3, -.02f}, to = hit ? f.pos + Vec{0, 0, .75f} : a + Vec{random() * 1.2f - .6f, -1.9f - random(), -2.3f};
        const Vec top = a.z > -.02f && to.z < a.z ? mix(to, a, (to.z + .02f) / (to.z - a.z)) : a;
        trails[n % TRAILS] = {top, to + (to - top) * (hit ? .6f : 0), 0};
        sound(WHOOSH, me.pos + Vec{random() * 6 - 3, 3}, .8f, false);
        if (hit) for (int q = 0; q < 4; ++q) smoke(to + (to - top) * (.12f * q), {.15f * sinf(q * 2.f), -.35f - .1f * q, -.1f}, 2.6f, .5f + .16f * q, 0xff8a140c);
    }
    if (due(SURFACE)) {
        sunk = 0;
        me.pos = OUT_AT + Vec{0, 0, me.pos.z};
        me.grounded = true;
        me.fall = 0;
        sound(SPLASH, me.pos, 1, false);
        sound(HURT, me.pos, .8f, false);
        sound(RINGING, me.pos, .7f, false);
        for (int k = 0; k < 4; ++k) spatter(me.pos + Vec{random() * 3 - 1.5f, 1 + random() * 2});
        belt = 1;
        me.hurt = 0;
        // was die Flut an den Strand trägt, und wer noch läuft
        static constexpr Vec DRIFT[] = {{239.6f, 114.2f}, {245.8f, 114.6f}, {241.8f, 118.2f}, {247.4f, 118.8f}};
        for (int k = 0; k < 4; ++k) { foe[k].ride = false; foe[k].pos = DRIFT[k] - Vec{0, 0, .2f}; foe[k].fall = 1; foe[k].down = 3; }
        int row = 0;
        for (int k = CREW; k < GIS && row < 44; ++k) if (Extra &e = extra[k]; e.active && flat(e.pos, me.pos) > 45) {
            const bool dead = row++ % 5 < 3;
            const float wide = random();
            e.mode = 1;
            e.wait = 0;
            e.fall = 0;
            e.pos = grounded({(row & 1 ? 243.8f : 241.4f) + (row & 1 ? 1 : -1) * wide * wide * 34, dead ? 116.5f + random() * 9 : 117 + random() * 11});
            e.post = {e.pos.x + random() * 8 - 4, 138 + random() * 12};
            e.speed = 2.4f;
            if (dead) { e.fall = 3 + random() * 8; e.sink = random() < .3f ? 1 + row % 3 : 0; e.pos.z = fmaxf(e.pos.z, .02f); }
        }
        say(ASHORE);
    }
}

// ------------------------------------------------------------------ Hunde

void Game::release(Vec at, float yaw) {
    for (Dog &d : dog) if (!d.active || (d.health <= 0 && d.fall > 4)) {
        d = Dog{};
        d.active = true;
        d.pos = grounded(at);
        d.yaw = yaw;
        d.health = 60;
        d.wait = .5f + random() * .6f;
        d.phase = random();
        d.side = random() < .5f ? -1 : 1;
        sound(HOUND, d.pos, 1);
        return;
    }
}

Dog *Game::dogHit(Vec o, Vec dir, float &hit, float slack) {
    Dog *found = nullptr;
    for (Dog &d : dog) if (d.active && d.health > 0) for (int k = -1; k < 2; ++k) {
        const Vec c = d.pos + heading(d.yaw) * (k * .3f) + Vec{0, 0, .5f + d.leap * .3f + (k > 0) * .12f};
        const float along = dot(c - o, dir);
        if (along > 0 && along < hit + .2f && length(c - o - dir * along) < .27f + slack) { hit = along; found = &d; }
    }
    return found;
}

void Game::dogs(float dt) {
    for (Dog &d : dog) if (d.active) {
        d.pos.z = mix(d.pos.z, world.height(d.pos.x, d.pos.y), clamp(dt * 14, 0, 1));
        if (d.health <= 0) {
            if (d.fall <= 0) sound(YELP, d.pos, 1);
            d.fall += dt;
            d.leap = approach(d.leap, 0, dt * 4);
            if (d.speed > 0) {                              // überschlägt sich im Lauf
                Vec next = d.pos + heading(d.yaw) * (d.speed * dt);
                if (world.passable(d.pos, next)) { d.pos.x = next.x; d.pos.y = next.y; }
                d.speed = approach(d.speed, 0, dt * 16);
            }
            if (d.fall > 30 && flat(d.pos, me.pos) > 20) d.active = false;
            continue;
        }
        const float gap = flat(d.pos, me.pos);
        d.cool = fmaxf(d.cool - dt, 0);
        // wer ihn vor die Flinte bekommt, schießt
        for (Soldier &f : foe) if (living(f) && f.ours && f.fight && flat(f.pos, d.pos) < 12 && random() < dt * .16f) { d.health -= 40; f.flash = .06f; sound(GARANDSHOT, f.pos, .7f); streak(f.pos + Vec{0, 0, 1.4f}, d.pos + Vec{0, 0, .5f}, true); }
        if ((d.wait -= dt) > 0) { d.yaw = wrap(d.yaw + clamp(wrap(angle(d.pos, me.pos) - d.yaw), -4 * dt, 4 * dt)); continue; }
        if (int(time * 1.3f + d.side) != int((time - dt) * 1.3f + d.side) && gap > 3) sound(random() < .6f ? HOUND : GNARL, d.pos, .9f);
        // am Sprung hängt der Biss
        if (d.leap > 0 || (gap < 2.3f && d.cool <= 0)) {
            const float before = d.leap;
            if (before <= 0) sound(GNARL, d.pos, 1);
            d.leap += dt * 2.6f;
            if (before < .45f && d.leap >= .45f && gap < 1.9f && fabsf(me.pos.z - d.pos.z) < 1.4f) { hurt(15); shake = fmaxf(shake, .6f); tilt = .22f * d.side; }
            if (d.leap >= 1) { d.leap = 0; d.cool = .9f + random() * .5f; d.side = -d.side; }
        }
        Vec to = me.pos;
        if (d.cool > .35f && gap < 5) to = me.pos + heading(angle(me.pos, d.pos) + d.side * .9f) * 3.2f;      // setzt zurück und kreist
        else if (gap > 2 && !clear(d.pos + Vec{0, 0, .7f}, me.pos + Vec{0, 0, .7f})) {                       // um die Ecken des Grabens
            float best = 1e9f;
            auto node = [&](Vec p) {
                const float a = flat(d.pos, p), b = flat(p, me.pos);
                if (a > 1.2f && a + b * 1.05f < best && clear(d.pos + Vec{0, 0, .7f}, grounded(p) + Vec{0, 0, .7f})) { best = a + b * 1.05f; to = p; }
            };
            for (const Vec &p : TRENCH) node(p);
            for (const Vec &p : SIDE) node(p);
            for (int k = 4; k < PATHS; ++k) node(PATH[k]);
        }
        const float want = gap < 1.1f && d.leap <= 0 ? 0 : d.leap > 0 ? 6 : 8.2f;
        d.speed = approach(d.speed, want, dt * 16);
        d.yaw = wrap(d.yaw + clamp(wrap(angle(d.pos, to) - d.yaw), -7 * dt, 7 * dt));
        if (gap > .9f || d.cool > .35f) {
            Vec next = d.pos + heading(d.yaw) * (d.speed * dt);
            world.push(next, .3f);
            const Vec was = d.pos;
            if (world.passable(d.pos, next)) { d.pos.x = next.x; d.pos.y = next.y; }
            else if (Vec a{next.x, d.pos.y}; world.passable(d.pos, a)) d.pos.x = a.x;
            else if (Vec b{d.pos.x, next.y}; world.passable(d.pos, b)) d.pos.y = b.y;
            d.stuck = flat(was, d.pos) < d.speed * dt * .3f ? d.stuck + dt : 0;
            if (d.stuck > 6) d.health = 0;
        }
        d.phase += d.speed * dt / 2.1f;
        d.phase -= floorf(d.phase);
    }
}

// ------------------------------------------------------------------ Soldaten beider Seiten

void Game::rifleman(Soldier &f, int, float dt) {
    f.flash = fmaxf(f.flash - dt, 0);
    f.warn = fmaxf(f.warn - dt * 3, 0);
    if (f.ride) {
        if (f.health <= 0 && sunk <= 0) f.fall = fminf(f.fall + dt * 2.6f, 1);
        return;
    }
    const float bed = world.height(f.pos.x, f.pos.y);
    f.pos.z = mix(f.pos.z, f.health <= 0 ? fmaxf(bed, -.08f) : fmaxf(bed, -1.2f), clamp(dt * 16, 0, 1));      // Tote treiben
    if (f.health <= 0) {
        f.fall = fminf(f.fall + dt * 2.2f, 1);
        f.ready = approach(f.ready, 0, dt * 3);
        f.speed = 0;
        if ((f.down += dt) > 40 && flat(f.pos, me.pos) > 25) f.active = false;
        return;
    }
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    const Vec o = f.pos + Vec{0, 0, 1.42f};
    if ((f.rethink -= dt) <= 0) {                       // Ziel suchen: der nächste Sichtbare, den Spieler etwas lieber
        f.rethink = .45f + random() * .4f;
        f.mark = -1;
        float best = f.ours ? 58 : 66;
        if (!f.fight) best = 0;
        if (!f.ours) {
            const float d = flat(f.pos, me.pos) * .8f;
            if (d < best && me.health > 0 && clear(o, me.pos + Vec{0, 0, me.eye - .15f})) { best = d; f.mark = PLAYER; }
            const float m = flat(f.pos, squad[WHITLOCK].pos);
            if (m < best && clear(o, squad[WHITLOCK].pos + Vec{0, 0, 1.2f})) { best = m; f.mark = MATE; }
        }
        for (int k = 0; k < FOES; ++k) {
            const Soldier &q = foe[k];
            if (!living(q) || q.ours == f.ours) continue;
            const float d = flat(f.pos, q.pos);
            if (d < best && clear(o, q.pos + Vec{0, 0, 1.3f - q.crouch * .4f})) { best = d; f.mark = int8_t(k); }
        }
    }
    Vec at;
    const bool aimed_ = foeAt(f.mark, at);
    const float left = flat(f.pos, f.aim);
    if (left > (f.speed > .2f ? .5f : 1.3f) && f.stuck < 1.2f) {
        const Vec was = f.pos;
        march(f, f.aim, f.lost ? 1.1f : f.rally ? beach == BEACH ? 6.6f : 5.6f : aimed_ && left < 6 ? 2.6f : 4.2f, dt);
        f.stuck = f.speed > 1 && flat(was, f.pos) < f.speed * dt * .25f ? f.stuck + dt : fmaxf(f.stuck - dt, 0);
        f.ready = approach(f.ready, 0, dt * 4);
        f.crouch = approach(f.crouch, 0, dt * 4);
        face(angle(f.pos, f.aim), 8);
        return;
    }
    if (left > 3) f.stuck = fmaxf(f.stuck - dt * .3f, 0);
    f.speed = approach(f.speed, 0, dt * 14);
    f.cool -= dt;
    // hinter Deckung taucht er zwischen den Schüssen ab
    f.crouch = approach(f.crouch, f.guard > .5f && (!aimed_ || f.cool > .7f) ? 1 : f.side > 0 ? .8f : 0, dt * 4);
    if (!aimed_) { f.ready = approach(f.ready, .3f, dt * 2); face(f.watch, 3); f.pitch = approach(f.pitch, 0, dt * 2); return; }
    const Vec to = at + Vec{0, 0, 1.1f} - o;
    const float d = length(to);
    face(atan2f(to.y, to.x), 6);
    f.pitch = approach(f.pitch, clamp(atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)), -.7f, .7f), dt * 3);
    f.ready = approach(f.ready, 1, dt * 3);
    if (f.ready < 1 || f.cool > 0 || fabsf(wrap(atan2f(to.y, to.x) - f.yaw)) > .2f) return;
    f.cool = f.ours ? .6f + random() * 1.1f : 1.5f + random() * 1.7f;
    f.flash = .06f;
    sound(f.ours ? GARANDSHOT : KARSHOT, f.pos, .7f);
    const Vec dir = to * (1 / d), miss{random() * 2 - 1, random() * 2 - 1, random() * 1.2f - .4f};
    if (random() < .5f) streak(o + dir * .9f, at + Vec{0, 0, 1.1f} + miss * 1.2f + dir * 10, f.ours);
    if (f.mark == PLAYER) {
        const bool moving = noise > 20;
        const float chance = clamp(.52f - d * .008f, .12f, .46f) * (me.crouched ? .6f : 1) * (moving ? .6f : 1) * (stageTime < 2 ? 0 : 1);
        if (random() < chance && clear(o, eye() - Vec{0, 0, .15f})) hurt(12);
    } else if (f.mark >= 0 && f.mark < FOES && random() < (f.ours ? .26f : .22f)) {
        Soldier &q = foe[f.mark];
        q.health -= f.mark == FALK_AT ? 6 : 45;
        if (f.mark == MORENO) q.health = fmaxf(q.health, 60);
        smoke(q.pos + Vec{0, 0, 1.2f}, {0, 0, .4f}, .35f, .3f, 0xff8a2418);
        if (q.health <= 0) q.side = dot(dir, heading(q.yaw)) < 0 ? 1 : -1;
    }
}

// Moreno und die Kameraden folgen dem Weg des Spielers
void Game::squad6(float dt) {
    if (!wakeCount || flat(wakes[wakeCount - 1], me.pos) > 1.7f) {
        if (wakeCount == WAKES) { for (int k = 1; k < WAKES; ++k) wakes[k - 1] = wakes[k]; --wakeCount; }
        wakes[wakeCount++] = me.pos;
    }
    if (beach >= GAP && beach != FUSE && beach != HOLD) for (int k = 0, rank = 0; k <= MORENO; ++k) {
        Soldier &f = foe[k];
        if (!living(f) || !f.ours) continue;
        const int at = wakeCount - 3 - rank++ * 2;
        if (at < 0) continue;
        f.aim = wakes[at];
        f.watch = me.yaw;
        f.rally = true;
        if ((flat(f.pos, me.pos) > 34 && wakeCount == WAKES) || f.stuck > 1.1f) {       // hängt fest: hinter dem Spieler wieder einreihen
            const Vec p = wakes[at > 0 ? at - 1 : at];
            const float a = angle(me.pos, p);
            if (fabsf(wrap(a - me.yaw)) > 1.1f || flat(p, me.pos) > 30) { f.pos = p; f.stuck = 0; f.speed = 0; }
        }
    }
    foe[MORENO].health = fmaxf(foe[MORENO].health, foe[MORENO].active ? 90 : 0);
    for (int k = 0; k < FOES; ++k) if (foe[k].active) rifleman(foe[k], k, dt);
    // Leute im Weg schieben sich auseinander
    for (int k = 0; k < FOES; ++k) if (living(foe[k]) && !foe[k].ride) for (int q = 0; q < k; ++q) if (living(foe[q]) && !foe[q].ride) {
        const float g = flat(foe[k].pos, foe[q].pos);
        if (g > .01f && g < .9f) { const Vec d = (foe[k].pos - foe[q].pos) * (dt / g); foe[k].pos.x += d.x; foe[k].pos.y += d.y; foe[q].pos.x -= d.x; foe[q].pos.y -= d.y; }
    }
}

void Game::comrade6(const Input &in, float dt) {
    Soldier &w = squad[WHITLOCK];
    if (w.ride) return;
    if (sunk > 0) { w.speed = 0; w.pos = grounded({238.9f, 114.2f}); w.pos.z = fmaxf(w.pos.z, -1); w.yaw = angle(w.pos, me.pos); return; }
    w.fight = me.armed && beach >= GAP;
    const float gap = flat(w.pos, me.pos);
    if (me.gunner) w.aim = grounded(MG + Vec{-3.4f, -.6f});
    else w.aim = w.pos;
    w.guard = 1;
    w.watch = me.gunner ? 2.1f : me.yaw;
    if (w.fight && (me.gunner || gap < 14)) {
        w.health = 60;
        rifleman(w, -2, dt);
        Vec at;
        if (me.gunner || foeAt(w.mark, at)) return;
    } else { w.flash = fmaxf(w.flash - dt, 0); w.ready = approach(w.ready, 0, dt * 3); }
    w.crouch = approach(w.crouch, in.crouch || (beach == BEACH && w.speed < .3f) ? 1 : 0, dt * 4);
    float want = gap > (w.speed > .1f ? 1.9f : 3.2f) ? gap > 7 ? 7.2f : gap > 4 ? 5 : 2.8f : 0;
    if (in.crouch && gap < 6) want = fminf(want, 2.2f);
    follow(w, in, want, gap, false, dt);
}

// ------------------------------------------------------------------ Boote und Masse

void Game::boats(float dt) {
    for (int b = 0; b < BOATS; ++b) {
        Boat &q = boat[b];
        const float sway = time * .9f + b * 2.1f;
        if (q.sink > 0) {                               // getroffen: brennt und sinkt
            q.sink += dt;
            q.pos.z = -fminf(q.sink * .07f, 1.5f);
            if (int(q.sink * 3) != int((q.sink - dt) * 3) && q.sink < 60) smoke(q.pos + Vec{0, 0, 1.4f}, {.5f, .2f, 2.2f}, 4, 1.6f, 0xff1c1a1a);
            continue;
        }
        if (q.start > 0) { q.start -= dt; continue; }
        if (q.state == 0) {
            const float stop = q.clock, left = stop - q.pos.y;      // clock: hier läuft es auf
            q.pos.y += fminf(fminf(BOAT_SPEED, 1.2f + left * .9f) * dt, left);
            q.pos.z = sinf(sway) * .10f;
            if (q.doomed && q.pos.y > 14) {
                q.sink = .01f;
                explode(q.pos + Vec{0, 0, 1}, 3.4f);
                burst(q.pos + Vec{2, 1}, 2);
                for (int k = 0; k < CREW; ++k) extra[b * CREW + k].active = false;
                continue;
            }
            if (left < .05f) { q.state = 1; q.clock = 0; q.out = 0; if (b) sound(RAMPFALL, q.pos, .7f); }
        } else if (q.state == 1) {
            q.clock += dt;
            q.pos.z = mix(q.pos.z, 0, clamp(dt * 3, 0, 1));
            q.ramp = fminf(q.ramp + dt * 2.2f, 1);
            if (b && q.clock > .7f + q.out * .28f && q.out < CREW) {
                Extra &e = extra[b * CREW + q.out++];
                if (e.active && e.mode == 0) {
                    e.mode = 1;
                    e.pos = grounded(q.pos + Vec{(q.out & 1) * 1.2f - .6f, 6.2f});
                    e.post = {e.pos.x + (random() - .5f) * 16, 132 + random() * 14};
                    e.speed = 2.4f;
                    if (q.out < 9 ? random() < .62f : random() < .2f) { e.fall = .01f; if (flat(e.pos, me.pos) < 60 && sunk <= 0) pierce(e.pos + Vec{0, 0, 1.2f}); }     // die Garbe steht vor der Rampe
                }
            }
            if (b && q.clock > 14 + b % 4 * 3) { q.state = 2; }
        } else {
            q.ramp = approach(q.ramp, 0, dt * .8f);
            q.pos.y -= 3.4f * dt;
            q.pos.z = sinf(sway) * .10f;
            if (q.pos.y < -40) {                        // die nächste Welle
                q.state = 0;
                q.clock = 101 + (b * 7 % 5);
                q.start = 4 + random() * 10;
                for (int k = 0; k < CREW; ++k) {
                    Extra &e = extra[b * CREW + k];
                    if (e.active && (e.fall <= 0 || flat(e.pos, me.pos) < 60)) continue;
                    e = Extra{};
                    e.ours = e.active = true;
                    e.phase = random();
                }
            }
        }
    }
    // Leute an Bord
    for (int b = 1; b < BOATS; ++b) for (int k = 0; k < CREW; ++k) {
        Extra &e = extra[b * CREW + k];
        if (e.active && e.mode == 0) e.pos = boat[b].pos + Vec{(k % 3 - 1) * .75f, 4.4f - (k / 3) * .92f, FLOOR};
    }
    if (beach == BOAT || beach == LANDING) {
        heli.pos = boat[0].pos;
        heli.yaw = PI / 2;
        const float calm = beach == BOAT ? 1 : 0;
        heli.pitch = mix(heli.pitch, calm * (.035f * sinf(time * 1.3f) + .02f * sinf(time * 2.1f)), clamp(dt * 4, 0, 1));
        heli.roll = mix(heli.roll, calm * .04f * sinf(time * .8f), clamp(dt * 4, 0, 1));
        heli.turn();
    }
}

void Game::ashore(float dt) {
    int guns = 0;
    for (const Nest &q : nest) guns += q.alive;
    const float risk = (firing() ? .012f : .002f) * guns;
    for (int k = 0; k < GIS; ++k) {
        Extra &e = extra[k];
        if (!e.active || e.mode == 0) continue;
        if (e.fall > 0) { e.fall += dt; e.speed = 0; e.pos.z = fmaxf(e.pos.z, .02f); continue; }
        if ((e.wait -= dt) > 0) { e.speed = approach(e.speed, 0, dt * 12); continue; }
        const float left = flat(e.pos, e.post);
        if (e.mode == 2) e.mode = 1;
        if (left < .5f) {
            if (e.mode == 3 && breach <= 0) { e.speed = 0; e.wait = 1 + random(); continue; }
            if (e.pos.y > 209) {                        // an der Mauer; ist der Draht offen, geht es weiter
                if (breach <= 0 || guns > 3) { e.mode = 3; e.wait = 1; e.speed = 0; continue; }
                e.mode = 4;
                int at = 0;
                while (at + 1 < PATHS && PATH[at].y < e.pos.y + .5f) ++at;
                if (fabsf(e.pos.x - PATH[0].x) > 2.5f && e.pos.y < 216) { e.post = grounded({PATH[0].x + (e.pos.x < 240 ? -1.f : 1.f), 211.6f}); if (left < .5f && fabsf(e.pos.x - e.post.x) < 1) at = 1; else continue; }
                if (at + 1 >= PATHS) {                  // oben verteilt er sich auf der Ebene
                    if (e.pos.y > 316) { e.mode = 5; e.wait = 1000; continue; }
                    e.post = {236 + random() * 60, 290 + random() * 9};
                    e.mode = 5;
                    continue;
                }
                e.post = PATH[at] + Vec{random() * 1.4f - .7f, 0};
                continue;
            }
            // liegen bleiben, dann der nächste Sprung
            e.mode = 2;
            e.wait = .8f + random() * 3;
            const float y = fminf(e.pos.y + 9 + random() * 15, 212.3f);
            float x = clamp(e.pos.x + (random() - .5f) * 12, 118, 362);
            if (y > 211 && fabsf(x - 236) < 15 && beach <= BLOW) x = x < 236 ? x - 15 : x + 15;       // vor der Bresche bleibt Platz
            e.post = {x, y};
            continue;
        }
        const float wade = clamp(-e.pos.z / 1.2f, 0, 1);
        e.speed = approach(e.speed, (4.3f + (k * 13 % 10) * .11f) * (1 - .55f * wade), dt * 9);
        const Vec d = (e.post - e.pos) * (1 / left);
        e.pos.x += d.x * fminf(e.speed * dt, left);
        e.pos.y += d.y * fminf(e.speed * dt, left);
        e.pos.z = world.land(e.pos.x, e.pos.y);
        e.phase += e.speed * dt / 2.4f;
        e.phase -= floorf(e.phase);
        if (e.pos.y > 118 && e.pos.y < 211 && random() < risk * dt * (flat(e.pos, me.pos) < 14 ? 1.6f : 1)) {
            e.fall = .01f;
            if (flat(e.pos, me.pos) < 60) pierce(e.pos + Vec{0, 0, 1.15f});
            if (random() < .3f && flat(e.pos, me.pos) < 50) sound(random() < .5f ? AGONY : SCREAM, e.pos, .5f);
        }
    }
}

// Der Gegenangriff: Sprünge über das Feld, dann Feuer aus kurzer Entfernung
void Game::grenadiers(float dt) {
    for (int k = GIS; k < GIS + GRENADIERS; ++k) {
        Extra &e = extra[k];
        if (!e.active) continue;
        if (e.fall > 0) { e.fall += dt; e.speed = 0; continue; }
        if ((e.wait -= dt) > 0) {
            e.speed = approach(e.speed, 0, dt * 12);
            if (e.mode == 3 && e.wait < .1f) {          // schießt aus der letzten Deckung
                e.wait = 1.2f + random() * 2.4f;
                const Vec o = e.pos + Vec{0, 0, 1.1f};
                sound(KARSHOT, e.pos, .5f);
                e.sink = .07f;
                const Vec to = me.pos + Vec{random() * 3 - 1.5f, random() * 2 - 1, 1 + random()};
                streak(o, to, false);
                if (random() < .10f && beach == HOLD) hurt(9);
            }
            e.sink = fmaxf(e.sink - dt, 0);             // Mündungsfeuer
            continue;
        }
        const float left = flat(e.pos, e.post);
        if (left < .5f) {
            if (e.pos.y < 360) { e.mode = 3; e.wait = .5f + random(); continue; }
            e.mode = 2;
            e.wait = .3f + random() * 1.5f;
            const float y = fmaxf(e.pos.y - 9 - random() * 12, 352 + (k * 7 % 8));
            e.post = {clamp(e.pos.x + (MG.x - e.pos.x) * .16f + (random() - .5f) * 10, 176, 256), y};
            continue;
        }
        e.mode = 1;
        e.speed = approach(e.speed, 4.6f + (k * 13 % 10) * .1f, dt * 9);
        const Vec d = (e.post - e.pos) * (1 / left);
        e.pos.x += d.x * fminf(e.speed * dt, left);
        e.pos.y += d.y * fminf(e.speed * dt, left);
        e.pos.z = world.land(e.pos.x, e.pos.y);
        e.phase += e.speed * dt / 2.4f;
        e.phase -= floorf(e.phase);
    }
}

// ------------------------------------------------------------------ Feuer vom Hang

void Game::nests(float dt) {
    if (beach >= BATTERY || beach == BOAT || (beach == LANDING && (stageTime < THROWN || sunk > 0))) { aimed = 0; if (beach >= BATTERY) return; }
    const float was = belt;
    for (Nest &q : nest) q.cool = fmaxf(q.cool - dt, 0);
    belt += dt;
    if (belt >= 10) belt = 0;
    if (beach == BEACH && was < 6.5f && belt >= 6.5f && lineTime < 3) say(BELT);
    if (!firing()) { aimed = fmaxf(aimed - dt * 1.5f, 0); return; }
    if ((spray -= dt) > 0) return;
    spray += .085f;
    if (spray < 0) spray = 0;
    // reihum feuert je ein Nest einen Schuss
    int k = sweep++ % NESTS;
    if (!nest[k].alive) return;
    Nest &q = nest[k];
    const Vec muzzle = q.at + Vec{0, -3.4f, 1.75f};
    int near = -1;
    for (int i = 0; i < NESTS; ++i) if (nest[i].alive && (near < 0 || fabsf(nest[i].at.x - me.pos.x) < fabsf(nest[near].at.x - me.pos.x))) near = i;
    const bool open = beach >= LANDING && beach <= BLOW && me.pos.y < 217;
    Vec to;
    if (k == near && open) {
        const bool seen = exposed(muzzle);
        const float step = .085f * NESTS;
        const float rise = (me.pos.z < -.6f ? .22f : me.crouched ? .34f : .60f) * (beach == LANDING ? .7f : 1);
        aimed = clamp(aimed + (seen ? rise : -1.4f) * step, 0, 1.25f);
        const float off = seen ? (1.15f - fminf(aimed, 1.1f)) * 6 : 1.2f;
        to = me.pos + Vec{(random() - .5f) * off * 1.4f, (random() - .3f) * -off, seen && aimed > .9f ? .9f : .05f};
        if (seen && aimed > .75f) once(20, DOWN);
        if (seen && aimed >= 1) {
            hurt(13);
            aimed = .72f;
        }
    } else {                                            // Streufeuer auf die Laufenden
        const Extra &e = extra[CREW + int(random() * (GIS - CREW))];
        to = e.active && e.mode && e.pos.y < 212 ? e.pos + Vec{random() * 3 - 1.5f, -random() * 3} : Vec{q.at.x + (random() - .5f) * 70, 124 + random() * 70};
    }
    const Vec d = to - muzzle;
    const float l = length(d), hit = world.trace(muzzle, d * (1 / l), l + 6);
    const Vec at = muzzle + d * (hit / l);
    q.yaw = atan2f(d.y, d.x);
    q.cool = .06f;
    streak(muzzle, at, false);
    if (flat(at, me.pos) < 75) { spatter(at); spatter(at + Vec{random() - .5f, -1.4f - random()}); }
    if (sweep % 6 == 0) sound(MGBURST, q.at + (me.pos - q.at) * .35f, .8f);
}

void Game::mortars(float dt) {
    const bool on = beach == BEACH || beach == WALL || beach == BLOW || beach == GAP || beach == LANDING;
    if (on && sunk <= 0 && (beach != LANDING || stageTime > THROWN) && (points -= dt) <= 0) {
        points = beach == BEACH ? 4.2f + random() * 3 : 5 + random() * 4;
        for (Shell &q : mortar) if (q.fuse < 0) {
            const float a = random() * 6.28f, d = beach == BEACH ? 3.5f + random() * 9 : 9 + random() * 16;
            q.at = me.pos + heading(a) * d;
            if (beach == GAP) q.at.y = fminf(q.at.y, 206);
            q.at = grounded({clamp(q.at.x, 120, 360), clamp(q.at.y, 100, 209)});
            q.fuse = 1.7f;
            sound(SHELL, q.at, .9f);
            if (d < 7) once(21, MORTAR);
            break;
        }
    }
    for (Shell &q : mortar) if (q.fuse >= 0 && (q.fuse -= dt) < 0) burst(q.at, 1.8f);
    if (beach <= BATTERY && int(time * .8f) != int((time - dt) * .8f)) {        // ferne Einschläge im Wasser und auf dem Strand
        const float side = random() < .5f ? -1 : 1;
        burst({me.pos.x + side * (24 + random() * 70), beach == BOAT ? me.pos.y + 6 + random() * 60 : 60 + random() * 110}, 1.5f + random());
    }
    for (Fount &q : fount) q.age += dt;
}

// ------------------------------------------------------------------ das erbeutete MG

void Game::turret(const Input &in, float dt) {
    me.zoom = approach(me.zoom, in.aim ? 1 : 0, dt * 6);
    const float rate = mix(1.7f, .8f, me.zoom);
    me.yaw = GUNNER_YAW + clamp(wrap(me.yaw - GUNNER_YAW - in.turn * rate * dt - in.turnBy * rate / 2.6f), -1.05f, 1.05f);
    me.pitch = clamp(me.pitch + in.look * rate * .5f * dt + in.lookBy * rate / 2.6f, -.35f, .3f);
    me.sway = mix(me.sway, clamp(in.turn + in.turnBy * 8, -1, 1), clamp(dt * 8, 0, 1));
    me.pos = grounded(MG + Vec{0, -.6f});
    me.eye = approach(me.eye, 1.35f, dt * 4);
    me.crouched = false;
    me.kick = fmaxf(me.kick - dt * 9, 0);
    me.flash = fmaxf(me.flash - dt, 0);
    me.hurt = fmaxf(me.hurt - dt * 1.4f, 0);
    me.cool -= dt;
    if (me.hurt <= 0 && me.health < 80) me.health += 7 * dt;
    heat = fmaxf(heat - dt * .14f, 0);
    if (heat >= .99f && me.reload <= 0) { me.reload = 2.4f; sound(BOLTS, me.pos, .4f, false); }
    me.reload = fmaxf(me.reload - dt, 0);
    if (!in.fire || me.cool > 0 || me.reload > 0) return;
    me.cool = .066f;
    me.kick = 1;
    me.flash = .045f;
    heat = fminf(heat + .0125f, 1);
    if (shots++ % 6 == 0) sound(MGBURST, me.pos, .9f, false);
    const Vec o = eye(), right{sinf(me.yaw), -cosf(me.yaw), 0};
    const Vec dir = unit(forward() + right * ((random() - .5f) * .016f) + Vec{0, 0, (random() - .5f) * .012f});
    float hit = world.trace(o + dir * 1.8f, dir, 150) + 1.8f;
    Soldier *man = nullptr;
    Extra *far = nullptr;
    for (int k = THEIRS; k < FOES; ++k) if (living(foe[k]) && !foe[k].ours) {
        const Vec c = foe[k].pos + Vec{0, 0, 1 - foe[k].crouch * .4f};
        const float along = dot(c - o, dir);
        if (along > 0 && along < hit + 1 && length(c - o - dir * along) < .5f + along * .006f) { hit = along; man = &foe[k]; }
    }
    for (int k = GIS; k < GIS + GRENADIERS; ++k) {
        Extra &e = extra[k];
        if (!e.active || e.fall > 0) continue;
        const Vec c = e.pos + Vec{0, 0, e.mode == 2 ? .35f : .95f};
        const float along = dot(c - o, dir);
        if (along > 0 && along < hit + 1.5f && length(c - o - dir * along) < .5f + along * .007f) { hit = along; far = &e; man = nullptr; }
    }
    Dog *beast = dogHit(o, dir, hit, .15f);
    if (beast) { beast->health -= 45; man = nullptr; far = nullptr; }
    const Vec at = o + dir * hit;
    if (shots % 2) streak(o + dir * 2.4f - Vec{0, 0, .2f}, at, true);
    if (beast) smoke(at, {0, 0, .5f}, .4f, .35f, 0xff8a2418);
    else if (far) { far->fall = .01f; ++foesDown; smoke(at, {0, 0, .5f}, .4f, .4f, 0xff8a2418); }
    else if (man) { man->health -= 60; if (man->health <= 0) ++foesDown; smoke(at, {0, 0, .5f}, .4f, .4f, 0xff8a2418); }
    else if (hit < 149) smoke(at, {0, 0, 1.8f}, .6f, .6f, 0xff8a7858);
}

// ------------------------------------------------------------------ Ablauf

void Game::beginShore(Stage s) {
    travel(DDAY);
    stage = night::OVER;
    vale = valley::NONE;
    lake = ice::NONE;
    town = city::NONE;
    field = war::NONE;
    chapter = 6;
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
    for (Rider &r : rider) r = Rider{};
    for (Extra &e : extra) e = Extra{};
    for (Hail &h : hail) h = Hail{};
    for (Spark &q : spark) q = Spark{};
    for (Stone &q : stone) q = Stone{};
    for (war::Company &q : company) q = war::Company{};
    for (war::Bank &q : bank) q = war::Bank{};
    for (Boat &q : boat) q = Boat{};
    for (Fount &q : fount) q = Fount{};
    for (Shell &q : mortar) q = Shell{};
    for (Spurt &q : spurt) q = Spurt{};
    for (Trail &q : trails) q = Trail{};
    for (Chunk &q : chunk) q = Chunk{};
    for (Dog &q : dog) q = Dog{};
    sunk = tilt = deaf = cue = 0;
    nextSpurt = nextTrail = nextChunk = 0;
    for (bool &m : mined) m = false;
    for (bool &a : alarm) a = false;
    heli = Heli{};
    fires = nextBlast = nextTracer = nextShaft = nextBank = crumbs = felled = parried = breaks = phase = wave = wakeCount = nextFount = sweep = 0;
    shake = flare = heat = white = tearSize = shield = cracks = ruin = gunLoad = belt = aimed = spray = breach = 0;
    fuse = -1;
    points = 5;
    charging = carrying = false;
    world.lid = {};
    black = 1;
    if (s == BOAT) saidLines = 0;
    static constexpr float at[NESTS] = {140, 205, 286, 348};
    for (int k = 0; k < NESTS; ++k) nest[k] = {grounded({at[k], k == 1 ? 287.f : k == 2 ? 289.f : 288.f}), -PI / 2, 0, s < BATTERY};
    if (s >= GAP) { breach = 30; --world.blockCount; }
    if (s >= HOLD) ruin = 30;

    // elf Boote nebeneinander; das des Spielers in der Mitte
    for (int b = 0; b < BOATS; ++b) {
        const int lane = (b + 1) / 2 * (b & 1 ? 1 : -1);
        Boat &q = boat[b];
        q.yaw = PI / 2;
        q.pos = {BEACHED.x + lane * 22.f + (b ? (b * 5 % 7) - 3.f : 0), SEA_START.y - (b * 11 % 26)};
        q.clock = b ? 100 + (b * 7 % 6) : BEACHED.y;
        q.doomed = b == 3 && s == BOAT;
        for (int k = 0; k < CREW && b; ++k) { Extra &e = extra[b * CREW + k]; e.ours = e.active = true; e.phase = random(); }
        if (s > BOAT) q.pos.y = q.clock - (b ? 6 + b * 3 : 0);
    }
    if (s > LANDING) {                                  // der Strand ist schon voll
        boat[0].state = 1;
        boat[0].ramp = 1;
        for (int k = CREW; k < GIS; ++k) {
            Extra &e = extra[k];
            const float x = 122 + random() * 236;
            const bool dead = random() < .36f, wall = random() < (s >= WALL ? .6f : .25f);
            e.mode = 1;
            e.pos = e.post = grounded({x, wall && !dead ? 210.6f + random() * 1.8f : 122 + random() * 84});
            if (dead) e.fall = 20;
            if (fabsf(e.pos.x - 236) < 15 && e.pos.y > 206 && !dead) e.active = false;
        }
        for (int b = 1; b < BOATS; ++b) boat[b].state = 2, boat[b].pos.y = 60 - b * 6;
    }

    me = Player{};
    static constexpr Vec from[] = {{}, {}, {240, 102.6f}, {238.4f, 116.5f}, {236, 212.5f}, {}, {240, 219}, {261.25f, 304.5f}, {268, 306.25f}, {259, 326.25f}, {}, {212.6f, 333.6f}, {212.6f, 333.6f}, {}};
    me.pos = grounded(from[s]);
    if (s == LANDING) { me.pos = BEACHED + Vec{.15f, -.9f, FLOOR}; }
    me.yaw = s == BATTERY ? PI : PI / 2;
    if (s > BOAT) { me.armed = true; me.arm = s >= TRENCHES_ ? THOMPSON : GARAND; me.clip = ARMS[me.arm].clip; me.spare = me.arm == THOMPSON ? 150 : 72; }
    Soldier &w = squad[WHITLOCK];
    w.active = w.ours = true;
    w.kind = Soldier::RIFLEMAN;
    w.pos = w.aim = grounded(me.pos + Vec{1.2f, -1.4f});
    w.yaw = me.yaw;
    if (s <= LANDING) {
        w.ride = true;
        for (int k = 0; k < int(sizeof SEATS / sizeof *SEATS); ++k) {
            enroll(k, BEACHED, true, k == CALLAHAN ? Soldier::OFFICER : Soldier::RIFLEMAN);
            foe[k].ride = true;
            foe[k].aim = SEATS[k];
            foe[k].look = uint8_t(k * 3);
            foe[k].fight = false;
            foe[k].yaw = PI / 2;
        }
    } else {
        for (int k : {0, 1, 2, 3, 4, MORENO}) {
            const Vec at = s <= WALL ? Vec{(k == MORENO ? 230.6f : 219.5f + k * 3.f + (k > 2 ? 16 : 0)), 212.3f} : s == GAP ? me.pos + Vec{(k & 1) * 1.6f - .8f, -4.f - k * .4f} : me.pos;
            if (s == BEACH && k != MORENO) continue;
            enroll(k, at, true, Soldier::RIFLEMAN);
            foe[k].guard = 1;
            foe[k].watch = PI / 2;
        }
        if (s >= TRENCHES_ && s < OPEN) for (int k : {0, 1, 2, 3, 4, MORENO}) foe[k].pos = foe[k].aim = grounded(s == HOLD ? Vec{219.f + k * 1.9f, 334.5f} : s == BATTERY ? Vec{261.25f, 325.f - k * 1.2f} : Vec{261.25f, 303.5f - k * .9f});
    }
    enterShore(s);
}

void Game::defender(Vec p, float watch, bool guard) {
    const int k = spare(THEIRS, FALK_AT);
    if (k < 0) return;
    enroll(k, p, false, Soldier::RIFLEMAN);
    foe[k].watch = foe[k].yaw = watch;
    foe[k].guard = guard;
    foe[k].health = 70;
    foe[k].cool = 1 + random();
}

void Game::enterShore(Stage s) {
    beach = s;
    stageTime = goalTime = 0;
    auto cleared = [&] { for (int k = THEIRS; k < FOES; ++k) if (!living(foe[k]) || foe[k].ours) foe[k].active = false; };
    switch (s) {
        case LANDING:
            boat[0].state = 1;
            boat[0].pos = BEACHED;
            boat[0].clock = 0;
            belt = 0;
            say(GATE);
            sound(RAMPFALL, BEACHED, 1, false);
            sound(WHISTLE, me.pos, 1, false);
            shake = .5f;
            break;
        case BEACH:
            if (lineTime < 2) say(HEDGES);
            points = 7;
            phase = 0;
            break;
        case WALL:
            say(SHELTER);
            me.health = fmaxf(me.health, 80);
            cleared();
            for (int k = 0; k < THEIRS; ++k) if (k != MORENO && foe[k].active && !living(foe[k]) && flat(foe[k].pos, me.pos) > 30) foe[k].active = false;
            for (int k : {0, 1, 2, 3, 4, MORENO}) if (!living(foe[k])) {      // wer es bis hierher geschafft hat
                enroll(k, {k == MORENO ? 230.6f : 219.5f + k * 3.f + (k > 2 ? 16 : 0), 212.3f}, true, Soldier::RIFLEMAN);
                foe[k].guard = 1;
                foe[k].watch = PI / 2;
            } else foe[k].aim = grounded({k == MORENO ? 230.6f : 219.5f + k * 3.f + (k > 2 ? 16 : 0), 212.3f});
            enroll(5, TORPEDO + Vec{.9f, .3f}, true, Soldier::RIFLEMAN);     // der Pionier
            foe[5].health = 0;
            foe[5].fall = 1;
            foe[5].yaw = 2.4f;
            break;
        case BLOW:
            carrying = false;
            fuse = BOOM_TIME;
            say(FIRE_HOLE);
            sound(CREAK, BREACH, .7f);
            break;
        case GAP:
            cleared();
            phase = 0;
            me.spare = 80;
            for (Vec p : {Vec{253, 286}, Vec{266.5f, 290}, Vec{250.6f, 296}, Vec{269, 298}}) defender(p, -PI / 2, true);
            break;
        case TRENCHES_: {
            say(DITCH);
            release({261.25f, 325}, -PI / 2);
            me.health = fmaxf(me.health, 85);
            if (me.arm != THOMPSON) { me.arm = THOMPSON; me.clip = 30; me.reload = 0; }
            me.spare = 180;
            for (int k = THEIRS; k < FOES; ++k) if (!living(foe[k]) || foe[k].pos.y < me.pos.y + 4) foe[k].active = false;
            defender({261.25f, 318}, -PI / 2);
            defender({261, 325.6f}, -PI / 2, true);
            defender({274, 306.25f}, PI, true);
            defender({251, 326.25f}, 0);
            defender({283.6f, 306.4f}, PI);
            break;
        }
        case BUNKER:
            say(SATCHEL);
            cleared();
            defender({286, 298.4f}, PI / 2);
            defender({280.4f, 306.3f}, PI, true);
            break;
        case BATTERY:
            for (Nest &q : nest) q.alive = false;
            cleared();
            me.health = fmaxf(me.health, 85);
            me.spare = 180;
            defender({248, 326.25f}, 0, true);
            release({226, 326.25f}, 0);
            release({219, 327}, 0);
            defender({233, 326.4f}, 0);
            defender({221, 328}, 0, true);
            defender({207, 330.4f}, 0);
            defender({201.6f, 321.6f}, PI / 2, true);
            enroll(FALK_AT, {195.2f, 321.2f}, false, Soldier::OFFICER);
            foe[FALK_AT].fight = false;
            foe[FALK_AT].health = 240;
            foe[FALK_AT].watch = foe[FALK_AT].yaw = 1;
            break;
        case FUSE:
            fuse = BUNKER_TIME;
            say(PLACED);
            sound(CREAK, GUN_AT, .8f);
            break;
        case HOLD:
            say(BLAST);
            cleared();
            points = 5;
            phase = 0;
            me.health = fmaxf(me.health, 90);
            for (int k = 0; k < THEIRS; ++k) if (living(foe[k])) { foe[k].aim = grounded({219.f + k * 1.9f, 334.5f}); foe[k].rally = true; foe[k].guard = 1; foe[k].watch = PI / 2; foe[k].fight = true; }
            break;
        case OPEN:
            say(READY_);
            me.gunner = false;
            me.pitch = 0;
            tearSize = 1;
            for (int k = THEIRS; k < FOES; ++k) if (living(foe[k])) foe[k].active = false;
            for (int k = GIS; k < GIS + GRENADIERS; ++k) if (extra[k].fall <= 0) extra[k].active = false;
            break;
        case DONE: screen = OUTRO; screenTime = 0; card = 0; break;
        default: break;
    }
}

void Game::stepShore(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    boats(dt);
    Soldier &w = squad[WHITLOCK];
    w.look = me.armed;                                  // die Gewehre kommen erst kurz vor dem Strand
    if (beach <= LANDING) for (Soldier *f : {&w}) if (f->ride) {
        f->pos = heli.at(ABOARD + Vec{.35f, .82f, FLOOR});
        f->yaw = beach == BOAT && lineTime > 0 && stageTime > 6 && stageTime < 19 ? wrap(angle(f->pos, me.pos)) : PI / 2 + sinf(time * .5f) * .3f;
        f->crouch = .25f;
    }
    if (beach <= LANDING) for (int k = 0; k < FOES; ++k) if (foe[k].active && foe[k].ride) {
        Soldier &f = foe[k];
        if (sunk > FLIGHT && k < 4) continue;               // treiben im Wasser
        f.pos = heli.at(f.aim + Vec{0, 0, FLOOR});
        if (f.health <= 0) continue;
        f.crouch = approach(f.crouch, beach == BOAT && (shake > .25f) ? .8f : .2f, dt * 3);
        const bool turned = k == CALLAHAN && beach == BOAT && stageTime > 17 && stageTime < 28;
        const float want = turned ? angle(f.pos, me.pos) : PI / 2 + sinf(time * (.4f + k * .03f) + k) * .25f;
        f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -3 * dt, 3 * dt));
        f.phase += dt * .2f;
        f.phase -= floorf(f.phase);
    }
    if (beach == BOAT) {
        me.yaw = wrap(me.yaw - in.turn * 2.2f * dt - in.turnBy);
        me.pitch = clamp(me.pitch + in.look * 1.5f * dt + in.lookBy, -1, 1);
        me.pos = heli.at(ABOARD + Vec{0, 0, FLOOR});
        me.crouched = in.crouch;
        me.eye = approach(me.eye, in.crouch ? 1.05f : 1.62f, dt * 4);
        me.hurt = fmaxf(me.hurt - dt, 0);
        me.sway = mix(me.sway, clamp(in.turn + in.turnBy * 8, -1, 1), clamp(dt * 8, 0, 1));
        me.reload = fmaxf(me.reload - dt, 0);
    } else if (sunk > 0) overboard(in, dt);
    else if (beach == LANDING && stageTime < THROWN) {      // eingekeilt zwischen den anderen
        me.yaw = wrap(me.yaw - in.turn * 1.6f * dt - in.turnBy * .7f);
        me.pitch = clamp(me.pitch + in.look * dt + in.lookBy * .7f, -1, 1);
        me.pos = heli.at(ABOARD + Vec{0, 0, FLOOR});
        me.crouched = in.crouch;
        me.eye = approach(me.eye, in.crouch ? 1.05f : 1.62f, dt * 4);
        me.hurt = fmaxf(me.hurt - dt, 0);
    } else if (me.gunner) turret(in, dt);
    else movePlayer(in, dt);
    if (stageTime < 1 && beach > LANDING) me.health = fmaxf(me.health, 60);
    nests(dt);
    mortars(dt);
    ashore(dt);
    grenadiers(dt);
    carnage(dt);
    dogs(dt);
    squad6(dt);
    if (beach > BOAT) trail();
    comrade6(in, dt);
    if (breach > 0) breach += dt;
    if (ruin > 0) ruin += dt;
    tear = grounded(RIFT) + Vec{0, 0, 1.9f};
    if (beach >= BATTERY && beach < HOLD) tearSize = approach(tearSize, .16f + .03f * sinf(time * 2), dt * .2f);

    switch (beach) {
        case BOAT: {
            if (stageTime > 2) once(0, PRAYER);
            if (stageTime > 7.5f) once(1, WHERE);
            if (stageTime > 13) once(2, FATHER);
            if (stageTime > 18.5f) once(3, RIFLES);
            if (stageTime > 20.5f && !me.armed) {
                me.armed = true;
                me.arm = GARAND;
                me.clip = 8;
                me.spare = 72;
                me.reload = .9f;
                sound(RELOAD, me.pos, .9f, false);
            }
            if (stageTime > 24) once(4, ORDERS);
            if (boat[0].pos.y > 88) once(5, CLOSE);
            if (boat[0].state == 1) enterShore(LANDING);
            break;
        }
        case LANDING: {
            massacre(dt);
            if (sunk <= 0 && stageTime > THROWN && me.pos.y > 114.5f) enterShore(BEACH);
            break;
        }
        case BEACH: {
            for (int k = 5; k < 14; ++k) if (living(foe[k]) && foe[k].ours && k != MORENO) {      // die letzten aus dem Boot: in Sprüngen vor
                Soldier &f = foe[k];
                if (flat(f.pos, f.aim) < 1.4f && (f.cool <= 0)) {
                    if (random() < .22f && f.pos.y < 200) { f.health = 0; f.side = 1; sound(SCREAM, f.pos, .7f); continue; }
                    f.aim = grounded({clamp(f.pos.x + random() * 8 - 4, 222, 262), fminf(f.pos.y + 14 + random() * 10, 212.3f)});
                    f.cool = 2 + random() * 3;
                }
            }
            // Drei überholen den Spieler, dann schlägt es zwischen ihnen ein
            if (phase == 0 && me.pos.y > 116.5f) {
                phase = 1;
                cue = 0;
                for (int k = 14; k < 17; ++k) {
                    enroll(k, {me.pos.x + (k == 14 ? -6.5f : k == 15 ? 6.f : 8.5f), me.pos.y + (k == 16 ? 1.f : 3.f)}, true, Soldier::RIFLEMAN);      // von den Seiten ins Bild
                    foe[k].rally = true;
                    foe[k].fight = false;
                    foe[k].speed = 5;
                    foe[k].aim = grounded({me.pos.x + (k - 15) * 1.7f + .6f, me.pos.y + 34});
                }
            }
            if (phase == 1 && (cue += dt) <= dt * 1.5f) sound(SHELL, foe[15].pos, 1);
            if (phase == 1 && cue > .75f && (flat(foe[15].pos, me.pos) > 7 || cue > 3)) {
                phase = 2;
                const Vec at = foe[15].pos;
                burst(at + Vec{.5f, .4f}, 1.5f);
                for (int k = 14; k < 17; ++k) { if (!living(foe[k]) && foe[k].lost) continue; mangle(foe[k], k == 14 ? 1 : k == 15 ? 6 : 3); foe[k].burnt = k == 15 ? .8f : .3f; foe[k].side = k & 1 ? 1 : -1; }
                foe[14].pain = 1;
                fling(at, 5);
                shake = 1;
                deaf = 1;
                tilt = .16f;
                sound(RINGING, me.pos, .8f, false);
                cue = 1.9f;
                sound(AGONY2, foe[14].pos, 1);
            }
            if (phase == 2 && (cue += dt) > 3.4f) { phase = 3; say(TORN); }
            // einer irrt umher, ohne Arm und ohne Deckung
            if (phase == 3 && me.pos.y > 149) {
                phase = 4;
                cue = 0;
                enroll(16, {me.pos.x - 9, me.pos.y + 11}, true, Soldier::RIFLEMAN);
                foe[16].lost = 4;
                foe[16].fight = false;
                foe[16].aim = grounded({me.pos.x + 12, me.pos.y + 13});
            }
            if (phase == 4 && (cue += dt) > 7) { phase = 5; if (living(foe[16])) { pierce(foe[16].pos + Vec{0, 0, 1.2f}); foe[16].health = 0; foe[16].side = 1; sound(SCREAM, foe[16].pos, .8f); } }
            if (me.pos.y > 168) once(6, HALFWAY);
            if (me.pos.y > 209.5f) enterShore(WALL);
            break;
        }
        case WALL:
            if (stageTime > 5.5f && !carrying) once(7, PIONEER);
            foe[5].down = 1;
            if (!carrying && flat(me.pos, TORPEDO) < 2) {
                carrying = true;
                say(FETCHED);
                sound(RELOAD, me.pos, .9f, false);
            }
            if (carrying && me.pos.y > 211.2f && fabsf(me.pos.x - BREACH.x) < 2.2f) enterShore(BLOW);
            break;
        case BLOW:
            if (fuse >= 0) {
                if (int(time * 14) != int((time - dt) * 14)) smoke(grounded(BREACH) + Vec{0, -1.4f, .3f}, {0, -.3f, 1.2f}, .6f, .25f, 0xffd8d0c0);
                if ((fuse -= dt) < 0) {
                    --world.blockCount;                 // der Draht ist der letzte Kasten
                    breach = .01f;
                    const float d = flat(me.pos, BREACH);
                    for (float y : {214.5f, 217.f, 219.5f}) explode(grounded({BREACH.x, y}) + Vec{0, 0, .5f}, 2.6f);
                    fount[nextFount++ % FOUNTS] = {grounded(BREACH), 0, 3.6f, false};
                    shake = 1;
                    if (d < 6) hurt(d < 3.5f ? 200 : 45);
                }
            }
            if (breach > 1.2f) {
                say(THROUGH);
                sound(WHISTLE, me.pos, 1);
                enterShore(GAP);
            }
            break;
        case GAP:
            if (me.pos.y > 219) once(8, MINED);
            if (me.pos.y > 249) once(9, CHATTER);
            if (phase == 0 && me.pos.y > 266) { phase = 1; once(17, HOUNDS); release({259, 293}, -PI / 2); release({261, 296}, -PI / 2); }
            if (me.arm != THOMPSON && flat(me.pos, DROP) < 2) {
                me.arm = THOMPSON;
                me.clip = 30;
                me.spare = 150;
                me.reload = .5f;
                sound(RELOAD, me.pos, .9f, false);
                say(TOMMY);
            }
            for (int k = 0; k < MINE_COUNT; ++k) if (!mined[k] && flat(me.pos, MINES[k]) < 1.05f) {
                mined[k] = true;
                burst(MINES[k], 2);
                hurt(24);
            }
            if (me.pos.y > 300.5f) enterShore(TRENCHES_);
            break;
        case TRENCHES_:
            if (foesLeft() == 0 && stageTime > 1) { phase = 0; enterShore(BUNKER); }
            break;
        case BUNKER:
            if (fuse < 0 && phase == 0 && flat(me.pos, NEST_BACK) < 2.3f) {
                fuse = BOOM_TIME + .5f;
                say(PLACED);
                sound(CREAK, NEST, .7f);
            }
            if (fuse >= 0 && (fuse -= dt) < 0) {
                phase = 1;
                points = 0;
                nest[2].alive = false;
                const float d = flat(me.pos, NEST);
                for (int k = 0; k < 3; ++k) explode(nest[2].at + Vec{k * 1.6f - 1.6f, (k & 1) * 2.f - 1, 1.2f + k}, 3.2f);
                shake = 1;
                ignite(NEST + Vec{0, 1}, 1.6f);
                if (d < 7) hurt(d < 5 ? 200 : 40);
                for (int k = THEIRS; k < FALK_AT; ++k) if (living(foe[k]) && flat(foe[k].pos, NEST) < 11) foe[k].health = 0;
            }
            if (phase == 1) {                           // die Schiffsgeschütze erledigen die anderen Nester
                points += dt;
                if (points > 1.4f) once(10, SILENCED);
                for (int k = 0; k < NESTS; ++k) if (nest[k].alive && points > 2.2f + k * .9f) { nest[k].alive = false; explode(nest[k].at + Vec{0, 0, 2}, 4); ignite(nest[k].at + Vec{0, 1}, 1.8f); }
                if (points > 6.5f) enterShore(BATTERY);
            }
            break;
        case BATTERY: {
            Soldier &falk = foe[FALK_AT];
            const float d = flat(me.pos, falk.pos);
            if (stageTime > 1 && me.pos.x < 246) once(11, VIOLET);
            if (living(falk)) {
                if (d < 13 && !(saidLines >> 12 & 1)) { once(12, FALK); goalTime = 0; }
                if (saidLines >> 12 & 1) {
                    falk.watch = angle(falk.pos, me.pos);
                    if (goalTime > 5.5f) once(13, FALK2);
                    if (goalTime > 8 || falk.health < 240) falk.fight = true;
                }
            } else if (falk.active) {
                once(14, SPIKE);
                if (flat(me.pos, shore::CHARGE) < 1.9f) enterShore(FUSE);
            }
            if (int(time * .5f) != int((time - dt) * .5f)) sound(TEARING, RIFT, .4f);
            break;
        }
        case FUSE:
            if (int(time * 12) != int((time - dt) * 12)) smoke(grounded(GUN_AT) + Vec{0, 1, 1.3f}, {0, .2f, 1}, .7f, .25f, 0xffd8d0c0);
            if ((fuse -= dt) < 0) {
                const float d = flat(me.pos, {196, 318});
                ruin = .01f;
                for (int k = 0; k < 5; ++k) explode(grounded({196, 318}) + Vec{(k & 1) * 5.f - 2.5f, (k & 2) * 2.4f - 2.4f, 2 + k * 1.3f}, 4.4f);
                for (int k = 0; k < 4; ++k) ignite(Vec{196, 318} + Vec{random() * 9 - 4.5f, random() * 8 - 4}, .7f + random() * .6f);
                shake = flare = 1;
                if (d < 10.5f) { hurt(200); break; }
                if (d < 15) hurt(20);
                for (Extra &e : extra) if (e.active && e.ours && e.pos.y > 300 && flat(e.pos, {196, 318}) < 12) e.fall = .01f;
                enterShore(HOLD);
            }
            break;
        case HOLD: {
            if (!me.gunner && flat(me.pos, MG) < 1.9f && stageTime > .6f) {
                me.gunner = true;
                me.pitch = 0;
                me.reload = 0;
                me.yaw = GUNNER_YAW;
                heat = 0;
                sound(BOLTS, me.pos, .4f, false);
            }
            int left = 0;
            for (int k = GIS; k < GIS + GRENADIERS; ++k) left += extra[k].active && extra[k].fall <= 0;
            for (int k = THEIRS; k < FOES; ++k) left += living(foe[k]);
            tearSize = approach(tearSize, clamp(.25f + wave * .22f, 0, .9f), dt * .12f);
            points -= dt;
            if (phase == 0 && points <= 0 && (me.gunner || stageTime > 14)) {        // die nächste Welle bricht aus der Hecke
                static constexpr float gap[] = {154, 186, 214, 242, 278};
                const int count = 26 + wave * 9;
                for (int k = GIS, n = 0; k < GIS + GRENADIERS && n < count; ++k) {
                    Extra &e = extra[k];
                    if (e.active && (e.fall <= 0 || e.fall < 12)) continue;
                    e = Extra{};
                    e.active = true;
                    e.mode = 1;
                    e.phase = random();
                    e.pos = grounded({gap[n % 5] + random() * 5 - 2.5f, 409 + (n / 5) * 2.6f + random() * 2});
                    e.post = {e.pos.x + random() * 6 - 3, 396 - random() * 8};
                    e.wait = random() * 1.5f + n / 10 * 2.2f;
                    ++n;
                }
                for (int k = 0; k < 2 + wave; ++k) {
                    const float x = wave == 1 ? 176 + k * 5.f : 200 + k * 12.f;
                    defender({x, 402.f + k * 2}, -PI / 2, true);
                }
                for (int k = 0; k < 1 + wave; ++k) release({190.f + k * 26, 396}, -PI / 2);
                int row = 0;
                for (int k = THEIRS; k < FALK_AT; ++k) if (living(foe[k])) { foe[k].rally = true; foe[k].aim = grounded({wave == 1 ? 192.f + row * 4 : 202.f + row * 9, 354.f + (row & 1) * 4}); ++row; }
                phase = 1;
                points = 46;
                sound(HORN, {214, 404}, .5f);
                sound(SHOUT, {214, 396}, 1);
                if (wave == 1) say(FLANKED);
                if (wave == 0) once(15, GROWS);
            }
            if (phase == 1) {
                if (wave == 2 && points < 27) { phase = 2; points = 7; say(PLANES); sound(PLANE, {214, 300}, 1); for (int k = 0; k < 2; ++k) { jet[k].live = true; jet[k].pos = {204.f + k * 26, 20 - k * 26.f, 58}; jet[k].vel = {0, 92, 0}; } }
                else if (points < 44 && (left <= 2 || points <= 0)) {
                    for (int k = GIS; k < GIS + GRENADIERS; ++k) if (extra[k].active && extra[k].fall <= 0) extra[k].fall = .01f;
                    phase = 0;
                    points = 6;
                    ++wave;
                    me.health = fmaxf(me.health, 80);
                    if (wave >= 3) { wave = 2; phase = 3; points = 3; }
                }
            }
            if (phase == 2) {                           // Tiefflug: Bomben die Hecke entlang
                for (int k = 0; k < 2; ++k) if (jet[k].live && jet[k].pos.y > 344 && int(jet[k].pos.y / 13) != int((jet[k].pos.y - 92 * dt) / 13) && jet[k].pos.y < 424) burst({jet[k].pos.x + random() * 24 - 12, jet[k].pos.y - 4}, 3.4f);
                if (points <= 0) {
                    for (int k = GIS; k < GIS + GRENADIERS; ++k) if (extra[k].active && extra[k].fall <= 0) extra[k].fall = .01f;
                    phase = 3;
                    points = 3;
                }
            }
            if (phase == 3) { for (int k = THEIRS; k < FOES; ++k) if (living(foe[k])) foe[k].health = 0; if (points <= 0) enterShore(OPEN); }
            break;
        }
        case OPEN:
            if (stageTime > 7) once(16, THANKS);
            white = clamp(1 - (flat(me.pos, RIFT) - 2) / 7, 0, 1);
            if (int(time * .7f) != int((time - dt) * .7f)) sound(TEARING, RIFT, .7f);
            if (flat(me.pos, RIFT) < 2.3f) enterShore(DONE);
            break;
        default: break;
    }
}
