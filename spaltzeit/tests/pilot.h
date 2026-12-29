// Einfacher Testspieler: folgt dem Pfad und schießt auf Räuber in der Nähe.
#pragma once
#include "../src/game.h"

constexpr Vec TRAIL[] = {{226, 152}, {205, 190}, {166, 232}, {150, 280}, {128, 330}, {175, 352}, {240, 372}, {300, 400}, {310, 455}};

// Vorspiel: Dorf halten, dem Pfad nach, über Drähte springen, vom Hubschrauber aus schießen
inline Input playNight(const Game &g) {
    Input in;
    const Soldier *enemy = nullptr;
    float best = g.riding() ? 90 : g.stage == night::TRAIL_RUN ? 24 : 55;
    for (const Soldier &f : g.foe) if (f.active && f.health > 0) {
        float r = length(f.pos - g.eye());
        Vec d = f.pos + Vec{0, 0, 1} - g.eye();
        if (g.riding() && dot(d, g.heli.l) < fabsf(dot(d, g.heli.f)) * .7f) continue;
        if (r < best && world.trace(g.eye(), unit(d), r) > r - 2.5f) { best = r; enemy = &f; }
    }
    float yaw, pitch;
    if (g.riding()) {
        if (!enemy) return in;
        Vec d = enemy->pos + Vec{0, 0, 1} - g.eye();
        yaw = atan2f(-dot(d, g.heli.f), dot(d, g.heli.l)) - g.me.yaw;
        pitch = atan2f(dot(d, g.heli.u), sqrtf(dot(d, d) - dot(d, g.heli.u) * dot(d, g.heli.u))) - g.me.pitch;
        in.fire = fabsf(yaw) < .06f && fabsf(pitch) < .06f && g.heat < .85f;
    } else {
        Vec to;
        const bool chased = g.stage == night::TRAIL_RUN && g.way - g.front < 26;
        if (enemy && !chased) { to = enemy->pos + Vec{0, 0, 1.0f - enemy->crouch * .3f} - g.eye(); in.fire = true; }
        else if (g.stage < night::TRAIL_RUN) { in.reload = g.me.clip < 12; to = Vec{g.me.pos.x, 40, 1} - g.eye(); }
        else {
            // nächster Wegpunkt vor dem Spieler
            Vec next = night::LZ - Vec{0, 1.5f};
            if (g.stage == night::TRAIL_RUN) {
                int near = 0;
                float least = 1e9f;
                for (int k = 0; k + 1 < night::TRAILS; ++k) {
                    Vec a = night::TRAIL[k], d = night::TRAIL[k + 1] - a;
                    float t = clamp(((g.me.pos.x - a.x) * d.x + (g.me.pos.y - a.y) * d.y) / (d.x * d.x + d.y * d.y), 0, 1), r = flat(g.me.pos, a + d * t);
                    if (r < least) { least = r; near = k; }
                }
                Vec a = night::TRAIL[near], b = night::TRAIL[near + 1], d = (b - a) * (1 / flat(a, b));
                float t = (g.me.pos.x - a.x) * d.x + (g.me.pos.y - a.y) * d.y;
                next = t + 5 < flat(a, b) ? a + d * (t + 5) : near + 2 < night::TRAILS ? b + (night::TRAIL[near + 2] - b) * .12f : night::LZ;
            }
            to = next - g.me.pos;
            to.z = 0;
            in.forward = 1;
            in.run = true;
            in.reload = g.me.clip < 8;
            for (const Trap &t : g.trap) if (t.kind == WIRE && !t.sprung) {
                float along = (t.pos.x - g.me.pos.x) * cosf(t.yaw) + (t.pos.y - g.me.pos.y) * sinf(t.yaw);
                if (along > 0 && along < 1.9f && flat(t.pos, g.me.pos) < 3.5f) in.jump = true;
            }
        }
        yaw = wrap(atan2f(to.y, to.x) - g.me.yaw);
        pitch = atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)) - g.me.pitch;
        if (fabsf(yaw) > .1f) in.fire = false;
        if (fabsf(yaw) > .9f) in.forward = 0;
    }
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp(pitch * 9, -1, 1);
    return in;
}

