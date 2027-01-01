/* Rules of the game: people, talks, stones, staves and bells. Runs on a PC too, see tests/. (c) 2026 Pascal Papara, GPL v3 */
#include <string.h>
#include <stdlib.h>
#include "game.h"
#include "story.h"
Game g;
enum { AF_NONE, AF_STAGE, AF_STONES, AF_PRACTISE, AF_DUEL, AF_TUNE, AF_SLEEP, AF_COAT };
const Spot glasses[NGLASS] = { { 9, 0, -52, 1 }, { -12, 0, -50, 1 }, { 47, 0, -22, 1 }, { 30, 0, -44, 1 }, { -44, 0, -32, 1 }, { -62, 1.5f, -12, 1 }, { -50, 0, 20, 1 }, { -20, 0, 34, 1 }, { 11, 0, 47, 1 }, { 40, 0, 24, 1 }, { 70, 0, 7.2f, 1 }, { 97, 0, 12, 1 } };
static uint32_t seed = 77;
static float rnd(void) { seed = seed * 1664525 + 1013904223; return (float)(seed >> 8) / 16777216.0f; }
static void sound(int s) { g.sounds |= 1u << s; }
static float angle(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
static void note(int t) { g.note[0] = texts[t][0]; g.note[1] = texts[t][1]; g.note_t = 3; }
float bell_note(int i) { static const float n[4] = { 1, 1.1892f, 1.4983f, 1.7818f }; return n[i & 3]; }

/* ---------------------------------------------------------------- people */
typedef struct { float from; uint8_t at; } Plan;
static const Plan plans[NPEOPLE][5] = {
    [P_ODA] = { { 0, N_SALT }, { 7, N_PANS }, { 12, N_SALT }, { 19, N_INN }, { 23, N_SALT } },
    [P_BRAM] = { { 0, N_TOWER }, { 13, N_FOOT }, { 14, N_TOWER }, { 14, N_TOWER }, { 14, N_TOWER } },
    [P_JORY] = { { 0, N_BEND }, { 6, N_MEADOW }, { 12, N_COVE }, { 18, N_SQUARE }, { 21, N_BEND } },
    [P_SENNA] = { { 0, N_ROPE }, { 7, N_ROPE }, { 17, N_INN }, { 23, N_ROPE }, { 23, N_ROPE } },
    [P_TOVE] = { { 0, N_JETTY }, { 11, N_WEST }, { 17, N_SQUARE }, { 22, N_JETTY }, { 22, N_JETTY } },
    [P_PIM] = { { 0, N_INN }, { 0, N_INN }, { 0, N_INN }, { 0, N_INN }, { 0, N_INN } } };
static const float aside[NPEOPLE][2] = { { 0, 0 }, { 1.4f, .8f }, { -1.7f, 1.4f }, { -1.2f, -1.3f }, { .6f, 1.8f }, { -1.5f, 1.2f }, { -.6f, 2.2f }, { 1.5f, 1.2f } };
int place_of(int who, float hour) {
    if (who == P_ODA && g.stage == S_ARRIVE) return N_SOUTH;
    if (who == P_CORVIN) return g.stage <= S_CORVIN ? N_WRECK : g.stage < S_DONE ? N_BAR : N_TOWER;
    if (who == P_BRAM && g.stage == S_RETURN) return N_TOWER;
    int at = plans[who][0].at;
    for (int i = 1; i < 5; i++) if (hour >= plans[who][i].from) at = plans[who][i].at;
    return at;
}
static void put_people(void) {
    for (int i = 1; i < NPEOPLE; i++) {
        Person *p = &g.p[i]; p->at = p->to = place_of(i, g.hour); p->x = node[p->at][0] + aside[i][0]; p->z = node[p->at][1] + aside[i][1];
        p->yaw = atan2f(node[p->at][0] - p->x, node[p->at][1] - p->z); p->speed = 0; p->shown = i != P_CORVIN || g.stage >= S_EBB;
    }
}
static void people(float dt) {
    for (int i = 1; i < NPEOPLE; i++) {
        Person *p = &g.p[i]; int want = place_of(i, g.hour); p->shown = i != P_CORVIN || g.stage >= S_EBB;
        float dx = node[p->to][0] + aside[i][0] - p->x, dz = node[p->to][1] + aside[i][1] - p->z, d = sqrtf(dx * dx + dz * dz), hx = g.p[0].x - p->x, hz = g.p[0].z - p->z, h = sqrtf(hx * hx + hz * hz);
        if (d < .15f) { p->at = p->to; if (p->at != want) p->to = path_next(p->at, want); p->speed = 0; }
        else if (h < 1.3f && hx * dx + hz * dz > 0) p->speed = 0;                 /* does not push */
        else { p->speed = i == P_JORY ? 2.2f : 1.5f; float s = fminf(d, p->speed * dt); p->x += dx / d * s; p->z += dz / d * s; p->walk += s; p->yaw += angle(atan2f(dx, dz) - p->yaw) * fminf(1, 8 * dt); }
        if (p->speed == 0 && h < 5) p->yaw += angle(atan2f(hx, hz) - p->yaw) * fminf(1, 4 * dt);
    }
}

/* ----------------------------------------------------------------- walk */
int can_walk(float x, float z) {
    if (fabsf(x) > HALF - 4 || fabsf(z) > HALF - 4) return 0;
    for (int i = 0; i < nbox; i++) if (x > boxes[i].x0 - .35f && x < boxes[i].x1 + .35f && z > boxes[i].z0 - .35f && z < boxes[i].z1 + .35f) return 0;
    for (int i = 0; i < npost; i++) { float dx = x - posts[i].x, dz = z - posts[i].z, r = posts[i].r + .3f; if (dx * dx + dz * dz < r * r) return 0; }
    return 1;
}
static int step_ok(float x0, float z0, float x, float z) {
    if (!can_walk(x, z)) return 0;
    float a = ground(x0, z0), b = ground(x, z), l = sqrtf((x - x0) * (x - x0) + (z - z0) * (z - z0)) + 1e-6f;
    if (b < g.tide - .3f && b < a) return 0;              /* too deep, but one may always wade back */
    if ((b - a) / l > 1.5f && b - a > .1f) return 0;
    for (int i = 1; i < NPEOPLE; i++) { float dx = x - g.p[i].x, dz = z - g.p[i].z, ex = x0 - g.p[i].x, ez = z0 - g.p[i].z; if (g.p[i].shown && dx * dx + dz * dz < .49f && dx * dx + dz * dz < ex * ex + ez * ez) return 0; }
    return 1;
}
static void walk(const Pad *p, float dt) {
    Person *h = &g.p[0]; float x = p->x, y = p->y, l = sqrtf(x * x + y * y);
    if (l > 1) { x /= l; y /= l; l = 1; }
    g.camyaw = angle(g.camyaw + p->turn * 2.2f * dt);
    float want = l < .15f ? 0 : (p->held & K_B ? 6.2f : 3.2f) * l; h->speed += (want - h->speed) * fminf(1, 9 * dt); if (h->speed < .05f) h->speed = 0;
    if (l >= .15f) {
        float a = g.camyaw + atan2f(-x, y); h->yaw = angle(h->yaw + angle(a - h->yaw) * fminf(1, 11 * dt));       /* the camera looks along camyaw, its right side is -x */
        if (p->turn == 0) g.camyaw = angle(g.camyaw + angle(h->yaw - g.camyaw) * fminf(1, (1 - fabsf(angle(h->yaw - g.camyaw)) / PI) * .9f * dt) * l);
    }
    float s = h->speed * dt, nx = h->x + sinf(h->yaw) * s, nz = h->z + cosf(h->yaw) * s, before = h->walk;
    if (s > 0) {
        if (step_ok(h->x, h->z, nx, nz)) { h->x = nx; h->z = nz; h->walk += s; }
        else if (step_ok(h->x, h->z, nx, h->z)) { h->walk += fabsf(nx - h->x); h->x = nx; }
        else if (step_ok(h->x, h->z, h->x, nz)) { h->walk += fabsf(nz - h->z); h->z = nz; }
        else h->speed = 0;
    }
    if ((int)(before / .85f) != (int)(h->walk / .85f)) { float y0 = ground(h->x, h->z); sound(y0 < g.tide ? SND_SPLASH : h->x < -54 && h->z > -14 && h->z < -10 ? SND_WOOD : y0 < 1 ? SND_SAND : SND_STEP); }
    if (ground(h->x, h->z) < g.tide - .75f) {             /* caught by the flood */
        int to = h->x > 74 ? N_WRECK : h->x > 40 ? N_BAR : node_near(h->x, h->z); h->x = node[to][0]; h->z = node[to][1]; g.fade = 1; note(T_CARRIED); sound(SND_SPLASH);
    }
    for (int i = 0; i < NGLASS; i++) if (!(g.glass >> i & 1)) { float dx = glasses[i].x - h->x, dz = glasses[i].z - h->z; if (dx * dx + dz * dz < 1.2f) { g.glass |= 1u << i; note(T_FOUND); sound(SND_GLASS); g.want_save = 1; } }
}
int talk_partner(void) {
    float best = 2.6f * 2.6f; int who = 0; const Person *h = &g.p[0];
    for (int i = 1; i < NPEOPLE; i++) if (g.p[i].shown) {
        float dx = g.p[i].x - h->x, dz = g.p[i].z - h->z, d = dx * dx + dz * dz;
        if (d < best && (dx * sinf(h->yaw) + dz * cosf(h->yaw) > 0 || d < 1.7f)) { best = d; who = i; }
    }
    return who;
}

/* ----------------------------------------------------------------- talk */
static void say_(const Line *l, int n, int after, int ask) { g.mode = M_TALK; g.line = l; g.nline = n; g.at = 0; g.shown = 0; g.after = after; g.ask = ask; g.pick = 0; g.p[0].speed = 0; }
#define SAY(l, after, ask) say_(l, sizeof(l) / sizeof *(l), after, ask)
static void talk_to(int who) {
    Person *h = &g.p[0], *p = &g.p[who]; g.with = who; h->yaw = atan2f(p->x - h->x, p->z - h->z); p->yaw = angle(h->yaw + PI); p->speed = 0; int s = g.stage;
    switch (who) {
    case P_ODA: if (s == S_ARRIVE) SAY(oda_first, AF_STAGE, 0); else if (s == S_DONE) SAY(oda_end, 0, 0); else if (s == S_EBB || s == S_CORVIN) SAY(oda_wreck, 0, 0); else SAY(oda_salt, 0, 0); break;
    case P_BRAM: if (s == S_ARRIVE) SAY(bram_early, 0, 0); else if (s == S_BRAM) SAY(bram_first, AF_STAGE, 0); else if (s == S_RETURN) SAY(bram_tune, AF_TUNE, 1); else if (s == S_DONE) SAY(bram_end, 0, 0); else SAY(bram_wait, 0, 0); break;
    case P_JORY: {
        int cove = p->at == N_COVE && p->to == N_COVE;
        if (s < S_JORY) SAY(jory_early, 0, 0); else if (s == S_JORY) { if (cove) SAY(jory_cove, AF_STONES, 1); else SAY(jory_meadow, 0, 0); } else if (cove) SAY(jory_again, AF_STONES, 1); else SAY(jory_chat, 0, 0); break; }
    case P_SENNA: if (s == S_ROPE) SAY(senna_rope, AF_STAGE, 0); else if (s == S_DONE) SAY(senna_end, 0, 0); else SAY(senna_early, 0, 0); break;
    case P_TOVE: if (s < S_EBB) SAY(tove_early, 0, 0); else if (!g.practised) SAY(tove_teach, AF_PRACTISE, 1); else SAY(tove_again, AF_PRACTISE, 1); break;
    case P_PIM: if (g.glass == (1u << NGLASS) - 1 && !g.coat) SAY(pim_glass, AF_COAT, 0); else SAY(pim_first, AF_SLEEP, 1); break;
    case P_CORVIN: if (s == S_EBB) { g.stage = S_CORVIN; SAY(corvin_first, AF_DUEL, 0); } else if (s == S_CORVIN) SAY(corvin_lost, AF_DUEL, 1); else if (s == S_DONE) SAY(corvin_end, 0, 0); else SAY(corvin_after, 0, 0); break;
    }
}
static void duel_start(int level) {
    memset(&g.du, 0, sizeof g.du); g.mode = M_DUEL; g.du.level = level; g.du.think = 1.2f;
    g.du.f[0] = (Fighter){ .x = -1.5f, .hp = 8 + (g.practised ? 2 : 0), .max = 8 + (g.practised ? 2 : 0) }; g.du.f[1] = (Fighter){ .x = 1.5f, .hp = level ? 12 : 8, .max = level ? 12 : 8, .guard = 1 };
}
static void tune_round(void) { g.tu.len = 3 + g.tu.round; g.tu.at = 0; g.tu.state = 0; g.tu.t = -.8f; g.tu.lit = -1; for (int i = 0; i < g.tu.len; i++) { int n = (int)(rnd() * 4) & 3; if (i && n == g.tu.seq[i - 1]) n = (n + 1) & 3; g.tu.seq[i] = (uint8_t)n; } }
static void talk_done(int yes) {
    g.mode = M_WALK; if (!yes) return;
    switch (g.after) {
    case AF_STAGE: g.stage++; g.want_save = 1; break;
    case AF_STONES: memset(&g.st, 0, sizeof g.st); g.mode = M_STONES; break;
    case AF_PRACTISE: duel_start(0); break;
    case AF_DUEL: duel_start(1); break;
    case AF_TUNE: memset(&g.tu, 0, sizeof g.tu); g.mode = M_TUNE; tune_round(); break;
    case AF_SLEEP: if (g.hour >= 6.5f) g.day++; g.hour = 6.5f; g.fade = 1; g.tide = tide_at(g.hour); put_people(); g.want_save = 1; break;
    case AF_COAT: g.coat = 1; g.want_save = 1; sound(SND_GLASS); break;
    }
}
static int letters(const char *s) { int n = 0; while (*s) n += (*s++ & 0xc0) != 0x80; return n; }
static void talk(const Pad *p, float dt) {
    int all = letters(g.line[g.at].text[g.lang]), last = g.at == g.nline - 1; float before = g.shown; g.shown = fminf(g.shown + 42 * dt, (float)all);
    if ((int)(before / 4) != (int)(g.shown / 4)) sound(SND_TALK);
    int full = g.shown >= all;
    if (full && last && g.ask) { if (p->hit & (K_LEFT | K_RIGHT | K_UP | K_DOWN)) { g.pick ^= 1; sound(SND_CLICK); } if (p->hit & K_B) { sound(SND_CLICK); talk_done(0); return; } }
    if (p->hit & (K_A | K_START)) {
        if (!full) g.shown = (float)all;
        else if (!last) { g.at++; g.shown = 0; }
        else { sound(SND_CLICK); talk_done(!g.ask || g.pick == 0); }
    }
}

/* --------------------------------------------------------------- stones */
#define HOPWIN .17f             /* seconds before and after the touch that still count */
static void stones(const Pad *p, float dt) {
    typeof(g.st) *s = &g.st; s->t += dt; s->flash = fmaxf(0, s->flash - dt * 3); float win = fmaxf(.075f, HOPWIN - .009f * s->hops);
    if (s->state == 0) {
        s->power = .5f - .5f * cosf(s->t * 4.2f); if (p->hit & K_B) { g.mode = M_WALK; return; }
        if (p->hit & K_A) { s->state = 1; s->hops = 0; s->last = 0; s->x = 0; s->y = 1; s->vx = 7 + 6 * s->power; s->vy = .6f; s->t = 0; sound(SND_SWISH); }
    } else if (s->state == 1) {
        s->vy -= 9 * dt; s->x += s->vx * dt; s->y += s->vy * dt;
        float down = (s->vy + sqrtf(fmaxf(0, s->vy * s->vy + 18 * fmaxf(0, s->y)))) / 9;            /* until it touches */
        if ((p->hit & K_A) && !s->last) s->last = down < win ? 1 : -1;                /* 1: in time, -1: too early */
        if (s->y <= 0 && s->last == 1) { s->hops++; s->last = 0; s->flash = 1; s->y = 0; s->vx *= .93f; s->vy = 2.9f - .1f * fminf(s->hops, 14); sound(SND_SPLASH); }
        else if (s->y <= 0 && (s->last == -1 || -s->y > win * 2.5f)) { s->state = 2; s->t = 0; if (s->hops > s->best) s->best = s->hops; sound(SND_SPLASH); }
        else if (s->y <= 0 && (p->hit & K_A)) s->last = 1;
    } else {
        s->y -= dt; if (s->t < .6f) return;
        if (s->best >= 6 && g.stage == S_JORY) { g.stage = S_EBB; g.want_save = 1; SAY(jory_tells, 0, 0); }
        else if (p->hit & K_A) { s->state = 0; s->t = 0; sound(SND_CLICK); } else if (p->hit & K_B) { g.mode = M_WALK; sound(SND_CLICK); }
    }
}

/* --------------------------------------------------------------- staves */
static void act(Fighter *f, int a, int high) { f->act = a; f->t = 0; f->high = high; f->landed = 0; }
static void strike(Fighter *a, Fighter *b, int foe) {      /* the stave of a arrives */
    float dist = fabsf(a->x - b->x); if (dist > 2.1f) return;
    if (b->act == D_PARRY && b->t < .38f) { act(a, D_STUN, a->high); act(b, D_READY, 0); sound(SND_PARRY); g.du.shake = .5f; return; }
    if (foe && b->act == D_READY && b->guard == a->high) { act(a, D_BACK, a->high); a->t = -.15f; g.du.think = fminf(g.du.think, .35f); sound(SND_PARRY); return; }
    b->hp -= b->act == D_STUN ? 2 : 1; sound(SND_HIT); g.du.shake = 1; b->x += foe ? .3f : -.3f;
    if (b->hp <= 0) { b->hp = 0; act(b, D_DOWN, 0); } else if (b->act != D_STUN || b->t > .6f) act(b, D_HURT, a->high);
}
static void fighter(Fighter *f, Fighter *o, int foe, float dt) {
    f->t += dt; const float wind = foe ? (g.du.level ? .58f : .8f) : .16f;
    switch (f->act) {
    case D_WIND: if (f->t > wind) { act(f, D_HIT, f->high); sound(SND_SWISH); } break;
    case D_HIT: if (f->t > .09f && !f->landed) { f->landed = 1; strike(f, o, !foe); } if (f->act == D_HIT && f->t > .2f) act(f, D_BACK, f->high); break;
    case D_BACK: if (f->t > (foe ? .5f : .26f)) act(f, D_READY, 0); break;
    case D_PARRY: if (f->t > .6f) act(f, D_READY, 0); break;
    case D_STUN: if (f->t > 1.15f) act(f, D_READY, 0); break;
    case D_HURT: if (f->t > .38f) act(f, D_READY, 0); break;
    }
}
static void duel(const Pad *p, float dt) {
    Fighter *a = &g.du.f[0], *b = &g.du.f[1]; g.du.t += dt; g.du.shake = fmaxf(0, g.du.shake - 4 * dt); fighter(a, b, 0, dt); fighter(b, a, 1, dt);
    if (a->act == D_DOWN || b->act == D_DOWN) {
        g.du.over = a->act == D_DOWN ? -1 : 1; if ((a->act == D_DOWN ? a : b)->t < 1.6f) return;
        g.mode = M_WALK;
        if (g.du.over > 0) { if (g.du.level) { g.stage = S_ROPE; g.want_save = 1; SAY(corvin_won, 0, 0); } else { g.practised = 1; g.want_save = 1; SAY(tove_won, 0, 0); } }
        else if (g.du.level) SAY(corvin_lost, AF_DUEL, 1); else SAY(tove_lost, 0, 0);
        return;
    }
    if (a->act == D_READY) {
        if (p->hit & K_B) act(a, D_PARRY, 0); else if (p->hit & (K_X | K_Y)) act(a, D_WIND, 1); else if (p->hit & K_A) act(a, D_WIND, 0);
        a->x += clampf(p->x, -1, 1) * 2.4f * dt;
    }
    if (b->act == D_READY) {
        float d = b->x - a->x; g.du.think -= dt; if (d > 1.8f) b->x -= 1.6f * dt; else if (d < 1.2f) b->x += 1.6f * dt;
        if (g.du.think <= 0) {
            if (d < 2.2f && rnd() < (g.du.level ? .62f : .45f)) { act(b, D_WIND, rnd() < .5f); g.du.think = (g.du.level ? .7f : 1.1f) + rnd() * .7f; }
            else { b->guard ^= 1; g.du.think = .55f + rnd() * (g.du.level ? .6f : 1); }
        }
    }
    a->x = clampf(a->x, -3.6f, b->x - 1); b->x = clampf(b->x, a->x + 1, 3.6f);
}

/* ---------------------------------------------------------------- bells */
static void ring(int i) { g.tu.lit = i; g.tu.t = 0; g.bellpitch = bell_note(i); sound(SND_BELL); }
static void tune(const Pad *p, float dt) {
    typeof(g.tu) *t = &g.tu; static const uint32_t key[4] = { K_A, K_B, K_X, K_Y }; t->t += dt; if (t->t > .42f) t->lit = -1;
    if (t->state == 0) { if (t->t > .62f) { if (t->at < t->len) ring(t->seq[t->at++]); else { t->state = 1; t->at = 0; } } }
    else if (t->state == 1) {
        for (int i = 0; i < 4; i++) if (p->hit & key[i]) {
            ring(i); if (i != t->seq[t->at]) { t->state = 0; t->at = 0; t->t = -1.1f; sound(SND_HIT); return; }        /* the same once more */
            if (++t->at == t->len) t->state = 2;
            return;
        }
    } else if (t->t > .9f) {
        if (++t->round < 4) tune_round();
        else { g.stage = S_DONE; g.mode = M_END; g.t = 0; g.hour = 18; g.tide = tide_at(18); g.want_save = 1; put_people(); }
    }
}

/* ------------------------------------------------------------- the rest */
void game_init(void) { int lang = g.lang; memset(&g, 0, sizeof g); g.lang = lang; g.mode = M_TITLE; g.hour = 17.4f; g.tide = tide_at(g.hour); g.stage = S_ARRIVE; put_people(); g.p[0].x = 2; g.p[0].z = -56; }
void game_new(void) {
    int lang = g.lang; memset(&g, 0, sizeof g); g.lang = lang; g.mode = M_WALK; g.day = 1; g.hour = 8.5f; g.tide = tide_at(g.hour); g.fade = 1; put_people();
    g.p[0].x = node[N_LAND][0]; g.p[0].z = node[N_LAND][1]; g.campitch = .28f;
}
void game_save(Save *s) { memset(s, 0, sizeof *s); *s = (Save){ 0x54424c31, g.stage, g.lang, g.day, g.coat, g.practised, (int32_t)g.glass, g.hour, g.p[0].x, g.p[0].z }; }
int game_load(const Save *s) {
    if (s->magic != 0x54424c31 || s->stage < 0 || s->stage >= NSTAGE || s->lang < 0 || s->lang > 1 || !(s->hour >= 0 && s->hour < 24) || !(fabsf(s->x) < HALF) || !(fabsf(s->z) < HALF)) return 0;
    g.lang = s->lang; game_new(); g.stage = s->stage; g.day = s->day; g.coat = s->coat; g.practised = s->practised; g.glass = (uint32_t)s->glass & ((1u << NGLASS) - 1); g.hour = s->hour; g.tide = tide_at(g.hour);
    if (can_walk(s->x, s->z)) { g.p[0].x = s->x; g.p[0].z = s->z; }
    put_people(); return 1;
}
static int menu(const Pad *p, int n) { if (p->hit & K_UP) { g.menu = (g.menu + n - 1) % n; sound(SND_CLICK); } if (p->hit & K_DOWN) { g.menu = (g.menu + 1) % n; sound(SND_CLICK); } if (p->hit & K_A) { sound(SND_CLICK); return g.menu; } return -1; }
static void pass_hour(void) { g.hour += 1; if (g.hour >= 24) { g.hour -= 24; g.day++; } g.tide = tide_at(g.hour); put_people(); g.fade = 1; }
void game_step(const Pad *p, float dt) {
    g.t += dt; g.fade = fmaxf(0, g.fade - dt * 1.4f); g.note_t = fmaxf(0, g.note_t - dt);
    switch (g.mode) {
    case M_TITLE:
        if (g.page) { if (p->hit & (K_A | K_B | K_START)) { g.page = 0; sound(SND_CLICK); } break; }
        switch (menu(p, g.has_save ? 4 : 3) + (g.has_save || !(p->hit & K_A) ? 0 : 1)) {      /* without a saved game there is no first line */
        case 0: if (g.has_save && (p->hit & K_A)) g.has_save = 2; break;
        case 1: game_new(); break;
        case 2: g.lang ^= 1; break;
        case 3: g.page = 1; break;
        }
        break;
    case M_WALK:
        g.hour += dt / 60; if (g.hour >= 24) { g.hour -= 24; g.day++; }                      /* a second is a minute */
        g.tide = tide_at(g.hour); people(dt); walk(p, dt);
        if (p->hit & (K_Y | K_START)) { g.mode = M_BOOK; g.menu = 0; sound(SND_CLICK); }
        else if (p->hit & K_A) { int w = talk_partner(); if (w) talk_to(w); }
        break;
    case M_TALK: talk(p, dt); break;
    case M_STONES: stones(p, dt); break;
    case M_DUEL: duel(p, dt); break;
    case M_TUNE: tune(p, dt); break;
    case M_BOOK:
        if (p->hit & (K_B | K_Y | K_START)) { g.mode = M_WALK; break; }
        switch (menu(p, 3)) { case 0: pass_hour(); break; case 1: g.mode = M_WALK; break; case 2: g.want_save = 2; break; }
        break;
    case M_END:
        if ((int)((g.t - dt) / 2.6f) != (int)(g.t / 2.6f) && g.t < 26) { g.bellpitch = .5f; sound(SND_BELL); }
        if (g.t > 20 && (p->hit & (K_A | K_START))) { g.mode = M_WALK; g.fade = 1; g.camyaw = PI; g.p[0].x = node[N_TOWER][0]; g.p[0].z = node[N_TOWER][1]; }
        break;
    }
}
