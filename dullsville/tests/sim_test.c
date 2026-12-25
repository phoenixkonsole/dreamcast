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
        CHECK(c->x > -EDGE - 1 && c->x < WORLD + EDGE + 1 && c->z > BEACHZ - 1 && c->z < WORLD + EDGE + 1);
        CHECK(c->y > -4.5f && c->y > groundy(c->x, c->z, c->y) - 1.6f && c->y < 140);
        CHECK(hypotf(c->vx, c->vz) < 130);
        int a = (int)(c->x / CELL), b = (int)(c->z / CELL);
        if (c->x > 0 && c->z > 0 && a < GRID && b < GRID) for (int k = 0; k < city[a][b].nbox; k++) {
            Box *q = &city[a][b].box[k];
            if (c->x > q->x0 + .3f && c->x < q->x1 - .3f && c->z > q->z0 + .3f && c->z < q->z1 - .3f && c->y < q->y1 && (!q->air || c->y + 1.6f > q->y0))
                printf("car %d kind %d wreck %.2f at %.1f %.1f %.1f v %.1f %.1f %.1f; district %d box %d: %.1f %.1f %.1f - %.1f %.1f %.1f\n", i, c->kind, (double)c->wreck, (double)c->x, (double)c->y, (double)c->z,
                    (double)c->vx, (double)c->vy, (double)c->vz, city[a][b].district, k, (double)q->x0, (double)q->y0, (double)q->z0, (double)q->x1, (double)q->y1, (double)q->z1);
            CHECK(!(c->x > q->x0 + .3f && c->x < q->x1 - .3f && c->z > q->z0 + .3f && c->z < q->z1 - .3f && c->y < q->y1 && (!q->air || c->y + 1.6f > q->y0)));
        }
    }
    CHECK(isfinite(g.cam[0]) && isfinite(g.cam[1]) && isfinite(g.fov));
    if (cars[0].vf > vmax) vmax = cars[0].vf;
    if (cars[0].air > airmax) airmax = cars[0].air;
    if (g.events & E_CRASH) crashes++;
    if (g.events & E_WRECK) wrecks++;
}
/* follows points, returns the highest point reached; -1: did not arrive */
static float tour(const char *name, const float (*p)[2], int n, float speed, float r) {
    Car *c = &cars[0]; Input in; float top = -99; int k = 1, f = 0;
    memset(&in, 0, sizeof in); game_start(G_FREE); g.autopilot = 0; crashes = 0;
    c->x = p[0][0]; c->z = p[0][1]; c->y = groundy(c->x, c->z, street_y(c->x, c->z) + 1); c->yaw = atan2f(p[1][0] - p[0][0], p[1][1] - p[0][1]);
    c->vx = c->vz = c->vy = c->yawrate = c->wreck = 0; c->ground = 1; c->safe = 0; c->boost = 0;
    for (int i = 1 + NRIVAL; i < NCAR; i++) cars[i].kind = K_NONE;
    for (; f < 60 * 150 && k < n; f++) {
        for (int i = 1 + NRIVAL; i < NCAR; i++) if (cars[i].kind && hypotf(cars[i].x - c->x, cars[i].z - c->z) < 60) cars[i].kind = K_NONE;
        float e = wrap(atan2f(p[k][0] - c->x, p[k][1] - c->z) - c->yaw);
        in.steer = clampf(e * 2.5f, -1, 1); in.gas = c->vf < speed; in.brake = c->vf > speed + 2 ? 0.5f : 0;
        if (hypotf(p[k][0] - c->x, p[k][1] - c->z) < r) k++;
        game_frame(&in, DT); check(); if (c->y > top) top = c->y;
        if (c->wreck > 0) break;
    }
    printf("%s: %s after %.1f s at point %d/%d, top %.1f m, end %.0f %.0f %.1f\n", name, k == n ? "ok" : "FAILED", f / 60.0, k, n, (double)top, (double)c->x, (double)c->z, (double)c->y);
    return k == n ? top : -1;
}
int main(int argc, char **argv) {
    Input in; memset(&in, 0, sizeof in);
    /* the same placeholders in every language */
    for (int i = 0; i < NTEXT; i++) for (int l = 0; l < NLANG; l++) {
        const char *a = texts[i][0], *b = texts[i][l];
        CHECK(b && *b);
        for (;;) { a = strchr(a, '%'); b = strchr(b, '%'); CHECK(!a == !b); if (!a) break; CHECK(!strncmp(a, b, a[1] == '.' ? 4 : 2)); a++; b++; }
    }
    game_init();
    CHECK(g.lang == EN);
    CHECK(street(2, 2, 3, 2) && !street(2, 2, 5, 2) && !street(2, 2, 3, 3) && !street(2, 2, 2, 2));
    for (int i = argc > 1 ? atoi(argv[1]) * 1000 : 0; i > 0; i--) rnd();
    int nb = 0, nc = 0;
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) nb += city[i][j].nbox;
    for (int i = 0; i < NCRATE; i++) nc += crates[i].x != 0;
    CHECK(nc == NCRATE);
    printf("city: %d boxes, %d crates\n", nb, nc);
    { /* the sights can be driven */
        static const float tun[][2] = { { TUNX + 5, MZ0 - 60 }, { TUNX + 5, MZ0 + 100 }, { TUNX + 5, MZ0 + MSIZE + 20 } };
        float h = tour("tunnel", tun, 3, 40, 8); CHECK(h > 4 && h < 6);
        static float way[NPATH / 5 + 1][2]; int n = 0;
        for (int k = 0; k < NPATH; k += 5) { way[n][0] = mpath[k][0] + MX0; way[n++][1] = mpath[k][2] + MZ0; }
        h = tour("mountain road", way, n, 13, 6); CHECK(h > 45);
        float x = GX(6), z = GZ(6);
        const float gar[][2] = { { x + 8, z - 20 }, { x + 10, z + 5 }, { x + 80, z + 5 }, { x + 89, z + 32 }, { x + 80, z + 59 }, { x + 12, z + 59 }, { x + 7, z + 32 }, { x + 16, z + 5 }, { x + 80, z + 5 },
            { x + 89, z + 32 }, { x + 80, z + 59 }, { x + 12, z + 59 }, { x + 7, z + 40 }, { x + 30, z + 40 }, { x + 48, z + 28 }, { x + 48, z + 4 }, { x + 48, z - 30 } };
        h = tour("car park and off its roof", gar, 17, 9, 4); CHECK(h > MFLOOR + GLEV * GH);
        const float run[][2] = { { 1130, RUNZ }, { 1300, RUNZ }, { 1560, RUNZ } }; g.t = 0; h = tour("runway", run, 3, 60, 9); CHECK(h > 4);
        const float can[][2] = { { 5 * CELL + 80, 792 }, { 5 * CELL + 80, 900 }, { 5 * CELL + 80, 930 } }; h = tour("canal jump", can, 3, 45, 14); CHECK(h > 7);
        const float wet[][2] = { { 5 * CELL + 40, 840 }, { 5 * CELL + 40, 920 } }; h = tour("into the canal (has to fail)", wet, 2, 8, 6); CHECK(h < 0 && cars[0].wreck > 0);
        const float bea[][2] = { { 200, 0 }, { 240, -40 }, { 700, -44 }, { 760, 0 } }; h = tour("beach", bea, 4, 30, 10); CHECK(h > 0);
        const float dir[][2] = { { 480, 1290 }, { 480, 1420 }, { 480, 1590 } }; h = tour("forest", dir, 3, 30, 10); CHECK(h > 0);
        g.t = 26 * 4 - 20 + 15; /* the bridge at 5 is open: 20 + t = 15 mod 26 */
        const float bri[][2] = { { 805, 800 }, { 805, 880 }, { 805, 950 } }; CHECK(bridge_angle(5) > 0.3f); h = tour("open drawbridge", bri, 3, 35, 14); CHECK(h > 9);
        for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) for (int d = 0; d < 2; d++) if (street(i, j, i + !d, j + d)) for (float s = 0; s < CELL; s += 4) {
            float a = i * CELL + (d ? 5 : s), b = j * CELL + (d ? s : 5), y = street_y(a, b); g.t = 0;
            if (d && j == CANAL && ISDRAW(i)) continue;
            CHECK(fabsf(groundy(a, b, y + 1) - y) < 0.5f);
        }
        game_init();
    }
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
