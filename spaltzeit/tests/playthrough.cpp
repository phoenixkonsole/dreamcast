// Spielt Kapitel 1 mit einem einfachen Testspieler durch, ohne Dreamcast.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "pilot.h"
#include "../src/score.h"
#include "../src/text.h"
#include <cstring>

static void check(bool ok, const char *what) {
    if (!ok) { printf("FEHLER: %s\n", what); exit(1); }
}

// Schreibt mit, welches Stück wie lange spielt. Ein Stück darf nicht nach Sekunden wieder wechseln
static std::vector<std::pair<std::string, float>> music;
static Input heard(Game &g) {
    static float last = 0;
    const char *t = score::track(g);
    const std::string name = t ? t : "still";
    if (music.empty() || music.back().first != name) music.push_back({name, 0});
    music.back().second += fmaxf(g.time - last, 0);
    last = g.time;
    return play(g);
}
static void programme() {
    printf("Musik:");
    for (auto &[name, s] : music) printf(" %s %.0f", name.c_str(), s);
    puts("");
    music.clear();
}

// Vorspiel vom ersten Schuss bis zum Aufschlag
static void prologue(Game &g, float dt) {
    g.reset();
    float t = 0, stages[night::OVER + 1] = {};
    int stage = -1;
    while (g.screen != Game::PLAY || g.prologue()) {
        if (g.screen == Game::PLAY && g.stage != stage) printf("  %5.1f s  Abschnitt %d  Leben %.0f  Rumpf %.0f  %d erlegt\n", t, stage = g.stage, g.me.health, g.heli.hull, g.foesDown);
        g.step(heard(g), dt);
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
    programme();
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

// Kapitel 2: Karte, Schleichen, Bogen, dann der ganze Weg
static void second(Game &g) {
    using namespace valley;
    g.reset();
    g.beginValley(ARRIVE);
    for (int i = 0; i + 1 < TRAILS; ++i) for (int k = 0; k <= 60; ++k) {
        Vec p = mix(valley::TRAIL[i], valley::TRAIL[i + 1], k / 60.f), q = p;
        world.push(q, .5f);
        if (world.normal(p.x, p.y).z < .74f || flat(p, q) > (p.y > 230 ? 2.f : .01f)) { printf("Pfad %d bei %.0f %.0f\n", i, p.x, p.y); check(false, "Kapitel 2: Pfad versperrt"); }
    }
    for (const Post &p : POSTS) {
        Vec a{p.x, p.y}, q = a;
        world.push(q, .4f);
        if (flat(a, q) > .3f) { printf("Posten %.0f %.0f\n", p.x, p.y); check(false, "Posten steckt fest"); }
    }
    // Die Treppe trägt, die Absätze halten auf
    Vec p{PYRAMID.x, PYRAMID.foot - 3, PYRAMID.ground};
    for (float y = p.y; y < TOP.y; y += .3f) { Vec q{p.x, y, 0}; check(world.passable(p, q), "Treppe versperrt"); p = {q.x, q.y, world.height(q.x, q.y)}; }
    check(fabsf(p.z - PYRAMID.ground - PYRAMID.height) < .1f, "Treppe endet nicht oben");
    check(!world.passable({PYRAMID.x + 20, PYRAMID.y - PYRAMID.base - .2f, PYRAMID.ground}, {PYRAMID.x + 20, PYRAMID.y - PYRAMID.base + .2f}), "Stufenwand ist offen");

    // Bogen: auf 15, 25 und 40 m trifft, wer richtig zielt
    for (float r : {15.f, 25.f, 40.f}) {
        g.beginValley(SNEAK);
        g.screen = Game::PLAY;
        for (Soldier &f : g.foe) f.active = false;
        for (Dino &d : g.dino) d.active = false;
        g.me.pos = {240, 300 - r, 0};
        g.me.pos.z = world.height(g.me.pos.x, g.me.pos.y);
        g.vale = NONE;
        g.silent = g.arrowsOut = 0;
        Soldier &f = g.foe[0];
        f = Soldier{};
        f.kind = Soldier::ARCHER; f.active = true; f.group = 0; f.burnt = f.yaw = PI / 2;
        f.pos = {240, 300, world.height(240, 300)};
        const Vec to = f.pos + Vec{0, 0, 1.15f + 4.9f * r / 46 * (r - 25) / 46} - g.eye();
        g.me.yaw = PI / 2;
        g.me.pitch = atan2f(to.z, r);
        Input in;
        in.fire = in.aim = true;
        for (int i = 0; i < 40; ++i) g.step(in, 1 / 30.f);
        check(g.me.draw >= 1, "Bogen spannt nicht");
        in.fire = false;
        for (int i = 0; i < 45; ++i) g.step(in, 1 / 30.f);
        if (f.health > 0) { printf("Entfernung %.0f\n", r); check(false, "Pfeil trifft nicht"); }
        check(g.silent == 1 && g.arrowsOut == 1, "lautloser Treffer nicht gezählt");
    }
    // Geduckt im Gras bleibt man unentdeckt, stehend nicht
    for (bool hide : {true, false}) {
        g.beginValley(SNEAK);
        g.screen = Game::PLAY;
        for (Dino &d : g.dino) d.active = false;
        for (Soldier &f : g.foe) f.active = false;
        Vec at{};
        for (uint32_t i = 0; i < world.first[world.chunks * world.chunks] && at.x == 0; ++i) {
            const Plant &q = world.plants[i];
            if (q.kind != TUFT || flat({q.x, q.y}, VILLAGE) > 32) continue;
            const Vec o{q.x, q.y + 11, world.height(q.x, q.y + 11) + 1.55f};
            const Vec d = Vec{q.x, q.y, q.z + 1.2f} - o;
            if (world.trace(o, unit(d), length(d)) > length(d) - .8f) at = {q.x, q.y, q.z};
        }
        check(at.x > 0, "kein Gras im Dorf");
        g.me.pos = at;
        Soldier &f = g.foe[0];
        f = Soldier{};
        f.kind = Soldier::ARCHER; f.active = true; f.group = 1; f.burnt = f.yaw = -PI / 2;
        f.pos = {at.x, at.y + 11, world.height(at.x, at.y + 11)};
        Input in;
        in.crouch = hide;
        for (int i = 0; i < 180; ++i) g.step(in, 1 / 30.f);
        check(g.alarm[1] != hide, hide ? "im Gras entdeckt" : "stehend nicht entdeckt");
    }
    for (float dt : {1 / 60.f, 1 / 30.f, 1 / 20.f}) {
        g.reset();
        g.embark(2);
        float t = 0;
        int stage = -1;
        while (g.screen != Game::OUTRO) {
            if (g.screen == Game::PLAY && g.vale != stage) printf("  %5.1f s  Kapitel 2, Abschnitt %d  Leben %.0f  Pfeile %d  %d erlegt, Whitlock %d\n", t, stage = g.vale, g.me.health, g.me.arrows, g.foesDown, g.mateHits);
            const int deaths = g.deaths;
            g.step(heard(g), dt);
            if (g.deaths != deaths) printf("  %5.1f s  Neustart in Abschnitt %d\n", t, g.vale);
            t += dt;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Kapitel 2: Spieler ungültig");
            for (const Soldier &s : g.foe) if (s.active) check(std::isfinite(s.pos.x + s.pos.y + s.pos.z + s.yaw + s.pitch), "Kapitel 2: Krieger ungültig");
            for (const Shaft &s : g.shaft) if (s.live) check(std::isfinite(s.pos.x + s.pos.y + s.pos.z + s.vel.x + s.vel.z), "Kapitel 2: Pfeil ungültig");
            const Soldier &w = g.squad[WHITLOCK];
            check(std::isfinite(w.pos.x + w.pos.y + w.pos.z + w.yaw + w.pitch) && flat(w.pos, g.me.pos) < 60, "Kapitel 2: Whitlock verloren");
            check(g.me.pos.z > world.height(g.me.pos.x, g.me.pos.y) - .1f, "Kapitel 2: Spieler unter dem Boden");
            if (t > 900) { printf("steht bei %.0f %.0f %.0f, Abschnitt %d, Leben %.0f, Pfeile %d\n", g.me.pos.x, g.me.pos.y, g.me.pos.z, g.vale, g.me.health, g.me.arrows); check(false, "Kapitel 2 nicht geschafft"); }
        }
        programme();
        printf("dt %.3f: Kapitel 2 nach %.0f s, %d erlegt, davon %d lautlos, Whitlock %d, %d Schuss, %d Neustarts\n", dt, t, g.foesDown, g.silent, g.mateHits, g.arrowsOut, g.deaths);
    }
}

// Kapitel 3: Karte, Schollen, Schild und Schwert, dann der ganze Weg
static void third(Game &g) {
    using namespace ice;
    g.reset();
    g.beginIce(LANDING);
    for (int i = 0; i + 1 < TRAILS; ++i) for (int k = 0; k <= 60; ++k) {
        Vec p = mix(ice::TRAIL[i], ice::TRAIL[i + 1], k / 60.f), q = p;
        world.push(q, .5f);
        if (world.normal(p.x, p.y).z < .74f || flat(p, q) > .01f) { printf("Pfad %d bei %.0f %.0f\n", i, p.x, p.y); check(false, "Kapitel 3: Pfad versperrt"); }
    }
    for (Vec a : {ice::START, SWORD, OFFER, SHORE, RING, LOOKOUT}) { Vec q = a; world.push(q, .5f); check(flat(a, q) < .01f, "Kapitel 3: Ort verstellt"); }
    // Das Netz der Schollen deckt das dünne Eis lückenlos und nichts sonst
    int hit[SLABS] = {};
    for (float x = 190; x < 290; x += .37f) for (float y = 215; y < 275; y += .37f) {
        const int k = slabAt({x, y});
        const bool in = x >= THIN_X && x < THIN_X + ACROSS * SLAB_X && y >= THIN_Y && y < THIN_Y + DOWN * SLAB_Y;
        check((k >= 0) == in && k < SLABS, "Scholle fehlt");
        if (k >= 0) ++hit[k];
        if (in) check(fabsf(world.height(x, y)) < .001f, "dünnes Eis liegt schief");
    }
    for (int n : hit) check(n > 100, "Scholle zu klein");
    // Zweikampf nach Plan: der Schild hält, im letzten Moment gehoben öffnet er den Gegner
    auto duel = [&](float raise, float &lost, bool &open) {
        g.beginIce(MELEE);
        g.screen = Game::PLAY;
        for (Soldier &f : g.foe) f.active = false;
        for (Soldier &w : g.squad) w.active = false;
        g.me.pos = {240, 292, 0};
        g.me.yaw = PI / 2;
        Soldier &f = g.foe[8];
        f = Soldier{};
        f.who = ENEMY; f.kind = Soldier::SWORD; f.active = f.fight = true; f.health = 64; f.mark = PLAYER; f.rethink = 99;
        f.pos = f.aim = {240, 293.6f, 0};
        f.yaw = -PI / 2;
        const int before = g.parried;
        lost = g.me.health;
        for (float t = 0; t < 4 && f.stun <= 0; t += 1 / 60.f) {
            Input in;
            in.aim = f.swing > 0 ? f.swing > .5f : f.draw > raise;
            g.points = 9;
            g.step(in, 1 / 60.f);
            if (f.swing > 0 && f.swing < .5f) break;
        }
        lost -= g.me.health;
        open = g.parried > before;
    };
    float lost; bool open;
    duel(2, lost, open); check(lost < 1 && !open ? false : true, "Kapitel 3: Hieb ohne Schild tut nichts");
    duel(.05f, lost, open); check(lost <= 0 && !open, "Schild von Anfang an oben: gehalten, aber keine Parade");
    duel(.93f, lost, open); check(lost <= 0 && open, "Schild im letzten Moment: keine Parade");
    // Zwei leichte Hiebe fällen einen ungeschützten Gegner, einer von oben auch
    for (float hold : {.05f, .55f}) {
        g.beginIce(MELEE);
        g.screen = Game::PLAY;
        for (Soldier &f : g.foe) f.active = false;
        for (Soldier &w : g.squad) w.active = false;
        g.me.pos = {240, 292, 0};
        g.me.yaw = PI / 2;
        Soldier &f = g.foe[8];
        f = Soldier{};
        f.who = ENEMY; f.kind = Soldier::PIKE; f.active = true; f.health = 64; f.stun = 9; f.pos = f.aim = {240, 293.7f, 0}; f.yaw = -PI / 2;
        int blows = 0;
        for (; blows < 4 && f.health > 0; ++blows) {
            g.points = 9;
            for (float t = 0; t < 1.4f; t += 1 / 30.f) { Input in; in.fire = t < hold; g.step(in, 1 / 30.f); }
        }
        if (blows != (hold < .1f ? 2 : 1)) { printf("%d Hiebe, Leben %.0f\n", blows, f.health); check(false, "Schwert trifft nicht wie geplant"); }
    }
    // Wer im Getümmel nur steht, fällt
    g.beginIce(MELEE);
    g.screen = Game::PLAY;
    float t0 = 0;
    for (; t0 < 90 && g.screen == Game::PLAY; t0 += 1 / 30.f) g.step({}, 1 / 30.f);
    printf("ohne Gegenwehr: gefallen nach %.0f s\n", t0);
    check(g.screen == Game::FALLEN, "Kapitel 3 ist ohne Gegenwehr zu schaffen");
    // Wer auf dem brechenden Eis stehen bleibt, geht unter
    g.beginIce(RETREAT);
    g.screen = Game::PLAY;
    g.me.pos = {240, 235, 0};
    for (t0 = 0; t0 < 30 && g.screen == Game::PLAY; t0 += 1 / 30.f) g.step({}, 1 / 30.f);
    check(g.screen == Game::FALLEN && g.lake == BREAKING, "das Eis trägt immer noch");
    for (float dt : {1 / 60.f, 1 / 30.f, 1 / 20.f}) {
        g.reset();
        g.embark(3);
        float t = 0;
        int stage = -1;
        while (g.screen != Game::OUTRO) {
            if (g.screen == Game::PLAY && g.lake != stage) printf("  %5.1f s  Kapitel 3, Abschnitt %d  Leben %.0f  %d gefallen, davon %d durch den Spieler, %d Paraden\n", t, stage = g.lake, g.me.health, g.felled, g.kills, g.parried);
            const int deaths = g.deaths;
            g.step(heard(g), dt);
            if (g.deaths != deaths) printf("  %5.1f s  Neustart in Abschnitt %d\n", t, g.lake);
            t += dt;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Kapitel 3: Spieler ungültig");
            for (const Soldier &s : g.foe) if (s.active) check(std::isfinite(s.pos.x + s.pos.y + s.pos.z + s.yaw) && (s.health <= 0 || s.pos.z > -1.3f), "Kapitel 3: Kämpfer ungültig");
            for (const Rider &r : g.rider) if (r.active) check(std::isfinite(r.pos.x + r.pos.y + r.pos.z + r.yaw), "Kapitel 3: Reiter ungültig");
            const Soldier &w = g.squad[WHITLOCK];
            check(std::isfinite(w.pos.x + w.pos.y + w.pos.z + w.yaw) && flat(w.pos, g.me.pos) < 60, "Kapitel 3: Whitlock verloren");
            check(g.foe[Game::ARTUS].health > 0, "Artus ist gefallen");
            if (t > 900) { printf("steht bei %.0f %.0f, Abschnitt %d, Leben %.0f, Artus %.0f %.0f\n", g.me.pos.x, g.me.pos.y, g.lake, g.me.health, g.foe[Game::ARTUS].pos.x, g.foe[Game::ARTUS].pos.y); check(false, "Kapitel 3 nicht geschafft"); }
        }
        programme();
        int sunk = 0;
        for (const Rider &r : g.rider) sunk += r.active;
        check(sunk == 0, "Reiter übrig");
        printf("dt %.3f: Kapitel 3 nach %.0f s, %d gefallen, davon %d durch den Spieler, %d Paraden, %d Neustarts\n", dt, t, g.felled, g.kills, g.parried, g.deaths);
    }
}

// Kapitel 4: Stadtplan, Wegfindung, dann der ganze Ablauf
static void fourth(Game &g, int only) {
    using namespace city;
    g.reset();
    g.beginCity(ARRIVE);
    for (int i = 0; i + 1 < PATHS; ++i) for (int k = 0; k <= 60; ++k) {
        Vec p = mix(PATH[i], PATH[i + 1], k / 60.f), q;
        p.z = world.land(p.x, p.y);
        q = p;
        world.push(q, .4f);
        if (flat(p, q) > .6f) { printf("Weg %d bei %.0f %.0f\n", i, p.x, p.y); check(false, "Kapitel 4: Artus' Weg versperrt"); }
    }
    for (int rate : {60, 30, 20}) {
        if (only && rate != only) continue;
        const float dt = 1.f / rate;
        g.reset();
        g.beginCity(ARRIVE);
        g.screen = Game::PLAY;
        g.deaths = 0;
        float t = 0, still = 0;
        int stage = -1;
        Vec last;
        while (g.screen != Game::OUTRO) {
            if (g.screen == Game::PLAY && g.town != stage) { printf("  %5.1f s  Stadt %d  Leben %.0f  Gegner %d  Neustarts %d\n", t, stage = g.town, g.me.health, g.felled, g.deaths); still = 0; }
            g.step(heard(g), dt);
            t += dt;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z + g.me.yaw), "Kapitel 4: Spieler ungültig");
            for (const Soldier &f : g.foe) if (f.active) check(std::isfinite(f.pos.x + f.pos.y + f.pos.z + f.yaw), "Kapitel 4: Figur ungültig");
            check(g.me.pos.x > 60 && g.me.pos.x < 230 && g.me.pos.y > 40 && g.me.pos.y < 256, "Kapitel 4: Spieler außerhalb");
            still = flat(g.me.pos, last) > .02f || g.town == FEAST ? 0 : still + dt;
            last = g.me.pos;
            if (t > 700) { printf("steht bei %.1f %.1f %.1f, Abschnitt %d, Gegner %d\n", g.me.pos.x, g.me.pos.y, g.me.pos.z, g.town, g.felled); check(false, "Kapitel 4 nicht geschafft"); }
        }
        check(g.town == DONE && g.reflected > 0 && g.gateBroken, "Kapitel 4: Ablauf unvollständig");
        programme();
        printf("dt %.3f: Kapitel 4 %.0f s, %d Neustarts, %d Kugeln zurückgeworfen, %d Feuer\n", dt, t, g.deaths, g.reflected, g.fires);
    }
}

