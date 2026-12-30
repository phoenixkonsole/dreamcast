/* Cars thrown at the walls from everywhere on a road: none may get through, none may stop where there is nothing. wall_test TRACK.BIN ... */
#include <stdio.h>
#include <stdlib.h>
#include "../src/game.h"
static const CarNum n = { 750, 530, 3.15f, { 0, 3.5f, 2.25f, 1.78f, 1.43f, 1.17f }, 3800, 6500, 8100, 1.7f, 17, 12.5f, .15f, 2, 141, 1.3f, -1.3f, 12, 25, 2, -5000, -.7f, -.055f, -.12f, -.14f, .707f, .6f, .9f, 800, 1150, .5f, 1.2f, 65, .5f, .99f, 35, 30, .8f, 0, .5f, .97f, 1.25f, 2.1f, -2.05f, { .6f, .6f, 2 }, { .6f, .7f, -2 } };
/* looked up in all faces one by one, on purpose not the way the game does it: does the way a -> b cross a wall 60 cm above the ground? */
static int crossed(const float *a, const float *b, int seg) {
    const char *f = (const char *)track; const SegRec *segs = (const void *)(f + track->segs);
    for (int k = -1; k <= 1; k++) { const SegRec *s = &segs[(seg + k + (int)track->nseg) % (int)track->nseg]; const float *p = (const float *)(f + track->points) + 3 * s->point; const FaceRec *q = (const FaceRec *)(f + track->faces) + s->face;
        for (uint32_t i = 0; i < s->nface; i++, q++) {
            const float *A = p + 3 * q->p[0], *B = p + 3 * q->p[1], *C = p + 3 * q->p[2]; double e[3], g_[3], d[3], h[3], o[3], t[3]; for (int j = 0; j < 3; j++) { e[j] = B[j] - A[j]; g_[j] = C[j] - A[j]; d[j] = b[j] - a[j]; o[j] = a[j] - A[j]; }
            const double m[3] = { e[1] * g_[2] - e[2] * g_[1], e[2] * g_[0] - e[0] * g_[2], e[0] * g_[1] - e[1] * g_[0] }; if (m[1] * m[1] >= .2 * (m[0] * m[0] + m[1] * m[1] + m[2] * m[2])) continue;
            h[0] = d[1] * g_[2] - d[2] * g_[1]; h[1] = d[2] * g_[0] - d[0] * g_[2]; h[2] = d[0] * g_[1] - d[1] * g_[0]; const double det = e[0] * h[0] + e[1] * h[1] + e[2] * h[2]; if (fabs(det) < 1e-9) continue; const double u = (o[0] * h[0] + o[1] * h[1] + o[2] * h[2]) / det; if (u < 0 || u > 1) continue;
            t[0] = o[1] * e[2] - o[2] * e[1]; t[1] = o[2] * e[0] - o[0] * e[2]; t[2] = o[0] * e[1] - o[1] * e[0]; const double v = (d[0] * t[0] + d[1] * t[1] + d[2] * t[2]) / det, w = (g_[0] * t[0] + g_[1] * t[1] + g_[2] * t[2]) / det; if (v < 0 || u + v > 1 || w < 0 || w > 1) continue; return 1;
        } } return 0;
}
int main(int argc, char **argv) {
    int bad = 0; for (int k = 1; k < argc; k++) {
        FILE *f = fopen(argv[k], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f); void *b = aligned_alloc(32, (size + 31) & ~31L); if (fread(b, 1, size, f) != (size_t)size) return 2; fclose(f); if (track_use(b, size)) { printf("%s: not sound\n", argv[k]); return 1; }
        const CarNum *all[NCAR]; for (int i = 0; i < NCAR; i++) all[i] = &n; srand(k); int runs = 0, through = 0, met = 0, ends = 0, wild = 0;
        for (int i = 0; i < nnode; i += 1 + nnode / 220) for (int s = 0; s < 8; s++) {
            race_start(all, 1, 0, 9, 0); g.state = S_DRIVE; g.count = 0; Car *c = &cars[0]; const NodeRec *q = &node[i]; const float turn = (s & 1 ? 1 : -1) * (.15f + 1.4f * (float)(rand() & 0xffff) / 65535), at = q->left + 2 + (q->right - q->left - 4) * (float)(rand() & 0xffff) / 65535; float a[3], e[3], h;
            c->node = i; c->x = q->p[0] + q->d[1] * at; c->z = q->p[2] - q->d[0] * at; c->y = q->p[1]; if (ground(c->x, q->p[1] + 1, c->z, q->seg, &h, 0)) c->y = h; const float mid[3] = { q->p[0], c->y + .6f, q->p[2] }, here[3] = { c->x, c->y + .6f, c->z }; if (crossed(mid, here, q->seg)) continue;      /* stands behind something already */
            c->yaw = atan2f(q->d[0], q->d[1]) + turn; c->last[0] = c->x; c->last[1] = c->z; c->last[2] = c->yaw; c->vf = 12 + s * 8; runs++; int hit = 0, gone = 0;
            for (int t = 0; t < 150; t++) {
                a[0] = c->x; a[1] = c->y + .6f; a[2] = c->z; const int was = c->crash > 0; const float fast = fabsf(c->vf); Input in = { 0, 1, 0, 0, 1, 0 }; race_tick(&in); if (g.events & E_BACK) break; e[0] = c->x; e[1] = a[1]; e[2] = c->z; if (hypotf(e[0] - a[0], e[2] - a[2]) > 4) { wild++; if (getenv("WHY")) printf("  jump at node %d, wreck %d, %.1f m\n", c->node, was, hypotf(e[0] - a[0], e[2] - a[2])); }
                if (g.events & (E_SCRAPE | E_CRASH | E_WALL)) hit = 1; if (!gone && fabsf(c->y - a[1] + .6f) < 1 && crossed(a, e, node[c->node].seg)) { gone = 1; through++; if (getenv("WHY")) printf("  through at node %d, %.1f %.1f %.1f, %.0f km/h, wreck %d, height over road %.1f\n", c->node, c->x, c->y, c->z, fast * 3.6f, was, c->y - node[c->node].p[1]); }
                if (g.events & (E_SCRAPE | E_CRASH)) { int near = 0; for (int j = 0; j < 24 && !near; j++) { const float r = 3.4f, q_[3] = { c->x + sinf(j * .2618f) * r, a[1], c->z + cosf(j * .2618f) * r }, m_[3] = { c->x, a[1], c->z }; near = crossed(m_, q_, node[c->node].seg); } if (!near) { ends++; break; } }
            } met += hit;
        }
        printf("%s: %d drives at the walls, %d touched one, %d got through, %d stopped with no wall near, %d jumps\n", argv[k], runs, met, through, ends, wild); bad += through * 200 > runs || wild > 0; free(b);
    } return bad;
}
