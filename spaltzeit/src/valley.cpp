// Ablauf von Kapitel 2: Hinterhalt, Bogen, Dorf, Pyramide, Hohepriester.
#include "game.h"

using namespace valley;

constexpr float FALLING = 9.8f, FASTEST = 46;      // Schwerkraft und Tempo eines voll gespannten Pfeils
static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static bool living(const Soldier &f) { return f.active && f.health > 0; }

// Anfangsgeschwindigkeit, mit der ein Geschoss von a aus b trifft
static Vec lob(Vec a, Vec b, float speed) {
    const float d = flat(a, b), t = d / speed;
    Vec v = (b - a) * (1 / fmaxf(t, .02f));
    v.z = (b.z - a.z) / fmaxf(t, .02f) + FALLING * t * .5f;
    return v;
}

int Game::standing(int group) const {
    int n = 0;
    for (const Soldier &f : foe) n += living(f) && f.group == group;
    return n;
}

void Game::raise(int group) {
    if (alarm[group]) return;
    alarm[group] = true;
    for (Soldier &f : foe) if (living(f) && f.group == group) { f.fight = true; f.cool = .4f + random() * 1.6f; }
    if (group == 1) { say(ALARM); sound(SHOUT, me.pos + Vec{0, 12}, 1); }
}

void Game::post(const Post &p, bool fight) {
    Soldier *slot = nullptr;
    for (int k = 0; k < HIGH; ++k) if (!foe[k].active) { slot = &foe[k]; break; }
    if (!slot) {                                    // sonst den ältesten Toten
        float most = 0;
        for (int k = 0; k < HIGH; ++k) if (foe[k].health <= 0 && foe[k].down > most) { most = foe[k].down; slot = &foe[k]; }
        if (!slot) return;
        for (Shaft &s : shaft) if (s.in == slot - foe) s.live = false;
    }
    Soldier &f = *slot;
    f = Soldier{};
    f.who = ENEMY;
    f.kind = p.spear ? Soldier::SPEAR : Soldier::ARCHER;
    f.group = p.group;
    f.active = true;
    f.pos = f.aim = grounded({p.x, p.y});
    f.yaw = f.pitch = p.yaw;
    f.pitch = 0;
    f.watch = p.yaw;
    f.phase = random();
    f.fight = fight;
    f.cool = .5f + random() * 1.5f;
    f.side = random() < .5f ? -1 : 1;
}

// ------------------------------------------------------------------ Aufstellen

void Game::beginValley(Stage s) {
    // Beim Hohepriester bleibt nach einem Neustart erhalten, was schon geschafft ist
    const int reached = s == PRIEST && vale == PRIEST ? phase : 0;
    travel(VALLEY);
    stage = night::OVER;
    chapter = 2;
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
    for (bool &b : basket) b = false;
    for (bool &a : alarm) a = false;
    for (Soldier &w : squad) w = Soldier{};
    heli = Heli{};
    fires = nextBlast = nextTracer = nextShaft = phase = volley = crumbs = 0;
    shake = flare = heat = white = tearSize = shield = blink = cast = wound = 0;
    black = 1;
    if (s == ARRIVE) saidLines = 0;
    for (const Site &q : SITES) if (q.kind == FIREPLACE || q.kind == COLUMN) {
        ignite({q.x, q.y}, q.kind == COLUMN ? .55f : .8f);
        if (q.kind == COLUMN) fire[fires - 1].pos.z += 1.25f;
    }
    const int arrows = me.arrows;
    me = Player{};
    me.armed = true;
    if (s == ARRIVE) me.clip = 20;
    else if (s > TAKE_BOW) { me.bow = true; me.arrows = arrows > 16 ? arrows : 16; }
    Vec at = s == ARRIVE ? START : s <= TAKE_BOW ? Vec{208, 134} : s == SNEAK ? Vec{249, 194} : s == CLIMB ? Vec{241, 284} : Vec{240, 342.5f};
    me.pos = grounded(at);
    const Vec to = s == ARRIVE ? TRAIL[1] : s <= TAKE_BOW ? BOW : s == SNEAK ? GATE : RIFT;
    me.yaw = atan2f(to.y - at.y, to.x - at.x);
    Soldier &w = squad[WHITLOCK];
    w.active = true;
    w.kind = me.bow ? Soldier::ARCHER : Soldier::RIFLEMAN;
    const Vec back{cosf(me.yaw), sinf(me.yaw)};
    w.pos = grounded(s == PRIEST ? Vec{242, 341.5f} : at - back * 2 + Vec{-back.y, back.x} * 1.5f);
    w.yaw = me.yaw;
    vale = NONE;
    for (int g = s <= HUNTERS ? 0 : s <= SNEAK ? 1 : s == CLIMB ? 2 : 3; g < 3; ++g)
        for (const Post &p : POSTS) if (p.group == g && (g < 2 || s >= CLIMB)) post(p, false);
    if (s <= SNEAK) for (int k = 0; k < 3; ++k) {
        static constexpr Vec pen[] = {{246, 247}, {270, 246}, {259, 256}};
        spawn(4 + k, RAPTOR, pen[k], ROAM);
        dino[4 + k].tame = true;
    }
    if (s == PRIEST || s == RIFT_OPEN) {
        Soldier &f = foe[HIGH];
        f = Soldier{};
        f.who = ENEMY;
        f.kind = Soldier::PRIEST;
        f.group = 3;
        f.active = true;
        f.health = 600 - 200 * reached;
        f.pos = f.aim = grounded({240, 352.5f});
        f.yaw = -PI / 2;
    }
    enterValley(s);
}

