/* Drives the packed tracks on the PC: every car has to come round, nobody may leave the world.
   usage: sim_test [CAR.BIN ...] TRACK.BIN ...      the cars are measured on a wide flat ring, then they race */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/career.h"
#include "../src/lang.h"
#include "../src/radio.h"
#define CHECK(c, ...) do { if (!(c)) { printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); exit(1); } } while (0)
static void *load(const char *p, uint32_t *n) {
    FILE *f = fopen(p, "rb"); CHECK(f, "no %s", p); fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    void *b = aligned_alloc(32, (*n + 63) & ~31); CHECK(fread(b, 1, *n, f) == *n, "read"); fclose(f); return b;
}
static Spec specs[NCAR] = { { 1400, 70, 7.5f, 1, 4.4f, 1.8f }, { 1180, 62, 6.6f, 1.06f, 4, 1.7f }, { 1720, 74, 8, .94f, 4.8f, 1.9f }, { 1290, 86, 9.4f, 1.16f, 4.3f, 1.9f }, { 1400, 70, 7.5f, 1, 4.4f, 1.8f }, { 1400, 70, 7.5f, 1, 4.4f, 1.8f } };
static void sane(void) {
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; if (!c->on) continue;
        CHECK(isfinite(c->x + c->y + c->z + c->yaw + c->vx + c->vz), "car %d is nowhere", i);
        float w[2], l, a; int s = c->seg, r; float y = ground_at(c->x, c->z, &s, &l, &a, &r, w);
        CHECK(l > -w[0] - 3 && l < w[1] + 3, "car %d is behind the wall: %.1f of %.1f %.1f at node %d", i, l, w[0], w[1], s);
        CHECK(c->y > y - 1, "car %d under the ground %.2f %.2f", i, c->y, y);
    }
}
static void robot(Input *in) {                                   /* a plain player: looks at the road ahead */
    Car *c = &cars[0]; int s = (c->seg + g.dir * (3 + (int)(c->vf * 0.08f)) + nnode * 2) % nnode; memset(in, 0, sizeof *in);
    float e = wrap(atan2f(node[s].p[0] - c->x, node[s].p[2] - c->z) - c->yaw); in->steer = clampf(e * 3, -1, 1); in->gas = c->vf < 32 || fabsf(e) < 0.05f; in->brake = fabsf(e) > 0.35f && c->vf > 22;
}
/* what is said must fit to what happens */
static int spoken[NLINE];
static void listen(void) { radio_frame(1 / 60.0f); for (int l; (l = radio_take()) >= 0; ) { CHECK(l < NLINE, "line %d", l); spoken[l]++; } }
static int said(int a, int b) { int n = 0; for (; a <= b; a++) n += spoken[a]; return n; }
static void bends(const char *name) {
    int n[8] = { 0 }; for (g.dir = -1; g.dir < 2; g.dir += 2) for (int i = 0; i < nnode; i++) { int len, l = bend_at(i, &len); if (l >= 0) { CHECK(l >= L_EASY && l <= L_HAIRPIN && len > 0, "bend %d", l); n[l - L_EASY]++; } }
    g.dir = 1; printf("%-14s bends both ways: easy %d %d, medium %d %d, hard %d %d, hairpins %d\n", name, n[0], n[1], n[2], n[3], n[4], n[5], n[6]);
    CHECK(n[0] + n[1] + n[2] + n[3] + n[4] + n[5] + n[6] > 3, "no bends");
}
static void words(void) {
    lang = GERMAN; CHECK(!strcmp(word("LAP 2/13"), "RUNDE 2/13"), "%s", word("LAP 2/13")); CHECK(!strcmp(word("BEST LAP  1:02.33"), "BESTE RUNDE  1:02.33"), "numbers"); CHECK(!strcmp(word("COPPER PASS"), "COPPER PASS"), "names");
    const char *n = "1 2 3 4 5 6 7 8 9 10"; CHECK(word(n) == n, "too many"); static char big[200]; memset(big, 'A', 199); CHECK(word(big) == big, "too long");
    static const char more[] = "OPTIONS\0EXTRAS\0GO\0AB\0"; lang_words(more, sizeof more); CHECK(!strcmp(word("OPTIONS"), "EXTRAS") && !strcmp(word("GO"), "AB"), "words of a game"); lang_words("X", 1); lang_words("X\0Y", 3);
    char b[64]; for (int i = 0; i < 24; i++) { Event e = career_event(i, 3); snprintf(b, sizeof b, "%s", e.title); CHECK(i == 23 || word(b) != b, "%s has no German word", b); Spec s = specs[0]; career_goal(&e, &s, b, sizeof b); CHECK(word(b) != b, "%s has no German words", b); }
    lang = ENGLISH; CHECK(!strcmp(word("OPTIONS"), "OPTIONS"), "English");
}
static int laid, flats, flown, lit, dropped, blown;                      /* over all chases */
/* the police, the traffic and being the police; HOW drives the player */
static void chases(const char *name, int mode, int traffic, int laps, int stop) {
    static const int model[NCAR], skin[NCAR]; Input in; float t = 0, most = 0, limit = tracklen / 12 * (laps + 1) + 60; int seen = 0, blocks = 0, moved = 0, lost = 0, hot = 0; float behind = 0;
    g.mode = mode; g.traffic = traffic; g.police = 1; g.laps = laps; g.reverse = traffic == 1; Spec mine = specs[0]; if (mode == M_PATROL) specs[0] = specs[NCAR - 1];       /* on duty in a police car */
    game_start(specs, model, skin, NRACER); specs[0] = mine; radio_reset(); memset(spoken, 0, sizeof spoken);
    for (; t < limit && g.state != S_FINISH; t += 1 / 60.0f) {
        robot(&in);
        if (mode == M_PATROL) {                          /* the nearest one ahead */
            const Car *b = NULL; for (int i = 1; i < g.ncar; i++) if (!cars[i].done && (!b || fabsf(gap_to(&cars[0], &cars[i])) < fabsf(gap_to(&cars[0], b)))) b = &cars[i];
            float gap = b ? gap_to(&cars[0], b) : 0; if (gap > 0) pilot(&cars[0], g.dir, 0, 200, 1, &in.steer, &in.gas, &in.brake);
            float want = b ? fminf(fast[cars[0].seg] * 0.98f, fmaxf(b->vf, 0) + clampf((gap - 7) * 0.6f, -8, 60)) : 0;      /* comes up behind and stays there */
            if (!(gap > 0)) { float w; pilot(&cars[0], g.dir, 0, want, 1, &in.steer, &w, &w); want = fmaxf(want, 6); }
            in.gas = cars[0].vf < want; in.brake = clampf((cars[0].vf - want - 1) * 0.3f, 0, 1);
        } else { pilot(&cars[0], g.dir, 0, fast[cars[0].seg] * 0.95f, 1, &in.steer, &in.gas, &in.brake); if (g.wanted && fabsf(cars[0].vf) < 2) in.gas = 1; }
        behind = g.wanted ? behind + 1 / 60.0f : 0; if (stop && behind > 4) in.gas = 0, in.brake = cars[0].vf > 1;
        if (mode == M_PATROL && fmodf(t, 20) < 1 / 60.0f) in.lay = in.call = 1;
        int had = 0, have = 0, fell = 0; for (int i = 0; i < NBARRELS; i++) fell += barrels[i].on == B_FALLS; for (int i = 0; i < NSPIKES; i++) had += spikes[i].on;
        g.events = 0; game_drive(&in, 1 / 60.0f); sane(); listen();
        for (int i = 0; i < NSPIKES; i++) { have += spikes[i].on; CHECK(!spikes[i].on || (isfinite(spikes[i].x + spikes[i].y + spikes[i].z) && spikes[i].half > 1 && spikes[i].half < 10), "spikes"); }
        for (int i = 0; i < NBARRELS; i++) { const Barrel *b = &barrels[i]; fell -= b->on == B_FALLS; CHECK(!b->on || (isfinite(b->x + b->y + b->z + b->vx + b->vz) && b->y > b->floor && fabsf(b->lat) < 60), "a barrel is nowhere"); }
        dropped += fell < 0; blown += !!(g.events & E_BOOM); laid += have > had; flats += !!(g.events & E_FLAT); flown += heli.on == H_HERE; lit += heli.lit;
        if (heli.on) { int s = cars[heli.target].seg, r; float l, a; CHECK(isfinite(heli.x + heli.y + heli.z + heli.lx + heli.lz + heli.pitch + heli.roll), "helicopter is nowhere"); if (heli.on == H_HERE && heli.t > 12) CHECK(heli.y > ground_at(heli.x, heli.z, &s, &l, &a, &r, NULL) + 4 && hypotf(heli.x - cars[heli.target].x, heli.z - cars[heli.target].z) < 140, "helicopter lost him or hits the ground"); }
        if (g.heat > most) most = g.heat;
        lost += !!(g.events & E_COIN); int busy = 0;
        for (int i = CIVIL; i < NCAR; i++) { seen |= cars[i].on << i; blocks += cars[i].cop == C_BLOCK; moved += i < COP && cars[i].on && cars[i].vf > 8; busy += i >= COP && cars[i].cop == C_CHASE && cars[i].target == 0; }
        CHECK(busy == g.wanted, "%d chase, %d wanted", busy, g.wanted); hot += busy > 0;
    }
    printf("%-14s mode %d traffic %d%s: %.0f s, score %.0f, heat %.1f, chased %.0f s, tickets %d, lost them %d, stopped %d with %.0f s left%s\n", name, mode, traffic, stop ? " standing" : "", g.t, g.score, most, hot / 60.0f, cars[0].tickets, lost, g.stopped, g.left, g.busted ? ", caught" : "");
    for (int i = 0; i < 3; i++) listen();
    printf("%-14s said: laps %d, places %d, gaps %d, result %d, bends %d, police %d, loudspeaker %d, arrest %d\n", name, said(L_LAP2, L_RECORD), said(L_PLACE1, L_LEAD), said(L_BACK1, L_FARBACK), said(L_FIRST, L_TOPCOP), said(L_EASY, L_SLOW), said(L_UNIT, L_BLOCKALLOWED), said(L_HALT, L_LASTWARNING), said(L_ARREST, L_ARREST));
    printf("%-14s so far: spikes %d, tyres %d, helicopter %d s, in its light %d s, barrels %d, blown up %d\n", name, laid, flats, flown / 60, lit / 60, dropped, blown);
    if (g.busted && mode != M_PATROL) CHECK(spoken[L_ARREST] == 1, "arrested without a word");
    if (hot) CHECK(spoken[L_UNIT] && spoken[L_HALT], "a chase without a word");
    if (mode == M_RACE && !stop) CHECK(spoken[L_FINAL] == (laps > 1) && said(L_EASY, L_HAIRPIN) > 2 && (g.busted || said(L_FIRST, L_LAST) == 1), "a race without words");
    if (traffic) CHECK((seen & 7 << CIVIL) == 7 << CIVIL && moved > 60, "no traffic");
    if (mode == M_GETAWAY) CHECK(seen >> COP == 7 && hot > 60, "no police");
    if (stop) CHECK(g.busted && g.state == S_FINISH, "standing still is not punished"); else CHECK(g.state == S_FINISH, "not finished, lap %d of %d", cars[0].lap, g.laps);
    if (mode == M_PATROL) CHECK(g.stopped > 0, "nobody was stopped");
}
/* several players: ROLES with one letter each, r races, p is the police */
static void players(const char *name, const char *roles, int mode, int rivals, int police, int stand) {
    static const int model[NCAR], skin[NCAR]; static Input in[NHUMAN]; int n = (int)strlen(roles), nr = 0, taken = 0, msgs = 0, civil = 0, moved = 0, most = 0; float t = 0; const float limit = tracklen / 12 * (mode == M_KNOCKOUT ? 8 : 3) + 140;
    memset(&g.who, 0, sizeof g.who); g.party = n; for (int h = 0; h < n; h++) nr += (g.who[h].role = roles[h] == 'p' ? R_COP : R_RACER) == R_RACER;
    g.mode = mode; g.traffic = 2; g.police = police; g.laps = 2; g.reverse = n == 3; g.attract = 0; int cars_ = nr + rivals; if (cars_ > NRACER) cars_ = NRACER;
    game_start(specs, model, skin, cars_); CHECK(g.ncar == cars_ && g.cops == n - nr, "%d cars, %d police", g.ncar, g.cops);
    for (int h = 0; h < n; h++) { CHECK(!(taken >> g.who[h].car & 1) && cars[g.who[h].car].human == h + 1 && cars[g.who[h].car].on && cars[g.who[h].car].role == g.who[h].role, "player %d has no car", h); taken |= 1 << g.who[h].car; }
    for (int i = 0; i < NCAR; i++) for (int k = i + 1; k < NCAR; k++) if (cars[i].on && cars[k].on) CHECK(hypotf(cars[i].x - cars[k].x, cars[i].z - cars[k].z) > 3.5f, "%d stands on %d", i, k);
    for (; t < limit && g.state != S_FINISH; t += 1 / 60.0f) {
        memset(in, 0, sizeof in);
        for (int h = 0; h < n; h++) {
            const Car *c = &cars[g.who[h].car], *b = NULL; float may = fast[c->seg] * (0.95f - 0.06f * h), gap = 1e9f; if (stand && h == n - 1 && roles[h] == 'r') { in[h].brake = c->vf > 1; continue; }
            pilot(c, g.dir, 0, may, 1, &in[h].steer, &in[h].gas, &in[h].brake); if (roles[h] != 'p') continue;
            for (int i = 0; i < g.ncar; i++) if (offender(i) && !cars[i].done && fabsf(gap_to(c, &cars[i])) < fabsf(gap)) { b = &cars[i]; gap = gap_to(c, b); }
            float want = b ? fminf(fast[c->seg], fmaxf(b->vf, 0) + clampf((gap - 5) * .6f, -8, 60)) : 20, w; if (gap < 0) want = fmaxf(want, 6);
            pilot(c, g.dir, b && fabsf(gap) < 40 ? b->lat : 0, want, 0, &in[h].steer, &w, &w); in[h].gas = c->vf < want; in[h].brake = clampf((c->vf - want - 1) * .3f, 0, 1); if (fmodf(t + h * 7, 25) < 1 / 60.0f) in[h].lay = in[h].call = 1;
        }
        g.events = 0; game_drive(in, 1 / 60.0f); sane();
        for (int h = 0; h < n; h++) { const Car *c = &cars[g.who[h].car]; msgs += g.who[h].message > 0; if (c->vf > 15 && in[h].gas > 0) moved |= 1 << h; int w = watched(h); CHECK(w >= 0 && w < NCAR && (cars[w].on || g.state == S_FINISH), "player %d looks at nothing", h); }
        int now = 0; for (int i = CIVIL; i < COP; i++) { civil |= cars[i].on << i; now += cars[i].on; } if (now > most) most = now;
    }
    int tickets = 0, out = 0, sum = 0; for (int i = 0; i < g.ncar; i++) { tickets += cars[i].tickets; out += !!cars[i].out; } for (int h = 0; h < n; h++) sum += g.who[h].arrests;
    printf("%-14s players %-4s mode %d, %d cars%s: %.0f s, arrests %d of %d, tickets %d, out %d, %s, traffic %d\n", name, roles, mode, g.ncar, police ? ", police" : "", g.t, g.arrests, g.quota, tickets, out, g.busted ? "the police wins" : "through", most);
    CHECK(g.state == S_FINISH, "never over"); CHECK(sum == g.arrests, "whose arrests"); CHECK(msgs > 60 && most > 2, "nothing said, or no traffic"); CHECK(stand || moved == (1 << n) - 1, "who drove: %x", moved);
    if (g.cops) CHECK(g.arrests > 0, "nobody arrested"); else CHECK(!g.arrests && !g.busted, "arrested by nobody");
    if (g.busted) CHECK(g.arrests >= g.quota, "too early");
    if (stand && g.cops) CHECK(g.busted, "standing still is not punished");
    if (stand && !g.cops && mode == M_RACE) CHECK(g.left <= 0 || nr == 1, "nobody waits for ever");
    g.party = g.cops = 0; memset(cars, 0, sizeof cars);
}
static void career(void) {
    static Career c; CarEntry a = { .name = "A", .mass = 1200, .top = 60, .accel = 6, .grip = 1 }, b = { .name = "B", .mass = 1200, .top = 90, .accel = 9, .grip = 1.2f };
    memset(&c, 0, sizeof c); CHECK(career_buy(&c, &a) && !c.money && c.nown == 1, "first car"); CHECK(!career_buy(&c, &a) && !career_buy(&c, &b), "bought without money");
    CHECK(car_price(&b) > car_price(&a) && upgrade_price(&a, 0) > 0 && !upgrade_price(&a, 3), "prices");
    int open = 1;
    for (int n = 0; n < NEVENT; n++) for (int k = 1; k < 9; k++) {
        Event e = career_event(n, k); CHECK(e.track < k && e.mode < NMODE && e.title[0] && strlen(e.title) < sizeof e.title - 1 && e.prize > 0, "event %d", n);
        if (k == 1) { if (n % PERCHAPTER == 0 && career_points(&c) < career_need(n / PERCHAPTER)) open = 0; int m = career_pay(&c, n, &e, 2), again = career_pay(&c, n, &e, 1); CHECK(m > again && again > 0 && c.medal[n] == 2, "pay"); }
    }
    int wet = 0; for (int n = 0; n < 24; n++) wet += career_event(n, 3).rain != 0;
    CHECK(wet == 4, "%d events in the rain", wet);
    CHECK(open, "with silver everywhere all chapters open"); CHECK(c.money > (uint32_t)car_price(&b) && career_buy(&c, &b) && career_owns(&c, text_id("B", 0)) == 1, "second car");
    Owned o = { .up = { 3, 3, 3 } }; Spec x = career_spec(&a, &o); CHECK(x.top > 60 && x.accel > 6 && x.grip > 1, "upgrades");
}
/* a ring of 3 km radius, 60 m wide, flat: as good as straight */
#define RING 1000
static struct { TrackHead h; NodeRec n[RING]; } ring;
static void measure(const char *name, const Spec *s, float *hundred, float *stop, float *corner) {
    for (int i = 0; i < RING; i++) { float a = 2 * PI * i / RING; NodeRec *q = &ring.n[i]; *q = (NodeRec){ .p = { 3000 * sinf(a), 0, 3000 * cosf(a) }, .r = { -sinf(a), 0, -cosf(a) }, .left = 30, .right = 30 }; }
    ring.h.nodes = sizeof(TrackHead); ring.h.nnode = RING; g.dir = 1; track_use(&ring);
    const float dt = 1 / 120.0f; Car c = { .s = *s, .gear = 1 }; put_on_road(&c, 0, 0, 1); float t = 0, st, ga, br; int gears = 1; *hundred = 0; g.mode = M_TRIAL;
    for (; t < 90; t += dt) { pilot(&c, 1, 0, 999, 0, &st, &ga, &br); drive(&c, st, 1, 0, 0, dt); if (c.vf > 100 / 3.6f && !*hundred) *hundred = t; if (c.gear > gears) gears = c.gear; CHECK(c.rpm <= 1.01f, "too many revs"); }
    float top = c.vf; int most = s->p ? (int)s->p->ngear : 6;
    for (; c.vf > 100 / 3.6f; ) { pilot(&c, 1, 0, 999, 0, &st, &ga, &br); drive(&c, st, 0, 1, 0, dt); }
    float from = c.progress; for (t = 0; c.vf > 0.1f && t < 20; t += dt) { pilot(&c, 1, 0, 999, 0, &st, &ga, &br); drive(&c, st, 0, 1, 0, dt); } *stop = c.progress - from;
    /* full lock at 25 m/s, rolling and braking, and with full gas at 13: how hard it turns, how far the tail comes out;
       and with the handbrake */
    float side[4] = { 0 }, hard[4] = { 0 };
    for (int k = 0; k < 4; k++) { Car d = { .s = *s, .gear = 2 }; put_on_road(&d, 0, -20, 1); float v0 = k == 1 ? 13 : 25; if (k == 1) d.gear = 1; d.vx = sinf(d.yaw) * v0; d.vz = cosf(d.yaw) * v0;
        for (t = 0; t < 1.1f; t += dt) { drive(&d, 1, k == 1, k == 2, k == 3, dt); hard[k] = fmaxf(hard[k], fabsf(d.turn * d.vf)); side[k] = fmaxf(side[k], fabsf(d.vl)); } CHECK(fabsf(d.vl) < 14, "%s spins", name); }
    *corner = hard[0];
    printf("%-14s 0-100 %.1f s, top %.0f of %.0f km/h, gears %d, 100-0 %.0f m, corner %.1f m/s2 (gas %.1f, brake %.1f), slides %.1f, gas %.1f, brake %.1f, hand %.1f m/s\n", name, *hundred, top * 3.6f, s->top * 3.6f, gears, *stop, hard[0], hard[1], hard[2], side[0], side[1], side[2], side[3]);
    CHECK(side[0] < 2 && side[3] > 1.5f, "%s: only the handbrake makes it drift", name);
    CHECK(fabsf(top / s->top - 1) < 0.04f, "%s: wrong top speed", name); CHECK(gears == most, "%s: not all gears", name); CHECK(*hundred > 2 && *hundred < 15, "%s: 0-100", name); CHECK(*stop > 20 && *stop < 65, "%s: brakes", name);
}
/* a barrel falls before one car and beside another */
static void barrel(void) {
    static const int model[NCAR], skin[NCAR]; g.mode = M_RACE; g.traffic = 0; g.police = 1; g.reverse = 0; g.laps = 9; game_start(specs, model, skin, 3); g.state = S_DRIVE;
    int s = node_from(0, 1, 600), e = 0; float fastest = 0, up = 0; Input in = { .gas = 1 }; put_on_road(&cars[0], node_from(0, 1, 540), 0, 1); Car *c = &cars[0]; c->on = 1; c->vx = sinf(c->yaw) * 40; c->vz = cosf(c->yaw) * 40; c->vf = 40;
    put_on_road(&cars[1], node_from(0, 1, 200), 0, 1); put_on_road(&cars[2], node_from(0, 1, 150), 0, 1);
    barrels[0] = (Barrel){ .on = B_FALLS, .seg = s, .x = node[s].p[0], .y = node[s].p[1] + 8, .z = node[s].p[2], .vx = dirx[s] * 6, .vz = dirz[s] * 6 };
    for (int i = 0; i < 200; i++) { g.events = 0; game_drive(&in, 1 / 60.0f); sane(); if (g.events & E_BOOM) { CHECK(!e, "blew up twice"); e = 1; } if (!e) fastest = c->vf; float l, a; int q = c->seg, r; up = fmaxf(up, c->y - ground_at(c->x, c->z, &q, &l, &a, &r, NULL)); }
    CHECK(e && up > .3f && c->vf < fastest, "the barrel did nothing: %d, %.2f m up, %.1f after %.1f m/s", e, up, c->vf, fastest); CHECK(!barrels[0].on || barrels[0].on == B_BURNS, "still there");
    barrels[0] = (Barrel){ .on = B_FALLS, .seg = s, .x = node[s].p[0], .y = node[s].p[1] + 8, .z = node[s].p[2] }; int t = 0; for (; t < 1200 && barrels[0].on; t++) { game_drive(&in, 1 / 60.0f); }
    CHECK(t > 60 && t < 1200, "a barrel for ever");
}
/* one car straight over the spikes, one beside them, a patrol car over them */
static void over_spikes(void) {
    static const int model[NCAR], skin[NCAR]; g.mode = M_RACE; g.traffic = 0; g.police = 1; g.reverse = 0; g.laps = 9; game_start(specs, model, skin, 3); g.state = S_DRIVE;
    Input in = { 0 }; int s = node_from(0, 1, 600); spikes[0] = (Spikes){ .on = 1, .x = node[s].p[0], .y = node[s].p[1], .z = node[s].p[2], .dx = dirx[s], .dz = dirz[s], .half = 2, .along = start_of[s] };
    int who[3] = { 0, 1, COP }; for (int i = 0; i < 3; i++) { Car *c = &cars[who[i]]; put_on_road(c, node_from(0, 1, 560), i == 1 ? 6 : i == 2 ? .5f : 0, 1); c->on = 1; c->vx = sinf(c->yaw) * 40; c->vz = cosf(c->yaw) * 40; c->vf = 40; }
    cars[COP].x += 1.2f; cars[COP].cop = C_LEAVE; int e = 0; for (int i = 0; i < 90; i++) { in.gas = 1; g.events = 0; cars[1].line = 6; game_drive(&in, 1 / 60.0f); e |= g.events; }
    CHECK(cars[0].flat > 0 && e & E_FLAT, "no flat tyres"); CHECK(!cars[1].flat && !cars[COP].flat, "flat without spikes"); float v = cars[0].vf; for (int i = 0; i < 300; i++) game_drive(&in, 1 / 60.0f); CHECK(cars[0].vf < v, "as fast as before");
    for (int i = 0; i < 600; i++) game_drive(&in, 1 / 60.0f);
    CHECK(cars[0].flat <= 0, "flat for ever"); memset(spikes, 0, sizeof spikes);
}
int main(int n, char **v) {
    static const int model[NCAR], skin[NCAR];
    CHECK(n > 1, "no track given"); career(); words();
    for (int i = CIVIL; i < COP; i++) specs[i] = (Spec){ 1200, 40, 4, 0.9f, 4.2f, 1.8f };
    for (int i = COP; i < NCAR; i++) specs[i] = (Spec){ 1640, 80, 9.2f, 1.1f, 4.7f, 1.9f };
    float a, b_, c; measure("ordinary", &specs[0], &a, &b_, &c); int nc = 0;
    over_spikes(); barrel();
    for (int k = 1; k < n; k++) {
        uint32_t size; void *b = load(v[k], &size);
        if (!memcmp(b, "RLC3", 4)) {
            const CarHead *h = b; Spec s = { h->mass, h->top, h->accel, h->grip, h->half[2] * 2, h->half[0] * 2, &h->phys }; measure(h->name, &s, &a, &b_, &c); Spec fast = s; fast.top *= 1.05f; fast.accel *= 1.15f; measure(" tuned", &fast, &a, &b_, &c);
            for (int i = nc++; i < NRACER; i += 4) specs[i] = s;
            continue;
        }
        CHECK(track_check(b, size) == 0, "%s refused", v[k]);
        CHECK(track_check(b, 100) != 0 && track_check(b, size / 2) != 0, "half a file accepted");
        track_use(b); g.traffic = g.police = 0;
        for (int run = 0; run < 4; run++) {
            g.mode = run == 2 ? M_KNOCKOUT : run == 3 ? M_TRIAL : M_RACE; g.reverse = run == 1; g.laps = 2; g.track = k;
            game_start(specs, model, skin, NRACER); Input in; float t = 0, top = 0; int crashes = 0;
            float limit = tracklen / 12 * (run == 2 ? 7 : 3) + 30;
            for (; t < limit && g.state != S_FINISH && !(run == 3 && g.nghost && cars[0].lap > 1); t += 1 / 60.0f) {
                robot(&in); g.events = 0; game_drive(&in, 1 / 60.0f); sane(); crashes += !!(g.events & E_CRASH); if (cars[0].vf > top) top = cars[0].vf;
            }
            if (run == 3) { CHECK(g.ghosttime > 5 && g.nghost > 10, "no ghost"); float x, y, z, w; CHECK(ghost_at(1, &x, &y, &z, &w), "ghost missing"); }
            else CHECK(g.state == S_FINISH, "%s run %d not finished, lap %d", v[k], run, cars[0].lap);
            if (run < 2) { int seen = 0; for (int i = 0; i < g.ncar; i++) seen |= 1 << cars[i].place; CHECK(seen == 0x7e, "places %x", seen); }
            for (int i = 1; i < g.ncar && run < 2; i++) CHECK(cars[i].progress > tracklen * 1.4f, "rival %d only came %.0f of %.0f m", i, cars[i].progress, 2 * tracklen);
            printf("%-14s run %d: %.0f m, %.0f s, best lap %.1f, place %d, top %.0f km/h, crashes %d, rivals' laps", trk->name, run, tracklen, g.t, cars[0].best, cars[0].place, top * 3.6f, crashes);
            for (int i = 1; i < g.ncar; i++) printf(" %.1f", cars[i].best);
            printf("\n");
        }
        printf("%-14s par %.1f s\n", trk->name, par_time(&specs[0]));
        bends(trk->name); chases(trk->name, M_RACE, 2, 3, 0); chases(trk->name, M_RACE, 0, 9, 1); chases(trk->name, M_KNOCKOUT, 1, 9, 0); chases(trk->name, M_GETAWAY, 2, 3, 0); chases(trk->name, M_GETAWAY, 1, 2, 1); chases(trk->name, M_PATROL, 1, 9, 0);
        g.mode = M_RACE; players(trk->name, "rr", M_RACE, 0, 0, 0); players(trk->name, "rr", M_RACE, 4, 1, 1); players(trk->name, "rrrr", M_KNOCKOUT, 2, 1, 0); players(trk->name, "rp", M_RACE, 0, 0, 0); players(trk->name, "prp", M_RACE, 2, 1, 0); players(trk->name, "pppp", M_RACE, 6, 0, 0); players(trk->name, "pr", M_RACE, 0, 0, 1); players(trk->name, "rrpp", M_RACE, 0, 0, 0);
        free(b);
    }
    CHECK(dropped > 1, "no barrels"); CHECK(laid > 5 && flats > 1 && flown > 1200 && lit > flown / 3, "spikes and helicopter hardly ever");
    printf("ok\n");
}
