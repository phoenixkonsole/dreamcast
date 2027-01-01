/* Title, name of the level, what is shown while playing, break and the end of a level. Part of viewer.c. (c) 2026 Pascal Papara, GPL v3
   The pictures, where they are and how they move, where the figures stand, the bonus for time (values.h) and the marks are those of the game (TITLE.SHD, PLAY.SHD, Snn.SHD, GAME.TXT); how one chooses a team and a level is our own */
enum { NO_MENU, LOGO, TITLE, CARD, PLAYING, BREAK, SETTING, CLOSES, CLEAR, CHOOSE };
enum { GO_ON, BEGIN_LEVEL, TO_TITLE, TO_FILES, NEXT_LEVEL };
static int title_there;
static struct { int mode, item, then, was, text, swapped, bonus, mark, lead, leads, phase, wait, count, all, own[3], up[3], hurry; float at, go; } menu;
static const uint32_t WHITE[4] = { ~0u, ~0u, ~0u, ~0u }, PALE[4] = { 0x60ffffff, 0x60ffffff, 0x60ffffff, 0x60ffffff };

/* GAME.TXT: what comes after what for each team, and the marks: see story.py */
static struct {
    char row[5][40][8]; int n[5]; int team, at, single; const char *now;     /* single: only this level */
    struct { char name[4]; int time, n[16]; } mark[40]; int marks;
    struct { char name[4]; int n[30]; } from[40]; int froms;       /* where the teams begin */
    struct { char level[4], name[8]; int team; } scene[60]; int scenes;
    struct { char level[4], name[9]; } boss[12]; int bosses;      /* their models */
      /* scenes drawn in a level */
} tale;

static void boss_file(int level, char *n) { for (int i = 0; i < tale.bosses; i++) if (atoi(tale.boss[i].level + 1) == level) sprintf(n, "%s.SHM", tale.boss[i].name); }
static int has_level(const char *n);

static const char *const teams_[] = { "Sonic, Tails, Knuckles", "Shadow, Rouge, Omega", "Amy, Cream, Big", "Espio, Charmy, Vector", "Sonic, Tails, Knuckles: last" };

static void open_tale(void) {
    uint32_t size; char *t = load("GAME.TXT", &size, 0), *p = t, *end;
    if (!t) return;
    for (t[size] = 0; *p; p = end) {
        char w[8]; int k, n = 0;
        end = p + strcspn(p, "\n"); if (*end) *end++ = 0;
        if (sscanf(p, "team %d%n", &n, &k) == 1 && n >= 0 && n < 5) { for (int j; tale.n[n] < 40 && sscanf(p + k, "%7s%n", w, &j) == 1; k += j) if (w[0] == 'E' || has_level(w)) strcpy(tale.row[n][tale.n[n]++], w); }
        else if ((sscanf(p, "rank %3s%n", w, &k) == 1 || sscanf(p, "time %3s%n", w, &k) == 1) && tale.marks < 40) {
            strcpy(tale.mark[tale.marks].name, w); tale.mark[tale.marks].time = *p == 't';
            for (int j; n < 16 && sscanf(p + k, "%d%n", &tale.mark[tale.marks].n[n], &j) == 1; n++) k += j;
            tale.marks += n == 16;
        } else if (sscanf(p, "from %3s%n", w, &k) == 1 && tale.froms < 40) {
            strcpy(tale.from[tale.froms].name, w);
            for (int j; n < 30 && sscanf(p + k, "%d%n", &tale.from[tale.froms].n[n], &j) == 1; n++) k += j;
            tale.froms += n == 30;
        } else if (tale.scenes < 60 && sscanf(p, "scene %d %3s %7s", &tale.scene[tale.scenes].team, tale.scene[tale.scenes].level, tale.scene[tale.scenes].name) == 3) tale.scenes++;
        else if (tale.bosses < 12 && sscanf(p, "boss %3s %8s", tale.boss[tale.bosses].level, tale.boss[tale.bosses].name) == 2) tale.bosses++;
    }
    free(t);
}

