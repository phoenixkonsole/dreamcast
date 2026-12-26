/* Drives the packed tracks on the PC: every car has to come round, nobody may leave the world.
   usage: sim_test TRACK.BIN ... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/career.h"
#define CHECK(c, ...) do { if (!(c)) { printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); exit(1); } } while (0)
static void *load(const char *p, uint32_t *n) {
    FILE *f = fopen(p, "rb"); CHECK(f, "no %s", p); fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    void *b = aligned_alloc(32, (*n + 63) & ~31); CHECK(fread(b, 1, *n, f) == *n, "read"); fclose(f); return b;
}
static Spec specs[NCAR] = { { 1400, 70, 7.5f, 1, 4.4f, 1.8f }, { 1180, 62, 6.6f, 1.06f, 4, 1.7f }, { 1720, 74, 8, .94f, 4.8f, 1.9f }, { 1290, 86, 9.4f, 1.16f, 4.3f, 1.9f }, { 1400, 70, 7.5f, 1, 4.4f, 1.8f }, { 1400, 70, 7.5f, 1, 4.4f, 1.8f } };
static void sane(void) {
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; if (!c->on) continue;
        CHECK(isfinite(c->x + c->y + c->z + c->yaw + c->vx + c->vz), "car %d is nowhere", i);
        float w[2], l, a; int s = c->seg, r; float y = ground_at(c->x, c->z, &s, &l, &a, &r, w);
        CHECK(l > -w[0] - 3 && l < w[1] + 3, "car %d is behind the wall: %.1f of %.1f %.1f at node %d", i, l, w[0], w[1], s);
        CHECK(c->y > y - 1, "car %d under the ground %.2f %.2f", i, c->y, y);
    }
}
static void robot(Input *in) {                                   /* a plain player: looks at the road ahead */
    Car *c = &cars[0]; int s = (c->seg + g.dir * (3 + (int)(c->vf * 0.08f)) + nnode * 2) % nnode; memset(in, 0, sizeof *in);
    float e = wrap(atan2f(node[s].p[0] - c->x, node[s].p[2] - c->z) - c->yaw); in->steer = clampf(e * 3, -1, 1); in->gas = c->vf < 32 || fabsf(e) < 0.05f; in->brake = fabsf(e) > 0.35f && c->vf > 22;
}
/* the police, the traffic and being the police; HOW drives the player */
static void chases(const char *name, int mode, int traffic, int laps, int stop) {
    static const int model[NCAR], skin[NCAR]; Input in; float t = 0, most = 0, limit = tracklen / 12 * (laps + 1) + 60; int seen = 0, blocks = 0, moved = 0, lost = 0, hot = 0; float behind = 0;
    g.mode = mode; g.traffic = traffic; g.police = 1; g.laps = laps; g.reverse = traffic == 1; game_start(specs, model, skin, NRACER);
    for (; t < limit && g.state != S_FINISH; t += 1 / 60.0f) {
        robot(&in);
        if (mode == M_PATROL) {                          /* the nearest one ahead */
            const Car *b = NULL; for (int i = 1; i < g.ncar; i++) if (!cars[i].done && (!b || fabsf(gap_to(&cars[0], &cars[i])) < fabsf(gap_to(&cars[0], b)))) b = &cars[i];
            float gap = b ? gap_to(&cars[0], b) : 0; if (gap > 0) pilot(&cars[0], g.dir, 0, 200, 1, &in.steer, &in.gas, &in.brake);
            in.gas = gap > 0 ? cars[0].vf < fast[cars[0].seg] * 0.95f : 0; in.brake = cars[0].vf > fast[cars[0].seg] + 3 || (gap < -4 && cars[0].vf > 12);
            if (gap > 0 && gap < 25) { float e = wrap(atan2f(b->x - cars[0].x, b->z - cars[0].z) - cars[0].yaw); in.steer = clampf(e * 3, -1, 1); }
        } else { pilot(&cars[0], g.dir, 0, fast[cars[0].seg] * 0.95f, 1, &in.steer, &in.gas, &in.brake); if (g.wanted && fabsf(cars[0].vf) < 2) in.gas = 1; }
        behind = g.wanted ? behind + 1 / 60.0f : 0; if (stop && behind > 4) in.gas = 0, in.brake = cars[0].vf > 1;
        g.events = 0; game_drive(&in, 1 / 60.0f); sane();
        if (g.heat > most) most = g.heat;
        lost += !!(g.events & E_COIN); int busy = 0;
        for (int i = CIVIL; i < NCAR; i++) { seen |= cars[i].on << i; blocks += cars[i].cop == C_BLOCK; moved += i < COP && cars[i].on && cars[i].vf > 8; busy += i >= COP && cars[i].cop == C_CHASE && cars[i].target == 0; }
        CHECK(busy == g.wanted, "%d chase, %d wanted", busy, g.wanted); hot += busy > 0;
    }
    printf("%-14s mode %d traffic %d%s: %.0f s, score %.0f, heat %.1f, chased %.0f s, tickets %d, lost them %d, stopped %d with %.0f s left%s\n", name, mode, traffic, stop ? " standing" : "", g.t, g.score, most, hot / 60.0f, cars[0].tickets, lost, g.stopped, g.left, g.busted ? ", caught" : "");
    if (traffic) CHECK((seen & 7 << CIVIL) == 7 << CIVIL && moved > 60, "no traffic");
    if (mode == M_GETAWAY) CHECK(seen >> COP == 7 && hot > 60, "no police");
    if (stop) CHECK(g.busted && g.state == S_FINISH, "standing still is not punished"); else CHECK(g.state == S_FINISH, "not finished, lap %d of %d", cars[0].lap, g.laps);
    if (mode == M_PATROL) CHECK(g.stopped > 0, "nobody was stopped");
}
static void career(void) {
    static Career c; CarEntry a = { .name = "A", .mass = 1200, .top = 60, .accel = 6, .grip = 1 }, b = { .name = "B", .mass = 1200, .top = 90, .accel = 9, .grip = 1.2f };
    memset(&c, 0, sizeof c); CHECK(career_buy(&c, &a) && !c.money && c.nown == 1, "first car"); CHECK(!career_buy(&c, &a) && !career_buy(&c, &b), "bought without money");
    CHECK(car_price(&b) > car_price(&a) && upgrade_price(&a, 0) > 0 && !upgrade_price(&a, 3), "prices");
    int open = 1;
    for (int n = 0; n < NEVENT; n++) for (int k = 1; k < 9; k++) {
        Event e = career_event(n, k); CHECK(e.track < k && e.mode < NMODE && e.title[0] && strlen(e.title) < sizeof e.title - 1 && e.prize > 0, "event %d", n);
        if (k == 1) { if (n % PERCHAPTER == 0 && career_points(&c) < career_need(n / PERCHAPTER)) open = 0; int m = career_pay(&c, n, &e, 2), again = career_pay(&c, n, &e, 1); CHECK(m > again && again > 0 && c.medal[n] == 2, "pay"); }
    }
    CHECK(open, "with silver everywhere all chapters open"); CHECK(c.money > (uint32_t)car_price(&b) && career_buy(&c, &b) && career_owns(&c, text_id("B", 0)) == 1, "second car");
    Owned o = { .up = { 3, 3, 3 } }; Spec x = career_spec(&a, &o); CHECK(x.top > 60 && x.accel > 6 && x.grip > 1, "upgrades");
}
int main(int n, char **v) {
    static const int model[NCAR], skin[NCAR];
    CHECK(n > 1, "no track given"); career();
    for (int i = CIVIL; i < COP; i++) specs[i] = (Spec){ 1200, 40, 4, 0.9f, 4.2f, 1.8f };
    for (int i = COP; i < NCAR; i++) specs[i] = (Spec){ 1640, 80, 9.2f, 1.1f, 4.7f, 1.9f };
    for (int k = 1; k < n; k++) {
        uint32_t size; void *b = load(v[k], &size); CHECK(track_check(b, size) == 0, "%s refused", v[k]);
        CHECK(track_check(b, 100) != 0 && track_check(b, size / 2) != 0, "half a file accepted");
        track_use(b); g.traffic = g.police = 0;
        for (int run = 0; run < 4; run++) {
            g.mode = run == 2 ? M_KNOCKOUT : run == 3 ? M_TRIAL : M_RACE; g.reverse = run == 1; g.laps = 2; g.track = k;
            game_start(specs, model, skin, NRACER); Input in; float t = 0, top = 0; int crashes = 0;
            float limit = tracklen / 12 * (run == 2 ? 7 : 3) + 30;
            for (; t < limit && g.state != S_FINISH && !(run == 3 && g.nghost && cars[0].lap > 1); t += 1 / 60.0f) {
                robot(&in); g.events = 0; game_drive(&in, 1 / 60.0f); sane(); crashes += !!(g.events & E_CRASH); if (cars[0].vf > top) top = cars[0].vf;
            }
            if (run == 3) { CHECK(g.ghosttime > 5 && g.nghost > 10, "no ghost"); float x, y, z, w; CHECK(ghost_at(1, &x, &y, &z, &w), "ghost missing"); }
            else CHECK(g.state == S_FINISH, "%s run %d not finished, lap %d", v[k], run, cars[0].lap);
            if (run < 2) { int seen = 0; for (int i = 0; i < g.ncar; i++) seen |= 1 << cars[i].place; CHECK(seen == 0x7e, "places %x", seen); }
            for (int i = 1; i < g.ncar && run < 2; i++) CHECK(cars[i].progress > tracklen * 1.4f, "rival %d only came %.0f of %.0f m", i, cars[i].progress, 2 * tracklen);
            printf("%-14s run %d: %.0f m, %.0f s, best lap %.1f, place %d, top %.0f km/h, crashes %d, rivals' laps", trk->name, run, tracklen, g.t, cars[0].best, cars[0].place, top * 3.6f, crashes);
            for (int i = 1; i < g.ncar; i++) printf(" %.1f", cars[i].best);
            printf("\n");
        }
        printf("%-14s par %.1f s\n", trk->name, par_time(&specs[0]));
        chases(trk->name, M_RACE, 2, 3, 0); chases(trk->name, M_RACE, 0, 9, 1); chases(trk->name, M_KNOCKOUT, 1, 9, 0); chases(trk->name, M_GETAWAY, 2, 3, 0); chases(trk->name, M_GETAWAY, 1, 2, 1); chases(trk->name, M_PATROL, 1, 9, 0);
        free(b);
    }
    printf("ok\n");
}
