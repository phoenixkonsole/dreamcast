/* What the figures of the other three teams fight with, and the attacks of these teams. Part of viewer.c, after the hits of play.h. (c) 2026 Pascal Papara, GPL v3
   What is in of_game (values.h) comes from the game, as far as the converter found it; the other speeds, reaches and times are our own. The game's own models are used where they are there, sparks where they are not */
enum { SONIC, TAILS, KNUCKLES, SHADOW, ROUGE, OMEGA, AMY, CREAM, BIG, ESPIO, CHARMY, VECTOR };
#define FIGURE(w) (3 * team_no + (w))
enum { BOMB = 1, CHEESE, MISSILE, GUM };
typedef struct { float p[3], v[3], from[3], size; int kind, ticks, lies, back; const ThingRec *to; } Arm;
static Arm arm[24];
enum { HAMMER, ROD, UMBRELLA, GUN_R, GUN_L, STING, BITE, GUM_, CHEESE_, HEART, ROCKET, LEAVES_, ARMS };
static int team_arm[ARMS];                              /* models: see ARM_NAMES */
static const char *const ARM_NAMES[ARMS] = { "amy_hammer", "fish_stick", "umbrella", "omega_r_gun", "omega_l_gun", "be_atc_hari", "ve_atc_a", "ve_gum", "cheese", "ro_atc_bomb", "ef_omgmiss", "es_konoha" };
static void open_arms(void) { for (int i = 0; i < ARMS; i++) team_arm[i] = model_of(&team_bank, ARM_NAMES[i]); memset(arm, 0, sizeof arm); }

static Arm *throw_(int kind, const float *p, const float *v, float size) {
    for (unsigned i = 0; i < sizeof arm / sizeof *arm; i++) if (!arm[i].kind) {
        Arm *a = &arm[i]; memset(a, 0, sizeof *a); a->kind = kind; a->size = size; memcpy(a->p, p, 12); memcpy(a->from, p, 12); memcpy(a->v, v, 12);
        return a;
    }
    return NULL;
}

/* who is hit but stands stays numb for a while */
static int numb(const float *p, float far, int hard) { int n = strike(p, far, hard); if (n) strike(p, far, 0); return n; }

static void bang(const float *p, float far) {
    start(8, p, 0); start(3, p, 0); burst("ef_bomb", p, (float[3]){ 0, 0, 1 }, far, 24, 9); play_sound(S_LANDS, p);
}

static int touches(const float *p, float r) {
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i]; float q[3], far;
        if (fabsf(t->p[0] - p[0]) < 400 && fabsf(t->p[2] - p[2]) < 400 && place_of(t, q, &far) && apart(p, q) < far + r) return 1;
    }
    return 0;
}

static void arms_tick(void) {
    const float third[] = { 1, of_game.fist_hard, of_game.fist_harder, of_game.fist_harder };
    for (unsigned i = 0; i < sizeof arm / sizeof *arm; i++) {
        Arm *a = &arm[i]; if (!a->kind) continue;
        float was[3], n[3], r; int over = 0; memcpy(was, a->p, 12); a->ticks++;
        switch (a->kind) {
        case BOMB:                                      /* a ring that is none: it falls, slides a little and lies there until somebody comes */
            a->size = fminf(a->size + of_game.bomb_grow, 1);
            if (!a->lies) {
                a->v[1] -= of_game.bomb_fall; float to[3]; memcpy(to, a->p, 12); add(to, a->v, 1); to[1] -= 4;
                float f = ray(a->p, to, n);
                if (f < 1) { for (int k = 0; k < 3; k++) a->p[k] += (to[k] - a->p[k]) * f; a->p[1] += 4; a->v[0] *= of_game.bomb_slide; a->v[1] = 0; a->v[2] *= of_game.bomb_slide; a->lies = about(a->v[0], a->v[2]) < of_game.bomb_rest; }
                else add(a->p, a->v, 1);
            }
            if (touches(a->p, 9) || a->ticks > 1000) { numb(a->p, 18, 1); bang(a->p, 18); a->kind = 0; }
            break;
        case CHEESE: {                                  /* there and back again */
            float *home = team.b[1].p, goal[3] = { home[0], home[1] + 10, home[2] };
            if (!a->back && (!a->to || !place_of(a->to, goal, &r) || a->ticks > 80)) a->back = 1;
            float d[3] = { goal[0] - a->p[0], goal[1] - a->p[1], goal[2] - a->p[2] }, l = sqrtf(dot3(d, d)); one_long(d); add(a->p, d, fminf(3.8f, l)); memcpy(a->v, d, 12);
            if (l < 8) { if (a->back) a->kind = 0; else { numb(a->p, 6, 2); start(8, a->p, 0); a->back = 1; } }
            break; }
        case MISSILE:
            add(a->p, a->v, 1); if (a->ticks % 3 == 0) start(SMOKE, a->p, 0);
            over = touches(a->p, 5) || apart(a->p, a->from) > of_game.missile_far || ray(was, a->p, n) < 1;
            if (over) { memcpy(a->p, was, 12); strike(a->p, 14, 2); bang(a->p, 14); a->kind = 0; }
            break;
        case GUM:                                       /* it swells and gets slower */
            a->size = fminf(a->size + of_game.gum_grow, 1); add(a->p, a->v, 1); if (dot3(a->v, a->v) > 1) for (int k = 0; k < 3; k++) a->v[k] *= of_game.gum_slow;
            over = touches(a->p, 9 * a->size) || apart(a->p, a->from) > of_game.gum_far || a->ticks > of_game.gum_time || ray(was, a->p, n) < 1;
            if (over) { memcpy(a->p, was, 12); strike(a->p, 13, third[team.level[2]] / 2 + 1); start(8, a->p, 0); play_sound(S_BALLOON, a->p); a->kind = 0; }
            break;
        }
    }
}

