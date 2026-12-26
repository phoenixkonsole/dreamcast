// Ablauf von Kapitel 5: im Nebel an den Rotröcken vorbei, die Steinmauer, die
// Batterie auf dem Hügel, der Angriff in Linie und das Pulver in der Kirche.
#include "game.h"

using namespace war;

static Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }
static bool living(const Soldier &f) { return f.active && f.health > 0; }
static float angle(Vec from, Vec to) { return atan2f(to.y - from.y, to.x - from.x); }
static Vec heading(float a) { return {cosf(a), sinf(a)}; }
constexpr int ADA_AT = 6, THEIRS = 7, CAPTAIN = Game::ARTUS, LEAD = Game::HIGH;     // Plätze in foe: 0..5 eigene, 7..15 Rotröcke, dann Reed und ihr Offizier
constexpr float LOAD_TIME = 7.5f;

int Game::foesLeft() const {
    int n = 0;
    for (const Soldier &f : foe) n += living(f) && !f.ours && f.kind != Soldier::FOLK;
    return n;
}

void Game::veil(Vec at, float size, float life) { bank[nextBank++ % BANKS] = {at, 0, life, size}; }

// Punkt auf der Landstraße nach s Metern
Vec Game::onRoad(float s, float side) const {
    constexpr int n = sizeof ROAD / sizeof *ROAD;
    int k = 0;
    while (k + 2 < n && s > flat(ROAD[k], ROAD[k + 1])) s -= flat(ROAD[k], ROAD[k + 1]), ++k;
    const Vec d = unit(ROAD[k + 1] - ROAD[k]);
    return ROAD[k] + d * s + Vec{d.y, -d.x} * side;
}

// ------------------------------------------------------------------ Kompanien

void Game::arrange(int c, Vec at, float yaw, bool ours, int men, int files) {
    Company &q = company[c];
    q = Company{};
    q.pos = q.goal = grounded(at);
    q.yaw = yaw;
    q.order = STAND;
    q.ours = ours;
    q.start = q.left = men;
    q.clock = random() * 2;
    const Vec f = heading(yaw), r{f.y, -f.x};
    for (int k = 0; k < MEN; ++k) {
        Extra &e = extra[c * MEN + k];
        e = Extra{};
        e.active = k < men;
        e.ours = ours;
        e.phase = random();
        e.post = {(k % files - (files - 1) * .5f) * .86f, (k / files) * 1.3f};
        e.pos = grounded(q.pos + r * (e.post.x + (random() - .5f) * .16f) - f * e.post.y);
    }
}

void Game::rout(int c) {
    Company &q = company[c];
    if (q.order == ROUT || q.order == GONE) return;
    q.order = ROUT;
    q.clock = 0;
    q.engaged = false;
    ++breaks;
    sound(SHOUT, q.pos, 1);
}

// Fliegt eine Kugel aus dieser Richtung über die Deckung?
bool Game::exposed(Vec from) const {
    const Vec to = eye() - Vec{0, 0, .12f} - from;
    const float d = length(to);
    return d < 2 || world.trace(from, to * (1 / d), d) > d - .5f;
}

void Game::salvo(int c) {
    Company &q = company[c];
    const Vec f = heading(q.yaw), r{f.y, -f.x};
    const bool led = q.ours || c != 1 || living(foe[LEAD]);
    sound(MUSKETS, q.pos, 1);
    for (int k = 0; k < 4; ++k) veil(q.pos + r * ((k - 1.5f) * 4.4f) + f * 2.2f + Vec{0, 0, 1.2f}, 2.7f + random(), 13 + random() * 6);
    // die nächste feindliche Kompanie
    int best = -1;
    float least = 100;
    for (int k = 0; k < COMPANIES; ++k) {
        const Company &o = company[k];
        if (o.order == GONE || o.order == ROUT || o.ours == q.ours || o.left <= 0) continue;
        const float d = flat(o.pos, q.pos);
        if (d < least) { least = d; best = k; }
    }
    if (best >= 0) {
        int falls = int((1.2f + random() * 2.6f) * (led ? 1 : .5f) * (q.ours && field == HOLD ? .7f : 1));
        for (int tries = 0; falls > 0 && tries < 40; ++tries) {
            Extra &e = extra[best * MEN + int(random() * 999) % MEN];
            if (!e.active || e.fall > 0 || e.post.y > 2) continue;
            e.fall = .01f + random() * .2f;
            --falls;
        }
        if (least < 60) sound(random() < .5f ? AGONY2 : AGONY, company[best].pos, .5f);
    }
    // eigene Leute und der Spieler
    if (q.ours) return;
    for (int k = 0; k < THEIRS - 1; ++k) if (living(foe[k]) && flat(foe[k].pos, q.pos) < 80 && random() < (field == HOLD ? .06f : .10f)) { foe[k].health = 0; foe[k].side = 1; sound(AGONY2, foe[k].pos, .8f); }
    const float d = flat(q.pos, me.pos), off = fabsf(wrap(angle(q.pos, me.pos) - q.yaw));
    if (d > 95 || off > .75f || me.gunner) return;
    for (int k = 0; k < 3; ++k) {                           // Splitter und Erde rings um ihn
        const Vec at = grounded(me.pos + Vec{random() * 5 - 2.5f, WALL_Y - me.pos.y < 8 && WALL_Y > me.pos.y ? WALL_Y + .4f - me.pos.y : random() * 5 - 1});
        smoke(at + Vec{0, 0, .7f + random() * .5f}, {random() - .5f, random() - .5f, 1.5f}, .7f, .4f, 0xffa09a8c);
    }
    sound(WHISTLE, me.pos + Vec{1, 1, 1}, .0f);
    if (random() < clamp(1.15f - d / 90, .25f, .9f) * (led ? 1 : .5f) * (field == ADVANCE ? me.crouched ? .12f : .30f : 1) && exposed(q.pos + Vec{0, 0, 1.5f})) { hurt(field == ADVANCE ? 18 + random() * 10 : 30 + random() * 16); shake = fmaxf(shake, .5f); }
}

void Game::companies(float dt) {
    for (int c = 0; c < COMPANIES; ++c) {
        Company &q = company[c];
        if (q.order == GONE) continue;
        q.clock += dt;
        const Vec f = heading(q.yaw), r{f.y, -f.x};
        auto turn = [&](Order o) { q.order = o; q.clock = 0; };
        const bool column = field == WAKE;
        switch (q.order) {
            case MARCH: {
                if (column) break;
                const float gap = flat(q.pos, q.goal);
                if (gap < .3f) { turn(STAND); break; }
                q.pos = grounded(q.pos + (q.goal - q.pos) * (fminf(q.pace * dt, gap) / gap));
                break;
            }
            case STAND: if (q.engaged && q.clock > 1.2f) { q.fired = false; turn(READY); } break;
            case READY: if (q.clock > (!q.ours && c == 1 && !living(foe[LEAD]) ? 5.5f : 1.6f)) turn(PRESENT); break;
            case PRESENT: if (q.clock > 1.7f) { turn(FIRE); salvo(c); } break;
            case FIRE: if (q.clock > .8f) turn(LOAD); break;
            case LOAD: if (q.clock > LOAD_TIME + (c % 3) * .8f) turn(STAND); break;
            case ROUT: if (q.clock > 16) { q.order = GONE; for (int k = 0; k < MEN; ++k) if (extra[c * MEN + k].fall <= 0) extra[c * MEN + k].active = false; } break;
            default: break;
        }
        q.left = 0;
        for (int k = 0; k < MEN; ++k) {
            Extra &e = extra[c * MEN + k];
            if (!e.active) continue;
            if (e.fall > 0) {
                if (e.fall < .5f && e.fall + dt >= .5f && k + FILES < MEN && !column) {      // der Hintermann rückt auf
                    Extra &b = extra[c * MEN + k + FILES];
                    if (b.active && b.fall <= 0) { const Vec p = e.post; e.post = b.post; b.post = p; }
                }
                e.fall += dt;
                continue;
            }
            ++q.left;
            Vec to;
            float speed = q.pace * 1.35f + .4f;
            if (column) to = onRoad(q.clock * q.pace + q.goal.x - e.post.y, e.post.x);
            else if (q.order == ROUT) { to = e.pos + f * -8 + r * ((e.phase - .5f) * 5); speed = 4.6f + e.phase * 1.8f; }
            else to = q.pos + r * e.post.x - f * e.post.y;
            // um den Spieler bleibt Platz, dort stehen die richtigen Leute
            const float close = flat(to, me.pos), room = field == ADVANCE ? 4.5f : 3;
            if (!column && close < room) to = me.pos + (to - me.pos) * (room / fmaxf(close, .1f));
            const float gap = flat(e.pos, to);
            if (gap > (e.speed > .1f ? .12f : .45f)) {
                e.speed = approach(e.speed, column ? q.pace : fminf(speed, .8f + gap * 2), dt * 8);
                const Vec next = e.pos + (to - e.pos) * (fminf((column ? 9 : e.speed) * dt, gap) / gap);
                e.pos.x = next.x;
                e.pos.y = next.y;
                e.phase += e.speed * dt / 1.5f;
                e.phase -= floorf(e.phase);
            } else e.speed = approach(e.speed, 0, dt * 8);
            e.pos.z = world.height(e.pos.x, e.pos.y);
        }
        if (!column && q.order != ROUT && q.left < q.start * (q.ours ? .1f : field == GUNS ? .48f : .40f)) { if (q.ours) q.engaged = false; else rout(c); }
    }
    for (Bank &b : bank) if (b.age < b.life) { b.age += dt; b.pos = b.pos + Vec{.55f, .18f, .05f} * dt; }
}

