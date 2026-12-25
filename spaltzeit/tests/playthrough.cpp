// Spielt Kapitel 1 mit einem einfachen Testspieler durch, ohne Dreamcast.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "pilot.h"

static void check(bool ok, const char *what) {
    if (!ok) { printf("FEHLER: %s\n", what); exit(1); }
}

int main(int argc, char **argv) {
    FILE *f = fopen(argc > 1 ? argv[1] : "world.bin", "rb");
    check(f, "world.bin fehlt");
    std::vector<uint8_t> data(4 << 20);
    data.resize(fread(data.data(), 1, data.size(), f));
    fclose(f);
    check(world.load(data.data(), data.size()), "Format der Insel");
    check(!World{}.load(data.data(), data.size() - 1), "gekürzte Datei muss abgelehnt werden");

    // Alle Wege sind begehbar
    for (int i = 0; i < 8; ++i) for (int k = 0; k <= 60; ++k) {
        Vec p = mix(TRAIL[i], TRAIL[i + 1], k / 60.f);
        if (world.normal(p.x, p.y).z < .74f || world.height(p.x, p.y) < -.2f) {
            printf("Weg %d bei %.0f %.0f: Neigung %.2f, Höhe %.1f\n", i, p.x, p.y, world.normal(p.x, p.y).z, world.height(p.x, p.y));
            check(false, "Pfad nicht begehbar");
        }
    }

    static Game g;
    for (float dt : {1 / 60.f, 1 / 30.f, 1 / 20.f}) {
        g.reset();
        int goal = -1;
        float t = 0;
        while (g.screen != Game::OUTRO) {
            if (g.goal != goal) printf("  %5.1f s  Ziel %d  Leben %.0f  Munition %d+%d\n", t, goal = g.goal, g.me.health, g.me.clip, g.me.spare);
            g.step(play(g), dt);
            t += dt;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Spieler ungültig");
            for (const Dino &d : g.dino) check(!d.active || std::isfinite(d.pos.x + d.pos.y + d.pos.z + d.yaw), "Dino ungültig");
            check(g.me.pos.z > world.height(g.me.pos.x, g.me.pos.y) - .1f, "Spieler unter dem Boden");
            if (t > 900) { printf("steht bei %.0f %.0f, Ziel %d\n", g.me.pos.x, g.me.pos.y, g.goal); check(false, "Kapitel nicht geschafft"); }
        }
        printf("dt %.3f: geschafft nach %.0f s, %d erlegt, %d Neustarts\n", dt, t, g.kills, g.deaths);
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
    puts("Alle Prüfungen bestanden");
}