/* fire out of a hand or a mouth */
static void flame(const float *p, const float *look_, Jet **j, int hit_) {
    float back_[3] = { -look_[0], 0, -look_[2] }; int far = 1;
    for (int k = 0; k < 3; k++) {
        float c[3]; memcpy(c, p, 12); add(c, look_, 5 + 13 * k); burn(&j[k], FLAMES, c, back_);
        if (hit_ && far && strike(c, 9, 1)) far = 0;
    }
}

/* what the one who flies does on the ground while the others are still on their way: 1: it did */
static int alone(Body *b) {
    float up_[3] = { b->p[0], b->p[1] + 8, b->p[2] }; static const float side[] = { .2f, 0, -.2f };
    switch (FIGURE(1)) {
    case TAILS: case ROUGE:
        for (int i = 0; i < 3; i++) { float a = atan2f(b->look[0], b->look[2]) + side[i], v[3] = { fsin(a), 1, fcos(a) }; throw_(BOMB, up_, v, .25f); }
        play_sound(S_SPRING, NULL); break;
    case CREAM: {
        float at[3]; Arm *a = throw_(CHEESE, up_, (float[3]){ 0, 0, 0 }, 1); if (a && !(a->to = prey(b, 100, 0, .5f, at))) { a->back = 0; a->ticks = 60; }
        play_sound(S_FLY, NULL); break; }
    case CHARMY: { float c[3] = { b->p[0] + b->look[0] * 8, b->p[1] + 5, b->p[2] + b->look[2] * 8 }; if (strike(c, 8, 2)) start(8, c, 0); play_sound(S_PUNCH, NULL); break; }
    }
    return 1;
}

/* the third blow of Omega and Vector is none: fire, and with all levels missiles or gum. 1: it is still going */
static int breathe(Body *b, int t) {
    static Jet *j[2][3]; int who_ = FIGURE(2);
    if (who_ != OMEGA && who_ != VECTOR) return 0;
    float mouth[3] = { b->p[0] + b->look[0] * 5, b->p[1] + 10, b->p[2] + b->look[2] * 5 };
    if (t == 1) { memset(j, 0, sizeof j); play_sound(S_DUNK, NULL); }
    if (team.level[2] < 3) { for (int i = 0; i < (who_ == OMEGA ? 2 : 1); i++) flame(who_ == OMEGA ? team_hand[i] : mouth, b->look, j[i], t % 10 == 4); }
    else if (who_ == OMEGA && t % 5 == 0) { float v[3] = { b->look[0] * 2.8f, 0, b->look[2] * 2.8f }; throw_(MISSILE, team_hand[t / 5 & 1], v, 1); play_sound(S_SHOT, NULL); }
    else if (who_ == VECTOR && t % 9 == 0) { float v[3] = { b->look[0] * 2.4f, 0, b->look[2] * 2.4f }; throw_(GUM, mouth, v, .3f); play_sound(S_GATHER, NULL); }
    return t < of_game.breath_time;
}

