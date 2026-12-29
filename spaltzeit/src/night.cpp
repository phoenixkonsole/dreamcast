// Ablauf des Vorspiels: Dorf, Napalm, Pfad, Hubschrauber, Absturz.
#include "game.h"

using namespace night;

// Punkt und Richtung bei Wegmeter s, und umgekehrt der Wegmeter zu einem Ort
static Vec trailAt(float s, Vec *dir = nullptr) {
    for (int k = 0; k + 1 < TRAILS; ++k) {
        float l = flat(TRAIL[k + 1], TRAIL[k]);
        if (s <= l || k + 2 == TRAILS) {
            Vec d = (TRAIL[k + 1] - TRAIL[k]) * (1 / l);
            if (dir) *dir = d;
            return TRAIL[k] + d * s;
        }
        s -= l;
    }
    return TRAIL[0];
}

static float trailOf(Vec p) {
    float best = 1e9f, at = 0, sum = 0;
    for (int k = 0; k + 1 < TRAILS; ++k) {
        Vec d = TRAIL[k + 1] - TRAIL[k];
        float l = sqrtf(d.x * d.x + d.y * d.y), t = clamp(((p.x - TRAIL[k].x) * d.x + (p.y - TRAIL[k].y) * d.y) / (l * l), 0, 1);
        float r = flat(p, TRAIL[k] + d * t);
        if (r < best) { best = r; at = sum + t * l; }
        sum += l;
    }
    return at;
}

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static Vec beside(float s, float side) { Vec d, p = trailAt(s, &d); return grounded({p.x - d.y * side, p.y + d.x * side}); }

// Flugbahn als Catmull-Rom-Kurve; t in Stützpunkten
static Vec flightAt(float t) {
    int k = int(clamp(t, 0, FLIGHTS - 1.001f));
    t -= k;
    auto P = [](int i) { return FLIGHT[i < 0 ? 0 : i >= FLIGHTS ? FLIGHTS - 1 : i]; };
    Vec a = P(k - 1), b = P(k), c = P(k + 1), d = P(k + 2);
    Vec p = (b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * (t * t) + (b * 3 - a - c * 3 + d) * (t * t * t)) * .5f;
    p.z += 3;
    return p;
}

// Schwenkarm über dem Weg, Minen, Stolperdrähte: Wegmeter, seitlich, Opfer
static const Trap TRAP[] = {
    {WHIP, 58, .2f, KOWALSKI}, {WIRE, 100, 0, SQUAD}, {MINE, 134, -.5f, DALE}, {WIRE, 152, 0, SQUAD},
    {MINE, 174, .6f, MILLER}, {WIRE, 208, 0, SQUAD}, {WIRE, 238, 0, SQUAD}, {WIRE, 264, 0, SQUAD}};
static_assert(sizeof TRAP / sizeof *TRAP == Game::TRAPS, "Fallen");

// ----------------------------------------------------------------- Bausteine

void Game::ignite(Vec at, float size) {
    fire[fires++ % FIRES] = {grounded(at), size, 0};
}

void Game::explode(Vec at, float size) {
    blast[nextBlast++ % BLASTS] = {at, 0, size};
    float d = length(at - eye());
    flare = fmaxf(flare, clamp(size * 14 / (d + 10), 0, 1));
    shake = fmaxf(shake, clamp(size * 9 / (d + 6) - .2f, 0, 1));
    sound(BOOM, at, clamp(.45f + size * .12f, 0, 1));
    for (int k = 0; k < 5; ++k)
        smoke(at + Vec{random() - .5f, random() - .5f, random()} * size, {random() * 2 - 1, random() * 2 - 1, 1 + random() * 2}, 2.5f + random() * 2, size * .7f, 0xff2e2a28);
}

void Game::streak(Vec a, Vec b, bool ours) { tracer[nextTracer++ % TRACERS] = {a, b, 0, ours}; }

void Game::launch(Vec from, Vec to, float speed, bool fatal) {
    for (Rocket &r : rocket) if (!r.live) {
        r = Rocket{};
        r.pos = from;
        r.vel = unit(to - from) * speed;
        r.live = true;
        r.fatal = fatal;
        sound(WHOOSH, from, 1);
        return;
    }
}

void Game::hurt(float damage) {
    me.health -= damage;
    if (me.hurt < .3f) sound(HURT, me.pos, 1, false);
    me.hurt = 1;
}

