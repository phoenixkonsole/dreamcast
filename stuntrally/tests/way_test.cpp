// The ghosts are drives of the original. Where they went there has to be ground below them and nothing in the way.
// (c) 2026 Pascal Papara, GPL v3
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "rk_data.h"
#include "rk_world.h"
static unsigned char *file(const char *d, const char *n, size_t *size) { char p[300]; snprintf(p, sizeof p, "%s/%s", d, n); FILE *f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); size_t k = ftell(f); rewind(f); unsigned char *b = (unsigned char *)aligned_alloc(32, (k + 63) & ~31); *size = fread(b, 1, k, f); fclose(f); return b; }
int main(int argc, char **argv) {
    int bad = 0;
    for (int t = 0; t < 64; t++) for (int w = 0; w < 2; w++) {
        char n[32]; size_t k; snprintf(n, sizeof n, "T%02d.TRK", t); unsigned char *f = file(argv[1], n, &k); if (!f) continue;
        const TrackHead *h = (const TrackHead *)f; rkWorld world; rk_world_use(&world, f + h->at[K_HGT], f + h->at[K_TRI], f + h->at[K_POST]); snprintf(n, sizeof n, "T%02d.GH%d", t, w); float (*g)[8] = (float (*)[8])file(argv[1], n, &k); if (!g) { free(f); continue; }
        int all = k / 32, on = 0, in = 0, air = 0, hang = 0; float last[3] = { 1e9f, 0, 0 };
        for (int i = 0; i + 1 < all; i++) for (int s = 0; s < 4; s++) {
            float p[3], *q = g[i] + 4, x = q[0], y = q[1], z = q[2], c = q[3], up[3] = { 2 * (x * z + c * y), 2 * (y * z - c * x), 1 - 2 * (x * x + y * y) }, d[3], o[3]; for (int j = 0; j < 3; j++) { p[j] = g[i][1 + j] + (g[i + 1][1 + j] - g[i][1 + j]) * s / 4; d[j] = -up[j]; o[j] = p[j] + up[j] * .8f; }
            rkHit hit; if (rk_ray(&world, o, d, 2.6f, &hit)) on++; else { air++;
                const int R = 2; if (!s && i >= R && i + R < all) { float h = (g[i + R][0] - g[i - R][0]) / 2, a = (g[i + R][3] + g[i - R][3] - 2 * g[i][3]) / (h * h), v = 0; for (int j = 1; j < 4; j++) v += (g[i + R][j] - g[i - R][j]) * (g[i + R][j] - g[i - R][j]); bool all_air = true; for (int k = -1; k <= 1; k++) { float u[3] = { g[i + k][1], g[i + k][2], g[i + k][3] + .8f }, dn[3] = { 0, 0, -1 }; if (rk_ray(&world, u, dn, 2.6f, &hit)) all_air = false; }
                    if (all_air && a > -2 && fabsf(h - .4f) < .1f && v > 4) { hang++; printf("  track %d way %d, %.1f s: it drives where there is no ground, at %.1f %.1f %.1f, %.1f up\n", t, w, g[i][0], g[i][1], g[i][2], g[i][3], a); } } }
            float lo[3], hi[3]; for (int j = 0; j < 3; j++) { o[j] = p[j] + up[j] * .45f; lo[j] = o[j] - .6f; hi[j] = o[j] + .6f; }
            rkNear near; rk_near(&world, lo, hi, &near); rkHit hs[8]; int m = rk_ball(&near, o, .45f, hs, 8); float most = 0; int kind = 0; for (int j = 0; j < m; j++) if (hs[j].d > most) { most = hs[j].d; kind = hs[j].surf; }
            if (most > .45f) { in++; float e = 0; for (int j = 0; j < 3; j++) e += (p[j] - last[j]) * (p[j] - last[j]); if (e > 100) { printf("  track %d way %d, %.1f s: something of kind %x is %.2f m inside the car at %.1f %.1f %.1f\n", t, w, g[i][0], kind, most, p[0], p[1], p[2]); memcpy(last, p, 12); } }
        }
        printf("track %2d way %d: %4d places, %3d%% on the ground, %d where something is in the way\n", t, w, on + air, 100 * on / (on + air), in); bad += in > 0 || hang > 0; free(g); free(f);
    }
    return bad != 0;
}
