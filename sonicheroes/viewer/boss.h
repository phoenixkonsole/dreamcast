/* What waits in the levels 20 to 28. Part of play.h. (c) 2026 Pascal Papara, GPL v3
   Which boss is where, what it is like and in which order it acts are as in the game, and how much the first two take (of_game, values.h), as far as the converter found it;
   all other numbers, where it stands and its ways are our own.
   Its models and motions are those of the game (BS_....SHM), which only the full version has */
enum { HAWK = 20, BATTLE, RUSH_A, ALBATROSS, BATTLE_2, RUSH_B, KING, MADNESS, OVERLORD };
typedef struct { float p[3], r; int hp, most, shut, glow; } Mark;
typedef struct { Body b; int safe, bold; } Rival;
enum { MARKS = 8, ASKED = 640 };                         /* ASKED: so long one of the three is asked for */
static ThingRec mark_thing[MARKS];                      /* so that all that looks for an enemy finds it too */
static struct { Bank b; int there, kind, on, over, ticks, turn, count, marks, model, motion, soft, low; uint32_t *rules; const uint16_t *row; float p[3], look[3], home[3], ahead_[3], side[3], at, high; Mark mark[MARKS]; Rival rival[3]; } boss;
static int rival_model[3]; static void quad(const pvr_poly_hdr_t *h, float x, float y, float w, float t, float u, float v, uint32_t c, float z);
static void boss_file(int level, char *n);             /* menu.h */

static const ThingRec *mark_thing_(int i) { return &mark_thing[i]; }
static int spot_of(const ThingRec *t) { return t >= mark_thing && t < mark_thing + MARKS ? (int)(t - mark_thing) : -1; }
static int mark_place(int i, float *p, float *r) { const Mark *m = &boss.mark[i]; if (!boss.on || boss.over || i >= boss.marks || m->hp <= 0) return 0; memcpy(p, m->p, 12); *r = m->r; return 1; }
static int flies(void) { return boss.there && boss.kind == OVERLORD; }

static void add_mark(int hp, float r) { Mark *m = &boss.mark[boss.marks++]; memset(m, 0, sizeof *m); m->hp = m->most = hp; m->r = r; memcpy(m->p, boss.p, 12); }

/* how hard: as for an enemy; 30 and more: the whole team */
static void mark_hit(int i, int hard) {
    Mark *m = &boss.mark[i]; if (!boss.on || boss.over || m->hp <= 0 || m->glow > 0 || hard <= 0) return;
    if (m->shut && !(hard >= 30 && boss.kind >= MADNESS)) { start(8, m->p, 0); play_sound(S_PUNCH, m->p); m->glow = 12; if (boss.kind == OVERLORD) charge(8); return; }
    int much = boss.kind == MADNESS ? hard >= 30 ? 2 : 1 : boss.kind == OVERLORD ? hard >= 30 ? 3 : 0 : hard;
    if (!much) { charge(8); m->glow = 12; return; }
    m->hp -= much; m->glow = boss.kind == MADNESS ? 90 : hard >= 30 ? 60 : 15; start(8, m->p, 0); start(PARTS, m->p, 0); play_sound(S_PUNCH, m->p); points(20); charge(4);
    if (boss.kind == BATTLE || boss.kind == BATTLE_2) {
        Rival *q = &boss.rival[i]; float d[3] = { q->b.p[0] - team.b[team.who].p[0], 0, q->b.p[2] - team.b[team.who].p[2] }; one_long(d);
        for (int k = 0; k < 3; k++) q->b.v[k] = d[k] * (hard >= 30 ? 6 : 2.5f);
        q->b.v[1] = 1.6f; q->b.ground = 0; q->b.state = HURT; q->b.ticks = 0; q->b.act = I_HURT;
    }
    if (m->hp <= 0) { start(6, m->p, 0); start(2, m->p, 0); play_sound(S_GONE, m->p); points(200); boss.soft = 300; }
}

static int mark_strike(const float *p, float far, int hard) {
    int n = 0;
    if (boss.on && !boss.over) for (int i = 0; i < boss.marks; i++) if (boss.mark[i].hp > 0 && apart(p, boss.mark[i].p) < far + boss.mark[i].r) { mark_hit(i, hard); n++; }
    return n;
}