void Game::enlist(Vec at, Vec aim) {
    Soldier *slot = nullptr;
    for (Soldier &f : foe) if (!f.active) { slot = &f; break; }
    if (!slot) {                                    // sonst den ältesten Toten
        float most = 1;
        for (Soldier &f : foe) if (f.health <= 0 && f.down > most) { most = f.down; slot = &f; }
        if (!slot) return;
    }
    Soldier &f = *slot;
    f = Soldier{};
    f.who = ENEMY;
    f.active = true;
    f.pos = grounded(at);
    f.aim = grounded(aim);
    f.yaw = atan2f(aim.y - at.y, aim.x - at.x);
    f.phase = random();
    f.cool = .5f + random() * 1.5f;
    f.side = random() < .5f ? -1 : 1;
}

// ------------------------------------------------------------------ Aufstellen

void Game::beginNight(Stage s) {
    const float from = s == TRAIL_RUN && way > 185 ? 185 : 0;
    travel(NIGHT);
    for (Soldier &f : foe) f = Soldier{};
    for (Fire &f : fire) f = Fire{};
    for (Blast &b : blast) b = {{}, 9, 0};
    for (Tracer &t : tracer) t = {{}, {}, 9, false};
    for (Rocket &r : rocket) r = Rocket{};
    for (Jet &j : jet) j = Jet{};
    for (Puff &p : puff) p = Puff{};
    for (Dino &d : dino) d.active = false;
    for (int k = 0; k < TRAPS; ++k) {
        trap[k] = TRAP[k];
        Vec d;
        trailAt(TRAP[k].s, &d);
        trap[k].pos = beside(TRAP[k].s, TRAP[k].side);
        trap[k].yaw = atan2f(d.y, d.x);
        trap[k].sprung = TRAP[k].s < from;
    }
    fires = nextBlast = nextTracer = wave = camp = shots = 0;
    shake = black = flare = heat = white = tearSize = nextRocket = 0;
    heli = Heli{};
    heli.pos = grounded(LZ);
    heli.yaw = PI;
    heli.turn();
    heli.here = true;

    me = Player{};
    me.armed = true;
    me.clip = 20;
    me.spare = 160;
    if (s <= STRIKE) saidLines = 0;
    static const Vec post[] = {{236, 90}, {244, 97}, {229, 97}, {247, 86}, {239, 101}};
    for (int k = 0; k < SQUAD; ++k) {
        Soldier &w = squad[k];
        w = Soldier{};
        w.who = Trooper(k);
        w.active = true;
        w.pos = grounded(post[k]);
        w.yaw = -PI / 2;
        w.phase = random();
    }
    way = from;
    front = from - 45;
    ignite({238, 97.5f}, .8f);                      // Feuerstellen im Dorf
    ignite({252, 91}, .5f);
    ignite({216, 101}, .6f);
    for (Vec p : {Vec{238, 352}, Vec{262, 354}, Vec{236, 373}, Vec{266, 374}}) ignite(p, .9f);      // Signalfeuer an der Lichtung
    if (s <= STRIKE) {
        me.pos = grounded({241, 92});
        me.yaw = -PI / 2;
    } else if (s < FLY) {
        for (int k = 0; k < 26; ++k) ignite({186.f + k * 4.2f, 50 + random() * 40}, 2 + random() * 2.5f);
        Vec d;
        me.pos = grounded(trailAt(from + 1, &d));
        me.yaw = atan2f(d.y, d.x);
        for (int k = 0; k < SQUAD; ++k) {
            squad[k].pos = beside(from + 1 + (k == KOWALSKI ? 9 : k == DALE ? 5 : k == MILLER ? 3 : -3), k & 1 ? 1.2f : -1.2f);
            squad[k].yaw = me.yaw;
        }
        if (from > 0) for (Trooper k : {KOWALSKI, DALE, MILLER}) squad[k].active = false;
    } else {
        // Napalm hat Schneisen in den Wald gebrannt
        static const Vec burn[] = {{190, 320}, {150, 226}, {180, 144}, {240, 88}, {290, 140}, {300, 226}, {270, 330}, {200, 270}, {236, 180}};
        for (Vec b : burn) for (int k = 0; k < 12; ++k) ignite(b + Vec{(random() - .5f) * 44, (random() - .5f) * 26}, 2 + random() * 3.5f);
        for (int k = 0; k < SQUAD; ++k) squad[k].active = false;
        const Vec seat[] = {{-.55f, -.35f, .62f}, {1.0f, -.5f, .62f}};
        for (Trooper k : {WHITLOCK, RUIZ}) {
            squad[k].active = squad[k].ride = squad[k].sitting = true;
            squad[k].pos = seat[k];
            squad[k].yaw = PI / 2;
        }
    }
    enterNight(s);
}

