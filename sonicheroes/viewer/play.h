/* Playing in a level: the team runs, enemies and boxes can be hit, rings are taken. Part of viewer.c. (c) 2026 Pascal Papara, GPL v3
   Speeds, weight, the wait of what shoots, cameras, loops and sounds are those of the game (TEAM.SHP, TEAM.SHS, Snn.SHO, Snn.SHW), and so are
   the points, times and blows in of_game (values.h), as far as the converter found them; the reaches and how it all goes together are our own. All of it goes in ticks of 1/60 s */
enum { HOLD = 0, TOP = 4, JUMP = 6, JOGS = 9, RUNS, RUSHES, CRASHES, DASH, MORE, QUICK, IN_AIR, SLOWER, BRAKE, WEIGHT = 30, MIDDLE = 32 };     /* play.py: NUMBERS */
enum { I_IDLE, I_WALK, I_SLOW, I_MID, I_TOP, I_START, I_BALL, I_FALL, I_LAND, I_HURT, I_HOMING, I_ATTACK, I_SPRING, I_FLY, I_GLIDE, I_BRAKE, I_RAIL, I_WIN, I_SECOND, I_THIRD, I_KICK, I_HANG, I_HANG_ON, MOVES };  /* play.py: MOTIONS */
enum { RUNNING, AIR, HOMING, WHIRL, PUNCH, DUNK, FLYING, GLIDING, HURT };
enum { S_JUMP, S_HOMING, S_WHIRL, S_THUNDER, S_PUNCH, S_DUNK, S_LANDS, S_FLY, S_TEAM, S_RING, S_RINGS, S_SPRING, S_THREE, S_PANEL, S_DASHRING, S_CHECK, S_BOX, S_BALLOON, S_LIFE,
       S_BARRIER, S_GOAL, S_LOOP, S_CAGE, S_RUIN, S_GONE, S_SHOT, S_GATHER, S_HURT, S_OTHER, S_LOAD, S_CANNON,
       S_BIG, S_BIG2, S_BIG3, S_ALL_BIG, S_FULL, S_ON_RAIL, S_RAIL, S_FAST_RAIL, S_WINDOW, S_STEP, S_SPRING_B, S_SPRING_C, S_COUNT, S_MARK, VOICE, MORE_SAID = VOICE + 30, SOUNDS = MORE_SAID + 63 };                    /* sound.py: PICKED, then the voices */
enum { V_ATTACK = 1, V_RAIL = 4, V_LEADS = 5, V_FALLS = 8, V_DUNK = 9, V_HURT, V_LOST, V_HUNDRED, V_FULL, V_TEAM, V_ITEM, V_BARRIER, V_BETTER, V_IDLE, V_MARK, V_BOSS = V_MARK + 5 };      /* what each of them says, and when: as in the game. 7 is for who pushes something; from V_HURT on: sound.py: SAID, the full version only */
/* the attack of the whole team, in ticks: the rings come, Sonic shoots off, two times it flashes, all are hit; then the gauge runs down */
#define BLAST_RINGS 10
#define BLAST_OFF ((int)of_game.blast_off)
#define BLAST_FLASH ((int)of_game.blast_flash)
#define BLAST_FLASH2 ((int)of_game.blast_flash2)
#define BLAST_CALM ((int)of_game.blast_calm)
#define BLAST ((int)of_game.blast_end)
#define BLAST_FAR of_game.blast_far                     /* who stands nearer is hit, 30 times as hard as by a light blow */
#define SWIRL_UP (1 / of_game.swirl_grow)               /* a whirl grows, stays and shrinks */
#define SWIRL_ON of_game.swirl_time
#define NUMB 170                                        /* so long can do nothing who was turned over */
enum { FLAMES = 0x0a, LEAVES = 0x0b, SMOKE = 0x0c, HEARTS = 0x0e, PARTS = 0x0f, OPENED = 0x15, DUST = 0x16 };                                                /* numbers in cmn_ptcl.bin */
#define STACK 8.5f                                      /* so much higher is one than the other when one lifts the next */
#define BEHIND 64
typedef struct { float p[3], v[3], up[3], look[3]; int state, ticks, ground, act, was; float at; } Body;
typedef struct { float p[3], look[3], up[3]; int act; } Step;
typedef struct { float p[3], v[3], charge, grow, fade; int life, state, roll, mine; } Shot;
typedef struct { float p[3], v[3]; int life, ground; float roll; } Loose;
typedef struct { const Bank *b; int model, life, all, on, kind, light; float m[12], v[3], turn, spin, grow, fall; } Show;

static struct { void *file; uint32_t colours, sprays, moves; const uint16_t *colour, *motion; const float (*n)[33]; const SprayRec *spray; } rules;
static struct { int on, who, run, runs, still, drains, veil, falls, cannon, loaded, way_back, rings, hits, score, gauge, blast, level[3], way, way_rest, punches, given, check, safe, lock, held, barrier, fast, sure, used, jumped, gift, gift_ticks, won, lives, drain, clock, hard, rail, talks[3], tell, free_, took[3], took_at, own[3], up_, up_who, swap, later, later_ticks, echo, shown, shown_ticks; float yaw, flash, blast_at[3], blast_look[3],  way_at, way_off[3], begin[3], begin_look[3], back[3], back_look[3]; Body b[3]; Step step[BEHIND]; uint32_t steps; const float *prey; float prey_at[3]; } team;
typedef struct { float p[3], turn, size; int ticks, hit; } Swirl;
typedef struct { uint8_t harm; uint16_t stun; float low, deep; } Harm;     /* of a thing: how often it was hit, how long it can do nothing, how far it fell from where it flies */
typedef struct { float p[3]; int wait, left; } Ember;
static Swirl swirl[3]; static Harm *harm; static Ember ember[12];
static Shot shot[32]; static Loose loose[32]; static Show shows[48];
static int team_there = -1;                             /* whose files are in */
static int team_model[5]; static float team_hand[2][3];
typedef struct { uint16_t t; int16_t low, high; } Near;      /* a triangle of a cell, and how deep and high it reaches */
static struct { uint32_t *first; Near *list; float x, z; int w, d; } grid;
#define CELL 128.f
#define GONE -9.f                                       /* things.since of what is no longer there */

typedef struct { uint8_t mode, slot, who, shape, blend, through, teams, zero; float p[3], m[9], size[3], a[3], b[3], a2[3], b2[3], far, high, far2, high2; } CamRec;
typedef struct { uint32_t first, count; float length, rail; } WayRec;
typedef struct { float p[3], up[3], at; } WayPoint;
static struct { void *file; uint32_t cams, ways; const CamRec *cam; const WayRec *way; const WayPoint *point; } lead_;
static struct { sfxhnd_t h; uint8_t loud; uint16_t ticks; } heard[SOUNDS]; static int muted;

static float apart(const float *a, const float *b) { float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] }; return sqrtf(dot3(d, d)); }
static void add(float *a, const float *b, float k) { for (int i = 0; i < 3; i++) a[i] += b[i] * k; }
static void one_long(float *a) { float l = dot3(a, a); if (l > 1e-9f) { l = 1 / sqrtf(l); for (int i = 0; i < 3; i++) a[i] *= l; } }
static void cross(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
/* models look to -z */
static void stand_at(float *m, const float *p, const float *up_, const float *look_) {
    float z[3] = { -look_[0], -look_[1], -look_[2] }, x[3], y[3];
    cross(x, up_, z); one_long(x); cross(y, z, x); one_long(y); cross(z, x, y);
    memcpy(m, x, 12); memcpy(m + 3, y, 12); memcpy(m + 6, z, 12); memcpy(m + 9, p, 12);
}

/* from: where it comes from, NULL: from the team itself */
static void play_sound(int n, const float *from) {
    float loud = 1; int pan = 128;
    if (heard[n].h == SFXHND_INVALID || !heard[n].loud || muted) return;
    if (from) {
        float d[3] = { from[0] - eye[0], from[1] - eye[1], from[2] - eye[2] }, l = sqrtf(dot3(d, d));
        if ((loud = 1.2f - l / 500) <= 0) return;
        if (loud > 1) loud = 1;
        pan = 128 + 100 * dot3(d, right) / fmaxf(l, 1);
    } else if (n == S_RING) { static int side; pan = (side = !side) ? 80 : 176; }      /* one ring left, one right, as in the game */
    snd_sfx_play(heard[n].h, heard[n].loud * loud, pan);
}

/* one of them says something; each of them first ends what it said before */
static void speak(int who_, int what) {
    int n = what < V_HURT ? VOICE + 10 * who_ + what : MORE_SAID + 3 * (what - V_HURT) + who_;
    if (what >= V_HURT && (team.talks[0] > 0) + (team.talks[1] > 0) + (team.talks[2] > 0) > 1) return;      /* not more than two at once */
    if (team.talks[who_] > 0 || heard[n].h == SFXHND_INVALID) return;
    play_sound(n, NULL); team.talks[who_] = heard[n].ticks;
}

/* ------------------------------------------------------------------ the ground and the walls */
static void open_grid(void) {
    float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
    free(grid.first); free(grid.list); memset(&grid, 0, sizeof grid);
    if (!ground.tris) return;
    for (uint32_t i = 0; i < ground.corners; i++) for (int k = 0; k < 2; k++) { float v = ground.p[3 * i + 2 * k]; low[k] = fminf(low[k], v); high[k] = fmaxf(high[k], v); }
    grid.x = low[0]; grid.z = low[1]; grid.w = (high[0] - low[0]) / CELL + 1; grid.d = (high[1] - low[1]) / CELL + 1;
    if (ground.tris > 65535 || !(grid.first = calloc(grid.w * grid.d + 2, 4))) { grid.w = 0; return; }
    for (int turn_ = 0; turn_ < 2; turn_++) {
        for (uint32_t i = 0; i < ground.tris; i++) {
            const uint16_t *c = ground.t[i].c; const float *a = &ground.p[3 * c[0]], *b = &ground.p[3 * c[1]], *e = &ground.p[3 * c[2]];
            int x0 = (fminf(fminf(a[0], b[0]), e[0]) - grid.x) / CELL, x1 = (fmaxf(fmaxf(a[0], b[0]), e[0]) - grid.x) / CELL;
            int z0 = (fminf(fminf(a[2], b[2]), e[2]) - grid.z) / CELL, z1 = (fmaxf(fmaxf(a[2], b[2]), e[2]) - grid.z) / CELL;
            for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) { uint32_t *f = &grid.first[z * grid.w + x + 1]; if (turn_) grid.list[(*f)++] = (Near){ i, floorf(fminf(fminf(a[1], b[1]), e[1])) - 1, ceilf(fmaxf(fmaxf(a[1], b[1]), e[1])) + 1 }; else ++*(f + 1); }
        }
        if (turn_) break;
        for (int i = 0; i < grid.w * grid.d; i++) grid.first[i + 2] += grid.first[i + 1];
        if (!(grid.list = malloc(sizeof(Near) * grid.first[grid.w * grid.d + 1] + 2))) { grid.w = 0; return; }
    }
}

static int cells(const float *p, float r, int *x0, int *x1, int *z0, int *z1) {
    *x0 = floorf((p[0] - r - grid.x) / CELL); *x1 = floorf((p[0] + r - grid.x) / CELL); *z0 = floorf((p[2] - r - grid.z) / CELL); *z1 = floorf((p[2] + r - grid.z) / CELL);
    if (*x0 < 0) *x0 = 0;
    if (*z0 < 0) *z0 = 0;
    if (*x1 >= grid.w) *x1 = grid.w - 1;
    if (*z1 >= grid.d) *z1 = grid.d - 1;
    return *x0 <= *x1 && *z0 <= *z1;
}

static int within(const float *q, const float *a, const float *b, const float *c, const float *n) {
    const float *k[4] = { a, b, c, a }; int up_ = 0, down = 0;
    for (int i = 0; i < 3; i++) {
        float e[3] = { k[i + 1][0] - k[i][0], k[i + 1][1] - k[i][1], k[i + 1][2] - k[i][2] }, d[3] = { q[0] - k[i][0], q[1] - k[i][1], q[2] - k[i][2] }, x[3];
        cross(x, e, d);
        float s = dot3(x, n);
        if (s > 1e-3f) up_ = 1; else if (s < -1e-3f) down = 1;
    }
    return !(up_ && down);
}

/* things one can stand on or run into: ruins, what breaks, the cage */
static int placed(const PartRec *p, float *since, float *out, How *how, float *own);
static struct { uint16_t part; float reach; int hull; } solid[160]; static int solids;
/* the solid i near a place: where it is now, as rows, and one over its size twice; 0: it is not there */
static int solid_at(int i, const float *p, float r, float *m, float *less) {
    const PartRec *q = &things.part[solid[i].part]; const MeshRec *e = &extra_bank.mesh[q->model]; float c[3], own; How how = { 0 };
    float far = solid[i].reach + r;
    if (fabsf(q->m[10] + e->x * q->m[1] + e->y * q->m[4] + e->z * q->m[7] - p[1]) > far + 500) return 0;      /* some move up and down */
    if (fabsf(q->m[9] + e->x * q->m[0] + e->z * q->m[6] - p[0]) > far || fabsf(q->m[11] + e->x * q->m[2] + e->z * q->m[8] - p[2]) > far) return 0;
    if (!placed(q, &things.since[solid[i].part], m, &how, &own)) return 0;
    for (int k = 0; k < 3; k++) c[k] = m[9 + k] + e->x * m[k] + e->y * m[3 + k] + e->z * m[6 + k];
    *less = 1 / dot3(m, m);
    return apart(c, p) < far;
}

static void into(float *o, const float *p, const float *m, float less) { float d[3] = { p[0] - m[9], p[1] - m[10], p[2] - m[11] }; for (int k = 0; k < 3; k++) o[k] = dot3(d, m + 3 * k) * less; }

/* all triangles of a model, one after the other: 0 at the end */
typedef struct { const MeshRec *m; uint32_t block, batch, index; int have; float p[3][3]; } Tris;
static int next_tri(Tris *t) {
    const Bank *b = &extra_bank;
    for (;;) {
        if (t->block >= t->m->count) return 0;
        const BlockRec *k = &b->block[t->m->first + t->block];
        if (t->batch >= k->batches) { t->block++; t->batch = 0; t->index = 0; t->have = 0; continue; }
        const BatchRec *q = &b->batch[k->batch + t->batch];
        if (t->index >= q->count) { t->batch++; t->index = 0; t->have = 0; continue; }
        uint16_t i = b->index[q->first + t->index++]; const Corner *c = &b->corner[k->corner + (i & 0x7fff)];
        memmove(t->p[0], t->p[1], 24);
        t->p[2][0] = c->x * k->scale + k->x; t->p[2][1] = c->y * k->scale + k->y; t->p[2][2] = c->z * k->scale + k->z;
        int full = ++t->have >= 3; if (i & 0x8000) t->have = 0;
        if (full) return 1;
    }
}

static int flat_of(const Tris *t, float *n) {
    float a[3], b[3]; for (int i = 0; i < 3; i++) { a[i] = t->p[1][i] - t->p[0][i]; b[i] = t->p[2][i] - t->p[0][i]; }
    cross(n, a, b); if (dot3(n, n) < 1e-6f) return 0;
    one_long(n);
    return 1;
}

