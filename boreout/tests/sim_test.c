/* A whole race by the autopilot on a track file, then wild driving that has to crash a lot and stay finite: sim_test TRACK.BIN ... */
#include <stdio.h>
#include <stdlib.h>
#include "../src/game.h"
static const CarNum n = { 750, 530, 3.15f, { 0, 3.5f, 2.25f, 1.78f, 1.43f, 1.17f }, 3800, 6500, 8100, 1.7f, 17, 12.5f, .15f, 2, 141, 1.3f, -1.3f, 12, 25, 2, -5000, -.7f, -.055f, -.12f, -.14f, .707f, .6f, .9f, 800, 1150, .5f, 1.2f, 65, .5f, .99f, 35, 30, .8f, 0, .5f, .97f, 1.25f, 2.1f, -2.05f, { .6f, .6f, 2 }, { .6f, .7f, -2 } }, truck = { 750, 530, 3.15f, { 0, 3.5f, 2.25f, 1.78f, 1.43f, 1.17f }, 3800, 6500, 8100, 1.7f, 17, 12.5f, .15f, 2, 141, 1.3f, -1.3f, .half = 1.3f, .high = 3.4f, .nose = 7.3f, .tail = -7.3f };
static int finite_(void) { for (int i = 0; i < NCAR; i++) { const Car *c = &cars[i]; if (!isfinite(c->x + c->y + c->z + c->vf + c->vl + c->yaw + c->boost + c->body[0][0] + c->body[1][1] + c->vel[0] + c->spin[0])) return 0; } return 1; }
int main(int argc, char **argv) {
    const CarNum *all[NCAR]; int bad = 0; for (int i = 0; i < NCAR; i++) all[i] = i >= NRACER && i % 4 == 0 ? &truck : &n;
    for (int k = 1; k < argc; k++) {
        FILE *f = fopen(argv[k], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f); void *b = aligned_alloc(32, (size + 31) & ~31L); if (fread(b, 1, size, f) != (size_t)size) return 2; fclose(f);
        if (track_use(b, size)) { printf("%s: not sound\n", argv[k]); bad++; free(b); continue; }
        int miss = 0, probes = 0; for (int i = 0; i < nnode; i++) { float h; probes++; miss += !ground(node[i].p[0], node[i].p[1] + 1, node[i].p[2], node[i].seg, &h, 0); }
        for (int i = 0; i < nnode; i++) if (place_of(i) > i || (i && place_of(i) != place_of(i - 1) && place_of(i) != place_of(i - 1) + 1)) { printf("%s: node %d has place %d\n", argv[k], i, place_of(i)); bad++; break; }      /* below a roof as well: else a tunnel is empty */
        race_start(all, NRACER, NCIVIL, 2, 0); const float full_ = g.clock; int crashes = 0, near = 0, t = 0; float top = 0, worst = 0;
        for (; t < 60 * 1200 && g.state < S_FINISH; t++) { race_tick(0); crashes += !!(g.events & E_CRASH); if (getenv("WHY") && g.events & E_CRASH) printf("  %.0f s node %d side %.1f of %.1f..%.1f, %d km/h, money %d, turn over 40 m %.2f\n", t / 60.f, cars[0].node, (cars[0].x - node[cars[0].node].p[0]) * node[cars[0].node].d[1] - (cars[0].z - node[cars[0].node].p[2]) * node[cars[0].node].d[0], node[cars[0].node].left, node[cars[0].node].right, (int)(hypotf(cars[0].vel[0], cars[0].vel[2]) * 3.6f), g.money, bend(cars[0].node, 40)); near += !!(g.events & E_NEAR); top = fmaxf(top, cars[0].vf); { const NodeRec *a = &node[cars[0].node], *c = &node[(cars[0].node + 1) % nnode]; worst = fmaxf(worst, fmaxf(cars[0].crash > 0 ? 0 : cars[0].y - fmaxf(a->p[1], c->p[1]), fminf(a->p[1], c->p[1]) - cars[0].y)); } if (!finite_()) { puts("not finite"); bad++; break; } }
        printf("%s: lap %.0f m, floor missing under %d of %d, end %d in %.1f s, first time %.1f, best lap %.1f, top %.0f km/h, crashes %d, close passes %d, off the line's height %.1f m, place %d\n", argv[k], lap_len, miss, probes, g.state, t / 60.f, full_, cars[0].best, top * 3.6f, crashes, near, worst, cars[0].place); bad += g.state != S_FINISH || worst > 8 || miss;
        /* a player who never lifts and swerves: crashes, pile-ups, drifts */
        race_start(all, NRACER, NCIVIL, 99, 0); int wrecks = 0, piles = 0, drifts = 0, was = 0, back = 0, full = 0; float high = 0; long money = 0; srand(k);
        for (t = 0; t < 60 * 240; t++) { Input in = { 0 }; autopilot(&cars[0], &in); const int s = t / 240 % 4; in.gas = 1; in.boost = 1; in.brake = s == 1 && t % 240 < 40 && fabsf(in.steer) > .2f; if (s == 1 && t % 240 < 60) in.steer = in.steer > 0 ? 1 : -1; if (s == 3 && t % 240 > 200) in.steer = t / 960 & 1 ? 1 : -1; race_tick(&in); wrecks += !!(g.events & E_CRASH); piles += !!(g.events & E_PILE); back += !!(g.events & E_BACK); full += !!(g.events & E_FULL); drifts += cars[0].drift && !was; was = cars[0].drift; for (int i = 0; i < NCAR; i++) if (cars[i].crash > 0) high = fmaxf(high, cars[i].y - node[cars[i].node].p[1]); if (g.money > money) money = g.money; if (!finite_()) { puts("not finite"); bad++; break; } }
        printf("    wild: %d crashes, %d back, %d more cars in them, %d drifts, boost full %d times, a wreck flew %.1f m high, most damage $%ld\n", wrecks, back, piles, drifts, full, high, money); bad += !wrecks || back < wrecks - 1 || high > 15; free(b);
    }
    return bad;
}