void Game::enterNight(Stage s) {
    stage = s;
    stageTime = 0;
    switch (s) {
        case MUSTER: say(night::WAKE); break;
        case STRIKE: say(JETS); sound(JET, me.pos + Vec{0, -60, 40}, 1); break;
        case TRAIL_RUN: say(way > 100 ? LEAVE : NAPALM); break;
        case LANDING: say(BOARDING); break;
        case FLY: me.yaw = 0; me.pitch = -.35f; black = 1; nextRocket = 14; say(GUNNER); break;
        case HIT:
            say(STRUCK);
            explode(heli.at({-5.2f, 0, 1.6f}), 4);
            shake = 1;
            // Der Spalt öffnet sich dort, wohin die Maschine trudelt
            tear = heli.pos + Vec{heli.f.x, heli.f.y, 0} * 85 + Vec{heli.l.x, heli.l.y, 0} * 40 + Vec{0, 0, 14};
            break;
        case FALL:
            travel(BAY);
            for (Fire &f : fire) f.size = 0;
            for (Soldier &f : foe) f.active = false;
            for (Puff &p : puff) p = Puff{};
            tearSize = 0;
            break;
        case OVER:
            settle();
            white = 0;
            black = 1;
            break;
        default: break;
    }
}

// --------------------------------------------------------------------- Gegner

void Game::foes(float dt) {
    for (Soldier &f : foe) {
        if (!f.active) continue;
        f.flash = fmaxf(f.flash - dt, 0);
        f.pos.z = mix(f.pos.z, world.height(f.pos.x, f.pos.y), clamp(dt * 16, 0, 1));
        if (f.health <= 0) {
            f.fall = fminf(f.fall + dt * 2.4f, 1);
            f.ready = approach(f.ready, 0, dt * 3);
            f.speed = 0;
            if ((f.down += dt) > 14) f.active = false;
            continue;
        }
        const bool air = riding();
        const Vec mark = air ? heli.pos + Vec{0, 0, 1} : me.pos + Vec{0, 0, me.eye - .3f};
        const Vec o = f.pos + Vec{0, 0, 1.45f - f.crouch * .5f};
        auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
        float left = flat(f.pos, f.aim), dist = length(mark - o);
        if (left > .8f && f.stuck < 1.2f) {         // zur Feuerstellung laufen
            f.ready = approach(f.ready, 0, dt * 4);
            f.speed = approach(f.speed, 5.2f, dt * 9);
            float a = atan2f(f.aim.y - f.pos.y, f.aim.x - f.pos.x);
            Vec next = f.pos + Vec{cosf(a), sinf(a)} * (f.speed * dt);
            world.push(next, .4f);
            f.stuck = flat(next, f.pos) < f.speed * dt * .3f ? f.stuck + dt : 0;
            f.pos.x = next.x;
            f.pos.y = next.y;
            f.phase += f.speed * dt / 2.5f;
            f.phase -= floorf(f.phase);
            face(a, 8);
            continue;
        }
        f.speed = approach(f.speed, 0, dt * 14);
        f.ready = approach(f.ready, 1, dt * 3);
        f.crouch = approach(f.crouch, f.side > 0 && !air ? 1 : 0, dt * 3);
        Vec to = mark - o;
        face(atan2f(to.y, to.x), 5);
        f.pitch = approach(f.pitch, clamp(atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)), -.6f, 1.1f), dt * 3);
        f.cool -= dt;
        if (f.ready < 1 || f.cool > 0 || dist > (air ? 105 : 75)) continue;
        if (f.burst <= 0) f.burst = 3 + int(random() * 3);
        f.cool = --f.burst > 0 ? .13f : 1.5f + random() * 2.2f;
        f.flash = .05f;
        sound(AK, f.pos, .7f);
        // Streuung sichtbar machen: Leuchtspur knapp vorbei oder ins Ziel
        const Vec dir = to * (1 / dist);
        const bool mate = !air && random() < .5f;   // die halbe Aufmerksamkeit gilt den Kameraden
        float chance = air ? .30f : clamp(.24f - dist * .004f, .03f, .18f) * (me.crouched ? .5f : 1) * (stage == TRAIL_RUN ? .6f : 1);
        Vec wide{random() * 2 - 1, random() * 2 - 1, random() * 1.2f - .3f};
        streak(o + dir * .8f, mark + wide * (air ? 4.f : 1.6f) + dir * 12, false);
        if (mate || random() > chance) continue;
        if (air) heli.hull -= .9f;
        else if (world.trace(o, dir, dist) > dist - 1.2f) hurt(5);
    }
}