/* The triangles of each model that is solid, made ready once: sixteen in a box, so that a way that does not come near costs next to nothing */
typedef struct { float a[3], b[3], c[3], n[3]; } Flat;
typedef struct { float low[3], high[3]; const Flat *first; int count; } Box;
static struct { int model; Box *box; int boxes; Flat *flat; } hull[48]; static int hulls;

static int hull_of(int model) {
    for (int i = 0; i < hulls; i++) if (hull[i].model == model) return i;
    if (hulls == 48) return -1;
    int n = 0; float g[3]; Tris t = { .m = &extra_bank.mesh[model] };
    while (next_tri(&t)) n += flat_of(&t, g);
    Flat *f = malloc(n * sizeof *f + 4); Box *x = malloc((n / 16 + 1) * sizeof *x);
    if (!f || !x) { free(f); free(x); return -1; }
    hull[hulls].model = model; hull[hulls].box = x; hull[hulls].flat = f; hull[hulls].boxes = (n + 15) / 16;
    t = (Tris){ .m = &extra_bank.mesh[model] }; n = 0;
    while (next_tri(&t)) if (flat_of(&t, g)) {
        if (n % 16 == 0) { x[n / 16] = (Box){ { 1e9f, 1e9f, 1e9f }, { -1e9f, -1e9f, -1e9f }, f + n, 0 }; }
        Box *o = &x[n / 16]; o->count++; memcpy(f[n].a, t.p, 36); memcpy(f[n].n, g, 12); n++;
        for (int i = 0; i < 9; i++) { o->low[i % 3] = fminf(o->low[i % 3], t.p[i / 3][i % 3]); o->high[i % 3] = fmaxf(o->high[i % 3], t.p[i / 3][i % 3]); }
    }
    return hulls++;
}

static int meets(const Box *b, const float *low, const float *high) { for (int k = 0; k < 3; k++) if (low[k] > b->high[k] || high[k] < b->low[k]) return 0; return 1; }

static void open_solids(void) {
    for (int i = 0; i < hulls; i++) { free(hull[i].box); free(hull[i].flat); }
    solids = hulls = 0;
    for (uint32_t i = 0; i < things.count && solids < 160; i++) {
        const ThingRec *t = &things.r[i]; int k = t->list << 8 | t->kind;
        if (!t->parts || (k != 0x104 && k != 0x105 && k != 0x188 && k != 0x24)) continue;
        const PartRec *p = &things.part[t->first];
        if ((solid[solids].hull = hull_of(p->model)) < 0) continue;
        solid[solids].part = t->first; solid[solids++].reach = extra_bank.mesh[p->model].r * sqrtf(dot3(p->m, p->m));
    }
}

/* from a to b: how much of the way is free (1: all of it), and what the ground there looks to */
static float ray(const float *a, const float *b, float *n) {
    float mid[3] = { (a[0] + b[0]) / 2, 0, (a[2] + b[2]) / 2 }, d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, best = 1;
    int x0, x1, z0, z1;
    if (!grid.w || !cells(mid, fmaxf(fabsf(d[0]), fabsf(d[2])) / 2 + .1f, &x0, &x1, &z0, &z1)) return 1;
    int least = fmaxf(fminf(a[1], b[1]), -32000), most_ = fminf(fmaxf(a[1], b[1]), 32000);
    for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) for (const Near *i = grid.list + grid.first[z * grid.w + x], *e = grid.list + grid.first[z * grid.w + x + 1]; i < e; i++) {
        if (i->low > most_ || i->high < least) continue;
        const GroundRec *t = &ground.t[i->t]; const float *p = &ground.p[3 * t->c[0]];
        float s = dot3(d, t->n), h = (a[0] - p[0]) * t->n[0] + (a[1] - p[1]) * t->n[1] + (a[2] - p[2]) * t->n[2];
        if (s >= 0 || h < 0 || h + s * best > 0) continue;
        float f = -h / s, q[3] = { a[0] + d[0] * f, a[1] + d[1] * f, a[2] + d[2] * f };
        if (within(q, p, &ground.p[3 * t->c[1]], &ground.p[3 * t->c[2]], t->n)) { best = f; if (n) { memcpy(n, t->n, 12); one_long(n); } }
    }
    mid[1] = (a[1] + b[1]) / 2;
    for (int i = 0; i < solids; i++) {
        float m[12], less, u[3], v[3], w[3], g[3], low_[3], high_[3];
        if (!solid_at(i, mid, sqrtf(dot3(d, d)) / 2, m, &less)) continue;
        into(u, a, m, less); into(v, b, m, less); for (int k = 0; k < 3; k++) { w[k] = v[k] - u[k]; low_[k] = fminf(u[k], v[k]); high_[k] = fmaxf(u[k], v[k]); }
        const Box *x = hull[solid[i].hull].box;
        for (int y = hull[solid[i].hull].boxes; y > 0; y--, x++) if (meets(x, low_, high_)) for (const Flat *t = x->first, *te = t + x->count; t < te; t++) {
            float s = dot3(w, t->n), h = (u[0] - t->a[0]) * t->n[0] + (u[1] - t->a[1]) * t->n[1] + (u[2] - t->a[2]) * t->n[2];
            if (s > 0 ? h > 0 || h + s * best < 0 : h < 0 || h + s * best > 0) continue;
            memcpy(g, t->n, 12);
            if (s > 0) { s = -s; h = -h; for (int k = 0; k < 3; k++) g[k] = -g[k]; }
            if (h < 0 || h + s * best > 0 || s > -1e-6f) continue;
            float f = -h / s, q[3] = { u[0] + w[0] * f, u[1] + w[1] * f, u[2] + w[2] * f };
            if (!within(q, t->a, t->b, t->c, g)) continue;
            best = f; if (n) { for (int k = 0; k < 3; k++) n[k] = g[0] * m[k] + g[1] * m[3 + k] + g[2] * m[6 + k]; one_long(n); }
        }
    }
    return best;
}

/* a ball leaves the walls; what is not steeper than the ground for up_ is none */
static void leave_walls(float *p, float *v, const float *up_, float r) {
    int x0, x1, z0, z1;
    if (!grid.w || !cells(p, r, &x0, &x1, &z0, &z1)) return;
    int least = fmaxf(p[1] - r, -32000), most_ = fminf(p[1] + r, 32000);
    for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) for (const Near *i = grid.list + grid.first[z * grid.w + x], *e = grid.list + grid.first[z * grid.w + x + 1]; i < e; i++) {
        if (i->low > most_ || i->high < least) continue;
        const GroundRec *t = &ground.t[i->t]; const float *a = &ground.p[3 * t->c[0]];
        float l = sqrtf(dot3(t->n, t->n)); if (l < .5f) continue;
        float n[3] = { t->n[0] / l, t->n[1] / l, t->n[2] / l }, h = (p[0] - a[0]) * n[0] + (p[1] - a[1]) * n[1] + (p[2] - a[2]) * n[2];
        if (h < -r * .5f || h >= r || dot3(n, up_) > .5f) continue;
        float q[3] = { p[0] - n[0] * h, p[1] - n[1] * h, p[2] - n[2] * h };
        if (!within(q, a, &ground.p[3 * t->c[1]], &ground.p[3 * t->c[2]], n)) continue;
        if (v[1] > 0 && n[1] < 0 && n[1] > -.8f) { n[1] = 0; one_long(n); }     /* it slides up at what hangs over */
        add(p, n, r - h);
        float s = dot3(v, n); if (s < 0) add(v, n, -s);
    }
    for (int i = 0; i < solids; i++) {
        float m[12], less, u[3], g[3], n[3], low_[3], high_[3];
        if (!solid_at(i, p, r, m, &less)) continue;
        into(u, p, m, less); float big = 1 / sqrtf(less); const Box *x = hull[solid[i].hull].box;
        for (int k = 0; k < 3; k++) { low_[k] = u[k] - 2 * r / big; high_[k] = u[k] + 2 * r / big; }
        for (int y = hull[solid[i].hull].boxes; y > 0; y--, x++) if (meets(x, low_, high_)) for (const Flat *t = x->first, *te = t + x->count; t < te; t++) {
            memcpy(g, t->n, 12);
            float h = ((u[0] - t->a[0]) * g[0] + (u[1] - t->a[1]) * g[1] + (u[2] - t->a[2]) * g[2]);
            if (h < 0) { h = -h; for (int k = 0; k < 3; k++) g[k] = -g[k]; }
            if (h * big >= r) continue;
            for (int k = 0; k < 3; k++) n[k] = g[0] * m[k] + g[1] * m[3 + k] + g[2] * m[6 + k];
            one_long(n);
            float q[3] = { u[0] - g[0] * h, u[1] - g[1] * h, u[2] - g[2] * h };
            if (dot3(n, up_) > .5f || !within(q, t->a, t->b, t->c, g)) continue;
            if (v[1] > 0 && n[1] < 0 && n[1] > -.8f) { n[1] = 0; one_long(n); }
            add(p, n, r - h * big); into(u, p, m, less);
            float s = dot3(v, n); if (s < 0) add(v, n, -s);
        }
    }
}

/* ------------------------------------------------------------------ what is to be seen for a while */
static int model_of(const Bank *b, const char *n) { for (uint32_t i = 0; i < b->meshes; i++) if (!strcmp(b->mesh[i].name, n)) return i; return -1; }

/* sparks of the game's own list at a place; the source, or NULL */
static Jet *start(int number, const float *p, float turn_) {
    if ((uint32_t)number >= rules.sprays) return NULL;
    for (int i = 0; i < JETS; i++) {
        Jet *j = &live.jet[live.springs + live.count + i];
        if (j->on) continue;
        memset(j, 0, sizeof *j); j->s = &rules.spray[number]; j->b = &team_bank; memcpy(j->p, p, 12); j->left = j->s->times; j->turn = turn_; j->on = 1; j->once = 1;
        return j;
    }
    return NULL;
}

/* keeps the sparks going at a place, for as long as it is called each tick */
static void burn(Jet **j, int number, const float *p, const float *look_) {
    if (*j && (!(*j)->on || (*j)->s != &rules.spray[number])) *j = NULL;
    if (!*j) *j = start(number, p, 0);
    if (*j) { memcpy((*j)->p, p, 12); (*j)->left = 1; (*j)->turn = atan2f(-look_[0], -look_[2]); }
}

static Show *show(const Bank *b, int model, const float *p, const float *look_, float size, int ticks_) {
    static const float straight[3] = { 0, 1, 0 };
    if (model < 0) return NULL;
    for (unsigned i = 0; i < sizeof shows / sizeof *shows; i++) if (!shows[i].on) {
        Show *s = &shows[i]; memset(s, 0, sizeof *s);
        s->b = b; s->model = model; s->life = s->all = ticks_; s->on = 1; s->grow = 1; s->light = !strncmp(b->mesh[model].name, "ef_tornade", 10);
        stand_at(s->m, p, straight, look_);
        for (int k = 0; k < 9; k++) s->m[k] *= size;
        return s;
    }
    return NULL;
}

/* grows in its time until it reaches as far as it hits */
static Show *burst(const char *n, const float *p, const float *look_, float far, int ticks_, int turn_) {
    int k = model_of(&team_bank, n); if (k < 0) return NULL;
    Show *q = show(&team_bank, k, p, look_, .4f * far / fmaxf(team_bank.mesh[k].r, 1), ticks_);
    if (q) { q->grow = powf(2.5f, 1.f / ticks_); q->turn = turn_; }
    return q;
}

/* ------------------------------------------------------------------ hits */
static const ThingRec *mark_thing_(int i); static int spot_of(const ThingRec *t), mark_place(int i, float *p, float *r), mark_strike(const float *p, float far, int hard), flies(void); static void mark_hit(int i, int hard), begin_boss(void), soar(Body *b, uint32_t hit, float jx, float jy);        /* boss.h */
static void vanish(const ThingRec *t) { for (uint32_t k = t->first; k < t->first + t->parts; k++) things.since[k] = GONE; }
static int gone(const ThingRec *t) { return !t->parts || things.since[t->first] == GONE; }
static float number_in(const ThingRec *t, int at) { uint32_t u = (uint32_t)t->data[at] << 24 | t->data[at + 1] << 16 | t->data[at + 2] << 8 | t->data[at + 3]; float f; memcpy(&f, &u, 4); return f; }
static int short_in(const ThingRec *t, int at) { return (int16_t)(t->data[at] << 8 | t->data[at + 1]); }
static int enemy(const ThingRec *t) { return spot_of(t) >= 0 || (t->list == 0x15 && t->parts && (things.part[t->first].way == PAWN || !t->kind)); }

/* 0: it is not to be hit now */
static int place_of(const ThingRec *t, float *p, float *r) {
    if (spot_of(t) >= 0) return mark_place(spot_of(t), p, r);
    const PartRec *q = &things.part[t->first];
    if (gone(t)) return 0;
    if (q->way == PAWN) {
        const Walk *w = &live.w[(int)q->n[5]];
        if (w->ticks < 0 || w->state == HIDDEN || w->state == COMING || !w->p[0]) return 0;
        memcpy(p, w->p, 12); p[1] += 9; *r = 7;
        return 1;
    }
    memcpy(p, q->m + 9, 12);
    if (enemy(t)) { p[1] += 6 - (harm ? harm[t - things.r].low : 0); *r = 8; return 1; }
    switch (t->list << 8 | t->kind) {
    case 0x18: case 0x19: p[1] += 9; *r = 9; return 1;
    case 0x24: p[1] += 10; *r = 12; return 1;
    case 0x104: { const MeshRec *m = &extra_bank.mesh[q->model]; for (int i = 0; i < 3; i++) p[i] += m->x * q->m[i] + m->y * q->m[3 + i] + m->z * q->m[6 + i]; *r = m->r * .6f; return 1; }
    }
    return 0;
}

static void drop(const float *p, int n, float up_, float side) {
    int a = 65536 * chance();
    for (int i = 0; i < 32 && n > 0; i++) if (!loose[i].life) {
        loose[i] = (Loose){ { p[0], p[1], p[2] }, { side * fsin_of(a), up_, side * fcos_of(a) }, of_game.loose_time, 0, 0 };     /* then they are gone */
        a += 65536 * .381966f; n--;
    }
}

static void points(int n) { if (n >= 100) { team.shown = n; team.shown_ticks = 120; } team.own[team.who] += n; team.score += n; if (team.score > 9999999) team.score = 9999999; }
static void charge(int n) { if (!team.blast && !team.drain && team.gauge < 100) { team.gauge += n; if (team.gauge >= 100) { team.gauge = 100; play_sound(S_FULL, NULL); speak(team.who, V_FULL); } } }

static void more_rings(int n) {                         /* a hundred are one more life */
    int was = team.rings / 100;
    team.rings += n; if (team.rings > 999) team.rings = 999;
    charge(n);
    if (team.rings / 100 > was) { if (team.lives < 99) team.lives++; play_sound(S_LIFE, NULL); speak(team.who, V_HUNDRED); }
}

static void better(int who_) { if (team.level[who_] < 3) { team.level[who_]++; team.up_ = 15; team.up_who = who_; points(of_game.worth_full + of_game.worth_less); speak(who_, V_BETTER); } else points(of_game.worth_full); }

