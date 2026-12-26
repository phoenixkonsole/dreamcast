/* Drives the packed tracks on the PC: every car has to come round, nobody may leave the world.
   usage: sim_test TRACK.BIN ... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/game.h"
#define CHECK(c, ...) do { if (!(c)) { printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); exit(1); } } while (0)
static void *load(const char *p, uint32_t *n) {
    FILE *f = fopen(p, "rb"); CHECK(f, "no %s", p); fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    void *b = aligned_alloc(32, (*n + 63) & ~31); CHECK(fread(b, 1, *n, f) == *n, "read"); fclose(f); return b;
}
static const Spec specs[NCAR] = { { 1400, 70, 7.5f, 1, 4.4f, 1.8f }, { 1180, 62, 6.6f, 1.06f, 4, 1.7f }, { 1720, 74, 8, .94f, 4.8f, 1.9f }, { 1290, 86, 9.4f, 1.16f, 4.3f, 1.9f }, { 1400, 70, 7.5f, 1, 4.4f, 1.8f }, { 1400, 70, 7.5f, 1, 4.4f, 1.8f } };
static void sane(void) {
    for (int i = 0; i < g.ncar; i++) {
        Car *c = &cars[i]; CHECK(isfinite(c->x + c->y + c->z + c->yaw + c->vx + c->vz), "car %d is nowhere", i);
        float w[2], l, a; int s = c->seg, r; float y = ground_at(c->x, c->z, &s, &l, &a, &r, w);
        CHECK(l > -w[0] - 3 && l < w[1] + 3, "car %d is behind the wall: %.1f of %.1f %.1f at node %d", i, l, w[0], w[1], s);
        CHECK(c->y > y - 1, "car %d under the ground %.2f %.2f", i, c->y, y);
    }
}
static void robot(Input *in) {                                   /* a plain player: looks at the road ahead */
    Car *c = &cars[0]; int s = (c->seg + g.dir * (3 + (int)(c->vf * 0.08f)) + nnode * 2) % nnode; memset(in, 0, sizeof *in);
    float e = wrap(atan2f(node[s].p[0] - c->x, node[s].p[2] - c->z) - c->yaw); in->steer = clampf(e * 3, -1, 1); in->gas = c->vf < 32 || fabsf(e) < 0.05f; in->brake = fabsf(e) > 0.35f && c->vf > 22;
}
int main(int n, char **v) {
    static const int model[NCAR], skin[NCAR];
    CHECK(n > 1, "no track given");
    for (int k = 1; k < n; k++) {
        uint32_t size; void *b = load(v[k], &size); CHECK(track_check(b, size) == 0, "%s refused", v[k]);
        CHECK(track_check(b, 100) != 0 && track_check(b, size / 2) != 0, "half a file accepted");
        track_use(b);
        for (int run = 0; run < 4; run++) {
            g.mode = run == 2 ? M_KNOCKOUT : run == 3 ? M_TRIAL : M_RACE; g.reverse = run == 1; g.laps = 2; g.track = k;
            game_start(specs, model, skin, NCAR); Input in; float t = 0, top = 0; int crashes = 0;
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
        free(b);
    }
    printf("ok\n");
}