/* levels of a team, one after the other; k: which one; NULL: there are no more */
static const char *level_of(int t, int k) { for (int i = 0; i < tale.n[t]; i++) if (tale.row[t][i][0] == 'S' && !k--) return tale.row[t][i]; return NULL; }
static int to_choose(void) { int n = 0; for (int t = 0; t < 5; t++) n += tale.n[t] > 0; return n > 1 || (n && level_of(tale.team, 1)); }

static void choose(int team_, int level_) {             /* level_ 0: from the beginning */
    static char shown[16]; char n[16]; const char *l = NULL;
    for (tale.team = (team_ + 5) % 5; !tale.n[tale.team]; tale.team = (tale.team + (team_ < 0 ? 4 : 1)) % 5);
    int all = 0; while (level_of(tale.team, all)) all++;
    menu.item = (level_ + all + 1) % (all + 1); l = level_of(tale.team, menu.item ? menu.item - 1 : 0);
    snprintf(n, sizeof n, "%s.SHD", l ? l : ""); if (strcmp(n, shown) || !stage_.file) { strcpy(shown, n); close_screens(&stage_); if (l) open_screens(&stage_, n); }
    say(0, "< Team  %s >", teams_[tale.team]); if (menu.item) say(1, "Level %.2s   (%d of %d)", l + 1, menu.item, all); else say(1, "From the beginning   (%d levels)", all);
    say(2, "A: begin   B: back   up, down: level");
    menu.at = 0;
}

static void set_menu(int mode) { menu.mode = mode; menu.at = 0; menu.item = 0; menu.text = 0; }

static int stands_still(void) { return menu.mode == CARD || menu.mode == BREAK || menu.mode == SETTING || menu.mode == CLOSES; }

/* the level is over: points for who was fast and for the levels of the figures, and a mark */
static void level_done(void) {
    int seconds = team.clock / 60;
    set_menu(CLEAR); menu.phase = menu.wait = menu.hurry = menu.count = menu.all = 0; menu.go = 0; menu.mark = 4;
    menu.bonus = seconds <= of_game.bonus_quick ? of_game.bonus_most : seconds < of_game.bonus_end ? (of_game.bonus_end - seconds) * 5 * (1 << (int)of_game.bonus_each) : 0;
    song_for("RNDCLR", 6);
    for (int i = 0; i < 3; i++) { team.b[i].act = I_WIN; menu.own[i] = team.own[i]; menu.up[i] = team.level[i]; }
}

/* where the team begins in the level it is in: x, y, z, turn, how, for how many ticks; NULL: not known */
static const int *begins_at(const char *level_) {
    for (int i = 0; i < tale.froms; i++) if (!strncmp(tale.from[i].name, level_, 3)) return tale.from[i].n + 6 * (tale.team == 4 ? 4 : team_no);
    return NULL;
}

static int mark_of(void) {                              /* 0 to 4: A to E */
    static const int round_[] = { 400, 470, 540, 600 }; const int *n = round_; int k = 0, slow = 0, own = team.clock / 60;
    for (int i = 0; i < tale.marks; i++) if (tale.now && !strcmp(tale.mark[i].name, tale.now)) { n = tale.mark[i].n + 4 * (tale.team & 3); slow = tale.mark[i].time; }
    while (k < 4 && (slow ? own <= n[k] : menu.all >= n[k] * 100)) k++;
    return 4 - k;
}

/* who has the most points says what it thinks of the mark; after a boss it is about that one */
static void say_mark(void) {
    int k = team.own[1] > team.own[0], n = tale.now ? atoi(tale.now + 1) - 20 : -1; if (team.own[2] > team.own[k]) k = 2;
    speak(k, n >= 0 && n < 7 ? V_BOSS + n : V_MARK + menu.mark);
}

