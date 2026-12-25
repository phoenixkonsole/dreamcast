// Spielt Kapitel 1 mit einem einfachen Testspieler durch, ohne Dreamcast.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "pilot.h"

static void check(bool ok, const char *what) {
    if (!ok) { printf("FEHLER: %s\n", what); exit(1); }
}

// Vorspiel vom ersten Schuss bis zum Aufschlag
static void prologue(Game &g, float dt) {
    g.reset();
    float t = 0, stages[night::OVER + 1] = {};
    int stage = -1;
    while (g.screen != Game::PLAY || g.prologue()) {
        if (g.screen == Game::PLAY && g.stage != stage) printf("  %5.1f s  Abschnitt %d  Leben %.0f  Rumpf %.0f  %d erlegt\n", t, stage = g.stage, g.me.health, g.heli.hull, g.foesDown);
        g.step(play(g), dt);
        t += dt;
        if (g.screen == Game::PLAY) stages[g.stage] += dt;
        check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z + g.heli.pos.x + g.heli.pos.z + g.heli.yaw + g.heli.roll), "Vorspiel: ungültige Lage");
        for (const Soldier &s : g.squad) if (s.active) check(std::isfinite(s.pos.x + s.pos.y + s.pos.z + s.yaw + s.pitch), "Vorspiel: Kamerad ungültig");
        for (const Soldier &s : g.foe) if (s.active) check(std::isfinite(s.pos.x + s.pos.y + s.pos.z + s.yaw + s.pitch), "Vorspiel: Gegner ungültig");
        if (g.stage == night::FLY && g.stageTime > 4) check(g.heli.pos.z > world.height(g.heli.pos.x, g.heli.pos.y) + 8, "Hubschrauber zu tief");
        if (g.stage == night::LANDING && stages[night::LANDING] == dt) {
            check(!g.squad[KOWALSKI].active || g.squad[KOWALSKI].pinned, "Kowalski lebt noch");
            check(g.deaths || (g.squad[DALE].lost == 1 && g.squad[MILLER].burnt > 0), "Minen haben niemanden getroffen");
        }
        if (t > 600) { printf("steht bei %.0f %.0f, Abschnitt %d, Weg %.0f\n", g.me.pos.x, g.me.pos.y, g.stage, g.way); check(false, "Vorspiel nicht geschafft"); }
    }
    check(stages[night::FLY] > 60 && stages[night::HIT] > 5, "Flug oder Absturz zu kurz");
    check(g.act == Game::BAY && g.goal == story::WAKE && !g.me.armed && flat(g.me.pos, story::START) < 1, "Bucht nicht bereit");
    printf("dt %.3f: Vorspiel %.0f s, davon Flug %.0f, %d erlegt, %d Neustarts, Rumpf %.0f\n", dt, t, stages[night::FLY], g.foesDown, g.deaths, g.heli.hull);
}

// Ein Schütze, der nicht schießt, darf den Flug nicht überstehen
static void idle(Game &g) {
    g.reset();
    g.beginNight(night::FLY);
    g.screen = Game::PLAY;
    for (float t = 0; t < 120 && g.stage == night::FLY; t += 1 / 30.f) {
        g.step(Input{}, 1 / 30.f);
        if (g.screen == Game::FALLEN) { printf("ohne Gegenwehr: abgeschossen nach %.0f s Flug\n", g.stageTime); return; }
    }
    printf("Rumpf %.0f\n", g.heli.hull);
    check(false, "Der Flug ist ohne Gegenwehr zu schaffen");
}