static void gift(int n) {
    const float *rings = &of_game.rings_a, *worth = &of_game.worth_a;      /* three of each, one after the other */
    team.gift = n; team.gift_ticks = 150; if (n < 9) speak(team.who, n == 4 || n == 6 || n == 8 ? V_BARRIER : V_ITEM);
    if (n >= 1 && n <= 3) { more_rings(rings[n - 1]); points(worth[n - 1]); }
    else if (n == 4) { team.barrier = 1; play_sound(S_BARRIER, NULL); }
    else if (n == 5) { if (team.lives < 99) team.lives++; play_sound(S_LIFE, NULL); }
    else if (n == 6) team.fast = of_game.fast_time;
    else if (n == 7) charge(100);
    else if (n == 8) team.sure = team.safe = of_game.sure_time;
    else if (n >= 9 && n <= 11) better(n == 9 ? 0 : n == 10 ? 2 : 1);
    if (n == 12) points(of_game.worth_c); else if (n > 3 && (n < 9 || n > 11)) points(of_game.worth_item);
}

static void broken(const ThingRec *t) {
    static const char *const cage[] = { "obj_boxc_x", "obj_boxc_y", "obj_boxc_z" };
    float p[3], r; if (!place_of(t, p, &r)) return;
    int kind = t->list << 8 | t->kind, wide = kind == 0x104;
    for (int i = wide ? 20 : 10; i > 0; i--) {
        char n[24]; if (wide) snprintf(n, sizeof n, "s01_koware_0%d", 1 + (i - 1) % 7);
        const Bank *b = wide ? &extra_bank : &team_bank;
        float at[3] = { p[0] + 20 * (.5f - chance()), p[1] + (wide ? 25 : 0) + 10 * (.5f - chance()), p[2] + 20 * (.5f - chance()) }, d[3] = { at[0] - p[0], 0, at[2] - p[2] };
        Show *s = show(b, model_of(b, wide ? n : cage[i % 3]), at, (float[3]){ 0, 0, 1 }, wide ? 1 : .4f, 100);
        if (!s) break;
        one_long(d); s->v[0] = d[0] * (wide ? 1.1f : .9f); s->v[2] = d[2] * (wide ? 1.1f : .9f); s->v[1] = wide ? 0 : 1 + 1.2f * chance(); s->fall = -.06f; s->turn = 8 * chance() - 4; s->spin = 8 * chance() - 4;
    }
    start(DUST, p, 0); play_sound(wide ? S_RUIN : S_CAGE, p); if (wide) points(20);
    vanish(t);
}

/* how many light blows an enemy takes: one of gold more, a flying one with a light armour less */
static int tough(const ThingRec *t) { return t->kind ? t->data[1] == 2 || t->data[1] == 3 ? of_game.pawn_gold_hard : of_game.pawn_hard : t->data[3] == 3 ? of_game.pawn_light_hard : of_game.pawn_hard; }

/* it can do nothing for a while */
static void stun(const ThingRec *t, int ticks_) {
    if (spot_of(t) >= 0) return;
    Harm *h = harm ? &harm[t - things.r] : NULL; float p[3], r;
    if (!h || !enemy(t) || !place_of(t, p, &r)) return;
    if (!h->stun && things.part[t->first].way != PAWN) {        /* one that flies falls to the ground */
        float from[3] = { p[0], p[1] + h->low, p[2] }, low[3] = { p[0], p[1] + h->low - 120, p[2] };
        h->deep = fmaxf(ray(from, low, NULL) * 120 - 10, 0);
    }
    h->stun = ticks_;
}

static void hit_it(const ThingRec *t, int hard) {
    if (spot_of(t) >= 0) { mark_hit(spot_of(t), hard); return; }
    float p[3], r; if (!place_of(t, p, &r)) return;
    if (enemy(t)) {
        if (harm) {
            Harm *h = &harm[t - things.r];
            if (hard > 0 && h->harm + hard < tough(t)) { h->harm += hard; stun(t, 30); start(PARTS, p, 0); start(8, p, 0); play_sound(S_PUNCH, p); return; }
        }
        if (hard <= 0) return;
        float low[3] = { p[0], p[1] - 9, p[2] }, top[3] = { p[0], p[1] - 1, p[2] };
        start(6, top, 0); start(2, low, 0); start(PARTS, low, 0);
        drop(top, 3, 1.4f, .5f);
        Show *s = show(&team_bank, model_of(&team_bank, "en_powcore"), top, (float[3]){ 0, 0, 1 }, 1, 100);
        if (s) { s->v[1] = 1.2f; s->fall = -.02f; s->turn = 6; s->kind = 1; }
        team.hits++; play_sound(S_GONE, top);
        if (t->kind) { int gold = t->data[1] == 2 || t->data[1] == 3; points(t->data[3] ? gold ? of_game.worth_gold : of_game.worth_king : gold ? (of_game.worth_gold + of_game.worth_king) / 2 : of_game.worth_pawn); } else points(t->data[0] ? 2 * of_game.worth_flyer : of_game.worth_flyer);
        vanish(t);
    } else if (t->kind == 0x18 || (t->kind == 0x19 && !t->list)) {
        float at[3] = { things.part[t->first].m[9], things.part[t->first].m[10] + 12.5f, things.part[t->first].m[11] };
        start(OPENED, at, 0); play_sound(t->kind == 0x19 ? S_BALLOON : S_BOX, NULL);
        gift(t->data[0]);
        vanish(t);
    } else broken(t);
}

/* hits all that is near; how many */
static int strike(const float *p, float far, int hard) {
    int n = 0;
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i]; float q[3], r;
        if (fabsf(t->p[0] - p[0]) > 400 || fabsf(t->p[2] - p[2]) > 400 || !place_of(t, q, &r) || apart(p, q) > far + r) continue;
        if (!hard && enemy(t)) stun(t, NUMB); else hit_it(t, hard);
        n++;
    }
    return n + mark_strike(p, far, hard ? hard : 1);
}

/* the nearest that can be hit, before the figure. far: how far the search goes, to the edge of what is found; flat: how far up and down, then far counts along the ground; wide: cosine */
static const ThingRec *prey(const Body *b, float far, float flat, float wide, float *at) {
    const ThingRec *best = NULL; float least = 1e9f;
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i]; float q[3], r;
        if (fabsf(t->p[0] - b->p[0]) > 500 || fabsf(t->p[2] - b->p[2]) > 500 || t->kind == 4 || (t->list << 8 | t->kind) == 0x104 || !place_of(t, q, &r)) continue;
        float d[3] = { q[0] - b->p[0], q[1] - b->p[1] - 5, q[2] - b->p[2] };
        if (d[1] > 48 || (flat > 0 && fabsf(d[1]) > flat)) continue;
        if (flat > 0) d[1] = 0;
        float l = sqrtf(dot3(d, d));
        if (l < far + r && l < least && dot3(d, b->look) > wide * l) { least = l; best = t; memcpy(at, q, 12); }
    }
    for (int i = 0; i < 8; i++) {                       /* a boss */
        float q[3], r; if (!mark_place(i, q, &r)) continue;
        float d[3] = { q[0] - b->p[0], q[1] - b->p[1] - 5, q[2] - b->p[2] }; if (d[1] > 60 || (flat > 0 && fabsf(d[1]) > flat + r)) continue;
        if (flat > 0) d[1] = 0;
        float l = sqrtf(dot3(d, d)); if (l < far + r && l < least && dot3(d, b->look) > wide * l) { least = l; best = mark_thing_(i); memcpy(at, q, 12); }
    }
    return best;
}

static void lead(int who_) {                            /* another one goes ahead */
    Body x = team.b[team.who];
    team.who = who_; team.veil = 0;
    Body *b = &team.b[who_];
    play_sound(S_OTHER, NULL); speak(who_, V_LEADS); team.swap = 22;      /* they roll up and change places */
    *b = x; b->state = x.ground ? RUNNING : AIR; b->act = x.ground ? I_IDLE : I_FALL;
}

static struct { float eye[3], at[3], turn, high; const CamRec *now; int ramp, fresh; } cam;      /* ramp: how long it has been on its way to where this place wants it */

static void place_team(const float *p, const float *look_) {
    for (int i = 0; i < 3; i++) {
        Body *b = &team.b[i]; memset(b, 0, sizeof *b); memcpy(b->p, p, 12); b->up[1] = 1; memcpy(b->look, look_, 12); b->look[1] = 0; one_long(b->look); b->state = AIR; b->act = I_FALL; b->was = -1;
        int k = (i - team.who + 3) % 3; float side[3]; cross(side, b->look, b->up); add(b->p, side, k == 1 ? 15 : k ? -15 : 0);
    }
    team.steps = 0; team.still = team.veil = 0; team.runs = memcmp(p, team.begin, 12) ? 0 : team.run;
    if (team.runs) for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) team.b[i].v[k] = team.b[i].look[k] * rules.n[team.who][TOP];       /* they come running */
    team.lock = team.used = team.way = team.blast = team.cannon = team.falls = 0; team.flash = 0; team.yaw = atan2f(look_[0], look_[2]);
    memcpy(team.back, p, 12); memcpy(team.back_look, team.b[0].look, 12);
    cam.fresh = 1;
}

/* the last checkpoint; without a life left all begins anew */
static void anew(void) {
    for (uint32_t i = 0; i < things.parts; i++) things.since[i] = -1;
    for (uint32_t i = 0; i < live.count; i++) live.w[i].ticks = -1;
    if (harm) memset(harm, 0, things.count * sizeof *harm);
    begin_boss();
    team.score = team.hits = team.gauge = team.check = team.clock = team.drain = team.won = team.gift_ticks = 0; memset(team.level, 0, sizeof team.level); memset(team.own, 0, sizeof team.own); memset(team.took, 0, sizeof team.took);
}

static void lost_(void) {
    if (team.won) return;
    float p[3], l[3];
    if (--team.lives < 0) {
        anew(); team.lives = 3;
        memcpy(team.back, team.begin, 12); memcpy(team.back_look, team.begin_look, 12);
    }
    memcpy(p, team.back, 12); memcpy(l, team.back_look, 12);
    for (uint32_t i = 0; i < things.parts; i++) if (things.part[i].way == RUIN && things.part[i].n[0] > 0) things.since[i] = -1;       /* what sank behind the team is up again */
    begin_boss(); place_team(p, l); team.rings = 0; team.barrier = 0; team.fast = team.sure = 0; team.safe = of_game.lost_safe; play_sound(S_HURT, NULL); speak(team.who, V_LOST);
}

static void hurt(const float *from) {
    Body *b = &team.b[team.who];
    if (team.safe || team.blast) return;
    float d[3] = { b->p[0] - from[0], 0, b->p[2] - from[2] }; one_long(d);
    team.safe = 140; team.way = 0; team.veil = 0; play_sound(S_HURT, NULL);
    if (team.barrier) { team.barrier = 0; return; }
    if (!team.rings) { lost_(); return; }
    float p[3] = { b->p[0], b->p[1] + 6, b->p[2] };
    drop(p, team.rings < 18 ? team.rings : 18, 2, .5f); play_sound(S_RINGS, NULL); team.rings = 0;
    speak(team.who, V_HURT);
    b->state = HURT; b->ticks = 0; b->ground = 0; b->act = I_HURT;
    for (int i = 0; i < 3; i++) b->v[i] = d[i] * 1.2f;
    b->v[1] = 1.2f;
}

/* ------------------------------------------------------------------ shots */
static void fire(const float *from, const float *to, float speed, int mine) {
    for (int i = 0; i < 32; i++) if (!shot[i].state) {
        Shot *s = &shot[i]; memset(s, 0, sizeof *s);
        float d[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] }; one_long(d);
        memcpy(s->p, from, 12); for (int k = 0; k < 3; k++) s->v[k] = d[k] * speed;
        play_sound(mine ? S_THUNDER : S_GATHER, mine ? NULL : from);
        s->charge = mine ? 0 : 15; s->grow = 1; s->state = 1; s->mine = mine;
        return;
    }
}

/* where the shots of a pawn come from, and off they go */
static void muzzle(const ThingRec *t, const WalkRec *r, const Walk *w) {
    static float bones[BONES][12]; float m[12], p[3];
    const PartRec *q = &things.part[t->first]; const MeshRec *mesh = &extra_bank.mesh[q->model]; int k = r->motion[M_CANNON];
    about_y(m, ((w->a + 32768) & 65535) * (360 / 65536.f), w->p[0], w->p[1], w->p[2]);
    memcpy(p, w->p, 12); p[1] += 12; p[0] += 12 * fsin_of(w->a); p[2] += 12 * fcos_of(w->a);
    if (k && fits(mesh, &extra_bank.motion[k - 1])) {
        pose(&extra_bank, mesh, &extra_bank.motion[k - 1], fminf(w->at, extra_bank.motion[k - 1].length), bones);
        if (bone_at(&extra_bank, mesh, 1002, m, p)) { p[0] += 10 * fsin_of(w->a); p[2] += 10 * fcos_of(w->a); }
    }
    float to[3] = { who[0], who[1] + (team.on ? 5 : 0), who[2] };
    fire(p, to, fminf(fmaxf(number_in(t, 0x14), .5f), 8), 0);
}

static void shots(void) {
    float c[3] = { who[0], who[1] + 5, who[2] };
    for (int i = 0; i < 32; i++) {
        Shot *s = &shot[i]; if (!s->state) continue;
        if (team.still && !s->mine) continue;
        s->roll += 0x800;
        if (s->state == 2) { if (s->grow < 25) s->grow++; else if ((s->fade -= .05f) <= 0) s->state = 0; continue; }
        if (s->charge > .5f) { s->charge *= of_game.shot_gathers; if (s->charge <= .5f) play_sound(S_SHOT, s->p); continue; }       /* it gathers first */
        float was[3], n[3]; memcpy(was, s->p, 12);
        if (s->mine && team.prey) { float d[3] = { team.prey_at[0] - s->p[0], team.prey_at[1] - s->p[1], team.prey_at[2] - s->p[2] }; one_long(d); for (int k = 0; k < 3; k++) s->v[k] = d[k] * 5.5f; }
        add(s->p, s->v, 1); s->grow = fminf(s->grow + .1f, 1.4f); s->life++;
        int burst = s->mine ? s->life > 66 || strike(s->p, 6.5f, 0) : 0;
        if (!s->mine && team.on && apart(s->p, c) < 7.5f) { burst = 1; if (team.b[team.who].state != WHIRL) hurt(was); }
        if (s->life > (s->mine ? 0 : 20) && ray(was, s->p, n) < 1) { memcpy(s->p, was, 12); burst = 1; }
        if (burst) {
            if (s->mine) { Show *q = show(&team_bank, model_of(&team_bank, "ef_tshoot_hita"), s->p, (float[3]){ 0, 0, 1 }, 1, 24); if (q) q->grow = 1.03f; start(8, s->p, 0); }
            s->state = 2; s->grow = 5; s->fade = 1;
        } else if (apart(s->p, c) > of_game.shot_far) s->state = 0;
    }
}

/* ------------------------------------------------------------------ the figure */
static float turn_to(float *a, const float *b, float most) {    /* both one long; the angle that is left */
    float c = fminf(fmaxf(dot3(a, b), -1), 1), g = acosf(c);
    if (g <= most) { memcpy(a, b, 12); return 0; }
    float side[3] = { b[0] - a[0] * c, b[1] - a[1] * c, b[2] - a[2] * c };
    if (dot3(side, side) < 1e-6f) { side[0] = -a[2]; side[1] = 0; side[2] = a[0]; }
    one_long(side);
    float k = fcos(most), s = fsin(most);
    for (int i = 0; i < 3; i++) a[i] = a[i] * k + side[i] * s;
    one_long(a);
    return g - most;
}