// ------------------------------------------------------------------ Kameraden

void Game::mates(float dt) {
    for (int k = 0; k < SQUAD; ++k) {
        Soldier &w = squad[k];
        if (!w.active || w.ride) continue;
        w.flash = fmaxf(w.flash - dt, 0);
        w.pos.z = mix(w.pos.z, world.height(w.pos.x, w.pos.y), clamp(dt * 16, 0, 1));
        if (w.pinned || w.fall > 0) {               // getroffen: fällt, windet sich und schreit
            if (!w.pinned) w.fall = fminf(w.fall + dt * 2.6f, 1);
            w.ready = approach(w.ready, 0, dt * 5);
            w.speed = 0;
            if (w.pain > 0 && (w.warn -= dt) <= 0) { w.warn = 3.2f + random() * 1.5f; sound(random() < .5f ? AGONY : AGONY2, w.pos, 1); }
            if (w.pain > 0 && trailOf(w.pos) < front) w.pain = 0;
            continue;
        }
        w.cool -= dt;
        auto face = [&](float want, float rate) { w.yaw = wrap(w.yaw + clamp(wrap(want - w.yaw), -rate * dt, rate * dt)); };
        // nächster Gegner in Sicht
        Soldier *mark = nullptr;
        float best = 60;
        const Vec o = w.pos + Vec{0, 0, 1.5f - w.crouch * .5f};
        for (Soldier &f : foe) if (f.active && f.health > 0) {
            float r = flat(f.pos, w.pos);
            if (r < best) { best = r; mark = &f; }
        }
        // Platz in der Reihe
        Vec to = w.pos;
        float want = 0;
        if (stage == TRAIL_RUN || stage == LANDING) {
            static const float ahead[] = {-3.5f, -6, 13, 8, 5};
            float mine = trailOf(w.pos), s = way + ahead[k];
            for (const Trap &t : trap) if (t.victim == k && !t.sprung) s = fminf(fmaxf(s, way + 6), t.s + 1);
            to = stage == LANDING ? LZ + Vec{k & 1 ? 1.5f : -1.2f, -2.6f} : beside(clamp(fminf(s, mine + 5), 0, 400), k & 1 ? 1.1f : -1.2f);
            float gap = flat(to, w.pos);
            want = gap < .8f ? 0 : s - mine > 9 ? 7.6f : gap > 2 ? 6.2f : 3;
        }
        w.speed = approach(w.speed, want, dt * 10);
        const bool moving = w.speed > .1f;
        w.ready = approach(w.ready, mark && !moving ? 1 : 0, dt * 4);
        w.crouch = approach(w.crouch, stage <= STRIKE && k != WHITLOCK && k != DALE ? 1 : 0, dt * 2);
        if (moving) {
            float a = atan2f(to.y - w.pos.y, to.x - w.pos.x);
            Vec next = w.pos + Vec{cosf(a), sinf(a)} * (w.speed * dt);
            world.push(next, .35f);
            w.pos.x = next.x;
            w.pos.y = next.y;
            w.phase += w.speed * dt / mix(1.4f, 2.5f, clamp((w.speed - 1.8f) / 3, 0, 1));
            w.phase -= floorf(w.phase);
            face(a, 8);
        } else if (mark) {
            Vec d = mark->pos + Vec{0, 0, 1} - o;
            float yaw = atan2f(d.y, d.x);
            face(yaw, 6);
            w.pitch = approach(w.pitch, atan2f(d.z, best), dt * 3);
            if (w.ready >= 1 && w.cool <= 0 && fabsf(wrap(yaw - w.yaw)) < .12f) {
                w.cool = .5f + random() * 1.1f;
                w.flash = .06f;
                sound(SHOT, w.pos, .5f);
                float l = length(d);
                if (random() < .4f) streak(o + d * (1 / l), o + d * 1.1f, true);
                if (random() < .16f && world.trace(o, d * (1 / l), l) > l - 1.5f && (mark->health -= 30) <= 0) ++mateHits;
            }
        }
    }
    // nicht ineinander laufen
    for (int a = 0; a < SQUAD; ++a) for (int b = 0; b < a; ++b) {
        Soldier &p = squad[a], &q = squad[b];
        float g = flat(p.pos, q.pos);
        if (p.active && q.active && !p.ride && !q.ride && p.fall + q.fall <= 0 && !p.pinned && !q.pinned && g > .01f && g < .8f) {
            Vec d = (p.pos - q.pos) * (dt * 1.5f / g);
            p.pos.x += d.x; p.pos.y += d.y; q.pos.x -= d.x; q.pos.y -= d.y;
        }
    }
}