/* ------------------------------------------------------------------ its files */
static void close_boss(void) { if (boss.there) { unload_bank(&boss.b); free(boss.rules); } memset(&boss, 0, sizeof boss); }

static int main_model(const char *const *names) {       /* the name as the program has it, else the largest one */
    for (; *names; names++) { int k = model_of(&boss.b, *names); if (k >= 0) return k; }
    int best = 0; for (uint32_t i = 1; i < boss.b.meshes; i++) if (boss.b.mesh[i].r * (1 + (boss.b.mesh[i].bones > 0)) > boss.b.mesh[best].r * (1 + (boss.b.mesh[best].bones > 0))) best = i;
    return best;
}

static void open_boss(int level) {
    static const char *const names[][4] = { { "en_egghawk" }, { "" }, { "" }, { "en_eggalbtrs" }, { "" }, { "" }, { "en_kingpawn" }, { "en_lastboss_a", "en_metalsonic1st" }, { "en_lastboss_b", "en_metalsonic2nd" } };
    close_boss(); if (level < HAWK || level > OVERLORD) return;
    boss.kind = level; boss.model = -1; for (int i = 0; i < MARKS; i++) { mark_thing[i].list = 0x15; mark_thing[i].parts = 1; }
    if (level == RUSH_A || level == RUSH_B) { boss.there = boss.on = 1; return; }
    char n[16]; n[0] = 0;
    if (level == BATTLE || level == BATTLE_2) {         /* who stands on the other side there: the first against the third team, later against the second */
        int t = level == BATTLE ? (team_no + 2) & 3 : team_no ^ 1; if (t) sprintf(n, "TEAM%d.SHM", t); else strcpy(n, "TEAM.SHM");
        if (!fits_in(n, 1)) { strcpy(n, team_no ? "" : "TEAM.SHM"); if (!n[0]) { team_file(n, "SHM"); } if (!fits_in(n, 1)) n[0] = 0; }         /* those are not on the disc: against oneself */
    } else boss_file(level, n);
    if (!n[0] || !fits_in(n, 1)) { printf("SHV boss %d: its models are missing, or there is no room\n", level); return; }
    open_bank(&boss.b, n); boss.there = boss.on = 1;
    if (level == BATTLE || level == BATTLE_2) {
        uint32_t size, *h; *strrchr(n, '.') = 0; strcat(n, ".SHP"); h = boss.rules = load(n, &size, 1);
        boss.row = (const uint16_t *)((const SprayRec *)((const float *)((const uint16_t *)(h + 5) + ((h[1] + 1) & ~1)) + 3 * h[2]) + h[3]);
        static const char *const body[] = { "sonic_locator", "tails_locator", "knuckles_locator" };
        for (int i = 0; i < 3; i++) if ((rival_model[i] = model_of(&boss.b, body[i])) < 0) { boss.on = 0; return; }
    } else boss.model = main_model(names[level - HAWK]);
    printf("SHV boss %d: %s, %lu models, %lu motions\n", level, n, (unsigned long)boss.b.meshes, (unsigned long)boss.b.motions);
}