/* three big rings: each of the team can take one of them, it drives on, and who has all three gets ten rings */
static void big_ones(const ThingRec *t, Body *b) {
    int left_ = 0, number = t - things.r + 1;
    for (uint32_t k = t->first; k + 1 < t->first + t->parts; k += 2) {
        const float *m = things.part[k].m;
        for (int i = 0; i < 3 && things.since[k] != GONE; i++) {
            float c[3] = { team.b[i].p[0], team.b[i].p[1] + 5, team.b[i].p[2] };
            if (team.took[i] == number || apart(c, m + 9) > 16) continue;
            team.took[i] = number; team.took_at = team.clock; things.since[k] = things.since[k + 1] = GONE;
            points(20); charge(i == team.who ? 3 : 4); play_sound(i ? i == 1 ? S_BIG2 : S_BIG3 : S_BIG, NULL); start(rules.sprays - 1, m + 9, 0);
            if (i == team.who && b->state != HURT && !team.way) {
                float n[3] = { m[6], m[7], m[8] }; one_long(n); if (n[0] * fsin_of(t->turn[1]) + n[2] * fcos_of(t->turn[1]) < 0) for (int j = 0; j < 3; j++) n[j] = -n[j];
                float s = number_in(t, 4) + 5; if (s > sqrtf(dot3(b->v, b->v))) for (int j = 0; j < 3; j++) b->v[j] = n[j] * fminf(s, 16);
                if (about(n[0], n[2]) > .3f) { b->look[0] = n[0]; b->look[1] = 0; b->look[2] = n[2]; one_long(b->look); }
                team.lock = short_in(t, 2);
            }
        }
        if (things.since[k] != GONE) left_++;
    }
    if (left_ && (team.took[0] == number || team.took[1] == number || team.took[2] == number)) {       /* who is slow does not get the rest */
        int late = team.clock - team.took_at;
        if (late == 55) play_sound(S_ALL_BIG, NULL);
        if (late >= 170) vanish(t);
    }
    if (left_ || !t->parts || team.given == number) return;
    if (team.took[0] == number && team.took[1] == number && team.took[2] == number) { team.given = number; gift(2); }
}

/* who flies lifts the others: he is above the fast one, and the strong one is below */
static int stacked(void) { return team.who == 1 && !team.way && !team.cannon && !team.blast && team.b[1].state != HURT; }

/* each of them has a spring sound of its own. One below the other only the lowest is on a single spring; one behind the other they come down on it one by one */
static void spring_sound(int three) {
    static const uint8_t own[] = { S_SPRING, S_SPRING_B, S_SPRING_C };
    play_sound(own[!three && stacked() ? 2 : team.who], NULL);
    if (three) play_sound(S_THREE, NULL); else if (!team.who) team.echo = 6;
}

static void touch(Body *b) {
    float c[3] = { b->p[0] + b->up[0] * 5, b->p[1] + b->up[1] * 5, b->p[2] + b->up[2] * 5 };
    const float dash[] = { 1, of_game.dash_b, of_game.dash_c, of_game.dash_c };      /* homing in gets harder with the levels */
    int curled = (b->state == AIR && team.jumped) || b->state == HOMING || b->state == DUNK || team.sure, hard = team.sure ? of_game.sure_hard : b->state == HOMING ? dash[team.level[0]] : of_game.fist_hard;
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i]; int kind = t->list << 8 | t->kind; float q[3], r;
        if (fabsf(t->p[0] - c[0]) > 600 || fabsf(t->p[2] - c[2]) > 600 || !t->parts) continue;
        const PartRec *p = &things.part[t->first]; const float *m = p->m;
        if (kind == 3) {
            for (uint32_t k = t->first; k < t->first + t->parts; k++) {
                const PartRec *g = &things.part[k];
                if (g->shadow || things.since[k] == GONE || fabsf(g->m[9] - c[0]) > 9.5f || fabsf(g->m[11] - c[2]) > 9.5f || fabsf(g->m[10] + 4.5f - c[1]) > 11.5f) continue;
                float at[3] = { g->m[9], g->m[10] + 4.5f, g->m[11] };
                for (uint32_t j = k; j < t->first + t->parts; j++) if (things.part[j].m[9] == g->m[9] && things.part[j].m[11] == g->m[11]) things.since[j] = GONE;
                start(rules.sprays - 1, at, 0); more_rings(1); points(10); play_sound(S_RING, NULL);
            }
            continue;
        }
        if (kind == 0x0d) { big_ones(t, b); continue; }
        if (gone(t)) continue;
        memcpy(q, m + 9, 12);
        float d[3] = { c[0] - q[0], c[1] - q[1], c[2] - q[2] }, up_ = dot3(d, m + 3) / fmaxf(dot3(m + 3, m + 3), .01f), far = sqrtf(dot3(d, d));
        if ((kind == 1 || kind == 2) && far < (kind == 1 ? 12 : 10 + 10 * (fminf(fmaxf(number_in(t, 4), -1), 2) + 1)) && up_ > -2 && dot3(b->v, m + 3) <= .5f) {
            float n[3] = { m[3], m[4], m[5] }; one_long(n);
            float hard = number_in(t, 0);
            if (kind == 2) {                            /* three springs throw straight up, and give what they hold once all three were on them */
                n[0] = n[2] = 0; n[1] = 1; hard = fminf(fmaxf(hard, -5), 10) + 5;
                b->look[0] = m[6]; b->look[1] = 0; b->look[2] = m[8]; one_long(b->look);
                if (t->data[10] && team.given != (int)i + 1) { team.given = i + 1; team.later = t->data[10]; team.later_ticks = 55; }
                float side[3] = { m[0], m[1], m[2] }; one_long(side); for (int k = -1; k < 2; k++) { float s[3]; memcpy(s, q, 12); add(s, side, 20 * k); add(s, n, 4); start(8, s, 0); }
            }
            spring_sound(kind == 2);
            memcpy(b->p, q, 12); add(b->p, n, 5);
            for (int k = 0; k < 3; k++) b->v[k] = n[k] * hard;
            team.way = 0; team.falls = kind == 2; team.lock = short_in(t, kind == 1 ? 4 : 8); b->state = AIR; b->ground = 0; b->act = kind == 2 ? I_BALL : I_SPRING; team.jumped = team.used = 0;
            float l[3] = { n[0], 0, n[2] }; if (dot3(l, l) > .05f) { one_long(l); memcpy(b->look, l, 12); }
            return;
        }
        if (kind == 0x0b && b->ground && fabsf(d[0]) < 15 && fabsf(d[2]) < 15 && fabsf(d[1]) < 15 && !team.lock) {
            float n[3] = { -m[6], -m[7], -m[8] }; one_long(n);
            for (int k = 0; k < 3; k++) b->v[k] = n[k] * number_in(t, 0);
            memcpy(b->look, n, 12); team.lock = short_in(t, 4); play_sound(S_PANEL, NULL);
        }
        if (kind == 0x0c && far < 17 && !team.lock) {
            float n[3] = { m[6], m[7], m[8] }; one_long(n);
            memcpy(b->p, q, 12); for (int k = 0; k < 3; k++) b->v[k] = n[k] * number_in(t, 0);
            float l[3] = { n[0], 0, n[2] }; one_long(l); memcpy(b->look, l, 12);
            team.falls = 0; team.lock = short_in(t, 4); b->state = AIR; b->ground = 0; b->act = I_SPRING; team.used = team.jumped = team.way = 0; play_sound(S_DASHRING, NULL);
        }
        if (kind == 0x0f && b->ground && !team.lock) {  /* a ramp: it throws ahead and up, and nobody steers for a while */
            float n[3] = { -m[6], 0, -m[8] }; one_long(n);
            float go = (b->p[0] - q[0]) * n[0] + (b->p[2] - q[2]) * n[2], side = (b->p[0] - q[0]) * n[2] - (b->p[2] - q[2]) * n[0];
            if (go > -6 && go < 48 && fabsf(side) < 21 && fabsf(b->p[1] - q[1]) < 22 && dot3(b->v, n) > 0) {
                for (int k = 0; k < 3; k++) b->v[k] = n[k] * (fminf(fmaxf(number_in(t, 0), -5), 20) + 5);
                b->v[1] = fminf(fmaxf(number_in(t, 4), -5), 20) + 5; memcpy(b->look, n, 12);
                team.lock = short_in(t, 8); team.falls = 1; b->state = AIR; b->ground = 0; b->act = I_SPRING; b->p[1] += 3; team.used = team.jumped = team.way = 0; play_sound(S_PANEL, NULL);
                return;
            }
        }
        if (kind == 0x10 && !team.cannon && !team.way_rest && far < 34) {      /* a cannon: all go in, it turns to where the first one wants to go, and shoots */
            team.cannon = i + 1; team.loaded = 0; play_sound(S_LOAD, q);
            return;
        }
        if (kind == 0x0e && far < 17 && team.check != (int)i + 1) {      /* it makes the first one better */
            team.check = i + 1; memcpy(team.back, q, 12); team.back[1] += 4; memcpy(team.back_look, b->look, 12); team.back_look[1] = 0; one_long(team.back_look);
            better(team.who); play_sound(S_CHECK, NULL);
            float c2[3] = { q[0], q[1] + 8, q[2] }; start(8, c2, 0); start(rules.sprays - 1, c2, 0);
            Show *f = show(&team_bank, model_of(&team_bank, "ef_tornado_ring"), c2, b->look, .3f, 40); if (f) { f->turn = 7; f->grow = 1.05f; }
        }
        if (kind == 0x1b && !t->data[0] && far < 24 && !team.won) { team.won = 1; play_sound(S_GOAL, NULL); }
        if (!place_of(t, q, &r)) continue;
        float dist = apart(c, q);
        if (enemy(t)) {
            if (dist < r + (curled ? team.who ? 6 : 10 : 4)) {
                if (!curled) { if (!(harm && harm[i].stun)) hurt(q); continue; }
                hit_it(t, hard);
                if (!b->ground && b->state != DUNK && b->state != FLYING) { b->v[0] *= .3f; b->v[2] *= .3f; b->v[1] = 1.5f; b->state = AIR; team.jumped = 1; team.used = 0; b->act = I_BALL; }
            } else if (p->way == PAWN) {                /* the lance goes before it */
                const Walk *w = &live.w[(int)p->n[5]];
                if (!(harm && harm[i].stun) && w->state == RUSH && (w->motion == M_AT || w->motion == M_ATRUN)) {
                    float tip[3] = { w->p[0] + 15 * fsin_of(w->a), w->p[1] + 9, w->p[2] + 15 * fcos_of(w->a) };
                    if (apart(tip, c) < 9) hurt(q);
                }
            }
        } else if (dist < r + 5) {
            if (curled || kind == 0x19) { hit_it(t, hard); if (curled && !b->ground && kind != 0x19) { b->v[1] = 1.2f; b->state = AIR; team.used = 0; } }
            else if (kind == 0x18) { float o[3] = { c[0] - q[0], 0, c[2] - q[2] }; one_long(o); float in = dot3(b->v, o); if (in < 0) add(b->v, o, -in); add(b->p, o, fmaxf(r + 5 - dist, 0) * .5f); }
        }
    }
    if (curled && !b->ground && b->state != DUNK && mark_strike(c, team.who ? 6 : 8, hard)) { b->v[0] *= -.4f; b->v[2] *= -.4f; b->v[1] = 1.6f; b->state = AIR; team.jumped = 1; team.used = 0; b->act = I_BALL; }
    for (int i = 0; i < 32; i++) if (loose[i].life && loose[i].life < of_game.loose_time - 30 && apart(loose[i].p, c) < 10) { start(rules.sprays - 1, loose[i].p, 0); loose[i].life = 0; more_rings(1); points(10); play_sound(S_RING, NULL); }
}

static void scattered(void) {
    for (int i = 0; i < 32; i++) {
        Loose *l = &loose[i]; if (!l->life) continue;
        l->life--; l->roll += 6;
        if (!l->ground) l->v[1] -= of_game.loose_fall;
        float to[3] = { l->p[0] + l->v[0], l->p[1] + l->v[1] - 1, l->p[2] + l->v[2] }, from[3] = { l->p[0], l->p[1] + 2, l->p[2] }, n[3];
        float f = ray(from, to, n);
        add(l->p, l->v, 1);
        if (f < 1 && n[1] > .3f) {
            for (int k = 0; k < 3; k++) l->p[k] = from[k] + (to[k] - from[k]) * f;
            l->p[1] += 1;
            l->v[0] *= of_game.loose_slide; l->v[2] *= of_game.loose_slide; l->v[1] *= -of_game.loose_up;
            if (fabsf(l->v[1]) < .15f) { l->ground = 1; l->v[1] = 0; }
        }
    }
    for (unsigned i = 0; i < sizeof shows / sizeof *shows; i++) {
        Show *s = &shows[i]; if (!s->on) continue;
        if (!s->life--) { s->on = 0; continue; }
        if (s->kind == 1 && team.on && s->life < 60) {  /* what is left of an enemy flies to the team */
            float d[3] = { who[0] - s->m[9], who[1] + 5 - s->m[10], who[2] - s->m[11] };
            if (dot3(d, d) < 60) { start(8, s->m + 9, 0); s->on = 0; continue; }
            one_long(d); for (int k = 0; k < 3; k++) s->v[k] = d[k] * 4;
        } else s->v[1] += s->fall;
        add(s->m + 9, s->v, 1);
        float a[12], b[12]; about_y(a, s->turn, 0, 0, 0);
        float c = fcos(s->spin * F_PI / 180), g = fsin(s->spin * F_PI / 180), x[12] = { 1, 0, 0, 0, c, g, 0, -g, c, 0, 0, 0 };
        mix(b, x, a); mix(a, b, s->m); memcpy(s->m, a, 48);
        if (s->grow != 1) for (int k = 0; k < 9; k++) s->m[k] *= s->grow;
    }
}

