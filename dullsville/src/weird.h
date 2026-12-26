/* Strange things that happen in Dullsville, during the free ride: saucers that take people along, a newt as high as a
   house, a sloth that throws filing cabinets, and an outbreak of zombies. Belongs to game.c, which includes it once. */
Weird weird;
enum { FIRSTWAIT = 45 };

static void shake_all(float x, float z, float power, float range) {
    float d = hdist(x, z); if (d < range) g.shake = fmaxf(g.shake, power * (1 - d / range));
}
static void puffs(float x, float y, float z, int n, float r, uint32_t c) {
    for (int i = 0; i < n; i++) { float a = frnd() * 2 * PI, s = frnd() * r; part(P_SMOKE, x + sinf(a) * s, y + frnd(), z + cosf(a) * s, sinf(a) * 3, 1 + frnd() * 2, cosf(a) * 3, 0.7f + frnd() * 0.6f, 0.7f, c); }
}
static void blast(float x, float y, float z) {
    burst(x, y, z, 0, 0, 34); puffs(x, y, z, 8, 3, 0xff585068);
    for (int i = 0; i < 9; i++) part(P_FLAME, x + (frnd() - 0.5f) * 5, y + frnd() * 2, z + (frnd() - 0.5f) * 5, 0, 3 + frnd() * 4, 0, 0.5f + frnd() * 0.5f, 1.6f, 0xffffffff);
}
/* everything on wheels around a point; returns 1 if it was the player */
static int smash(float x, float y, float z, float r, float power) {
    int me = 0;
    for (Car *c = cars; c < cars + NCAR; c++) if (c->kind && c->wreck <= 0 && fabsf(c->y - y) < 4 && hypotf(c->x - x, c->z - z) < r + half[c->model] * 0.5f) { me |= c == cars && c->safe <= 0; wreck(c, power); }
    return me;
}
static void weird_end(int won) {
    int k = weird.kind; Car *p = &cars[0]; char t[64]; if (!k) return;
    snprintf(t, sizeof t, won ? L(WPOINTS) : LN(WLOST1, k - 1), k == W_UFO ? weird.taken : weird.count);
    say(won ? LN(WWON1, k - 1) : L(WOVER), t); g.msgt = g.subt = 4;
    if (won) { g.score += 3000; p->boost = 100; } g.events |= won ? E_WIN : E_LOSE;
    for (Ped *q = peds; q < peds + NPED; q++) {
        if (q->state == PD_BEAM) q->state = PD_DROP;
        if (q->state == PD_ZOMBIE) { puffs(q->x, q->y + 0.6f, q->z, 3, 0.4f, 0xffb0ff90); q->state = PD_OFF; }
    }
    weird.kind = W_NONE; weird.wait = 40 + frnd() * 30; g.dirty = 1;
}