static void begin_boss(void) {                          /* when the team begins, and begins anew */
    static const float far[] = { 200, 110, 0, 210, 110, 0, 260, 300, 250 };
    if (!boss.there) return;
    int k = boss.kind - HAWK; boss.on = 1; boss.over = boss.ticks = boss.turn = boss.marks = boss.soft = boss.count = 0; boss.motion = -1;
    memcpy(boss.ahead_, team.begin_look, 12); cross(boss.side, boss.ahead_, (float[3]){ 0, 1, 0 });
    memcpy(boss.home, team.begin, 12); add(boss.home, boss.ahead_, k == 1 || k == 4 ? 2 * far[k] * .9f : far[k]); memcpy(boss.p, boss.home, 12); for (int i = 0; i < 3; i++) boss.look[i] = -boss.ahead_[i];
    float p[3] = { boss.home[0], boss.home[1] + 60, boss.home[2] }, low[3] = { p[0], p[1] - 400, p[2] }, f = ray(p, low, NULL);
    boss.high = f < 1 ? p[1] - 400 * f : team.begin[1]; boss.p[1] = boss.high;
    switch (boss.kind) {
    case HAWK: add_mark(of_game.hawk_hp, 22); break;
    case ALBATROSS: add_mark(of_game.alba_hp, 26); for (int i = 0; i < 6; i++) add_mark((&of_game.alba_a_hp)[i / 2], i < 2 ? 12 : i < 4 ? 10 : 9); break;
    case KING: add_mark(80, 16); add_mark(25, 12); add_mark(25, 12); break;
    case MADNESS: add_mark(10, 30); break;
    case OVERLORD: add_mark(8, 34); break;
    case BATTLE: case BATTLE_2:
        for (int i = 0; i < 3; i++) {
            Body *b = &boss.rival[i].b; memset(&boss.rival[i], 0, sizeof *boss.rival); memcpy(b->p, boss.home, 12); add(b->p, boss.side, i == 1 ? 15 : i == 2 ? -15 : 0); b->up[1] = 1; memcpy(b->look, boss.look, 12); b->state = AIR;
            add_mark(20, 6);
        }
    }
}

/* ------------------------------------------------------------------ what it does */
static void boss_shot(const float *from, float side, float speed) {
    if (boss.ticks < 150) return;                       /* time to look around */
    float to[3] = { who[0], who[1] + 5, who[2] }; add(to, boss.side, side); fire(from, to, speed, 0);
}

static void toward(const float *to, float most_) {      /* an even way, never in a jump */
    float d[3] = { to[0] - boss.p[0], to[1] - boss.p[1], to[2] - boss.p[2] }, l = sqrtf(dot3(d, d)); one_long(d); add(boss.p, d, fminf(l * .06f, most_));
}

static void face_team(float most_) { float d[3] = { who[0] - boss.p[0], 0, who[2] - boss.p[2] }; one_long(d); if (dot3(d, d) > .5f) turn_to(boss.look, d, most_); }