// Kapitel 5: Wege, Mauer als Deckung, dann der ganze Ablauf bei drei Bildraten
static void fifth(Game &g, int only) {
    using namespace war;
    g.reset();
    g.beginWar(WAKE);
    auto road = [&](const Vec *p, int n, const char *name) {
        for (int i = 0; i + 1 < n; ++i) for (int k = 0; k <= 40; ++k) {
            const Vec a = mix(p[i], p[i + 1], k / 40.f);
            Vec q = a;
            q.z = world.height(a.x, a.y);
            world.push(q, .45f);
            if (world.normal(a.x, a.y).z < .74f || q.z < -.3f || flat(a, q) > .9f) { printf("%s %d bei %.0f %.0f: Neigung %.2f, Höhe %.1f, geschoben %.1f\n", name, i, a.x, a.y, world.normal(a.x, a.y).z, q.z, flat(a, q)); check(false, "Kapitel 5: Weg versperrt"); }
        }
    };
    road(PATH, sizeof PATH / sizeof *PATH, "Mais");
    road(FLANK, FLANKS, "Wald");
    road(LANE, LANES - 1, "Dorf");
    road(ROAD + 1, sizeof ROAD / sizeof *ROAD - 2, "Straße");
    // Hinter der Mauer schützt Ducken, im Stehen nicht
    g.beginWar(HOLD);
    g.me.pos = {176, 198.8f, world.height(176, 198.8f)};
    const Vec gun{176, 244, world.height(176, 244) + 1.5f};
    g.me.eye = 1.7f;
    check(g.exposed(gun), "Kapitel 5: im Stehen nicht zu treffen");
    g.me.eye = .95f;
    check(!g.exposed(gun), "Kapitel 5: die Mauer schützt nicht");
    int run = 0;
    for (float dt : {1 / 60.f, 1 / 30.f, 1 / 20.f}) {
        if (only && only != ++run) continue;
        g.reset();
        g.embark(5);
        float t = 0, last = 0;
        int part = -1, step = -9;
        while (g.screen != Game::OUTRO) {
            if (g.field != part || g.phase != step) {
                printf("  %5.1f s (%3.0f)  Abschnitt %d.%d  Welle %d  Leben %.0f  %d erlegt, %d gebrochen, %d Neustarts\n", t, t - last, part = g.field, step = g.phase, g.wave, g.me.health, g.kills, g.breaks, g.deaths);
                last = t;
            }
            g.step(heard(g), dt);
            t += dt;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z + g.me.yaw), "Kapitel 5: Spieler ungültig");
            for (const Soldier &f : g.foe) if (f.active) check(std::isfinite(f.pos.x + f.pos.y + f.pos.z + f.yaw), "Kapitel 5: Figur ungültig");
            for (const Extra &e : g.extra) if (e.active) check(std::isfinite(e.pos.x + e.pos.y + e.pos.z), "Kapitel 5: Fußvolk ungültig");
            if (t > 900) { printf("steht bei %.1f %.1f %.1f, Abschnitt %d.%d, noch %d Gegner\n", g.me.pos.x, g.me.pos.y, g.me.pos.z, g.field, g.phase, g.foesLeft()); check(false, "Kapitel 5 nicht geschafft"); }
        }
        check(g.field == DONE && g.ruin > 5, "Kapitel 5: Ablauf unvollständig");
        programme();
        printf("dt %.3f: Kapitel 5 %.0f s, %d Neustarts, %d Schüsse, %d erlegt, %d im letzten Abschnitt pariert, Whitlock %d\n", dt, t, g.deaths, g.shots, g.kills, g.parried, g.helped);
    }
}