static void bodies(Body *b) {                           /* the others follow on the way of the first */
    Step *s = &team.step[team.steps++ % BEHIND];
    memcpy(s->p, b->p, 12); memcpy(s->look, b->look, 12); memcpy(s->up, b->up, 12); s->act = b->act;
    int n = 0, one = stacked(), beside = team.who == 2 && !team.way;
    for (int i = 0; i < 3; i++) if (i != team.who) {
        Body *f = &team.b[i]; uint32_t late = 0, most_ = team.steps < BEHIND ? team.steps - 1 : BEHIND - 1; float back_ = 13 * ++n; if (one) back_ = 0; else if (beside) back_ = 7;
        for (const Step *a = s; late < most_ && late < 4u * n + 20 && back_ > 0; late++) { const Step *c = &team.step[(team.steps - 2 - late) % BEHIND]; back_ -= apart(a->p, c->p); a = c; }
        const Step *q = &team.step[(team.steps - 1 - late) % BEHIND]; float side[3], to[3];
        cross(side, q->look, q->up); memcpy(to, q->p, 12); if (q->act != I_RAIL) add(to, side, one ? 0 : beside ? i ? 21 : -21 : n == 1 ? 7 : -7);
        float from[3] = { to[0] + q->up[0] * 7, to[1] + q->up[1] * 7, to[2] + q->up[2] * 7 }, down[3] = { to[0] - q->up[0] * 7, to[1] - q->up[1] * 7, to[2] - q->up[2] * 7 };
        float g = ray(from, down, NULL);
        int walks = q->act <= I_TOP || q->act == I_BRAKE;
        if (g < 1 && walks) for (int k = 0; k < 3; k++) to[k] = from[k] + (down[k] - from[k]) * g;
        else if (walks) { memcpy(to, q->p, 12); add(to, q->look, -5 * n); }     /* there is no ground beside */
        float near = apart(f->p, to);
        for (int k = 0; k < 3; k++) f->p[k] += (to[k] - f->p[k]) * (near > 200 ? 1 : .35f + fminf(near * .01f, .3f));
        memcpy(f->look, q->look, 12); memcpy(f->up, q->up, 12); f->act = b->ground && q->act == I_ATTACK ? I_IDLE : q->act == I_HOMING || q->act == I_ATTACK || q->act == I_FLY || q->act == I_GLIDE ? (i == 1 && !b->ground ? I_FLY : I_FALL) : q->act;
        if (b->ground && f->act >= I_HOMING && f->act != I_BRAKE && f->act != I_RAIL) f->act = I_IDLE;
    }
}

/* ------------------------------------------------------------------ loops and other ways that lead by themselves */
/* where a way is after so many units: the place, what is up there, and along */
static void on_way(const WayRec *w, float far, int back_, float *p, float *up_, float *along) {
    const WayPoint *q = &lead_.point[w->first]; uint32_t i = 0;
    while (i + 2 < w->count && q[i + 1].at <= far) i++;
    float t = (far - q[i].at) / fmaxf(q[i + 1].at - q[i].at, .01f);
    for (int k = 0; k < 3; k++) { p[k] = q[i].p[k] + (q[i + 1].p[k] - q[i].p[k]) * t; up_[k] = q[i].up[k] + (q[i + 1].up[k] - q[i].up[k]) * t; along[k] = q[i + 1].p[k] - q[i].p[k]; }
    if (back_) for (int k = 0; k < 3; k++) along[k] = -along[k];
    one_long(along); add(up_, along, -dot3(up_, along)); one_long(up_);
}

/* a loop begins to lead when it is nearer than 40, one way or the other; a rail catches who comes down on it */
static void enter_way(Body *b, const float *n) {
    float least = 40;
    if (team.way_rest > 0) { team.way_rest--; return; }
    int runs = b->ground && b->state == RUNNING && dot3(b->v, b->v) > n[RUNS] * n[RUNS], falls = b->state != HURT && b->state != HOMING && b->v[1] <= .5f;
    if (!runs && !falls) return;
    for (uint32_t i = 0; i < lead_.ways; i++) {
        const WayRec *w = &lead_.way[i]; const WayPoint *q = &lead_.point[w->first]; int rail = w->rail > 0;
        if (rail ? !falls : !runs) continue;
        if (fabsf(q->p[0] - b->p[0]) > w->length + 40 || fabsf(q->p[2] - b->p[2]) > w->length + 40) continue;
        for (uint32_t k = 0; k + 1 < w->count; k++) {
            float d[3], e[3]; for (int j = 0; j < 3; j++) { d[j] = q[k + 1].p[j] - q[k].p[j]; e[j] = b->p[j] - q[k].p[j]; }
            float t = dot3(d, e) / fmaxf(dot3(d, d), .01f); if (t < 0 || t > 1) continue;
            int back_ = dot3(d, b->v) < 0; float at = q[k].at + (q[k + 1].at - q[k].at) * t; if ((back_ ? at : w->length - at) < (rail ? 2 : 60)) continue;
            add(e, d, -t); float l = sqrtf(dot3(e, e));
            if (rail && (about(e[0], e[2]) > 4 || e[1] < -8 || e[1] > 13.5f)) continue;
            if (l >= least) continue;
            least = l; team.way = i + 1; team.way_back = back_; team.way_at = at; memcpy(team.way_off, e, 12);
        }
    }
    if (!team.way) return;
    team.rail = lead_.way[team.way - 1].rail > 0;
    if (team.rail) { b->ticks = 0; memset(team.way_off, 0, 12); team.jumped = team.used = team.held = 0; play_sound(S_ON_RAIL, NULL); speak(team.who, V_RAIL); } else play_sound(S_LOOP, NULL);
}

/* on a rail: down it gets faster, more so for who ducks (X), up slower; a push at the start */
static void grind(Body *b, const float *n, uint32_t held, uint32_t hit) {
    const WayRec *w = &lead_.way[team.way - 1]; float s = sqrtf(dot3(b->v, b->v)), p[3], along[3]; int ducks = !!(held & CONT_X);
    on_way(w, team.way_at, team.way_back, p, b->up, along);
    if (hit & CONT_X) { if (!team.who && s < 1.4f * n[DASH]) s += 2.8f; else if (team.who && s < n[DASH]) s += 1.8f; }
    s -= n[WEIGHT] * along[1] * (along[1] < 0 ? ducks ? of_game.rail_down : of_game.rail_down_stand : ducks ? of_game.rail_up : 1);
    s = fminf(s, ducks ? team.who ? of_game.rail_slow : of_game.rail_fast : fmaxf(of_game.rail_stand, s * .985f));
    if (s < 0) { s = -s; team.way_back = !team.way_back; }
    team.way_at += team.way_back ? -s : s;
    int over = team.way_at >= w->length || team.way_at <= 0;
    on_way(w, fminf(fmaxf(team.way_at, 0), w->length), team.way_back, p, b->up, along);
    memcpy(b->p, p, 12); for (int i = 0; i < 3; i++) b->v[i] = along[i] * s;
    memcpy(b->look, along, 12); b->act = I_RAIL; b->state = RUNNING; b->ground = 1;
    if (b->ticks++ % 20 == 0) play_sound(s > 6 ? S_FAST_RAIL : S_RAIL, NULL);
    if (b->ticks % 3 == 0) start(PARTS, b->p, 0);
    if (hit & CONT_A) { add(b->v, (float[3]){ 0, 1, 0 }, n[JUMP]); b->act = I_BALL; team.held = 24; team.jumped = 1; over = 1; play_sound(S_JUMP, NULL); }
    if (over) { b->ground = 0; b->state = AIR; if (b->act == I_RAIL) { b->act = I_FALL; team.jumped = 0; } b->ticks = 0; b->p[1] += 1; team.used = 0; team.way = 0; team.way_rest = 12; }
}

/* a tick of it; the speed stays, but is enough to come round */
static void led(Body *b, const float *n, uint32_t hit, float push) {
    const WayRec *w = &lead_.way[team.way - 1]; float s = sqrtf(dot3(b->v, b->v)), top = n[TOP] + (team.fast ? 1.5f : 0), p[3], along[3];
    if (s < top) s = fminf(s + n[QUICK] * (.3f + .7f * push), top);
    s = fmaxf(s, 1.2f * n[DASH]); team.way_at += team.way_back ? -s : s;
    int over = team.way_at >= w->length || team.way_at <= 0;
    on_way(w, fminf(fmaxf(team.way_at, 0), w->length), team.way_back, p, b->up, along);
    for (int i = 0; i < 3; i++) { team.way_off[i] *= .9f; b->p[i] = p[i] + team.way_off[i]; b->v[i] = along[i] * s; }
    memcpy(b->look, along, 12); b->act = s < n[RUSHES] ? I_MID : I_TOP; b->state = RUNNING; b->ground = 1;
    if (hit & CONT_A) { add(b->v, b->up, n[JUMP]); b->ground = 0; b->state = AIR; b->act = I_BALL; b->ticks = 0; team.held = 24; team.jumped = 1; team.used = 0; over = 1; play_sound(S_JUMP, NULL); }
    if (over) {
        float from[3], low[3]; memcpy(from, b->p, 12); add(from, b->up, 6); memcpy(low, b->p, 12); add(low, b->up, -6);
        team.way = 0; team.way_rest = 60;
        if (b->ground && ray(from, low, NULL) == 1) { b->ground = 0; b->state = AIR; b->act = I_FALL; b->ticks = 0; team.jumped = 0; }
    }
}

/* the fast one becomes light and flies from one to the next: 14 a tick, for at most 180 ticks, in bends that get tighter for half a second and then begin anew. Then it jumps back, 50 high */
static void light(Body *f, const float *home, int t) {
    static const ThingRec *been[24]; static int beens, back_, all; static float v[3];
    if (t == 0) { beens = back_ = 0; memset(v, 0, 12); }
    if (t < 10) { f->act = I_BALL; return; }
    if (!back_) {
        const ThingRec *best = NULL; float least = 1e9f, to[3] = { 0 }, q[3], l;
        for (int turn_ = 0; turn_ < 2 && !best && t <= 170; turn_++) {      /* when it was with all of them it begins again */
            for (uint32_t i = 0; i < things.count; i++) {
                const ThingRec *e = &things.r[i]; int k = 0; while (k < beens && been[k] != e) k++;
                if (k == beens && enemy(e) && fabsf(e->p[0] - home[0]) < 1000 && fabsf(e->p[2] - home[2]) < 1000 && place_of(e, q, &l) && apart(q, home) < BLAST_FAR && (l = apart(q, f->p)) < least) { least = l; best = e; memcpy(to, q, 12); }
            }
            if (!best) beens = 0;
        }
        if (best) {
            float d[3] = { to[0] - f->p[0], to[1] - f->p[1], to[2] - f->p[2] }, s = fminf(1.5f + .3f * ((t - 10) % 30), 9), fast = 16 - .12f * (t % 30);
            if (least < 15 && beens < 24) { been[beens++] = best; start(8, to, 0); play_sound(S_HOMING, NULL); speak(0, V_ATTACK); }
            one_long(d);
            for (int i = 0; i < 3; i++) v[i] = v[i] * (9 - s) + d[i] * fast * s;
            one_long(v); for (int i = 0; i < 3; i++) { v[i] *= 13; f->p[i] += v[i]; }
            memcpy(f->look, v, 12); f->look[1] = 0; one_long(f->look); f->act = I_HOMING;
            if (t % 4 == 0) { Show *q2 = show(&team_bank, model_of(&team_bank, "ef_dush"), f->p, f->look, .8f, 14); if (q2) memcpy(q2->v, v, 12); }
            return;
        }
        float g = rules.n[0][WEIGHT], up_ = sqrtf(2 * g * 45), down = fmaxf(f->p[1] + 45 - home[1], 0);
        back_ = all = up_ / g + sqrtf(2 * down / g) + 1; v[1] = up_; for (int i = 0; i < 3; i += 2) v[i] = (home[i] - f->p[i]) / all;
        f->act = I_BALL; play_sound(S_JUMP, NULL);
    }
    if (back_ > 1) { back_--; add(f->p, v, 1); v[1] -= rules.n[0][WEIGHT]; if (f->p[1] < home[1] && v[1] < 0) f->p[1] = home[1]; } else { memcpy(f->p, home, 12); f->act = I_IDLE; }
}

/* the others are still on their way back from where they were thrown */
static int away(void) { for (int i = 0; i < 32; i++) if (shot[i].mine && shot[i].state) return 1; return 0; }

#include "arms.h"

/* the attack of all three */
static void blast(Body *b) {
    if (team_no) { other_blast(b); return; }
    static const float high[] = { 5, 7, 9.2f, 11.5f, 14.5f, 16.5f };
    int t = ++team.blast;
    if (t == 1) { memcpy(team.blast_at, b->p, 12); memcpy(team.blast_look, b->look, 12); play_sound(S_TEAM, NULL); start(8, b->p, 0); speak(0, V_TEAM); }
    const float *c = team.blast_at;
    for (int i = 0; i < 3; i++) team.b[i].v[0] = team.b[i].v[1] = team.b[i].v[2] = 0;
    if (t == BLAST_RINGS) for (int i = 0; i < 6; i++) {
        float p[3] = { c[0], c[1] + high[i], c[2] };
        Show *q = show(&team_bank, model_of(&team_bank, "ef_tornado_ring"), p, b->look, .35f + .06f * i, BLAST_OFF - BLAST_RINGS); if (q) q->turn = i & 1 ? -16 : 16;
    }
    if (t < BLAST_OFF) { for (int i = 0; i < 3; i++) team.b[i].act = I_IDLE; if (t > BLAST_RINGS && t % 20 == 0) start(8, team.b[t / 20 % 3].p, 0); }
    else if (t < BLAST) light(&team.b[0], c, t - BLAST_OFF);
    team.flash = t < BLAST_FLASH ? 0 : t < BLAST_FLASH2 ? (t / 4 & 1) * .35f : t < BLAST_CALM ? (float)(t - BLAST_FLASH2) / (BLAST_CALM - BLAST_FLASH2) : t < BLAST ? 1 - .7f * (t - BLAST_CALM) / (BLAST - BLAST_CALM) : 0;
    if (t < BLAST) return;
    float m[3] = { c[0], c[1] + 5, c[2] };              /* out of the white light: all are hit at once. The game shows no explosion of its own here */
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *e = &things.r[i]; float q[3], l;
        if (enemy(e) && place_of(e, q, &l) && apart(q, m) < BLAST_FAR) hit_it(e, 30);
    }
    for (int i = 0; i < 3; i++) { memcpy(team.b[i].p, c, 12); memcpy(team.b[i].look, team.blast_look, 12); }
    b = &team.b[team.who]; b->state = b->ground ? RUNNING : AIR; b->act = b->ground ? I_IDLE : I_FALL; b->ticks = 0;
    mark_strike(m, BLAST_FAR, 30);
    team.blast = 0; team.drain = team.drains = of_game.blast_drain; if (team.safe < 60) team.safe = 60;
}

/* columns of wind: they turn enemies over, and open what is closed */
static void swirls(void) {
    for (int i = 0; i < 3; i++) {
        Swirl *w = &swirl[i]; int t = ++w->ticks; if (t <= 0 || !w->hit) { w->ticks = 0; continue; }
        w->size = t < SWIRL_UP ? t * of_game.swirl_grow : t < SWIRL_UP + SWIRL_ON ? 1 : 1 - (t - SWIRL_UP - SWIRL_ON) * of_game.swirl_grow; w->turn += 30;
        if (w->size <= 0) { w->hit = 0; continue; }
        if (w->size < .5f) continue;
        for (uint32_t k = 0; k < things.count; k++) {
            const ThingRec *e = &things.r[k]; float q[3], r;
            if (fabsf(e->p[0] - w->p[0]) > 300 || fabsf(e->p[2] - w->p[2]) > 300 || !place_of(e, q, &r)) continue;
            if (about(q[0] - w->p[0], q[2] - w->p[2]) > 22 * w->size + r || q[1] < w->p[1] - r || q[1] > w->p[1] + 115 * w->size + r) continue;
            if (enemy(e)) { if (!(harm && harm[k].stun > NUMB - 10)) stun(e, NUMB); } else hit_it(e, 1);
        }
    }
    for (int i = 0; i < 12; i++) {                      /* fires that are left where the strongest one came down */
        Ember *e = &ember[i]; if (!e->left) continue;
        if (e->wait > 0) { e->wait--; continue; }
        if (e->left == 60) start(3, e->p, 0);
        if (e->left % 10 == 0) { start(FLAMES, e->p, 0); strike(e->p, 9, of_game.fist_harder); }
        e->left--;
    }
}