static void rivals(const float *c) {
    int first = -1, left_ = 0;
    for (int i = 0; i < 3; i++) if (boss.mark[i].hp > 0) left_++;
    for (int k = 0; k < 3 && first < 0; k++) { int i = (boss.ticks / 500 + k) % 3; if (boss.mark[i].hp > 0) first = i; }        /* each leads for a while */
    for (int i = 0; i < 3; i++) {
        Rival *q = &boss.rival[i]; Body *b = &q->b; if (boss.mark[i].hp <= 0) continue;
        float d[3] = { c[0] - b->p[0], 0, c[2] - b->p[2] }, l = sqrtf(dot3(d, d)), quick = i == 0 ? 1.9f : i == 1 ? 1.6f : 1.4f; one_long(d); b->ticks++;
        if (b->state == HURT) { if (b->ticks > 60 && b->ground) { b->state = RUNNING; b->ticks = 0; } }
        else if (b->state == PUNCH) {
            b->v[0] *= .9f; b->v[2] *= .9f;
            if (b->ticks == 14) { float h[3] = { b->p[0], b->p[1] + 5, b->p[2] }; add(h, b->look, 8); start(8, h, 0); if (fabsf(c[1] - b->p[1]) < 14 && l < (i == 2 ? 20 : 15) && team.b[team.who].state != HOMING && team.b[team.who].state != DUNK) hurt(h); }
            if (b->ticks > 40) { b->state = RUNNING; b->ticks = 0; q->bold = 90 + 30 * i; }
        } else if (b->ground) {
            float want[3] = { 0, 0, 0 };
            if (i == first) {
                if (q->bold) { q->bold--; want[0] = -d[0] * .6f + boss.side[0] * .8f; want[2] = -d[2] * .6f + boss.side[2] * .8f; }
                else { memcpy(want, d, 12); if (l < 15) { b->state = PUNCH; b->ticks = 0; b->at = 0; } else if (l > 60 && i == 1 && b->ticks % 200 == 0) { b->v[1] = 2; b->ground = 0; } }
            } else if (first >= 0) { const Body *o = &boss.rival[first].b; float g[3] = { o->p[0] - b->p[0], 0, o->p[2] - b->p[2] }; if (about(g[0], g[2]) > 24) { one_long(g); memcpy(want, g, 12); } }
            float over_[3] = { b->p[0] + want[0] * 12, b->p[1] + 24, b->p[2] + want[2] * 12 }, deep[3] = { over_[0], over_[1] - 64, over_[2] };
            if ((want[0] != 0 || want[2] != 0) && ray(over_, deep, NULL) >= 1) { want[0] = want[2] = 0; b->v[0] *= .7f; b->v[2] *= .7f; q->bold = 0; }      /* not over the edge by itself */
            for (int k = 0; k < 3; k += 2) b->v[k] += (want[k] * quick - b->v[k]) * .08f;
        }
        b->v[1] -= b->ground ? 0 : .1f; add(b->p, b->v, 1);
        float from[3] = { b->p[0], b->p[1] + 8, b->p[2] }, low[3] = { b->p[0], b->p[1] - (b->ground ? 3 : 0), b->p[2] }, f = b->v[1] > 0 && !b->ground ? 1 : ray(from, low, NULL);
        if (f < 1) { b->p[1] = from[1] + (low[1] - from[1]) * f; if (!b->ground) b->v[1] = 0; b->ground = 1; } else b->ground = 0;
        float speed_ = about(b->v[0], b->v[2]); if (speed_ > .1f && b->state != HURT) { float g[3] = { b->v[0], 0, b->v[2] }; one_long(g); turn_to(b->look, b->state == PUNCH ? d : g, .15f); } else if (b->state != HURT) turn_to(b->look, d, .1f);
        b->act = b->state == HURT ? I_HURT : b->state == PUNCH ? I_ATTACK : !b->ground ? I_FALL : speed_ > 1.3f ? I_MID : speed_ > .5f ? I_SLOW : speed_ > .1f ? I_WALK : I_IDLE;
        memcpy(boss.mark[i].p, b->p, 12); boss.mark[i].p[1] += 6;
        if (b->p[1] < boss.high - 150) { boss.mark[i].hp = 0; points(500); play_sound(S_GONE, NULL); }           /* over the edge */
    }
    if (!left_) boss.over = 1;
}

