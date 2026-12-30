/* traffic as the driver sees it: nobody may come or go in view while the player drives, and nobody jumps up or down. traffic_test TRACK.BIN... */
#include <string.h>
#define main other_main
#include "sim_test.c"
#undef main
static int view(const Car *me, const Car *c) {
    const float dx = c->x - me->x, dz = c->z - me->z, w = dx * sinf(me->yaw) + dz * cosf(me->yaw), s = dx * cosf(me->yaw) - dz * sinf(me->yaw); return w > -6 && fabsf(s) < w * .62f + 8 && hypotf(dx, dz) < IN_SIGHT;
}
int main(int k, char **v) {
    int bad = 0; for (int f_ = 1; f_ < k; f_++) {
        FILE *f = fopen(v[f_], "rb"); if (!f) return 2; fseek(f, 0, 2); const long size = ftell(f); rewind(f); void *b = aligned_alloc(32, (size + 31) & ~31L); if (fread(b, 1, size, f) != (size_t)size || track_use(b, size)) return 2; fclose(f);
        const CarNum *all[NCAR]; for (int i = 0; i < NCAR; i++) all[i] = i >= NRACER && i % 4 == 0 ? &truck : &n; static Car was[NCAR]; int come = 0, gone = 0, jumps = 0;
        for (int run = 0; run < 2; run++) {
            race_start(all, NRACER, NCIVIL, 3, 0); memcpy(was, cars, sizeof was);
            for (int t = 0; t < 60 * 240 && g.state <= S_DRIVE; t++) {
                Input in = { 0 }; autopilot(&cars[0], &in); in.human = 1; if (run) { in.gas = 1; in.steer *= .7f; }
                watch[0] = cars[0].x; watch[1] = cars[0].z; watch[2] = sinf(cars[0].yaw); watch[3] = cosf(cars[0].yaw); watched = 1; race_tick(&in); const int driving = cars[0].crash <= 0 && was[0].crash <= 0 && !(g.events & E_BACK);
                for (int j = NRACER; j < NCAR; j++) {
                    const Car *c = &cars[j], *o = &was[j]; if (hypotf(c->x - o->x, c->z - o->z) > 12) { come += driving && view(&cars[0], c); gone += driving && view(&was[0], o); }
                    else if (c->crash <= 0 && o->crash <= 0) jumps += fabsf(c->y - o->y) > .25f; }
                memcpy(was, cars, sizeof was);
            }
        }
        printf("%s: came in view %d, went in view %d, jumps %d\n", v[f_], come, gone, jumps); bad += come + gone + jumps; free(b);
    }
    return bad != 0;
}