void Game::enterValley(Stage s) {
    vale = s;
    stageTime = goalTime = 0;
    switch (s) {
        case HUNTERS: say(AMBUSH); raise(0); sound(SHOUT, {CAMP.x, CAMP.y, me.pos.z}, 1); break;
        case TAKE_BOW: say(EMPTY); break;
        case SNEAK: if (!me.bow) { me.bow = true; me.arrows = 16; } squad[WHITLOCK].kind = Soldier::ARCHER; say(TAKEN); break;
        case CLIMB: say(PYRAMID_AHEAD); break;
        case PRIEST:
            say(CURSE);
            sound(CHANT, foe[HIGH].pos, 1);
            foe[HIGH].fight = true;
            phase = foe[HIGH].health <= 200 ? 2 : foe[HIGH].health <= 400 ? 1 : 0;
            cast = 2.5f; blink = 6;
            me.health = fmaxf(me.health, 100);
            break;
        case RIFT_OPEN: say(OPEN); shield = 0; me.health = fmaxf(me.health, 60); break;
        case DONE: screen = OUTRO; screenTime = 0; card = 0; break;
        default: break;
    }
}

// ------------------------------------------------------------------- Geschosse

void Game::loose(Shaft::Kind kind, Vec from, Vec vel, bool ours, bool mate, float power) {
    Shaft &s = shaft[nextShaft++ % SHAFTS];
    s = Shaft{};
    s.kind = kind;
    s.live = true;
    s.ours = ours;
    s.mate = mate;
    s.pos = from;
    s.vel = vel;
    s.power = power;
    s.roll = random() * 6.28f;
    sound(kind == Shaft::BOLT ? BOLTS : kind == Shaft::LANCE ? WHOOSH : BOWSHOT, from, ours && !mate ? .9f : .7f, !(ours && !mate));
}