static void boss_tick(void) {
    if (!boss.on || !team.on || team.won || boss.marks + (boss.kind == RUSH_A || boss.kind == RUSH_B) == 0) return;
    int t = boss.ticks++, all = 0; const float *c = who; const Body *lead_body = &team.b[team.who]; float to[3], q[3];
    for (int i = 0; i < boss.marks; i++) if (boss.mark[i].glow) boss.mark[i].glow--;
    if (boss.over) {                                    /* three seconds of fire, then the level is done */
        if (boss.over % 12 == 1 && boss.marks && boss.kind != BATTLE && boss.kind != BATTLE_2) { for (int k = 0; k < 3; k++) q[k] = boss.p[k] + (chance() - .5f) * 50; q[1] += 15; start(6, q, 0); burst("ef_bomb", q, boss.ahead_, 30, 30, 4); play_sound(S_GONE, q); boss.p[1] -= .3f; }
        if (++boss.over > 180) { team.won = 1; boss.on = 0; points(1000); play_sound(S_GOAL, NULL); }
        return;
    }
    if (boss.soft) boss.soft--;
    for (int i = 1; i < boss.marks; i++) all += boss.mark[i].hp > 0;
    face_team(boss.kind == KING ? .02f : .04f);
    switch (boss.kind) {
    case HAWK: case ALBATROSS: {                        /* ahead of the team: high up it shoots, then it comes low */
        int span = boss.kind == HAWK ? 720 : 840, x = t % span, low = x > span / 2 && x < span - 90; boss.low = low;
        memcpy(to, c, 12); add(to, boss.ahead_, low ? 70 : 170); add(to, boss.side, low ? 0 : 45 * fsin_of(t * 180)); to[1] = fminf(c[1], boss.high + 60) + (low ? 16 : 62); toward(to, low ? 7 : 8);
        memcpy(boss.mark[0].p, boss.p, 12); boss.mark[0].shut = all > 0;
        for (int i = 1; i < boss.marks; i++) { memcpy(boss.mark[i].p, boss.p, 12); add(boss.mark[i].p, boss.side, (i & 1 ? 1 : -1) * (12 + 9 * ((i + 1) / 2))); boss.mark[i].p[1] += 3 - 4 * (i > 4); }
        if (!low && boss.kind == HAWK && x % 120 < 24 && x % 8 == 0) boss_shot(boss.p, 10 - (x % 120), 4);
        if (boss.kind == ALBATROSS && x % 40 == 0 && boss.marks > 1) { int i = 1 + t / 40 % (boss.marks - 1); if (boss.mark[i].hp > 0) boss_shot(boss.mark[i].p, 0, 3.5f); else if (!all && !low && x % 80 == 0) boss_shot(boss.p, 0, 4.5f); }
        break; }
    case KING: {                                        /* it stands, runs at the team, stands again, leaps and throws missiles */
        static const short ends[] = { 160, 215, 270, 330, 510, 570 };
        int x = t % 570, part = 0; while (x >= ends[part]) part++;
        if (boss.soft > 240) part = 0;                  /* a shield just broke */
        if (part == 1) { add(boss.p, boss.look, 2.4f); float d[3] = { boss.p[0] - boss.home[0], 0, boss.p[2] - boss.home[2] }; if (about(d[0], d[2]) > 260) { one_long(d); for (int k = 0; k < 3; k += 2) boss.p[k] = boss.home[k] + d[k] * 260; } }
        boss.p[1] = boss.high + (part == 4 ? 70 * sinf((x - 330) * F_PI / 180) : 0);
        if (part == 4 && (x == 375 || x == 405 || x == 435)) { memcpy(q, boss.p, 12); q[1] += 20; boss_shot(q, (x - 405) * .5f, 3); }
        if (x == 510 && boss.soft <= 240) { memcpy(q, boss.p, 12); start(3, q, 0); start(0x24, q, 0); play_sound(S_LANDS, NULL); if (lead_body->ground && apart(c, boss.p) < 60) hurt(boss.p); }
        float across[3]; cross(across, boss.look, (float[3]){ 0, 1, 0 });
        for (int i = 0; i < 3; i++) { memcpy(boss.mark[i].p, boss.p, 12); boss.mark[i].p[1] += 16; if (i) { add(boss.mark[i].p, boss.look, 14); add(boss.mark[i].p, across, i == 1 ? 10 : -10); } }
        boss.mark[0].shut = all > 0; boss.turn = part;
        break; }
    case MADNESS: {                                     /* after a while it is open to another one: the fast, the one who flies, the strong */
        int kind = t / ASKED % 3, x = t % ASKED; boss.turn = kind; memcpy(boss.p, boss.home, 12); boss.p[1] = boss.high;
        memcpy(boss.mark[0].p, boss.p, 12); boss.mark[0].p[1] += 24; boss.mark[0].shut = team.who != kind;
        memcpy(q, boss.p, 12); q[1] += 40; add(q, boss.look, 20);
        if (x > 130 && x < 510) { if (kind == 0 && x % 30 == 0) boss_shot(q, 0, 5); if (kind == 1 && x % 90 < 3) boss_shot(q, 30 * (x % 90 - 1), 3); if (kind == 2 && x % 120 < 5) boss_shot(q, 20 * (x % 120 - 2), 3.5f); }
        break; }
    case OVERLORD: {                                    /* in the sky: only the whole team can hurt it, and hitting what it throws fills the gauge */
        for (int k = 0; k < 3; k++) to[k] = boss.home[k] + boss.side[k] * 50 * fsin_of(t * 120);
        to[1] = boss.home[1] + 20 * fsin_of(t * 210); toward(to, 3);
        memcpy(boss.mark[0].p, boss.p, 12); boss.mark[0].shut = 1;
        if (t % 90 < 9 && t % 3 == 0) boss_shot(boss.p, 25 * (t % 90 / 3 - 1), 3.5f);
        break; }
    case RUSH_A: case RUSH_B:
        if (t % 30) return;
        for (uint32_t i = 0; i < things.count; i++) all += enemy(&things.r[i]) && !gone(&things.r[i]);
        if (!boss.count) { if (!(boss.count = all)) boss.on = 0; } else if (!all) boss.over = 1;
        return;
    case BATTLE: case BATTLE_2: rivals(c); return;
    }
    if (boss.kind != OVERLORD && apart(c, boss.mark[0].p) < boss.mark[0].r + 2 && lead_body->state != HOMING && lead_body->state != PUNCH && lead_body->state != DUNK && lead_body->act != I_BALL && !(boss.soft > 200)) hurt(boss.mark[0].p);
    if (boss.mark[0].hp <= 0) { boss.over = 1; play_sound(S_GONE, NULL); }
}