// ------------------------------------------------------------------ einzelne Leute

void Game::discharge(Soldier &f, Vec at) {
    const Vec o = f.pos + Vec{0, 0, 1.45f - f.crouch * .4f}, d = unit(at - o);
    f.flash = .1f;
    f.cool = LOAD_TIME - 1.5f + random() * 3;
    sound(MUSKETSHOT, f.pos, .8f);
    for (int k = 0; k < 2; ++k) smoke(o + d * (1.3f + k * .7f), d * (1.6f - k) + Vec{.3f, 0, .3f}, 2.6f + random(), .75f + k * .3f, 0xffd8d8d4);
}

void Game::musketeer(Soldier &f, int self, float dt) {
    auto face = [&](float want, float rate) { f.yaw = wrap(f.yaw + clamp(wrap(want - f.yaw), -rate * dt, rate * dt)); };
    f.flash = fmaxf(f.flash - dt, 0);
    f.warn = fmaxf(f.warn - dt * 3, 0);
    if (f.stun > 0) { f.stun -= dt; f.speed = approach(f.speed, 0, dt * 14); f.swing = 0; return; }
    const Company &rank = company[1];
    if (f.group == 1 && rank.order != GONE) {               // im ersten Glied, auf Befehl
        const float gap = flat(f.aim, f.pos);
        march(f, f.aim, gap > 2 ? 3 : rank.pace + .1f, dt);
        face(f.speed > .3f && gap > 1 ? angle(f.pos, f.aim) : rank.yaw, 4);
        const bool up = rank.order == PRESENT || (rank.order == FIRE && !f.struck);
        if (f.kind == Soldier::OFFICER) { f.draw = approach(f.draw, rank.order == READY || rank.order == PRESENT ? 1 : 0, dt * (rank.order == FIRE ? 9 : 3)); return; }
        f.ready = approach(f.ready, up ? 1 : 0, dt * 4);
        f.draw = rank.order == LOAD ? clamp(rank.clock / LOAD_TIME, .01f, 1) : 0;
        if (rank.order == FIRE && !f.struck && rank.clock > f.phase * .5f) {
            f.struck = true;
            discharge(f, f.pos + heading(f.yaw) * 20 + Vec{0, 0, 1.4f});
        }
        if (rank.order != FIRE) f.struck = false;
        return;
    }
    if (f.speed < 1) f.cool -= dt;                          // geladen wird im Stehen
    f.rethink -= dt;
    Vec at;
    if (f.rethink <= 0 || !foeAt(f.mark, at)) {             // Nächster Gegner in Sicht
        f.rethink = .7f + random() * .6f;
        f.mark = -1;
        float least = f.group == 2 ? 60 : f.ours ? 75 : 55 - 18 * mist;
        const Vec o = f.pos + Vec{0, 0, 1.5f};
        auto look = [&](int8_t k, Vec p, float bonus) {
            const float d = flat(p, f.pos);
            if (d - bonus >= least) return;
            const Vec l = p + Vec{0, 0, 1.45f} - o;
            const float r = length(l);
            if (f.group != 2 && world.trace(o, l * (1 / r), r) < r - 1.2f) return;
            least = d - bonus;
            f.mark = k;
        };
        if (f.fight) {
            for (int k = 0; k < FOES; ++k) if (k != self && living(foe[k]) && foe[k].kind != Soldier::FOLK && foe[k].ours != f.ours) look(int8_t(k), foe[k].pos, k == CAPTAIN ? -12 : 0);
            if (!f.ours && !me.gunner) look(PLAYER, me.pos, me.hidden ? -30 : 6);
            if (!f.ours && squad[WHITLOCK].down <= 0) look(MATE, squad[WHITLOCK].pos, -3);
        }
    }
    const bool seen = foeAt(f.mark, at);
    const float dist = seen ? flat(at, f.pos) : 999, gap = flat(f.aim, f.pos);
    if (f.kind == Soldier::OFFICER && f.ours) {             // Reed: Säbel, geht voran, kämpft nur aus der Nähe
        f.draw = approach(f.draw, field == ADVANCE || (field == HOLD && dist < 60) ? 1 : 0, dt * 2);
        march(f, f.aim, gap > 6 ? 4.6f : 2, dt);
        face(f.speed > .4f ? angle(f.pos, f.aim) : seen ? angle(f.pos, at) : angle(f.pos, me.pos), 5);
        return;
    }
    if (seen && (f.group == 2 || (dist < 5.5f && fabsf(at.z - f.pos.z) < 1.5f && self != -2))) {       // mit dem Bajonett
        if (f.group != 2) { f.group = 2; f.alert = .3f; }
        f.ready = approach(f.ready, 0, dt * 5);
        f.draw = 0;
        face(angle(f.pos, at), 6);
        const float was = f.swing;
        f.swing = fmaxf(f.swing - dt * 1.7f, 0);
        if (was > .55f && f.swing <= .55f && dist < 2.5f) {
            if (f.mark == PLAYER) {
                if (me.stab > .05f && me.stab < .6f && fabsf(wrap(angle(me.pos, f.pos) - me.yaw)) < .7f) { sound(CLASH, me.pos, 1, false); f.stun = .8f; shake = fmaxf(shake, .3f); ++parried; }
                else { hurt(field == GUNS ? 14 : 20); sound(CUT, me.pos, .8f, false); shake = fmaxf(shake, .4f); }
            } else if (f.mark == MATE) { Soldier &w = squad[WHITLOCK]; w.health -= 14; w.warn = 1; if (w.health <= 0) w.down = 7; }
            else if (f.mark >= 0) { Soldier &q = foe[f.mark]; if (f.mark == CAPTAIN || random() < .35f) sound(CLASH, q.pos, .6f); else { q.health -= f.ours ? 34 : 45; q.warn = 1; sound(CUT, q.pos, .6f); if (q.health <= 0) { q.side = 1; sound(AGONY2, q.pos, .7f); if (f.ours) ++felled; } } }
        }
        if (dist > 1.9f) march(f, at, dist > 5 ? 5.1f : 3.4f, dt);
        else { f.speed = approach(f.speed, 0, dt * 14); if (f.swing <= 0 && (f.alert -= dt) <= 0) { f.swing = 1; f.alert = 1.5f + random() * 1.2f; sound(WHOOSH, f.pos, .4f); } }
        return;
    }
    f.draw = f.cool > 0 && f.speed < .5f ? clamp(1 - f.cool / LOAD_TIME, .01f, 1) : 0;
    if (gap > .9f && f.stuck < 1.5f) {                      // zur Stellung
        const Vec was = f.pos;
        f.ready = approach(f.ready, 0, dt * 4);
        f.crouch = approach(f.crouch, 0, dt * 4);
        march(f, f.aim, gap > 4 && !f.rally ? 4.4f : 2, dt);
        f.stuck = flat(was, f.pos) < f.speed * dt * .3f ? f.stuck + dt : 0;
        if (f.speed > .3f) face(angle(f.pos, f.aim), 7);
        return;
    }
    f.speed = approach(f.speed, 0, dt * 14);
    const bool low = f.guard > .5f;                         // kniet hinter Deckung, hebt sich zum Schuss
    f.crouch = approach(f.crouch, low && f.cool > .8f ? 1 : 0, dt * 3);
    if (!seen) { f.ready = approach(f.ready, 0, dt * 3); face(f.watch, 3); return; }
    face(angle(f.pos, at), 5);
    const bool aim = f.cool <= 0;
    f.ready = approach(f.ready, aim ? 1 : 0, dt * 2.2f);
    f.pitch = approach(f.pitch, atan2f(at.z - f.pos.z, dist), dt * 2);
    if (!aim || f.ready < 1) { f.alert = 0; return; }
    if ((f.alert += dt) < .5f + f.phase * .8f) return;      // zielt sichtbar, bevor er schießt
    f.alert = 0;
    const Vec o = f.pos + Vec{0, 0, 1.45f};
    discharge(f, at + Vec{0, 0, 1.3f});
    if (f.mark == PLAYER) {
        const float chance = clamp(.72f - dist * .008f, .15f, .7f) * (me.crouched ? .5f : 1) * (me.bob != 0 && noise > 20 ? .6f : 1);
        if (random() < chance && exposed(o)) { hurt(field == ADVANCE ? 15 + random() * 8 : 26 + random() * 10); shake = fmaxf(shake, .4f); }
        else smoke(grounded(me.pos + Vec{random() * 3 - 1.5f, random() * 3 - 1.5f}) + Vec{0, 0, .2f}, {0, 0, 1.2f}, .5f, .35f, 0xff8c8068);
    } else if (f.mark == MATE) {
        if (random() < .3f) { Soldier &w = squad[WHITLOCK]; w.health -= 24; w.warn = 1; if (w.health <= 0) { w.down = 8; say(story::DOWNED); } }
    } else if (random() < (self == -2 ? .55f : f.ours ? .3f : .22f)) {
        Soldier &q = foe[f.mark];
        if (f.mark == CAPTAIN) return;
        q.health -= self == -2 ? 80 : 55;
        q.warn = 1;
        if (q.health <= 0) { q.side = 1; sound(AGONY2, q.pos, .6f); if (f.ours) { ++felled; if (self == -2) ++helped; } }
    }
}