// Kapitel 6: Wege, Deckung und dreimal ganz durch
static void sixth(Game &g, int only) {
    using namespace shore;
    g.reset();
    g.beginShore(HOLD);
    auto road = [&](const Vec *p, int n, const char *name) {
        for (int i = 0; i + 1 < n; ++i) {
            Vec at = p[i];
            at.z = world.height(at.x, at.y);
            for (int k = 1; k <= 60; ++k) {
                const Vec a = mix(p[i], p[i + 1], k / 60.f);
                Vec q = a;
                q.z = world.height(a.x, a.y);
                world.push(q, .4f);
                if (!world.passable(at, a) || flat(a, q) > .6f) { printf("%s %d bei %.1f %.1f: Höhe %.2f nach %.2f, Neigung %.2f, geschoben %.1f\n", name, i, a.x, a.y, at.z, q.z, world.normal(a.x, a.y).z, flat(a, q)); check(false, "Kapitel 6: Weg versperrt"); }
                at = {a.x, a.y, world.height(a.x, a.y)};
            }
        }
    };
    road(PATH, PATHS, "Schlucht");
    road(TRENCH, TRENCHES, "Graben");
    road(SIDE, 3, "Seitengraben");
    for (int c = 0; c < CRATERS; ++c) for (int k = 0; k < 8; ++k) {     // aus jedem Trichter kommt man heraus
        Vec at{CRATER[c].x, CRATER[c].y, world.height(CRATER[c].x, CRATER[c].y)};
        for (int n = 1; n <= 80; ++n) {
            Vec a = CRATER[c] + Vec{cosf(k * .785f), sinf(k * .785f)} * (n * .1f);
            a.z = world.height(a.x, a.y);
            if (!world.passable(at, a)) { printf("Trichter %d, Richtung %d: %.1f %.1f, Höhe %.2f nach %.2f\n", c, k, a.x, a.y, at.z, a.z); break; }
            at = a;
        }
    }
    // Geduckt deckt jede Stelle auf dem Weg, im Stehen keine
    g.beginShore(BEACH);
    bool bad = false;
    for (int k = 1; k < COVERS; ++k) for (float tall : {.95f, 1.7f}) {
        g.me.pos = {COVER[k].x, COVER[k].y, world.height(COVER[k].x, COVER[k].y)};
        g.me.eye = tall;
        int seen = 0;
        for (int n = 1; n < 3; ++n) seen += g.exposed(g.nest[n].at + Vec{0, -3.4f, 1.75f});
        if (tall < 1 ? seen > 0 : seen == 0) { printf("Deckung %d (%.1f %.1f), Auge %.2f: %d Nester sehen ihn\n", k, COVER[k].x, COVER[k].y, tall, seen); bad |= tall < 1; }
    }
    check(!bad, "Kapitel 6: Deckung schützt nicht");
    int run = 0;
    for (float dt : {1 / 60.f, 1 / 30.f, 1 / 20.f}) {
        if (only && only != ++run) continue;
        g.reset();
        g.embark(6);
        float t = 0, last = 0;
        int part = -1, step = -9;
        while (g.screen != Game::OUTRO) {
            if (g.beach != part || g.phase + g.wave * 10 != step) {
                printf("  %5.1f s (%3.0f)  Abschnitt %d.%d  Welle %d  Leben %.0f  %d+%d Schuss, %d gefallen, %d Neustarts\n", t, t - last, part = g.beach, g.phase, g.wave, g.me.health, g.me.clip, g.me.spare, g.foesDown, g.deaths);
                step = g.phase + g.wave * 10;
                last = t;
            }
            const int died = g.deaths;
            g.step(heard(g), dt);
            if (g.deaths != died) printf("        Neustart in Abschnitt %d\n", g.beach);
            t += dt;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z + g.me.yaw), "Kapitel 6: Spieler ungültig");
            for (const Soldier &f : g.foe) if (f.active) check(std::isfinite(f.pos.x + f.pos.y + f.pos.z + f.yaw), "Kapitel 6: Figur ungültig");
            for (const Extra &e : g.extra) if (e.active) check(std::isfinite(e.pos.x + e.pos.y + e.pos.z), "Kapitel 6: Fußvolk ungültig");
            if (g.beach > LANDING) check(flat(g.squad[WHITLOCK].pos, g.me.pos) < 60, "Kapitel 6: Whitlock verloren");
            if (t > 700) { const Input in = play(g); const Vec to = g.target(); printf("Eingabe: vor %.1f seit %.1f dreh %.1f Feuer %d geduckt %d, Ziel %.1f %.1f, Blick %.2f, Gesundheit %.0f, Laden %.1f, Schuss %d+%d\n", in.forward, in.side, in.turn, in.fire, in.crouch, to.x, to.y, g.me.yaw, g.me.health, g.me.reload, g.me.clip, g.me.spare); for (const Soldier &f : g.foe) if (f.active && f.health > 0) printf("  %d %.1f %.1f %.1f Kampf %d\n", f.ours, f.pos.x, f.pos.y, f.pos.z, f.fight); printf("steht bei %.1f %.1f %.1f, Abschnitt %d.%d, noch %d Gegner\n", g.me.pos.x, g.me.pos.y, g.me.pos.z, g.beach, g.phase, g.foesLeft()); check(false, "Kapitel 6 nicht geschafft"); }
        }
        check(g.beach == DONE && g.breach > 0 && g.ruin > 0, "Kapitel 6: Ablauf unvollständig");
        programme();
        printf("dt %.3f: Kapitel 6 %.0f s, %d Neustarts, %d Schüsse, %d gefallen\n", dt, t, g.deaths, g.shots, g.foesDown);
    }
}

