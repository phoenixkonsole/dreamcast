// Plays matches of bots on the PC, without a picture: are the ways good, does somebody win?
//   renhost FOLDER [minutes] [soldiers per team] [skill]
#include "../sys/ren_game.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char **argv) {
    if (argc < 2) return puts("renhost FOLDER [minutes] [soldiers per team] [skill]"), 2;
    if (const char *bad = dataLoad(argv[1])) return puts(bad), 1;
    float minutes = argc > 2 ? atof(argv[2]) : 10;
    int team = argc > 3 ? atoi(argv[3]) : 8, skill = argc > 4 ? atoi(argv[4]) : 1, bad = 0;
    Hit hit;
    for (const Start &s : game.starts) if (!worldRay(s.at + Vec{0, 0, 1}, s.at - Vec{0, 0, 2}, SOLID_BODY, &hit)) ++bad;
    printf("%d starting places, %d without ground\n", int(game.starts.count), bad);
    // from every starting place on foot to every building, along the ways only
    int lost = 0;
    for (const Start &s : game.starts)
        for (int g = 0; g < kBuildings; ++g) {
            int p = placeOf(s.at), n = 0;
            while (p >= 0 && n < 3000) { int k = placeNext(p, g); if (k < 0) break; p = k; ++n; }
            if (p < 0 || length(placeAt(p) - game.buildings[g].console) > 4) ++lost;
        }
    printf("ways that do not arrive: %d\n", lost);
    // every soldier can blow up a building: one stands at each console, alone, and has time
    int whole = 0;
    for (int g = 0; g < kBuildings; ++g) {
        gameStart(GDI, 2, 2, 30);
        int who = game.buildings[g].team == GDI ? 1 : 0;
        for (int i = 0; i < match.count; ++i) match.actors[i].active = i == who;
        Actor &a = match.actors[who];
        a.bot = true;
        Input none = {};
        for (int i = 0; i < 3 && match.buildings[g].alive; ++i)
            for (int k = 0; k < 40 * 30; ++k) {
                if (k == 0) { a.body.at = game.buildings[g].console; a.body.at = placeAt(placeOf(a.body.at)) + Vec{0, 0, .1f}; for (int h = 0; h < 3; ++h) a.clip[h] = a.weapon().clip > 0 ? 100 : 1; a.clip[2] = 1; a.health = 100; a.dead = 0; }
                a.goal = g; a.planTime = 40; a.plan = 0;
                match.eventCount = 0;
                gameTick(none, 1 / 30.f);
            }
        printf("%s: %.0f left after three charges\n", game.buildings[g].name, match.buildings[g].health);
        whole += match.buildings[g].health > game.buildings[g].health * .5f;
    }
    gameStart(GDI, team, skill, minutes);
    match.actors[0].bot = true;
    auto begin = std::chrono::steady_clock::now();
    Input none = {};
    int stuck = 0, shots = 0, ticks = 0, said = 0, outside = 0;
    for (float t = 0; match.winner < 0 && t < minutes * 60 + 1; t += 1 / 30.f, ++ticks) {
        match.eventCount = 0;
        gameTick(none, 1 / 30.f);
        for (int i = 0; i < match.eventCount; ++i) shots += match.events[i].kind == EV_SHOT;
        for (int i = 0; i < match.count; ++i) { stuck += match.actors[i].hold > 0; outside += match.actors[i].dead <= 0 && match.actors[i].place < 0; }
        for (; said < match.texts; ++said) printf("%4d s  %s\n", int(match.time), match.text[said & 7]);
        if (ticks % 3600 == 3599) {
            printf("%4d s ", int(match.time));
            for (int i = 0; i < kBuildings; ++i) printf(" %d", int(match.buildings[i].health));
            printf("  score %d : %d\n", int(match.score[0]), int(match.score[1]));
        }
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    int kills = 0, deaths = 0;
    for (int i = 0; i < match.count; ++i) { kills += match.actors[i].kills; deaths += match.actors[i].deaths; }
    printf("winner %d after %d s; %d shots, %d kills, %d deaths, stuck %.1f %%, off the ways %.1f %%, %.3f ms per step\n", match.winner, int(match.time), shots, kills, deaths,
           100.f * stuck / (ticks * match.count), 100.f * outside / (ticks * match.count), ms / ticks);
    return bad || lost || whole;
}