/* what was hit comes to itself again */
static void recover(int n) {
    if (!harm) return;
    for (uint32_t i = 0; i < things.count; i++) {
        Harm *h = &harm[i]; if (!h->stun && h->low <= 0) continue;
        h->stun = h->stun > n ? h->stun - n : 0;
        h->low = h->stun ? fminf(h->low + 1.5f * n, h->deep) : fmaxf(h->low - n, 0);
    }
}

/* in a cannon: 30 ticks to load, 60 to wait; its numbers are degrees from straight up, degrees aside, ticks without steering, a tenth of the speed over 5, for each of the three */
static void in_cannon(Body *b) {
    const ThingRec *t = &things.r[team.cannon - 1]; const float *m = things.part[t->first].m;
    for (int i = 0; i < 3; i++) { team.b[i].p[0] += (m[9] - team.b[i].p[0]) * .2f; team.b[i].p[1] += (m[10] + 8 - team.b[i].p[1]) * .2f; team.b[i].p[2] += (m[11] - team.b[i].p[2]) * .2f; team.b[i].act = I_BALL; }
    b->v[0] = b->v[1] = b->v[2] = 0; b->ground = 0; b->state = AIR;
    if (++team.loaded < 90) return;
    int at = 8 * team.who; float a = short_in(t, at) * F_PI / 180, y = (short_in(t, at + 2) + t->turn[1] * (360 / 65536.f)) * F_PI / 180, hard = short_in(t, at + 6) * .1f + 5;
    float d[3] = { fsin(a) * fsin(y), fcos(a), fsin(a) * fcos(y) };
    memcpy(b->p, m + 9, 12); b->p[1] += 15; add(b->p, d, 20);
    for (int i = 0; i < 3; i++) b->v[i] = d[i] * hard;
    if (about(d[0], d[2]) > .02f) { b->look[0] = d[0]; b->look[1] = 0; b->look[2] = d[2]; one_long(b->look); }
    team.lock = short_in(t, at + 4); team.falls = 1; team.cannon = 0; team.way_rest = 60; b->act = I_SPRING; team.used = team.jumped = 0;
    start(OPENED, b->p, 0); play_sound(S_CANNON, NULL);
}

/* one tick. jx: to the right, jy: ahead */
static void play(uint32_t held, uint32_t hit, float jx, float jy) {
    static Jet *left_[2], *right_[2], *leaf;
    Body *b = &team.b[team.who]; const float *n = rules.n[team.who];
    if (!team.won) team.clock++;
    for (int i = 0; i < 3; i++) if (team.talks[i]) team.talks[i]--;
    if (team.up_) team.up_--;
    if (team.drain) team.gauge = --team.drain * 100 / team.drains;
    if (team.still) team.still--;
    if (team.swap) team.swap--;
    if (team.shown_ticks) team.shown_ticks--;
    if (team.echo && --team.echo % 3 == 0) play_sound(team.echo ? S_SPRING_B : S_SPRING_C, NULL);
    if (team.later_ticks && !--team.later_ticks) gift(team.later);
    hint_tick(b->p);
    swirls(); arms_tick();
    if (hit & CONT_Z && team.gauge >= 100 && !team.drain && !team.blast && !team.way && !team.cannon && b->state != HURT) { team.blast = 0; blast(b); return; }
    if (team.blast) { blast(b); return; }
    if (hit & (CONT_B | CONT_Y) && !team.way && !team.cannon) { lead((team.who + (hit & CONT_Y ? 1 : 2)) % 3); b = &team.b[team.who]; n = rules.n[team.who]; start(8, b->p, 0); }
    if (flies()) { if (team.safe) team.safe--; if (team.up_) team.up_--; soar(b, hit, jx, -jy); return; }
    if (team.safe) team.safe--;
    if (team.sure) team.sure--;
    if (team.fast) team.fast--;
    if (team.gift_ticks) team.gift_ticks--;
    b->ticks++;
    static int still; still = b->ground && !held && jx * jx + jy * jy < .01f && dot3(b->v, b->v) < .01f ? still + 1 : 0; if (still == 900) { still = 0; speak(team.who, V_IDLE); }
    float m = fminf(sqrtf(jx * jx + jy * jy), 1), d[3] = { fsin(team.yaw) * jy - fcos(team.yaw) * jx, 0, fcos(team.yaw) * jy + fsin(team.yaw) * jx };
    if (team.cannon) { in_cannon(b); return; }
    if (!team.way) enter_way(b, n);
    if (team.way) { if (team.rail) grind(b, n, held, hit); else led(b, n, hit, m); touch(b); bodies(&team.b[team.who]); return; }
    if (team.runs > 0) { team.runs--; held = hit = 0; m = b->ground; d[0] = team.begin_look[0]; d[2] = team.begin_look[2]; }    /* many levels begin with a run, the camera comes round behind the team in it: nobody steers */
    if (team.lock > 0) { team.lock--; m = b->ground; memcpy(d, b->look, 12); }
    if (b->state == HURT || b->state == WHIRL || b->state == PUNCH) m = 0;
    if (b->up[1] < .75f && m > 0) {                     /* on a slope the way follows it; upside down it just goes on */
        add(d, b->up, -dot3(d, b->up));
        if (b->up[1] < .3f || dot3(d, d) < .09f) memcpy(d, b->look, 12);
    }
    if (m > 0) one_long(d);
    float s = sqrtf(dot3(b->v, b->v)), top = n[TOP] + (team.fast ? 1.5f : 0);
    if (b->ground) {
        float dir[3] = { b->look[0], b->look[1], b->look[2] }; int act;
        add(d, b->up, -dot3(d, b->up)); one_long(d);
        add(dir, b->up, -dot3(dir, b->up)); one_long(dir);
        if (s > .05f) { memcpy(dir, b->v, 12); one_long(dir); }
        if (m > 0 && s > n[RUNS] && dot3(dir, d) < -.4f) {
            s = fmaxf(s + n[BRAKE], 0); act = I_BRAKE;
            if (b->ticks % 6 == 0) start(DUST, b->p, 0);
        } else if (m > 0) {
            turn_to(dir, d, s < n[RUNS] ? .22f : .07f);
            if (s < top * m) s = fminf(s + n[QUICK] * (1 - .6f * s / top), top * m); else if (!team.lock && !team.runs) s = fmaxf(s - .03f, top * m);
            act = s < n[JOGS] ? I_WALK : s < n[RUNS] ? I_SLOW : s < n[RUSHES] ? I_MID : I_TOP;
        } else { s = fmaxf(s + n[SLOWER], 0); act = s < .05f ? I_IDLE : s < n[JOGS] ? I_WALK : s < n[RUNS] ? I_SLOW : s < n[RUSHES] ? I_MID : I_TOP; }
        for (int i = 0; i < 3; i++) b->v[i] = dir[i] * s;
        if (b->up[1] < .97f && (s > .2f || b->up[1] < .7f)) { float g[3] = { 0, -n[WEIGHT] * .5f, 0 }; add(g, b->up, -dot3(g, b->up)); add(b->v, g, 1); }
        memcpy(b->look, dir, 12);
        if (b->state == RUNNING) { if (b->act != I_LAND || b->ticks > 14 || s > .3f) b->act = act; }
        if (hit & CONT_A && b->state == RUNNING) {
            add(b->v, b->up, n[JUMP]); b->ground = 0; b->state = AIR; b->act = I_BALL; b->ticks = 0; team.held = 24; team.jumped = 1; team.used = 0; hit &= ~CONT_A; play_sound(S_JUMP, NULL);
        }
        if (b->up[1] < .5f && s < n[RUNS]) { b->ground = 0; b->state = AIR; b->act = I_FALL; add(b->v, b->up, .5f); team.jumped = 0; }
    } else {
        float heavy = n[WEIGHT], look_[3] = { b->look[0], 0, b->look[2] };
        if (m > 0) { one_long(look_); turn_to(look_, d, .1f); memcpy(b->look, look_, 12); }
        if (b->state == AIR && team.held > 0) { if (held & CONT_A) { b->v[1] += n[MORE]; team.held--; } else team.held = 0; }
        if (b->state == AIR || b->state == GLIDING || b->state == FLYING) {
            float flat = about(b->v[0], b->v[2]);
            add(b->v, d, m * n[IN_AIR] * 2);
            float now2 = about(b->v[0], b->v[2]), most = fmaxf(flat, top);
            if (now2 > most) { b->v[0] *= most / now2; b->v[2] *= most / now2; }
            if (!team.lock) { b->v[0] *= .995f; b->v[2] *= .995f; }
        }
        if (b->state == AIR && hit & CONT_A && !team.used) {
            if (team.who == 0) {
                const ThingRec *t = prey(b, 42, 0, 0, team.prey_at);
                play_sound(S_HOMING, NULL); charge(1); speak(0, V_ATTACK);
                team.prey = t ? team.prey_at : NULL; team.used = 1; b->ticks = 0;
                Show *q = show(&team_bank, model_of(&team_bank, "ef_dush"), b->p, b->look, .5f, 14); if (q) memcpy(q->v, b->v, 12);
                if (t) { b->state = HOMING; b->act = I_HOMING; } else { for (int i = 0; i < 3; i++) b->v[i] = b->look[i] * n[CRASHES]; b->v[1] = .3f; team.jumped = 1; b->act = I_HOMING; }
            } else if (team.who == 1) { b->state = FLYING; b->ticks = 0; team.used = 1; b->act = I_FLY; play_sound(S_FLY, NULL); }
            else { b->state = GLIDING; b->ticks = 0; b->act = I_GLIDE; }
        }
        if (b->state == AIR && b->act == I_SPRING && b->v[1] < 0) b->act = I_FALL;
        if (b->state == HOMING) {
            float to[3] = { team.prey_at[0] - b->p[0], team.prey_at[1] - 5 - b->p[1], team.prey_at[2] - b->p[2] }; one_long(to);
            for (int i = 0; i < 3; i++) b->v[i] = to[i] * n[DASH];
            heavy = 0; float l[3] = { to[0], 0, to[2] }; if (dot3(l, l) > .01f) { one_long(l); memcpy(b->look, l, 12); }
            if (b->ticks > 40) { b->state = AIR; b->act = I_FALL; }
        } else if (b->state == FLYING) {
            heavy = 0; b->v[1] += held & CONT_A ? .05f : -.03f; b->v[1] = fminf(fmaxf(b->v[1], -.8f), .9f);
            if (b->ticks > 300) { b->state = AIR; b->act = I_FALL; }
        } else if (b->state == GLIDING) {
            heavy = 0; b->v[1] = fmaxf(b->v[1] - n[WEIGHT], -.35f);
            if (!(held & CONT_A)) { b->state = AIR; b->act = I_FALL; }
        } else if (b->state == DUNK) {                      /* he curls up first, then calls and comes down */
            if (b->ticks == 14) { speak(2, V_DUNK); b->v[1] = -3; }
            if (b->ticks < 14) heavy = 0;
        }
        if (team.lock && b->act == I_SPRING && !team.falls) heavy = 0;     /* out of a spring or a ring it goes straight on for a while */
        b->v[1] = fmaxf(b->v[1] - heavy, b->state == DUNK ? -5 : -4.5f);
        turn_to(b->up, (float[3]){ 0, 1, 0 }, .12f);
    }
    /* attacks */
    int again = b->state == PUNCH && team.who == 2 && b->ticks >= 12 && team.punches < 3;      /* three blows one after the other */
    if (b->state != PUNCH) team.punches = 0;
    if (hit & CONT_X && b->state != HURT && b->state != WHIRL && (b->state != PUNCH || again) && b->state != DUNK) {
        charge(1);
        if (team.who == 0) {
            b->state = WHIRL; b->ticks = 0; b->act = I_ATTACK;
            int k = 0; for (int i = 1; i < 3; i++) if (!swirl[i].hit || (swirl[k].hit && swirl[i].ticks > swirl[k].ticks)) k = i;
            if (!swirl[0].hit) k = 0;
            memset(&swirl[k], 0, sizeof *swirl); memcpy(swirl[k].p, b->p, 12); swirl[k].hit = 1; speak(0, V_ATTACK);
            leaf = NULL; play_sound(S_WHIRL, NULL); team.veil = FIGURE(0) == ESPIO;      /* between his leaves nobody sees him */
        } else if (team.who == 1 && b->ground && away()) {
            alone(b); speak(1, V_ATTACK); b->act = I_ATTACK; b->ticks = 0; b->state = PUNCH; b->v[0] = b->v[1] = b->v[2] = 0;
        } else if (team.who == 1) {
            team.prey = prey(b, 48, 28, .5f, team.prey_at) ? team.prey_at : NULL;
            float from[3] = { b->p[0] + b->look[0] * 5, b->p[1] + (stacked() ? 6 + 2 * STACK : 6), b->p[2] + b->look[2] * 5 }, to[3] = { from[0] + b->look[0] * 40, from[1], from[2] + b->look[2] * 40 };
            fire(from, team.prey ? team.prey_at : to, 5.5f, 1); speak(1, V_ATTACK);
            b->act = I_KICK; b->ticks = 0; if (b->ground) { b->state = PUNCH; b->v[0] = b->v[1] = b->v[2] = 0; }
        } else if (b->ground) {
            float at[3];
            b->state = PUNCH; b->ticks = 0; b->at = 0; team.punches++; b->act = team.punches == 1 ? I_ATTACK : team.punches == 2 ? I_SECOND : I_THIRD; play_sound(S_PUNCH, NULL); if (team.punches == 1) speak(2, V_ATTACK);
            if (prey(b, team.punches > 1 ? 60 : 30, 0, .7f, at)) { b->look[0] = at[0] - b->p[0]; b->look[1] = 0; b->look[2] = at[2] - b->p[2]; one_long(b->look); }     /* it turns to what is near */
        }
        else {
            b->state = DUNK; b->ticks = 0; b->act = I_BALL; b->v[0] = b->v[2] = 0; b->v[1] = 0; team.jumped = 1; play_sound(S_DUNK, NULL);
        }
    }
    if (b->state == WHIRL) {
        if (FIGURE(0) == ESPIO || FIGURE(0) == AMY) burn(&leaf, FIGURE(0) == AMY ? HEARTS : LEAVES, b->p, b->look);
        if (b->ticks == 8 && FIGURE(0) == AMY) { float c[3] = { b->p[0], b->p[1] + 5, b->p[2] }; strike(c, 12, 2); }     /* her hammer goes around with her */
        if (b->ticks > 40) { b->state = b->ground ? RUNNING : AIR; b->act = I_FALL; team.jumped = 0; }
    }
    int still_on = b->state == PUNCH && team.who == 2 && team.punches == 3 && breathe(b, b->ticks);
    if (b->state == PUNCH && !still_on) {
        int big = FIGURE(2) == BIG;                     /* his rod goes around, the fists go ahead */
        if (team.who == 2 && !(team.punches == 3 && (FIGURE(2) == OMEGA || FIGURE(2) == VECTOR))) {
            float c[3] = { b->p[0] + b->look[0] * (big ? 0 : 8), b->p[1] + 5, b->p[2] + b->look[2] * (big ? 0 : 8) };
            if (!team_no) { burn(&left_[0], FLAMES, team_hand[0], b->look); burn(&left_[1], SMOKE, team_hand[0], b->look); burn(&right_[0], FLAMES, team_hand[1], b->look); burn(&right_[1], SMOKE, team_hand[1], b->look); }
            if (b->ticks == 5) { for (int i = 0; i < 3; i++) b->v[i] = b->look[i] * 1.6f; }
            const float third[] = { 1, of_game.fist_hard, of_game.fist_harder, of_game.fist_harder };      /* only the last blow gets harder with the levels */
            if (b->ticks == 5) team.hard = 0;
            if (b->ticks > 4 && !team.hard && strike(c, big ? 18 : 6, team.punches == 3 ? third[team.level[2]] : of_game.fist_hard)) { team.hard = 1; start(8, c, 0); }
        }
        if (b->ticks > (team.who == 2 ? 20 : 36) || !b->ground) { b->state = b->ground ? RUNNING : AIR; if (!b->ground) b->act = I_FALL; team.jumped = 0; }
    }
    if (b->state == DUNK) { float c[3] = { b->p[0], b->p[1] + 5, b->p[2] }; burn(&left_[0], FLAMES, c, b->look); burn(&left_[1], SMOKE, c, b->look); }
    /* the way of this tick */
    float v[3]; memcpy(v, b->v, 12);
    int parts = ceilf(sqrtf(dot3(v, v)) / 3); if (parts < 1) parts = 1;
    for (int k = 0; k < parts; k++) {
        float c[3]; add(b->p, b->v, 1.f / parts);
        memcpy(c, b->p, 12); add(c, b->up, 6);
        float old[3]; memcpy(old, c, 12);
        leave_walls(c, b->v, b->up, 4);
        for (int i = 0; i < 3; i++) b->p[i] += c[i] - old[i];
        float low[3], g[3]; memcpy(low, b->p, 12); add(low, b->up, b->ground ? -4 : -.5f);
        float f = b->ground || dot3(b->v, b->up) <= 0 ? ray(c, low, g) : 1;
        if (f < 1 && dot3(g, b->up) > (b->ground ? .6f : .4f)) {
            for (int i = 0; i < 3; i++) b->p[i] = c[i] + (low[i] - c[i]) * f;
            if (!b->ground) {
                add(b->v, g, -dot3(b->v, g)); memcpy(b->up, g, 12);
                if (b->state == DUNK) {
                    float c2[3] = { b->p[0], b->p[1] + 5, b->p[2] };
                    int strong = team.level[2] >= 2; float far = strong ? 48 : 28;
                    strike(c2, far, strong ? of_game.fist_harder : of_game.fist_hard); start(0x14, b->p, 0); start(3, b->p, 0); start(8, c2, 0); start(0x24, c2, 0); play_sound(S_LANDS, NULL);
                    static const char *const all[] = { "ef_fdunk_hita", "ef_fdunk_hitb" };
                    for (int i = 0; i < 2; i++) burst(all[i], c2, b->look, far, strong ? 40 : 26, 9);
                    if (team.level[2] == 3) for (int i = 0; i < 12; i++) { float a = 2 * F_PI * i * .382f, d = far * (.35f + .65f * i / 12); ember[i] = (Ember){ { b->p[0] + d * fsin(a), b->p[1] + 1, b->p[2] + d * fcos(a) }, 8 * i, 60 }; }
                } else if (b->state != HURT && b->v[1] < -1) start(DUST, b->p, 0);
                b->ground = 1; b->state = b->state == WHIRL ? WHIRL : RUNNING; b->ticks = b->state == WHIRL ? b->ticks : 0; if (b->state == RUNNING) b->act = I_LAND;
                team.used = 0; team.jumped = 0; if (team.lock && b->act == I_SPRING) team.lock = 0;
            } else for (int i = 0; i < 3; i++) b->up[i] += (g[i] - b->up[i]) * .4f;
            one_long(b->up); add(b->v, b->up, -dot3(b->v, b->up));
        } else if (b->ground) { b->ground = 0; if (b->state == RUNNING) {
                float edge[3], deep[3]; memcpy(edge, b->p, 12); edge[1] += 5; memcpy(deep, b->p, 12); deep[1] -= 60;
                if (about(b->v[0], b->v[2]) < n[JOGS] && b->up[1] > .98f && ray(edge, deep, NULL) == 1) speak(team.who, V_FALLS);      /* who walks slowly over a high edge */
                b->state = AIR; b->act = I_FALL; b->ticks = 0;
            }
            team.jumped = 0; break;
        }
    }
    if (b->state == HURT && b->ground && b->ticks > 20) b->state = RUNNING;
    touch(b);
    static int fell; float deep[3] = { b->p[0], b->p[1] - 3000, b->p[2] };
    fell = !b->ground && b->v[1] < -3 && ray(b->p, deep, NULL) == 1 ? fell + 1 : 0;
    for (uint32_t i = 0; i < death.tris; i++) {
        const GroundRec *t = &death.t[i]; const float *a = &death.p[3 * t->c[0]];
        float was[3], h, h2; memcpy(was, b->p, 12); add(was, v, -1); was[1] += 1;
        h = (was[0] - a[0]) * t->n[0] + (was[1] - a[1]) * t->n[1] + (was[2] - a[2]) * t->n[2]; h2 = (b->p[0] - a[0]) * t->n[0] + (b->p[1] - a[1]) * t->n[1] + (b->p[2] - a[2]) * t->n[2];
        if (t->n[1] < 0) { h = -h; h2 = -h2; }              /* some of them look down */
        if (h >= 0 && h2 < 0 && within(b->p, a, &death.p[3 * t->c[1]], &death.p[3 * t->c[2]], t->n)) { lost_(); return; }
    }
    if (fell > 90) { fell = 0; lost_(); return; }
    bodies(&team.b[team.who]);
}