// Kapitel 2: dem Pfad nach, mit dem Bogen vorhalten, die Treppe hinauf
inline Input playValley(const Game &g) {
    Input in;
    using namespace valley;
    const Vec eye = g.eye();
    Vec aim{};
    bool enemy = false;
    float best = g.vale == PRIEST ? 60 : g.me.bow ? 36 : 45;
    const float speed = 46;
    auto consider = [&](Vec at, Vec vel) {
        const float r = flat(at, eye);
        if (r > best) return;
        const Vec d = at - eye;
        const float l = length(d);
        if (world.trace(eye, d * (1 / l), l) < l - 1.5f) return;
        best = r;
        enemy = true;
        aim = at + vel * (r / speed) + (g.me.bow ? Vec{0, 0, 4.9f * r / speed * (r - 25) / speed} : Vec{});
    };
    for (const Soldier &f : g.foe) if (f.active && f.health > 0 && !(f.kind == Soldier::PRIEST && g.shield > .3f) && (f.fight || g.me.bow))
        consider(f.pos + Vec{0, 0, 1.15f - f.crouch * .4f}, Vec{cosf(f.yaw), sinf(f.yaw)} * f.speed);
    for (const Dino &d : g.dino) if (d.active && d.mood != DEAD && d.mood != ROAM) consider(d.pos + Vec{0, 0, .9f + d.lift}, Vec{cosf(d.yaw), sinf(d.yaw)} * d.speed);
    Vec to;
    const bool dry = g.me.bow ? g.me.arrows <= 0 && g.me.draw <= 0 : g.me.clip <= 0;
    const bool rest = g.me.health < 45 && g.vale != PRIEST && g.vale != RIFT_OPEN && !enemy;
    if (enemy && !dry) {
        to = aim - eye;
        in.fire = !g.me.bow || g.me.draw < 1;
        in.side = sinf(g.time * 1.3f) > 0 ? .8f : -.8f;     // in Bewegung bleiben
        if (world.onMound(g.me.pos.x, g.me.pos.y) && g.vale != PRIEST) in.side = 0;
    } else {
        Vec next = g.target();
        const Vec at = g.me.pos;
        const bool stairs = at.y > PYRAMID.foot - 8 || g.vale >= CLIMB;
        const float low = (at.z - PYRAMID.ground) / PYRAMID.slope() + PYRAMID.foot;     // hier trifft der Absatz die Treppe
        if (at.y > PYRAMID.foot + 4 && at.z > PYRAMID.ground + 2 && at.z < PYRAMID.ground + PYRAMID.height - 1 && fabsf(at.x - PYRAMID.x) > PYRAMID.stair - .5f)
            next = at.y > low + 1.5f ? Vec{at.x, low} : Vec{PYRAMID.x, low + .6f};       // heruntergefallen: am Rand zurück zur Treppe
        else if (stairs && g.vale == RIFT_OPEN) next = RIFT;
        else if (stairs) next = at.y < PYRAMID.foot - 2 ? Vec{240, 305} : at.y < TOP.y - 4 ? Vec{240, at.y + 4} : Vec{240 + sinf(g.time * .7f) * 6, 346};
        else if (g.vale != TAKE_BOW) {
            int near = 0;
            float least = 1e9f;
            for (int k = 0; k + 1 < TRAILS; ++k) {
                const Vec a = valley::TRAIL[k], d = valley::TRAIL[k + 1] - a;
                const float t = clamp(((at.x - a.x) * d.x + (at.y - a.y) * d.y) / (d.x * d.x + d.y * d.y), 0, 1), r = flat(at, a + d * t);
                if (r < least) { least = r; near = k; }
            }
            const Vec a = valley::TRAIL[near], b = valley::TRAIL[near + 1], d = (b - a) * (1 / flat(a, b));
            const float t = (at.x - a.x) * d.x + (at.y - a.y) * d.y;
            next = t + 5 < flat(a, b) ? a + d * (t + 5) : near + 2 < TRAILS ? b + (valley::TRAIL[near + 2] - b) * .12f : Vec{240, 304};
        }
        to = next - at;
        to.z = 0;
        in.forward = rest ? 0 : 1;
        in.run = true;
        if (fmodf(g.time, 9) > 7.5f) in.side = fmodf(g.time, 18) > 9 ? 1 : -1;      // löst sich von Hütten
        if (stairs) in.side = 0;
    }
    const float yaw = wrap(atan2f(to.y, to.x) - g.me.yaw), pitch = atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)) - g.me.pitch;
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp(pitch * 9, -1, 1);
    if (g.me.bow) { if (enemy && g.me.draw >= 1) in.fire = fabsf(yaw) > .025f || fabsf(pitch) > .025f; }
    else if (fabsf(yaw) > .1f) in.fire = false;
    if (fabsf(yaw) > .9f) in.forward = 0;
    return in;
}

// Kapitel 3: Schild hoch, wenn jemand ausholt, sonst zuschlagen; vor den Reitern rennen
inline Input playIce(const Game &g) {
    Input in;
    using namespace ice;
    const Player &m = g.me;
    const Soldier *enemy = nullptr;
    float best = 13;
    bool danger = false, late = false;
    const float now = g.time - floorf(g.time / 7) * 7;          // ab und zu ein Fehler, wie ein Mensch
    for (int k = 0; k < Game::FOES; ++k) {
        const Soldier &f = g.foe[k];
        if (!f.active || f.health <= 0 || f.ours || !f.fight) continue;
        const float r = flat(f.pos, m.pos);
        if (r < best) { best = r; enemy = &f; }
        if (f.mark == PLAYER && r < 3.2f) { danger |= f.draw > .55f || f.swing > .6f; late |= f.draw > .82f || f.swing > .6f; }
    }
    Vec to;
    const bool flee = g.lake == RETREAT || g.lake == BREAKING;
    if (enemy && m.blade && !flee) {
        to = enemy->pos - m.pos;
        in.forward = best > 1.9f ? 1 : best < 1.2f ? -.7f : 0;
        in.run = best > 6;
        if (now < 6 && (enemy->kind == Soldier::KING ? late : danger)) in.aim = true;
        else if (best < 2.4f) {
            const bool heavy = enemy->stun > .5f && m.stamina > 40;
            in.fire = m.swing <= 0 && m.load < (heavy ? .5f : .06f) && m.stamina > 25;
            if (enemy->guard > .7f && enemy->stun <= 0 && m.stamina > 60) in.reload = m.load <= 0;
        }
    } else {
        Vec next = g.target();
        if (g.lake == LANDING) next = m.pos + Vec{0, 1};
        if (g.lake == BREAKING) next = RING;
        if (g.lake == MELEE) next = {240, 296};
        to = next - m.pos;
        in.forward = flat(next, m.pos) > 1.2f && g.lake != LANDING ? 1 : 0;
        in.run = g.lake != ROAD || flat(m.pos, g.foe[Game::ARTUS].pos) > 6;
        if (g.lake == ROAD && fmodf(g.time, 9) > 7.5f) in.side = fmodf(g.time, 18) > 9 ? 1 : -1;
    }
    const float yaw = wrap(atan2f(to.y, to.x) - m.yaw);
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp((-.05f - m.pitch) * 9, -1, 1);
    if (fabsf(yaw) > .9f) in.forward = 0;
    return in;
}