// --------------------------------------------------------------------- Fallen

void Game::spring(Trap &t) {
    t.sprung = true;
    t.t = 0;
    if (t.kind == WIRE) { explode(t.pos + Vec{0, 0, .4f}, 1.5f); hurt(38); return; }
    Soldier &v = squad[t.victim];
    v.pos = t.pos;
    v.warn = .5f;
    if (t.kind == WHIP) {                           // Bambusspieße schwingen aus dem Gebüsch
        v.pinned = true;
        v.health = 0;
        v.yaw = t.yaw;
        sound(SNAP, t.pos, 1);
        sound(SCREAM, t.pos, 1);
        say(SPIKES);
        return;
    }
    v.fall = .01f;
    v.pain = 1;
    v.side = 1;                                     // auf den Rücken, quer zum Weg
    v.yaw = wrap(t.yaw + 1.3f);
    sound(SCREAM, t.pos, 1);
    if (t.victim == DALE) { explode(t.pos + Vec{0, 0, .3f}, 1.8f); v.lost = 1; ignite(t.pos + Vec{1.6f, .8f}, .7f); say(LEG); }
    else {
        explode(t.pos + Vec{0, 0, .3f}, 2.6f);
        v.lost = 4;
        v.burnt = 1;
        say(BURNT);
        for (int k = 0; k < 3; ++k) ignite(t.pos + Vec{random() * 4 - 2, 3 + random() * 3}, 1 + random());
    }
}

void Game::traps(float dt) {
    for (Trap &t : trap) {
        if (t.sprung) { t.t += dt; continue; }
        if (t.kind == WIRE) {
            float c = cosf(t.yaw), s = sinf(t.yaw), dx = me.pos.x - t.pos.x, dy = me.pos.y - t.pos.y;
            if (fabsf(dx * c + dy * s) < .22f && fabsf(dy * c - dx * s) < 2.3f && me.pos.z < t.pos.z + .28f) spring(t);
        } else {
            const Soldier &v = squad[t.victim];
            if (v.active && (trailOf(v.pos) >= t.s - .6f || way > t.s - 5) && flat(me.pos, t.pos) < 26) spring(t);
        }
    }
}

// ----------------------------------------------------------- Raketen, Wirkung

void Game::rockets(float dt) {
    for (Rocket &r : rocket) {
        if (!r.live) continue;
        r.age += dt;
        if (r.fatal) {                              // die eine, die trifft
            Vec tail = heli.at({-5.2f, 0, 1.6f});
            r.vel = unit(tail - r.pos) * length(r.vel);
            if (length(tail - r.pos) < 2.5f) { r.live = false; enterNight(HIT); continue; }
        }
        r.pos = r.pos + r.vel * dt;
        smoke(r.pos, {0, 0, .3f}, 1.8f, .7f, 0xffb8b0a8);
        float d = length(r.pos - heli.pos);
        if (!r.fatal && !r.near && d < 9) {
            r.near = true;
            shake = fmaxf(shake, .75f);
            sound(WHOOSH, heli.pos, 1);
            if (random() < .5f || saidLines >> 20 & 1) once(20, ROCKET);
        }
        if (r.age > 4 || r.pos.z < world.height(r.pos.x, r.pos.y)) r.live = false;
    }
}

void Game::effects(float dt) {
    flare = fmaxf(flare - dt * 1.6f, 0);
    shake = fmaxf(shake - dt * 1.3f, 0);
    for (Blast &b : blast) b.age += dt;
    for (Tracer &t : tracer) t.age += dt;
    for (Fire &f : fire) f.age += dt;
    for (Jet &j : jet) if (j.live) {
        j.pos = j.pos + j.vel * dt;
        if (flat(j.pos, {240, 240}) > 420) j.live = false;
    }
    heli.rotor = wrap(heli.rotor + dt * (stage == HIT || stage == FALL ? 21 : 27));
    // Rauch über den nächsten Feuern
    if (int(time * 8) != int((time - dt) * 8)) {
        const Fire &f = fire[int(random() * FIRES) % FIRES];
        if (f.size > .6f && flat(f.pos, eye()) < 90)
            smoke(f.pos + Vec{0, 0, f.size * 1.3f}, {.5f + random() * .4f, .3f, 2.2f + random()}, 5, f.size * .9f, 0xff1c1816);
    }
}

// ------------------------------------------------------------------ Abschnitte