/* ------------------------------------------------------------------ the camera: as in the game, from its own places */
static int in_space(const CamRec *c, const float *p) {
    float d[3] = { p[0] - c->p[0], p[1] - c->p[1], p[2] - c->p[2] };
    if (c->shape == 1) return dot3(d, d) < c->size[2];
    if (c->shape == 4) return d[0] * d[0] + d[2] * d[2] < c->size[2] && fabsf(d[1]) < c->size[1];
    for (int k = 0; k < 3; k++) if (fabsf(dot3(d, c->m + 3 * k)) > c->size[k]) return 0;
    return 1;
}

/* where it wants to be */
static void wish(const CamRec *c, const float *p, float *at, float *to) {
    const Body *b = &team.b[team.who]; int mode = c ? c->mode : 8; float d[3], l;
    memcpy(to, p, 12); to[1] += mode == 11 ? c->high : 13;
    if (mode == 11 || mode == 20) {                     /* behind the team, seen from a place ahead */
        float ahead_[3], far = c->far, high = c->high;
        memcpy(ahead_, c->b, 12);
        if (mode == 20) {
            float u = apart(p, c->a), t = u / fmaxf(u + apart(p, c->a2), .01f);
            for (int k = 0; k < 3; k++) ahead_[k] += (c->b2[k] - ahead_[k]) * t;
            far += (c->far2 - far) * t; high += (c->high2 - high) * t; to[1] = p[1] + high;
        }
        for (int k = 0; k < 3; k++) d[k] = p[k] - ahead_[k];
        one_long(d); memcpy(at, to, 12); add(at, d, far);
    } else if (mode == 12) memcpy(at, c->a, 12);
    else if (mode == 21) {
        float u = apart(p, c->b), t = u / fmaxf(u + apart(p, c->b2), .01f);
        for (int k = 0; k < 3; k++) at[k] = c->a[k] + (c->a2[k] - c->a[k]) * t;
    } else if (mode == 15) memcpy(at, cam.eye, 12);
    else if (mode == 10) {
        d[0] = p[0] - c->b[0]; d[1] = 0; d[2] = p[2] - c->b[2]; one_long(d);
        memcpy(at, p, 12); add(at, d, c->far); at[1] += c->high;
    } else {                                            /* it is drawn along behind the way of the team */
        float far = mode == 24 ? c->far : 45, high = mode == 24 ? c->far2 : fminf(cam.high + 24, 50), a = cam.turn, x, z;
        if (mode == 24) to[1] = p[1] + c->high;
        x = cam.eye[0] - p[0] - 2 * b->v[0]; z = cam.eye[2] - p[2] - 2 * b->v[2]; l = about(x, z);
        if (l < .1f) { x = -b->look[0]; z = -b->look[2]; l = fmaxf(about(x, z), .1f); }
        x /= l; z /= l; d[0] = x * fcos(a) + z * fsin(a); d[2] = z * fcos(a) - x * fsin(a);
        at[0] = p[0] + d[0] * far; at[1] = p[1] + high; at[2] = p[2] + d[2] * far;
        if (mode == 16) {                               /* a pillar it keeps out of */
            float e[2] = { at[0] - c->p[0], at[2] - c->p[2] }, g = about(e[0], e[1]);
            if (g < c->size[0] && g > .1f) { at[0] = c->p[0] + e[0] * c->size[0] / g; at[2] = c->p[2] + e[1] * c->size[0] / g; }
        }
    }
}

/* n ticks of it; round: how far L and R turn it in each */
static void camera(int n, float round, float *at, float *to) {
    static float last[3]; static Body stay; const Body *b = &team.b[team.who]; float p[3], a[3], t[3];
    if (team.blast) { stay = *b; memcpy(stay.p, team.blast_at, 12); b = &stay; }        /* it looks at the place, not at who shoots through it */
    if (cam.fresh) {
        cam.fresh = 0; cam.now = NULL; cam.ramp = 600; cam.high = 0; memcpy(last, b->p, 12);
        memcpy(cam.at, b->p, 12); cam.at[1] += 13; memcpy(cam.eye, b->p, 12); add(cam.eye, b->look, -45); cam.eye[1] += 24;
        n = 0;
    }
    const CamRec *now = NULL; memcpy(p, b->p, 12); p[1] += 5;
    for (uint32_t i = 0; i < lead_.cams && !now; i++) if (lead_.cam[i].who >> team.who & 1 && (!lead_.cam[i].teams || lead_.cam[i].teams >> team_no & 1) && in_space(&lead_.cam[i], p)) now = &lead_.cam[i];      /* what counts more comes first */
    if (team.free_) now = NULL;
    if (now != cam.now) { if (!now || now->mode == 8) { cam.high = cam.eye[1] - last[1]; if (fabsf(cam.high) > 50) cam.high = 0; } cam.now = now; cam.ramp = 0; }
    if (cam.ramp >= 30 && fabsf(cam.high) > 0 && (!now || now->mode == 8)) cam.high *= .97f;
    /* how it goes from one to the other: each tick it comes nearer by ticks / length of what is left. 0: at once, 2: half of it, from 3 and from 8 on: longer and longer; from 8 on it is carried along with the team */
    const float *length = &of_game.cam_a;
    int way = now ? now->blend : 10, drawn = !now || now->mode == 8 || now->mode == 16 || now->mode == 24, mode = now ? now->mode : 8;
    for (int j = 1; j <= n; j++) {
        float q[3], u; for (int k = 0; k < 3; k++) q[k] = last[k] + (b->p[k] - last[k]) * j / n;
        for (int k = 0; k < 3; k++) { float g = (b->p[k] - last[k]) / n; if (way >= 8 || drawn || k == 1) cam.at[k] += g; if (mode != 12 && mode != 15 && mode != 21 && (k == 1 || (way >= 8 && !drawn))) cam.eye[k] += g; }
        cam.turn = round; wish(now, q, a, t); cam.ramp++;
        u = way == 2 ? .5f : way < 2 || way > 13 ? 1 : fminf(cam.ramp / length[way >= 8 ? way - 8 : way - 3], 1);
        if (drawn) u = fminf(fmaxf(u, .02f), .5f);
        for (int k = 0; k < 3; k++) { cam.eye[k] += (a[k] - cam.eye[k]) * u; cam.at[k] += (t[k] - cam.at[k]) * fmaxf(u, drawn ? .2f : 0); }
    }
    memcpy(last, b->p, 12);
    memcpy(at, cam.eye, 12); memcpy(to, cam.at, 12);
    if (!now || !now->through) {
        float f = ray(cam.at, cam.eye, NULL);
        if (f < 1) for (int i = 0; i < 3; i++) at[i] = to[i] + (at[i] - to[i]) * fmaxf(f - .06f, .15f);
    }
    float x = to[0] - at[0], z = to[2] - at[2]; if (about(x, z) > 3) team.yaw = atan2f(x, z);
}

/* ------------------------------------------------------------------ what is to be seen of it */
static int moving(int who_, int act, float *at, const MeshRec *mesh) {           /* number of the motion, and the time in it */
    static const uint8_t once[] = { [I_START] = 1, [I_LAND] = 1, [I_HURT] = 1, [I_ATTACK] = 2, [I_WIN] = 1 };
    int k = rules.motion[who_ * rules.moves + act];
    if (!k && (act == I_SECOND || act == I_THIRD || act == I_KICK)) k = rules.motion[who_ * rules.moves + I_ATTACK];
    if (!k && who_ == 3) k = rules.motion[3 * rules.moves + I_IDLE];
    if (!k || !fits(mesh, &team_bank.motion[k - 1])) return -1;
    float length = team_bank.motion[k - 1].length;
    *at = act < (int)sizeof once && once[act] == 1 ? fminf(*at, length) : fmodf(*at, length);
    return k - 1;
}