// Kapitel 4: durch die Gassen zum Ziel, unterwegs kämpfen wie auf dem Eis; Mabons
// Kugeln fängt der Schild im letzten Moment
inline Input playCity(const Game &g) {
    Input in;
    using namespace city;
    const Player &m = g.me;
    const Soldier *enemy = nullptr;
    float best = g.town == STREET ? 3.2f : g.town == BREACH && flat(m.pos, MARKET) > 12 ? 2.8f : 13;
    bool danger = false;
    const float now = g.time - floorf(g.time / 7) * 7;
    for (int k = 0; k < Game::FOES; ++k) {
        const Soldier &f = g.foe[k];
        if (!f.active || f.health <= 0 || f.ours || !f.fight || f.climb > 0 || fabsf(f.pos.z - m.pos.z) > 1.6f) continue;
        const float r = flat(f.pos, m.pos) + (f.kind == Soldier::MAGE ? 2 : 0);
        if (r > 4 && !g.sight(m.pos, f.pos)) continue;
        if (r < best) { best = r; enemy = &f; }
        if (f.mark == PLAYER && r < 3.2f) danger |= f.draw > .55f || f.swing > .6f;
    }
    const Shaft *bolt = nullptr;
    float soon = .9f;
    for (const Shaft &s : g.shaft) if (s.live && !s.stuck && !s.ours && s.kind == Shaft::BOLT) {
        const float t = length(s.pos - g.eye()) / fmaxf(length(s.vel), 1);
        if (t < soon) { soon = t; bolt = &s; }
    }
    Vec to;
    if (bolt && g.town == COURT) {
        to = bolt->pos - m.pos;
        in.aim = soon < .28f && now < 6.2f;
    } else if (enemy && m.blade) {
        to = enemy->pos - m.pos;
        const float r = flat(enemy->pos, m.pos);
        in.forward = r > 1.9f ? 1 : r < 1.2f ? -.7f : 0;
        in.run = r > 6;
        if (now < 6 && danger) in.aim = true;
        else if (r < 2.4f) {
            in.fire = m.swing <= 0 && m.load < (enemy->stun > .5f && m.stamina > 40 ? .5f : .06f) && m.stamina > 25;
            if (enemy->guard > .7f && enemy->stun <= 0 && m.stamina > 60) in.reload = m.load <= 0;
        }
    } else {
        const Vec next = g.town == FEAST || (g.town == MERLIN && !g.freed) ? m.pos : g.route();
        to = next - m.pos;
        const bool wait = g.town == ARRIVE && flat(m.pos, g.foe[Game::ARTUS].pos) < 4;
        in.forward = (flat(g.target(), m.pos) > 1.3f || g.town == ALARM) && flat(next, m.pos) > .2f && !wait ? 1 : 0;
        in.run = g.town != ARRIVE;
        if (fmodf(g.time, 9) > 8.2f && g.town != RAMPART) in.side = fmodf(g.time, 18) > 9 ? 1 : -1;
    }
    const float yaw = wrap(atan2f(to.y, to.x) - m.yaw);
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp((-.03f - m.pitch) * 9, -1, 1);
    if (fabsf(yaw) > .9f) in.forward = 0;
    return in;
}

