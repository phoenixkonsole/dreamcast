/* Part of render.c: the set of the beginning, see intro.c. */
static Mesh man[NMP], booth, liftbox, lamp_post;
static Chunk set[3];                            /* office, lift, car park */

static void seg(Mesh *m, const float a[3], const float b[3], float w, float d, int mat) {      /* a limb between any two points */
    const float *lo = a[1] <= b[1] ? a : b, *hi = lo == a ? b : a;
    limb(m, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], w, d, mat);
}
/* the man who has had enough: short sleeves, tie, brush cut, heavy glasses, briefcase.
   paint: shirt, glass: skin, dark: shoes, glasses, briefcase, rim: lenses, trim: trousers, stripe: tie, tail: hair */
static void make_man(Mesh *m, int pose) {
    int sit = pose == MP_BORED || pose == MP_TYPE || pose == MP_SIT || pose == MP_ASLEEP, walk = pose < 6;
    float hip = sit ? 0.52f : 0.88f, a = pose * PI / 3, amp = walk ? 0.3f : 0;
    float lean = pose == MP_ASLEEP ? 0.4f : pose == MP_BORED ? 0.16f : pose == MP_TYPE ? 0.1f : pose == MP_STRIKE ? 0.18f : pose == MP_RAGE ? -0.05f : 0.02f;
    float sh = hip + (pose == MP_ASLEEP ? 0.36f : 0.47f);
    for (int s = -1; s <= 1; s += 2) {
        float q = walk ? sinf(a) * s : 0, x = 0.11f * s, fx = pose == MP_STRIKE || pose == MP_RAGE ? 0.17f * s : x, fz = q * amp, fy = 0.1f + 0.12f * (walk ? fmaxf(0, cosf(a) * s) : 0);
        if (sit) {
            float knee[3] = { x * 1.2f, 0.52f, 0.44f }, foot[3] = { x * 1.2f, 0.1f, 0.4f }, hp[3] = { x, 0.5f, -0.05f };
            seg(m, foot, knee, 0.075f, 0.08f, C_TRIM); seg(m, hp, knee, 0.085f, 0.085f, C_TRIM); fx = foot[0]; fz = foot[2]; fy = 0.1f;
        } else limb(m, fx, fy, fz, x, hip, 0, 0.085f, 0.09f, C_TRIM);
        bx(m, fx - 0.075f, fy - 0.1f, fz - 0.1f, fx + 0.075f, fy + 0.03f, fz + 0.19f, C_DARK);
        float S0[3] = { 0.25f * s, sh, lean }, E[3] = { 0.31f * s, hip + 0.22f, lean - q * amp * 0.4f - 0.02f }, H[3] = { 0.33f * s, hip - 0.05f, lean + 0.04f - q * amp * 0.9f };
#define ARM(ex, ey, ez, hx, hy, hz) do { E[0] = ex; E[1] = ey; E[2] = ez; H[0] = hx; H[1] = hy; H[2] = hz; } while (0)
        if (pose == MP_BORED) { if (s > 0) ARM(0.27f, 0.78f, 0.45f, 0.19f, 1.13f, 0.33f); else ARM(-0.34f, 0.79f, 0.32f, -0.16f, 0.8f, 0.58f); }
        if (pose == MP_TYPE) ARM(0.33f * s, 0.78f, 0.24f, 0.12f * s, 0.81f, 0.55f);
        if (pose == MP_SIT) ARM(0.33f * s, 0.76f, 0.16f, 0.24f * s, 0.8f, 0.5f);
        if (pose == MP_ASLEEP) ARM(0.4f * s, 0.8f, 0.45f, 0.06f * s, 0.8f, 0.72f);
        if (pose == MP_RAGE) ARM(0.42f * s, 1.58f, 0.06f, 0.4f * s, 1.92f, 0.12f);
        if (s > 0 && pose == MP_SWING) ARM(0.42f, 1.55f, -0.12f, 0.32f, 1.88f, -0.2f);
        if (s > 0 && pose == MP_STRIKE) ARM(0.34f, 1.3f, 0.36f, 0.24f, 1.2f, 0.68f);
        float M[3] = { S0[0] * 0.35f + E[0] * 0.65f, S0[1] * 0.35f + E[1] * 0.65f, S0[2] * 0.35f + E[2] * 0.65f };
        seg(m, M, E, 0.047f, 0.047f, C_GLASS); seg(m, E, H, 0.045f, 0.045f, C_GLASS); seg(m, S0, M, 0.068f, 0.072f, C_PAINT);
        bx(m, H[0] - 0.055f, H[1] - 0.06f, H[2] - 0.055f, H[0] + 0.055f, H[1] + 0.055f, H[2] + 0.055f, C_GLASS);
        if (s > 0 && !sit && pose != MP_RAGE) {
            float up = pose == MP_SWING ? 0.04f : -0.42f, z = pose == MP_STRIKE ? 0.1f : 0, y = pose == MP_STRIKE ? -0.2f : up;
            bx(m, H[0] - 0.055f, H[1] + y, H[2] + z - 0.24f, H[0] + 0.055f, H[1] + y + 0.34f, H[2] + z + 0.24f, C_DARK);
        }
    }
    limb(m, 0, hip - 0.04f, 0, 0, sh + 0.08f, lean, 0.215f, 0.13f, C_PAINT);
    if (pose != MP_ASLEEP) {
        float z0 = lean * 0.25f + 0.14f, z1 = lean + 0.155f; int v = m->nv;                          /* the tie follows the chest */
        mv(m, 0.045f, hip + 0.1f, z0); mv(m, 0.028f, sh + 0.06f, z1); mv(m, -0.028f, sh + 0.06f, z1); mv(m, -0.045f, hip + 0.1f, z0); mq(m, v, v + 1, v + 2, v + 3, C_STRIPE);
    }
    float x = pose == MP_BORED ? 0.05f : 0, y = sh + (pose == MP_ASLEEP ? 0.02f : pose == MP_BORED ? 0.05f : 0.1f), z = lean + (pose == MP_ASLEEP ? 0.18f : 0.03f), b = 0.155f;
    limb(m, 0, sh, lean, x, y + 0.04f, z, 0.07f, 0.07f, C_GLASS);
    bx(m, x - b, y, z - b, x + b, y + 0.36f, z + b, C_GLASS);
    bx(m, x - b - 0.008f, y + 0.32f, z - b - 0.012f, x + b + 0.008f, y + 0.42f, z + b * 0.9f, C_TAIL);                /* a flat brush */
    bx(m, x - b - 0.006f, y + 0.17f, z - b - 0.012f, x + b + 0.006f, y + 0.33f, z - b * 0.25f, C_TAIL);
    if (pose == MP_ASLEEP) { normals(m); return; }
    float f = z + b + 0.012f;
    panel(m, x - 0.145f, y + 0.165f, x + 0.145f, y + 0.262f, f, C_DARK);                                              /* glasses, eyes, mouth */
    for (int s = -1; s <= 1; s += 2) {
        panel(m, x + s * 0.075f - 0.052f, y + 0.18f, x + s * 0.075f + 0.052f, y + 0.247f, f + 0.006f, C_RIM);
        float low = pose == MP_BORED ? 0.012f : 0;
        panel(m, x + s * 0.075f - 0.018f, y + 0.19f - low * 0.5f, x + s * 0.075f + 0.018f, y + 0.232f - low, f + 0.011f, C_DARK);
    }
    int loud = pose == MP_RAGE || pose == MP_SWING || pose == MP_STRIKE;
    panel(m, x - 0.05f, y + (loud ? 0.045f : 0.075f), x + 0.05f, y + (loud ? 0.115f : 0.092f), f, C_DARK);
    bx(m, x - 0.022f, y + 0.12f, z + b, x + 0.022f, y + 0.19f, z + b + 0.045f, C_GLASS);
    normals(m);
}
static void facing_south(Mesh *m, float x0, float y0, float x1, float y1, float z, int mat) {
    int a = m->nv; mv(m, x0, y0, z); mv(m, x0, y1, z); mv(m, x1, y1, z); mv(m, x1, y0, z); mq(m, a, a + 1, a + 2, a + 3, mat);
}
static void flat4(float x0, float z0, float x1, float z1, float y, uint32_t c) {          /* a plain floor: the light end of the ramp */
    float p[4][3] = { { x0, y, z0 }, { x0, y, z1 }, { x1, y, z1 }, { x1, y, z0 } }, uv[4][2] = { { .9f, .5f }, { .9f, .5f }, { .9f, .5f }, { .9f, .5f } };
    add(T_RAMP, p, uv, c);
}
static void ceil4(float x0, float z0, float x1, float z1, float y, uint32_t c) {
    float p[4][3] = { { x0, y, z0 }, { x1, y, z0 }, { x1, y, z1 }, { x0, y, z1 } }, uv[4][2] = { { .9f, .5f }, { .9f, .5f }, { .9f, .5f }, { .9f, .5f } };
    add(T_RAMP, p, uv, c);
}
static void upright(int tex, float ax, float az, float bx_, float bz, float y0, float y1, float u0, float v0, float u1, float v1, uint32_t c) {      /* seen from both sides */
    float p[4][3] = { { ax, y0, az }, { ax, y1, az }, { bx_, y1, bz }, { bx_, y0, bz } }, uv[4][2] = { { u0, v1 }, { u0, v0 }, { u1, v0 }, { u1, v1 } }, q[4][3], w[4][2];
    for (int i = 0; i < 4; i++) { memcpy(q[i], p[3 - i], 12); memcpy(w[i], uv[3 - i], 8); }
    add(tex, p, uv, c); add(tex, q, w, c);
}
#define PLAIN .9f, .5f, .9f, .5f
#define ROOMX 11.0f
#define ROOMZ0 -6.6f
#define ROOMZ1 14.5f
static void make_intro(void) {
    for (int k = 0; k < NMP; k++) make_man(&man[k], k);
    Mesh *m = &booth;                           /* paint: partition, light: screen, dark: chair, rim: machine and paper, trim: desk, stripe: cup */
    bx(m, -1.3f, 0, 1.24f, 1.3f, 1.35f, 1.3f, C_PAINT); bx(m, -1.33f, 0, -0.9f, -1.27f, 1.35f, 1.24f, C_PAINT);
    bx(m, -1.15f, 0.68f, 0.36f, 1.15f, 0.73f, 1.2f, C_TRIM); bx(m, -1.1f, 0, 0.45f, -1.02f, 0.68f, 1.15f, C_TRIM); bx(m, 1.02f, 0, 0.45f, 1.1f, 0.68f, 1.15f, C_TRIM);
    bx(m, -0.25f, 0.82f, 0.78f, 0.25f, 1.2f, 1.16f, C_RIM); bx(m, -0.15f, 0.73f, 0.86f, 0.15f, 0.82f, 1.08f, C_RIM); facing_south(m, -0.2f, 0.87f, 0.2f, 1.15f, 0.768f, C_LIGHT);
    bx(m, -0.22f, 0.73f, 0.5f, 0.22f, 0.76f, 0.66f, C_RIM); bx(m, 0.5f, 0.73f, 0.6f, 0.6f, 0.85f, 0.7f, C_STRIPE); bx(m, -0.92f, 0.73f, 0.55f, -0.58f, 0.98f, 1.0f, C_RIM); bx(m, 0.72f, 0.73f, 0.7f, 1.02f, 0.86f, 1.1f, C_RIM);
    bx(m, -0.25f, 0.4f, -0.25f, 0.25f, 0.46f, 0.25f, C_DARK); bx(m, -0.24f, 0.56f, -0.36f, 0.24f, 0.98f, -0.3f, C_DARK); bx(m, -0.04f, 0.05f, -0.04f, 0.04f, 0.4f, 0.04f, C_DARK); bx(m, -0.22f, 0, -0.05f, 0.22f, 0.06f, 0.05f, C_DARK);
    facing_south(m, 0.55f, 0.98f, 0.72f, 1.15f, 1.23f, C_STRIPE);
    normals(m);
    m = &liftbox;                               /* hand rail and buttons */
    bx(m, -1.1f, 0.95f, 1.08f, 1.1f, 1.02f, 1.15f, C_RIM); bx(m, -1.15f, 0.95f, -0.9f, -1.08f, 1.02f, 1.1f, C_RIM); bx(m, 1.08f, 0.95f, -0.9f, 1.15f, 1.02f, 1.1f, C_RIM);
    bx(m, 1.14f, 1.1f, -0.75f, 1.19f, 1.6f, -0.45f, C_DARK); normals(m);
    m = &lamp_post; bx(m, -0.07f, 0, -0.07f, 0.07f, 5.2f, 0.07f, C_DARK); bx(m, -0.12f, 5.1f, -1.3f, 0.12f, 5.25f, 0.1f, C_DARK); bx(m, -0.16f, 5.02f, -1.35f, 0.16f, 5.12f, -0.7f, C_LIGHT); normals(m);

    /* the office: carpet, ceiling with lights, walls with windows, posters and a clock */
    nbuild = 0;
    for (int i = 0; i < 6; i++) for (int j = 0; j < 6; j++) {
        float x0 = -ROOMX + i * ROOMX / 3, x1 = x0 + ROOMX / 3, z0 = ROOMZ0 + j * (ROOMZ1 - ROOMZ0) / 6, z1 = z0 + (ROOMZ1 - ROOMZ0) / 6, xm = (x0 + x1) / 2, zm = (z0 + z1) / 2;
        flat4(x0, z0, x1, z1, 0, (i + j) & 1 ? 0xff8c94a4 : 0xff949cac);
        ceil4(x0, z0, x1, z1, 3, (i + j) & 1 ? 0xffb8b4b0 : 0xffc0bcb6); ceil4(xm - 0.9f, zm - 0.35f, xm + 0.9f, zm + 0.35f, 2.97f, 0xffffffff);
    }
    for (int s = 0; s < 2; s++) {
        upright(T_RAMP, -ROOMX, s ? ROOMZ1 : ROOMZ0, ROOMX, s ? ROOMZ1 : ROOMZ0, 0, 3, PLAIN, s ? 0xffd8ceb4 : 0xffcfc4aa);
        upright(T_RAMP, s ? ROOMX : -ROOMX, ROOMZ0, s ? ROOMX : -ROOMX, ROOMZ1, 0, 3, PLAIN, s ? 0xffc8bca4 : 0xffbeb29c);
        upright(T_RAMP, -ROOMX, s ? ROOMZ1 - .02f : ROOMZ0 + .02f, ROOMX, s ? ROOMZ1 - .02f : ROOMZ0 + .02f, 0, .14f, PLAIN, 0xff6c6478);
    }
    for (int k = 0; k < 4; k++) upright(T_INTRO, -9.5f + k * 5.2f, ROOMZ1 - .04f, -6.3f + k * 5.2f, ROOMZ1 - .04f, 1.1f, 2.6f, 0, .75f, .5f, 1, 0xffffffff);
    for (int k = 0; k < 3; k++) upright(T_INTRO, 1.6f + k * 3.4f, ROOMZ0 + .04f, .2f + k * 3.4f, ROOMZ0 + .04f, 1.15f, 2.55f, 0, 0, .5f, .5f, 0xffffffff);
    upright(T_INTRO, -.75f, ROOMZ0 + .05f, -1.95f, ROOMZ0 + .05f, 1.55f, 2.75f, .5f, 0, 1, .5f, 0xffffffff);
    upright(T_SHED, ROOMX - .03f, -2.9f, ROOMX - .03f, -.7f, 0, 2.4f, 0, 0, .25f, 1, 0xffb8c0d0);                      /* the lift */
    finish_chunk(&set[0], 0, 0, 30);
    /* the lift */
    flat4(38.8f, -1.6f, 41.2f, 1.2f, 0, 0xff706880); ceil4(38.8f, -1.6f, 41.2f, 1.2f, 2.5f, 0xfffff4e0);
    upright(T_RAMP, 38.8f, 1.2f, 41.2f, 1.2f, 0, 2.5f, PLAIN, 0xffc89868); upright(T_RAMP, 38.8f, -1.6f, 38.8f, 1.2f, 0, 2.5f, PLAIN, 0xffa87c58); upright(T_RAMP, 41.2f, -1.6f, 41.2f, 1.2f, 0, 2.5f, PLAIN, 0xffb48660);
    for (int k = 0; k < 4; k++) upright(T_RAMP, 38.85f + k * .6f, 1.18f, 39.35f + k * .6f, 1.18f, .1f, 2.4f, PLAIN, 0xffd8a878);
    finish_chunk(&set[1], 40, 0, 10);
    /* the car park: asphalt, bays, the office tower behind, a hedge of other towers */
    for (int i = 0; i < 8; i++) for (int j = 0; j < 6; j++) flat4(LOTX - 80 + i * 20, -100 + j * 20, LOTX - 60 + i * 20, -80 + j * 20, 0, 0xff646880);
    flat4(LOTX - 22, 8.9f, LOTX + 22, 12, 0.02f, 0xffd8d0c4); upright(T_RAMP, LOTX - 22, 8.9f, LOTX + 22, 8.9f, 0, .16f, PLAIN, 0xffb8b0a8);
    for (int k = -3; k <= 4; k++) if (k != -1) flat4(lotcar_x(k) - 1.76f, 2.9f, lotcar_x(k) - 1.64f, 8.8f, 0.06f, 0xfff4f0e8);
    for (int k = 0; k < 4; k++) flat4(lotcar_x(k) - 1.6f, 2.95f, lotcar_x(k) + 1.6f, 8.8f, 0.03f, 0xff74688c);                   /* a carpet for the board */
    for (int k = 0; k < 7; k++) flat4(LOTX - 40 + k * 14, -9.1f, LOTX - 33 + k * 14, -8.9f, 0.04f, 0xffffd020);
    Box t = { LOTX - 22, 12, LOTX + 22, 30, 0, 52, B_OFFICE, 0, 0xfff0e4d0 };
    for (int s = 0; s < 4; s++) { wall(T_SHOP, &t, s, 0, 5, 32, 0, 0xffffffff, 0); wall(T_OFFICE, &t, s, 5, 52, 16, 16, t.tint, 0); wall(T_INK, &t, s, 0, 52.3f, 0, 0, INKC, .3f); }
    for (int k = 0; k < 6; k++) {
        static const short at[6][5] = { { 20, 20, 24, 40, 44 }, { 56, 40, 74, 58, 62 }, { 126, 18, 146, 36, 38 }, { 152, 34, 172, 54, 58 }, { 28, -140, 60, -122, 40 }, { 110, -146, 150, -124, 56 } };
        Box b = { at[k][0], at[k][1], at[k][2] + (k ? 0 : 20), at[k][3], 0, at[k][4], 0, 0, k & 1 ? 0xffb0d0e8 : 0xffe0b8a0 };
        for (int s = 0; s < 4; s++) { wall(k & 1 ? T_GLASS : T_BRICK, &b, s, 0, b.y1, 16, 16, b.tint, 0); wall(T_INK, &b, s, 0, b.y1 + .4f, 0, 0, INKC, .4f); }
    }
    for (int k = -2; k < 4; k++) if (k != -1) { float x = lotcar_x(k); int st = k < 0; upright(T_INTRO, x - .85f, 9.3f, x + .85f, 9.3f, 1.35f, 2.2f, st ? .5f : 0, .5f, st ? 1 : .5f, .75f, 0xffffffff); upright(T_RAMP, x - .05f, 9.32f, x + .05f, 9.32f, 0, 1.35f, PLAIN, INKC); }
    finish_chunk(&set[2], LOTX, 0, 150);
}
static void draw_set(const Chunk *c) {
    for (int t = 0; t <= NTEX; t++) {
        const Quad *q = c->q + c->start[t], *e = c->q + c->start[t + 1];
        if (q == e) continue;
        head(t == T_INK ? &h_ink : &h_tex[t]);
        for (; q < e; q++) dqc(q);
    }
}
static void one(const Mesh *m, float x, float y, float z, float yaw, const uint32_t *pal, int ink) {
    Car c = { .x = x, .y = y, .z = z, .yaw = yaw }; Frame f; car_frame(&c, &f); draw_mesh(m, &f, pal, 0, ink);
}
static Car lotcar(int k) {
    const Intro *q = &intro; int own = q->scene >= IN_STEAL && k == q->pick;
    Car c = { .x = lotcar_x(k), .z = 6 + (own ? q->carz : 0), .yaw = PI, .color = lotcar_color(k), .stripe = k == (cars[0].model & 3) ? cars[0].stripe : 0, .kind = K_RIVAL, .model = k, .wheel = own ? -q->carz / 0.34f : 0, .ground = 1 };
    if (k < 0) { c.color = 0xffb8a47c; c.model = M_OFFICE; c.kind = K_TRAFFIC; c.damage = 0.5f; c.roll = -0.045f; c.pitch = 0.02f; c.yaw = PI - 0.05f; }
    if (own && q->carv > 0) c.pitch = 0.05f * clampf(1.5f - q->carv * 0.08f, 0, 1);
    return c;
}
#define SCREEN(on) ((on) ? 0xff80e8d0 : 0xff506878)
static void draw_actors(int ink) {
    static const uint32_t him[NMAT] = { 0xfffcfcff, 0xfff0c49c, 0xff2c2834, 0, 0xff8a6a48, 0xffe8f4ff, 0xff4c4a60, 0xff303c70 };
    static const uint32_t shirt[5] = { 0xffd8d4c4, 0xffb8c4d0, 0xffc8b8a8, 0xffb0b8a8, 0xffd0c0c8 }, skin[4] = { 0xfff0c8a0, 0xffd8a078, 0xffa87050, 0xff7c5040 }, hair[4] = { 0xff402c30, 0xff785038, 0xffc8a058, 0xff282838 };
    const Intro *q = &intro;
    if (!q->hidden) { uint32_t p[NMAT]; memcpy(p, him, sizeof p); if (ink) p[C_TAIL] = 0; one(&man[q->pose], q->x, q->scene == IN_LIFT ? 0.004f * sinf(intro.clock * 30) : 0, q->z, q->yaw, p, ink); }
    if (q->scene <= IN_LEAVE) {
        for (int i = -3; i <= 3; i++) for (int j = -1; j <= 3; j++) {
            float x = i * 2.6f, z = j * 4.0f, d = hypotf(x - g.cam[0], z - g.cam[2]); int h = (i * 7 + j * 13 + 60) % 17, me = !i && !j;
            if (!visible(x, z, 1.9f, 60) || (ink && d > 9) || z < ROOMZ0 + 1.2f || (ink && me && q->scene == IN_DESK)) continue;      /* so close, the outline of the screen would hide him */
            uint32_t p[NMAT] = { 0xffb4ac98, 0, 0xff4c4860, SCREEN(!((int)(intro.clock * 2 + h) % 7 == 0)), 0, 0xffe8e0c8, 0xffc8a478, h & 1 ? 0xffe85038 : 0xffffd848 };
            one(&booth, x, 0, z, 0, p, ink);
            if (me || h % 5 == 4) continue;
            int pose = h % 6 == 2 ? MP_ASLEEP : ((int)(intro.clock * 1.7f + h * 0.7f) % 3) ? MP_TYPE : MP_BORED;
            uint32_t w[NMAT] = { shirt[h % 5], skin[h % 4], 0xff38343f, 0, hair[(h + 1) % 4], 0xfff0f0f0, 0xff605c70, 0xff807888 };
            one(&man[pose], x, 0, z, 0, w, ink);
        }
        return;
    }
    if (q->scene == IN_LIFT) {
        static const uint32_t rail[NMAT] = { 0, 0, 0xff484460, 0, 0, 0xffd8d8e0, 0, 0 };
        uint32_t gp[NMAT] = { 0xffa878b8, 0xfff0c8a0, 0xff38343f, 0, 0, 0xffe8e8f4, 0xff705090, 0xffe85038 };
        one(&liftbox, 40, 0, 0, 0, rail, ink); one(&folk[N_GRANNY][0], 39.45f, 0, 0.25f, PI + 0.12f * sinf(intro.clock * 0.8f), gp, ink);
        return;
    }
    static const uint32_t post[NMAT] = { 0, 0, 0xff484460, 0xfffff4c0, 0, 0, 0, 0 };
    one(&lamp_post, lotcar_x(-1), 0, 9.6f, 0, post, ink); one(&lamp_post, lotcar_x(4), 0, 9.6f, 0, post, ink);
    for (int k = -2; k < 4; k++) if (k != -1) { Car c = lotcar(k); if (visible(c.x, c.z, 4, 200)) draw_car(&c, ink); }
}
static void blob(float x, float z, float hw, float hl) {
    TV t[4];
    for (int e = 0; e < 4; e++) {
        project(x + (e >= 2 ? hw : -hw), 0.07f, z + (e == 1 || e == 2 ? hl : -hl), &t[e]); t[e].x *= 0.997f; t[e].y *= 0.997f; t[e].w *= 0.997f;
        t[e].u = e >= 2 ? 0.97f : 0.53f; t[e].v = e == 1 || e == 2 ? 0.52f : 0.98f; t[e].c = 0xffffffff;
    }
    quad(t);
}
static void caption(const char *s, float y, float k, uint32_t c) { float w = textw(s, 1); if (w * k > 540) k = 540 / w; text(320, y, s, k, c, 1); }
static void intro_text(void) {
    const Intro *q = &intro; char b[16]; hz = 10;
    int lift = q->scene == IN_LIFT, mail = q->scene == IN_DESK && q->t > 1.6f, story = q->scene < IN_PICK, logo = q->scene == IN_DRIVE && q->t > 1.3f;
    int floor_ = 9 - (int)clampf((q->t - 0.9f) * 1.9f, 0, 9);
    head(&h_trans);
    if (lift) {
        float w = 320 * (1 - q->door);
        if (w > 1) { hz += .01f; rect(0, 0, w, 480, hz, 0xffa8b0c0); rect(640 - w, 0, 640, 480, hz, 0xff98a0b4); hz += .01f; rect(w - 5, 0, w, 480, hz, INKC); rect(640 - w, 0, 645 - w, 480, hz, INKC); }
        hz += .01f; rect(262, 34, 378, 92, hz, INKC); hz += .01f; rect(267, 39, 373, 87, hz, 0xff38303c); arrow(294, 63, PI, 13, ((int)(q->t * 3) & 1) ? 0xffff7038 : 0xff803820);
    }
    if (mail) { float in = clampf((q->t - 1.6f) * 6, 0, 1); hz += .01f; rect(316, 60 + 196 + 260 * (1 - in), 610, 138 + 196 + 260 * (1 - in), hz, INKC); hz += .01f; rect(320, 64 + 196 + 260 * (1 - in), 606, 134 + 196 + 260 * (1 - in), hz, 0xffe8e0c8); hz += .01f; rect(320, 64 + 196 + 260 * (1 - in), 606, 94 + 196 + 260 * (1 - in), hz, 0xff3c5ca8); }
    if (story || q->scene == IN_STEAL) slab(40, 392, 592, 432, 0xe01a1628);
    if (q->scene == IN_PICK) { slab(150, 366, 482, 436, 0xe01a1628); arrow(176, 389, -PI / 2, 12, 0xffffd020); arrow(464, 389, PI / 2, 12, 0xffffd020); }
    head(&h_font);
    if (lift) { sprintf(b, floor_ ? "%d" : "P", floor_); text(338, 42, b, 1.35f, 0xffff7038, 1); }
    if (mail) { float in = clampf((q->t - 1.6f) * 6, 0, 1), y = 196 + 260 * (1 - in), w = textw(L(MAILSUB), 1); text(330, 66 + y, L(MAIL), 0.66f, 0xffffffff, 0); text(330, 101 + y, L(MAILSUB), fminf(0.7f, 262 / w), 0xffffffff, 0); }
    if (story) { caption(LN(IN0, q->scene), 398, 0.88f, 0xffffffff); text(604, 30, L(SKIP), 0.6f, 0xffffffff, 2); }
    if (q->scene == IN_STEAL) caption(L(IN8), 398, 0.88f, 0xffffffff);
    if (q->scene == IN_PICK) { caption(L(IN7), 46, 1.25f, 0xffffffff); text(320, 372, LN(CAR0, q->pick), 1.05f, 0xffffd020, 1); text(320, 408, L(BORROW), 0.68f, 0xffffffff, 1); }
    if (logo) { float in = clampf((q->t - 1.3f) * 5, 0, 1), k = 2.5f + 2 * (1 - in); text(320 - 26, 120, "DULLSVILLE", k, 0xffffe0a8, 1); text(320 + 40, 186, "DRIFT", k, 0xffff9838, 1); }
}
static void intro_scene(void) {
    const Intro *q = &intro; int lot = q->scene >= IN_WRECK, room = lot ? 2 : q->scene == IN_LIFT;
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    if (lot) sky();
    mat_load(&view); draw_set(&set[room]);
    head(&h_car); draw_actors(0);
    head(&h_ink); draw_actors(1);
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY);
    mat_load(&view); head(&h_fx);
    if (!q->hidden) blob(q->x, q->z, 0.42f, 0.42f);
    if (q->scene == IN_LIFT) blob(39.45f, 0.25f, 0.42f, 0.42f);
    if (lot) for (int k = -2; k < 4; k++) if (k != -1) { Car c = lotcar(k); blob(c.x, c.z, 1.2f, 2.45f); }
    if (q->alarm && ((int)(intro.clock * 5) & 1)) for (int s = -1; s <= 1; s += 2) board(lotcar_x(q->pick) + s * 0.7f, 0.1f, 6 + q->carz - 2.3f, 0.45f, 0.9f, 0.51f, 0.01f, 0.99f, 0.49f, 0xffffb030);
    if (q->scene == IN_DRIVE && q->carv > 0) for (int s = -1; s <= 1; s += 2) board(lotcar_x(q->pick) + s * 0.48f, 0.15f, 6 + q->carz + 2.6f, 0.35f, 0.7f, 0.51f, 0.01f, 0.99f, 0.49f, 0xff60c0ff);
    particles(); intro_text();
    pvr_list_finish();
    pvr_scene_finish();
}
