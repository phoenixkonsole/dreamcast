/* Goes through the program by itself, for tests in the emulator: make EXTRA=-DTC_TOUR=1 all tracks, 2 one to four players, 3 the menus, 4 the end of a race,
   5 to 10 six tracks each, 11 a short championship, 12 scenes for a video.
   Each stop is a line "TC tour ..." in the log. (c) 2026 Pascal Papara, GPL v3 */
enum { TC_FROM = TC_TOUR >= 5 && TC_TOUR < 11 ? (TC_TOUR - 5) * 6 : 0, TC_STOPS = TC_TOUR >= 5 && TC_TOUR < 11 ? 6 : 99 };
#if TC_TOUR >= 5 && TC_TOUR < 11
#undef TC_TOUR
#define TC_TOUR 1
#endif
static void tour(float dt) {
    static float t;
    static int at = TC_FROM - 1;
    static int begun;
    t += dt;
#if TC_TOUR == 3
    static const char *const keys = "s.a.a1a.r1r.dr1d1r.d1a.a.drdrrr..uuu.r.a.....s.dda.r.b.da.bb.ddda.a.b.da.r.b.da.b.";    /* 1: the next key is for the second controller */
    static int k;
    for (int i = 0; i < 2; i++) pads[i].there = 1;
    if (t < 1.2f || !keys[k]) return;
    t = 0;
    int pad = 0;
    if (keys[k] == '1') { pad = 1; k++; }
    Pad *p = &pads[pad];
    switch (keys[k++]) { case 'a': p->a = 1; break; case 'b': p->b = 1; break; case 's': p->start = 1; break; case 'u': p->up = 1; break; case 'd': p->down = 1; break; case 'l': p->left = 1; break; case 'r': p->right = 1; break; }
    printf("TC tour key %d state %d\n", k, state);
    (void)at;
#elif TC_TOUR == 11
    touring = 1;
    (void)at;
    if (t < 3 || (state >= S_RACE && state != S_RESULT)) return;
    t = 0;
    printf("TC tour state %d, championship %d of %d\n", state, opt.season.at, opt.season.races);
    if (!begun) {
        begun = champ = 1;
        for (int i = 0; i < 4; i++) { static const uint8_t first[4] = { 3, 1, 9, 5 }; opt.who[i].car = first[i] % base.ncar; }
        opt.humans = 4; opt.rivals = 4; opt.laps = 1; opt.season.races = set_races = 4; opt.season.quali = 1;
        season_new();
        opt.season.at = 2;                                  /* the short ones */
        go(S_SETUP);
    } else if (state == S_SETUP) go(S_SEASON);
    else if (opt.season.at < opt.season.races || state == S_RESULT) { any.a = 1; if (opt.season.at == 3) { opt.season.quali = 0; opt.season.stage = 1; } }
#elif TC_TOUR == 12
    static const struct { const char *track; uint8_t humans, rivals, view; float stay; } shot[] = { { "g-track-1", 4, 4, 0, 14 }, { "alpine-1", 1, 7, 0, 14 }, { "street-1", 2, 6, 0, 13 }, { "aalborg", 3, 5, 0, 11 },
        { "dirt-3", 4, 4, 0, 10 }, { "a-speedway", 1, 7, 0, 14 }, { "forza", 1, 7, 1, 14 }, { "e-track-3", 4, 4, 0, 10 }, { "ruudskogen", 1, 7, 0, 14 } };
    static float key;
    for (int i = 0; i < 4; i++) pads[i].there = 1;
    touring = 1;
    if (!begun) { begun = 1; at = -4; t = 0; opt.lang = 1; printf("TC scene title\n"); return; }
    if (at == -4) { if (t > 6) { at++; t = key = 0; go(S_MAIN); printf("TC scene menu\n"); } return; }
    if (at == -3) { if (t > key + .7f && t < 3) { key = t; any.down = 1; } if (t > 4) { at++; t = key = 0; to_cars(); printf("TC scene cars\n"); } return; }
    if (at == -2) {
        static int k;
        if (t > key + .45f && k < 30) {
            key = t;
            if (k < 4) { joined[k] = 1; static const uint8_t first[4] = { 3, 1, 9, 5 }; opt.who[k].car = first[k] % base.ncar; } else if (k < 16) pads[(k * 3) & 3].right = 1; else if (k >= 20 && k < 23) pads[k - 20].a = 1;
            k++;
        }
        if (t > 13) { at = -1; drop_models(); t = 99; }
        return;
    }
    if (at >= 0 && t < shot[at].stay) return;
    if (ReInfo) race_end();
    if (++at == (int)(sizeof shot / sizeof *shot)) at = 0;
    for (uint32_t i = 0; i < base.ntrack; i++) if (!strcmp(tracks[i].id, shot[at].track)) opt.track = i;
    for (int i = 0; i < 4; i++) { static const uint8_t first[4] = { 3, 1, 9, 5 }; opt.who[i].car = (first[i] + (at == 5 ? 4 : at == 8 ? 6 : 0)) % base.ncar; opt.who[i].paint = i & 1; opt.who[i].view = shot[at].view; opt.who[i].paint %= cars[opt.who[i].car].npaint; }
    opt.humans = shot[at].humans; opt.rivals = shot[at].rivals; opt.laps = 5; demo = practice = champ = 0;
    start_race();
    t = 0;
    printf("TC scene %s %d\n", shot[at].track, shot[at].humans);
#else
    static const struct { uint8_t track, humans, rivals, view; } stops[] = { { 14, 4, 4, 0 }, { 9, 4, 4, 0 }, { 12, 4, 4, 0 }, { 14, 1, 7, 0 }, { 12, 2, 6, 0 }, { 0, 4, 4, 0 }, { 0, 2, 6, 1 }, { 10, 3, 5, 0 }, { 0, 1, 7, 0 }, { 15, 4, 4, 1 }, { 8, 2, 4, 2 }, { 29, 4, 0, 0 }, { 28, 1, 7, 3 } };
    const int n = TC_TOUR == 1 ? (int)base.ntrack : TC_TOUR == 4 ? 2 : (int)(sizeof stops / sizeof *stops);
    const float stay = TC_TOUR == 1 ? 6 : TC_TOUR == 4 ? 400 : 14;
    touring = 1;
    if (begun && t < stay && !(TC_TOUR == 4 && state == S_RESULT && idle > 6)) return;
    if (!begun && t < 2) return;
    t = 0;
    if (begun && ReInfo) {
        printf("TC cars after %.1f s:", ReInfo->s->currentTime);
        for (int i = 0; i < ReInfo->s->_ncars; i++) { const tCarElt *c = ReInfo->s->cars[i]; printf(" %s %d m%s,", c->_name, (int)c->_distRaced, c->_state & RM_CAR_STATE_NO_SIMU ? " out" : c->_distRaced != c->_distRaced ? " NAN" : ""); }
        printf("\n");
    }
    if (begun) race_end();
    begun = 1;
    if (at + 1 == TC_FROM + TC_STOPS) { printf("TC tour done\n"); at = TC_FROM - 1; }
    if (++at >= n) { printf("TC tour done\n"); at = 0; }
    opt.humans = 1; opt.rivals = 5; opt.laps = TC_TOUR == 4 ? 1 : 5;
    for (int i = 0; i < TC_MAXHUMAN; i++) { { static const uint8_t first[4] = { 0, 3, 1, 9 }; opt.who[i].car = (at + first[i]) % base.ncar; } opt.who[i].paint = 0; opt.who[i].view = 0; }
    if (TC_TOUR == 1) { opt.track = at; opt.who[0].view = at % NVIEW; }
    else if (TC_TOUR == 4) { opt.track = 0; opt.humans = 1 + 3 * at; opt.rivals = 2; }
    else { opt.track = stops[at].track; opt.humans = stops[at].humans; opt.rivals = stops[at].rivals; for (int i = 0; i < 4; i++) opt.who[i].view = stops[at].view; }
    demo = practice = 0;
    start_race();
    printf("TC tour %d: %s, %d players\n", at, here->id, opt.humans);
#endif
}