// Kapitel 5: geduckt durch den Mais, schießen, beim Anlegen in Deckung, laden, mit dem Bajonett nachsetzen
inline Input playWar(const Game &g) {
    Input in;
    using namespace war;
    const Player &m = g.me;
    const Vec eye = m.pos + Vec{0, 0, 1.7f};            // im Stehen gesehen
    Vec to{}, aim{};
    bool enemy = false;
    float best = 1e9f;
    if (m.gunner) {                                     // auf die Mitte der nächsten Kompanie vorhalten
        for (const Company &c : g.company) if (!c.ours && c.order != GONE && c.order != ROUT && c.left > 0) {
            const float r = flat(c.pos, m.pos), off = fabsf(wrap(atan2f(c.pos.y - m.pos.y, c.pos.x - m.pos.x) - Game::GUN_YAW));
            if (off < .6f && r < best) { best = r; aim = c.pos; if (c.order == MARCH) aim = aim + unit(c.goal - c.pos) * (c.pace * r / 100); enemy = true; }
        }
        if (enemy) {
            const float t = best / 105;
            to = aim + Vec{0, 0, 1.0f + 4.9f * t * t - 2.2f * t} - (Vec{PIECE.x, PIECE.y, world.height(PIECE.x, PIECE.y) + 1.15f});
            const float yaw = wrap(atan2f(to.y, to.x) - m.yaw), pitch = atan2f(to.z, best) - m.pitch;
            in.turn = clamp(-yaw * 14, -1, 1);
            in.look = clamp(pitch * 14, -1, 1);
            in.fire = fabsf(yaw) < .02f && fabsf(pitch) < .02f && g.gunLoad <= 0 && !m.held;
        }
        return in;
    }
    const float reach = g.field == VILLAGE ? 45 : 70;
    float near = 99;
    if (m.musket) for (const Soldier &f : g.foe) {
        if (!f.active || f.health <= 0 || f.ours || f.kind == Soldier::FOLK) continue;
        const float r = flat(f.pos, m.pos);
        near = fminf(near, r);
        const float value = r - (f.kind == Soldier::OFFICER && r > 12 ? 25 : 0) - (f.group == 2 ? 12 : 0);
        if (r > reach || value > best) continue;
        const Vec p = f.pos + Vec{0, 0, 1.15f - f.crouch * .4f}, d = p - eye;
        const float l = length(d);
        if (r > 3 && world.trace(eye, d * (1 / l), l) < l - 1.5f) continue;
        best = value;
        enemy = true;
        aim = p;
    }
    if (m.musket) for (const Extra &e : g.extra) if (!enemy && e.active && !e.ours && e.fall <= 0 && flat(e.pos, m.pos) < 60) { enemy = true; aim = e.pos + Vec{0, 0, 1.1f}; }
    const bool wall = g.field == HOLD, ordered = wall && g.company[1].order == PRESENT;
    const float dist = enemy ? flat(aim, m.pos) : 99;
    if (enemy && m.musket && g.field != POWDER) {
        to = aim - eye;
        const float yaw = wrap(atan2f(to.y, to.x) - m.yaw), pitch = atan2f(to.z, dist) - m.pitch;
        in.fire = !m.held && m.eye > 1.6f && fabsf(yaw) < .03f + (dist < 3 ? .3f : 0) && (dist < 2.4f || (fabsf(pitch) < .03f && m.clip > 0));
        in.aim = dist > 12;
        if (m.clip == 0) {                              // laden: hinter der Mauer ducken, sonst ausweichen oder zustechen
            if (wall) in.crouch = dist > 6;
            else if (dist > 5) in.side = sinf(g.time * .9f) > 0 ? .7f : -.7f;
        }
        if (dist < 5 && dist > 1.8f && m.clip == 0) in.forward = 1;
        if (dist < 1.2f) in.forward = -.6f;
        if (ordered) in.crouch = true;
        if (!wall && m.clip > 0 && dist > 30 && g.field != ADVANCE) in.forward = 1;
    }
    if (!enemy || (g.field == POWDER) || (g.field == ADVANCE && dist > 9 && m.clip == 0) || (wall && m.pos.y < 195)) {
        Vec next = g.target();
        if (wall) next = {178, 198.2f};
        if (g.field == VILLAGE) next = m.pos.y < 366 ? Vec{181, 368} : m.pos.y < 390 ? Vec{186, 393} : g.foe[Game::HIGH].pos;
        if (g.field == POWDER) next = g.ruin <= 0 || g.ruin < 5 ? (m.pos.y > 393 ? Vec{186, 390} : Vec{184, 372}) : RIFT;
        if (g.field == ADVANCE && g.phase >= 3 && m.pos.y < 334) next = {180, 334.5f};
        if (g.field == ADVANCE && m.pos.y >= 333) next = {180, m.pos.y + 6};
        if (!enemy || g.field == POWDER || g.field == ADVANCE) { const float z = to.z; to = next - m.pos; to.z = 0; if (enemy && g.field == ADVANCE && dist < 25) to.z = z * .0f; in.fire = false; }
        const float gap = flat(next, m.pos);
        in.forward = gap > (wall ? .8f : 1.0f) ? 1 : 0;
        in.side = 0;
        in.run = g.field != WAKE || g.alarm[0];
        in.crouch = g.field == WAKE && !g.alarm[0] && m.pos.y > 80;
        if (g.field == ADVANCE && g.phase >= 1 && g.phase < 3) {
            in.run = false;
            for (const Rider &r : g.rider) if (r.active && !r.hit && r.pos.x < m.pos.x && flat(r.pos, m.pos) < 16) { in.side = r.pos.y > m.pos.y ? 1 : -1; in.run = true; }
            for (const Company &c : g.company) if (!c.ours && (c.order == PRESENT || c.order == FIRE)) in.crouch = true;       // unter der Salve weg
        }
        if (g.field == WAKE && m.pos.y < 104 && m.pos.y > 92) {            // die Kolonne vorbeilassen
            float close = 99;
            for (int k = 0; k < 3 * MEN; ++k) if (g.extra[k].active) close = fminf(close, flat(g.extra[k].pos, {152, 112}));
            if (close < 24) in.forward = 0;
        }
        if (fmodf(g.time, 9) > 7.8f && gap > 6 && g.field != WAKE) in.side = fmodf(g.time, 18) > 9 ? 1 : -1;
        if (m.health < 40 && g.field >= WOODS && g.field <= VILLAGE && near > 25 && g.field != ADVANCE) in.forward = 0;
    }
    const float yaw = wrap(atan2f(to.y, to.x) - m.yaw), pitch = (to.z != 0 ? atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)) : 0) - m.pitch;
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp(pitch * 9, -1, 1);
    if (fabsf(yaw) > .9f) in.forward = 0;
    return in;
}

