/* Goes through the program by itself, for tests in the emulator: make EXTRA=-DTC_TOUR=1 all tracks, 2 one to four players, 3 the menus, 4 the end of a race,
   5 to 10 six tracks each.
   Each stop is a line "TC tour ..." in the log. (c) 2026 Pascal Papara, GPL v3 */
enum { TC_FROM = TC_TOUR >= 5 ? (TC_TOUR - 5) * 6 : 0, TC_STOPS = TC_TOUR >= 5 ? 6 : 99 };
#if TC_TOUR >= 5
#undef TC_TOUR
#define TC_TOUR 1
#endif
static void tour(float dt) {
    static float t;
    static int at = TC_FROM - 1;
    static int begun;
    t += dt;
#if TC_TOUR == 3
    static const char *const keys = "s.a.a1a.r1r.dr1d1r.d1a.a.drdrrr..uuu.r.a.....s.dda.bb.dda.b.da.b.";    /* 1: the next key is for the second controller */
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
#else
    static const struct { uint8_t track, humans, rivals, view; } stops[] = { { 0, 4, 4, 0 }, { 0, 2, 6, 1 }, { 10, 3, 5, 0 }, { 0, 1, 7, 0 }, { 15, 4, 4, 1 }, { 8, 2, 4, 2 }, { 29, 4, 0, 0 }, { 28, 1, 7, 3 } };
    const int n = TC_TOUR == 1 ? (int)base.ntrack : TC_TOUR == 4 ? 2 : (int)(sizeof stops / sizeof *stops);
    const float stay = TC_TOUR == 1 ? 6 : TC_TOUR == 4 ? 400 : 22;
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