// Kapitel 8: Straßen, Gespräche und das Dach, dann dreimal ganz durch
static void eighth(Game &g, int only) {
    using namespace neon;
    g.reset();
    g.beginNeon(ARRIVE);
    for (const Link &l : LINKS) {
        const Vec a = NODES[l.a], b = NODES[l.b];
        float least = 1e9f;
        for (int k = 1; k < 60; ++k) {                  // Dinge dürfen im Weg stehen, aber man muss vorbeikommen
            const Vec p = mix(a, b, k / 60.f);
            Vec q{p.x, p.y, world.height(p.x, p.y)};
            world.push(q, .4f);
            least = fminf(least, 9 - flat(p, q));
            if (flat(p, q) > 2.6f || q.z > 2.2f) { printf("bei %.1f %.1f: geschoben %.1f, Höhe %.1f\n", p.x, p.y, flat(p, q), q.z); check(false, "Kapitel 8: Straße versperrt"); }
        }
    }
    check(world.height(TOP.x, TOP.y) == ROOF && world.height(RIFT.x, RIFT.y) == ROOF, "Kapitel 8: Dach fehlt");
    for (float s = 0; s < WAYPOINTS - 1.1f; s += .02f) {
        const Vec p = wayAt(s);
        for (int k = 0; k < 8; ++k) { const Vec q = p + Vec{cosf(k * .785f) * 4, sinf(k * .785f) * 4, -2}; if (s > 1 && s < WAYPOINTS - 1.6f && world.solid(q)) { printf("s %.2f bei %.1f %.1f %.1f\n", s, q.x, q.y, q.z); check(false, "Kapitel 8: Wagen streift ein Haus"); } }
    }
    for (int run = 1; run < 4; ++run) if (!only || only == run) {
        const float dt = run == 1 ? 1 / 60.f : run == 2 ? 1 / 30.f : 1 / 20.f;
        g.reset();
        g.embark(8);
        int era = -1, crowd = 0;
        float t = 0, since = 0, least = 100;
        while (g.screen != Game::OUTRO) {
            if (g.era != era) { printf("  %5.1f s  Abschnitt %d  Leben %.0f  Munition %d+%d  %d erlegt  %d Neustarts  (vorher mindestens %.0f)\n", t, era = g.era, g.me.health, g.me.clip, g.me.spare, g.foesDown, g.deaths, least); since = t; least = 100; }
            least = fminf(least, g.me.health);
            g.step(heard(g), dt);
            t += dt;
            if (g.screen == Game::INTRO) continue;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Spieler ungültig");
            int out = 0;
            for (const Extra &e : g.extra) if (e.active) { check(std::isfinite(e.pos.x + e.pos.y + e.pos.z + e.phase), "Passant ungültig"); out += e.fall <= 0 && flat(e.pos, g.me.pos) < 60; }
            crowd = out > crowd ? out : crowd;
            for (const Soldier &f : g.foe) check(!f.active || std::isfinite(f.pos.x + f.pos.y + f.pos.z + f.yaw + f.phase), "Diener ungültig");
            for (const Strider &w : g.strider) check(!w.active || std::isfinite(w.pos.x + w.pos.y + w.foot[0].x + w.foot[3].z), "Läufer ungültig");
            for (const Drone &d : g.drone) check(!d.active || std::isfinite(d.pos.x + d.pos.y + d.pos.z), "Drohne ungültig");
            check(g.era == RIDE || flat(g.squad[WHITLOCK].pos, g.me.pos) < 60, "Whitlock verloren");
            bool free = g.era == RIDE || g.walkable(g.me.pos);          // höchstens anderthalb Meter neben dem Wegenetz
            for (int k = 0; k < 16 && !free; ++k) free = g.walkable(g.me.pos + Vec{cosf(k * .785f), sinf(k * .785f)} * (k < 8 ? .8f : 1.6f));
            if (!free) { printf("steckt bei %.1f %.1f, Weg nach %.1f %.1f\n", g.me.pos.x, g.me.pos.y, g.route().x, g.route().y); check(false, "Spieler steckt in einem Haus"); }
            check(g.era != SUMMIT || g.me.pos.z > ROOF - .2f, "vom Dach gefallen");
            if (t - since > 260) { printf("steht bei %.1f %.1f, Abschnitt %d, Leben %.0f, Ziel %.1f %.1f, Läufer %.0f\n", g.me.pos.x, g.me.pos.y, g.era, g.me.health, g.target().x, g.target().y, g.strider[0].health); check(false, "Kapitel 8 nicht geschafft"); }
        }
        check(g.era == DONE && crowd > 60, "Kapitel 8: Ablauf unvollständig");
        programme();
        printf("dt %.3f: Kapitel 8 %.0f s, %d Neustarts, %d erlegt, höchstens %d auf der Straße\n", dt, t, g.deaths, g.foesDown, crowd);
    }
}