/* the board of the result opens piece by piece and counts, one tick. go: where its scene is */
static void result_tick(void) {
    int s = scene_of(&over_, "RESULT"), part[6], x; static const char *const name_[] = { "intro1", "intro2", "window1", "window2", "window3", "window4" }, *const mark[] = { "A", "B", "C", "D", "E" };
    if (s < 0) return;
    for (int i = 0; i < 6; i++) if (!part_of(&over_, s, name_[i], &x, &part[i])) part[i] = 0;
#define REACH(k, by, then, sound) do { if ((menu.go += by) >= part[k]) { menu.go = part[k]; if (--menu.wait < 0 || menu.hurry) { menu.phase++; menu.wait = then; if (sound >= 0) play_sound(sound, NULL); } } } while (0)
    switch (menu.phase) {
    case 0: if (++menu.count >= 26) { menu.phase++; menu.wait = 60; play_sound(S_WINDOW, NULL); } break;
    case 1: REACH(0, .2f, 0, -1); break;
    case 2: REACH(1, .2f, 30, S_STEP); break;
    case 3: REACH(2, .4f, 60, S_WINDOW); break;
    case 4:                                             /* each of them gives its levels away */
        if (--menu.wait >= 0 && !menu.hurry) break;
        x = 0; for (int i = 0; i < 3; i++) if (menu.up[i] > 0) { menu.up[i]--; menu.own[i] += of_game.bonus_level; x = 1; }
        menu.wait = 30; if (x) play_sound(S_WINDOW, NULL); else { menu.phase++; play_sound(S_STEP, NULL); }
        break;
    case 5: REACH(3, .4f, 60, S_WINDOW); break;
    case 6: if (--menu.wait < 0 || menu.hurry) { menu.phase++; menu.wait = 30; play_sound(S_STEP, NULL); } break;
    case 7: REACH(4, .4f, 0, S_STEP); menu.all = menu.own[0] + menu.own[1] + menu.own[2]; menu.count = 0; break;
    case 8: {
        int n = menu.bonus > 30 && !menu.hurry ? 30 : menu.bonus; menu.bonus -= n; menu.all += n;
        if (menu.bonus && menu.count++ % 8 == 0) play_sound(S_COUNT, NULL);
        if (!menu.bonus) { menu.phase++; menu.wait = 60; play_sound(S_COUNT, NULL); }
        break; }
    case 9: REACH(5, .4f, 60, -1); if (menu.phase == 10) { menu.mark = mark_of(); part_of(&over_, s, mark[menu.mark], &x, &part[0]); menu.go = x; menu.count = 0; } break;
    case 10: if (++menu.count == 5) play_sound(S_MARK, NULL); if (menu.count == 25) say_mark(); part_of(&over_, s, mark[menu.mark], &x, &part[0]); if ((menu.go += .2f) >= part[0] - 1) { menu.go = part[0] - 1; menu.phase++; } break;
    }
#undef REACH
    menu.hurry = 0;
}

