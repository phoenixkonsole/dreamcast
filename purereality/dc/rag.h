/* A body nobody moves any more: its joints fall as points that keep their distances, and the bones follow them. Belongs to game.c.
   (c) 2026 Pascal Papara, GPL v3 */
enum { SHOULDER_L, ELBOW_L, HAND_L, HIP_L, KNEE_L, FOOT_L, SHOULDER_R, ELBOW_R, HAND_R, HIP_R, KNEE_R, FOOT_R, CROWN, JOINTS };
struct Rag { float at[JOINTS][3], was[JOINTS][3], size[30], frame[3][4], along[10][3], time, still, mid[3]; float floor[JOINTS], felt[JOINTS][3]; uint8_t part; };
static const struct { uint8_t a, b, kind; } ties[] = {      /* 0: always as long, 1: at least so much of it, so that nothing folds up */
    { SHOULDER_L, ELBOW_L, 0 }, { ELBOW_L, HAND_L, 0 }, { SHOULDER_R, ELBOW_R, 0 }, { ELBOW_R, HAND_R, 0 }, { HIP_L, KNEE_L, 0 }, { KNEE_L, FOOT_L, 0 }, { HIP_R, KNEE_R, 0 }, { KNEE_R, FOOT_R, 0 },
    { SHOULDER_L, SHOULDER_R, 0 }, { HIP_L, HIP_R, 0 }, { SHOULDER_L, HIP_L, 0 }, { SHOULDER_R, HIP_R, 0 }, { SHOULDER_L, HIP_R, 0 }, { SHOULDER_R, HIP_L, 0 }, { CROWN, SHOULDER_L, 0 }, { CROWN, SHOULDER_R, 0 },
    { CROWN, HIP_L, 1 }, { CROWN, HIP_R, 1 }, { HIP_L, FOOT_L, 1 }, { HIP_R, FOOT_R, 1 }, { SHOULDER_L, HAND_L, 1 }, { SHOULDER_R, HAND_R, 1 }, { KNEE_L, KNEE_R, 1 }, { FOOT_L, FOOT_R, 1 }, { KNEE_L, SHOULDER_L, 1 }, { KNEE_R, SHOULDER_R, 1 } };