// Kapitel 7: Wege draußen und an Bord, die Sperren, und dreimal ganz durch
static void seventh(Game &g, int only) {
    using namespace last;
    g.reset();
    g.beginLast(ARRIVE);
    auto road = [&](Vec a, Vec b, float room) {
        Vec at{a.x, a.y, world.height(a.x, a.y)};
        for (int k = 1; k <= 60; ++k) {
            const Vec p = mix(a, b, k / 60.f);
            Vec q{p.x, p.y, world.height(p.x, p.y)};
            world.push(q, .4f);
            if (!world.passable(at, q) || flat(p, q) > room || q.z < -.2f) { printf("bei %.1f %.1f: Höhe %.2f nach %.2f, geschoben %.1f\n", p.x, p.y, at.z, q.z, flat(p, q)); check(false, "Kapitel 7: Weg versperrt"); }
            at = q;
        }
    };
    for (int i = 0; i + 1 < PATHS; ++i) road(PATH[i], PATH[i + 1], 1.2f);
    for (Vec p : {ARMS_AT, LEVER}) { Vec q{p.x, p.y, world.height(p.x, p.y)}; world.push(q, .4f); check(flat(p, q) < .8f, "Kapitel 7: Ziel steckt fest"); }
    g.beginLast(BRIDGE);
    for (float x : {407.6f, 412.4f}) for (float y : {90.f, 132.f, 176.f}) road({x, y - 6}, {x, y + 6}, .3f);
    for (const Post &p : POSTS) if (p.group >= 3) { Vec q{p.x, p.y, DECK}; world.push(q, .3f); check(flat(q, {p.x, p.y}) < .3f && world.height(p.x, p.y) == DECK, "Kapitel 7: Wache steht in der Wand"); }
    for (int k = 0; k < 3; ++k) {                       // die Sperre hält, bis der Raum leer ist
        g.beginLast(Stage(CARGO + k));
        const float y = ROOMS[k * 2].y1;
        Vec p{410, y - .3f, DECK};
        for (int n = 0; n < 60; ++n) { p.y += .06f; world.push(p, .4f); }
        check(p.y < y + .3f, "Kapitel 7: Sperre hält nicht");
        check(world.trace({410, y - 3, DECK + 1.4f}, {0, 1, 0}, 20) < 4, "Kapitel 7: Kugel fliegt durch die Sperre");
    }
    for (int run = 1; run < 4; ++run) if (!only || only == run) {
        const float dt = run == 1 ? 1 / 60.f : run == 2 ? 1 / 30.f : 1 / 20.f;
        g.reset();
        g.embark(7);
        int fate = -1, most = 0;
        float t = 0, since = 0;
        while (g.screen != Game::OUTRO) {
            if (g.fate != fate) { printf("  %5.1f s  Abschnitt %d  Leben %.0f  Munition %d+%d  %d erlegt  %d Neustarts\n", t, fate = g.fate, g.me.health, g.me.clip, g.me.spare, g.foesDown, g.deaths); since = t; }
            g.step(heard(g), dt);
            t += dt;
            if (g.screen == Game::INTRO) continue;
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Spieler ungültig");
            int awake = 0;
            for (const Imp &q : g.imp) if (q.active) { check(std::isfinite(q.pos.x + q.pos.y + q.pos.z + q.yaw + q.phase), "Kläffer ungültig"); awake += q.health > 0 && q.awake; }
            most = awake > most ? awake : most;
            for (const Dino &d : g.dino) check(!d.active || std::isfinite(d.pos.x + d.pos.y + d.pos.z + d.yaw), "Dino ungültig");
            check(flat(g.squad[WHITLOCK].pos, g.me.pos) < 60, "Whitlock verloren");
            check(!g.aboard || (g.me.pos.x > 392 && g.me.pos.x < 428 && g.me.pos.y > 44 && g.me.pos.y < 202 && g.me.pos.z > DECK - .1f), "durch die Schiffswand gefallen");
            if (t - since > 240) { printf("steht bei %.1f %.1f, Abschnitt %d, noch %d, Leben %.0f, Ziel %.1f %.1f\n", g.me.pos.x, g.me.pos.y, g.fate, g.rabble(g.fate < CARGO ? 2 : 3 + g.fate - CARGO), g.me.health, g.target().x, g.target().y); check(false, "Kapitel 7 nicht geschafft"); }
        }
        check(g.fate == DONE && most > 10, "Kapitel 7: Ablauf unvollständig");
        programme();
        printf("dt %.3f: Kapitel 7 %.0f s, %d Neustarts, %d erlegt, höchstens %d wach\n", dt, t, g.deaths, g.foesDown, most);
    }
}


