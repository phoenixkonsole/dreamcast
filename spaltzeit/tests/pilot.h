// Einfacher Testspieler: folgt dem Pfad und schießt auf Räuber in der Nähe.
#pragma once
#include "../src/game.h"

constexpr Vec TRAIL[] = {{226, 152}, {205, 190}, {166, 232}, {150, 280}, {128, 330}, {175, 352}, {240, 372}, {300, 400}, {310, 455}};

inline Input play(const Game &g) {
    Input in;
    if (g.screen != Game::PLAY) { in.use = true; return in; }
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