// ------------------------------------------------------------------ Spieler

void Game::fireMusket() {
    me.clip = 0;
    me.cool = .3f;
    me.kick = 1;
    me.flash = .09f;
    noise = 95;
    sound(MUSKETSHOT, me.pos, 1, false);
    const float wide = mix(.030f, .005f, me.zoom);
    Vec dir = forward(), o = eye();
    const Vec right{sinf(me.yaw), -cosf(me.yaw), 0};
    dir = unit(dir + right * ((random() - .5f) * wide) + Vec{0, 0, (random() - .5f) * wide});
    me.pitch = clamp(me.pitch + .035f, -1.3f, 1.3f);
    shake = fmaxf(shake, .25f);
    for (int k = 0; k < 4; ++k) smoke(o + dir * (1.3f + k * .55f) + right * .1f - Vec{0, 0, .12f}, dir * (2.6f - k * .5f) + Vec{.4f, .1f, .25f}, 2.4f + random(), .55f + k * .22f, 0xffdcdcd8);
    ++shots;
    float hit = world.trace(o, dir, 160);
    Soldier *man = nullptr;
    Extra *far = nullptr;
    Rider *horse = nullptr;
    bool head = false;
    for (Soldier &f : foe) if (living(f) && !f.ours) {
        const float tall = 1.62f - f.crouch * .5f;
        struct { float up, r; } ball[3] = {{.55f, .36f}, {tall - .45f, .38f}, {tall, .18f}};
        for (int k = 0; k < 3; ++k) {
            const Vec c = f.pos + Vec{0, 0, ball[k].up};
            const float along = dot(c - o, dir);
            if (along > 0 && along < hit && length(c - o - dir * along) < ball[k].r) { hit = along; man = &f; head = k == 2; }
        }
    }
    for (Extra &e : extra) if (e.active && !e.ours && e.fall <= 0) {
        const Vec c = e.pos + Vec{0, 0, 1.05f}, d = c - o;
        const float along = dot(d, dir);
        if (along < 3 || along >= hit) continue;
        const Vec off = d - dir * along;
        if (off.x * off.x + off.y * off.y < .16f && fabsf(off.z) < .75f) { hit = along; far = &e; man = nullptr; }
    }
    for (Rider &r : rider) if (r.active && !r.hit) {
        const Vec c = r.pos + Vec{0, 0, 1.7f};
        const float along = dot(c - o, dir);
        if (along > 0 && along < hit && length(c - o - dir * along) < .8f) { hit = along; horse = &r; man = nullptr; far = nullptr; }
    }
    const Vec at = o + dir * hit;
    if (horse) {                                            // der Reiter stürzt, das Pferd läuft weiter
        horse->hit = true;
        ++foesDown;
        ++kills;
        sound(NEIGH, horse->pos, 1);
        if (const int k = spare(THEIRS, CAPTAIN); k >= 0) { enroll(k, horse->pos, false, Soldier::MUSKET); foe[k].health = 0; foe[k].side = 1; foe[k].yaw = horse->yaw; }
    } else if (far) {
        far->fall = .01f;
        ++kills;
        sound(AGONY2, at, .5f);
        smoke(at, {0, 0, .3f}, .4f, .3f, 0xff8a2418);
    } else if (man) {
        smoke(at, {0, 0, .4f}, .35f, .3f, 0xff8a2418);
        man->health -= head ? 200 : 110;
        man->warn = 1;
        man->fight = true;
        if (man->health <= 0) { ++foesDown; ++kills; ++felled; man->side = dot(dir, heading(man->yaw)) < 0 ? 1 : -1; sound(random() < .5f ? AGONY2 : AGONY, man->pos, .8f); }
    } else if (hit < 159) smoke(at, {0, 0, 1}, .6f, .4f, 0xff9a8c70);
}