// Spielstand: Von jedem Abschnitt aus lässt sich das Kapitel zu Ende spielen, Unsinn wird abgelehnt
static void resumed(Game &g, int chapter) {
    int good = 0;
    for (int act = 0; act < 256; ++act) for (int stage = 0; stage < 256; ++stage) {
        const Mark m{uint8_t(chapter), uint8_t(act), uint8_t(stage)};
        if (stage == Mark::FRESH && act) continue;
        g.saved = m;
        if (!g.resume(m)) continue;
        ++good;
        check(g.saved == m, "Spielstand beim Laden verloren");
        check(g.chapter == chapter, "falsches Kapitel");
        if (stage == Mark::FRESH) { check(g.screen == Game::INTRO, "Kapitel beginnt nicht mit seinen Karten"); continue; }
        check(g.screen == Game::PLAY && g.deaths == 0 && g.me.health > 0, "Abschnitt steht nicht");
        if (!(g.mark() == m)) { printf("Kapitel %d, Karte %d, Abschnitt %d wird zu %d, %d\n", chapter, act, stage, g.mark().act, g.mark().stage); check(false, "Marke stimmt nach dem Laden nicht"); }
        float t = 0;
        std::vector<Mark> seen{m};
        for (; g.screen != Game::OUTRO && t < 900; t += 1 / 30.f) {
            g.step(play(g), 1 / 30.f);
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Spieler ungültig");
            if (g.screen == Game::PLAY && !(g.mark() == seen.back())) {
                for (const Mark &o : seen) check(!(g.mark() == o), "Spielstand springt zurück");
                seen.push_back(g.mark());
                check(g.mark().stage != Mark::FRESH, "Spielstand fällt auf den Anfang zurück");
            }
        }
        if (g.screen != Game::OUTRO) printf("Kapitel %d, Karte %d, Abschnitt %d: nach %.0f s in %d, %d bei %.1f %.1f, Ziel %.1f %.1f, Leben %.0f, %d Neustarts\n", chapter, act, stage, t, g.mark().act, g.mark().stage, g.me.pos.x, g.me.pos.y, g.target().x, g.target().y, g.me.health, g.deaths);
        check(g.screen == Game::OUTRO, "Kapitel vom Spielstand aus nicht geschafft");
        check(g.mark() == Mark{uint8_t(chapter + 1), 0, Mark::FRESH}, "nach dem Kapitel wartet nicht das nächste");
        printf("  Spielstand Kapitel %d, Karte %d, Abschnitt %d: geschafft nach %.0f s, %d Neustarts, %d weitere Marken\n", chapter, act, stage, t, g.deaths, int(seen.size()) - 1);
    }
    check(good == (chapter == 1 ? 9 : chapter == 2 ? 5 : chapter == 3 ? 5 : chapter == 4 ? 7 : chapter == 5 ? 7 : chapter == 6 ? 10 : chapter == 7 ? 11 : chapter == 8 ? 9 : chapter == 9 ? 7 : 0), "Zahl der Abschnitte");
}