int main(int argc, char **argv) {
    static std::vector<uint8_t> data[2];
    for (int act = 0; act < 2; ++act) {
        std::string path = std::string(argc > 1 ? argv[1] : ".") + (act ? "/world.bin" : "/night.bin");
        FILE *f = fopen(path.c_str(), "rb");
        check(f, "Karte fehlt");
        data[act].resize(4 << 20);
        data[act].resize(fread(data[act].data(), 1, data[act].size(), f));
        fclose(f);
        check(maps[act].load(data[act].data(), data[act].size()), "Format der Karte");
        check(!World{}.load(data[act].data(), data[act].size() - 1), "gekürzte Datei muss abgelehnt werden");
    }
    static Game g;
    g.travel(Game::NIGHT);
    for (int i = 0; i + 1 < night::TRAILS; ++i) for (int k = 0; k <= 60; ++k) {
        Vec p = mix(night::TRAIL[i], night::TRAIL[i + 1], k / 60.f), q = p;
        world.push(q, .5f);
        if (world.normal(p.x, p.y).z < .74f || flat(p, q) > .01f) { printf("Pfad %d bei %.0f %.0f\n", i, p.x, p.y); check(false, "Dschungelpfad versperrt"); }
    }
    for (float dt : {1 / 60.f, 1 / 30.f, 1 / 20.f}) prologue(g, dt);
    idle(g);
    g.travel(Game::BAY);

    // Alle Wege sind begehbar
    for (int i = 0; i < 8; ++i) for (int k = 0; k <= 60; ++k) {
        Vec p = mix(TRAIL[i], TRAIL[i + 1], k / 60.f);
        if (world.normal(p.x, p.y).z < .74f || world.height(p.x, p.y) < -.2f) {
            printf("Weg %d bei %.0f %.0f: Neigung %.2f, Höhe %.1f\n", i, p.x, p.y, world.normal(p.x, p.y).z, world.height(p.x, p.y));
            check(false, "Pfad nicht begehbar");
        }
    }

    for (float dt : {1 / 60.f, 1 / 30.f, 1 / 20.f}) {
        g.reset();
        int goal = -1;
        float t = 0;
        while (g.screen != Game::OUTRO) {
            if (g.goal != goal) printf("  %5.1f s  Ziel %d  Leben %.0f  Munition %d+%d\n", t, goal = g.goal, g.me.health, g.me.clip, g.me.spare);
            g.step(play(g), dt);
            t += dt;
            if (g.prologue() || g.screen == Game::INTRO) continue;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Spieler ungültig");
            for (const Dino &d : g.dino) check(!d.active || std::isfinite(d.pos.x + d.pos.y + d.pos.z + d.yaw), "Dino ungültig");
            const Soldier &w = g.squad[WHITLOCK];
            check(std::isfinite(w.pos.x + w.pos.y + w.pos.z + w.yaw + w.pitch), "Whitlock ungültig");
            check(!g.me.armed || flat(w.pos, g.me.pos) < 60, "Whitlock verloren");
            check(w.pos.z > world.height(w.pos.x, w.pos.y) - 1.5f, "Whitlock im Boden");
            check(g.me.pos.z > world.height(g.me.pos.x, g.me.pos.y) - .1f, "Spieler unter dem Boden");
            if (t > 900) { printf("steht bei %.0f %.0f, Ziel %d\n", g.me.pos.x, g.me.pos.y, g.goal); check(false, "Kapitel nicht geschafft"); }
        }
        printf("dt %.3f: geschafft nach %.0f s, %d erlegt, %d Neustarts, Whitlock %d erlegt, %d Warnungen\n", dt, t, g.kills, g.deaths, g.helped, g.warnings);
        check(g.warnings > 0, "Whitlock hat nie gewarnt");
    }

    // Im Farn geduckt findet der große Räuber den Spieler nicht, stehend schon
    for (bool hide : {true, false}) {
        g.reset();
        g.screen = Game::PLAY;
        g.goal = story::DONE;
        Vec p{};
        for (uint32_t i = 0; i < world.first[world.chunks * world.chunks] && p.x == 0; ++i) {
            const Plant &q = world.plants[i];
            if (q.kind == FERN && q.x > 190 && q.x < 235 && q.y > 335 && q.y < 365) p = {q.x, q.y, q.z};
        }
        check(p.x > 0, "kein Farn am Pfad");
        g.me.pos = p;
        Dino &d = g.dino[12];
        d = Dino{};
        d.species = TYRANT; d.active = true; d.health = 900; d.pos = d.aim = p + Vec{22, 6}; d.timer = 9;
        d.aim = p + Vec{34, 20};
        Input in;
        in.crouch = hide;
        bool found = false;
        for (int i = 0; i < 240; ++i) { g.step(in, 1 / 60.f); found |= d.mood == CHARGE; }
        check(found != hide, hide ? "im Farn entdeckt" : "stehend nicht entdeckt");
    }
    // Whitlock folgt, warnt vor einem Räuber im Rücken und erlegt ihn notfalls allein
    g.reset();
    g.screen = Game::PLAY;
    g.goal = story::CLIMB;
    g.goalTime = 5;
    g.me.armed = true;
    g.me.pos = {178, 215, world.height(178, 215)};
    g.squad[WHITLOCK].pos = {182, 211, world.height(182, 211)};
    Dino &r = g.dino[5];
    r = Dino{};
    r.species = RAPTOR; r.active = true; r.health = 60; r.mood = STALK; r.timer = 60;
    r.pos = r.home = Vec{178, 215} - Vec{cosf(g.me.yaw), sinf(g.me.yaw)} * 14;
    r.pos.z = world.height(r.pos.x, r.pos.y);
    for (int i = 0; i < 60 * 60 && r.mood != DEAD; ++i) {
        g.step({}, 1 / 60.f);
        g.me.health = 100;
        r.timer = fmaxf(r.timer, 1);
    }
    check(g.warnings > 0, "keine Warnung vor dem Räuber im Rücken");
    check(r.mood == DEAD && g.helped == 1 && g.kills == 0, "Whitlock trifft nichts");
    puts("Alle Prüfungen bestanden");
}