void Game::shafts(float dt) {
    for (Shaft &s : shaft) {
        if (!s.live) continue;
        s.age += dt;
        if (s.stuck) {
            // eigene Pfeile lassen sich wieder aufheben
            if (s.kind == Shaft::ARROW && s.in < 0 && s.age > .5f && me.bow && me.arrows < 30 && flat(s.pos, me.pos) < 1.5f && fabsf(s.pos.z - me.pos.z) < 2.2f) {
                ++me.arrows;
                s.live = false;
                sound(THUNK, me.pos, .3f, false);
            }
            continue;
        }
        if (s.kind != Shaft::BOLT) s.vel.z -= FALLING * dt;
        if (s.age > 6) { s.live = false; continue; }
        const float speed = length(s.vel), step = speed * dt;
        const Vec dir = s.vel * (1 / fmaxf(speed, .01f)), from = s.pos;
        float hit = step;
        bool wall = false;
        for (float t = fminf(.35f, step); ; t = fminf(t + .35f, step)) {
            if (world.solid(from + dir * t)) { hit = t; wall = true; break; }
            if (t >= step) break;
        }
        // Kugeln entlang der Flugstrecke
        auto ball = [&](Vec c, float r) {
            const float along = clamp(dot(c - from, dir), 0, hit);
            if (length(c - from - dir * along) > r) return false;
            hit = along;
            return true;
        };
        Soldier *man = nullptr;
        Dino *beast = nullptr;
        bool head = false, player = false, mate = false;
        if (s.ours) {
            for (Soldier &f : foe) if (living(f) && !(act == CITY && f.ours)) {
                const float tall = 1.62f - f.crouch * .55f;
                if (ball(f.pos + Vec{0, 0, tall}, f.kind == Soldier::PRIEST ? .3f : .2f)) { man = &f; head = true; }
                else if (ball(f.pos + Vec{0, 0, tall - .45f}, .36f) || ball(f.pos + Vec{0, 0, .55f}, .34f)) { man = &f; head = false; }
            }
            for (Dino &d : dino) if (d.active && d.mood != DEAD) {
                const Vec f{cosf(d.yaw), sinf(d.yaw)};
                if (ball(d.pos + f * (.95f * d.scale) + Vec{0, 0, 1.5f * d.scale}, .26f)) { beast = &d; man = nullptr; head = true; }
                else if (ball(d.pos + Vec{0, 0, .9f * d.scale}, .42f) || ball(d.pos + f * .42f + Vec{0, 0, d.scale}, .34f)) { beast = &d; man = nullptr; head = false; }
            }
        } else {
            const float r = s.kind == Shaft::BOLT ? .5f : .34f;
            player = ball(me.pos + Vec{0, 0, me.eye * .72f}, r) || ball(me.pos + Vec{0, 0, me.eye}, r * .6f) || ball(me.pos + Vec{0, 0, .4f}, r * .8f);
            const Soldier &w = squad[WHITLOCK];
            if (!player && w.down <= 0) mate = ball(w.pos + Vec{0, 0, 1.1f - w.crouch * .4f}, .34f);
        }
        s.pos = from + dir * hit;
        if (s.kind == Shaft::BOLT && act == CITY) {             // Mabons Feuer: ein Schild im letzten Moment wirft es zurück
            if (int(s.age * 24) != int((s.age - dt) * 24)) smoke(s.pos, {0, 0, .2f}, .5f, .5f, 0xff7a30c8);
            const bool facing = fabsf(wrap(atan2f(-dir.y, -dir.x) - me.yaw)) < 1.2f;
            if (player && me.guard > .5f && facing) {
                flash(s.pos);
                shake = fmaxf(shake, .5f);
                if (me.guarded < .45f && foe[HIGH].kind == Soldier::MAGE) {
                    const Vec to = foe[HIGH].pos + Vec{0, 0, 1.2f} - s.pos;
                    s.vel = unit(to) * 24;
                    s.ours = true;
                    s.age = 0;
                    ++reflected;
                    sound(CLASH, s.pos, 1);
                    continue;
                }
                me.stamina -= 22;
                if (me.stamina <= 0) { me.stamina = 0; me.stagger = 1; me.guard = 0; }
                sound(BLOCK, s.pos, 1);
                player = false;
                wall = true;
            }
            if (man) wounded(*man, man->kind == Soldier::MAGE ? 80 : 200, true, s.pos - dir * 3, true);
            if (man || wall || player || mate) {
                blast[nextBlast++ % BLASTS] = {s.pos, 0, .7f};
                sound(THUNK, s.pos, 1);
                if (player) { hurt(17); shake = fmaxf(shake, .5f); }
                s.live = false;
            }
            continue;
        }
        if (s.kind == Shaft::BOLT) {
            if (int(s.age * 24) != int((s.age - dt) * 24)) smoke(s.pos, {0, 0, .2f}, .5f, .5f, 0xff3a70c0);
            if (wall || player || mate) {
                blast[nextBlast++ % BLASTS] = {s.pos, 0, .7f};
                const float d = length(s.pos - me.pos - Vec{0, 0, 1});
                shake = fmaxf(shake, clamp(1 - d / 8, 0, .6f));
                sound(THUNK, s.pos, 1);
                if (player) hurt(16); else if (d < 1.6f) hurt(6);
                s.live = false;
            }
            continue;
        }
        if (player) {
            hurt(s.kind == Shaft::LANCE ? 22 : 12);
            sound(THUNK, me.pos, .8f, false);
            s.live = false;
            continue;
        }
        if (mate) {
            Soldier &w = squad[WHITLOCK];
            w.health -= 14;
            if (w.health <= 0) { w.down = 7; say(story::DOWNED); }
            s.live = false;
            continue;
        }
        if (man) {
            Soldier &f = *man;
            if (f.kind == Soldier::PRIEST && shield > .3f) {        // prallt am Schild ab
                s.vel = dir * -3;
                blast[nextBlast++ % BLASTS] = {s.pos, 0, .35f};
                once(14, SHIELD);
                continue;
            }
            const bool calm = !f.fight;
            float damage = (26 + 34 * s.power) * (head ? 2.2f : 1) * (calm ? 2 : 1) * (s.mate ? .6f : 1);
            if (f.kind == Soldier::PRIEST) { damage = fminf(damage, 75); wound += damage; }
            f.health -= damage;
            f.struck = true;
            f.swing = 0;
            f.draw *= .3f;
            smoke(s.pos, {0, 0, .3f}, .35f, .25f, 0xff8a2418);
            sound(THUNK, s.pos, 1);
            f.side = dot(dir, {cosf(f.yaw), sinf(f.yaw)}) < 0 ? 1 : -1;
            if (f.health <= 0) {
                if (s.mate) ++mateHits; else ++foesDown;
                if (calm && !alarm[f.group]) ++silent;
                f.cool = f.speed = 0;
                if (f.kind != Soldier::PRIEST && random() < .5f) sound(HURT, f.pos, .6f);
            } else {
                f.alert = 1;
                f.fight = true;
            }
            s.in = int8_t(man - foe);
            s.stuck = true;
            s.age = 0;
            // im Körper: Lage im Bezug auf den Gegner merken
            const float c = cosf(f.yaw), q = sinf(f.yaw);
            const Vec p = s.pos + dir * .12f - f.pos;
            s.pos = {p.x * c + p.y * q, p.y * c - p.x * q, p.z};
            s.vel = {dir.x * c + dir.y * q, dir.y * c - dir.x * q, dir.z};
            continue;
        }
        if (beast) {
            Dino &d = *beast;
            d.health -= (24 + 30 * s.power) * (head ? 2 : 1);
            d.flinch = 1;
            smoke(s.pos, {0, 0, .3f}, .35f, .25f, 0xff8a2418);
            sound(THUNK, s.pos, 1);
            if (d.health <= 0) { d.mood = DEAD; ++kills; sound(SCREECH, d.pos, .8f); }
            else if (d.mood == ROAM) { d.mood = STALK; d.timer = 1; }
            s.live = false;
            continue;
        }
        if (wall) {
            s.stuck = true;
            s.age = 0;
            s.vel = dir;
            sound(THUNK, s.pos, .7f);
            // Der Einschlag macht Wachen in der Nähe aufmerksam
            if (s.ours) for (Soldier &f : foe) if (living(f) && !f.fight && flat(f.pos, s.pos) < 7) f.alert = fmaxf(f.alert, .55f);
        }
    }
    // Aus Gefallenen werden die Pfeile zu Fundstücken auf dem Boden
    for (Shaft &s : shaft) if (s.live && s.stuck && s.in >= 0) {
        const Soldier &f = foe[s.in];
        if (f.active && f.health > 0) continue;
        if (f.active && f.fall < .5f) continue;
        const float a = f.yaw + (s.roll - 3) * .2f;
        s.in = -1;
        s.kind = Shaft::ARROW;
        s.pos = grounded(f.pos + Vec{cosf(a), sinf(a)} * .7f);
        s.vel = unit(Vec{cosf(a), sinf(a), -1.4f});
        s.age = 0;
    }
}