// Titelbild: Zeilen, Auswahl und Sprache; die Maus dreht unabhängig von der Bildrate
static void menu(Game &g) {
    auto press = [&](int dx, int dy, bool ok) { Input in; in.dx = dx; in.dy = dy; in.ok = ok; g.step(in, 1 / 30.f); };
    g.saved = {};
    g.title();
    check(g.row == Game::CHAPTER, "ohne Spielstand steht die Auswahl auf dem Kapitel");
    press(0, -1, false);
    check(g.row == Game::CHAPTER, "Weiterspielen ohne Spielstand");
    press(-1, 0, false);
    check(g.pick == 1, "Kapitel 0");
    for (int k = 0; k < Game::CHAPTERS; ++k) press(1, 0, false);
    check(g.pick == Game::CHAPTERS, "Kapitel jenseits des letzten");
    press(0, 1, false);
    const bool was = text::english;
    press(0, 0, true);
    check(g.row == Game::LANGUAGE && text::english != was && g.screen == Game::TITLE, "Sprache wechselt nicht");
    check(!strcmp(text::tr("Pause"), text::english ? "Paused" : "Pause"), "Übersetzung fehlt");
    press(1, 0, false);
    check(text::english == was, "Sprache wechselt nicht zurück");
    // Seite „Steuerung“: jede Zeile mit Steuerkreuz und A, B führt zurück, START beginnt aus jeder Zeile
    press(0, 1, false);
    check(g.row == Game::CONTROLS, "Steuerung nicht erreichbar");
    press(0, 1, false);
    check(g.row == Game::CONTROLS, "Zeile unter der letzten");
    press(0, 0, true);
    check(g.panel && g.slot == Game::SLOT_SENSE, "Seite Steuerung öffnet nicht");
    for (int k = 0; k < 20; ++k) press(1, 0, false);
    check(g.handling.sense == Handling::MOST && g.handling.rate() > 1.9f, "Empfindlichkeit oben");
    press(0, 0, true);
    check(g.handling.sense == 1 && g.handling.rate() < .6f, "Empfindlichkeit beginnt mit A nicht von vorn");
    press(-1, 0, false);
    check(g.handling.sense == 1, "Empfindlichkeit unten");
    press(0, 1, false);
    press(0, 0, true);
    check(g.handling.flip, "Umkehren geht nicht an");
    press(0, 1, false);
    press(0, 0, true);
    check(!g.panel && g.screen == Game::TITLE && g.row == Game::CONTROLS, "Zurück schließt die Seite nicht");
    press(0, 0, true);
    { Input in; in.back = true; g.step(in, 1 / 30.f); }
    check(!g.panel && g.screen == Game::TITLE, "B schließt die Seite nicht");
    { Input in; in.use = true; g.step(in, 1 / 30.f); }
    check(g.screen == Game::INTRO && g.chapter == Game::CHAPTERS, "START beginnt nicht das gewählte Kapitel");
    // Pause: B und START führen zurück ins Spiel, die Einstellungen überstehen den Weg zum Titelbild
    g.screen = Game::PLAY;
    auto rest = [&](int dy, bool ok, bool use = false, bool back = false) { Input in; in.dy = dy; in.ok = ok; in.use = use; in.back = back; g.stepPause(in); };
    auto stop = [&] { g.paused = true; g.choice = Game::RESUME; };
    stop(); rest(0, false, false, true); check(!g.paused, "B beendet die Pause nicht");
    stop(); rest(0, false, true); check(!g.paused, "START beendet die Pause nicht");
    stop(); rest(1, false); rest(0, true); check(g.paused && g.panel, "Steuerung aus der Pause");
    rest(0, false, false, true); check(g.paused && !g.panel, "B führt nicht in die Pause zurück");
    rest(0, true); rest(0, false, true); check(!g.paused && !g.panel, "START auf der Seite führt nicht ins Spiel");
    stop(); rest(1, false); rest(1, false); rest(1, false); check(g.choice == Game::QUIT, "Zum Titelbild nicht erreichbar");
    rest(0, true); check(g.screen == Game::TITLE && !g.paused && g.handling.sense == 1 && g.handling.flip, "Einstellungen gehen verloren");
    g.handling = {};
    g.saved = {3, Game::ICE, ice::DUEL};
    g.title();
    check(g.row == Game::CONTINUE, "Spielstand wird nicht angeboten");
    press(0, 0, true);
    check(g.screen == Game::PLAY && g.lake == ice::DUEL, "Weiterspielen führt nicht zum Abschnitt");
    for (int chosen = 0; chosen < 2; ++chosen) {        // START auf „Steuerung“: Spielstand, außer ein Kapitel wurde gewählt
        g.saved = {3, Game::ICE, ice::DUEL};
        g.title();
        g.pick = 1;
        press(0, 1, false);
        if (chosen) press(1, 0, false);
        press(0, 1, false);
        press(0, 1, false);
        Input in;
        in.use = true;
        g.step(in, 1 / 30.f);
        check(chosen ? g.screen == Game::INTRO && g.chapter == 2 : g.screen == Game::PLAY && g.lake == ice::DUEL, "START auf Steuerung beginnt das Falsche");
    }
    g.saved = {Game::CHAPTERS + 1, 0, Mark::FRESH};
    g.title();
    check(g.row == Game::CHAPTER, "Ein Kapitel, das es nicht gibt, wird angeboten");
    float turned[2];
    for (int k = 0; k < 2; ++k) {
        g.beginCity(city::ALARM);
        g.screen = Game::PLAY;
        const float yaw = g.me.yaw;
        for (int n = 0; n < (k ? 20 : 10); ++n) { Input in; in.turnBy = k ? .02f : .04f; g.step(in, k ? 1 / 60.f : 1 / 30.f); }
        turned[k] = wrap(yaw - g.me.yaw);
    }
    check(fabsf(turned[0] - .4f) < .01f && fabsf(turned[1] - .4f) < .01f, "Maus dreht falsch");
    g.saved = {};
}