/* ------------------------------------------------------------ saucers */
static void saucer_new(Saucer *s) {
    float a = frnd() * 2 * PI; memset(s, 0, sizeof *s); s->ped = -1; s->on = 1;
    s->x = clampf(cars[0].x + sinf(a) * 110, 0, WORLD); s->z = clampf(cars[0].z + cosf(a) * 110, 0, WORLD); s->y = 120;
}
static float roof(float x, float z) { float h = -99; for (int k = 0; k < 5; k++) h = fmaxf(h, ground(x + (k == 1 ? 5 : k == 2 ? -5 : 0), z + (k == 3 ? 5 : k == 4 ? -5 : 0))); return h; }
static void saucer_step(Saucer *s) {
    Car *p = &cars[0]; float tx = p->x + 26 * sinf(p->yaw) * (s == weird.s ? 1 : -1), tz = p->z + 26 * cosf(p->yaw);
    s->t += DT; s->spin += 2.2f * DT;
    if (s->falls) {
        s->vy -= 12 * DT; s->x += s->vx * DT; s->z += s->vz * DT; s->y += s->vy * DT; s->tilt += 1.3f * DT; s->spin += 8 * DT;
        if ((rnd() & 1) == 0) part(P_SMOKE, s->x, s->y, s->z, 0, 1, 0, 0.9f, 1.2f, 0xff605870);
        float h = ground(s->x, s->z);
        if (s->y < h + 0.6f) { blast(s->x, h + 0.5f, s->z); noise(E_WRECK, s->x, s->z); shake_all(s->x, s->z, 0.9f, 80); s->on = 0; s->t = 0; if (hypotf(p->x - s->x, p->z - s->z) > 9) smash(s->x, h, s->z, 6, 30); }
        return;
    }
    Ped *q = s->ped >= 0 ? &peds[s->ped] : NULL;
    if (q && !(q->state == PD_WALK || q->state == PD_CROSS || (q->state == PD_BEAM && s->beam > 0))) { q = NULL; s->ped = -1; s->beam = 0; }
    if (!q && s->t > 1) {                       /* who looks bored? */
        float best = 130; s->t = 0;
        for (int i = 0; i < NPED; i++) {
            const Ped *o = &peds[i]; int had = o->state != PD_WALK || o->kind == N_GRANNY || hypotf(o->x - p->x, o->z - p->z) > 120;
            for (int k = 0; k < NSAUCER; k++) had |= weird.s[k].on && weird.s[k].ped == i;
            float d = hypotf(o->x - s->x, o->z - s->z) * 0.5f + hypotf(o->x - p->x, o->z - p->z); if (!had && d < best) { best = d; s->ped = i; }
        }
        return;
    }
    if (q) {                                    /* hangs over the kerb, where cars can get at the beam */
        float ax = roundf(q->x / CELL) * CELL, az = roundf(q->z / CELL) * CELL, ox = q->x - ax, oz = q->z - az; tx = q->x; tz = q->z;
        if (q->state != PD_BEAM) { if (fabsf(ox) < fabsf(oz)) tx = ax + clampf(ox, -9, 9); else tz = az + clampf(oz, -9, 9); } else { tx = s->x; tz = s->z; }
        if (hypotf(tx - s->x, tz - s->z) < 12) q->speed = 0.05f;      /* stops and stares */
    }
    float dx = tx - s->x, dz = tz - s->z, d = hypotf(dx, dz), need = roof(s->x, s->z) + 13, soon = roof(s->x + s->vx * 0.8f, s->z + s->vz * 0.8f) + 13;
    if (soon > need) need = soon;
    if (d < 4) need = roof(s->x, s->z) + 15;
    float want = s->y < need - 3 ? 0 : fminf(d * 1.2f, 24), k = 1 - expf(-2.5f * DT);
    s->vx += ((d > 0.1f ? dx / d * want : 0) - s->vx) * k; s->vz += ((d > 0.1f ? dz / d * want : 0) - s->vz) * k;
    s->x += s->vx * DT; s->z += s->vz * DT; s->y += clampf((need - s->y) * 2, -14, 26) * DT; s->tilt = clampf(hypotf(s->vx, s->vz) * 0.012f, 0, 0.3f);
    if (!q) return;
    if (s->beam <= 0) {
        if (d < 2 && fabsf(s->y - need) < 2 && fabsf(s->vx) + fabsf(s->vz) < 2.5f) { s->beam = 0.01f; q->state = PD_BEAM; q->t = 0; q->vx = q->x; q->vz = q->z; q->vy = q->y; noise(E_ZAP, s->x, s->z); }
        return;
    }
    s->beam += DT; float f = clampf(s->beam / 4.5f, 0, 1), side = fminf(1, f * 2.5f);
    q->x = q->vx + (s->x - q->vx) * side; q->z = q->vz + (s->z - q->vz) * side; q->y = q->vy + (s->y - 1.5f - q->vy) * f * f; q->yaw += 4 * DT; q->b = 0.3f * sinf(q->t * 5);
    if (f >= 1) { q->state = PD_OFF; s->ped = -1; s->beam = 0; s->t = 0; weird.taken++; g.events |= E_POP; if (g.msgt <= 0) say(L(WTAKEN), L(WTAKENSUB)); return; }
    if (p->wreck <= 0 && hypotf(p->x - s->x, p->z - s->z) < 5 && fabsf(p->vf) > 8) {      /* the beam is cut: too much paperwork */
        q->state = PD_DROP; s->ped = -1; s->beam = 0; s->falls = 1; s->vy = 4; s->vx = p->vx * 0.3f; s->vz = p->vz * 0.3f;
        weird.count++; g.score += 500; p->boost = fminf(100, p->boost + 20); g.events |= E_PICK; say(L(WDOWN), L(WDOWNSUB));
    }
}