// Kapitel 6: von Deckung zu Deckung, solange das MG feuert liegen bleiben, dann Graben und MG
inline Input playShore(const Game &g) {
    Input in;
    using namespace shore;
    const Player &m = g.me;
    const Vec eye = g.eye();
    if (g.beach == BOAT) { in.turn = sinf(g.time * .4f) * .25f; return in; }
    Vec to{}, aim{};
    bool enemy = false;
    float best = 70;
    auto consider = [&](Vec p) {
        const Vec d = p - eye;
        const float l = length(d);
        if (l < best && (m.gunner ? fabsf(wrap(atan2f(d.y, d.x) - GUNNER_YAW)) < 1 : world.trace(eye, d * (1 / l), l) > l - .5f)) { best = l; aim = p; enemy = true; }
    };
    if (m.armed && g.beach >= GAP) {
        for (const Soldier &f : g.foe) if (f.active && f.health > 0 && !f.ours && f.fight) consider(f.pos + Vec{0, 0, 1.15f - f.crouch * .45f});
        for (const Dog &d : g.dog) if (d.active && d.health > 0 && d.wait <= 0) consider(d.pos + Vec{0, 0, .5f});
        for (int k = GIS; k < GIS + GRENADIERS; ++k) if (const Extra &e = g.extra[k]; e.active && e.fall <= 0) consider(e.pos + Vec{0, 0, e.mode == 2 ? .4f : .95f});
    }
    if (enemy && g.beach != FUSE && !(g.beach == BUNKER && g.fuse >= 0)) {
        to = aim - eye;
        in.fire = true;
        in.aim = best > 14;
        if (!m.gunner) in.side = sinf(g.time * 1.7f) > 0 ? .5f : -.5f;
        if (g.beach == GAP) { in.side = 0; in.crouch = m.reload > 0; }
        if (!m.gunner && best > 6 && g.beach > GAP) in.forward = .7f;
        if (m.gunner && g.heat > .9f) in.fire = false;
        if (m.reload > 0) in.fire = false;
    } else {
        Vec next = g.target();
        if (g.beach == BEACH || g.beach == LANDING) {
            // nächste Deckung vor ihm; bleibt dort, bis das MG schweigt
            int k = 0;
            while (k + 1 < COVERS && COVER[k].y < m.pos.y + .8f) ++k;
            next = COVER[k];
            const bool safe = k > 0 && flat(m.pos, COVER[k - 1]) < 1.6f;
            in.forward = safe && (g.firing() || m.health < 40) ? 0 : 1;
            in.crouch = in.forward == 0;
            if (g.beach == LANDING && m.pos.y < 113) next = {243, 115};
        } else in.forward = 1;
        if (g.beach == WALL && !g.carrying && m.pos.y > 211 && (g.firing() || m.health < 70)) { in.forward = 0; in.crouch = true; }
        if (g.beach == WALL && g.carrying && flat(m.pos, TORPEDO) < 2.2f && (g.firing() || m.health < 42)) { in.forward = 0; in.crouch = true; }
        if (g.beach == WALL && g.carrying && m.pos.y > 210.4f) next = {240, 212.4f};
        if (g.beach == BLOW && flat(m.pos, next) < 1.5f) { in.forward = 0; in.crouch = true; }
        if (g.beach == HOLD && flat(m.pos, next) < .8f) in.forward = 0;
        if (g.beach == FUSE && m.pos.y > 325 && flat(m.pos, next) < 2.6f) in.forward = 0;
        if (g.beach == BUNKER && g.fuse >= 0) next = m.pos.y < 304.5f && m.pos.x > 280 ? Vec{284.5f, 306.25f} : Vec{270, 306.25f};
        if (g.beach == BUNKER && g.phase == 1) in.forward = 0;
        if (g.beach == BATTERY && g.foe[Game::HIGH].health > 0 && !g.foe[Game::HIGH].fight && flat(m.pos, DOOR) < 1) in.forward = 0;
        if (m.health < 45 && g.beach > GAP && g.beach != FUSE && !(g.beach == BUNKER && g.fuse >= 0)) in.forward = 0;
        in.run = true;
        in.reload = m.clip < ARMS[m.arm].clip / 2;
        to = next - m.pos;
        to.z = 0;
        // um Sperren, Panzer und Mauerecken herum: die nächste freie Richtung
        const float want = atan2f(to.y, to.x);
        auto open = [&](float a) {
            Vec at = m.pos;
            for (float r = .4f; r < 2.6f && r < flat(next, m.pos); r += .4f) {
                Vec p = m.pos + Vec{cosf(a), sinf(a)} * r, q = p;
                p.z = q.z = world.height(p.x, p.y);
                world.push(q, .42f);
                if (flat(p, q) > .01f || !world.passable(at, p)) return false;
                at = p;
            }
            return true;
        };
        const float first = m.pos.x < next.x ? -1 : 1;
        for (float a = 0; a < 2.2f; a += .3f) {
            if (open(want + a * first)) { to = Vec{cosf(want + a * first), sinf(want + a * first)}; break; }
            if (open(want - a * first)) { to = Vec{cosf(want - a * first), sinf(want - a * first)}; break; }
        }
    }
    const float yaw = wrap(atan2f(to.y, to.x) - m.yaw), pitch = (to.z != 0 ? atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)) : 0) - m.pitch;
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp(pitch * 9, -1, 1);
    if (fabsf(yaw) > (best < 4 ? .3f : .05f)) in.fire = false;
    if (fabsf(yaw) > .9f) in.forward = 0;
    return in;
}