/* dt: seconds since the last time. what the one at the controller wants */
static int run_menu(float dt, uint32_t *held, uint32_t *hit, float jy) {
    static float tipped;
    int up = 0, k = scene_of(&over_, "PAUSE");
    menu.at += dt * 60;
    if (menu.mode == BREAK || menu.mode == SETTING || menu.mode == CHOOSE) {
        if (fabsf(jy) > .5f) { if (tipped == 0) up = jy > 0 ? 1 : -1; tipped = 1; } else if (fabsf(jy) < .3f) tipped = 0;
        if (*hit & CONT_DPAD_DOWN) up = 1;
        if (*hit & CONT_DPAD_UP) up = -1;
    }
    switch (menu.mode) {
    case LOGO:
        if (*hit & (CONT_START | CONT_A) || menu.at >= title_.scene[scene_of(&title_, "LOGO")].ticks) set_menu(TITLE);
        *hit = *held = 0; break;
    case TITLE:
        if (*hit & CONT_B) { *hit = *held = 0; return TO_FILES; }
        if (*hit & (CONT_START | CONT_A) && menu.at > 30) { *hit = *held = 0; tale.at = tale.single = 0; if (!to_choose()) return BEGIN_LEVEL; set_menu(CHOOSE); choose(tale.team, 0); }
        *hit = *held = 0; break;
    case CHOOSE: {
        int side = !!(*hit & CONT_DPAD_RIGHT) - !!(*hit & CONT_DPAD_LEFT), t = tale.team;
        if (side) { do t = (t + side + 5) % 5; while (!tale.n[t]); choose(t, 0); play_sound(S_RING, NULL); }
        else if (up) { choose(t, menu.item + up); play_sound(S_RING, NULL); }
        else if (*hit & CONT_B) { *hit = *held = 0; return TO_TITLE; }
        else if (*hit & (CONT_A | CONT_START)) {
            tale.at = 0; tale.single = menu.item > 0;
            if (menu.item) { const char *l = level_of(t, menu.item - 1); while (strcmp(tale.row[t][tale.at], l)) tale.at++; }
            *hit = *held = 0; return BEGIN_LEVEL;
        }
        *hit = *held = 0; break; }
    case CARD:
        if (!stage_.file || menu.at >= 170 || (menu.at > 40 && menu.at < 150 && *hit & (CONT_START | CONT_A))) { if (stage_.file && menu.at < 150) menu.at = 150; else set_menu(PLAYING); }
        *hit = *held = 0; break;
    case PLAYING:
        if (*hit & CONT_START && over_.file && k >= 0 && !team.won) { set_menu(BREAK); *hit = *held = 0; }
        else if (team.won) level_done();
        else if (menu.swapped) {                        /* blow and change the other way round */
            uint32_t h = *hit, d = *held; *hit = (h & ~(CONT_X | CONT_B)) | (h & CONT_X ? CONT_B : 0) | (h & CONT_B ? CONT_X : 0); *held = (d & ~(CONT_X | CONT_B)) | (d & CONT_X ? CONT_B : 0) | (d & CONT_B ? CONT_X : 0);
        }
        break;
    case BREAK:
        if (up) { menu.item = (menu.item + up + 4) % 4; menu.at = fmaxf(menu.at, 10); play_sound(S_RING, NULL); }
        if (menu.at > 10 && *hit & (CONT_A | CONT_START | CONT_B)) {
            int item_ = *hit & CONT_A ? menu.item : 0;
            play_sound(S_OTHER, NULL); set_menu(item_ == 2 ? SETTING : CLOSES); menu.then = item_;
        }
        *hit = *held = 0; break;
    case SETTING:
        if (up) { menu.item = (menu.item + up + 3) % 3; menu.at = fmaxf(menu.at, 10); menu.text = 0; play_sound(S_RING, NULL); }
        if (menu.at > 10 && *hit & CONT_A && menu.item == 0) { team.free_ = !team.free_; menu.text = team.free_ ? 4 : 3; play_sound(S_OTHER, NULL); }
        else if (menu.at > 10 && *hit & CONT_A && menu.item == 1) { menu.swapped = !menu.swapped; menu.text = menu.swapped ? 7 : 8; play_sound(S_OTHER, NULL); }
        else if (menu.at > 10 && *hit & (CONT_A | CONT_B | CONT_START)) { play_sound(S_OTHER, NULL); set_menu(BREAK); menu.item = 2; }
        *hit = *held = 0; break;
    case CLOSES:
        *hit = *held = 0;
        if (menu.at < 10) break;
        set_menu(PLAYING);
        if (menu.then == 1) { anew(); team.rings = 0; memcpy(team.back, team.begin, 12); memcpy(team.back_look, team.begin_look, 12); place_team(team.begin, team.begin_look); if (stage_.file) set_menu(CARD); }
        if (menu.then == 3) return title_there ? TO_TITLE : TO_FILES;
        break;
    case CLEAR:
        if (*hit & (CONT_A | CONT_START)) { if (menu.phase > 10 || !over_.file) { *hit = *held = 0; return NEXT_LEVEL; } menu.hurry = 1; }
        { static float rest; for (rest += dt * 60; rest >= 1; rest--) result_tick(); }
        *hit = *held = 0; break;
    }
    return GO_ON;
}

static void curtain(float much, uint32_t c) {
    if (much <= 0) return;
    screen_z += .0002f; quad(&plain[1], 0, 0, 640, 480, 0, 0, c | (uint32_t)(255 * fminf(much, 1)) << 24, screen_z);
}

