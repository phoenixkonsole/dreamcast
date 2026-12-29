/* Only for tests (make TOUR=...): goes through the menus and drives by itself. RK_TOUR: 1 menus, then races; 2 all cars; 100: TOUR.TXT on the disc says track, car, view, laps, backward and, if you like, how loud music and effects are */
void tour_drive(Drive *d, float dt) { (void)dt; game_pilot(d); }
static float tour(float dt) {
    static float t; static int at; t += dt; memset(&in, 0, sizeof in);
#if RK_TOUR >= 100
#if RK_TOUR == 101                                          /* pictures: TOUR.TXT says first track, last track, car, view, places */
    static int v[5] = { 0, 0, 0, 0, 4 }, n = -1, spot; static float left; (void)at; if (n < 0) { char *f = rk_load("TOUR.TXT", NULL, 1), *q = f; for (int i = 0; f && i < 5; i++) v[i] = strtol(q, &q, 10);
        free(f); n = v[0]; spot = 0; opt.car = v[2]; opt.view = v[3]; begin(n); }
    if ((left -= dt) < 0) { if (spot == v[4]) { spot = 0; if (++n > v[1]) { printf("RK tour done\n"); for (;;) thd_sleep(100); } begin(n); } game_show((spot + .4f) / v[4]); eye_new = 1; spot++; left = .7f; }
    else if (left < .35f && left + dt >= .35f) { printf("RK shot %d %d\n", n, spot - 1); left = .34f; static int slow; slow = 0; (void)slow; }
    return dt;
#endif
    static int begun; if (!begun) {
        int v[7] = { 0, 0, 0, 1, 0, opt.music, opt.effects }; begun = 1; char *f = rk_load("TOUR.TXT", NULL, 1), *q = f; for (int i = 0; f && i < 7; i++) { char *z; int w = strtol(q, &z, 10); if (z == q) break; v[i] = w; q = z; }
        opt.music = v[5]; opt.effects = v[6]; free(f); opt.track = v[0]; opt.car = v[1]; opt.view = v[2]; opt.laps = v[3]; opt.reverse = v[4]; if (!begin(opt.track)) printf("RK tour: track failed\n");
        return .016f; }
    if (state == ST_RESULT) { static int told; if (!told++) printf("RK tour: finished in %d ms\n", (int)(race.time * 1000)); }
    static float say_; if ((say_ -= dt) <= 0 && nshown) { say_ = 5; const CarState *c = shown[0].car; printf("RK tour: %d s, at %d %d %d, %d km/h, check %d of %d, behind %d ms\n", (int)race.time, (int)c->pos[0], (int)c->pos[1], (int)c->pos[2], (int)(c->speed * 3.6f), race.check, race.checks, race.ahead < 1e8f ? (int)(race.ahead * 1000) : 99999); }
    (void)at;
#else
#if RK_TOUR == 2                                            /* all cars, one after the other */
    static const char keys[] = "sddaRRRRRRRRRRRRRRRRRRRRRR"; static float wait = 1;
#elif RK_TOUR == 3                                          /* settings, about, then a whole cup: F is the finish */
    static const char keys[] = "sddda.Lbda.bda.bdda.da.F..a.F..a.F..a.F..a.F..a...b..."; static float wait = 1;
#else
    static const char keys[] = "s.ddaRRRRdab.a.aR.dddd.b.dda.b.uuaRRa......."; static float wait = 2;
#endif
#if RK_TOUR == 3
    if (state == ST_RACE && race.count <= 0 && keys[at] == 'F') { race.finished = 1; race.place = 2; at++; wait = 3; }
    if (state == ST_RACE) { if (keys[at] == '.') at++; return dt; }
#else
    if (state == ST_RACE || state == ST_RESULT) return dt;
#endif
    if ((wait -= dt) > 0 || !keys[at]) return dt;
    wait = 1.6f; if (keys[at] == 'F') at--;
    switch (keys[at++]) { case 's': in.start = 1; break; case 'a': in.a = 1; break; case 'b': in.b = 1; break; case 'u': in.up = 1; break; case 'd': in.down = 1; break; case 'L': in.left = 1; break; case 'R': in.right = 1; break; }
#endif
    return dt;
}
