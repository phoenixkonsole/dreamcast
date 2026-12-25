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

inline Input play(const Game &g) {
    Input in;
    if (g.screen != Game::PLAY) { in.use = true; return in; }
    if (g.prologue()) return playNight(g);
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