/* ----------------------------------------------------------- the newt */
static int newt_street(int i, int j, int k, int l) {     /* not across the canal, not into the tunnel or the airport */
    if (!street(i, j, k, l) || (i == k && (j < l ? j : l) == CANAL)) return 0;
    return !((i == 1 && k == 1 && j + l > 13) || (j + l > 15));
}
static void newt_next(Newt *n) {
    int oa = n->ax, ob = n->az, best = -1; float bd = 1e9f; n->ax = n->bx; n->az = n->bz;
    for (int d = 0; d < 4; d++) {
        int i = n->ax + DX[d], j = n->az + DZ[d]; if (i < 0 || j < 0 || i > GRID || j > GRID || !newt_street(n->ax, n->az, i, j)) continue;
        float w = hypotf(i * CELL - cars[0].x, j * CELL - cars[0].z) + (i == oa && j == ob ? 400 : 0) + frnd() * 40; if (w < bd) { bd = w; best = d; }
    }
    if (best >= 0) { n->bx = n->ax + DX[best]; n->bz = n->az + DZ[best]; } else { n->bx = oa; n->bz = ob; }
}
static int newt_new(Newt *n) {                  /* climbs out of the street, somewhere in sight */
    float best = 1e9f; memset(n, 0, sizeof *n);
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) for (int d = 0; d < 4; d++) {
        int k = i + DX[d], l = j + DZ[d]; if (k < 0 || l < 0 || k > GRID || l > GRID || !newt_street(i, j, k, l)) continue;
        float x = (i + 0.5f * DX[d]) * CELL, z = (j + 0.5f * DZ[d]) * CELL, r = hypotf(x - cars[0].x, z - cars[0].z), front = (x - cars[0].x) * sinf(cars[0].yaw) + (z - cars[0].z) * cosf(cars[0].yaw), w = fabsf(r - 110) - front * 0.3f;
        if (r > 60 && w < best) { best = w; n->ax = i; n->az = j; n->bx = k; n->bz = l; }
    }
    if (best > 1e8f) return 0;
    n->s = CELL / 2; n->sink = 14; n->spit = 6; n->yaw = atan2f(n->bx - n->ax, n->bz - n->az);
    n->x = (n->ax + n->bx) * CELL / 2; n->z = (n->az + n->bz) * CELL / 2; n->y = street_y(n->x, n->z);
    return 1;
}
static void newt_step(Newt *n) {
    static const float off[4] = { 0, 0.5f, 0.5f, 0 }; Car *p = &cars[0]; float speed = n->hurt > 0 || n->charge > 0 || n->jet > 0 ? 0 : 6.5f;
    n->sink = weird.left < 3 ? n->sink + 5 * DT : fmaxf(0, n->sink - 7 * DT);
    if (n->sink > 0) { speed = 0; if ((rnd() & 3) == 0) puffs(n->x + (frnd() - 0.5f) * 12, n->y, n->z + (frnd() - 0.5f) * 12, 1, 3, 0xffa098a8); }
    n->hurt = fmaxf(0, n->hurt - DT);
    n->s += speed * DT; if (n->s > CELL) { n->s -= CELL; newt_next(n); }
    float dx = n->bx - n->ax, dz = n->bz - n->az, k = 1 - expf(-3 * DT), tx = n->ax * CELL + dx * n->s, tz = n->az * CELL + dz * n->s, turn = wrap(atan2f(dx, dz) - n->yaw);
    n->yaw = wrap(n->yaw + clampf(turn, -0.7f * DT, 0.7f * DT)); if (fabsf(turn) > 0.5f) n->s -= speed * DT * 0.8f;
    n->x += (tx - n->x) * k; n->z += (tz - n->z) * k; n->y += (street_y(n->x, n->z) - n->y) * k;
    float was = n->phase, sn = sinf(n->yaw), cs = cosf(n->yaw); n->phase += speed * DT / 13.3f;
    for (int f = 0; f < 4; f++) {
        float a = n->phase + off[f], b = was + off[f], h = a - floorf(a), l = (f < 2 ? 7.5f : -7.5f) + (h < 0.6f ? 4 - 8 * h / 0.6f : -4 + 8 * (h - 0.6f) / 0.4f), r = f & 1 ? 6.2f : -6.2f, *o = n->foot[f];
        o[0] = n->x + sn * l + cs * r; o[2] = n->z + cs * l - sn * r; o[1] = street_y(o[0], o[2]) + (h < 0.6f ? 0 : 3.6f * sinf((h - 0.6f) / 0.4f * PI));
        if (n->sink > 0) continue;
        if (floorf(a) != floorf(b)) {           /* the whole street notices */
            noise(E_STOMP, o[0], o[2]); shake_all(o[0], o[2], 0.55f, 90); puffs(o[0], o[1], o[2], 7, 2.5f, 0xffc8c0c8);
            if (smash(o[0], o[1], o[2], 2.6f, 26)) { say(L(WSTEP), L(WSTEPSUB)); g.msgt = g.subt = 2.6f; }
        }
        float ox = p->x - o[0], oz = p->z - o[2], d = hypotf(ox, oz), v = hypotf(p->vx, p->vz);
        if (o[1] > p->y + 1.6f || d > 2.3f + half[p->model] * 0.5f || p->wreck > 0 || n->hurt > 0) continue;
        int hard = v > 25 && p->vx * ox + p->vz * oz < 0;
        if (hard) {
            n->hurt = 1.4f; n->charge = n->jet = 0; weird.count++; g.score += 500; g.slow = 0.5f; noise(E_ROAR, n->x, n->z); say(L(WTOE), L(WTOESUB));
            burst(o[0], o[1] + 1, o[2], p->vx, p->vz, 20); p->boost = fminf(100, p->boost + 15);
        }
        g.events |= E_HIT; g.shake = fmaxf(g.shake, 0.6f); d = fmaxf(d, 0.1f);
        float bounce = hard ? 9 : 5; p->vx = ox / d * bounce; p->vz = oz / d * bounce; p->x += ox / d * 0.6f; p->z += oz / d * 0.6f;
    }
    /* canal water, for whoever stands in front of it */
    if (n->sink > 0) return;
    float mx = n->x + sn * 19, mz = n->z + cs * 19, ox = p->x - mx, oz = p->z - mz, d = hypotf(ox, oz), e = wrap(atan2f(ox, oz) - n->yaw);
    n->jaw += (((n->charge > 0 || n->jet > 0 || n->hurt > 0) ? 1 : 0) - n->jaw) * 6 * DT;
    if (n->jet > 0) {
        n->jet -= DT; n->aim += clampf(wrap(atan2f(ox, oz) - n->aim), -0.35f * DT, 0.35f * DT);
        float s = sinf(n->aim), c = cosf(n->aim), l = ox * s + oz * c, r = ox * c - oz * s, my = n->y + 11.5f;
        for (int i = 0; i < 2; i++) { float q = 34 + frnd() * 10; part(P_SPARK, mx, my, mz, s * q + frnd() - 0.5f, 2 + frnd() * 2, c * q + frnd() - 0.5f, 1.5f, 0.42f, i ? 0xff60c8ff : 0xffd0f4ff); }
        if (l > 4 && l < 62 && fabsf(r) < 4 && p->wreck <= 0 && p->y < n->y + 5) {
            p->vx += s * 42 * DT; p->vz += c * 42 * DT; p->boost = fmaxf(0, p->boost - 30 * DT); g.shake = fmaxf(g.shake, 0.25f); if (g.msgt <= 0) { say(L(WWET), ""); g.events |= E_SPLASH; }
        }
    } else if (n->charge > 0) { n->aim = clampf(wrap(atan2f(ox, oz) - n->yaw), -0.6f, 0.6f) + n->yaw; if ((n->charge -= DT) <= 0) { n->jet = 1.6f; noise(E_SPLASH, mx, mz); } }
    else if ((n->spit -= DT) < 0 && n->hurt <= 0) { n->spit = 1; if (d > 8 && d < 60 && fabsf(e) < 0.7f) { n->charge = 1.1f; n->spit = 6 + frnd() * 3; noise(E_ROAR, n->x, n->z); } }
}

