/* How fast a car turns: the original turns 40 to 45 degrees a second at 70 to 95 mph with the stick at its stop, and is straight again soon after. turn_test TRACK.BIN */
#include <stdio.h>
#include <stdlib.h>
#include "../src/game.h"
static const CarNum n = { 750, 530, 3.15f, { 0, 3.5f, 2.25f, 1.78f, 1.43f, 1.17f }, 3800, 6500, 8100, 1.7f, 17, 12.5f, .15f, 2, 141, 1.3f, -1.3f, 12, 25, 2, -5000, -.7f, -.055f, -.12f, -.14f, .707f, .6f, .9f, 800, 1150, .5f, 1.2f, 65, .5f, .99f, 35, 30, .8f, 0, .5f, .97f, 1.25f, 2.1f, -2.05f, { .6f, .6f, 2 }, { .6f, .7f, -2 } };
static float run(int mph, float stick, float *left) {       /* -> degrees a second after half a second; left: what of it is there .2 s after letting go */
    const CarNum *all[NCAR] = { &n }; race_start(all, 1, 0, 9, 0); g.state = S_DRIVE; g.count = 0; Car *c = &cars[0]; const NodeRec *a = &node[c->node]; const float m = (a->left + a->right) / 2; c->x = a->p[0] + a->d[1] * m; c->z = a->p[2] - a->d[0] * m; c->last[0] = c->x; c->last[1] = c->z; c->vf = mph / 2.237f; c->gear = 4; float top = 0;
    for (int t = 0; t < 42; t++) { Input in = { 0 }; in.human = in.gas = 1; in.steer = t < 30 ? stick : 0; race_tick(&in); if (t == 29) top = fabsf(c->turn); } *left = fabsf(c->turn) / top; return top * 57.3f;
}
int main(int argc, char **argv) {
    if (argc < 2) return 2; FILE *f = fopen(argv[1], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); const long size = ftell(f); rewind(f); void *b = aligned_alloc(32, (size + 31) & ~31L); if (fread(b, 1, size, f) != (size_t)size || track_use(b, size)) return 2; fclose(f);
    int bad = 0; float left; for (int mph = 70; mph <= 95; mph += 5) { const float full = run(mph, -1, &left); bad += full < 38 || full > 52 || left > .25f; const float half = run(mph, -.5f, &left); bad += half < full * .4f || half > full * .6f; printf("%d mph: %.0f degrees a second, half the way %.0f, %.0f %% left after .2 s\n", mph, full, half, left * 100); }
    free(b); return bad;
}
