/* Title, name of the level, what is shown while playing, break and the end of a level. Part of viewer.c. (c) 2026 Pascal Papara, GPL v3
   The pictures, where they are and how they move are those of the game (TITLE.SHD, PLAY.SHD, Snn.SHD); where the figures stand, the bonus for time and the marks are our own */
enum { NO_MENU, LOGO, TITLE, CARD, PLAYING, BREAK, SETTING, CLOSES, CLEAR };
enum { GO_ON, BEGIN_LEVEL, TO_TITLE, TO_FILES, NEXT_LEVEL };
static int title_there;
static struct { int mode, item, then, was, text, swapped, bonus, mark, lead, leads; float at; } menu;

static void set_menu(int mode) { menu.mode = mode; menu.at = 0; menu.item = 0; menu.text = 0; }

static int stands_still(void) { return menu.mode == CARD || menu.mode == BREAK || menu.mode == SETTING || menu.mode == CLOSES; }

/* the level is over: more points for who was fast, and a mark */
static void level_done(void) {
    int seconds = team.clock / 60, all;
    menu.bonus = seconds < 600 ? (600 - seconds) * 20 : 0;
    all = team.score + menu.bonus + team.rings * 10;
    menu.mark = all >= 20000 ? 0 : all >= 16000 ? 1 : all >= 12000 ? 2 : all >= 8000 ? 3 : 4;
    for (int i = 0; i < 3; i++) team.b[i].act = I_WIN;
    set_menu(CLEAR);
}

/* dt: seconds since the last time. what the one at the controller wants */
static int run_menu(float dt, uint32_t *held, uint32_t *hit, float jy) {
    static float tipped;
    int up = 0, k = scene_of(&over_, "PAUSE");
    menu.at += dt * 60;
    if (menu.mode == BREAK || menu.mode == SETTING) {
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
        if (*hit & (CONT_START | CONT_A) && menu.at > 30) { *hit = *held = 0; return BEGIN_LEVEL; }
        *hit = *held = 0; break;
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
        if (menu.at > 120 && *hit & (CONT_A | CONT_START)) { *hit = *held = 0; return NEXT_LEVEL; }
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
    draw_figures(30, 22, 22, 0, ~0u, "%d", team.score);
    draw_figures(30, 50, 22, 0, ~0u, "%02d:%02d:%02d", seconds / 60, seconds % 60, team.clock % 60 * 100 / 60);
    if (k >= 0) draw_scene(&over_, k, over_.scene[k].ticks ? ticks % over_.scene[k].ticks : 0, -14, 0);
    draw_figures(68, 83, 24, 0, team.rings || ticks / 16 & 1 ? ~0u : 0xffff4040, "%d", team.rings);
    k = scene_of(&over_, "ZANKI"); if (part_of(&over_, k, who_[team.who], &a, &b)) draw_scene(&over_, k, a, 0, 0);
    draw_figures(98, 420, 22, 0, ~0u, "%d", team.lives);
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
    if (k >= 0 && team.b[team.who].state == FLYING) draw_scene(&over_, k, (300 - team.b[team.who].ticks) * (int)over_.scene[k].ticks / 301, 0, 0);
}

static void draw_menu(void) {
    static const char *const word[] = { "n01", "n02", "n03", "n04" }, *const word2[] = { "s01", "s02", "s03" }, *const mark[] = { "A", "B", "C", "D", "E" };
    int a, b, t = menu.at, k = scene_of(&over_, "PAUSE");
    screen_z = 2;
    if (team.on && team.flash > 0) curtain(team.flash, 0xffffff);
    if (team.on && over_.file && (menu.mode == PLAYING || menu.mode == NO_MENU || k < 0) && menu.mode != CLEAR) draw_over();
    switch (menu.mode) {
    case LOGO: curtain(1, 0xffffff); draw_scene(&title_, scene_of(&title_, "LOGO"), t, 0, 0); break;
    case TITLE: { int s = scene_of(&title_, "TITLE"), all = title_.scene[s].ticks; curtain(1, 0); draw_scene(&title_, s, t < all ? t : all * 2 / 3 + (t - all) % (all / 3 > 0 ? all / 3 : 1), 0, 0); break; }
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
        int s = scene_of(&over_, "RESULT"); if (s < 0) break;
        curtain(fminf(t / 60.f, .3f), 0);
        int go = t / 2, seconds = team.clock / 60; if (!part_of(&over_, s, mark[menu.mark], &a, &b)) a = b = 1;
        int windows, x; part_of(&over_, s, "A", &windows, &x);
        draw_scene(&over_, s, go < windows ? go : go - windows + a < b ? go - windows + a : b - 1, 0, 0);
        if (t > 50) for (int i = 0; i < 3; i++) draw_figures(514, 84 + 32 * (i == 1 ? 1 : i ? 2 : 0), 22, 1, ~0u, "%d", team.own[i]);
        if (t > 70) { draw_figures(514, 209, 22, 1, ~0u, "%02d:%02d:%02d", seconds / 60, seconds % 60, team.clock % 60 * 100 / 60); draw_figures(514, 242, 22, 1, ~0u, "%d", team.rings); draw_figures(514, 275, 22, 1, ~0u, "%d", menu.bonus); }
        if (t > 90) draw_figures(514, 336, 22, 1, ~0u, "%d", team.score + menu.bonus + team.rings * 10);
        break; }
    }
}