/* ---------------------------------------------------------- the sloth */
static float __attribute__((noinline)) front_of(const Box *q, int i, int j, int d, Sloth *n) {   /* how good is this wall? */
    const Car *p = &cars[0]; float w = d & 1 ? q->z1 - q->z0 : q->x1 - q->x0, gap; if (w < 13) return 1e9f;
    memset(n, 0, sizeof *n); n->x = d & 1 ? (d == 1 ? q->x1 : q->x0) : clampf(p->x, q->x0 + 6, q->x1 - 6); n->z = d & 1 ? clampf(p->z, q->z0 + 6, q->z1 - 6) : d ? q->z0 : q->z1;
    gap = d == 0 ? (j + 1) * CELL - n->z : d == 1 ? (i + 1) * CELL - n->x : d == 2 ? n->z - j * CELL : n->x - i * CELL;
    n->dx = d == 1 ? 1.0f : d == 3 ? -1.0f : 0; n->dz = d == 0 ? 1.0f : d == 2 ? -1.0f : 0; n->y = q->y0 + 9; n->top = fminf(q->y1 - 9, q->y0 + 15); n->arm = 2;
    float fx = p->x - n->x, fz = p->z - n->z, r = hypotf(fx, fz); if (gap > 30 || fx * n->dx + fz * n->dz < 8 || r > 130) return 1e9f;
    return fabsf(r - 60) + (fx * sinf(p->yaw) + fz * cosf(p->yaw)) * 0.4f;
}
static int sloth_new(Sloth *s) {                /* a tall front that looks at a street near the player */
    int ci = (int)floorf(cars[0].x / CELL), cj = (int)floorf(cars[0].z / CELL); float best = 1e8f; Sloth n;
    for (int i = ci - 1; i <= ci + 1; i++) for (int j = cj - 1; j <= cj + 1; j++) {
        if (i < 0 || j < 0 || i >= GRID || j >= GRID) continue;
        for (int b = 0; b < city[i][j].nbox; b++) {
            const Box *q = &city[i][j].box[b]; if (q->air || q->y1 - q->y0 < 24 || q->kind > B_PLASTER) continue;
            for (int d = 0; d < 4; d++) { float r = front_of(q, i, j, d, &n); if (r < best) { best = r; *s = n; } }
        }
    }
    return best < 1e8f;
}
static void __attribute__((noinline)) throw_cabinet(const Sloth *s) {      /* to where the player will be */
    const Car *p = &cars[0]; const float T = 1.6f; Cabinet *c = weird.c; while (c < weird.c + NCABINET && c->on) c++;
    if (c == weird.c + NCABINET) return;
    memset(c, 0, sizeof *c); c->on = 1; c->T = T; c->x = s->x + s->dx * 4; c->y = s->y + 5; c->z = s->z + s->dz * 4;
    c->tx = p->x + p->vx * T * 0.9f + frnd() * 6 - 3; c->tz = p->z + p->vz * T * 0.9f + frnd() * 6 - 3; c->ty = groundy(c->tx, c->tz, p->y + 2);
    c->vx = (c->tx - c->x) / T; c->vz = (c->tz - c->z) / T; c->vy = (c->ty - c->y + 7 * T * T) / T; noise(E_WHOOSH, c->x, c->z);
}
static void sloth_step(Sloth *s) {
    Car *p = &cars[0]; float d = hypotf(p->x - s->x, p->z - s->z), front = (p->x - s->x) * s->dx + (p->z - s->z) * s->dz; s->t += DT;
    s->y = fminf(s->top, s->y + 0.9f * DT);
    s->lost = d > 125 || front < 0 ? s->lost + DT : 0;
    if (s->lost > 2.5f) { Sloth n; s->lost = 1; if (sloth_new(&n)) { *s = n; puffs(n.x + n.dx * 2, n.y, n.z + n.dz * 2, 9, 4, 0xffd8d0c8); noise(E_GLASS, n.x, n.z); } return; }
    if ((s->arm -= DT) < 0 && d < 125 && front > 0) { throw_cabinet(s); s->arm = 2.5f - 0.08f * (float)(weird.count < 11 ? weird.count : 11); }
}
static void __attribute__((noinline)) dodged(float d) {
    Car *p = &cars[0]; weird.count++; g.score += 100; p->boost = fminf(100, p->boost + (d < 9 ? 12.0f : 4.0f));
    if (d < 9) { g.events |= E_WHOOSH; if (g.msgt <= 0.4f) say(L(CLOSE), "+Boost"); }
}
static void __attribute__((noinline)) landed(float x, float y, float z) {
    noise(E_WRECK, x, z); burst(x, y, z, 0, 0, 16); puffs(x, y, z, 4, 2, 0xffffffff); shake_all(x, z, 0.5f, 60);
}
static void cabinet_step(Cabinet *c) {
    if (!c->on) return;
    c->t += DT; c->vy -= 14 * DT; c->x += c->vx * DT; c->y += c->vy * DT; c->z += c->vz * DT; c->a += 5 * DT;
    if (c->t < c->T && c->y > c->ty) return;
    int down = cars[0].wreck > 0; float d = hypotf(cars[0].x - c->x, cars[0].z - c->z);
    c->on = 0; landed(c->x, c->ty, c->z);
    if (smash(c->x, c->ty, c->z, 2.4f, 24)) { say(L(WFILED), L(WFILEDSUB)); g.msgt = g.subt = 2.6f; } else if (!down && d < 45) dodged(d);
}