void Game::bow(const Input &in, float dt) {
    if (!me.bow) return;
    if (me.cool > 0 || me.arrows <= 0) { me.draw = approach(me.draw, 0, dt * 6); return; }
    if (in.fire) { me.draw = approach(me.draw, 1, dt * 1.35f); return; }
    if (me.draw > .22f) {
        const float power = me.draw, wide = mix(.03f, .003f, me.zoom * .5f + power * .5f);
        const Vec dir = forward(), right{sinf(me.yaw), -cosf(me.yaw)};
        // die Flugbahn beginnt so, dass sie auf 25 m durch das Fadenkreuz geht
        const float speed = FASTEST * (.35f + .65f * power);
        const Vec from = eye() + dir * .5f + right * .05f - Vec{0, 0, .04f};
        Vec v = unit(eye() + dir * 25 - from + right * ((random() - .5f) * wide * 25) + Vec{0, 0, (random() - .5f) * wide * 25}) * speed;
        v.z += FALLING * 12.5f / speed;
        loose(Shaft::ARROW, from, v, true, false, power);
        --me.arrows;
        ++arrowsOut;
        me.kick = 1;
        me.cool = .42f;
        noise = fmaxf(noise, 9);
    }
    me.draw = 0;
}

// --------------------------------------------------------------------- Krieger

bool Game::sees(const Soldier &f) const {
    const Vec to = eye() - f.pos;
    const float d = sqrtf(to.x * to.x + to.y * to.y);
    if (d > (me.hidden ? 3.5f : me.crouched ? 15.f : 34.f)) return false;
    if (d > 3 && fabsf(wrap(atan2f(to.y, to.x) - f.yaw)) > 1.15f) return false;
    const Vec o = f.pos + Vec{0, 0, 1.55f}, l = eye() - o;
    const float r = length(l);
    return world.trace(o, l * (1 / r), r) > r - .8f;
}