static void draw_model(int k, const float *m, int list, float grow, float alpha) {
    float one[12]; memcpy(one, m, 48); for (int i = 0; i < 9; i++) one[i] *= grow;
    How how = { one, grow, NULL, NULL, &things.lamp[things.lamps > 4 ? 4 : 0], 1, 1, 0, NULL, 0, 0, 0 }; how.alpha = alpha;
    if (k >= 0) draw_mesh(&team_bank, &team_bank.mesh[k], list, &how);
}

static void draw_arms(int list) {
    static int of = -2, ring, ball; if (of != team_there) { of = team_there; ring = model_of(&team_bank, "obj_ring"); ball = model_of(&team_bank, "ef_chrball2"); }
    for (unsigned i = 0; i < sizeof arm / sizeof *arm; i++) {
        const Arm *a = &arm[i]; float m[12]; if (!a->kind) continue;
        int k = a->kind == BOMB ? team_arm[HEART] >= 0 ? team_arm[HEART] : ring : a->kind == CHEESE ? team_arm[CHEESE_] : a->kind == MISSILE ? team_arm[ROCKET] : team_arm[GUM_];
        if (a->kind == MISSILE || a->kind == CHEESE) { float l[3]; memcpy(l, a->v, 12); one_long(l); if (dot3(l, l) < .5f || fabsf(l[1]) > .95f) { l[0] = l[1] = 0; l[2] = 1; } stand_at(m, a->p, (float[3]){ 0, 1, 0 }, l); }
        else about_y(m, a->kind == BOMB ? fmodf(a->ticks, 360) : 0, a->p[0], a->p[1], a->p[2]);
        if (k >= 0) draw_model(k, m, list, a->size, 1);
        else if (ball >= 0) draw_model(ball, m, list, a->size * (a->kind == GUM ? 1 : .5f), .8f);
    }
}

/* what one holds in the hand while it fights. hand: where the hand is and how it is turned */
static int held_arm(int who_, const Body *b, int side) {
    switch (FIGURE(who_)) {
    case AMY: return side == 0 && (b->state == WHIRL || b->state == HOMING) ? team_arm[HAMMER] : -1;
    case BIG: return side ? -1 : b->state == PUNCH ? team_arm[ROD] : b->state == GLIDING || b->state == DUNK ? team_arm[UMBRELLA] : -1;
    case CREAM: return side == 0 && b->state == GLIDING ? team_arm[UMBRELLA] : -1;
    case OMEGA: return b->state == PUNCH && team.punches == 3 ? team_arm[side ? GUN_L : GUN_R] : -1;
    case CHARMY: return side == 0 && b->state == PUNCH ? team_arm[STING] : -1;
    case VECTOR: return side == 0 && b->state == PUNCH && team.punches < 3 ? team_arm[BITE] : -1;
    }
    return -1;
}

/* ------------------------------------------------------------------ the attack of a whole team: Shadow's, Amy's, Espio's */
#define OTHER_DARK ((int)of_game.dark_hit)              /* when it hits */
#define OTHER_ROSE ((int)of_game.rose_hit)
#define OTHER_CHAOTIX of_game.band_c
#define OTHER_END of_game.dark_end
#define OTHER_END_CHAOTIX of_game.band_end
static void team_call(int i) { speak(i, heard[MORE_SAID + 3 * (V_TEAM - V_HURT) + i].h == SFXHND_INVALID ? V_ATTACK : V_TEAM); }

static int hit_all(const float *m, int hard) {
    int n = mark_strike(m, BLAST_FAR, hard);
    for (uint32_t i = 0; i < things.count; i++) { const ThingRec *e = &things.r[i]; float q[3], l; if (enemy(e) && place_of(e, q, &l) && apart(q, m) < BLAST_FAR) { hit_it(e, hard); n += gone(e); } }
    return n;
}