/* ------------------------------------------------------------- zombies */
static void bite(Ped *p) {
    p->state = PD_ZOMBIE; p->t = p->a = p->b = p->fear = 0; p->speed = p->kind == N_SKATER ? 4.6f : p->kind == N_JOGGER ? 3.4f : 1.7f + frnd() * 0.8f;
    for (int i = 0; i < 4; i++) part(P_SMOKE, p->x, p->y + 1, p->z, (frnd() - 0.5f) * 3, 1 + frnd(), (frnd() - 0.5f) * 3, 0.6f, 0.4f, 0xff90e060);
}
static void __attribute__((noinline)) shamble_in(Ped *p) {      /* they come in hordes, down a street towards the player */
    static float hx, hz; static int left; const Car *c = &cars[0];
    if (left <= 0 || hypotf(hx - c->x, hz - c->z) > 105 || hypotf(hx - c->x, hz - c->z) < 30) {
        float a = c->yaw + (frnd() - 0.5f) * 1.2f + (rnd() % 4 ? 0 : PI), r = 48 + 34 * frnd();
        float x = clampf(c->x + sinf(a) * r, 0, WORLD), z = clampf(c->z + cosf(a) * r, 0, WORLD), sx = roundf(x / CELL) * CELL, sz = roundf(z / CELL) * CELL;
        if (fabsf(sx - x) < fabsf(sz - z)) x = sx; else z = sz;
        hx = x; hz = z; left = 7; if (hypotf(x - c->x, z - c->z) < 30) return;
    }
    ped_spawn(p, 45); if (p->state != PD_WALK) return;
    float x = hx + (frnd() - 0.5f) * 12, z = hz + (frnd() - 0.5f) * 12; if (blocked(x, street_y(x, z) + 1, z)) { p->state = PD_OFF; return; }
    if (p->kind == N_GRANNY) p->kind = N_CLERK;
    p->x = x; p->z = z; p->y = street_y(x, z); left--; bite(p); p->yaw = atan2f(c->x - x, c->z - z);
}
static void run_down(Ped *p) {                  /* the traffic has right of way */
    for (const Car *k = cars + FIRSTP; k < cars + NCAR; k++)
        if (k->kind && k->wreck <= 0 && fabsf(k->vf) > 4 && fabsf(k->x - p->x) < 2 && fabsf(k->z - p->z) < 2 && fabsf(k->y - p->y) < 2) { p->state = PD_HIT; p->t = 0; p->vx = k->vx; p->vz = k->vz; p->vy = 6; p->sa = 5; p->sb = 7; return; }
}
static void __attribute__((noinline)) zombie_step(Ped *p, const Car *c, float dist2) {
    int me = p - peds; static int tick; tick += !me;
    p->t += DT; p->phase += p->speed * DT * 2.4f;
    Ped *o = &peds[(tick + me) % NPED];         /* one of the others per frame */
    if ((o->state == PD_WALK || o->state == PD_CROSS) && o->kind != N_GRANNY) {
        float x = o->x - p->x, z = o->z - p->z, d = x * x + z * z;
        if (d < 2.6f) { bite(o); weird.taken++; } else { if (d < 80) o->fear = 1.6f; if (dist2 > 900 && d < 400) { p->vx = x; p->vz = z; p->fear = 1; } }
    }
    p->fear = fmaxf(0, p->fear - DT);
    float tx = p->fear > 0 ? p->vx : c->x - p->x, tz = p->fear > 0 ? p->vz : c->z - p->z;
    p->yaw = wrap(p->yaw + clampf(wrap(atan2f(tx, tz) + 0.5f * sinf(p->t * 0.7f + me) - p->yaw), -2.5f * DT, 2.5f * DT));
    float x = p->x + sinf(p->yaw) * p->speed * DT, z = p->z + cosf(p->yaw) * p->speed * DT;
    if (dist2 < 3) return;
    if (dist2 > 115 * 115) { p->state = PD_OFF; return; }
    if (!blocked(x, p->y + 0.5f, z)) { p->x = x; p->z = z; } else if (!blocked(x, p->y + 0.5f, p->z)) p->x = x; else if (!blocked(p->x, p->y + 0.5f, z)) p->z = z; else p->yaw += 1.5f * DT;
    p->x = clampf(p->x, -12, WORLD + 12); p->z = clampf(p->z, -12, WORLD + 12);
    p->y = groundy(p->x, p->z, p->y + 0.8f);
    if (((tick + me) & 3) == 0) run_down(p);
}
static void zombies_step(void) {
    Car *p = &cars[0]; int near = 0, all = 0;
    for (const Ped *q = peds; q < peds + NPED; q++) if (q->state == PD_ZOMBIE) { all++; near += hypotf(q->x - p->x, q->z - p->z) < 3.4f; }
    weird.grab = near && fabsf(p->vf) < 6 && p->wreck <= 0 && p->safe <= 0 ? weird.grab + DT * fminf(near, 4) * 0.35f : fmaxf(0, weird.grab - DT);
    if (weird.grab > 2) { weird.grab = 0; wreck(p, 20); say(L(WEATEN), L(WEATENSUB)); g.msgt = g.subt = 2.6f; }
    if (all && (rnd() & 127) == 0) { const Ped *q = &peds[rnd() % NPED]; if (q->state == PD_ZOMBIE) noise(E_GROAN, q->x, q->z); }
}