void Game::warrior(Soldier &f, float dt) {
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    auto stride = [&](Vec to, float speed) {
        const float gap = flat(to, f.pos);
        f.speed = approach(f.speed, gap < .5f ? 0 : speed, dt * 10);
        if (f.speed < .05f) return;
        const float a = atan2f(to.y - f.pos.y, to.x - f.pos.x);
        Vec next = f.pos + Vec{cosf(a), sinf(a)} * (f.speed * dt);
        world.push(next, .4f);
        // am Rand eines Absatzes nicht hinunterspringen
        const float drop = f.pos.z - world.height(next.x, next.y);
        const bool wall = !world.passable(f.pos, next) || (world.onMound(next.x, next.y) && drop > .8f);
        f.stuck = wall || flat(next, f.pos) < f.speed * dt * .3f ? f.stuck + dt : 0;
        if (!wall) { f.pos.x = next.x; f.pos.y = next.y; }
        f.phase += f.speed * dt / mix(1.4f, 2.5f, clamp((f.speed - 1.8f) / 3, 0, 1));
        f.phase -= floorf(f.phase);
    };
    f.swing = fmaxf(f.swing - dt * 1.8f, 0);
    f.cool -= dt;
    const Vec o = f.pos + Vec{0, 0, 1.5f};
    const float dist = flat(f.pos, me.pos);
    if (!f.fight) {
        // Wache: schaut sich um, wird erst stutzig, dann schlägt sie Alarm
        f.speed = approach(f.speed, 0, dt * 8);
        f.draw = 0;
        const bool seen = sees(f);
        const bool heard_ = noise > dist && !me.hidden;
        if (seen) f.alert += dt * mix(2.6f, .7f, clamp(dist / 30, 0, 1));
        else if (heard_) f.alert += dt * (noise > 60 ? 4.f : .5f);
        else f.alert = fmaxf(f.alert - dt * .12f, 0);
        if (f.alert > .35f) face(atan2f(me.pos.y - f.pos.y, me.pos.x - f.pos.x), 1.6f);
        else face(f.watch + sinf(time * .35f + f.phase * 6) * .7f, .8f);
        f.ready = approach(f.ready, f.alert > .35f ? 1 : 0, dt * 2);
        // ein Gefallener in Sichtweite
        for (const Soldier &q : foe) if (q.active && q.health <= 0 && q.group == f.group && q.down > .6f && q.down < 6 && flat(q.pos, f.pos) < 9 &&
            fabsf(wrap(atan2f(q.pos.y - f.pos.y, q.pos.x - f.pos.x) - f.yaw)) < 1) f.alert = fmaxf(f.alert, .5f);
        if (f.alert >= 1 || alarm[f.group]) { raise(f.group); f.fight = true; }
        return;
    }
    f.alert = 1;
    const Vec chest = me.pos + Vec{0, 0, me.eye * .72f};
    const float yaw = atan2f(chest.y - o.y, chest.x - o.x);
    const Vec look = chest - o;
    const float l = length(look);
    const bool clear = l < 60 && world.trace(o, look * (1 / l), l) > l - 1;
    f.pitch = approach(f.pitch, atan2f(look.z, fmaxf(dist, .5f)), dt * 3);
    f.ready = approach(f.ready, 1, dt * 3);
    const bool mound = world.onMound(f.pos.x, f.pos.y);

    if (f.kind == Soldier::SPEAR) {
        if (dist < 2.4f) {                          // zustechen
            f.speed = approach(f.speed, 0, dt * 14);
            f.draw = approach(f.draw, 0, dt * 4);
            face(yaw, 7);
            if (f.cool <= 0 && f.swing <= 0) { f.swing = 1; f.cool = 1.5f + random() * .6f; f.struck = false; }
            if (f.swing > .55f && f.swing - dt * 1.8f <= .55f && !f.struck && fabsf(f.pos.z - me.pos.z) < 1.6f) hurt(13);
            return;
        }
        const bool may = clear && dist > 6 && dist < 26 && f.cool <= 0;
        if (may || f.draw > 0) {                    // ausholen, werfen
            f.speed = approach(f.speed, 0, dt * 14);
            face(yaw, 7);
            f.draw += dt * 1.25f;
            if (f.draw >= 1) {
                f.draw = 0;
                f.swing = .9f;
                f.cool = 3.2f + random() * 2.2f;
                const Vec lead = me.pos + Vec{0, 0, me.eye * .7f} + Vec{random() - .5f, random() - .5f, random() * .5f - .25f} * (dist * .07f);
                loose(Shaft::LANCE, o + Vec{cosf(f.yaw), sinf(f.yaw)} * .7f + Vec{0, 0, .35f}, lob(o, lead, 19), false);
            }
            return;
        }
        // auf der Treppe laufen sie herunter, sonst im Bogen heran
        const float a = yaw + (dist > 9 ? .45f * f.side : 0);
        const Vec to = mound ? me.pos : f.pos + Vec{cosf(a), sinf(a)} * fminf(dist, 6);
        stride(to, dist > 12 ? 5.4f : 3.6f);
        if (f.stuck > .7f) { f.side = -f.side; f.stuck = 0; }
        face(f.speed > 3 ? yaw : yaw, 6);
        return;
    }
    // Bogenschützen: Stellung wechseln, spannen, zielen, loslassen
    if (f.draw <= 0 && !mound && (flat(f.pos, f.aim) > .8f && f.stuck < .6f) && f.burst > 0) {
        stride(f.aim, 4.6f);
        face(atan2f(f.aim.y - f.pos.y, f.aim.x - f.pos.x), 7);
        if (flat(f.pos, f.aim) <= .9f || f.stuck >= .6f) { f.burst = 0; f.stuck = 0; f.cool = fminf(f.cool, .3f); }
        return;
    }
    f.burst = 0;
    f.speed = approach(f.speed, 0, dt * 14);
    face(yaw, 5);
    if (f.draw > 0 || (clear && dist < 55 && f.cool <= 0)) {
        f.draw = fminf(f.draw + dt * .85f, 1);
        if (f.draw < 1) return;
        if (!clear) { f.cool = .5f; f.draw = 0; return; }
        f.draw = 0;
        f.cool = 1.6f + random() * 2.4f;
        const float speed = 32, t = dist / speed;
        // halb vorhalten: wer in Bewegung bleibt, wird selten getroffen
        const Vec ran = me.pos - crumb[crumbs > 1 ? crumbs - 2 : 0];
        Vec to = chest + (crumbs > 1 && flat(me.pos, crumb[crumbs - 1]) > .2f ? unit({ran.x, ran.y, 0}) * (t * 1.6f) : Vec{});
        const bool mate = random() < .3f && squad[WHITLOCK].down <= 0 && vale != PRIEST;
        if (mate) to = squad[WHITLOCK].pos + Vec{0, 0, 1.1f};
        to = to + Vec{random() - .5f, random() - .5f, (random() - .5f) * .6f} * (.35f + dist * .055f);
        loose(Shaft::ARROW, o + Vec{cosf(f.yaw), sinf(f.yaw)} * .6f, lob(o, to, speed), false);
        if (!mound && random() < .6f) {             // danach ein Stück zur Seite
            const float a = yaw + f.side * 1.5f + (dist > 24 ? -.7f : dist < 9 ? .9f : 0) * f.side, r = 4 + random() * 4;
            f.aim = grounded(f.pos + Vec{cosf(a), sinf(a)} * r);
            f.side = -f.side;
            f.burst = 1;
            f.stuck = 0;
        }
    } else if (!clear && !mound && f.cool <= -1.5f) {
        f.aim = grounded(f.pos + Vec{cosf(yaw + f.side * .6f), sinf(yaw + f.side * .6f)} * 6);
        f.side = -f.side;
        f.burst = 1;
        f.stuck = 0;
        f.cool = 0;
    }
}