/* ------------------------------------------------------------------ the last one is met in the air */
static void soar(Body *b, uint32_t hit, float jx, float jy) {
    static float off[2]; static int dash;
    if (boss.ticks < 2) { off[0] = off[1] = 0; dash = 0; }
    off[0] = fminf(fmaxf(off[0] + jx * 1.3f, -70), 70); off[1] = fminf(fmaxf(off[1] + jy * 1.3f, -45), 45);
    if (hit & (CONT_A | CONT_X) && !dash) { dash = 60; play_sound(S_HOMING, NULL); speak(0, V_ATTACK); }
    float ahead2 = dash ? (dash > 30 ? 60 - dash : dash) / 30.f : 0;
    for (int i = 0; i < 3; i++) {
        float p[3]; memcpy(p, team.begin, 12); add(p, boss.side, off[0] + (i == team.who ? 0 : i == (team.who + 1) % 3 ? 14 : -14)); p[1] += off[1] + 20 - (i == team.who ? 0 : 5);
        if (i == team.who) for (int k = 0; k < 3; k++) p[k] += (boss.p[k] - p[k]) * ahead2 * .95f;
        for (int k = 0; k < 3; k++) { team.b[i].v[k] = 0; team.b[i].p[k] += (p[k] - team.b[i].p[k]) * (dash && i == team.who ? .5f : .2f); }
        memcpy(team.b[i].look, boss.ahead_, 12); team.b[i].up[0] = team.b[i].up[2] = 0; team.b[i].up[1] = 1; team.b[i].state = FLYING; team.b[i].act = dash && i == team.who ? I_BALL : I_FLY; team.b[i].ground = 0;
    }
    if (dash) { dash--; float c[3] = { b->p[0], b->p[1] + 5, b->p[2] }; if (mark_strike(c, 10, 3)) { start(8, c, 0); charge(10); if (dash > 30) dash = 60 - dash; } }
    for (int i = 0; i < 32; i++) if (dash && shot[i].state == 1 && !shot[i].mine && apart(shot[i].p, b->p) < 16) { shot[i].state = 2; shot[i].fade = 1; charge(6); play_sound(S_BALLOON, NULL); }
}