// Kapitel 9: Straßen und Gespräche, dann dreimal ganz durch bis zum bitteren Ende
static void ninth(Game &g, int only) {
    using namespace ring;
    g.reset();
    g.beginRing(ARRIVE);
    for (const Link &l : LINKS) for (int k = 1; k < 60; ++k) {
        const Vec p = mix(NODES[l.a], NODES[l.b], k / 60.f);
        Vec q{p.x, p.y, world.height(p.x, p.y)};
        world.push(q, .4f);
        if (flat(p, q) > 2.6f) { printf("bei %.1f %.1f: geschoben %.1f, Höhe %.1f\n", p.x, p.y, flat(p, q), q.z); check(false, "Kapitel 9: Straße versperrt"); }
    }
    for (int run = 1; run < 4; ++run) if (!only || only == run) {
        const float dt = run == 1 ? 1 / 60.f : run == 2 ? 1 / 30.f : 1 / 20.f;
        g.reset();
        g.embark(9);
        int arc = -1, most = 0, them = 0, talks = 0;
        float t = 0, least = 100;
        while (g.screen != Game::OUTRO) {
            if (g.arc != arc) { printf("  %5.1f s  Abschnitt %d  Leben %.0f  Munition %d+%d  %d erlegt  %d Neustarts  (vorher mindestens %.0f, bis %d im Bild, %d Gegner)\n", t, arc = g.arc, g.me.health, g.me.clip, g.me.spare, g.foesDown, g.deaths, least, most, them); least = 100; most = them = 0; }
            least = fminf(least, g.me.health);
            if (g.arc == ARRIVE) talks = __builtin_popcount(g.saidLines & 255);
            g.step(heard(g), dt);
            t += dt;
            if (g.screen == Game::INTRO) continue;
            int n = 0, bad = 0;
            for (int k = 0; k < UNITS; ++k) if (g.extra[k].active) {
                check(std::isfinite(g.extra[k].pos.x + g.extra[k].pos.y + g.extra[k].pos.z + g.soul[k].yaw), "Kapitel 9: Figur ungültig");
                n += flat(g.extra[k].pos, g.me.pos) < 70 && g.extra[k].fall <= 0;
                bad += g.extra[k].fall <= 0 && k >= CIVIL && (g.soul[k].alien() || (g.arc < TORN && g.soul[k].kind == Unit::RIM));
            }
            most = std::max(most, n);
            them = std::max(them, bad);
            check(std::isfinite(g.me.pos.x + g.me.pos.y + g.me.pos.z), "Spieler ungültig");
            check(g.me.pos.z > world.height(g.me.pos.x, g.me.pos.y) - .1f, "Spieler unter dem Boden");
            if (g.squad[WHITLOCK].active && g.squad[WHITLOCK].health > 0) check(flat(g.squad[WHITLOCK].pos, g.me.pos) < 60, "Kapitel 9: Whitlock verloren");
            if (t > 1100) { const Vec to = g.route(); printf("steht bei %.1f %.1f %.1f, Abschnitt %d.%d, weiter nach %.1f %.1f, Leben %.0f, %d Neustarts\n", g.me.pos.x, g.me.pos.y, g.me.pos.z, g.arc, g.phase, to.x, to.y, g.me.health, g.deaths); check(false, "Kapitel 9 nicht geschafft"); }
        }
        check(g.arc == DONE && g.held >= LAST_WORDS && g.squad[WHITLOCK].health <= 0, "Kapitel 9: Ablauf unvollständig");
        programme();
        printf("dt %.3f: Kapitel 9 %.0f s, %d Gespräche, gehalten %.0f s, %d Neustarts, %d Schüsse, %d gefallen\n", dt, t, talks, g.held, g.deaths, g.shots, g.foesDown);
    }
}

int main(int argc, char **argv) {
    static std::vector<uint8_t> data[10];
    static const char *names[] = {"/night.bin", "/world.bin", "/valley.bin", "/ice.bin", "/city.bin", "/war.bin", "/shore.bin", "/impact.bin", "/neon.bin", "/ring.bin"};
    for (int act = 0; act < 10; ++act) {
        std::string path = std::string(argc > 1 ? argv[1] : ".") + names[act];
        FILE *f = fopen(path.c_str(), "rb");
        check(f, "Karte fehlt");
        data[act].resize(4 << 20);
        data[act].resize(fread(data[act].data(), 1, data[act].size(), f));
        fclose(f);
        check(maps[act].load(data[act].data(), data[act].size()), "Format der Karte");
        check(!World{}.load(data[act].data(), data[act].size() - 1), "gekürzte Datei muss abgelehnt werden");
    }
    static std::vector<uint8_t> towns[3];
    for (int k = 0; k < 3; ++k) {
        std::vector<uint8_t> &town = towns[k];
        town.resize(8 << 20);
        FILE *f = fopen((std::string(argc > 1 ? argv[1] : ".") + (k == 2 ? "/ring.dat" : k ? "/neon.dat" : "/city.dat")).c_str(), "rb");
        check(f, "Stadt fehlt");
        town.resize(fread(town.data(), 1, town.size(), f));
        fclose(f);
        check(city::plans[k].load(town.data(), town.size()), "Format der Stadt");
    }
    static Game g;
    g.travel(Game::NIGHT);
    for (int i = 0; i + 1 < night::TRAILS; ++i) for (int k = 0; k <= 60; ++k) {
        Vec p = mix(night::TRAIL[i], night::TRAIL[i + 1], k / 60.f), q = p;
        world.push(q, .5f);
        if (world.normal(p.x, p.y).z < .74f || flat(p, q) > .01f) { printf("Pfad %d bei %.0f %.0f\n", i, p.x, p.y); check(false, "Dschungelpfad versperrt"); }
    }
    if (argc > 2 && *argv[2] == 's') {
        const int c = atoi(argv[2] + 1);
        if (c == 1) { menu(g); resumed(g, 0); resumed(g, 6); }
        resumed(g, c);
        printf("Spielstand Kapitel %d bestanden\n", c);
        return 0;
    }
    if (argc > 2 && *argv[2] == '9') { ninth(g, argc > 3 ? atoi(argv[3]) : 0); puts("Kapitel 9 bestanden"); return 0; }
    if (argc > 2 && *argv[2] == '8') { eighth(g, argc > 3 ? atoi(argv[3]) : 0); puts("Kapitel 8 bestanden"); return 0; }
    if (argc > 2 && *argv[2] == '7') { seventh(g, argc > 3 ? atoi(argv[3]) : 0); puts("Kapitel 7 bestanden"); return 0; }
    if (argc > 2 && *argv[2] == '6') { sixth(g, argc > 3 ? atoi(argv[3]) : 0); puts("Kapitel 6 bestanden"); return 0; }
    if (argc > 2 && *argv[2] == '5') { fifth(g, argc > 3 ? atoi(argv[3]) : 0); puts("Kapitel 5 bestanden"); return 0; }
    if (argc > 2 && *argv[2] == '4') { fourth(g, argc > 3 ? atoi(argv[3]) : 0); puts("Kapitel 4 bestanden"); return 0; }
    if (argc > 2 && *argv[2] == '3') { third(g); puts("Kapitel 3 bestanden"); return 0; }
    if (argc > 2) { second(g); puts("Kapitel 2 bestanden"); return 0; }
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
            g.step(heard(g), dt);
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
        programme();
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