// Kapitel 7: schießt auf alles Kleine, weicht der Herde hinter Steine aus und rennt am Ende um sein Leben
inline Input playLast(const Game &g) {
    Input in;
    using namespace last;
    const Player &m = g.me;
    const Vec eye = g.eye();
    if (g.fate == LIFT) { in.turn = .25f; in.look = -m.pitch * .5f - .2f; return in; }
    if (g.fate == IMPACT) { in.turn = clamp(-wrap(PI / 2 - m.yaw) * 4, -1, 1); in.look = clamp((-.05f - m.pitch) * 4, -1, 1); return in; }
    Vec to{}, aim{};
    bool enemy = false;
    float best = g.aboard ? 60 : 46;
    if (g.fate != RUN && g.fate != HERDS) for (const Imp &q : g.imp) if (q.active && q.health > 0 && q.mode != Imp::FLEE && q.mode != Imp::SERVE) {
        if (&q == &g.imp[CHIEF] && g.shield > .3f) continue;
        const Vec p = q.pos + Vec{0, 0, q.trip > 0 ? .25f : q.big ? 1.35f : .82f}, d = p - eye;
        const float l = length(d);
        if (l < best && world.trace(eye, d * (1 / l), l) > l - .5f) { best = l; aim = p; enemy = true; }
    }
    Vec next = g.target();
    if (g.fate == LANDING_FIELD && enemy && best > 25) enemy = false;
    if (enemy) {
        to = aim - eye;
        in.fire = m.reload <= 0;
        in.aim = best > 16;
        in.side = sinf(g.time * 1.9f) > 0 ? .8f : -.8f;
        if (best > 14 || g.fate == LANDING_FIELD) in.forward = .5f;
        if (best < 5) in.forward = -.6f;
        if (g.fate == LANDING_FIELD && m.health > 45) { const Vec d = next - m.pos; const float a = wrap(atan2f(d.y, d.x) - m.yaw); in.forward = cosf(a); in.side = -sinf(a); in.aim = false; }
    } else {
        in.forward = 1;
        in.run = true;
        in.reload = m.clip < shore::ARMS[m.arm].clip / 2;
        if (g.fate == HERDS && g.phase) {               // hinter den nächsten Stein
            float near = 1e9f;
            for (const Plant *p = world.plants, *e = p + world.first[world.chunks * world.chunks]; p < e; ++p) if (p->kind == BOULDER && p->scale > 138) {
                const Vec q{p->x, p->y - 2.6f};
                if (flat(q, m.pos) < near) { near = flat(q, m.pos); next = q; }
            }
            if (near < .8f) in.forward = 0;
            if (near > 30) next = g.target();
        }
        if (m.health < 45 && g.fate != RUN && g.fate != HERDS && g.goalTime > 2) in.forward = 0;
        to = next - m.pos;
        to.z = 0;
        const float want = atan2f(to.y, to.x);
        auto open = [&](float a) {
            Vec at = m.pos;
            for (float r = .4f; r < 2.6f && r < flat(next, m.pos); r += .4f) {
                Vec p = m.pos + Vec{cosf(a), sinf(a)} * r, q = p;
                p.z = q.z = world.height(p.x, p.y);
                world.push(q, .42f);
                if (flat(p, q) > .01f || !world.passable(at, p)) return false;
                at = p;
            }
            return true;
        };
        const float first = fmodf(g.time, 12) < 6 ? -1 : 1;
        for (float a = 0; a < 2.6f; a += .3f) {
            if (open(want + a * first)) { to = Vec{cosf(want + a * first), sinf(want + a * first)}; break; }
            if (open(want - a * first)) { to = Vec{cosf(want - a * first), sinf(want - a * first)}; break; }
        }
    }
    const float yaw = wrap(atan2f(to.y, to.x) - m.yaw), pitch = (to.z != 0 ? atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)) : 0) - m.pitch;
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp(pitch * 9, -1, 1);
    if (fabsf(yaw) > (best < 4 ? .3f : .05f)) in.fire = false;
    if (!enemy && fabsf(yaw) > .9f) in.forward = 0;
    return in;
}