/* ------------------------------------------------------- people in it */
static void weird_ped(Ped *p, const Car *c, float dist2) {
    if (p->state == PD_ZOMBIE) { zombie_step(p, c, dist2); return; }
    if (p->state == PD_DROP) {                  /* comes down again and goes on as if nothing had happened */
        float h = street_y(p->vx, p->vz), k = 1 - expf(-3 * DT); p->x += (p->vx - p->x) * k; p->z += (p->vz - p->z) * k; p->b *= 1 - k;
        if ((p->y -= 9 * DT) < h + 0.3f) { p->state = PD_WALK; p->speed = 1.4f; p->b = 0; p->vx = p->vz = p->vy = 0; ped_place(p); }
    }
}

/* ------------------------------------------------------------ control */
void weird_start(int k) {
    static const float len[NWEIRD] = { 0, 90, 90, 60, 80 }; static const int goal[NWEIRD] = { 0, 5, 5, 12, 30 };
    int kind = k; memset(&weird, 0, sizeof weird); weird.last = kind;
    if ((k == W_NEWT && !newt_new(&weird.n)) || (k == W_SLOTH && !sloth_new(&weird.h))) { weird.wait = 4; return; }        /* not here: a little later the next one */
    weird.kind = kind; weird.left = len[kind]; weird.goal = goal[kind];
    if (kind == W_UFO) for (int i = 0; i < NSAUCER; i++) saucer_new(&weird.s[i]);
    if (kind == W_ZOMBIE) { int n = 0; for (Ped *p = peds; p < peds + NPED; p++) if (p->state == PD_OFF && n++ < 21) shamble_in(p); n = 0; for (Ped *p = peds; p < peds + NPED; p++) if (n < 5 && (p->state == PD_WALK || p->state == PD_CROSS) && p->kind != N_GRANNY && hdist(p->x, p->z) > 30) { bite(p); n++; } }
    say(LN(W1, kind - 1), LN(WHOW1, kind - 1)); g.msgt = g.subt = 4.5f; g.events |= kind == W_NEWT ? E_ROAR : kind == W_ZOMBIE ? E_GROAN : kind == W_SLOTH ? E_YAWN : E_ZAP;
}
int weird_where(float *x, float *z) {           /* the arrow and the map */
    const Car *p = &cars[0]; float best = 1e9f;
    if (weird.kind == W_NEWT) { *x = weird.n.x; *z = weird.n.z; return 1; }
    if (weird.kind == W_SLOTH) { *x = weird.h.x; *z = weird.h.z; return 1; }
    if (weird.kind == W_UFO) for (int i = 0; i < NSAUCER; i++) { const Saucer *s = &weird.s[i]; float d = hypotf(s->x - p->x, s->z - p->z) - (s->beam > 0 ? 200 : 0); if (s->on && !s->falls && d < best) { best = d; *x = s->x; *z = s->z; } }
    if (weird.kind == W_ZOMBIE) for (const Ped *q = peds; q < peds + NPED; q++) { float d = hypotf(q->x - p->x, q->z - p->z); if (q->state == PD_ZOMBIE && d < best) { best = d; *x = q->x; *z = q->z; } }
    return best < 1e8f;
}
static void weird_step(void) {
    weird.mood += ((weird.kind != W_NONE) - weird.mood) * DT;
    if (g.state != S_PLAY || g.mode != G_FREE || g.nh > 1 || g.autopilot) return;
    if (!weird.kind) { if ((weird.wait -= DT) < 0 && cars[0].wreck <= 0) weird_start(weird.last % (NWEIRD - 1) + 1); return; }
    weird.t += DT; weird.left -= DT;
    switch (weird.kind) {
    case W_UFO: { int up = 0; for (int i = 0; i < NSAUCER; i++) up += weird.s[i].on && !weird.s[i].falls;
        for (int i = 0; i < NSAUCER; i++) { Saucer *s = &weird.s[i]; if (s->on) saucer_step(s); else if ((s->t += DT) > 3 && weird.count + up < weird.goal) { saucer_new(s); up++; } } break; }
    case W_NEWT: newt_step(&weird.n); break;
    case W_SLOTH: sloth_step(&weird.h); for (int i = 0; i < NCABINET; i++) cabinet_step(&weird.c[i]); break;
    case W_ZOMBIE: zombies_step(); break;
    }
    int busy = 0; for (int i = 0; i < NSAUCER; i++) busy |= weird.s[i].on && weird.s[i].falls;        /* the last one is allowed to hit the ground */
    if (weird.count >= weird.goal && !busy) weird_end(1); else if (weird.left <= 0) weird_end(0);
}