static void draw_over(void) {                           /* while one plays: it is all there is to know */
    static const char *const change[] = { "SF", "FP", "PS" }, *const who_[] = { "Speed", "Fly", "Power" }, *const up[] = { "Lv1", "Lv2", "Lv3" };
    int a, b, k = scene_of(&over_, "RING"), seconds = team.clock / 60;
    char n[12]; snprintf(n, sizeof n, "%d", team.score); int zeros = 8 - (int)strlen(n);
    if (zeros > 0) draw_figures(42, 52, 20, 0, PALE, "%0*d", zeros, 0);
    draw_figures(42, 52, 20, 8, WHITE, "%s", n);
    draw_figures(42, 75, 20, 0, WHITE, "%02d:%02d:%02d", seconds / 60, seconds % 60, team.clock % 60 * 100 / 60);
    if (k >= 0) draw_scene(&over_, k, over_.scene[k].ticks ? ticks % over_.scene[k].ticks : 0, 0, 0);
    uint32_t red[4]; for (int i = 0; i < 4; i++) { static const uint8_t late[] = { 0, 1, 3, 2 }; int c = 128 + 63.5f * (1 + fsin_of(ticks * 512 + 16384 * late[i])); red[i] = 0xffff0000 | c << 8 | c; }     /* without rings it glows, all the way round */
    draw_figures(80, 102, 20, 0, team.rings ? WHITE : red, "%03d", team.rings);
    if (team.shown_ticks) { uint32_t c = team.shown < 400 ? 0xffffffff : team.shown < 800 ? 0xff60ff60 : team.shown < 1000 ? 0xffffff40 : 0xffffa030, of4[4] = { c, c, c, c }; draw_figures(50, 124, 18, 0, of4, "%d", team.shown); }
    static int had = -1, seen_; if (team.lives != had) { had = team.lives; seen_ = ticks; }      /* how many are left is only shown when that changes, and in a break */
    int lives_ = ticks - seen_ < 180 || menu.mode != PLAYING;
    k = scene_of(&over_, "ZANKI"); if (lives_ && part_of(&over_, k, who_[team.who], &a, &b)) draw_scene(&over_, k, a, 0, 0);
    if (lives_) draw_figures(98, 438, 20, 0, WHITE, "%02d", team.lives);
    k = scene_of(&over_, "FCHG");                       /* who leads is in front; they turn when that changes */
    if (team.who != menu.lead) { menu.leads = (team.who - menu.lead + 3) % 3 == 1 ? 5 : -5; menu.was = menu.lead; menu.lead = team.who; }
    if (part_of(&over_, k, change[menu.leads > 0 ? menu.was : team.who], &a, &b)) draw_scene(&over_, k, menu.leads > 0 ? a + 5 - menu.leads : menu.leads < 0 ? a - menu.leads - 1 : a, 0, 0);
    if (menu.leads) menu.leads += menu.leads > 0 ? -1 : 1;
    if (team.up_ && team.up_who == team.who && part_of(&over_, scene_of(&over_, "LVUP"), up[team.level[team.who] > 0 ? team.level[team.who] - 1 : 0], &a, &b)) draw_scene(&over_, scene_of(&over_, "LVUP"), a + 15 - team.up_, 0, 0);
    k = scene_of(&over_, "SFA");                        /* what is ready for the attack of all */
    if (k >= 0) {
        const char *n = team.blast ? "On" : team.gauge >= 100 && !team.drain ? "Loop" : team.gauge > 0 ? "Before" : "Zero";
        if (part_of(&over_, k, n, &a, &b)) draw_scene(&over_, k, team.blast ? fminf(a + team.blast, b - 1) : n[0] == 'L' ? a + (int)ticks / 2 % (b - a) : n[0] == 'B' ? a + team.gauge * (b - a - 1) / 100 : a, 0, 0);
    }
    k = scene_of(&over_, "FLYMETER");
    if (k >= 0 && team.b[team.who].state == FLYING && !flies()) draw_scene(&over_, k, (300 - team.b[team.who].ticks) * (int)over_.scene[k].ticks / 301, 0, 0);
}