// Kapitel 8: geht zur Nudelbar, schießt auf Köpfe, wartet auf das Auge des Läufers und zählt Drohnen
inline Input playNeon(const Game &g) {
    Input in;
    using namespace neon;
    const Player &m = g.me;
    const Vec eye = g.eye(), ahead = g.forward();
    if (g.era == SUPPER) { const float a = wrap(atan2f(MIRA_AT.y - m.pos.y, MIRA_AT.x - m.pos.x) - m.yaw); in.turn = clamp(-a * 4, -1, 1); in.look = clamp((-.05f - m.pitch) * 4, -1, 1); return in; }
    Vec aim{};
    float best = g.era == RIDE ? 75 : 62;
    bool enemy = false;
    auto see = [&](Vec p, float worth) {
        const Vec d = p - eye;
        const float l = length(d);
        if (l * worth < best && world.trace(eye, d * (1 / l), l) > l - 1.2f) { best = l * worth; aim = p; enemy = true; }
    };
    if (m.armed) {
        for (const Soldier &f : g.foe) if (f.active && f.health > 0 && !f.ours && f.fight) see(f.pos + Vec{0, 0, 1.25f}, g.era == ALLEYS ? 1.4f : 1);
        for (const Drone &d : g.drone) if (d.active && d.health > 0) see(d.pos + (d.vel - (g.riding() ? g.heli.vel : Vec{})) * .0f, .8f);
        if (g.era == BARRICADE) for (int k = PEDS; k < PEDS + HORDE; k += 1 + k % 3) if (g.extra[k].active && g.extra[k].fall <= 0) see(g.extra[k].pos + Vec{0, 0, 1.1f}, 1.1f);
        if (g.era == WALKERS && !g.phase && g.strider[0].open) see(g.strider[0].eye() - Vec{0, 0, .0f}, .05f);
        if (g.era == SUMMIT) for (int k = 0; k < RELAYS; ++k) if (g.relay[k] > 0) see(RELAY[k], 1.6f);
        if (g.era == FALLOUT) enemy = false;
    }
    const Vec next = g.route();
    const bool go = (g.era == SUMMIT && !enemy) || g.era == ARRIVE || g.era == ALLEYS || g.era == FALLOUT || (g.era == WALKERS && g.phase) || (g.era == TURN && !enemy && m.armed);
    float want;
    if (enemy) {
        Vec d = aim - eye;
        want = atan2f(d.y, d.x);
        float pitch = atan2f(d.z, sqrtf(d.x * d.x + d.y * d.y));
        if (g.riding()) { d = unit(d); pitch = asinf(clamp(dot(d, g.heli.u), -1, 1)); want = atan2f(-dot(d, g.heli.f), dot(d, g.heli.l)); }
        const float a = wrap(want - m.yaw), b = pitch - m.pitch;
        in.turn = clamp(-a * 8, -1, 1);
        in.look = clamp(b * 8, -1, 1);
        in.fire = fabsf(a) < .05f && fabsf(b) < .06f && m.reload <= 0;
        in.aim = best > 25;
        in.side = g.riding() ? 0 : sinf(g.time * 1.7f) > 0 ? .7f : -.7f;
        if (g.era == BARRICADE || (g.era == WALKERS && !g.phase)) in.crouch = m.reload > 0;
        if (g.era == WALKERS && !g.phase && g.strider[0].burst > 0) in.crouch = false;
    } else {
        want = atan2f(next.y - m.pos.y, next.x - m.pos.x);
        if (g.era == BARRICADE || (g.era == WALKERS && !g.phase) || g.era == SUMMIT) want = PI / 2;
        if (g.riding()) want = 0;
        in.turn = clamp(-wrap(want - m.yaw) * 5, -1, 1);
        in.look = clamp((.02f - m.pitch) * 4, -1, 1);
        in.reload = m.clip < 20;
    }
    if (go && !(enemy && (best < 16 || m.health < 40) && g.era != FALLOUT && g.era != WALKERS)) {
        const float a = wrap(atan2f(next.y - m.pos.y, next.x - m.pos.x) - m.yaw);
        in.forward = cosf(a);
        in.side = -sinf(a);
        in.run = g.era != ARRIVE;
        if (m.health < 35 && g.era == ALLEYS && !enemy) in.forward = in.side = 0;
    }
    // an seinen Platz hinter der Mauer
    if ((g.era == BARRICADE || (g.era == WALKERS && !g.phase)) && (flat(m.pos, {162.5f, 138.5f}) > 3 || g.strider[0].burst > 0)) {
        const Vec to{162.5f + (g.strider[0].burst > 0 ? 5 * sinf(g.time * .8f) : 0), 138.5f};
        const float a = wrap(atan2f(to.y - m.pos.y, to.x - m.pos.x) - m.yaw);
        in.forward = cosf(a);
        in.side = -sinf(a);
    }
    (void)ahead;
    return in;
}