void Game::bayonet(const Input &in, float dt) {
    const bool pressed = me.pull = in.fire && !me.held;
    me.held = in.fire;
    if (me.stab > 0) {
        const float was = me.stab;
        me.stab += dt / .55f;
        if (was < .32f && me.stab >= .32f) {
            int best = -1;
            float least = 2.7f;
            for (int k = 0; k < FOES; ++k) if (living(foe[k]) && !foe[k].ours && fabsf(foe[k].pos.z - me.pos.z) < 1.6f) {
                const float d = flat(foe[k].pos, me.pos);
                if (d < least && fabsf(wrap(angle(me.pos, foe[k].pos) - me.yaw)) < .6f) { least = d; best = k; }
            }
            if (best >= 0) {
                Soldier &f = foe[best];
                f.health -= best == LEAD && field == VILLAGE ? 60 : 75;
                f.stun = .7f;
                f.warn = 1;
                sound(CUT, f.pos, 1);
                smoke(mix(eye(), f.pos + Vec{0, 0, 1.2f}, .7f), {0, 0, -.4f}, .35f, .25f, 0xff7a1410);
                shake = fmaxf(shake, .3f);
                if (f.health <= 0) { ++felled; ++kills; f.side = 1; sound(AGONY2, f.pos, .8f); }
            }
            for (Rider &r : rider) if (r.active && !r.hit && flat(r.pos, me.pos) < 3.2f) { r.hit = true; ++kills; sound(NEIGH, r.pos, 1); break; }
        }
        if (me.stab >= 1) me.stab = 0;
        return;
    }
    if (!me.armed) return;
    bool near = false;
    for (const Soldier &f : foe) near |= living(f) && !f.ours && f.kind != Soldier::FOLK && flat(f.pos, me.pos) < 2.6f && fabsf(wrap(angle(me.pos, f.pos) - me.yaw)) < .7f;
    if ((pressed && (near || me.clip == 0)) || (in.reload && (near || me.clip > 0))) { me.stab = .01f; sound(WHOOSH, me.pos, .5f, false); }
}

// ------------------------------------------------------------------ Geschütze

void Game::shell(Vec from, Vec to, bool ours) {
    for (Stone &s : stone) if (!s.live) {
        const float t = flat(from, to) / 62;
        s = {from, (to - from) * (1 / t) + Vec{0, 0, 4.9f * t}, 0, true, ours};
        return;
    }
}

void Game::blow(Vec at, bool ours) {
    explode(at, ours ? 1.7f : 1.5f);
    veil(at + Vec{0, 0, 1.2f}, 3.2f, 9);
    for (int k = 0; k < 4; ++k) smoke(at + Vec{0, 0, .3f}, {random() * 5 - 2.5f, random() * 5 - 2.5f, 5 + random() * 4}, 1.3f, .7f, 0xff5a4a34);
    int falls = 0;
    for (Extra &e : extra) if (e.active && e.fall <= 0 && e.ours != ours && flat(e.pos, at) < 6.2f && random() < .85f) { e.fall = .01f + random() * .25f; ++falls; }
    if (falls) sound(random() < .5f ? SCREAM : AGONY, at, .8f);
    if (ours) kills += falls;
    for (Soldier &f : foe) if (living(f) && f.ours != ours && f.kind != Soldier::FOLK && f.kind != Soldier::OFFICER && flat(f.pos, at) < 3.4f) { f.health = 0; f.side = 1; if (ours) ++felled; }
    const float d = flat(me.pos, at);
    if (!ours && d < 6.5f && !me.gunner) hurt((1 - d / 6.5f) * 62);
}

void Game::shells(float dt) {
    for (Stone &s : stone) if (s.live) {
        s.age += dt;
        s.vel.z -= 9.8f * dt;
        s.pos = s.pos + s.vel * dt;
        if (!s.ours && s.age > .4f && s.vel.z < 0 && s.age - dt <= flat({}, s.vel) * 0 + .4f) sound(SHELL, s.pos, 1);
        if (s.ours) for (Extra &e : extra) if (e.active && !e.ours && e.fall <= 0 && fabsf(s.pos.z - e.pos.z - 1) < 1.2f && flat(e.pos, s.pos) < 1.5f) { e.fall = .01f; ++kills; }
        if (s.pos.z < world.height(s.pos.x, s.pos.y) + .1f || (s.age > .3f && world.solid(s.pos))) { s.live = false; blow(grounded(s.pos), s.ours); }
        else if (s.age > 9) s.live = false;
    }
}

void Game::gunnery(const Input &in, float dt) {
    const float was = gunLoad;
    gunLoad = fmaxf(gunLoad - dt, 0);
    if (was > 0 && gunLoad <= 0) { sound(BLOCK, PIECE, .7f, false); if (breaks < 2 && lineTime <= 0) say(LOADED); }
    me.zoom = approach(me.zoom, in.aim ? 1 : 0, dt * 6);
    const float rate = mix(1.0f, .5f, me.zoom);
    me.yaw = GUN_YAW + clamp(wrap(me.yaw - GUN_YAW - in.turn * rate * dt - in.turnBy * rate / 2.6f), -.62f, .62f);
    me.pitch = clamp(me.pitch + in.look * rate * .5f * dt + in.lookBy * rate / 2.6f, -.26f, .08f);
    gunYaw = me.yaw;
    me.pos = grounded(PIECE - heading(gunYaw) * 2.1f + Vec{0, 0});
    me.eye = approach(me.eye, 1.75f, dt * 4);
    me.kick = fmaxf(me.kick - dt * 2.5f, 0);
    me.flash = fmaxf(me.flash - dt, 0);
    me.hurt = fmaxf(me.hurt - dt * 1.4f, 0);
    if (me.hurt <= 0 && me.health < 70) me.health += 5 * dt;
    if (in.fire && !me.held && gunLoad <= 0) {
        const Vec d = forward(), o = grounded(PIECE) + heading(gunYaw) * 1.3f + Vec{0, 0, 1.15f};
        for (Stone &s : stone) if (!s.live) { s = {o, d * 105 + Vec{0, 0, 2.2f}, 0, true, true}; break; }
        gunLoad = LOADING;
        me.kick = 1;
        me.flash = .12f;
        shake = 1;
        flare = fmaxf(flare, .5f);
        ++shots;
        sound(CANNONSHOT, PIECE, 1, false);
        for (int k = 0; k < 3; ++k) veil(o + d * (2.f + k * 2.2f), 1.7f + k * .5f, 2.4f + random());
    }
    me.held = in.fire;
}

// ------------------------------------------------------------------ Dragoner

void Game::dragoons(float dt) {
    for (int k = 0; k < RIDERS; ++k) {
        Rider &r = rider[k];
        if (!r.active) continue;
        r.speed = approach(r.speed, r.hit ? 6.f : 8.8f, dt * 5);
        const bool past = r.pos.x > me.pos.x + 8 || r.hit;
        const float want = past ? -.25f : angle(r.pos, me.pos + Vec{4, (k - 2.5f) * 1.6f});
        r.yaw = wrap(r.yaw + clamp(wrap(want - r.yaw), -1.1f * dt, 1.1f * dt));
        r.pos = grounded(r.pos + heading(r.yaw) * (r.speed * dt));
        const float was = r.phase;
        r.phase += r.speed * dt / 4.3f;
        r.phase -= floorf(r.phase);
        if (r.phase < was && k % 2 == 0) sound(GALLOP, r.pos, .8f);
        if (random() < dt * 4) smoke(r.pos + Vec{0, 0, .2f}, {0, 0, .8f}, .7f, .6f, 0xff8a8068);
        if (!r.hit && !r.king && flat(r.pos, me.pos) < 1.9f) { r.king = true; if (me.hurt < .4f) hurt(24); shake = 1; sound(CUT, me.pos, 1, false); }     // king: hat schon zugeschlagen
        for (int q = 0; q < THEIRS - 1; ++q) if (!r.hit && living(foe[q]) && flat(foe[q].pos, r.pos) < 1.4f && random() < dt * 5) { foe[q].health = 0; foe[q].side = -1; sound(AGONY2, foe[q].pos, .7f); }
        if (r.pos.x > 285) r.active = false;
    }
}

