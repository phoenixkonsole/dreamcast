// Drives whole races on this PC without pictures: every track, both ways, the way the ghost of the original went.
// (c) 2026 Pascal Papara, GPL v3
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include "rk_game.h"
extern "C" { const TrackHead *trk; const CarHead *model[NSLOT]; rkWorld world; __typeof__(rk_dust) rk_dust; void draw_effects_reset(void) {} float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; } }
extern float pilot_look, pilot_first, pilot_off, pilot_gain, pilot_boost;
extern const void *game_best(int *n);
const char *test_folder;
extern "C" void *rk_load(const char *name, size_t *size, int must) {
    char p[300]; snprintf(p, sizeof p, "%s/%s", test_folder, name); FILE *f = fopen(p, "rb"); if (!f) { if (must) printf("missing %s\n", p); return NULL; }
    fseek(f, 0, SEEK_END); size_t n = ftell(f); rewind(f); char *b = (char *)aligned_alloc(32, (n + 63) & ~31); size_t got = fread(b, 1, n, f); fclose(f); if (size) *size = got;
    return b;
}
int main(int argc, char **argv) {
    if (argc < 5) { printf("usage: game_test FOLDER TRACK CAR BACKWARD\n"); return 2; }
    if (chdir(argv[1])) return 2;
    if (getenv("GAIN")) pilot_gain = atof(getenv("GAIN"));
    if (getenv("LOOK")) pilot_look = atof(getenv("LOOK"));
    if (getenv("FIRST")) pilot_first = atof(getenv("FIRST"));
    if (getenv("BOOST")) pilot_boost = atof(getenv("BOOST"));
    test_folder = "."; int t = atoi(argv[2]), c = atoi(argv[3]); if (game_init()) return 1;
    char b[32]; snprintf(b, sizeof b, "T%02d.TRK", t); unsigned char *trk_ = (unsigned char *)rk_load(b, NULL, 1); const TrackHead *h = trk = (const TrackHead *)trk_; rk_world_use(&world, trk_ + h->at[K_HGT], trk_ + h->at[K_TRI], trk_ + h->at[K_POST]); race.track = t; race.car = c; race.reverse = atoi(argv[4]); race.laps = 1; snprintf(b, sizeof b, "C%02d.PHY", c); if (int r = game_load(trk_, b)) { printf("refused: %d\n", r); return 1; }
    int backs = 0, wrong = 0; float most = 0; bool bad = false; Shown s[NSLOT]; int n = 0;
    for (int i = 0; i < 60 * 600 && backs < 30 && !race.finished; i++) {
        Drive d = {}; game_pilot(&d); game_step(1 / 60.f, &d); backs += !!(race.events & EV_BACK); wrong += !!(race.events & EV_WRONG); n = game_cars(s, NSLOT); if (s[0].car->speed > most) most = s[0].car->speed;
        for (int k = 0; k < 3; k++) if (!(fabsf(s[0].car->pos[k]) < 1e4f)) bad = true;
        if (bad) break;
        if (getenv("SHOW") && i % 30 == 0 && race.count <= 0) printf("  %5.1f s  at %6.1f %6.1f %6.1f  %4.0f km/h  up %.2f  check %d/%d  behind %.2f, off its way by %.1f, steer %.2f gas %.1f brake %.1f, on %d%d%d%d kind %x\n", race.time, s[0].car->pos[0], s[0].car->pos[1], s[0].car->pos[2], s[0].car->speed * 3.6f, s[0].car->m[2][2], race.check, race.checks, race.ahead, pilot_off, d.steer, d.gas, d.brake, s[0].car->wheel[0].on, s[0].car->wheel[1].on, s[0].car->wheel[2].on, s[0].car->wheel[3].on, s[0].car->wheel[0].surf);
    }
    printf("track %2d car %2d %s: %s after %.2f s, check %d of %d, %d times put back, fastest %.0f km/h, ghost ahead by %.2f s\n", t, c, race.reverse ? "back " : "forth", bad ? "OUT OF THE WORLD" : race.finished ? "finished" : "NOT FINISHED", race.time, race.check, race.checks, backs, most * 3.6f, race.ahead); (void)n;
    if (getenv("GHOST") && race.finished && !backs) { int k; const void *g = game_best(&k); FILE *f = fopen(getenv("GHOST"), "wb"); if (f) { fwrite(g, 32, k, f); fclose(f); } }
    return bad || !race.finished;
}