// Kapitel 9: redet mit dem Bewahrer, kämpft sich zur Brücke, hält die Linien und stellt sich ans Geschütz
inline Input playRing(const Game &g) {
    Input in;
    using namespace ring;
    const Player &m = g.me;
    const Vec eye = g.eye();
    auto turn = [&](Vec p, float rate) { const Vec d = p - eye; in.turn = clamp(-wrap(atan2f(d.y, d.x) - m.yaw) * rate, -1, 1); in.look = clamp((atan2f(d.z, sqrtf(d.x * d.x + d.y * d.y)) - m.pitch) * rate, -1, 1); };
    if (g.arc == COUNCIL) { turn(SPEAKER + Vec{0, 0, world.height(SPEAKER.x, SPEAKER.y) + 1.4f}, 3); return in; }
    if (g.arc == TORN) { turn(g.stageTime < 9 ? Vec{144, 0, 80} : g.stageTime < 26 ? g.foe[KEEPER_].pos + Vec{0, 0, 1.6f} : g.foe[KESH].pos + Vec{0, 0, 1.6f}, 3); return in; }
    if (g.arc == CHAINS || g.arc == ARENA) { const float a = wrap((g.arc == CHAINS ? -PI / 2 : PI / 2) + .5f * sinf(g.stageTime * .4f) - m.yaw); in.turn = clamp(-a * 3, -1, 1); return in; }
    Vec aim{};
    float best = 60;
    bool enemy = false;
    if (m.armed) for (int k = CIVIL; k < UNITS; ++k) {
        const Extra &e = g.extra[k];
        const Unit &u = g.soul[k];
        if (!e.active || e.fall > 0 || !(u.alien() || (g.arc < TORN && u.kind == Unit::RIM))) continue;
        const Vec p = e.pos + Vec{0, 0, u.kind == Unit::IMP ? .6f : u.kind == Unit::BEAST ? .75f : u.kind == Unit::SHEPHERD ? 1.7f : 1.25f}, d = p - eye;
        const float l = length(d) * (u.kind == Unit::BEAST ? .6f : 1);
        if (l < best && world.trace(eye, unit(d), length(d)) > length(d) - 1.2f) { best = l; aim = p; enemy = true; }
    }
    const Vec next = g.route();
    if (enemy) {
        turn(aim, 8);
        const Vec d = aim - eye;
        in.fire = fabsf(wrap(atan2f(d.y, d.x) - m.yaw)) < .05f && m.reload <= 0;
        in.aim = best > 25;
        in.crouch = m.reload > 0 && g.arc >= LINE1;
        in.side = g.arc >= LINE1 ? 0 : sinf(g.time * 1.7f) > 0 ? .7f : -.7f;
    } else {
        const bool hold = g.arc >= LINE1 || g.arc == REVOLT;
        in.turn = clamp(-wrap((hold ? -PI / 2 : atan2f(next.y - m.pos.y, next.x - m.pos.x)) - m.yaw) * 5, -1, 1);
        in.look = clamp((.02f - m.pitch) * 4, -1, 1);
        in.reload = m.clip < 18;
    }
    Vec to = next;
    bool go = g.arc == ARRIVE || (g.arc == FRONT && !(enemy && (best < 14 || m.health < 45)));
    if (g.arc >= LINE1) {
        const Vec post = g.arc == LINE1 ? SENTRY[0] + Vec{0, 1.9f} : g.arc == LINE2 ? Vec{141, 162} : g.stageTime > LAST_WORDS - 6 && g.stageTime < LAST_WORDS + 8 ? Vec{142, 221} : SENTRY[2] + Vec{0, 1.9f};
        to = flat(m.pos, post) < 12 ? post : next;
        go = flat(m.pos, post) > (g.arc == LINE2 ? 1.5f : .5f);
    }
    if (g.arc == FRONT && m.health < 40 && !enemy) go = false;
    if (go) {
        const float a = wrap(atan2f(to.y - m.pos.y, to.x - m.pos.x) - m.yaw), near = fminf(1, flat(m.pos, to) * .8f + .2f);
        in.forward = cosf(a) * near;
        in.side = -sinf(a) * near;
        in.run = g.arc != ARRIVE;
    }
    return in;
}

inline Input play(const Game &g) {
    Input in;
    if (g.screen != Game::PLAY) { in.use = true; return in; }
    if (g.prologue()) return playNight(g);
    if (g.act == Game::VALLEY) return playValley(g);
    if (g.act == Game::ICE) return playIce(g);
    if (g.act == Game::CITY) return playCity(g);
    if (g.act == Game::WAR) return playWar(g);
    if (g.act == Game::DDAY) return playShore(g);
    if (g.act == Game::NEON) return playNeon(g);
    if (g.act == Game::RING) return playRing(g);
    if (g.act == Game::DOOMSDAY) return playLast(g);
    const Dino *enemy = nullptr;
    float best = 34;
    for (const Dino &d : g.dino) if (d.active && d.species == RAPTOR && d.mood != DEAD) {
        float r = flat(d.pos, g.me.pos);
        if (r < best) { best = r; enemy = &d; }
    }
    Vec to;
    if (enemy && g.me.armed) {
        to = enemy->pos + Vec{0, 0, .85f + enemy->lift} - g.eye();
        in.fire = true;
    } else {
        // dem Pfad folgen: nächster Wegpunkt in Richtung des Ziels
        Vec goal = g.target(), at = g.me.pos;
        int here = 0, there = 0;
        for (int i = 0; i < 9; ++i) {
            if (flat(TRAIL[i], at) < flat(TRAIL[here], at)) here = i;
            if (flat(TRAIL[i], goal) < flat(TRAIL[there], goal)) there = i;
        }
        Vec next = goal;
        if (here != there) {
            int step = there > here ? 1 : -1;
            next = TRAIL[here];
            float leg = flat(TRAIL[here], TRAIL[here + step]);
            if (flat(at, TRAIL[here + step]) < leg || flat(at, next) < 3) next = TRAIL[here + step];
        }
        to = next - at;
        to.z = 0;
        in.forward = 1;
        in.run = true;
        in.reload = g.me.clip < 12;
    }
    float yaw = wrap(atan2f(to.y, to.x) - g.me.yaw), pitch = atan2f(to.z, sqrtf(to.x * to.x + to.y * to.y)) - g.me.pitch;
    in.turn = clamp(-yaw * 9, -1, 1);
    in.look = clamp(pitch * 9, -1, 1);
    if (fabsf(yaw) > .12f) in.fire = false;
    if (fabsf(yaw) > .9f) in.forward = 0;
    return in;
}