static void other_blast(Body *b) {
    static Jet *j[3]; int t = ++team.blast, end = team_no == 3 ? OTHER_END_CHAOTIX : OTHER_END; float *c = team.blast_at;
    if (t == 1) { memset(j, 0, sizeof j); memcpy(c, b->p, 12); memcpy(team.blast_look, b->look, 12); play_sound(S_TEAM, NULL); start(8, b->p, 0); }
    float m[3] = { c[0], c[1] + 5, c[2] }, ahead_[3] = { c[0] + 5 * team.blast_look[0], c[1] + 5, c[2] + 5 * team.blast_look[2] };
    for (int i = 0; i < 3; i++) { team.b[i].v[0] = team.b[i].v[1] = team.b[i].v[2] = 0; if (t < end) team.b[i].act = team_no == 3 && t >= of_game.band_a ? I_WIN : I_IDLE; }
    team.flash = 0;
    if (team_no == 1) {                                 /* a flash, two globes that swallow all, and then time stands still */
        if (t == of_game.dark_call) team_call(0);
        if (t >= of_game.dark_globes && t < OTHER_DARK) burn(&j[0], 0x26, ahead_, b->look);
        if (t >= of_game.dark_dim && t < of_game.dark_dim2) team.flash = (t / 4 & 1) * .35f;
        if (t == of_game.dark_globes + 1) for (int i = 0; i < 2; i++) { Show *q = burst(i ? "ef_fdunk_hita" : "ef_bomb", m, b->look, 60, 100, i ? -5 : 5); (void)q; }
        if (t == OTHER_DARK) { hit_all(m, 30); for (int i = 0; i < 2; i++) burst(i ? "ef_fdunk_hita" : "ef_bomb", m, b->look, BLAST_FAR, 60, i ? -7 : 7); play_sound(S_LANDS, NULL); }
        if (t >= OTHER_DARK && t < OTHER_DARK + 50) team.flash = 1 - (t - OTHER_DARK) / 50.f;
    } else if (team_no == 2) {                          /* flowers; then all are fast, safe and better */
        if (t == of_game.rose_call) team_call(0);
        if (t == of_game.rose_call2) team_call(1);
        float far[3] = { c[0] + of_game.rose_out * team.blast_look[0], c[1] + of_game.rose_up, c[2] + of_game.rose_out * team.blast_look[2] };
        if (t > 30 && t % 12 == 0) { float a = t * .35f, p[3] = { c[0] + 30 * fsin(a), c[1] + 15 + t * .1f, c[2] + 30 * fcos(a) }; start(0x29, p, 0); }
        if (t >= OTHER_ROSE) burn(&j[0], 0x22, far, b->look);
        if (t == OTHER_ROSE) { hit_all(m, 30); burst("ef_tshoot_hita", m, b->look, BLAST_FAR, 60, 6); play_sound(S_LANDS, NULL); }
        if (t >= OTHER_ROSE && t < OTHER_ROSE + 40) team.flash = .8f * (1 - (t - OTHER_ROSE) / 40.f);
    } else {                                            /* a concert: a light on each, one after the other, and what hears it bursts */
        const float on[] = { of_game.band_a, of_game.band_b, of_game.band_c };
        for (int i = 0; i < 3; i++) if (t == on[i]) { team_call(i); play_sound(S_STEP, NULL); start(OPENED, team.b[i].p, 0); }
        if (t >= OTHER_CHAOTIX) {
            int n = hit_all(m, 30); if (n) more_rings(10 * n);      /* how many rings there are for one is our own */
            if (t % 60 == 0) burst("ef_tshoot_hita", m, b->look, BLAST_FAR, 50, 6);
        }
        for (int i = 0; i < 3; i++) if (t >= on[i]) { float p[3] = { team.b[i].p[0], team.b[i].p[1] + 10, team.b[i].p[2] }; burn(&j[i], 0x23, p, b->look); }
    }
    if (t < end) return;
    for (int i = 0; i < 3; i++) memcpy(team.b[i].look, team.blast_look, 12);
    b = &team.b[team.who]; b->state = b->ground ? RUNNING : AIR; b->act = b->ground ? I_IDLE : I_FALL; b->ticks = 0;
    team.blast = 0; if (team.safe < 60) team.safe = 60; team.drain = team.drains = team_no == 2 ? of_game.drain_rose : of_game.blast_drain;
    if (team_no == 1) team.still = of_game.still_time;
    if (team_no == 2) { team.fast = of_game.fast_time; team.sure = team.safe = of_game.sure_time; team.barrier = 1; for (int i = 0; i < 3; i++) better(i); play_sound(S_BARRIER, NULL); }
}