static void draw_menu(void) {
    static const char *const word[] = { "n01", "n02", "n03", "n04" }, *const word2[] = { "s01", "s02", "s03" };
    int a, b, t = menu.at, k = scene_of(&over_, "PAUSE");
    screen_z = 2;
    if (team.on && team.flash > 0) curtain(team.flash, 0xffffff);
    if (team.on && over_.file && (menu.mode == PLAYING || menu.mode == NO_MENU || k < 0) && menu.mode != CLEAR) draw_over();
    switch (menu.mode) {
    case LOGO: curtain(1, 0xffffff); draw_scene(&title_, scene_of(&title_, "LOGO"), t, 0, 0); break;
    case TITLE: { int s = scene_of(&title_, "TITLE"), all = title_.scene[s].ticks; curtain(1, 0); draw_scene(&title_, s, t < all ? t : all * 2 / 3 + (t - all) % (all / 3 > 0 ? all / 3 : 1), 0, 0); break; }
    case CHOOSE: {
        int from, to; curtain(1, 0x081840);
        if (stage_.file) { part_of(&stage_, 0, "Loop", &from, &to); draw_scene(&stage_, 0, t < from ? t : from + (t - from) % (to > from ? to - from : 1), 0, 0); }
        screen_z += .01f; quad(&plain[1], 0, 372, 640, 108, 0, 0, 0xc0000000, screen_z);
        for (int i = 0; i < LINES; i++) { screen_z += .0002f; quad(&text_head[i], 64, 378 + 32 * i, 512, 32, 1, 1, i == 2 ? 0xffa0a0a0 : ~0u, screen_z); }
        break; }
    case CARD: {
        int s = 0, from, to;
        if (!stage_.file) break;
        curtain(t < 150 ? 1 : (170 - t) / 20.f, 0);
        part_of(&stage_, s, "Loop", &from, &to);
        if (t < from) draw_scene(&stage_, s, t, 0, 0);
        else if (t < 150) draw_scene(&stage_, s, from + (t - from) % (to > from ? to - from : 1), 0, 0);
        else if (part_of(&stage_, s, "Out", &from, &to)) draw_scene(&stage_, s, from + t - 150, 0, 0);
        break; }
    case BREAK:
        curtain(.35f, 0);
        if (t < 10 && part_of(&over_, k, "Normal", &a, &b)) draw_scene(&over_, k, a + (t < b - a ? t : b - a - 1), 0, 0);
        else if (part_of(&over_, k, word[menu.item], &a, &b)) draw_scene(&over_, k, a + t % (b - a), 0, 0);
        break;
    case SETTING:
        curtain(.35f, 0);
        if (t < 10 && part_of(&over_, k, "Set", &a, &b)) draw_scene(&over_, k, a + (t < b - a ? t : b - a - 1), 0, 0);
        else if (part_of(&over_, k, word2[menu.item], &a, &b)) draw_scene(&over_, k, a + t % (b - a), 0, 0);
        if (menu.text) { char n[4]; snprintf(n, sizeof n, "%02d", menu.text); if (part_of(&over_, scene_of(&over_, "PAUSE_TEXT"), n, &a, &b)) draw_scene(&over_, scene_of(&over_, "PAUSE_TEXT"), a, 0, 0); }
        break;
    case CLOSES: curtain(.35f - .035f * t, 0); if (part_of(&over_, k, "Normal02", &a, &b)) draw_scene(&over_, k, a + (t < b - a ? t : b - a - 1), 0, 0); break;
    case CLEAR: {
        int s = scene_of(&over_, "RESULT"), seconds = team.clock / 60; if (s < 0) break;
        static const float low[] = { 103, 136, 168 };
        curtain((menu.phase ? 26 : menu.count) * .0192f, 0);
        if (menu.phase) draw_scene(&over_, s, menu.go, 0, 0);
        if (menu.phase > 3) for (int i = 0; i < 3; i++) draw_figures(328, low[i], 23, 8, WHITE, "%d", menu.own[i]);
        if (menu.phase > 5) { draw_figures(302, 229, 23, 9, WHITE, "%d:%02d:%02d", seconds / 60, seconds % 60, team.clock % 60 * 100 / 60); draw_figures(450, 262, 23, 3, WHITE, "%d", team.rings); draw_figures(398, 295, 23, 5, WHITE, "%d", menu.bonus); }
        if (menu.phase > 7) draw_figures(317, 355, 24, 8, WHITE, "%d", menu.all);
        break; }
    }
}