void Game::comrade5(const Input &in, float dt) {
    Soldier &w = squad[WHITLOCK];
    w.flash = fmaxf(w.flash - dt, 0);
    w.warn = fmaxf(w.warn - dt * 3, 0);
    if (w.down > 0) {
        w.crouch = approach(w.crouch, 1, dt * 5);
        w.speed = w.draw = w.ready = 0;
        if ((w.down -= dt) <= 0) w.health = 60;
        return;
    }
    if (me.gunner) {                                        // lädt das Geschütz
        w.aim = grounded(PIECE + heading(gunYaw + 1.9f) * 1.7f);
        w.fight = false;
        march(w, w.aim, 3, dt);
        w.pos.z = world.height(w.pos.x, w.pos.y);
        if (w.speed < .3f) w.yaw = wrap(w.yaw + clamp(wrap(gunYaw - w.yaw), -4 * dt, 4 * dt));
        w.crouch = approach(w.crouch, gunLoad > 1.2f ? .7f : 0, dt * 3);
        w.ready = 0;
        return;
    }
    const float gap = flat(w.pos, me.pos);
    Vec at;
    w.fight = me.armed;
    w.aim = w.pos;
    w.watch = me.yaw;
    if (w.fight && gap < 15 && field != POWDER) {
        musketeer(w, -2, dt);
        w.pos.z = world.height(w.pos.x, w.pos.y);
        if (foeAt(w.mark, at) || (w.cool > 0 && gap < 6)) return;
    }
    w.ready = approach(w.ready, 0, dt * 3);
    w.draw = 0;
    w.crouch = approach(w.crouch, in.crouch ? 1 : 0, dt * 3);
    float want = gap > (w.speed > .1f ? 2.6f : 4.5f) ? gap > 9 ? 6.6f : gap > 5 ? 4.6f : 2.6f : 0;
    if (w.crouch > .5f) want = fminf(want, 2.2f);
    follow(w, in, want, gap, false, dt);
}

// ------------------------------------------------------------------ Aufstellen

void Game::beginWar(Stage s) {
    travel(WAR);
    stage = night::OVER;
    vale = valley::NONE;
    lake = ice::NONE;
    town = city::NONE;
    chapter = 5;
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
    for (Company &q : company) q = Company{};
    for (Bank &q : bank) q = Bank{};
    for (bool &a : alarm) a = false;
    heli = Heli{};
    fires = nextBlast = nextTracer = nextShaft = nextBank = crumbs = felled = parried = breaks = phase = wave = 0;
    shake = flare = heat = white = tearSize = shield = cracks = points = ruin = gunLoad = 0;
    gunYaw = GUN_YAW;
    charging = false;
    world.lid = {};
    black = 1;
    if (s == WAKE) saidLines = 0;
    for (const Site &q : SITES) if (q.kind == CAMP5) ignite({q.x, q.y}, .6f);
    mist = s <= MUSTER ? 1 : s == HOLD ? .85f : s == WOODS || s == BATTERY ? .7f : s == GUNS ? .22f : .3f;

    me = Player{};
    const Vec at = s == WAKE ? START : s <= HOLD ? Vec{172, 188} : s == WOODS ? Vec{214, 191} : s == BATTERY ? Vec{271, 262} : s == GUNS ? Vec{287, 289} : s == ADVANCE ? Vec{190, 232} : Vec{180, 356};
    me.pos = grounded(at);
    me.yaw = s == WAKE ? 1.5f : s <= HOLD ? PI / 2 : s == WOODS ? 0 : s == BATTERY ? 1.1f : s == GUNS ? GUN_YAW : PI / 2;
    if (s >= HOLD) { me.armed = me.musket = true; me.clip = 1; me.spare = 60; }
    Soldier &w = squad[WHITLOCK];
    w.active = true;
    w.ours = true;
    w.kind = s >= HOLD ? Soldier::MUSKET : Soldier::RIFLEMAN;
    w.pos = w.aim = grounded(at + Vec{1.9f, s == WAKE ? 1.5f : -1.6f});
    w.yaw = s == WAKE ? -2.2f : me.yaw;

    if (s <= HOLD) {                                        // die Leute an der Mauer
        static constexpr float x[] = {160, 164.5f, 168.6f, 176.2f, 180.4f, 184.6f};
        for (int k = 0; k < 6; ++k) {
            enroll(k, {x[k], 198.4f}, true, Soldier::MUSKET);
            foe[k].guard = 1;
            foe[k].watch = PI / 2;
            foe[k].fight = s == HOLD;
        }
        arrange(3, {145, 197.6f}, PI / 2, true, 40);
        arrange(4, {203, 197.6f}, PI / 2, true, 40);
        enroll(ADA_AT, {176.5f, 180}, true, Soldier::FOLK);
        foe[ADA_AT].woman = true;
        foe[ADA_AT].fight = false;
    }
    if (s != WOODS && s != BATTERY && s != GUNS) {
        enroll(CAPTAIN, s <= HOLD ? Vec{170.5f, 185} : s == ADVANCE ? Vec{184, 238} : at + Vec{-2.5f, 1}, true, Soldier::OFFICER);
        foe[CAPTAIN].aim = foe[CAPTAIN].pos;
    }
    if (s == VILLAGE || s == POWDER) for (int k = 0; k < 5; ++k) { enroll(k, at + Vec{(k - 2) * 2.2f, -3.f - (k & 1)}, true, Soldier::MUSKET); }
    enterWar(s);
}

void Game::enterWar(Stage s) {
    field = s;
    stageTime = goalTime = 0;
    phase = 0;
    points = 0;
    auto redcoats = [&](int from, std::initializer_list<Vec> at, float watch, bool low) {
        for (Vec p : at) {
            enroll(from, p, false, Soldier::MUSKET);
            foe[from].watch = foe[from].yaw = watch;
            foe[from].guard = low;
            foe[from++].cool = random() * 2;
        }
    };
    switch (s) {
        case WAKE:
            for (int c = 0; c < 3; ++c) {                   // Marschkolonne zu vieren auf der Straße
                arrange(c, {60, 112}, 0, false, MEN, 4);
                company[c].order = MARCH;
                company[c].clock = 0;
                company[c].pace = 2.1f;
                company[c].goal.x = 148.f - c * 22;
                for (int k = 0; k < MEN; ++k) { Extra &e = extra[c * MEN + k]; e.pos = grounded(onRoad(company[c].goal.x - e.post.y, e.post.x)); e.speed = 2.1f; }
            }
            redcoats(THEIRS, {{136, 128}, {176, 134}}, -PI / 2, false);
            for (int k = 0; k < 2; ++k) foe[THEIRS + k].fight = false;
            break;
        case MUSTER: say(PASSWORD); break;
        case HOLD:
            me.armed = me.musket = true;
            if (squad[WHITLOCK].kind != Soldier::MUSKET) { squad[WHITLOCK].kind = Soldier::MUSKET; me.clip = 1; me.spare = 60; }
            for (int k = 0; k < 6; ++k) foe[k].fight = true;
            foe[ADA_AT].aim = grounded({166, 176});
            say(ONE);
            phase = -1;
            points = 4;
            wave = 0;
            breaks = 0;
            sound(HORN, {176, 310}, .8f);
            break;
        case WOODS:
            say(GO);
            for (Company &q : company) if (!q.ours && q.order != GONE) q.engaged = false;
            redcoats(THEIRS, {{246, 198}, {253, 206}, {266, 200}, {270, 216}, {279, 232}, {270, 240}}, 2.9f, true);
            me.health = fmaxf(me.health, 85);
            me.spare = 60;
            break;
        case BATTERY:
            say(CREW);
            for (int k = THEIRS; k < CAPTAIN; ++k) if (flat(foe[k].pos, me.pos) > 30 || !living(foe[k])) foe[k].active = false;
            {
                static constexpr Vec at[] = {{286, 289}, {287.5f, 292.6f}, {292.5f, 298}, {295, 295}, {297, 288}, {290, 286}};
                for (Vec p : at) if (const int k = spare(THEIRS, CAPTAIN); k >= 0) { redcoats(k, {p}, -2.8f, false); foe[k].cool = 1 + random() * 3; }
            }
            break;
        case GUNS:
            say(OURS_NOW);
            me.health = fmaxf(me.health, 90);
            breaks = 0;
            for (int k = 0; k < 4; ++k) {                   // vier Kompanien im Anmarsch auf die Mauer
                const int c = k == 3 ? 6 : k;
                arrange(c, {k == 3 ? 200.f : 146.f + k * 24, k == 3 ? 338.f : 306.f + k * 5}, -PI / 2, false, MEN);
                company[c].order = MARCH;
                company[c].pace = 1.35f;
                company[c].goal = grounded({company[c].pos.x, 228});
            }
            if (company[3].order == GONE) { arrange(3, {150, 197.6f}, PI / 2, true, 40); arrange(4, {198, 197.6f}, PI / 2, true, 40); }
            company[3].engaged = company[4].engaged = true;
            break;
        case ADVANCE:
            say(CHEERS);
            sound(CHEER, {176, 200}, 1);
            breaks = 0;
            me.gunner = false;
            me.spare = 60;
            for (int c = 3; c <= 5; ++c) { arrange(c, {c == 3 ? 152.f : c == 4 ? 178.f : 206.f, 236}, PI / 2, true, MEN); company[c].goal = company[c].pos; }
            for (int c = 0; c < 3; ++c) arrange(c, {150.f + c * 26, 318}, -PI / 2, false, 54);
            company[6].order = GONE;
            for (int k = 0; k < MEN; ++k) if (extra[6 * MEN + k].fall <= 0) extra[6 * MEN + k].active = false;
            for (int k = THEIRS; k < FOES; ++k) if (k != CAPTAIN) foe[k].active = false;
            for (int k = 0; k < 6; ++k) { enroll(k, {180.f + k * 1.7f + (k > 2 ? 3 : 0), 238.6f}, true, Soldier::MUSKET); foe[k].rally = true; foe[k].cool = 0; }
            if (!living(foe[CAPTAIN])) enroll(CAPTAIN, {184, 240}, true, Soldier::OFFICER);
            break;
        case VILLAGE:
            say(CHURCHED);
            me.health = fmaxf(me.health, 85);
            me.spare = 60;
            for (int k = THEIRS; k < FOES; ++k) if (k != CAPTAIN) foe[k].active = false;
            redcoats(THEIRS, {{172, 379}, {190, 382}, {200, 386}, {168, 398}, {205, 402}, {182, 404}, {195, 406}, {176, 411}}, -PI / 2, true);
            enroll(LEAD, {190, 412.5f}, false, Soldier::OFFICER);
            foe[LEAD].health = 220;
            foe[LEAD].fight = false;
            for (int k = 0; k < 5; ++k) foe[k].rally = false;
            break;
        case POWDER:
            say(FUSE);
            sound(HORN, CHURCH, .6f);
            shake = 1;
            break;
        case DONE: screen = OUTRO; screenTime = 0; card = 0; break;
        default: break;
    }
}