static void draw_team(int list) {
    static float bones[3][BONES][12], tails[BONES][12], m[3][12], hang[12]; static int ok[3], ok_tails, shown[3], was[3] = { -1, -1, -1 }; static float before, lift[3];
    float one[12], dt = now_ - before;
    if (!list) {
        before = now_; if (dt < 0 || dt > .2f) dt = 0;
        for (int i = 0; i < 3; i++) {
            Body *b = &team.b[i]; const MeshRec *mesh = &team_bank.mesh[team_model[i]]; float fast = 1, at;
            float s = sqrtf(dot3(team.b[team.who].v, team.b[team.who].v));
            int act = b->act, up_ = stacked();
            if (up_ && act != I_BALL && act != I_BRAKE && act != I_WIN && (i != 1 || (act != I_KICK && act != I_ATTACK))) act = about(team.b[1].v[0], team.b[1].v[2]) > .4f ? I_HANG_ON : I_HANG;
            if (team.swap && b->state != PUNCH && b->state != WHIRL && act != I_RAIL) act = I_BALL;
            shown[i] = act; lift[i] += ((up_ ? i == 1 ? 2 * STACK : i ? 0 : STACK : 0) - lift[i]) * fminf(dt * 12, 1);
            if (act != was[i]) { was[i] = act; b->at = 0; }
            if (act == I_WALK) fast = .6f + s * 2; else if (act == I_SLOW) fast = .6f + s * .5f; else if (act == I_MID) fast = .5f + s * .3f; else if (act == I_TOP) fast = i == 1 ? 1 : .5f + s * .2f;
            b->at += dt * fast; at = b->at;
            float at_[3]; memcpy(at_, b->p, 12); add(at_, b->up, lift[i]); stand_at(m[i], at_, b->up, b->look);
            int q = moving(i, act, &at, mesh); if (q < 0) q = moving(i, I_IDLE, &at, mesh);
            ok[i] = q >= 0;
            if (q < 0) continue;
            pose(&team_bank, mesh, &team_bank.motion[q], at, bones[i]);
            if (i == team.who) for (int k = 0; k < 2; k++) if (!bone_at(&team_bank, mesh, 5 + k, m[i], team_hand[k])) memcpy(team_hand[k], b->p, 12);
            if (i == 1 && team_model[3] >= 0) {         /* its tails have motions of their own, and hang on its hip */
                float w[12]; ok_tails = bone_whole(&team_bank, mesh, 2, w); mix(hang, w, m[i]);
                const MeshRec *t = &team_bank.mesh[team_model[3]]; at = b->at;
                int k = moving(3, act, &at, t); if (k >= 0) pose(&team_bank, t, &team_bank.motion[k], at, tails); else ok_tails = 0;
            }
        }
    }
    How how = { NULL, 1, NULL, NULL, &things.lamp[things.lamps > 4 ? 4 : 0], 1, 1, 0, NULL, 0, 0, 0 };
    if (!(team.safe && !team.sure && ticks / 3 & 1)) for (int i = 0; i < 3; i++) {
        how.alpha = team.veil && i == team.who ? .35f : 1;
        for (int k = 0; k < 2 && i == team.who && ok[i]; k++) {
            int arm_ = held_arm(i, &team.b[i], k); float w[12], at_[12];
            if (arm_ >= 0 && bone_whole(&team_bank, &team_bank.mesh[team_model[i]], 5 + k, w)) { mix(at_, w, m[i]); draw_model(arm_, at_, list, 1, 1); }
        }
        how.m = m[i]; how.bone = ok[i] ? (const float (*)[12])bones[i] : NULL; draw_mesh(&team_bank, &team_bank.mesh[team_model[i]], list, &how);
        if (i == 1 && ok_tails) { how.m = hang; how.bone = (const float (*)[12])tails; draw_mesh(&team_bank, &team_bank.mesh[team_model[3]], list, &how); }
    }
    how.bone = NULL; how.m = one;
    if (list == 2) for (int i = 0; i < 3; i++) {        /* on the ground below, weaker the higher they are */
        const Body *b = &team.b[i]; float from[3], low[3], n[3], p[3], g, f;
        memcpy(from, b->p, 12); add(from, b->up, 5); memcpy(low, b->p, 12); add(low, b->up, -100);
        if (team_model[4] < 0 || (stacked() && i != 2) || (f = ray(from, low, n)) == 1) continue;
        for (int k = 0; k < 3; k++) p[k] = from[k] + (low[k] - from[k]) * f + n[k] * (.5f + .15f * i);
        g = 1 - .01f * fmaxf(105 * f - 5, 0);
        stand_at(one, p, n, b->look);
        draw_shade(&team_bank, &team_bank.mesh[team_model[4]], one, g, (float[3]){ .6f, .6f, .46f });
    }
    how.light = 1;
    const Body *b = &team.b[team.who];
    static const char *const ball[] = { "ef_chrball", "ef_chrball2", "ef_chrball3" };
    float c[3]; memcpy(c, b->p, 12); add(c, b->up, 5);
    for (int i = 0; i < 3; i++) {                       /* who rolls up glows in the own colour */
        static const float paint[3][3] = { { .15f, .3f, 1 }, { 1, .7f, .15f }, { 1, .2f, .15f } };
        const Body *f = &team.b[i]; int k = model_of(&team_bank, ball[i]); if (k < 0 || (shown[i] != I_BALL && !(f == b && b->state == HOMING))) continue;
        float o[3]; memcpy(o, f->p, 12); add(o, f->up, 5 + lift[i]); stand_at(one, o, f->up, f->look);
        how.tint = paint[i]; how.alpha = .85f; draw_mesh(&team_bank, &team_bank.mesh[k], list, &how); how.alpha = 1; how.tint = NULL;
    }
    if (b->state == DUNK) { int k = model_of(&team_bank, "ef_fdunk_fire"); if (k >= 0) { stand_at(one, c, b->look, b->v[1] ? (float[3]){ 0, -1, 0 } : b->look); draw_mesh(&team_bank, &team_bank.mesh[k], list, &how); } }
    how.light = 0;
    if (team.barrier) { int k = model_of(&team_bank, "ef_barrier"); if (k >= 0) { float l[3] = { fsin_of(ticks * 700), 0, fcos_of(ticks * 700) }; stand_at(one, c, (float[3]){ 0, 1, 0 }, l); draw_mesh(&team_bank, &team_bank.mesh[k], list, &how); } }
}

/* what goes on in an enemy: asleep, it has seen the team, it looks for it, it is dizzy */
static void draw_bubbles(int list) {
    static int of = -2, sign[5]; static const char *const name[] = { "a_enezzz", "a_enesurprise", "a_enequestion", "a_enestun", "a_enestatus" };
    if (of != team_there) { of = team_there; for (int i = 0; i < 5; i++) sign[i] = model_of(&team_bank, name[i]); }
    static const LampRec none;                            /* they have colours of their own, no light falls on them */
    float m[12]; How how = { m, 1, NULL, NULL, &none, 1, 1, 0, NULL, 0, 0, 0 };
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i]; const PartRec *p = &things.part[t->first];
        if (t->list != 0x15 || !t->parts || p->way != PAWN || gone(t)) continue;
        const Walk *w = &live.w[(int)p->n[5]]; int s = w->state, k = harm && harm[i].stun ? 3 : s == STAND ? 0 : s == AIM || s == RUSH || s == SHOOT ? 1 : s == WATCH || s == PICK || s == FACE || s == STROLL ? 2 : -1;
        float at[3] = { w->p[0], w->p[1] + 29, w->p[2] }, l[3];
        if (k < 0 || sign[k] < 0 || apart(at, eye) > 350 || apart(at, eye) < 15) continue;
        add(at, right, 9); memcpy(l, ahead, 12);
        stand_at(m, at, up, l); for (int j = 0; j < 9; j++) m[j] *= .75f;
        how.grow = .75f; if (sign[4] >= 0) draw_mesh(&team_bank, &team_bank.mesh[sign[4]], list, &how);
        add(m + 9, ahead, -.6f); draw_mesh(&team_bank, &team_bank.mesh[sign[k]], list, &how);      /* the sign is before the bubble */
    }
}

static void draw_hits(int list) {                       /* shots, scattered rings, pieces; they are there without the team too */
    float m[12];
    How how = { m, 1, NULL, NULL, &things.lamp[things.lamps > 4 ? 4 : 0], 1, 1, 0, NULL, 0, 0, 0 };
    static int of = -2, ball, muzzle_, ring, bolt; if (of != team_there) { of = team_there; ball = model_of(&team_bank, "en_ef_canshot"); muzzle_ = model_of(&team_bank, "en_ef_canfire"); ring = model_of(&team_bank, "obj_ring"); bolt = model_of(&team_bank, "ef_tshoot_main"); }
    for (int i = 0; i < 32; i++) {
        const Shot *s = &shot[i]; if (!s->state) continue;
        float l[3]; memcpy(l, s->v, 12); one_long(l);
        if (s->state == 2) {
            if (list < 2 || !rules.sprays) continue;
            mat_load(&view); header(head_in(&team_bank, rules.spray[8].model, 3));
            dot(s->p, s->grow * 1.6f, s->roll / 4, 0, rules.spray[8].side, packed((float[3]){ 255, 190, 110 }, s->fade, 255));
            continue;
        }
        int k = s->mine ? bolt : s->charge > .5f ? muzzle_ : ball; if (k < 0) continue;
        stand_at(m, s->p, fabsf(l[1]) > .95f ? (float[3]){ 1, 0, 0 } : (float[3]){ 0, 1, 0 }, l);
        float a = (s->roll & 65535) * (F_PI / 32768), e = fcos(a), g = fsin(a), z[12] = { e, g, 0, -g, e, 0, 0, 0, 1, 0, 0, 0 }, o[12]; mix(o, z, m);
        how.grow = s->charge > .5f ? 1.1f - s->charge / 15 : s->grow * (s->mine ? .7f : 1); memcpy(m, o, 48); for (int j = 0; j < 9; j++) m[j] *= how.grow;
        draw_mesh(&team_bank, &team_bank.mesh[k], list, &how);
    }
    draw_arms(list); draw_bubbles(list);
    static int wind[2], of2 = -2; if (of2 != team_there) { of2 = team_there; wind[0] = model_of(&team_bank, "ef_tornade"); wind[1] = model_of(&team_bank, "ef_tornadeb"); }
    for (int i = 0; i < 3 && wind[0] >= 0; i++) {       /* the column: rings of wind one over the other, wider to the top */
        const Swirl *w = &swirl[i]; if (!w->hit) continue;
        for (int k = 0; k < 10; k++) {
            float big = w->size * (.45f + .09f * k); about_y(m, fmodf(w->turn + 47 * k, 360), w->p[0], w->p[1] + 12 * k * w->size, w->p[2]);
            for (int j = 0; j < 9; j++) m[j] *= big;
            how.grow = big; how.light = 1; draw_mesh(&team_bank, &team_bank.mesh[wind[k & 1 && wind[1] >= 0]], list, &how);
        }
        how.light = 0; how.alpha = 1;
    }
    how.grow = 1;
    for (int i = 0; i < 32 && ring >= 0; i++) if (loose[i].life && (loose[i].life > 40 || loose[i].life / 2 & 1)) {
        about_y(m, fmodf(loose[i].roll, 360), loose[i].p[0], loose[i].p[1], loose[i].p[2]);
        draw_mesh(&team_bank, &team_bank.mesh[ring], list, &how);
    }
    for (unsigned i = 0; i < sizeof shows / sizeof *shows; i++) {
        const Show *s = &shows[i]; if (!s->on) continue;
        memcpy(m, s->m, 48); how.grow = sqrtf(dot3(m, m)); how.alpha = fminf(s->life / (s->all * .4f), 1); how.light = s->light;
        if (apart(m + 9, eye) < s->b->mesh[s->model].r * how.grow * .9f) continue;      /* from within there is nothing to be seen but its parts all over the picture */
        draw_mesh(s->b, &s->b->mesh[s->model], list, &how);
    }
}

static void draw_gift(void) {                           /* what was in the box, at the lower edge as in the game */
    char n[8]; snprintf(n, sizeof n, "it %d", team.gift);
    int k = team.gift_ticks ? model_of(&team_bank, n) : -1; if (k < 0) return;
    pvr_vertex_t *o; header(head_in(&team_bank, k, 0));
    for (int i = 0; i < 4; i++) { o = pvr_dr_target(); o->flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = 296 + (i & 1) * 48; o->y = 400 + (i >> 1) * 48; o->z = 1.2f; o->u = i & 1; o->v = i >> 1; o->argb = 0xffffffff; o->oargb = 0; pvr_dr_commit(o); }
}

/* the files of the team; without them there is only flying */
static void team_file(char *to, const char *kind) { if (team_no) sprintf(to, "TEAM%d.%s", team_no, kind); else sprintf(to, "TEAM.%s", kind); }

static void close_team(void) { if (rules.file) { unload_bank(&team_bank); free(rules.file); memset(&rules, 0, sizeof rules); } }       /* the title needs the room */

#include "boss.h"

static void open_team(void) {
    uint32_t size, *h; char n[16];
    if (team_there != team_no) { close_team(); team_there = team_no; }
    team_file(n, "SHP");
    if (rules.file || !(rules.file = h = load(n, &size, 0))) return;
    rules.colours = h[1]; rules.sprays = h[3]; rules.moves = h[4];
    rules.colour = (const uint16_t *)(h + 5); rules.n = (const float (*)[33])(rules.colour + ((rules.colours + 1) & ~1)); rules.spray = (const SprayRec *)(rules.n + 3);
    rules.motion = (const uint16_t *)(rules.spray + rules.sprays);
    if (memcmp(h, "SHP1", 4) || h[2] != 33 || rules.moves != MOVES || (uint32_t)((const uint8_t *)(rules.motion + 4 * rules.moves) - (uint8_t *)h) != size) stop("wrong file:", "TEAM.SHP");
    team_file(n, "SHM"); open_bank(&team_bank, n);
    static const char *const body[] = { "sonic_locator", "tails_locator", "knuckles_locator", "ta_sippo", "shade" };
    for (int i = 0; i < 5; i++) if ((team_model[i] = model_of(&team_bank, body[i])) < 0 && i < 3) stop("missing in TEAM.SHM:", body[i]);
    open_arms();
}

static void open_lead(const char *n) {                 /* cameras and loops of the level */
    uint32_t size, *h;
    free(lead_.file); memset(&lead_, 0, sizeof lead_);
    if (!n || !(lead_.file = h = load(n, &size, 0))) return;
    lead_.cams = h[1]; lead_.ways = h[2];
    lead_.cam = (const CamRec *)(h + 4); lead_.way = (const WayRec *)(lead_.cam + lead_.cams); lead_.point = (const WayPoint *)(lead_.way + lead_.ways);
    if (memcmp(h, "SHW1", 4) || (uint32_t)((const uint8_t *)(lead_.point + h[3]) - (uint8_t *)h) != size) stop("wrong file:", n);
}

static void open_sounds(void) {                         /* they stay in the memory of the sound chip */
    uint32_t size, *h; static int once_ = -1; char n[16];
    if (once_ == team_no) return;
    if (once_ >= 0) snd_sfx_unload_all();
    once_ = team_no; team_file(n, "SHS");
    for (int i = 0; i < SOUNDS; i++) heard[i].h = SFXHND_INVALID;
    if (!(h = load(n, &size, 0))) return;
    if (memcmp(h, "SHS1", 4) || 16 + 16 * h[1] + h[2] != size || (h[1] && h[1] != SOUNDS)) stop("wrong file:", "TEAM.SHS");
    for (uint32_t i = 0; i < h[1]; i++) {
        const struct { uint32_t place; uint16_t count, rate; uint8_t loud, zero[7]; } *r = (const void *)(h + 4 + 4 * i);
        if (r->count) { heard[i].h = snd_sfx_load_raw_buf((char *)h + 16 + 16 * h[1] + r->place, r->count / 2, r->rate, 4, 1); heard[i].loud = r->loud; heard[i].ticks = r->count * 60 / (r->rate ? r->rate : 1); }
    }
    free(h);
}

static void open_harm(void) { harm = things.count ? calloc(things.count, sizeof *harm) : NULL; }

static void close_play(void) {                          /* another level */
    free(harm); harm = NULL; memset(swirl, 0, sizeof swirl); memset(ember, 0, sizeof ember);
    memset(&team, 0, sizeof team); memset(shot, 0, sizeof shot); memset(arm, 0, sizeof arm); memset(loose, 0, sizeof loose); memset(shows, 0, sizeof shows);
    team.lives = 3; who = eye;
}

/* the game begins here */
static void start_team(const float *p, float yaw_, int run) {          /* run: for so many ticks by itself */
    team.on = 1; team.run = run; team.won = team.clock = 0; memcpy(team.begin, p, 12); team.begin_look[0] = fsin(yaw_); team.begin_look[1] = 0; team.begin_look[2] = fcos(yaw_);
    place_team(p, team.begin_look); who = team.b[team.who].p; begin_boss();
}
