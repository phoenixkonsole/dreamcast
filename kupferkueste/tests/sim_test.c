/* Runs the game without a console: the AI drives, everything is checked every frame. */
#include "../src/game.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do { if (!(c)) { printf("FAILED %s:%d %s (t %.2f)\n", __FILE__, __LINE__, #c, (double)g.t); exit(1); } } while (0)
static float vmax, airmax; static int crashes, wrecks;
static void check(void) {
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i];
        if (!c->kind) continue;
        CHECK(isfinite(c->x) && isfinite(c->y) && isfinite(c->z) && isfinite(c->yaw) && isfinite(c->vx) && isfinite(c->vz));
        CHECK(c->x > -EDGE - 1 && c->x < WORLD + EDGE + 1 && c->z > -EDGE - 1 && c->z < WORLD + EDGE + 1);
        CHECK(c->y > ground(c->x, c->z) - 1.0f && c->y < 120);
        CHECK(hypotf(c->vx, c->vz) < 130);
        int a = (int)(c->x / CELL), b = (int)(c->z / CELL);
        if (c->x > 0 && c->z > 0 && a < GRID && b < GRID) for (int k = 0; k < city[a][b].nbox; k++) {
            Box *q = &city[a][b].box[k];
            CHECK(!(c->x > q->x0 + .3f && c->x < q->x1 - .3f && c->z > q->z0 + .3f && c->z < q->z1 - .3f && c->y < q->y1));
        }
    }
    CHECK(isfinite(g.cam[0]) && isfinite(g.cam[1]) && isfinite(g.fov));
    if (cars[0].vf > vmax) vmax = cars[0].vf;
    if (cars[0].air > airmax) airmax = cars[0].air;
    if (g.events & E_CRASH) crashes++;
    if (g.events & E_WRECK) wrecks++;
}
int main(void) {
    Input in; memset(&in, 0, sizeof in);
    /* the same placeholders in every language */
    for (int i = 0; i < NTEXT; i++) for (int l = 0; l < NLANG; l++) {
        const char *a = texts[i][0], *b = texts[i][l];
        CHECK(b && *b);
        for (;;) { a = strchr(a, '%'); b = strchr(b, '%'); CHECK(!a == !b); if (!a) break; CHECK(!strncmp(a, b, a[1] == '.' ? 4 : 2)); a++; b++; }
    }
    game_init();
    CHECK(g.lang == EN);
    int nb = 0, nc = 0;
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) nb += city[i][j].nbox;
    for (int i = 0; i < NCRATE; i++) nc += crates[i].x != 0;
    CHECK(nc == NCRATE);
    printf("city: %d boxes, %d crates\n", nb, nc);
    float dist = 0;
    for (int f = 0; f < 60 * 600; f++) { game_frame(&in, DT); check(); dist += hypotf(cars[0].vx, cars[0].vz) * DT; }
    printf("title, 600 s: %.1f km, top %.0f km/h, %d crashes, %d wrecks near, air %.1f s\n", dist / 1000, vmax * 3.6, crashes, wrecks, airmax);
    CHECK(dist > 8000);
    int won = 0, places[7] = { 0 };
    for (int r = 0; r < 12; r++) {
        game_start(G_SPRINT); g.autopilot = 1; crashes = 0;
        CHECK(g.ncp >= 5 && g.nroute >= 20);
        int f = 0;
        for (; f < 60 * 400 && g.state == S_PLAY; f++) { game_frame(&in, DT); check(); }
        CHECK(g.state == S_RESULT);
        int fin = 0; for (int i = 1; i <= NRIVAL; i++) fin += cars[i].cp;
        printf("sprint %d: place %d, %.1f s, %d gates, rivals' gates %d, crashes %d\n", r, g.place, g.clock, g.ncp, fin, crashes);
        CHECK(fin > g.ncp); places[g.place]++; won += g.won;
        for (f = 0; f < 200; f++) { game_frame(&in, DT); check(); }
    }
    int ok = 0;
    for (int r = 0; r < 8; r++) {
        game_start(G_TIME); g.autopilot = 1;
        while (g.state == S_PLAY) { game_frame(&in, DT); check(); }
        ok += g.won; printf("time trial: %s after %.1f s, gate %d/%d, left %.1f\n", g.won ? "won" : "lost", g.clock, cars[0].cp, g.ncp, g.limit);
    }
    for (int r = 0; r < 3; r++) {
        game_start(G_HUNT); g.autopilot = 1;
        while (g.state == S_PLAY) { game_frame(&in, DT); check(); }
        printf("hunt: %s, %d/%d\n", g.won ? "won" : "lost", g.hunted, g.goal);
    }
    /* wild inputs in all states */
    g.autopilot = 0; srand(1);
    for (int f = 0; f < 60 * 900; f++) {
        if (f % 20 == 0) { in.steer = (rand() % 201 - 100) / 100.f; in.gas = rand() % 4 ? 1 : 0; in.brake = rand() % 6 ? 0 : 1; in.boost = rand() % 2; in.hand = rand() % 5 == 0; }
        in.start = rand() % 900 == 0; in.a = rand() % 40 == 0; in.y = rand() % 60 == 0; in.up = rand() % 100 == 0;
        cars[0].boost = fmaxf(cars[0].boost, 20);
        game_frame(&in, (rand() % 5 + 1) * DT * 0.7f); check();
    }
    printf("wild: score %d, crates %d\nOK\n", g.score, g.ncrate);
    return 0;
}