// Drei Phasen. In der zweiten und dritten steht erst ein Schild, bis die
// gerufenen Krieger gefallen sind.
void Game::priest(Soldier &f, float dt) {
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    const Vec chest = me.pos + Vec{0, 0, me.eye * .72f}, hand = f.pos + Vec{cosf(f.yaw), sinf(f.yaw)} * .6f + Vec{0, 0, 2.0f};
    face(atan2f(chest.y - f.pos.y, chest.x - f.pos.x), 4);
    f.ready = 1;
    f.swing = fmaxf(f.swing - dt * 1.4f, 0);
    const int guards = standing(3) - (f.health > 0);
    const int now = f.health < 200 ? 2 : f.health < 400 ? 1 : 0;
    if (now > phase) {
        phase = now;
        shield = 1;
        f.swing = 1;
        chant = 2.2f;
        say(CURSE);
        sound(CHANT, f.pos, 1);
        flare = .5f;
        static constexpr Post call[] = {{236, 343, 1.57f, true, 3}, {244, 343, 1.57f, true, 3}, {233, 352, 0, false, 3}};
        for (int k = 0; k < 2 + (phase > 1); ++k) {
            post(call[k], true);
            for (Soldier &q : foe) if (q.group == 3 && q.kind != Soldier::PRIEST) q.health = fminf(q.health, 45);
            const Vec at = grounded({call[k].x, call[k].y});
            blast[nextBlast++ % BLASTS] = {at + Vec{0, 0, 1}, 0, 1.2f};
            for (int n = 0; n < 4; ++n) smoke(at + Vec{random() - .5f, random() - .5f, random()}, {0, 0, 1.2f}, 1.2f, 1, 0xff3a70c0);
        }
    }
    if (shield > 0 && guards <= 0 && (chant -= dt) <= 0) shield = fmaxf(shield - dt * 2, 0);
    // Zauber: Stab heben, dann ein bis drei Blitze
    if ((cast -= dt) <= 0) {
        if (volley <= 0) { volley = phase == 0 ? 1 : phase == 1 ? 2 : 3; f.swing = 1; cast = .75f; f.draw = 1; return; }
        --volley;
        const float dist = length(chest - hand), speed = 13 + phase * 2;
        Vec to = chest + Vec{random() - .5f, random() - .5f, (random() - .5f) * .5f} * (dist * .10f);
        loose(Shaft::BOLT, hand, unit(to - hand) * speed, false);
        cast = volley > 0 ? .38f : phase == 0 ? 2.4f : phase == 1 ? 2.1f : 1.7f;
        f.draw = volley > 0;
    }
    // springt durch den Raum, wenn es ihm zu heiß wird
    if ((blink -= dt) <= 0 || wound > 130) {
        wound = 0;
        blink = 5.5f - phase + random() * 2;
        static constexpr Vec spot[] = {{240, 352.5f}, {233.5f, 349}, {246.5f, 349}, {237, 360}, {243.5f, 360}, {240, 347}};
        int k = int(random() * 6) % 6;
        while (flat(spot[k], f.pos) < 2 || flat(spot[k], me.pos) < 4) k = (k + 1) % 6;
        for (int n = 0; n < 5; ++n) smoke(f.pos + Vec{random() - .5f, random() - .5f, random() * 2}, {0, 0, .6f}, .8f, .8f, 0xff3a70c0);
        blast[nextBlast++ % BLASTS] = {f.pos + Vec{0, 0, 1.2f}, 0, .8f};
        f.pos = grounded(spot[k]);
        blast[nextBlast++ % BLASTS] = {f.pos + Vec{0, 0, 1.2f}, 0, .8f};
        sound(TEARING, f.pos, .9f);
        cast = fmaxf(cast, .6f);
        for (Shaft &s : shaft) if (s.in == HIGH) s.live = false;
    }
}

