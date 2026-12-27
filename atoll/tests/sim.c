/* A walker that finds its way frees all masts, on every island given. (c) 2026 Pascal Papara, GPL v3 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/game.h"
static int *from, *queue; static int n, step; static float cell;
static float at(int i) { return ground((float)(i % n) * cell, (float)(i / n) * cell); }
static int easy(int c) { const float a = at(c), most = cell * .62f; return fabsf(at(c + 1) - a) < most && fabsf(at(c - 1) - a) < most && fabsf(at(c + n) - a) < most && fabsf(at(c - n) - a) < most; }      /* as in world.py */
static int way(int a, int b) {                           /* breadth first, from b back to a, so that from[] leads to b */
    memset(from, -1, sizeof(int) * n * n); int h = 0, t = 0; queue[t++] = b; from[b] = b;
    while (h < t) { const int c = queue[h++], x = c % n, y = c / n; if (c == a) return 1; for (int k = 0; k < 4; k++) { const int X = x + (k == 0) - (k == 1), Y = y + (k == 2) - (k == 3); if (X < 3 || Y < 3 || X >= n - 3 || Y >= n - 3) continue; const int d = Y * n + X; if (from[d] < 0 && at(d) > .1f && (easy(d) || d == a)) { from[d] = c; queue[t++] = d; } } }
    return 0;
}
static int cellof(float x, float z) { return (int)(z / cell + .5f) * n + (int)(x / cell + .5f); }
int main(int argc, char **argv) {
    for (int a = 1; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb"); assert(f); fseek(f, 0, SEEK_END); const long size = ftell(f); rewind(f); void *b = malloc(size); assert(fread(b, 1, size, f) == (size_t)size); fclose(f);
        assert(island_use(b, 40) < 0); assert(island_use(b, (uint32_t)size - 2) < 0); assert(!island_use(b, (uint32_t)size));
        step = land.h.n > 512 ? land.h.n / 512 : 1; cell = land.h.cell * (float)step; n = (int)land.h.n / step + 1; from = malloc(sizeof(int) * n * n); queue = malloc(sizeof(int) * n * n);
        game_start(0); assert(ground(g.x, g.z) > 0); int lost = 0; float walked = 0; const float dt = 1 / 30.f;
        for (int m = 0; m < (int)land.h.nmast; m++) {
            const int goal = cellof(masts[m].x, masts[m].z); if (!way(cellof(g.x, g.z), goal)) { printf("%s: no way to mast %d\n", land.h.name, m); return 1; }
            int stuck = 0; for (int k = 0; !masts[m].free; k++) {
                if (k > 30 * 900) { printf("%s: stuck on the way to mast %d at %.0f %.0f %.0f, mast %.0f %.0f\n", land.h.name, m, g.x, g.y, g.z, masts[m].x, masts[m].z); return 1; }
                Pad p = { 0 }; const float ox = g.x, oz = g.z; float tx = masts[m].x, tz = masts[m].z; const float mx = tx - g.x, mz = tz - g.z, away = sqrtf(mx * mx + mz * mz);
                if (away > cell * 1.5f) { int c = cellof(g.x, g.z); if (from[c] < 0) { if (!way(c, goal)) { int best = -1; for (int y = -2; y < 3; y++) for (int x = -2; x < 3; x++) if (from[c + y * n + x] >= 0) best = c + y * n + x; if (best >= 0) c = best; } } if (from[c] >= 0) { c = from[c]; tx = (float)(c % n) * cell; tz = (float)(c / n) * cell; } }
                float want = atan2f(tx - g.x, -(tz - g.z)); if (stuck > 20) want += stuck / 20 & 1 ? 1.3f : -1.3f;
                Mob *e = NULL; float near = 60; for (int i = 0; i < NMOB; i++) if (mobs[i].state == M_FIGHT && mobs[i].sees) { const float d = hypotf(mobs[i].x - g.x, mobs[i].z - g.z); if (d < near) { near = d; e = &mobs[i]; } }
                float look = want, up = 0; if (e) { look = atan2f(e->x - g.x, -(e->z - g.z)); up = atan2f(e->y + (e->kind == CRAB ? .9f : 0) - g.y - g.eye, near); p.fire = 1; p.pulse = near < 15 && k % 90 == 0; }
                float turn = look - g.yaw; while (turn > PI) turn -= 2 * PI; while (turn < -PI) turn += 2 * PI; p.turn = clampf(turn, -.12f, .12f); p.look = clampf(up - g.pitch, -.08f, .08f);
                const float go = away < 2.6f ? 0 : 1, r = want - g.yaw - p.turn; p.movex = sinf(r) * go; p.movez = cosf(r) * go; p.run = !e; p.jump = stuck > 40;
                game_frame(&p, dt); const float went = hypotf(g.x - ox, g.z - oz); walked += went; stuck = go > 0 && went < .02f ? stuck + 1 : stuck > 0 && stuck < 60 && stuck % 20 ? stuck + 1 : 0;
                assert(isfinite(g.x + g.y + g.z + g.hp)); if (g.state == G_LOST) { lost++; g.state = G_PLAY; g.hp = 100; g.eye = 1.7f; assert(lost < 60); }
            }
        }
        assert(g.state == G_WON && g.freed == (int)land.h.nmast); for (int i = 0; i < NMOB; i++) assert(mobs[i].state == M_DEAD || mobs[i].mast >= land.h.nmast);
        printf("%s: won after %.0f s and %.0f m, %d machines, fell %d times\n", land.h.name, g.t, walked, g.kills, lost); free(b); free(from); free(queue);
    }
    return 0;
}