/* ------------------------------------------------------------- what is heard */
/* x, z for the nearest player: volume 0..1 and pan -1 left .. 1 right; returns who that is */
int hear(float x, float z, float half_at, float *vol, float *pan) {
    int k = 0; float d = 1e9f;
    for (int i = 0; i < g.nh; i++) { float e = hypotf(x - cars[i].x, z - cars[i].z); if (e < d) { d = e; k = i; } }
    float yaw = k == g.who ? g.camyaw : views[k].camyaw, dx = x - cars[k].x, dz = z - cars[k].z, q = d / half_at;
    *vol = 1 / (1 + q * q); *pan = (dx * cosf(yaw) - dz * sinf(yaw)) / fmaxf(d, 7) * 0.85f;
    if (g.nh > 2) *pan = clampf(*pan * 0.5f + (k & 1 ? 0.45f : -0.45f), -1, 1);        /* on the side of the window */
    return k;
}
float revs(const Car *c) {                      /* pitch of an engine; five gears: it falls back with every one */
    static const float top[6] = { 0, 16, 30, 46, 64, 96 }; float v = fabsf(c->vf); int gear = 1;
    if (g.mode == G_DRAG && g.state == S_PLAY && !c->finish && c - cars <= NRIVAL) return 0.4f + 1.25f * clampf(c->rpm, 0, 1.1f);
    if (v < 2) return 0.4f + c->gas * 0.7f;
    while (gear < 5 && v > top[gear]) gear++;
    return 0.55f + 0.95f * (v - top[gear - 1] * 0.55f) / (top[gear] - top[gear - 1] * 0.55f) + (c->ground ? 0 : 0.25f);
}
Voice voices[NVOICE];
void engines(float dt) {                        /* the loudest of the others get a voice, and keep it for a while */
    static const float low_[NMODEL] = { 1.06f, 0.88f, 1.14f, 1.1f, 0.82f, 0.56f, 1, 0.62f, 0.52f };
    float loud[NCAR]; int on = g.state == S_PLAY || g.state == S_TITLE || g.state == S_RESULT;
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i]; float v, p; loud[i] = 0;
        if (!on || !i || !c->kind || c->wreck > 0) continue;
        if (i < g.nh) loud[i] = 1.4f;           /* a player always */
        else { hear(c->x, c->z, c->kind == K_TRAFFIC ? 11 : 20, &v, &p); loud[i] = v * (c->kind == K_TRAFFIC ? 0.7f : 1); if (loud[i] < 0.05f) loud[i] = 0; }
    }
    int want[NVOICE], n = 0;
    for (; n < NVOICE; n++) {
        int best = -1; float b = 0;
        for (int i = 1; i < NCAR; i++) { float l = loud[i]; for (int k = 0; k < NVOICE; k++) if (voices[k].car == i) l *= 1.3f; if (l > b) { int had = 0; for (int k = 0; k < n; k++) had |= want[k] == i; if (!had) { b = l; best = i; } } }
        if (best < 0) break;
        want[n] = best;
    }
    for (int k = 0; k < NVOICE; k++) {          /* who is no longer wanted fades out */
        Voice *o = &voices[k]; int keep = 0; for (int i = 0; i < n; i++) if (o->car && want[i] == o->car) { keep = 1; want[i] = 0; }
        o->go = !keep;
    }
    for (int k = 0; k < NVOICE; k++) {
        Voice *o = &voices[k]; float vol = 0;
        if (o->go && o->vol < 0.02f) { o->car = 0; for (int i = 0; i < n; i++) if (want[i]) { o->car = want[i]; want[i] = 0; o->go = 0; o->rev = revs(&cars[o->car]); break; } }
        if (o->car && !o->go) {
            const Car *c = &cars[o->car]; float v; int w = hear(c->x, c->z, c->kind == K_TRAFFIC ? 11 : 20, &v, &o->pan);
            if (o->car < g.nh) { vol = 0.55f + 0.35f * c->gas; w = o->car; o->pan = g.nh > 2 ? (o->car & 1 ? 0.5f : -0.5f) : 0.35f; o->rate = 1; }
            else {
                vol = v * (c->kind == K_TRAFFIC ? 0.6f : 0.95f); float x = c->x - cars[w].x, z = c->z - cars[w].z, d = fmaxf(hypotf(x, z), 1);
                o->rate = clampf(1 - ((c->vx - cars[w].vx) * x + (c->vz - cars[w].vz) * z) / d * 0.0045f, 0.78f, 1.28f);       /* passing by */
            }
            o->rev += (revs(c) - o->rev) * fminf(1, 12 * dt); o->rate *= o->rev * low_[c->model];
        }
        o->vol += clampf(vol - o->vol, -5 * dt, 5 * dt);
    }
}
