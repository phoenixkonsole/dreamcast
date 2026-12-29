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
    // every vehicle from its factory to every building of the others; alone, it does not shoot
    int late = 0;
    for (int kind = 0; kind < GDI_HARVESTER; ++kind) {
        const Vehicle &v = game.vehicles[kind];
        printf("%-17s", v.name);
        for (int g = 0; g < 5; ++g) {
            gameStart(v.team, 1, 2, 60);
            Actor &a = match.actors[0];
            match.actors[1].active = false;
            for (BuildingState &b : match.buildings) b.power = false;       // nobody shoots
            a.body.at = placeAt(placeOf(game.buildings[v.team == GDI ? 4 : 9].console)) + Vec{0, 0, .1f};
            a.credits = 5000;
            if (!rideBuy(a, kind)) { printf(" not sold"); ++late; continue; }
            const int goal = g + (v.team == GDI ? 5 : 0);
            float took = -1;
            for (int i = 0; i < 30 * 150 && took < 0; ++i) {
                match.eventCount = 0;
                a.bot = a.ride >= 0;
                Input in = {};
                in.yaw = a.yaw;
                if (a.ride < 0 && match.factories[v.team].kind < 0) for (int k = 0; k < kRides; ++k) if (match.rides[k].used && match.rides[k].kind == kind) { rideEnter(a, k); a.bot = true; }
                a.goal = goal; a.planTime = 40;
                gameTick(in, 1 / 30.f);
                Vec d = a.body.at - game.buildings[goal].console;
                if (a.ride >= 0 && (flat(d) < 14 || (match.rides[a.ride].sinceFire[0] < 1))) took = match.time;
            }
            if (took < 0) { const Vec &p = a.body.at; printf("  --(%.0f %.0f %.0f)", p.x, p.y, p.z); ++late; } else printf(" %3.0f s", took);
        }
        puts("");
    }
    printf("vehicles that do not arrive: %d\n", late);
    // seats: as many as in the original, and somebody always drives
    int seats = 0;
    for (int kind = 0; kind < GDI_HARVESTER; ++kind) {
        const int team = game.vehicles[kind].team;
        gameStart(team, 5, 1, 60);
        for (int i = 0; i < match.count; ++i) match.actors[i].bot = true;
        Actor &a = match.actors[0];
        a.body.at = placeAt(placeOf(game.buildings[team == GDI ? 4 : 9].console)) + Vec{0, 0, .1f};
        a.credits = 5000;
        rideBuy(a, kind);
        Input none = {};
        int r = -1;
        for (int i = 0; i < 30 * 10 && r < 0; ++i) { match.eventCount = 0; gameTick(none, 1 / 30.f); r = a.ride; }
        if (r < 0) { ++seats; printf("%s: nobody got in\n", game.vehicles[kind].name); continue; }
        Ride &ride = match.rides[r];
        int in = 1;
        for (int i = 2; i < match.count && rideFree(ride) > 0; i += 2) { rideLeave(match.actors[i]); rideEnter(match.actors[i], r); ++in; }
        bool good = in == ride.data().seats && rideFree(ride) == 0;
        rideLeave(a);
        good &= in == 1 ? ride.driver < 0 : ride.driver > 0 && !match.actors[ride.driver].guest && rideFree(ride) == 1;
        rideHurt(r, 1e6f, 1, 1);
        good &= !ride.used;
        for (int i = 0; i < match.count; ++i) good &= match.actors[i].ride != r && !(match.actors[i].guest && match.actors[i].ride < 0);
        if (!good) { ++seats; printf("%s: seats wrong\n", ride.data().name); }
    }
    printf("vehicles with wrong seats: %d\n", seats);
    // both harvesters alone
    {
        gameStart(GDI, 1, 0, 60);
        match.actors[0].active = match.actors[1].active = false;
        float before[2] = {match.actors[0].credits, match.actors[1].credits};
        Input in = {};
        for (int i = 0; i < 30 * 600; ++i) { match.eventCount = 0; match.actors[1].bot = false; gameTick(in, 1 / 30.f); }
        for (int i = 0; i < 2; ++i) printf("%s harvester: %.1f loads in 10 minutes\n", i ? "Nod" : "GDI", (match.actors[i].credits - before[i] - 1200) / 300);
    }
    gameStart(GDI, team, skill, minutes);
    match.actors[0].bot = true;
    auto begin = std::chrono::steady_clock::now();
    Input none = {};
    int riding = 0, back = 0, made = 0; bool was[kRides] = {};
    int stuck = 0, shots = 0, ticks = 0, said = 0, outside = 0;
    for (float t = 0; match.winner < 0 && t < minutes * 60 + 1; t += 1 / 30.f, ++ticks) {
        match.eventCount = 0;
        gameTick(none, 1 / 30.f);
        for (int i = 0; i < match.eventCount; ++i) shots += match.events[i].kind == EV_SHOT;
        for (int i = 0; i < match.count; ++i) { stuck += match.actors[i].hold > 0; outside += match.actors[i].dead <= 0 && match.actors[i].place < 0; }
        for (int i = 0; i < kRides; ++i) {
            const Ride &r = match.rides[i];
            if (r.used && !was[i] && !r.harvester()) ++made;
            was[i] = r.used;
            if (r.used && r.driver >= 0) { ++riding; back += r.back_ > 0; }
        }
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
    printf("%d vehicles made, %.1f in use, %.1f %% of the time backwards\n", made, float(riding) / ticks, 100.f * back / larger(1, riding));
    return bad || lost || whole || late || seats;
}