void Game::villageFight(float dt) {
    if (stage == MUSTER) { if (stageTime > 2.5f) enterNight(DEFEND); return; }
    if (stage == DEFEND) {
        int up = 0;
        for (const Soldier &f : foe) up += f.active && f.health > 0;
        static const float when[] = {0, 13, 26};
        if (wave < 3 && (stageTime > when[wave] || (wave && up == 0))) {
            for (int k = 0; k < 5; ++k) {           // über die Dämme der Reisfelder
                float x = 206 + k * 17 + random() * 8 - 4;
                enlist({x, 30 + random() * 8}, {x + random() * 8 - 4, 56 + random() * 9});
            }
            ++wave;
            stageTime = fmaxf(stageTime, when[wave - 1]);
        }
        if ((wave == 3 && up <= 1) || stageTime > 48) enterNight(STRIKE);
        return;
    }
    // Zwei Maschinen, zwei Streifen Napalm
    auto pass = [&](int k, float t, float y) {
        if (stageTime >= t && stageTime - dt < t) {
            jet[k] = {{40, y, 34}, {150, 0, 0}, true};
            sound(JET, {240, y, 40}, 1);
        }
        for (int q = 0; q < 14; ++q) {              // die Kanister zünden der Reihe nach
            float at = t + 1.15f + q * .075f, x = 172 + q * 10.5f;
            if (stageTime < at || stageTime - dt >= at) continue;
            if (q % 3 == 0) explode(grounded({x, y}) + Vec{0, 0, 2}, 6.5f);
            for (int n = 0; n < 3; ++n) ignite({x + random() * 8 - 4, y + random() * 12 - 6}, 2.4f + random() * 2.6f);
            for (Soldier &f : foe) if (f.active && f.health > 0 && fabsf(f.pos.x - x) < 9 && fabsf(f.pos.y - y) < 12) { f.health = 0; f.burnt = 1; }
        }
    };
    pass(0, 1.5f, 44);
    pass(1, 5.0f, 64);
    if (stageTime > 6.8f) enterNight(TRAIL_RUN);
}

void Game::escape(float dt) {
    way = fmaxf(way, trailOf(me.pos));
    if (stage == TRAIL_RUN) {
        // Feuerwand: holt auf, wer trödelt, verbrennt
        front = fmaxf(front + (stageTime < 4 ? 1.5f : 2.7f) * dt, way - 62);
        if (int(time * 5) != int((time - dt) * 5)) {
            Vec p = beside(fmaxf(front - 2 - random() * 5, 0), (random() - .5f) * 46);
            ignite(p, 2 + random() * 3);
            if (random() < .06f) explode(p + Vec{0, 0, 2}, 3.5f);
        }
        float mine = trailOf(me.pos);
        if (mine < front) hurt(20 * dt);
        if (way > 14) once(1, POINT);
        if (way > 84) once(2, WIRES);
        if (way > 88 && wave < 4) { wave = 4; for (int k = 0; k < 3; ++k) enlist(beside(140 + k * 4, k & 1 ? 12 : -13), beside(122 + k * 5, k & 1 ? 6.5f : -7)); }
        if (way > 114) once(3, CONTACT);
        if (way > 196 && wave < 5) { wave = 5; for (int k = 0; k < 4; ++k) enlist(beside(250 + k * 3, k & 1 ? 13 : -12), beside(228 + k * 6, k & 1 ? 7 : -7)); }
        if (way > 146) once(4, LEAVE);
        if (way > 210) once(5, CLOSE);
        if (way > 188 && camp == 0) {               // zweiter Anflug links neben dem Pfad
            camp = 1;
            jet[0] = {{250, 30, 36}, {-10, 150, 0}, true};
            sound(JET, me.pos + Vec{-30, 0, 30}, 1);
            nextRocket = time + 1.4f;
        }
        if (camp >= 1 && camp < 9 && time > nextRocket) {
            Vec p{206.f - camp * 2, 232.f + camp * 12};
            explode(grounded(p) + Vec{0, 0, 2}, 6);
            for (int n = 0; n < 4; ++n) ignite(p + Vec{random() * 10 - 5, random() * 10 - 5}, 2.5f + random() * 2.5f);
            nextRocket = time + .16f;
            ++camp;
        }
        if (way > 282 && wave < 6) { wave = 6; for (int k = 0; k < 3; ++k) enlist({212.f + k * 3, 372.f + k * 5}, {222.f + k * 3, 362.f + k * 4}); }
        if (flat(me.pos, LZ) < 26) enterNight(LANDING);
    } else if (stage == LANDING) {
        if (flat(me.pos, LZ) < 3.6f) { enterNight(BOARD); return; }
    }
    for (const Fire &f : fire) if (f.size > .4f && f.age > .4f && flat(f.pos, me.pos) < f.size * .42f) { hurt(14 * dt); break; }
}

