/* Only for tests (make TOUR=...): goes through the menus and drives by itself. RK_TOUR: 1 menus, then races; 2 all cars; 100 + n: track n at once, car RK_TOUR_CAR */
#ifndef RK_TOUR_CAR
#define RK_TOUR_CAR 0
#endif
void tour_drive(Drive *d, float dt) { (void)dt; game_pilot(d); }
static float tour(float dt) {
    static float t; static int at; t += dt; memset(&in, 0, sizeof in);
#if RK_TOUR >= 100
    static int begun; if (!begun) { begun = 1; opt.car = RK_TOUR_CAR; opt.track = RK_TOUR - 100; opt.laps = 1;
#ifdef RK_TOUR_VIEW
        opt.view = RK_TOUR_VIEW;
#endif
        use_car(opt.car, 0); if (!begin(opt.track)) printf("RK tour: track failed\n"); return .016f; }
    if (state == ST_RESULT) { static int told; if (!told++) printf("RK tour: finished in %d ms\n", (int)(race.time * 1000)); }
    static float say_; if ((say_ -= dt) <= 0 && nshown) { say_ = 5; const CarState *c = shown[0].car; printf("RK tour: %d s, at %d %d %d, %d km/h, check %d of %d, behind %d ms\n", (int)race.time, (int)c->pos[0], (int)c->pos[1], (int)c->pos[2], (int)(c->speed * 3.6f), race.check, race.checks, race.ahead < 1e8f ? (int)(race.ahead * 1000) : 99999); }
    (void)at;
#else
#if RK_TOUR == 2                                            /* all cars, one after the other */
    static const char keys[] = "sddaRRRRRRRRRRRRRRRRRRRRRR"; static float wait = 1;
#else
    static const char keys[] = "s.ddaRRRRdab.a.aR.dddd.b.dda.b.uuaRRa......."; static float wait = 2;
#endif
    if (state == ST_RACE || state == ST_RESULT) return dt;
    if ((wait -= dt) > 0 || !keys[at]) return dt;
    wait = 1.6f; switch (keys[at++]) { case 's': in.start = 1; break; case 'a': in.a = 1; break; case 'b': in.b = 1; break; case 'u': in.up = 1; break; case 'd': in.down = 1; break; case 'L': in.left = 1; break; case 'R': in.right = 1; break; }
#endif
    return dt;
}
