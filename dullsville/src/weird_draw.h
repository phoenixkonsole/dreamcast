/* How the strange things of weird.h look. Belongs to render.c, which includes it once. */
static void slab(float x0, float y0, float x1, float y1, uint32_t c);
static void text(float x, float y, const char *s, float k, uint32_t col, int align);
static void fit(float x, float y, const char *s, float k, float most, uint32_t col, int align);
static Mesh saucer, dome, nbody, njaw, nfoot, ntail[4], sbody, shead, cabinet, bones;
static const Frame plain = { { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, { 0, 0, 0 } };
static void skin(Mesh *m, const float (*s)[6], int n) {       /* a loft that is closed below: the camera is often down there */
    int a = m->nv; loft(m, s, n, 0);
    for (int i = 0; i + 1 < n; i++) mq(m, a + i * 8 + 15, a + i * 8 + 8, a + i * 8, a + i * 8 + 7, C_TRIM);
}
#define SKIN(m, a) skin(m, a, sizeof a / sizeof a[0])
static void bone(Mesh *m, const float a[3], const float b[3], float ra, float rb, int mat) {      /* six sides between two points */
    float d[3], u[3], v[3], l = 0; int n = m->nv;
    for (int k = 0; k < 3; k++) { d[k] = b[k] - a[k]; l += d[k] * d[k]; } l = 1 / sqrtf(l + 1e-6f); for (int k = 0; k < 3; k++) d[k] *= l;
    if (fabsf(d[1]) > 0.9f) { u[0] = 0; u[1] = -d[2]; u[2] = d[1]; } else { u[0] = d[2]; u[1] = 0; u[2] = -d[0]; }
    l = 1 / sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2] + 1e-6f); for (int k = 0; k < 3; k++) u[k] *= l;
    v[0] = d[1] * u[2] - d[2] * u[1]; v[1] = d[2] * u[0] - d[0] * u[2]; v[2] = d[0] * u[1] - d[1] * u[0];
    for (int e = 0; e < 2; e++) for (int k = 0; k < 6; k++) { float r = e ? rb : ra, c = r * cosf(k * PI / 3), s = r * sinf(k * PI / 3); const float *o = e ? b : a; mv(m, o[0] + u[0] * c + v[0] * s, o[1] + u[1] * c + v[1] * s, o[2] + u[2] * c + v[2] * s); }
    for (int k = 0; k < 6; k++) { int q = (k + 1) % 6; mq(m, n + k, n + q, n + 6 + q, n + 6 + k, mat); }
    mq(m, n + 6, n + 7, n + 8, n + 9, mat); mq(m, n + 6, n + 9, n + 10, n + 11, mat);
}
static void make_weird(void) {
    static const float hull[][2] = { { -1.5f, .1f }, { -1.3f, 1.8f }, { -.5f, 3.6f }, { 0, 5 }, { .45f, 4.7f }, { 1.1f, 2.4f } }, cup[][2] = { { 1, 2.3f }, { 2.2f, 2.0f }, { 3.1f, 1.1f }, { 3.4f, .1f } };
    static const uint8_t hm[] = { C_DARK, C_TRIM, C_RIM, C_PAINT, C_RIM, C_RIM }, cm[] = { C_GLASS, C_GLASS, C_GLASS, C_GLASS };
    tube(&saucer, hull, hm, 6, -1); tube(&dome, cup, cm, 4, -1); bx(&dome, -.5f, 1.1f, -.4f, .5f, 2.0f, .4f, C_STRIPE);
    static const float body[][6] = { { -11, 1.8f, 9.4f, 11, 12.2f, 1.2f }, { -7, 4.2f, 7.6f, 11.4f, 14, 2.6f }, { -2, 5, 7, 11.6f, 15, 3.2f }, { 3, 5, 7, 11.6f, 15.2f, 3.2f }, { 7.5f, 4.4f, 7.6f, 11.6f, 14.8f, 2.8f }, { 10.5f, 3.4f, 9, 12, 14.4f, 2.4f },
        { 13, 4.6f, 9.9f, 12.2f, 14.9f, 3.4f }, { 17, 4.4f, 10.3f, 11.9f, 13.8f, 3.1f }, { 20, 2.6f, 10.8f, 11.6f, 12.4f, 1.9f } };
    static const float jaw[][6] = { { 0, 3.8f, -.9f, -.3f, .1f, 3.4f }, { 5, 3.6f, -.6f, 0, .3f, 3.2f }, { 8.4f, 2.0f, .1f, .5f, .7f, 1.6f } };
    SKIN(&nbody, body); SKIN(&njaw, jaw);
    for (int s = -1; s <= 1; s += 2) {
        bx(&nbody, s * 3.3f - .9f, 13.7f, 13.6f, s * 3.3f + .9f, 15.6f, 15.4f, C_LIGHT); bx(&nbody, s * 3.3f - .45f, 14.1f, 15.3f, s * 3.3f + .45f, 15.2f, 15.6f, C_DARK);
        for (int k = 0; k < 3; k++) { float a[3] = { s * 3.4f, 12.4f + k * .7f, 11.2f - k * .3f }, b[3] = { s * (7.6f - k * .6f), 12.6f + k * 2.1f, 8.6f - k * .8f }; bone(&nbody, a, b, .65f, .3f, C_STRIPE); }
    }
    for (int k = 0; k < 5; k++) bx(&nbody, -.22f, 13.4f, -8.5f + k * 3.4f, .22f, 15.6f + 1.3f * sinf((k + 1) * .52f), -6.2f + k * 3.4f, C_STRIPE);
    for (int k = 0; k < 4; k++) {
        float w = 1.9f - k * .42f, h = 1.5f - k * .3f, w2 = w - .42f, h2 = h - .3f; float t[2][6] = { { -6.4f, w2, -h2, 0, h2, w2 * .6f }, { .4f, w, -h, 0, h, w * .6f } };
        skin(&ntail[k], t, 2); bx(&ntail[k], -.18f, h2 * .6f, -5.8f, .18f, h + 1.6f, -.6f, C_STRIPE); normals(&ntail[k]);
    }
    bx(&nfoot, -1.7f, 0, -1.7f, 1.7f, 1.2f, 1.6f, C_PAINT); for (int k = -1; k <= 1; k++) { bx(&nfoot, k * 1.25f - .5f, 0, 1.4f, k * 1.25f + .5f, .8f, 3, C_PAINT); bx(&nfoot, k * 1.25f - .3f, 0, 2.9f, k * 1.25f + .3f, .5f, 3.6f, C_RIM); }
    /* the sloth, its back to the wall */
    static const float fur[][2] = { { -7, .1f }, { -6.4f, 2.2f }, { -4.5f, 3.6f }, { -1, 4.1f }, { 3, 3.4f }, { 5, 2.0f } }, skull[][2] = { { 4.2f, .1f }, { 5, 2.0f }, { 6.4f, 2.8f }, { 8.2f, 2.7f }, { 9.4f, 1.5f } }; static const uint8_t fm[] = { C_PAINT, C_PAINT, C_PAINT, C_PAINT, C_PAINT, C_PAINT };
    tube(&sbody, fur, fm, 6, -1); tube(&shead, skull, fm, 5, -1);
    for (int i = 0; i < sbody.nv; i++) sbody.v[i].p[2] = sbody.v[i].p[2] * .75f + 2.9f;
    for (int i = 0; i < shead.nv; i++) shead.v[i].p[2] = shead.v[i].p[2] * .85f;
    disc(&shead, 6.9f, 2.15f, 2.5f, 1, C_TRIM); bx(&shead, -.45f, 6.4f, 2.4f, .45f, 7.0f, 3.1f, C_DARK); panel(&shead, -1.1f, 5.6f, 1.1f, 5.85f, 2.56f, C_DARK);
    for (int s = -1; s <= 1; s += 2) { bx(&shead, s * 1.15f - .6f, 7.0f, 2.3f, s * 1.15f + .6f, 7.9f, 2.6f, C_DARK); panel(&shead, s * 1.1f - .25f, 7.3f, s * 1.1f + .25f, 7.7f, 2.66f, C_LIGHT); }
    bx(&sbody, -.5f, 3.4f, 5.2f, .5f, 4.4f, 5.9f, C_STRIPE); bx(&sbody, -.75f, -2.2f, 5.7f, .75f, 3.5f, 6.15f, C_STRIPE); bx(&sbody, -1.9f, 3.6f, 4.4f, 1.9f, 4.5f, 5.5f, C_RIM);
    bx(&cabinet, -.8f, -1.4f, -.8f, .8f, 1.4f, .8f, C_PAINT); for (int k = 0; k < 3; k++) { panel(&cabinet, -.7f, -1.25f + k * .88f, .7f, -.5f + k * .88f, .83f, C_TRIM); panel(&cabinet, -.25f, -.85f + k * .88f, .25f, -.72f + k * .88f, .86f, C_DARK); }
    normals(&saucer); normals(&dome); normals(&nbody); normals(&njaw); normals(&nfoot); normals(&sbody); normals(&shead); normals(&cabinet);
}
static void turned(Frame *f, float x, float y, float z, float yaw, float pitch) {
    Car c = { .x = x, .y = y, .z = z, .yaw = yaw, .pitch = pitch }; car_frame(&c, f);
}
static void __attribute__((noinline)) draw_leg(const Newt *n, const Frame *f, int e, const uint32_t *pal, int ink) {
    const float *a = n->foot[e]; float hip[3], knee[3], heel[3] = { a[0], a[1] + 0.8f - n->sink, a[2] }, s = sinf(n->yaw), k = cosf(n->yaw), r = e & 1 ? 2.6f : -2.6f, l = e < 2 ? -1.6f : 1.6f; Frame q;
    place(f, r * 1.4f, 10.6f, e < 2 ? 7.0f : -7.0f, hip);
    for (int c = 0; c < 3; c++) knee[c] = (hip[c] + heel[c]) * 0.5f;
    knee[0] += k * r + s * l; knee[2] += k * l - s * r; knee[1] += 1.8f;
    bone(&bones, hip, knee, 1.9f, 1.35f, C_PAINT); bone(&bones, knee, heel, 1.4f, 1.1f, C_PAINT);
    turned(&q, a[0], a[1] - n->sink, a[2], n->yaw, a[1] > n->y + 1 ? -0.3f : 0.0f); draw_mesh(&nfoot, &q, pal, 0, ink);
}
static void draw_newt(const Newt *n, int ink) {
    uint32_t hot = n->hurt > 0 && ((int)(g.t * 14) & 1) ? 0xffff8070 : 0xff28a898;
    const uint32_t pal[NMAT] = { hot, 0, 0xff20183c, 0xffffe860, 0, 0xfff0e8d0, 0xffffa850, 0xffff4890 };
    Frame f, q; float bob = 0.5f * sinf(n->phase * 4 * PI) - n->sink; turned(&f, n->x, n->y + bob, n->z, n->yaw + 0.05f * sinf(n->phase * 2 * PI), 0);
    if (visible(n->x, n->z, 26, 420)) {
        draw_mesh(&nbody, &f, pal, 0, ink);
        float o[3]; place(&f, 0, 10.2f, 10.8f, o); turned(&q, o[0], o[1], o[2], n->yaw, -0.45f * n->jaw); draw_mesh(&njaw, &q, pal, 0, ink);
        bones.nv = bones.nq = 0;
        for (int e = 0; e < 4; e++) draw_leg(n, &f, e, pal, ink);
        normals(&bones); draw_mesh(&bones, &plain, pal, 0, ink);
        float at[3], yaw = n->yaw; place(&f, 0, 10.8f, -10, at);
        for (int e = 0; e < 4; e++) {           /* swings behind it */
            yaw += 0.22f * sinf(g.t * 1.7f - e * 0.8f); turned(&q, at[0], at[1], at[2], yaw, 0.32f - e * 0.2f); draw_mesh(&ntail[e], &q, pal, 0, ink); place(&q, 0, 0, -6, at);
        }
    }
}
static void draw_sloth(const Sloth *s, int ink) {
    if (!visible(s->x, s->z, 14, 420)) return;
    int sleepy = weird.left < 5; float yaw = atan2f(s->dx, s->dz), w = clampf(1 - s->arm / 0.8f, 0, 1), t = clampf((s->arm - 1.1f) * 1.4f, 0, 1); Frame f, h;     /* w: winds up, t: has thrown */
    const uint32_t pal[NMAT] = { 0xff907860, 0, 0xff483428, sleepy ? 0xff483428 : 0xfffff0a0, 0, 0xfff0f0f0, 0xffe8d0a0, 0xffe03048 };
    turned(&f, s->x, s->y, s->z, yaw, 0); draw_mesh(&sbody, &f, pal, 0, ink);
    float neck[3]; place(&f, 0, 0, 3.6f, neck); float look = wrap(atan2f(cars[0].x - s->x, cars[0].z - s->z) - yaw);
    turned(&h, neck[0], neck[1] + (sleepy ? -0.7f : 0.15f * sinf(g.t * 1.3f)), neck[2], yaw + clampf(look, -0.8f, 0.8f) * !sleepy, sleepy ? -0.12f : 0); draw_mesh(&shead, &h, pal, 0, ink);
    bones.nv = bones.nq = 0; float climb = 0.7f * sinf(s->t * 1.5f);
    const float joint[4][3][3] = { { { -3, 3.2f, 2.6f }, { -6, 6 + climb, 2.6f }, { -4.6f, 10.5f + climb, .5f } }, { { 3, 3.2f, 3 }, { 6.2f - t, 4.4f + 2.5f * w - 2 * t, 3 + 2.5f * t }, { 5.8f - 2 * t, 5.5f + 5.5f * w - 2 * t, 2.2f + 6 * t } },
        { { -2, -4.6f, 2.8f }, { -5.6f, -5.2f - climb, 3.6f }, { -4.8f, -9.4f - climb, .5f } }, { { 2, -4.6f, 2.8f }, { 5.6f, -5.2f + climb, 3.6f }, { 4.8f, -9.4f + climb, .5f } } };
    for (int e = 0; e < 4; e++) {
        float p[3][3]; for (int c = 0; c < 3; c++) place(&f, joint[e][c][0], joint[e][c][1], joint[e][c][2], p[c]);
        bone(&bones, p[0], p[1], 1.25f, 1, C_PAINT); bone(&bones, p[1], p[2], 1.05f, .75f, C_PAINT);
        for (int c = -1; c <= 1; c++) { float a[3], b[3]; place(&f, joint[e][2][0] + c * .5f, joint[e][2][1], joint[e][2][2], a); place(&f, joint[e][2][0] + c * .7f, joint[e][2][1] + (e < 2 ? 1.5f : -1.5f), joint[e][2][2] - .1f, b); bone(&bones, a, b, .28f, .1f, C_RIM); }
    }
    normals(&bones); draw_mesh(&bones, &plain, pal, 0, ink);
    if (w > 0 && !sleepy) { float o[3]; place(&f, 5.8f, 6.4f + 5.5f * w, 2.4f, o); turned(&h, o[0], o[1], o[2], yaw, 0.4f * w); static const uint32_t steel[NMAT] = { 0xff8890a8, 0, 0xff30304c, 0, 0, 0, 0xffa8b0c8, 0 }; draw_mesh(&cabinet, &h, steel, 0, ink); }
}
static void draw_weird_(int ink) {
    if (weird.kind == W_NEWT) draw_newt(&weird.n, ink);
    if (weird.kind == W_SLOTH) {
        static const uint32_t steel[NMAT] = { 0xff8890a8, 0, 0xff30304c, 0, 0, 0, 0xffa8b0c8, 0 }; draw_sloth(&weird.h, ink);
        for (int i = 0; i < NCABINET; i++) { const Cabinet *c = &weird.c[i]; Frame f; if (!c->on || !visible(c->x, c->z, 3, 300)) continue; turned(&f, c->x, c->y, c->z, atan2f(c->vx, c->vz), c->a); draw_mesh(&cabinet, &f, steel, 0, ink); }
    }
    if (weird.kind == W_UFO) for (int i = 0; i < NSAUCER; i++) {
        const Saucer *s = &weird.s[i]; Frame f; if (!s->on || !visible(s->x, s->z, 7, 450)) continue;
        static const uint32_t pal[NMAT] = { 0xffb060ff, 0xff60e8c0, 0xff382c60, 0xffffffff, 0, 0xffd0d8e8, 0xff8088a8, 0xff50c060 };
        Car c = { .x = s->x, .y = s->y, .z = s->z, .yaw = s->spin, .pitch = s->tilt * cosf(s->spin), .roll = s->tilt * sinf(s->spin) }; car_frame(&c, &f);
        draw_mesh(&saucer, &f, pal, 0, ink); draw_mesh(&dome, &f, pal, 0, ink);
    }
}
static void draw_weird(int ink) {               /* at night the city points its lights at them */
    if (weird.kind == W_NONE || g.nh > 1 || g.state == S_TITLE) return;
    uint32_t keep = amb; if (nt > 0) amb = mixc(amb, WHITE, 0.55f * nt);
    draw_weird_(ink); amb = keep;
}
static void weird_shadows(void) {               /* h_fx is set */
    for (int i = 0; i < (weird.kind == W_NEWT ? 1 : weird.kind == W_UFO ? NSAUCER : 0); i++) {
        const Saucer *o = &weird.s[i]; const Newt *n = &weird.n; int newt = weird.kind == W_NEWT; if (!newt && !o->on) continue;
        float x = newt ? n->x : o->x, z = newt ? n->z : o->z, s = newt ? sinf(n->yaw) : 0, k = newt ? cosf(n->yaw) : 1, l = newt ? 14 : 4.5f, w = newt ? 6 : 4.5f, y = newt ? n->y : 0; TV t[4]; if (!visible(x, z, 16, 200)) continue;
        for (int e = 0; e < 4; e++) {
            float a = e == 1 || e == 2 ? l : -l, b = e >= 2 ? w : -w, px = x + s * a + k * b, pz = z + k * a - s * b; project(px, (newt ? fmaxf(street_y(px, pz), y - 2) : ground(px, pz)) + 0.08f, pz, &t[e]);
            t[e].x *= 0.996f; t[e].y *= 0.996f; t[e].w *= 0.996f; t[e].u = e >= 2 ? 0.97f : 0.53f; t[e].v = e == 1 || e == 2 ? 0.52f : 0.98f; t[e].c = 0xffffffff;
        }
        quad(t);
    }
}
static void weird_glows(void) {                 /* h_glow is set */
    static const uint32_t ring[3] = { 0xffff50d0, 0xff50f0ff, 0xffffe050 };
    if (g.nh > 1) return;
    if (weird.kind == W_UFO) for (int i = 0; i < NSAUCER; i++) {
        const Saucer *s = &weird.s[i]; if (!s->on || !visible(s->x, s->z, 9, 450)) continue;
        for (int k = 0; k < 6; k++) { float a = s->spin * 1.4f + k * PI / 3; halo(s->x + 4.6f * sinf(a), s->y + 0.1f, s->z + 4.6f * cosf(a), 1.3f, dim(ring[k % 3], s->falls ? 0.3f : 0.9f)); }
        if (s->falls) continue;
        float y = ground(s->x, s->z), h[4] = { y, y, y, y }; pool(s->x, s->z, 0, 1, 5.5f, 5.5f, h, dim(0xff60ff90, s->beam > 0 ? 1 : 0.3f)); halo(s->x, s->y - 1.5f, s->z, 3.2f, dim(0xff80ffb0, s->beam > 0 ? 0.9f : 0.35f));
    }
    if (weird.kind == W_SLOTH) for (int i = 0; i < NCABINET; i++) {      /* here it comes down */
        const Cabinet *c = &weird.c[i]; if (!c->on || !visible(c->tx, c->tz, 6, 200)) continue;
        float f = clampf(c->t / c->T, 0, 1), y = c->ty + 0.05f, h[4] = { y, y, y, y }, r = 7 - 3 * f; pool(c->tx, c->tz, 0, 1, r, r, h, dim(0xffff3030, 0.5f + 0.5f * f)); if ((int)(c->t * 12) & 1) pool(c->tx, c->tz, 0, 1, 2.5f, 2.5f, h, 0xffffc060);
    }
    const Newt *n = &weird.n; if (weird.kind == W_NEWT && (n->charge > 0 || n->jet > 0)) halo(n->x + sinf(n->yaw) * 19, n->y + 11, n->z + cosf(n->yaw) * 19, 2 + 2 * (1.1f - n->charge), 0xff40a0ff);
}
static void weird_beams(void) {                 /* h_trans is set */
    if (weird.kind == W_UFO && g.nh < 2) for (int i = 0; i < NSAUCER; i++) {
        const Saucer *s = &weird.s[i]; if (!s->on || s->beam <= 0 || !visible(s->x, s->z, 7, 400)) continue;
        float y = ground(s->x, s->z), rx = camr[0], rz = camr[2];
        for (int e = 0; e < 3; e++) {
            float lo = 5 - e * 1.4f, hi = 1.8f - e * 0.5f, f = e == 2 ? fmodf(g.t * 0.9f, 1) : 0, a = y + (s->y - y) * f, b = e == 2 ? fminf(a + 1.5f, s->y - 1) : s->y - 1, wa = lo + (hi - lo) * f, wb = e == 2 ? wa - 0.3f : hi; if (e == 2) { wa += 1.6f; wb += 1.6f; }
            float p[4][3] = { { s->x - rx * wa, a, s->z - rz * wa }, { s->x - rx * wb, b, s->z - rz * wb }, { s->x + rx * wb, b, s->z + rz * wb }, { s->x + rx * wa, a, s->z + rz * wa } }; dq(p, 0, e == 2 ? 0x80d0ffe0 : 0x5060ff98);
        }
    }
}
static void weird_light(void) {                 /* the city gets the colour of its trouble */
    if (weird.mood < 0.02f || g.nh > 1 || g.state == S_INTRO) return;
    int k = weird.kind ? weird.kind : weird.last; if (k != W_UFO && k != W_ZOMBIE) return;
    float m = weird.mood; uint32_t a = k == W_UFO ? 0xffc8a8ff : 0xffb0e898, b = k == W_UFO ? 0xff502890 : 0xff486828, c = k == W_UFO ? 0xff50d8a0 : 0xffc8d860;
    amb = mixc(amb, mul(amb, a), 0.7f * m); for (int i = 0; i < 5; i++) bands[i] = mixc(bands[i], mixc(b, c, i / 4.0f), 0.55f * m);
}
static void weird_hud(int pass) {               /* pass 0: h_trans, 1: h_font */
    static const uint32_t hot[NWEIRD] = { 0, 0xffc080ff, 0xff40e0c0, 0xffffa850, 0xffa0f060 }; static const float len[NWEIRD] = { 1, 90, 90, 60, 80 }; int k = weird.kind; char b[24]; if (!k) return;
    if (!pass) { slab(218, 54, 422, 66, INKC); slab(221, 57, 419, 63, 0xff58506c); slab(221, 57, 221 + 198 * clampf(weird.left / len[k], 0, 1), 63, weird.left < 10 && ((int)(g.t * 4) & 1) ? 0xffff5050 : hot[k]);
        if (weird.grab > 0.1f) { slab(238, 330, 402, 344, INKC); slab(241, 333, 241 + 158 * clampf(weird.grab / 2, 0, 1), 341, 0xffff4050); } return; }
    fit(324, 28, LN(W1, k - 1), 0.8f, 208, hot[k], 1); sprintf(b, "%d/%d", weird.count, weird.goal); text(430, 46, b, 0.75f, 0xffffffff, 0);
}