void Game::shootGun() {
    me.cool = .105f;
    me.kick = 1;
    me.flash = .045f;
    heat = fminf(heat + .022f, 1);
    ++shots;
    sound(GUN, me.pos, .9f, false);
    Vec o = eye(), dir = forward();
    dir = unit(dir + heli.f * ((random() - .5f) * .012f) + heli.u * ((random() - .5f) * .012f));
    float hit = world.trace(o, dir, 150);
    Soldier *struck = nullptr;
    for (Soldier &f : foe) if (f.active && f.health > 0) {
        Vec c = f.pos + Vec{0, 0, .9f};
        float along = dot(c - o, dir);
        // etwas großzügiger mit der Entfernung, das MG streut ohnehin
        if (along > 0 && along < hit + 2.5f && length(c - o - dir * along) < .75f + along * .008f) { hit = along; struck = &f; }
    }
    Vec at = o + dir * hit;
    if (shots % 2 == 0) streak(o + dir * 3 - heli.u * .3f, at, true);
    if (struck) {
        struck->health -= 32;
        smoke(at, {0, 0, .5f}, .4f, .4f, 0xff8a2418);
        if (struck->health <= 0) { ++foesDown; struck->side = 1; }
    } else if (hit < 149) smoke(at, {0, 0, 1.6f}, .7f, .8f, 0xff8a7c64);
}

void Game::flight(const Input &in, float dt) {
    float rate = mix(1.9f, 1.0f, in.aim ? 1 : 0);
    me.yaw = clamp(me.yaw - in.turn * rate * dt - in.turnBy * rate / 1.9f, -1.05f, 1.05f);
    me.pitch = clamp(me.pitch + in.look * rate * .7f * dt + in.lookBy * rate / 1.9f, -1.0f, .3f);
    me.zoom = approach(me.zoom, in.aim ? 1 : 0, dt * 6);
    me.sway = mix(me.sway, clamp(in.turn + in.turnBy * 8, -1, 1), clamp(dt * 8, 0, 1));
    me.hurt = fmaxf(me.hurt - dt * 1.4f, 0);
    me.kick = fmaxf(me.kick - dt * 9, 0);
    me.flash = fmaxf(me.flash - dt, 0);
    me.cool -= dt;
    heat = fmaxf(heat - dt * .13f, 0);
    if (heat >= .99f) me.reload = 2.2f;             // Rohr zu heiß
    me.reload = fmaxf(me.reload - dt, 0);
    if (in.fire && me.cool <= 0 && me.reload <= 0) shootGun();

    if (stage == FLY) {
        // Bahn: Tempo in m/s auf die Stützpunkte umgerechnet
        float v = clamp(stageTime * 1.6f, 1.5f, 13.5f);
        Vec p = flightAt(heli.way), q = flightAt(heli.way + .02f);
        heli.way += v * dt * .02f / fmaxf(length(q - p), .01f);
        Vec now = flightAt(heli.way), next = flightAt(heli.way + .12f);
        float want = atan2f(next.y - now.y, next.x - now.x), diff = wrap(want - heli.yaw);
        heli.vel = (now - heli.pos) * (1 / fmaxf(dt, 1e-4f));
        heli.pos = now + Vec{0, 0, sinf(time * .9f) * .25f};
        heli.yaw = wrap(heli.yaw + diff * clamp(dt * 1.2f, 0, 1));
        heli.roll = mix(heli.roll, clamp(-diff * .5f, -.3f, .12f) - .05f + sinf(time * 1.3f) * .012f, clamp(dt * 1.5f, 0, 1));
        heli.pitch = mix(heli.pitch, -.06f - .04f * sinf(time * .5f), clamp(dt, 0, 1));
        black = fmaxf(black - dt * 1.2f, 0);
        // Trupps in den Lichtungen, sobald die Maschine herankommt
        if (camp < CAMPS) {
            Vec c = CAMP[camp];
            float d = flat(c, heli.pos);
            float ahead = (c.x - heli.pos.x) * heli.f.x + (c.y - heli.pos.y) * heli.f.y;
            if (d < 100 && ahead > -10) {
                int n = camp < 2 ? 5 : 7;
                for (int k = 0; k < n; ++k) {
                    float a = k * 6.28f / n + random();
                    enlist(c + Vec{cosf(a), sinf(a)} * (12 + random() * 5), c + Vec{cosf(a), sinf(a)} * (3 + random() * 7));
                }
                if (camp == 3 || camp == 6) say(AGAIN);
                ++camp;
            } else if (ahead < -30) ++camp;
        }
        if (heli.way > 14) once(21, HOME);
        if (stageTime > nextRocket && heli.way < 18.4f) {
            nextRocket = stageTime + 7 + random() * 5;
            // vor der Maschine her, mal darüber, mal darunter
            Vec from = grounded(heli.pos + Vec{heli.l.x, heli.l.y} * (48 + random() * 14) + Vec{heli.f.x, heli.f.y} * (10 + random() * 20));
            float t = length(heli.pos - from) / 48;
            launch(from + Vec{0, 0, 1.6f}, heli.pos + heli.vel * t + heli.f * (4.5f + random() * 2) + Vec{0, 0, random() < .5f ? 3.8f : -2.2f}, 48, false);
        }
        bool sent = false;
        for (const Rocket &r : rocket) sent |= r.live && r.fatal;
        if (heli.way > 19.2f && !sent)
            launch(grounded(heli.pos + Vec{heli.l.x, heli.l.y} * 55 - Vec{heli.f.x, heli.f.y} * 8) + Vec{0, 0, 1.6f}, heli.at({-5, 0, 1.6f}), 52, true);
        if (heli.hull <= 0) me.health = 0;
        return;
    }
    // HIT: Heckrotor weg, die Maschine dreht sich in den Spalt
    float t = stageTime;
    heli.yaw = wrap(heli.yaw + dt * fminf(t * 1.1f, 3.4f));
    heli.roll = mix(heli.roll, .28f * sinf(t * 2.3f), clamp(dt * 3, 0, 1));
    heli.pitch = mix(heli.pitch, -.16f + .12f * sinf(t * 1.7f), clamp(dt * 3, 0, 1));
    heli.pos = heli.pos + unit(tear - heli.pos) * (fminf(9 + t * 2.2f, 24) * dt);
    heli.pos.z -= fmaxf(0, 1.2f - t * .2f) * dt;
    shake = fmaxf(shake, .3f);
    tearSize = clamp((t - 1.3f) / 3.5f, 0, 1);
    if (t > 2.2f) once(22, TEAR);
    if (int(time * 12) != int((time - dt) * 12)) smoke(heli.at({-4.8f, 0, 1.6f}), {random() - .5f, random() - .5f, 1}, 2.5f, 1.4f, 0xff201c1a);
    white = clamp((t - 4.6f) / 1.7f, 0, 1);
    if (t > 6.6f) enterNight(FALL);
}

