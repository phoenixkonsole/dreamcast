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
    /* sim_test [SEED [PART]]: part 1 sights and title, 2 events, 3 police, workshops, saving, wild inputs,
       4 every race of the map, 5 more players, 6 strange things and what is heard; 0 all */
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
        for (int e = 3; e <= 4; e++) {                              /* both lines of the menu */
            game_title(); in.down = 1; for (f = 0; f < 20 && g.menu != e; f++) game_frame(&in, DT);
            in = no; in.a = 1; game_frame(&in, DT); in = no; CHECK(g.state == S_INTRO && intro.scene == (e == 3 ? IN_PICK : IN_HALL));
        }
        static const int fits[NMODE] = { MU_FREE, MU_SPRINT, MU_HUNT, MU_TIME, MU_HILL, MU_DRIFT, MU_DRAG, MU_STUNT };
        g.radio = 0; g.heat = 0; game_title(); CHECK(song_wanted() == MU_TITLE);
        for (int m = 0; m < NMODE; m++) { game_start(m); g.heat = 0; CHECK(song_wanted() == fits[m]); }
        game_start(G_FREE); g.heat = 1; CHECK(song_wanted() == MU_CHASE); g.heat = 0; CHECK(song_wanted() == MU_FREE);
        float x = cars[0].x, z = cars[0].z; cars[0].x = 400; cars[0].z = -60; CHECK(song_wanted() == MU_COAST); cars[0].x = x; cars[0].z = z; CHECK(song_wanted() == MU_FREE);
        g.state = S_RESULT; CHECK(song_wanted() == MU_RESULT); g.state = S_PAINT; CHECK(song_wanted() == MU_SHOP); g.state = S_PLAY;
        for (int k = 1; k <= NSONG + 2; k++) { in.radio = 1; game_frame(&in, DT); in = no; CHECK(g.radio == k % (NSONG + 2) && g.radiot > 2 && song_wanted() == (k <= NSONG ? k - 1 : k == NSONG + 1 ? -1 : MU_FREE)); }
        in.radio = -1; game_frame(&in, DT); in = no; CHECK(g.radio == NSONG + 1);
        Save s; g.seen = 1; g.radio = 7; game_save(&s); g.radio = 0; g.seen = 0; CHECK(game_load(&s) && g.radio == 7 && g.seen == 1);
        g.radio = 0; g.seen = 0; g.lang = FR; game_save(&s); CHECK(s.lang == FR && game_load(&s) && g.lang == FR && !g.radio && !g.seen);      /* as before the radio */
        g.radio = NSONG + 1; game_save(&s); g.radio = 0; CHECK(game_load(&s) && g.radio == NSONG + 1); g.radio = 0;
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
        game_start(G_FREE); weird.wait = 1e9f; g.autopilot = 0; memset(&in, 0, sizeof in); Car *p = &cars[0];
        p->x = 5 * CELL + 4; p->z = 3 * CELL + 50; p->yaw = 0; p->y = ground(p->x, p->z); p->wreck = 0; p->vx = p->vz = 0; g.heat = 3; g.score = 9000;
        int f = 0; for (; f < 60 * 60 && g.heat > 0; f++) { game_frame(&in, DT); check(); }
        printf("standing still with 3 stars: fined after %.1f s, score %d\n", f / 60.0, g.score); CHECK(g.heat == 0 && g.score >= 7500 && g.score <= 8000 && f < 60 * 45);     /* a clumsy officer may add 500 */
        g.heat = 1.5f; for (f = 0; f < 60 * 60 && g.heat > 0; f++) { for (int i = FIRSTP; i < FIRSTT; i++) cars[i].kind = K_NONE; p->x = 5 * CELL + 4; p->z = 3 * CELL + 50; game_frame(&in, DT); }
        printf("unseen: forgotten after %.1f s\n", f / 60.0); CHECK(g.heat == 0 && f < 60 * 30);
        for (int i = 0; i < NSHOP; i++) { /* every workshop can be entered and left */
            const float w[][2] = { { shops[i][0], shops[i][2] - 24 }, { shops[i][0], shops[i][2] } }; tour("workshop", w, 2, 9, 5.5f);
            memset(&in, 0, sizeof in); in.gas = 0.3f; for (f = 0; f < 200 && g.state == S_PLAY; f++) game_frame(&in, DT);
            CHECK(g.state == S_PAINT); g.heat = 4; memset(&in, 0, sizeof in); in.right = 1; game_frame(&in, DT); in.right = 0; in.down = 1; game_frame(&in, DT); in.down = 0; in.right = 1; game_frame(&in, DT);
            in.right = 0; in.down = 1; game_frame(&in, DT); in.down = 0; in.right = 1; game_frame(&in, DT); in.right = 0; CHECK(p->neon == neons[(i + 2) % NNEON]);
            in.right = 0; in.a = 1; game_frame(&in, DT); in.a = 0; CHECK(g.state == S_PLAY && g.heat == 0 && p->color == paints[(i + 1) % NPAINT] && p->stripe == stripes[(i + 1) % NSTRIPE] && p->boost == 100);
            in.gas = 1; for (f = 0; f < 110; f++) { game_frame(&in, DT); check(); } CHECK(p->z < shops[i][2] - 12 && g.state == S_PLAY);
        }
        Save a, b; memset(&in, 0, sizeof in); g.lang = FR; g.best[G_HILL] = 61.5f; game_save(&a); game_init(); CHECK(g.lang == EN && game_load(&a)); game_save(&b); CHECK(!memcmp(&a, &b, sizeof a) && g.lang == FR);
        a.score++; CHECK(!game_load(&a)); g.lang = EN;
        /* a game saved by the version before the map */
        struct { uint32_t magic, sum; int32_t lang, model, paint, stripe, score; float best[5]; uint8_t crate[NCRATE]; } o; memset(&o, 0, sizeof o); memset(&a, 0, sizeof a);
        o.magic = 0x31444c44; o.lang = DE; o.model = 2; o.paint = 3; o.score = 777; o.crate[5] = 1; uint32_t h = 0x811c9dc5; for (const uint8_t *q = (uint8_t *)&o.lang; q < (uint8_t *)(&o + 1); q++) h = (h ^ *q) * 0x01000193;
        o.sum = h; memcpy(&a, &o, sizeof o); CHECK(game_load(&a) && g.lang == DE && cars[0].model == 2 && g.score == 777 && g.ncrate == 1 && g.best[0] == 0); game_init();
    }
    if (PART(4)) { /* the map: every race exists, can be reached with the cursor and driven to its end */
        int seen[NEVENT] = { 0 }, todo = 1; memset(&in, 0, sizeof in); seen[0] = 1;
        for (int e = 0; e < NEVENT; e++) for (int k = 0; k < e; k++) CHECK(events[e].i != events[k].i || events[e].j != events[k].j);
        while (todo) { todo = 0; for (int e = 0; e < NEVENT; e++) if (seen[e] == 1) { seen[e] = 2; todo = 1; for (int d = 0; d < 4; d++) {
            game_title(); in.down = 1; game_frame(&in, DT); in.down = 0; in.a = 1; game_frame(&in, DT); in.a = 0; CHECK(g.state == S_MAP);
            g.menu = e; in.up = d == 0; in.right = d == 1; in.down = d == 2; in.left = d == 3; game_frame(&in, DT); memset(&in, 0, sizeof in); if (!seen[g.menu]) seen[g.menu] = 1; } } }
        for (int e = 0; e < NEVENT; e++) { if (!seen[e]) printf("race %d cannot be reached\n", e); CHECK(seen[e]); }
        for (int e = 0; e < NEVENT; e++) for (int again = 0; again < 1 + (events[e].mode == G_STUNT); again++) {
            const Event *v = &events[e]; float jump = 0; int loops = 0, was = 0; double t0;
            event_route(e); int n = g.nroute; short a[NROUTE], b[NROUTE]; for (int k = 0; k < n; k++) { a[k] = g.rx[k]; b[k] = g.rz[k]; if (k) CHECK(street(a[k - 1], b[k - 1], a[k], b[k])); }
            rnd(); event_route(e); CHECK(n == g.nroute); for (int k = 0; k < n; k++) CHECK(a[k] == g.rx[k] && b[k] == g.rz[k]);           /* always the same */
            if (v->w) CHECK(g.nroute == 1 + 2 * v->laps * (v->w + abs(v->h)) && a[0] == a[n - 1] && b[0] == b[n - 1]);
            g.autopilot = 1; event_start(e); crashes = 0; vmax = 0; memset(g.medal, 0, sizeof g.medal); CHECK(v->mode != G_STUNT || nstunt >= 3); t0 = g.t;
            CHECK(night() == (v->night == 1 ? 1 : v->night ? night() : 0));
            while (g.state == S_PLAY && g.t - t0 < 400) { if (v->mode != G_HUNT && v->mode != G_DRIFT) g.limit = fmaxf(g.limit, 5); game_frame(&in, DT); check(); jump = fmaxf(jump, cars[0].air); if (cars[0].loop && !was) loops++; was = cars[0].loop; }
            int fin = 0; for (int i = 1; i <= NRIVAL; i++) fin += cars[i].kind == K_RIVAL && cars[i].cp == g.ncp;
            printf("%-20s mode %d: %5.1f s, place %d, medal %d, crashes %d, %3.0f km/h, air %.1f, %d stunts, %d loops, rivals in %d, takedowns %d, points %.0f\n", v->name, v->mode, (double)g.clock, g.place, g.won3, crashes, (double)vmax * 3.6, (double)jump, nstunt, loops, fin, cars[0].hunted, (double)cars[0].pts);
            CHECK(g.state == S_RESULT && g.medal[e] == g.won3 && (v->mode == G_HUNT || v->mode == G_DRIFT || cars[0].finish > 0));
            for (int f = 0; f < 240; f++) { game_frame(&in, DT); check(); }
            game_start(G_FREE); CHECK(!nstunt); g.autopilot = 0;
        }
        /* somebody who slides around the first drift course */
        float best = 0; for (int r = 0; r < 3; r++) { g.autopilot = 0; event_start(9); while (g.state == S_PLAY) { Car *c = &cars[0]; float e = wrap(atan2f(g.cpx[c->cp] - c->x, g.cpz[c->cp] - c->z) - c->yaw); in.gas = c->vf < 30; in.steer = clampf(e * 1.4f + 0.8f * sinf((float)g.t * (2 + r * 0.4f)), -1, 1); in.hand = fabsf(in.steer) > 0.5f; game_frame(&in, DT); check(); } printf("drift: %.0f points, medal %d, gates %d\n", (double)cars[0].pts, g.won3, cars[0].cp); best = fmaxf(best, cars[0].pts); }
        CHECK(best > 3000);
        /* a drag race by hand: good and bad gear changes */
        float took[3]; for (int r = 0; r < 3; r++) { memset(&in, 0, sizeof in); g.autopilot = 0; event_start(13); in.gas = 1; while (g.state == S_PLAY) { Car *c = &cars[0]; in.gas = g.count > 0.6f ? 0.5f : 1; in.shift = c->rpm > (r == 0 ? 0.9f : 0.6f) && g.count <= 0 && r < 2; in.back = r == 0 && (c->boost >= 100 || c->boosting); for (int i = FIRSTT; i < NCAR; i++) cars[i].kind = K_NONE; took[r] = g.clock; game_frame(&in, DT); check(); } printf("drag %d: place %d, %.1f s, gear %d, blown %d\n", r, g.place, (double)g.clock, cars[0].gear, cars[0].blown); CHECK(r || g.place == 1); CHECK(r != 1 || took[1] > took[0] + 0.7f); CHECK(r < 2 || (cars[0].blown && !g.won3)); }
        memset(&in, 0, sizeof in); g.tod = 0.3f; game_start(G_FREE); float t0 = g.t; while (night() < 1) game_frame(&in, DT); printf("night after %.0f s\n", (double)(g.t - t0)); CHECK(g.t - t0 < 40); while (night() > 0) game_frame(&in, DT); printf("day after %.0f s\n", (double)(g.t - t0)); CHECK(g.t - t0 < 150);
        int fire = 0, tank = 0, truck = 0; for (int f = 0; f < 60 * 120; f++) { game_frame(&in, DT); check(); int n = 0; for (int i = FIRSTT; i < NCAR; i++) if (cars[i].kind) { n += cars[i].model == M_FIRE; tank |= cars[i].model == M_TANKER; truck |= cars[i].model == M_TRUCK; } fire |= n; CHECK(n < 2); } CHECK(fire && tank && truck);
        game_init();
    }
    if (PART(5)) { /* two to four players */
        Input all[NPLAYER];
#define TAP(q, key) do { memset(pads, 0, sizeof pads); memset(&in, 0, sizeof in); (q)->key = 1; game_frame(&in, DT); memset(pads, 0, sizeof pads); memset(&in, 0, sizeof in); } while (0)
        for (int from = 0; from < 2; from++) {                          /* the page with the controls, from the title and in a race */
            game_title(); if (from) { g.autopilot = 0; event_start(0); for (int f = 0; f < 60 * 8; f++) { in.gas = 1; game_frame(&in, DT); } TAP(&in, start); CHECK(g.state == S_PAUSE); }
            for (int k = 0; k < (from ? 2 : 5); k++) TAP(&in, down);
            TAP(&in, a); CHECK(g.state == S_KEYS && g.menu == 0);
            int p = g.pedals; TAP(&in, right); CHECK(g.pedals == !p); TAP(&in, a); CHECK(g.pedals == p); TAP(&in, down); TAP(&in, right); CHECK(g.sens == 1); TAP(&in, left); TAP(&in, left); CHECK(g.sens == 2);
            Save s; g.pedals = 1; game_save(&s); g.pedals = g.sens = 0; CHECK(game_load(&s) && g.pedals == 1 && g.sens == 2); g.pedals = g.sens = 0;
            TAP(&in, down); TAP(&in, a); CHECK(g.state == (from ? S_PAUSE : S_TITLE));
            if (!from) continue;
            int n = g.nroute, m = g.ncp, x = g.rx[n - 1]; float c = g.cpx[m - 1], t = g.clock; TAP(&in, up); TAP(&in, a); CHECK(g.state == S_MAP); TAP(&in, right); TAP(&in, b);
            CHECK(g.state == S_PAUSE && g.nroute == n && g.ncp == m && g.rx[n - 1] == x && g.cpx[m - 1] == c && g.ev == 0); TAP(&in, b); CHECK(g.state == S_PLAY && g.clock >= t);
        }
        for (g.sens = 0; g.sens < 3; g.sens++) {                        /* sliding in circles must not be faster than driving */
            game_start(G_FREE); g.autopilot = 0; Car *c = &cars[0]; float top = 0; int f; memset(&in, 0, sizeof in); in.gas = in.steer = 1;
            for (f = 0; f < 60 * 40; f++) { for (int i = FIRSTT; i < NCAR; i++) cars[i].kind = K_NONE; if (f % 60 == 0) { c->x = 805; c->z = 510; c->y = groundy(c->x, c->z, street_y(c->x, c->z) + 1); } in.hand = f % 90 < 20; game_frame(&in, DT); top = fmaxf(top, hypotf(c->vx, c->vz)); }
            printf("steering %d: %.0f m/s in circles\n", g.sens, (double)top); CHECK(top < 80);
        } g.sens = 0;
        game_title(); TAP(&in, down); TAP(&in, down); TAP(&in, a); for (int k = 1; k < 4; k++) g.join[k] = 0;    /* the second one stays out */
        TAP(&pads[3], a); TAP(&in, start); CHECK(g.state == S_MAP && g.nh == 2 && g.sock[1] == 3); TAP(&pads[3], a); CHECK(g.state == S_PLAY);
        float z0 = cars[0].z, z1 = cars[1].z; int gas = 0; for (int f = 0; f < 60 * 5; f++) { memset(pads, 0, sizeof pads); pads[3].gas = 1; game_frame(&in, DT); CHECK(cars[0].gas == 0); gas += cars[1].gas == 1; }
        printf("second player on the fourth controller: %.0f m, first %.0f m\n", (double)fabsf(cars[1].z - z1), (double)fabsf(cars[0].z - z0)); CHECK(gas > 60 && fabsf(cars[1].z - z1) > fabsf(cars[0].z - z0) + 10);
        TAP(&pads[3], start); CHECK(g.state == S_PAUSE); TAP(&pads[3], down); CHECK(g.menu == 1); TAP(&pads[3], b); CHECK(g.state == S_PLAY);
        for (int n = 2; n <= 4; n++) for (int e = 0; e < NEVENT; e += 1 + (e + n) % 3) {
            memset(&in, 0, sizeof in); memset(pads, 0, sizeof pads); memset(all, 0, sizeof all); game_title(); in.down = 1; game_frame(&in, DT); game_frame(&in, DT); in.down = 0; in.a = 1; game_frame(&in, DT); in.a = 0; CHECK(g.state == S_LOBBY);
            for (int k = 1; k < 4; k++) g.join[k] = 0;
            in.start = 1; game_frame(&in, DT); CHECK(g.state == S_LOBBY && g.nh == 1);          /* nobody else there */
            in.start = 0; for (int k = 1; k < n; k++) pads[k].a = 1; game_frame(&in, DT); memset(pads, 0, sizeof pads); in.start = 1; game_frame(&in, DT); in.start = 0; CHECK(g.state == S_MAP && g.nh == n);
            g.menu = e; event_route(e); in.a = 1; game_frame(&in, DT); in.a = 0; CHECK(g.state == S_PLAY && g.ev == e && cars[n - 1].kind == K_PLAYER && cars[n].kind != K_PLAYER);
            int bot = e & 1; g.autopilot = bot; int f = 0, m = 0; float t0 = g.t;
            for (; g.state == S_PLAY && f < 60 * 260; f++) {
                if (!bot && f % 15 == 0) for (int k = 0; k < n; k++) { Input *q = &all[k]; q->steer = (rnd() % 201 - 100.f) / 100; q->gas = rnd() % 5 ? 1 : 0; q->brake = rnd() % 8 == 0; q->hand = rnd() % 5 == 0; q->boost = rnd() & 1; q->shift = rnd() % 4 == 0; }
                for (int k = 1; k < n; k++) pads[k] = all[k];
                if (!bot && f > 60 * 90) break;
                game_frame(bot ? &in : &all[0], DT); check(); CHECK(g.who == 0); for (int k = 0; k < n; k++) m |= (k ? views[k].msgt : g.msgt) > 0 ? 1 << k : 0;
                for (int k = 1; k < n; k++) CHECK(isfinite(views[k].cam[0]) && hypotf(views[k].cam[0] - cars[k].x, views[k].cam[2] - cars[k].z) < 60);
            }
            printf("%d players, %-20s %s: %.0f s,", n, events[e].name, bot ? "bots" : "wild", (double)(g.t - t0)); for (int k = 0; k < n; k++) printf(" place %d gate %d down %d lost %d pts %.0f;", cars[k].place, cars[k].cp, cars[k].hunted, cars[k].lost, (double)cars[k].pts); printf("\n");
            CHECK(m == (1 << n) - 1); if (bot) CHECK(g.state == S_RESULT);
            for (f = 0; f < 120; f++) { game_frame(&in, DT); check(); }
            int seen = 0; for (int k = 0; k <= NRIVAL; k++) if (cars[k].kind) { CHECK(!(seen >> cars[k].place & 1)); seen |= 1 << cars[k].place; }
            if (g.state == S_RESULT) { TAP(&pads[1], down); CHECK(g.menu == 1); TAP(&pads[1], b); CHECK(g.state == S_TITLE); }
        }
        game_title(); CHECK(g.nh == 1); memset(pads, 0, sizeof pads); memset(&in, 0, sizeof in); game_init();
    }
    if (PART(6)) { /* strange things: each can be won, each ends, nobody is left in the air */
        static const char *const name[NWEIRD] = { "", "saucers", "newt", "sloth", "zombies" }; int won[NWEIRD] = { 0 }, lost[NWEIRD] = { 0 }, first = 0;
        memset(&in, 0, sizeof in); game_init(); g.autopilot = 0; game_start(G_FREE); while (!weird.kind && first < 60 * 120) { game_frame(&in, DT); check(); first++; } printf("the first one comes after %.0f s\n", first / 60.0); CHECK(first > 60 * 30 && first < 60 * 70);
        /* ordered on the map */
        game_title(); in.down = 1; game_frame(&in, DT); in.down = 0; in.a = 1; game_frame(&in, DT); in.a = 0; CHECK(g.state == S_MAP); in.x = 1; game_frame(&in, DT); in.x = 0; CHECK(g.state == S_PLAY && g.mode == G_FREE && (weird.kind || weird.wait < 5));
        for (int k = 1; k < NWEIRD; k++) for (int r = 0; r < 16; r++) for (int skill = 0; skill < 2; skill++) {
            game_title(); g.autopilot = 0; game_start(G_FREE); g.heat = 0; memset(&in, 0, sizeof in); Car *p = &cars[0]; p->wreck = 0;
            for (int t = 0; t < 40 && !weird.kind; t++) { int f = 0; if (t) { g.autopilot = 1; for (; f < 200; f++) game_frame(&in, DT); g.autopilot = 0; } p->wreck = 0; if (t > 9) { p->x = 4 * CELL; p->z = 2 * CELL + 40; p->y = groundy(p->x, p->z, street_y(p->x, p->z) + 1); p->vx = p->vz = p->vf = 0; }        /* no high-rises out here: downtown */
                weird_start(k); if (!weird.kind) CHECK(k == W_SLOTH && weird.wait > 0 && weird.wait < 5); }
            CHECK(weird.kind == k); int f = 0, wild = 0, m = 0, best = 0, wrecked = 0; uint32_t ev = 0; float grab = 0;
            for (; weird.kind && f < 60 * 120; f++) {
                float x = p->x, z = p->z; int on = weird_where(&x, &z); float d = hypotf(x - p->x, z - p->z);
                if (skill && k == W_SLOTH) { p->safe = 1; p->x += 0.3f * sinf(f * 0.05f); }               /* hard to hit */
                else if (skill && on && p->wreck <= 0) {                                                  /* the bot is allowed to fly there, but has to hit it properly */
                    if (k == W_NEWT && weird.n.sink <= 0 && weird.n.hurt <= 0) { const float *o = weird.n.foot[f / 90 & 3]; if (f % 90 == 0) { float a = weird.n.yaw + (f / 90 & 1 ? 1.5f : -1.5f); p->x = o[0] + 9 * sinf(a); p->z = o[2] + 9 * cosf(a); } p->yaw = atan2f(o[0] - p->x, o[2] - p->z); p->y = street_y(p->x, p->z); p->vx = 32 * sinf(p->yaw); p->vz = 32 * cosf(p->yaw); p->vf = 32; }
                    if (k == W_UFO) for (int i = 0; i < NSAUCER; i++) if (weird.s[i].beam > 0.5f) { const Saucer *s = &weird.s[i]; p->x = s->x + 3; p->z = s->z; p->y = groundy(p->x, p->z, street_y(p->x, p->z) + 1); p->yaw = 0; p->vx = 0; p->vz = 15; p->vf = 15; }
                    if (k == W_ZOMBIE && f % 40 == 0) { p->x = x - 6; p->z = z; p->y = groundy(p->x, p->z, street_y(p->x, p->z) + 1); p->yaw = PI / 2; p->vz = 0; p->vx = 14; p->vf = 14; }
                }
                g.heat = 0; int was = p->wreck > 0, st = weird.count; game_frame(&in, DT); ev |= g.events; if (skill == 0) check(); (void)d; (void)wild; best = weird.kind ? weird.count : best; m |= g.nnoise > 0; wrecked += !was && p->wreck > 0; grab = fmaxf(grab, weird.grab); CHECK(weird.count >= st || !weird.kind);
                CHECK(g.nnoise <= NNOISE); for (int i = 0; i < g.nnoise; i++) { float v, q; hear(g.noise[i].x, g.noise[i].z, 40, &v, &q); CHECK(v >= 0 && v <= 1 && q >= -1 && q <= 1); }
                engines(DT); for (int i = 0; i < NVOICE; i++) { CHECK(voices[i].vol >= -0.01f && voices[i].vol < 1.2f && isfinite(voices[i].rate) && fabsf(voices[i].pan) <= 1); if (voices[i].car) for (int j = 0; j < i; j++) CHECK(voices[i].car != voices[j].car); }
                for (int i = 0; i < NPED; i++) CHECK(!peds[i].state || (isfinite(peds[i].x) && isfinite(peds[i].y) && peds[i].y < 160));
            }
            CHECK(!weird.kind && f < 60 * 100); if (ev & E_WIN) won[k]++; else lost[k]++;
            if (r < 2) printf("%s, %s: %s after %.0f s, count %d, taken %d, wrecked %d, grab %.1f\n", name[k], skill ? "bot" : "standing still", ev & E_WIN ? "won" : "lost", f / 60.0, best, weird.taken, wrecked, (double)grab);
            for (int i = 0; i < 300; i++) { game_frame(&in, DT); if (!skill) check(); } for (int i = 0; i < NPED; i++) CHECK(peds[i].state != PD_ZOMBIE && peds[i].state != PD_BEAM && peds[i].state != PD_DROP);
        }
        for (int k = 1; k < NWEIRD; k++) { printf("%s: won %d, lost %d\n", name[k], won[k], lost[k]); CHECK(won[k] >= 8); }
        /* what is on the right is heard on the right, what comes near gets louder */
        game_start(G_FREE); weird.wait = 1e9f; for (int f = 0; f < 120; f++) game_frame(&in, DT);
        float yaw = g.camyaw, v1, v2, q; hear(cars[0].x + 30 * cosf(yaw), cars[0].z - 30 * sinf(yaw), 40, &v1, &q); CHECK(q > 0.6f); hear(cars[0].x - 30 * cosf(yaw), cars[0].z + 30 * sinf(yaw), 40, &v2, &q); CHECK(q < -0.6f && fabsf(v1 - v2) < 0.01f); hear(cars[0].x, cars[0].z + 90, 40, &v2, &q); CHECK(v2 < v1);
        g.autopilot = 1; event_start(0); int heard = 0; for (int f = 0; f < 60 * 30; f++) { game_frame(&in, DT); engines(DT); int n = 0; for (int i = 0; i < NVOICE; i++) n += voices[i].car > 0 && voices[i].vol > 0.1f; heard = n > heard ? n : heard; } printf("engines of others heard at once: %d\n", heard); CHECK(heard >= 3);
        g.autopilot = 0; g.heat = 0; memset(&in, 0, sizeof in); game_init();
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
        for (int k = 1; k < 4; k++) { pads[k] = (Input){ 0 }; pads[k].steer = in.steer; pads[k].gas = in.gas; pads[k].a = rand() % 50 == 0; pads[k].b = rand() % 400 == 0; pads[k].left = rand() % 99 == 0; }
        in.start = rand() % 900 == 0; in.left = rand() % 150 == 0; in.a = in.shift = rand() % 40 == 0; in.y = rand() % 60 == 0; in.up = rand() % 100 == 0; in.radio = rand() % 200 ? 0 : rand() % 3 - 1; in.right = rand() % 150 == 0; in.b = rand() % 300 == 0;
        cars[0].boost = fmaxf(cars[0].boost, 20);
        game_frame(&in, (rand() % 5 + 1) * DT * 0.7f); check();
    }
    printf("wild: score %d, crates %d\nOK\n", g.score, g.ncrate);
    return 0;
}