void Game::warriors(float dt) {
    for (Soldier &f : foe) {
        if (!f.active) continue;
        f.pos.z = mix(f.pos.z, world.height(f.pos.x, f.pos.y), clamp(dt * 16, 0, 1));
        if (f.health <= 0) {
            f.fall = fminf(f.fall + dt * 2.2f, 1);
            f.ready = approach(f.ready, 0, dt * 3);
            f.draw = f.speed = 0;
            f.down += dt;
            continue;
        }
        if (f.kind == Soldier::PRIEST) priest(f, dt); else warrior(f, dt);
    }
    for (int a = 0; a < FOES; ++a) for (int b = 0; b < a; ++b) if (living(foe[a]) && living(foe[b]) && foe[a].kind != Soldier::PRIEST && foe[b].kind != Soldier::PRIEST) {
        const float g = flat(foe[a].pos, foe[b].pos);
        if (g < .01f || g > .9f) continue;
        const Vec d = (foe[a].pos - foe[b].pos) * (dt * 1.5f / g);
        const Vec p = foe[a].pos + d, q = foe[b].pos - d;
        if (fabsf(world.height(p.x, p.y) - foe[a].pos.z) < .5f) { foe[a].pos.x = p.x; foe[a].pos.y = p.y; }
        if (fabsf(world.height(q.x, q.y) - foe[b].pos.z) < .5f) { foe[b].pos.x = q.x; foe[b].pos.y = q.y; }
    }
}

// -------------------------------------------------------------------- Whitlock

void Game::escort(const Input &in, float dt) {
    Soldier &w = squad[WHITLOCK];
    w.flash = fmaxf(w.flash - dt, 0);
    w.cool -= dt;
    w.warn -= dt;
    if (w.down > 0) {
        w.crouch = approach(w.crouch, 1, dt * 5);
        w.ready = approach(w.ready, 0, dt * 4);
        w.speed = w.draw = 0;
        if ((w.down -= dt) <= 0) { w.health = 60; if (lineTime <= 0) say(story::BACK); }
        return;
    }
    if (w.health < 60) w.health += 3 * dt;
    trail();
    // Ziele: wer kämpft. Wachen lässt er in Ruhe, das Schleichen gehört dem Spieler.
    const Vec eye = w.pos + Vec{0, 0, 1.5f - w.crouch * .5f};
    Vec mark{};
    bool found = false;
    float best = w.kind == Soldier::ARCHER ? 38 : 45;
    auto consider = [&](Vec at) {
        const float r = flat(at, w.pos);
        if (r >= best) return;
        const Vec to = at - eye;
        const float l = length(to);
        const Vec dir = to * (1 / l), him = me.pos + Vec{0, 0, 1.2f} - eye;
        const float along = dot(him, dir);
        if (along > 0 && along < l && length(him - dir * along) < .9f) return;
        if (world.trace(eye, dir, l) > l - 1) { best = r; mark = at; found = true; }
    };
    for (const Soldier &f : foe) if (living(f) && f.fight && !(f.kind == Soldier::PRIEST && shield > 0)) consider(f.pos + Vec{0, 0, 1.15f});
    for (const Dino &d : dino) if (d.active && d.mood != DEAD && d.mood != ROAM) consider(d.pos + Vec{0, 0, .9f});
    const bool dry = w.kind == Soldier::RIFLEMAN && (vale == TAKE_BOW || vale == ARRIVE);
    if (dry) found = false;
    w.crouch = approach(w.crouch, in.crouch ? 1 : 0, dt * 3);
    w.ready = approach(w.ready, found ? 1 : 0, dt * 4);
    const float gap = flat(w.pos, me.pos);
    float want = 0;
    if (gap > (w.speed > .1f ? 4.2f : 6.5f)) want = gap > 13 ? 6.6f : gap > 8 ? 4.4f : 2.6f;
    if (found && gap < 16) want = gap > 9 ? 2.2f : 0;
    if (w.crouch > .5f) want = fminf(want, 2);
    follow(w, in, want, gap, found, dt);
    if (!found) { w.pitch = approach(w.pitch, 0, dt * 2); w.draw = approach(w.draw, 0, dt * 3); return; }
    const Vec to = mark - eye;
    const float yaw = atan2f(to.y, to.x);
    w.yaw = wrap(w.yaw + clamp(wrap(yaw - w.yaw), -6 * dt, 6 * dt));
    w.pitch = approach(w.pitch, atan2f(to.z, best), dt * 3);
    const bool aimed = w.ready >= 1 && fabsf(wrap(yaw - w.yaw)) < .12f;
    if (w.kind == Soldier::ARCHER) {
        if (w.cool > 0) { w.draw = 0; return; }
        w.draw = approach(w.draw, 1, dt * .9f);
        if (w.draw < 1 || !aimed) return;
        w.draw = 0;
        w.cool = 1.2f + random() * 1.6f;
        const Vec at = mark + Vec{random() - .5f, random() - .5f, (random() - .5f) * .7f} * (best * .055f);
        loose(Shaft::ARROW, eye + Vec{cosf(w.yaw), sinf(w.yaw)} * .6f, lob(eye, at, 40), true, true, .6f);
        return;
    }
    if (!aimed || w.cool > 0) return;
    w.cool = .8f + random() * .9f;
    w.flash = .06f;
    sound(SHOT, w.pos, .7f);
    if (random() > .4f) return;
    for (Soldier &f : foe) if (living(f) && flat(f.pos, mark) < .1f) {
        f.health -= 22;
        smoke(mark, {0, 0, .4f}, .35f, .3f, 0xff8a2418);
        if (f.health <= 0) ++mateHits;
    }
}