// Neustart im zweiten Teil des Sturms: die Reihen des Gegners sind schon gebrochen
void Game::beginStorm() {
    beginWar(ADVANCE);
    phase = 3;
    charging = true;
    me.pos = grounded({182, 303});
    squad[WHITLOCK].pos = squad[WHITLOCK].aim = grounded({184, 301});
    for (int c = 0; c < 3; ++c) { company[c].order = GONE; for (int k = 0; k < MEN; ++k) extra[c * MEN + k].active = false; }
    for (int c = 3; c <= 5; ++c) { arrange(c, {company[c].pos.x, 304}, PI / 2, true, 46); company[c].goal = grounded({company[c].pos.x, 330}); company[c].pace = 3.4f; company[c].order = MARCH; company[c].engaged = false; }
    for (int k = THEIRS; k < FOES; ++k) if (k != CAPTAIN) foe[k].active = false;
    for (int k = 0; k < 6; ++k) { foe[k].pos = foe[k].aim = grounded({176.f + k * 2, 306}); foe[k].group = 2; foe[k].fight = true; }
    foe[CAPTAIN].pos = foe[CAPTAIN].aim = grounded({178, 307});
}

// ------------------------------------------------------------------ Ablauf

void Game::stepWar(const Input &in, float dt) {
    stageTime += dt;
    goalTime += dt;
    if (field >= WOODS || (field == HOLD && phase >= 1)) mist = approach(mist, field >= ADVANCE ? .28f : field == GUNS ? .15f : field >= BATTERY ? .42f : .62f, dt * .02f);
    if (me.gunner) gunnery(in, dt);
    else {
        if (me.musket) bayonet(in, dt);
        movePlayer(in, dt);
    }
    if (field != WAKE && stageTime < 1.2f) me.health = fmaxf(me.health, 60);
    companies(dt);
    shells(dt);
    dragoons(dt);
    if (field > WAKE) { foe[CAPTAIN].health = fmaxf(foe[CAPTAIN].health, 90); if (field <= HOLD) foe[ADA_AT].health = 90; }
    fighters(dt);
    trail();
    comrade5(in, dt);
    for (Spark &q : spark) q.age += dt;

    Company &mid = company[1];
    Soldier &lead = foe[LEAD], &reed = foe[CAPTAIN];
    // Was die Offiziere rufen, richtet sich nach der mittleren Kompanie
    if (!mid.ours && (field == HOLD || field == ADVANCE) && living(lead)) {
        if (mid.order == READY && mid.clock - dt <= 0) { say(war::HALT); sound(SHOUT, mid.pos, .8f); }
        if (mid.order == PRESENT && mid.clock - dt <= 0) say(PRESENT_);
        if (field == HOLD && mid.order == PRESENT && mid.clock > .7f && mid.clock - dt <= .7f) once(9, DUCK);
    }
    auto ranks = [&](int count) {                           // die Vordersten der mittleren Kompanie als richtige Leute
        for (int k = 0; k < count; ++k) if (const int q = spare(THEIRS, CAPTAIN); q >= 0) {
            enroll(q, {mid.pos.x + (k - (count - 1) * .5f) * 1.25f, mid.pos.y - 1.7f}, false, Soldier::MUSKET);
            foe[q].group = 1;
            foe[q].watch = (k - (count - 1) * .5f) * 1.25f;
        }
        enroll(LEAD, {mid.pos.x + 7.5f, mid.pos.y - 2.6f}, false, Soldier::OFFICER);
        lead.group = 1;
        lead.watch = 7.5f;
    };
    for (int k = THEIRS; k < FOES; ++k) if (k != CAPTAIN && living(foe[k]) && foe[k].group == 1) {
        foe[k].aim = grounded({mid.pos.x + foe[k].watch, mid.pos.y - (k == LEAD ? 2.6f : 1.7f)});
        if (mid.order == ROUT || mid.order == GONE) { foe[k].group = 0; foe[k].fight = false; foe[k].aim = grounded({foe[k].pos.x, 334}); }
    }

    switch (field) {
        case WAKE: {
            if (stageTime > 1.5f) once(0, FOG);
            if (stageTime > 7) once(1, COATS);
            if (stageTime > 13) once(2, KNOW);
            // Zwei Posten am Maisfeld und die Kolonne selbst
            bool caught = false;
            for (int k = 0; k < 2; ++k) {
                Soldier &f = foe[THEIRS + k];
                if (!living(f)) continue;
                if (!f.fight) {
                    const float x = k ? 178.f + sinf(time * .13f) * 9 : 137.f + sinf(time * .15f + 2) * 8;
                    f.aim = grounded({x, k ? 136.f : 129.f});
                    f.rally = true;
                    f.watch = -PI / 2 + sinf(time * .4f + k * 2) * 1.2f;
                    const float d = flat(f.pos, me.pos);
                    const bool front = fabsf(wrap(angle(f.pos, me.pos) - f.yaw)) < 1.1f;
                    if (d < (me.hidden ? 2.8f : me.crouched ? 7.f : 17.f) * (front ? 1 : .55f) || (noise > 20 && d < 12)) caught = true;
                }
            }
            for (int k = 0; k < 3 * MEN && !caught; ++k) if (extra[k].active && flat(extra[k].pos, me.pos) < (me.hidden ? 4.5f : me.crouched ? 9.f : 17.f)) caught = true;
            if (caught && !alarm[0]) {
                alarm[0] = true;
                say(war::SEEN);
                sound(SHOUT, me.pos + Vec{6, 6}, 1);
                for (int k = 0; k < 2; ++k) { foe[THEIRS + k].fight = true; foe[THEIRS + k].rally = false; foe[THEIRS + k].cool = .6f + k; }
            }
            if (alarm[0] && (points += dt) > 2.6f && me.pos.y < 150) {      // auch aus der Kolonne schießen sie
                points = 0;
                Vec at = onRoad(me.pos.x - 6 + random() * 12, 0);
                sound(MUSKETSHOT, at, .8f);
                veil(grounded(at) + Vec{0, 0, 1.3f}, 1.3f, 6);
                if (flat(at, me.pos) < 60 && random() < .6f && exposed(grounded(at) + Vec{0, 0, 1.5f})) hurt(24);
            }
            if (int(stageTime * 1.9f) != int((stageTime - dt) * 1.9f) && random() < .5f) sound(STEP, extra[int(random() * 179)].pos, .4f);
            if (me.pos.y > 172 && flat(me.pos, CHEST) < 16) enterWar(MUSTER);
            break;
        }
        case MUSTER:
            for (Company &q : company) if (!q.ours && q.order != GONE) { q.order = GONE; }
            for (int k = 0; k < 3 * MEN; ++k) extra[k].active = false;
            for (int k = 0; k < 2; ++k) foe[THEIRS + k].active = false;
            if (stageTime > 5) once(3, HANDS);
            if (stageTime > 11) once(4, ADA);
            if (stageTime > 17) once(5, LIGHT);
            reed.aim = reed.pos;
            if (stageTime > 6 && flat(me.pos, CHEST) < 1.9f) {
                me.armed = me.musket = true;
                me.clip = 1;
                me.spare = 60;
                squad[WHITLOCK].kind = Soldier::MUSKET;
                sound(RAMROD, me.pos, .9f, false);
                enterWar(HOLD);
            }
            break;
        case HOLD: {
            reed.aim = grounded({clamp(me.pos.x + 3.5f, 160, 190), 194});
            points -= dt;
            if (phase == -1 && points <= 0) {               // die nächste Welle rückt an
                if (wave == 1) for (int c = 3; c < 5; ++c) company[c].clock = 0;
                for (int c = 0; c < 3; ++c) {
                    arrange(c, {150.f + c * 23, 292.f + (c != 1) * 4}, -PI / 2, false, MEN);
                    company[c].order = MARCH;
                    company[c].pace = 1.75f;
                    company[c].goal = grounded({company[c].pos.x, 246.f - wave * 3});
                }
                ranks(wave ? 9 : 7);
                phase = 0;
                saidLines &= ~(1 << 8);
                say(COME);
                sound(HORN, mid.pos, .7f);
            }
            if (phase == 0 && mid.order == STAND) {
                phase = 1;
                for (int c = 0; c < 5; ++c) company[c].engaged = true;
                company[0].clock = -2;
                company[2].clock = -4;
                points = 26 + wave * 7;                     // so lange stehen sie im Feuer
            }
            if (phase == 1) {
                if (!living(lead)) once(8, LEADER);
                int rank = 0;
                for (int k = THEIRS; k < CAPTAIN; ++k) rank += living(foe[k]) && foe[k].group == 1;
                if (points <= 0 || rank <= 1) {             // Sturm auf die Mauer
                    phase = 2;
                    points = 24;
                    say(STEEL);
                    sound(SHOUT, mid.pos, 1);
                    sound(CHEER, mid.pos, .9f);
                    for (int k = THEIRS; k < CAPTAIN; ++k) if (living(foe[k])) foe[k].group = 2;
                    for (int k = rank; k < 6 + wave; ++k) if (const int q = spare(THEIRS, CAPTAIN); q >= 0) { enroll(q, {mid.pos.x - 8 + k * 2.2f, mid.pos.y - 2}, false, Soldier::MUSKET); foe[q].group = 2; }
                    mid.engaged = false;
                    mid.order = MARCH;
                    mid.goal = grounded({mid.pos.x, 226});
                    mid.pace = 2.4f;
                }
            }
            if (phase == 2) {
                int left = 0;
                for (int k = THEIRS; k < CAPTAIN; ++k) left += living(foe[k]);
                if (left == 0 || (points <= 0 && left < 3)) {
                    for (int c = 0; c < 3; ++c) rout(c);
                    for (int k = THEIRS; k < CAPTAIN; ++k) if (living(foe[k])) { foe[k].group = 0; foe[k].fight = false; foe[k].aim = grounded({foe[k].pos.x, 320}); }
                    lead.fight = false;
                    company[3].engaged = company[4].engaged = false;
                    sound(CHEER, {172, 197}, 1);
                    me.health = fmaxf(me.health, 65);
                    ++wave;
                    phase = wave >= 3 ? 3 : -1;
                    points = wave >= 3 ? 3 : 9;
                    if (wave < 3) say(BROKE);
                    if (wave == 1) for (int k = 0; k < 6; ++k) if (!living(foe[k])) { enroll(k, {150.f + k * 7, 186}, true, Soldier::MUSKET); foe[k].aim = grounded({160.f + k * 4.6f, 198.4f}); foe[k].guard = 1; foe[k].watch = PI / 2; }
                }
            }
            if (phase >= 3) {                               // die Batterie eröffnet das Feuer
                if (points <= 0) {
                    ++phase;
                    points = 1.5f;
                    if (phase == 5) say(SHELLS);
                    const float a = random() * 6.28f, d = 8 + random() * 13;
                    const Vec to = phase == 5 ? Vec{190, 160, 5} : phase == 7 ? Vec{180, 200} : me.pos + heading(a) * d;
                    sound(BOOM, HILL, .5f);
                    shell(grounded(HILL) + Vec{0, 0, 2}, grounded(to), false);
                    if (phase == 7) ignite({190, 160}, 2.6f);
                }
                if (phase >= 10) enterWar(WOODS);
            }
            break;
        }
        case WOODS: {
            points -= dt;
            if (points <= 0) {                              // sie schießen weiter auf die Farm
                points = 3.5f + random() * 2;
                sound(BOOM, HILL, .7f);
                shell(grounded(HILL) + Vec{0, 0, 2}, grounded({150 + random() * 50, 176 + random() * 20}), false);
            }
            if (stageTime > 7) once(10, WOODSMEN);
            if (flat(me.pos, FLANK[FLANKS - 1]) < 19) enterWar(BATTERY);
            break;
        }
        case BATTERY: {
            points -= dt;
            if (points <= 0 && foesLeft() > 3) { points = 4.5f; sound(CANNONSHOT, PIECE2, .9f); veil(grounded(PIECE2) + Vec{-3, -1, 1.3f}, 2.4f, 8); shake = fmaxf(shake, .4f); }
            for (int k = THEIRS; k < CAPTAIN; ++k) if (living(foe[k])) foe[k].fight = stageTime > 3 || flat(foe[k].pos, me.pos) < 16 || foesDown > 0;
            int crew = 0;
            for (int k = THEIRS; k < CAPTAIN; ++k) crew += living(foe[k]) && flat(foe[k].pos, HILL) < 26;
            if (crew == 0 && stageTime > 2) enterWar(GUNS);
            break;
        }
        case GUNS: {
            if (!me.gunner && flat(me.pos, PIECE) < 2.8f && (phase != 1 || foesLeft() == 0) && stageTime > .5f) {
                me.gunner = true;
                me.pitch = -.05f;
                me.yaw = GUN_YAW;
                me.held = true;
                sound(CREAK, PIECE, .8f, false);
            }
            // neue Kompanien rücken nach, bis genug gebrochen sind
            for (int c : {0, 1, 2, 6}) {
                Company &q = company[c];
                if (q.order == GONE && breaks < 6) {
                    arrange(c, {140 + random() * 76, 332}, -PI / 2, false, MEN);
                    q.order = MARCH;
                    q.pace = 1.6f;
                    q.goal = grounded({q.pos.x, 228});
                }
                if (q.order == STAND) q.engaged = true;
            }
            if (phase == 0 && breaks >= 2) {                // Gegenstoß auf den Hügel
                phase = 1;
                me.gunner = false;
                me.pitch = 0;
                me.yaw = 2.5f;
                me.clip = 1;
                me.reload = 0;
                say(CLIMBERS);
                sound(SHOUT, {272, 306}, 1);
                static constexpr Vec from[] = {{262, 302}, {265, 307}, {259, 308}, {268, 312}, {263, 314}};
                for (Vec p : from) if (const int k = spare(THEIRS, CAPTAIN); k >= 0) { enroll(k, p, false, Soldier::MUSKET); foe[k].group = 2; }
            }
            if (phase == 1 && foesLeft() == 0) { phase = 2; me.health = fmaxf(me.health, 80); }
            if (breaks >= 6) enterWar(ADVANCE);
            break;
        }
        case ADVANCE: {
            const float line = company[4].pos.y;
            auto order = [&](float y, float pace) { for (int c = 3; c <= 5; ++c) { company[c].goal = grounded({company[c].pos.x, y}); company[c].pace = pace; company[c].order = MARCH; company[c].engaged = false; } };
            for (int k = 0; k < 6; ++k) if (living(foe[k]) && foe[k].group != 2) { foe[k].aim = grounded({180.f + k * 1.7f + (k > 2 ? 3 : 0), line + 1.6f}); foe[k].fight = phase == 2; foe[k].watch = PI / 2; }
            if (phase < 4) reed.aim = grounded({185.4f, line + 4});
            if (phase == 0 && flat(me.pos, {190, 236}) < 26) {
                phase = 1;
                order(278, 1.75f);
                ranks(8);
                say(STEADY);
                points = 9;
                for (int c = 0; c < 3; ++c) company[c].engaged = true;
            }
            if (phase == 1) {
                points -= dt;
                if (points <= 0 && !charging) {             // Dragoner von der Flanke
                    charging = true;
                    say(HORSE);
                    sound(HORN, {110, 270}, .8f);
                    for (int k = 0; k < 6; ++k) { rider[k] = Rider{}; rider[k].active = true; rider[k].phase = random(); rider[k].pos = grounded({96.f - (k % 3) * 5, 252.f + k * 4}); }
                    sound(GALLOP, rider[0].pos, 1);
                }
                if (company[4].order == STAND) { phase = 2; points = 30; for (int c = 3; c <= 5; ++c) company[c].engaged = true; }
            }
            if (phase == 2) {
                points -= dt;
                int rank = 0;
                for (int k = THEIRS; k < CAPTAIN; ++k) rank += living(foe[k]);
                if (rank <= 2 || points <= 0) {             // mit dem Bajonett bis an den Bach
                    phase = 3;
                    me.health = fmaxf(me.health, 80);
                    say(ACROSS);
                    sound(CHEER, me.pos, 1);
                    order(330, 3.4f);
                    for (int c = 0; c < 3; ++c) rout(c);
                    for (int k = THEIRS; k < CAPTAIN; ++k) if (living(foe[k])) foe[k].group = 2;
                    for (int k = 0; k < 6; ++k) if (living(foe[k])) { foe[k].group = 2; foe[k].fight = true; }
                    if (living(lead)) { lead.group = 0; lead.fight = false; lead.aim = grounded({180, 352}); }
                }
            }
            if (phase == 3 && me.pos.y > 312) {             // die Brücke wird verteidigt
                phase = 4;
                static constexpr Vec at[] = {{176.5f, 357}, {183.6f, 357.5f}, {171, 361}, {189, 361}, {180, 363}};
                for (Vec p : at) if (const int k = spare(THEIRS, CAPTAIN); k >= 0) { enroll(k, p, false, Soldier::MUSKET); foe[k].guard = 1; foe[k].watch = -PI / 2; }
            }
            if (phase == 4) {
                reed.aim = grounded(me.pos.y > 340 ? me.pos + Vec{-2, -3} : Vec{176, 336});
                for (int k = 0; k < 6; ++k) if (living(foe[k])) { foe[k].group = 0; foe[k].aim = grounded({172.f + k * 3.2f, 334}); foe[k].fight = true; }
                if (me.pos.y > 354 && stageTime > 5) enterWar(VILLAGE);
            }
            break;
        }
        case VILLAGE: {
            // Reeds Leute folgen über den Platz
            const float front = clamp(me.pos.y - 4, 352, 402);
            for (int k = 0; k < 6; ++k) if (living(foe[k]) && foe[k].group != 2) { foe[k].aim = grounded({178.f + k * 3.4f, front - (k & 1) * 2.4f}); foe[k].fight = true; foe[k].watch = PI / 2; }
            reed.aim = grounded({me.pos.x - 3, front - 1});
            const float d = flat(me.pos, lead.pos);
            lead.aim = grounded({190 + sinf(time * .4f) * 2, 412});
            if (d < 26) once(11, COLONEL);
            if (d < 14 || foesLeft() <= 2) { lead.fight = true; lead.group = 2; }
            if (lead.health <= 0 && lead.fall >= 1) enterWar(POWDER);
            break;
        }
        case POWDER: {
            if (ruin <= 0) {
                if (int(stageTime * 9) != int((stageTime - dt) * 9)) smoke(grounded(RIFT) + Vec{random() * 4 - 2, -5, .4f}, {0, -.4f, 1.6f}, 1.6f, .5f, 0xffc8c0b0);
                for (int k = 0; k < 6; ++k) if (living(foe[k])) { foe[k].aim = grounded({172.f + k * 5, 372}); foe[k].group = 0; foe[k].fight = false; }
                reed.aim = grounded({178, 372});
                if (stageTime > 8.5f) {
                    ruin = .01f;
                    const float gone = flat(me.pos, CHURCH);
                    for (int k = 0; k < 4; ++k) explode(grounded(CHURCH) + Vec{(k & 1) * 6.f - 3, (k & 2) * 3.f - 3, 2 + k * 2.f}, 4.5f);
                    for (int k = 0; k < 9; ++k) veil(grounded(CHURCH) + Vec{random() * 22 - 11, random() * 16 - 10, 1 + random() * 5}, 5.5f, 20);
                    for (int k = 0; k < 6; ++k) ignite(CHURCH + Vec{random() * 14 - 7, random() * 16 - 8}, 1 + random());
                    sound(BOOM, CHURCH, 1, false);
                    shake = 1;
                    flare = 1;
                    --world.blockCount;                     // die Kirche ist der letzte Kasten
                    if (gone < 17) { hurt(200); break; }
                    if (gone < 28) hurt(24);
                    for (int k = THEIRS; k < CAPTAIN; ++k) if (living(foe[k]) && flat(foe[k].pos, CHURCH) < 26) foe[k].health = 0;
                }
            } else {
                ruin += dt;
                tear = grounded(RIFT) + Vec{0, 0, 2.3f};
                tearSize = clamp((ruin - 4) * .35f, 0, 1);
                if (ruin > 5.5f) once(12, OPEN);
                if (ruin > 12) once(13, FAREWELL);
                if (ruin > 1.2f && ruin - dt <= 1.2f) sound(CRACK, CHURCH, 1);
                if (tearSize > .5f) {
                    white = clamp(1 - (flat(me.pos, RIFT) - 2.5f) / 9, 0, 1);
                    if (int(time * .7f) != int((time - dt) * .7f)) sound(TEARING, RIFT, .7f);
                    if (flat(me.pos, RIFT) < 2.6f) enterWar(DONE);
                }
            }
            break;
        }
        default: break;
    }
}