/* ------------------------------------------------------------------ what is to be seen of it */
static const MotionRec *boss_motion(const MeshRec *m) {
    static const char *const idle[][5] = { { "EggHawk_idle", "egghawk01" }, { "" }, { "" }, { "EggAlbatross_idle", "en_eggalbtrs" }, { "" }, { "" }, { "en_kingpawn_start" }, { "en_lastboss_a_r_stand" }, { "en_lastboss_b_fly" } };
    static const char *const king[] = { "en_kingpawn_grd", "en_kingpawn_ata", "en_kingpawn_grd", "en_kingpawn_start", "en_kingpawn_fly", "en_kingpawn_grdb" }, *const mad[] = { "en_lastboss_a_r_stand", "en_lastboss_a_c_stand", "en_lastboss_a_d_stand" },
        *const shoots[] = { "en_lastboss_a_r_fire", "en_lastboss_a_c_msl_loop", "en_lastboss_a_d_fire" };
    const char *want[3] = { NULL, NULL, idle[boss.kind - HAWK][0] }; int x = boss.ticks % ASKED;
    if (boss.kind == KING) { want[1] = king[boss.turn % 6]; want[0] = boss.over ? "en_kingpawn_end" : boss.soft > 240 ? "en_kingpawn_dmg" : NULL; }
    if (boss.kind == MADNESS) { want[1] = mad[boss.turn % 3]; want[0] = boss.mark[0].glow ? "en_lastboss_a_r_damage" : x > 130 && x < 510 ? shoots[boss.turn % 3] : NULL; }
    if (boss.kind == OVERLORD) want[1] = boss.ticks % 90 < 30 ? "en_lastboss_b_msl" : NULL;
    for (int i = 0; i < 3; i++) if (want[i]) for (uint32_t k = 0; k < boss.b.motions; k++) if (!strcasecmp(boss.b.motion[k].name, want[i]) && fits(m, &boss.b.motion[k])) return &boss.b.motion[k];
    for (uint32_t k = 0; k < boss.b.motions; k++) if (!boss.b.motion[k].kind && fits(m, &boss.b.motion[k])) return &boss.b.motion[k];
    return NULL;
}

static void draw_boss(int list) {
    static float bones[3][BONES][12], place[3][12]; static int ok[3]; static float before;
    if (!boss.there || !team.on || boss.kind == RUSH_A || boss.kind == RUSH_B || (!boss.on && !boss.over)) return;
    int fight = boss.kind == BATTLE || boss.kind == BATTLE_2, n = fight ? 3 : 1; float dt = now_ - before;
    if (!list) before = now_;
    if (dt < 0 || dt > .2f) dt = 0;
    for (int i = 0; i < n; i++) {
        Mark *k = &boss.mark[i]; if (fight && k->hp <= 0) continue;
        const MeshRec *m = &boss.b.mesh[fight ? rival_model[i] : boss.model];
        if (!list) {
            const MotionRec *z = NULL; float t;
            if (fight) {
                Body *b = &boss.rival[i].b; if (b->act != b->was) { b->was = b->act; b->at = 0; } b->at += dt;
                int r = boss.row[i * MOVES + b->act]; if (!r) r = boss.row[i * MOVES + I_IDLE]; if (r && fits(m, &boss.b.motion[r - 1])) z = &boss.b.motion[r - 1]; t = b->at; stand_at(place[i], b->p, b->up, b->look);
            } else { z = boss_motion(m); int now2 = z ? z - boss.b.motion : -1; if (now2 != boss.motion) { boss.motion = now2; boss.at = 0; } boss.at += dt; t = boss.at; stand_at(place[i], boss.p, (float[3]){ 0, 1, 0 }, boss.look); }
            ok[i] = z != NULL; if (z) pose(&boss.b, m, z, fmodf(t, z->length), bones[i]);
        }
        static const float flash_[3] = { 3, 3, 3 }, open_[3][3] = { { .6f, .8f, 1.6f }, { 1.5f, 1.4f, .6f }, { 1.6f, .6f, .5f } };
        How how = { place[i], 1, ok[i] ? (const float (*)[12])bones[i] : NULL, NULL, &things.lamp[things.lamps > 4 ? 4 : 0], 1, 1, 0, k->glow && k->glow / 3 & 1 ? flash_ : boss.kind == MADNESS ? open_[boss.turn % 3] : NULL, 0, 0, 0 };
        draw_mesh(&boss.b, m, list, &how);
    }
}

static void draw_bar(void) {                            /* how much is left of it */
    if (!boss.on || !boss.marks || boss.over) return;
    int hp = 0, most_ = 0; for (int i = 0; i < boss.marks; i++) { hp += boss.mark[i].hp > 0 ? boss.mark[i].hp : 0; most_ += boss.mark[i].most; }
    quad(&plain[1], 358, 440, 244, 16, 0, 0, 0xb0000000, 1.3f); if (hp) quad(&plain[1], 360, 442, 240.f * hp / most_, 12, 0, 0, hp * 4 < most_ ? 0xffff3020 : 0xfff0b020, 1.31f);
}