// -------------------------------------------------------------------- Handlung

void Game::stepValley(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    movePlayer(in, dt);
    bow(in, dt);
    warriors(dt);
    for (Dino &d : dino) think(d, dt);
    escort(in, dt);
    shafts(dt);
    // Körbe voller Pfeile
    for (int k = 0; k < SITE_COUNT; ++k) if (SITES[k].kind == BASKET && !basket[k] && me.bow && me.arrows < 30 && flat(me.pos, {SITES[k].x, SITES[k].y}) < 1.7f) {
        basket[k] = true;
        me.arrows = me.arrows + 10 < 30 ? me.arrows + 10 : 30;
        me.health = fminf(me.health + 25, 100);
        sound(RELOAD, me.pos, .5f, false);
    }
    if (me.bow && me.arrows <= 0 && vale >= SNEAK) {        // nie ganz ohne: Reste im Köcher
        if ((wound == 0 || vale != PRIEST) && int(time * .25f) != int((time - dt) * .25f)) { me.arrows = 2; if (lineTime <= 0) once(16, FEW); }
        else if (vale == PRIEST && int(time * .25f) != int((time - dt) * .25f)) me.arrows = 2;
    }
    switch (vale) {
        case ARRIVE:
            if (stageTime > 2.5f) once(0, DRUMS);
            if (stageTime > 9) once(1, LAST);
            if (me.pos.y > 104 || alarm[0]) enterValley(HUNTERS);
            break;
        case HUNTERS:
            if (me.clip <= 0 && stageTime > 3) enterValley(TAKE_BOW);
            else if (standing(0) == 0) enterValley(TAKE_BOW);
            break;
        case TAKE_BOW:
            if (flat(me.pos, BOW) < 1.9f) { sound(RELOAD, me.pos, .8f, false); enterValley(SNEAK); }
            break;
        case SNEAK:
            if (stageTime > 6 && flat(me.pos, GATE) < 34) once(3, QUIET);
            if (stageTime > 10 && flat(me.pos, GATE) < 22 && !alarm[1]) once(4, TAME);
            if (me.pos.y > 278) {
                for (const Post &p : POSTS) if (p.group == 2) post(p, false);
                me.health = fmaxf(me.health, 80);
                enterValley(CLIMB);
            }
            break;
        case CLIMB:
            if (me.pos.y > PYRAMID.foot - 4) raise(2);
            if (alarm[2]) once(5, VOLLEY);
            if (me.pos.z > PYRAMID.ground + PYRAMID.height - .6f && me.pos.y > PYRAMID.y - PYRAMID.top + .8f) {
                Soldier &f = foe[HIGH];
                f = Soldier{};
                f.who = ENEMY; f.kind = Soldier::PRIEST; f.group = 3; f.active = true; f.health = 600;
                f.pos = f.aim = grounded({240, 352.5f});
                f.yaw = -PI / 2;
                if (me.arrows < 14) me.arrows = 14;
                enterValley(PRIEST);
            }
            break;
        case PRIEST:
            if (stageTime > 4.5f) once(6, ANSWER);
            if (foe[HIGH].health <= 0 && foe[HIGH].fall >= 1) {
                for (Soldier &f : foe) if (living(f)) f.health = 0;      // mit ihm verlieren sie die Kraft
                flare = 1;
                shake = .8f;
                sound(BOOM, RIFT, .8f);
                enterValley(RIFT_OPEN);
            }
            break;
        case RIFT_OPEN: {
            const float d = flat(me.pos, RIFT);
            white = clamp(1 - (d - 1.6f) / 7, 0, 1);
            if (d < 1.7f) enterValley(DONE);
            break;
        }
        default: break;
    }
}
