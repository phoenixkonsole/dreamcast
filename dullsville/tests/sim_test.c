/* Runs the game without a console: the AI drives, everything is checked every frame. */
#include "../src/game.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STARS2 ((int)g.heat)
#define CHECK(c) do { if (!(c)) { printf("FAILED %s:%d %s (t %.2f)\n", __FILE__, __LINE__, #c, (double)g.t); exit(1); } } while (0)
static float vmax, airmax; static int crashes, wrecks;
static void check(void) {
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i];
        if (!c->kind) continue;
        CHECK(isfinite(c->x) && isfinite(c->y) && isfinite(c->z) && isfinite(c->yaw) && isfinite(c->vx) && isfinite(c->vz));
        CHECK(c->x > -EDGE - 1 && c->x < WORLD + EDGE + 1 && c->z > BEACHZ - 1 && c->z < WORLD + EDGE + 1);
        if (!(c->y > -4.5f && c->y > groundy(c->x, c->z, c->y) - 1.6f && c->y < 140))
            printf("car %d kind %d wreck %.2f ground %d at %.2f %.2f %.2f v %.1f %.1f %.1f, ground there %.2f\n", i, c->kind, (double)c->wreck, c->ground, (double)c->x, (double)c->y, (double)c->z, (double)c->vx, (double)c->vy, (double)c->vz, (double)groundy(c->x, c->z, c->y));
        CHECK(c->y > -4.5f && c->y > groundy(c->x, c->z, c->y) - 1.6f && c->y < 140);
        CHECK(hypotf(c->vx, c->vz) < 130);
        int a = (int)(c->x / CELL), b = (int)(c->z / CELL);
        if (c->x > 0 && c->z > 0 && a < GRID && b < GRID) for (int k = 0; k < city[a][b].nbox; k++) {
            Box *q = &city[a][b].box[k];
            if (c->x > q->x0 + .3f && c->x < q->x1 - .3f && c->z > q->z0 + .3f && c->z < q->z1 - .3f && c->y < q->y1 - 0.5f && (!q->air || c->y + 1.6f > q->y0))
                printf("car %d kind %d wreck %.2f at %.1f %.1f %.1f v %.1f %.1f %.1f; district %d box %d: %.1f %.1f %.1f - %.1f %.1f %.1f\n", i, c->kind, (double)c->wreck, (double)c->x, (double)c->y, (double)c->z,
                    (double)c->vx, (double)c->vy, (double)c->vz, city[a][b].district, k, (double)q->x0, (double)q->y0, (double)q->z0, (double)q->x1, (double)q->y1, (double)q->z1);
            if (c->y > q->y1 - 0.5f) continue;                      /* came down on the roof in this very frame, is pushed off in the next */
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
static int keep; static short cells[GRID * GRID + 1];
static float tour(const char *name, const float (*p)[2], int n, float speed, float r) {
    Car *c = &cars[0]; Input in; float top = -99; int k = 1, f = 0;
    memset(&in, 0, sizeof in); game_start(G_FREE); g.autopilot = 0; crashes = 0;
    c->x = p[0][0]; c->z = p[0][1]; c->y = groundy(c->x, c->z, street_y(c->x, c->z) + 1); c->yaw = atan2f(p[1][0] - p[0][0], p[1][1] - p[0][1]);
    c->vx = c->vz = c->vy = c->yawrate = c->wreck = 0; c->ground = 1; c->safe = 0; c->boost = 0;
    for (int i = FIRSTP; i < NCAR; i++) cars[i].kind = K_NONE;
    { keep = nprop; static short no[GRID * GRID + 1]; memcpy(cells, propcell, sizeof cells); memcpy(propcell, no, sizeof no); }
    for (; f < 60 * 150 && k < n; f++) {
        for (int i = FIRSTP; i < NCAR; i++) if (cars[i].kind && hypotf(cars[i].x - c->x, cars[i].z - c->z) < 60) cars[i].kind = K_NONE;
        float e = wrap(atan2f(p[k][0] - c->x, p[k][1] - c->z) - c->yaw);
        in.steer = clampf(e * 2.5f, -1, 1); in.gas = c->vf < speed; in.brake = c->vf > speed + 2 ? 0.5f : 0;
        if (hypotf(p[k][0] - c->x, p[k][1] - c->z) < r) k++;
        game_frame(&in, DT); check(); if (c->y > top) top = c->y;
        if (c->wreck > 0) break;
    }
    memcpy(propcell, cells, sizeof cells);
    printf("%s: %s after %.1f s at point %d/%d, top %.1f m, end %.0f %.0f %.1f\n", name, k == n ? "ok" : "FAILED", f / 60.0, k, n, (double)top, (double)c->x, (double)c->z, (double)c->y);
    return k == n ? top : -1;
}
int main(int argc, char **argv) {
    /* sim_test [SEED [PART]]: part 1 sights and title, 2 events, 3 police, workshops, saving, wild inputs; 0 all */
    int part = argc > 2 ? atoi(argv[2]) : 0;
#define PART(n) (!part || part == (n))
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
    if (PART(1)) { /* the sights can be driven */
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
    for (int f = 0; f < (PART(1) ? 60 * 600 : 600); f++) { game_frame(&in, DT); check(); dist += hypotf(cars[0].vx, cars[0].vz) * DT; }
    printf("title, 600 s: %.1f km, top %.0f km/h, %d crashes, %d wrecks near, air %.1f s\n", dist / 1000, vmax * 3.6, crashes, wrecks, airmax);
    CHECK(!PART(1) || dist > 8000);
    int won = 0, places[7] = { 0 };
    for (int r = 0; r < (PART(2) ? 12 : 0); r++) {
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
    if (PART(2)) { /* the mountain race */
        int w = 0;
        for (int r = 0; r < 4; r++) {
            game_start(G_HILL); g.autopilot = 1; crashes = 0;
            while (g.state == S_PLAY) { game_frame(&in, DT); check(); }
            int fin = 0; for (int i = 1; i <= NRIVAL; i++) fin += cars[i].cp;
            printf("hill climb: %s, place %d, %.1f s, left %.1f, gate %d/%d, rivals' gates %d, crashes %d\n", g.won ? "won" : "lost", g.place, (double)g.clock, (double)g.limit, cars[0].cp, g.ncp, fin, crashes);
            CHECK(cars[0].cp == g.ncp && fin > g.ncp * 3); w += g.won;
        }
    }
    if (PART(1)) { /* the beginning, the car park and the radio */
        Input no; memset(&no, 0, sizeof no); in = no; int f, seen = 0, ev = 0; float t0 = g.t;
        intro_start(IN_HALL, 0);
        for (f = 0; f < 60 * 60 && intro.scene != IN_PICK; f++) { seen |= 1 << intro.scene; game_frame(&in, DT); ev |= g.events; check(); CHECK(g.state == S_INTRO && intro.pose >= 0 && intro.pose < NMP); }
        printf("intro: at the cars after %.1f s\n", f / 60.0); CHECK(seen == (1 << IN_PICK) - 1 && f < 60 * 45 && (ev & E_DING) && g.t == t0);
        for (f = 0; f < 600; f++) game_frame(&in, DT);
        CHECK(intro.scene == IN_PICK);                              /* waits for the choice */
        for (int want = 0; want < 4; want++) for (int menu = 0; menu < 2; menu++) {
            intro_start(IN_PICK, menu); in.right = 1; while (intro.pick != want) game_frame(&in, DT);
            in = no; in.a = 1; game_frame(&in, DT); in = no; CHECK(intro.scene == IN_STEAL && cars[0].model == want && g.seen);
            for (f = 0, ev = 0; f < 600 && g.state == S_INTRO; f++) { game_frame(&in, DT); ev |= g.events; }
            CHECK((ev & E_GLASS) && (ev & E_HORN) && f < 480 && g.state == (menu ? S_TITLE : S_PLAY) && cars[0].model == want && (menu || g.mode == G_FREE));
        }
        int model = cars[0].model; uint32_t color = cars[0].color;
        intro_start(IN_PICK, 1); in.left = 1; game_frame(&in, DT); in = no; in.b = 1; game_frame(&in, DT); in = no; CHECK(g.state == S_TITLE && cars[0].model == model && cars[0].color == color);
        intro_start(IN_HALL, 0); in.start = 1; game_frame(&in, DT); CHECK(intro.scene == IN_PICK); in = no;
        intro_start(IN_HALL, 0); in.a = 1; for (f = 0; f < IN_PICK; f++) game_frame(&in, DT);
        CHECK(intro.scene == IN_PICK); in = no; game_title();
        for (int e = NMODE; e <= NMODE + 1; e++) {                  /* both lines of the menu */
            game_title(); in.down = 1; for (f = 0; f < 20 && g.menu != e; f++) game_frame(&in, DT);
            in = no; in.a = 1; game_frame(&in, DT); in = no; CHECK(g.state == S_INTRO && intro.scene == (e == NMODE ? IN_PICK : IN_HALL));
        }
        static const int fits[NMODE] = { MU_FREE, MU_SPRINT, MU_HUNT, MU_TIME, MU_HILL };
        g.radio = 0; g.heat = 0; game_title(); CHECK(song_wanted() == MU_TITLE);
        for (int m = 0; m < NMODE; m++) { game_start(m); g.heat = 0; CHECK(song_wanted() == fits[m]); }
        game_start(G_FREE); g.heat = 1; CHECK(song_wanted() == MU_CHASE); g.heat = 0; CHECK(song_wanted() == MU_FREE);
        float x = cars[0].x, z = cars[0].z; cars[0].x = 400; cars[0].z = -60; CHECK(song_wanted() == MU_COAST); cars[0].x = x; cars[0].z = z; CHECK(song_wanted() == MU_FREE);
        g.state = S_RESULT; CHECK(song_wanted() == MU_RESULT); g.state = S_PAINT; CHECK(song_wanted() == MU_SHOP); g.state = S_PLAY;
        for (int k = 1; k <= NSONG + 2; k++) { in.radio = 1; game_frame(&in, DT); in = no; CHECK(g.radio == k % (NSONG + 2) && g.radiot > 2 && song_wanted() == (k <= NSONG ? k - 1 : k == NSONG + 1 ? -1 : MU_FREE)); }
        in.radio = -1; game_frame(&in, DT); in = no; CHECK(g.radio == NSONG + 1);
        Save s; g.seen = 1; g.radio = 7; game_save(&s); g.radio = 0; g.seen = 0; CHECK(game_load(&s) && g.radio == 7 && g.seen == 1);
        g.radio = 0; g.seen = 0; g.lang = FR; game_save(&s); CHECK(s.lang == FR && game_load(&s) && g.lang == FR && !g.radio && !g.seen);      /* as before the radio */
        g.radio = 99; game_save(&s); g.radio = 0; CHECK(!game_load(&s) && !g.radio);
        g.lang = EN; game_init();
    }
    if (PART(3)) { /* people: all can be knocked over, two stars at once; no granny is ever touched */
        int hits = 0, flown = 0, bumps = 0; float low = 99; static Prop keep[NPROP]; memcpy(keep, props, sizeof keep); memset(&in, 0, sizeof in);
        for (int r = 0; r < 300; r++) {
            Car *p = &cars[0]; int kind = r % NPK; float v = 5 + r * 0.28f;
            game_start(G_FREE); g.autopilot = 0; g.heat = 0; p->x = 5 * CELL + 17.6f; p->z = 2 * CELL + 1; p->y = ground(p->x, p->z); p->yaw = 0; p->wreck = 0; p->safe = 0;      /* up to the first tree */
            for (int i = 1; i < NCAR; i++) cars[i].kind = K_NONE;
            for (int i = 0; i < NPROP; i++) if (hypotf(props[i].x - p->x, props[i].z - p->z) < 160) props[i].x = props[i].z = -9000;     /* a clear pavement */
            for (int i = 0; i < NPED; i++) peds[i].state = PD_OFF;
            peds[0] = (Ped){ .state = PD_WALK, .kind = kind, .ci = 5, .cj = 2, .side = 3, .dir = -1, .s = 126 - r % 7, .d = 17.6f, .d0 = 17.6f, .speed = 0.5f, .hop = 99, .x = 5 * CELL + 17.6f, .z = 3 * CELL - 126 + r % 7 };
            int n = g.nped, hit = 0;
            for (int f = 0; f < 60 * 8 && p->z < 2 * CELL + 58; f++) {
                p->x = 5 * CELL + 17.6f; p->yaw = 0; p->vx = 0; p->vz = v; p->wreck = 0;
                for (int i = 1; i < NPED; i++) peds[i].state = PD_OFF;       /* nobody else gets in the way */
                game_frame(&in, DT); bumps += p->wreck > 0;
                Ped *q = &peds[0];
                if (g.nped > n && !hit) { hit = 1; CHECK(STARS2 >= 2); CHECK(kind != N_GRANNY); }
                if (kind == N_GRANNY && fabsf(q->x - p->x) < 1.6f && fabsf(q->z - p->z) < 3 && q->state != PD_OFF) low = fminf(low, q->y - p->y);
            }
            if (kind == N_GRANNY) flown += peds[0].state == PD_FLY || peds[0].state == PD_OFF; else hits += hit;
        }
        memcpy(props, keep, sizeof keep); printf("people (%d bumps): %d of 250 hit, %d of 50 grannies took off, lowest %.1f m above the car's wheels\n", bumps, hits, flown, (double)low); CHECK(hits >= 245 && flown == 50 && low > 2.2f);
        g.heat = 0; g.toast = 0; game_init();
    }
    if (PART(3)) { /* the Public Order Office finds the player, fines who stops, forgets who hides */
        CHECK(nprop > 500 && nprop < NPROP);
        int kinds[NOBJ] = { 0 }; for (int i = 0; i < nprop; i++) kinds[props[i].kind]++;
        for (int i = 0; i < NOBJ; i++) { printf("%d ", kinds[i]); CHECK(kinds[i] > 0); }
        printf("= %d things\n", nprop);
        game_start(G_FREE); g.autopilot = 0; memset(&in, 0, sizeof in); Car *p = &cars[0];
        p->x = 5 * CELL + 4; p->z = 3 * CELL + 50; p->yaw = 0; p->y = ground(p->x, p->z); p->wreck = 0; p->vx = p->vz = 0; g.heat = 3; g.score = 9000;
        int f = 0; for (; f < 60 * 60 && g.heat > 0; f++) { game_frame(&in, DT); check(); }
        printf("standing still with 3 stars: fined after %.1f s, score %d\n", f / 60.0, g.score); CHECK(g.heat == 0 && g.score >= 7500 && g.score <= 8000 && f < 60 * 45);     /* a clumsy officer may add 500 */
        g.heat = 1.5f; for (f = 0; f < 60 * 60 && g.heat > 0; f++) { for (int i = FIRSTP; i < FIRSTT; i++) cars[i].kind = K_NONE; p->x = 5 * CELL + 4; p->z = 3 * CELL + 50; game_frame(&in, DT); }
        printf("unseen: forgotten after %.1f s\n", f / 60.0); CHECK(g.heat == 0 && f < 60 * 30);
        for (int i = 0; i < NSHOP; i++) { /* every workshop can be entered and left */
            const float w[][2] = { { shops[i][0], shops[i][2] - 24 }, { shops[i][0], shops[i][2] } }; tour("workshop", w, 2, 9, 5.5f);
            memset(&in, 0, sizeof in); in.gas = 0.3f; for (f = 0; f < 200 && g.state == S_PLAY; f++) game_frame(&in, DT);
            CHECK(g.state == S_PAINT); g.heat = 4; memset(&in, 0, sizeof in); in.right = 1; game_frame(&in, DT); in.right = 0; in.down = 1; game_frame(&in, DT); in.down = 0; in.right = 1; game_frame(&in, DT);
            in.right = 0; in.a = 1; game_frame(&in, DT); in.a = 0; CHECK(g.state == S_PLAY && g.heat == 0 && p->color == paints[(i + 1) % NPAINT] && p->stripe == stripes[(i + 1) % NSTRIPE] && p->boost == 100);
            in.gas = 1; for (f = 0; f < 110; f++) { game_frame(&in, DT); check(); } CHECK(p->z < shops[i][2] - 12 && g.state == S_PLAY);
        }
        Save a, b; memset(&in, 0, sizeof in); g.lang = FR; g.best[G_HILL] = 61.5f; game_save(&a); game_init(); CHECK(g.lang == EN && game_load(&a)); game_save(&b); CHECK(!memcmp(&a, &b, sizeof a) && g.lang == FR);
        a.score++; CHECK(!game_load(&a)); g.lang = EN;
    }
    int ok = 0;
    for (int r = 0; r < (PART(2) ? 8 : 0); r++) {
        game_start(G_TIME); g.autopilot = 1;
        while (g.state == S_PLAY) { game_frame(&in, DT); check(); }
        ok += g.won; printf("time trial: %s after %.1f s, gate %d/%d, left %.1f\n", g.won ? "won" : "lost", g.clock, cars[0].cp, g.ncp, g.limit);
    }
    for (int r = 0; r < (PART(2) ? 3 : 0); r++) {
        game_start(G_HUNT); g.autopilot = 1;
        while (g.state == S_PLAY) { game_frame(&in, DT); check(); }
        printf("hunt: %s, %d/%d\n", g.won ? "won" : "lost", g.hunted, g.goal);
    }
    /* wild inputs in all states */
    g.autopilot = 0; srand(1);
    for (int f = 0; f < (PART(3) ? 60 * 900 : 0); f++) {
        if (f % 20 == 0) { in.steer = (rand() % 201 - 100) / 100.f; in.gas = rand() % 4 ? 1 : 0; in.brake = rand() % 6 ? 0 : 1; in.boost = rand() % 2; in.hand = rand() % 5 == 0; }
        in.start = rand() % 900 == 0; in.a = rand() % 40 == 0; in.y = rand() % 60 == 0; in.up = rand() % 100 == 0; in.radio = rand() % 200 ? 0 : rand() % 3 - 1; in.right = rand() % 150 == 0; in.b = rand() % 300 == 0;
        cars[0].boost = fmaxf(cars[0].boost, 20);
        game_frame(&in, (rand() % 5 + 1) * DT * 0.7f); check();
    }
    printf("wild: score %d, crates %d\nOK\n", g.score, g.ncrate);
    return 0;
}