enum { TIES = sizeof ties / sizeof *ties };
static void ragframe(const Rag *g, float (*m)[4]) {     /* where hips and shoulders point: right to left, up, and the third way */
    float x[3], y[3], z[3]; for (int k = 0; k < 3; k++) { x[k] = g->at[HIP_L][k] - g->at[HIP_R][k] + g->at[SHOULDER_L][k] - g->at[SHOULDER_R][k]; y[k] = g->at[SHOULDER_L][k] + g->at[SHOULDER_R][k] - g->at[HIP_L][k] - g->at[HIP_R][k]; }
    float l = 1 / fmaxf(sqrtf(dot3(y, y)), 1e-3f); for (int k = 0; k < 3; k++) y[k] *= l; float d = dot3(x, y); for (int k = 0; k < 3; k++) x[k] -= y[k] * d; l = 1 / fmaxf(sqrtf(dot3(x, x)), 1e-3f); for (int k = 0; k < 3; k++) x[k] *= l; cross3(z, x, y);
    for (int k = 0; k < 3; k++) { m[k][0] = x[k]; m[k][1] = y[k]; m[k][2] = z[k]; m[k][3] = (g->at[HIP_L][k] + g->at[HIP_R][k]) / 2; }
}
static Rag *ragbegin(Piece *p) {                        /* NULL: this figure has other limbs */
    const Figure *f = &scene->figure[p->figure]; for (int l = 0; l < 8; l++) if (f->limb[l].bone < 0) return NULL;
    Rag *g = get(sizeof *g); if (!g) return NULL; Mix x[4]; int n = animmix(p, x); where(p); figure_limbs(f, x, n, (const float (*)[4])p->w, g->at);
    static const float weight = 1 / 30.f; const float *v = p->a->vel; float push[3]; for (int k = 0; k < 3; k++) push[k] = v[k] * weight;
    float m[3][4], q[3][4]; ragframe(g, m); inverse(q, (const float (*)[4])m); times(g->frame, (const float (*)[4])q, (const float (*)[4])p->w);
    /* it stumbles a little, to a side that is different for each */
    float s, c; both(chance() * 360, &s, &c); for (int i = 0; i < JOINTS; i++) for (int k = 0; k < 3; k++) { float high = (g->at[i][2] - g->at[FOOT_L][2]) * .012f; g->was[i][k] = g->at[i][k] - push[k] - (k == 0 ? c : k == 1 ? s : 0) * high; g->felt[i][k] = 1e9f; }
    for (int i = 0; i < TIES; i++) { float d[3]; for (int k = 0; k < 3; k++) d[k] = g->at[ties[i].a][k] - g->at[ties[i].b][k]; g->size[i] = sqrtf(dot3(d, d)); }
    float leg = g->size[4] + g->size[5], arm = g->size[0] + g->size[1], body = g->size[10]; const float least[] = { body, body, leg * .55f, leg * .55f, arm * .5f, arm * .5f, 14, 12, body * .75f, body * .75f }; for (int i = 16; i < TIES; i++) g->size[i] = fminf(least[i - 16], g->size[i]);
    return g;
}
static void ragpush(Rag *g, const float *at, const float *v) {      /* v: how much faster, cm a second. at: where, or NULL for all of it */
    g->still = 0; int best = 0; float least = 1e30f; if (at) for (int i = 0; i < JOINTS; i++) { float d[3] = { g->at[i][0] - at[0], g->at[i][1] - at[1], g->at[i][2] - at[2] }, l = dot3(d, d); if (l < least) { least = l; best = i; } }
    for (int i = 0; i < JOINTS; i++) for (int k = 0; k < 3; k++) g->was[i][k] -= v[k] / 30 * (!at ? 1 : i == best ? 2 : .5f);
}
static void ragtick(Piece *p, float dt) {
    static const float thick_[JOINTS] = { 12, 6, 6, 13, 8, 6, 12, 6, 6, 13, 8, 6, 11 }; Rag *g = p->rag; if (g->still > .5f) return;
    g->time += dt; if (g->time > 1 / 7.f) g->time = 1 / 7.f; int moved = 0;
    while (g->time >= 1 / 30.f) {
        g->time -= 1 / 30.f; moved = 1; float most = 0;
        for (int i = 0; i < JOINTS; i++) for (int k = 0; k < 3; k++) { float v = (g->at[i][k] - g->was[i][k]) * .985f; if (v > 60) v = 60; if (v < -60) v = -60; g->was[i][k] = g->at[i][k]; g->at[i][k] += v - (k == 2 ? 980 / 900.f : 0); }
        for (int turn = 0; turn < 5; turn++) for (int i = 0; i < TIES; i++) {
            float *a = g->at[ties[i].a], *b = g->at[ties[i].b], d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, l = sqrtf(dot3(d, d)); if (l < 1e-3f || (ties[i].kind && l >= g->size[i])) continue; float k = (l - g->size[i]) / l * .5f; for (int j = 0; j < 3; j++) { a[j] += d[j] * k; b[j] -= d[j] * k; }
        }
        for (int i = 0; i < JOINTS; i++) {              /* the ground, felt again when a joint has gone further; and what stands beside it */
            float *a = g->at[i], *w = g->was[i], e = a[0] - g->felt[i][0], f = a[1] - g->felt[i][1]; if ((i & 1) == (g->part & 1) && e * e + f * f > 18 * 18) {
                Hit h; fixed_ = 1; float up[3] = { a[0], a[1], fmaxf(a[2], w[2]) + 25 }, low[3] = { a[0], a[1], a[2] - 400 }; ray(up, low, 2, 1, p->a, &h); g->floor[i] = h.hit ? h.at[2] : -1e9f; memcpy(g->felt[i], a, 12);
                float from[3] = { g->mid[0], g->mid[1], g->mid[2] }, to[3] = { a[0], a[1], fmaxf(a[2], g->mid[2] - 20) }; if (g->mid[2] != 0) { ray(from, to, 2, 1, p->a, &h); if (h.hit && fabsf(h.n[2]) < .5f) { a[0] = w[0] = h.at[0] + h.n[0] * thick_[i]; a[1] = w[1] = h.at[1] + h.n[1] * thick_[i]; g->felt[i][0] = 1e9f; } } fixed_ = 0;
            }
            float low = g->floor[i] + thick_[i]; if (a[2] < low && g->felt[i][0] < 1e8f) { a[2] = low; for (int k = 0; k < 2; k++) w[k] += (a[k] - w[k]) * .45f; if (w[2] < low) w[2] = low; }
            for (int k = 0; k < 3; k++) most = fmaxf(most, fabsf(a[k] - w[k]));
        }
        g->part++; for (int k = 0; k < 3; k++) g->mid[k] = (g->at[HIP_L][k] + g->at[HIP_R][k] + g->at[SHOULDER_L][k] + g->at[SHOULDER_R][k]) / 4; g->still = most < .9f ? g->still + 1 / 30.f : g->still > 0 ? g->still - 1 / 60.f : 0; if (g->part > 200) g->still = 1;      /* seven seconds are enough for anybody */
    }
    if (!moved) return; float m[3][4], w[3][4]; ragframe(g, m); times(w, (const float (*)[4])m, (const float (*)[4])g->frame); setworld(p, (const float (*)[4])w);
    for (int l = 0; l < 8; l++) { int i = (l & 3) == 0 ? SHOULDER_L : (l & 3) == 1 ? ELBOW_L : (l & 3) == 2 ? HIP_L : KNEE_L; if (l > 3) i += SHOULDER_R; for (int k = 0; k < 3; k++) g->along[l][k] = g->at[i + 1][k] - g->at[i][k]; float *d = g->along[l], n = 1 / fmaxf(sqrtf(dot3(d, d)), 1e-3f); for (int k = 0; k < 3; k++) d[k] *= n; }
    for (int k = 0; k < 3; k++) g->along[9][k] = g->at[CROWN][k] - (g->at[SHOULDER_L][k] + g->at[SHOULDER_R][k]) / 2; { float *d = g->along[9], n = 1 / fmaxf(sqrtf(dot3(d, d)), 1e-3f); for (int k = 0; k < 3; k++) d[k] *= n; }
}
