/* A whole race by the autopilot on a track file: sim_test TRACK.BIN ... */
#include <stdio.h>
#include <stdlib.h>
#include "../src/game.h"
int main(int argc, char **argv) {
    static const CarNum n = { 750, 530, 3.15f, { 0, 3.5f, 2.25f, 1.78f, 1.43f, 1.17f }, 3800, 6500, 8100, 1.7f, 17, 12.5f, .15f, 2, 141, 1.3f, -1.3f }; const CarNum *all[NCAR]; int bad = 0; for (int i = 0; i < NCAR; i++) all[i] = &n;
    for (int k = 1; k < argc; k++) {
        FILE *f = fopen(argv[k], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f); void *b = aligned_alloc(32, (size + 31) & ~31L); if (fread(b, 1, size, f) != (size_t)size) return 2; fclose(f);
        if (track_use(b, size)) { printf("%s: not sound\n", argv[k]); bad++; free(b); continue; }
        int miss = 0, probes = 0; for (int i = 0; i < nnode; i++) { float h; probes++; miss += !ground(node[i].p[0], node[i].p[1] + 1, node[i].p[2], node[i].seg, &h, 0); }
        race_start(all, NRACER, NCIVIL, 2); int crashes = 0, near = 0, t = 0; float top = 0, worst = 0;
        for (; t < 60 * 1200 && g.state != S_FINISH; t++) { race_tick(0); crashes += !!(g.events & E_CRASH); near += !!(g.events & E_NEAR); top = fmaxf(top, cars[0].vf); { const NodeRec *a = &node[cars[0].node], *b = &node[(cars[0].node + 1) % nnode]; worst = fmaxf(worst, fmaxf(cars[0].y - fmaxf(a->p[1], b->p[1]), fminf(a->p[1], b->p[1]) - cars[0].y)); } if (!isfinite(cars[0].x + cars[0].y + cars[0].z)) { puts("not finite"); bad++; break; } }
        printf("%s: lap %.0f m, floor missing under %d of %d, finished %d in %.1f s, best lap %.1f, top %.0f km/h, crashes %d, close passes %d, off the line's height %.1f m, place %d\n", argv[k], lap_len, miss, probes, g.state == S_FINISH, t / 60.f, cars[0].best, top * 3.6f, crashes, near, worst, cars[0].place); bad += g.state != S_FINISH || worst > 8 || miss; free(b);
    }
    return bad;
}