void Game::crash(float dt) {
    // Taghimmel, eine fremde Bucht, und der Boden kommt näher
    constexpr float LAST = 5.2f;
    float t = stageTime, k = clamp(t / LAST, 0, 1), r = 34 * (1 - k), a = 2.2f + t * 1.15f;
    Vec p = story::WRECK + Vec{cosf(a), sinf(a)} * r;
    white = clamp(1 - t * .8f, 0, 1);
    if (k < 1) {
        heli.pos = {p.x, p.y, world.height(story::WRECK.x, story::WRECK.y) + .6f + 46 * powf(1 - k, 1.25f)};
        heli.yaw = wrap(story::WRECK_YAW - (LAST - t) * 2.4f);
        heli.roll = -.25f + .3f * sinf(t * 2.6f);
        heli.pitch = -.2f - .15f * k;
        shake = fmaxf(shake, .35f + .4f * k);
        if (int(time * 12) != int((time - dt) * 12)) smoke(heli.at({-4.8f, 0, 1.6f}), {random() - .5f, random() - .5f, 1.5f}, 2.5f, 1.5f, 0xff201c1a);
    } else if (black < 1) {
        black = 1;
        sound(BOOM, heli.pos, 1, false);
        sound(HURT, heli.pos, 1, false);
    }
    if (t > LAST + 2.4f) enterNight(OVER);
}

void Game::stepNight(const Input &in, float dt) {
    stageTime += dt;
    me.hurt = fmaxf(me.hurt, 0);
    effects(dt);
    if (stage == FLY || stage == HIT) flight(in, dt);
    else if (stage == FALL) crash(dt);
    else if (stage == BOARD) {
        black = fminf(black + dt * 1.6f, 1);
        if (stageTime > 1) beginNight(FLY);
    } else {
        movePlayer(in, dt);
        if (stage <= STRIKE) villageFight(dt); else escape(dt);
        if (stage >= TRAIL_RUN) traps(dt);
    }
    if (stage < BOARD) mates(dt);
    if (stage < FALL) { foes(dt); rockets(dt); }
    heli.turn();
}
