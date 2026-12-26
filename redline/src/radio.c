/* Redline Atlas: who says what and when. (c) 2026 Pascal Papara, GPL v3 */
#include <string.h>
#include "game.h"
#include "radio.h"
int codriver = 1;
#define NQUEUE 6
static struct { int line; float till; } queue[NQUEUE]; static int nqueue; static float now;
static struct { int lap, place, said_place, wanted, tickets, state, stopped, blocks, wrecks, over, busted; float best, place_for, gap, halt, cook, crash, seen; int bend, bend_way, heli; } was;

static void line(int l, float keep) { if (nqueue < NQUEUE) { queue[nqueue].line = l; queue[nqueue++].till = now + keep; } }
void radio_reset(void) { memset(&was, 0, sizeof was); nqueue = 0; now = 0; was.gap = 25; was.lap = 1; was.said_place = was.place = -1; was.bend = -1; was.state = S_GRID; was.cook = 5; }
int radio_take(void) {
    while (nqueue) { int l = queue[0].line, good = queue[0].till >= now; memmove(queue, queue + 1, --nqueue * sizeof *queue); if (good) return l; }
    return -1;
}

/* ---------------------------------------------------------- co-driver */
static float bending(int i) {                            /* turned over about 25 m from here, right is positive */
    int k = i; float turned = 0, way = 0;
    while (way < 25) { int n = wrapn(k + g.dir), s = g.dir > 0 ? k : n; float l = start_of[s + 1] - start_of[s]; if (l < .01f) l = .01f; way += l; turned += wrap(atan2f(dirx[n], dirz[n]) - atan2f(dirx[k], dirz[k])); k = n; }
    return turned / way;
}
int bend_at(int seg, int *len) {
    const float least = 1 / 260.0f; float b = bending(seg), most = 0, way = 0, all = 0; if (len) *len = 1;
    if (fabsf(b) < least || fabsf(bending(wrapn(seg - g.dir))) >= least) return -1;
    int k = seg, n = 0;
    while (n < 400 && way < 400) { float c = bending(k); if (c * b < 0 || fabsf(c) < least) break; int m = wrapn(k + g.dir), s = g.dir > 0 ? k : m; float l = start_of[s + 1] - start_of[s]; way += l; all += fabsf(c) * l; if (fabsf(c) > most) most = fabsf(c); k = m; n++; }
    if (len) *len = n > 0 ? n : 1;
    if (all < .3f) return -1;
    if (most > 1 / 26.0f && all > 1.7f) return L_HAIRPIN;
    return (most > 1 / 45.0f ? L_HARD : most > 1 / 90.0f ? L_MEDIUM : L_EASY) + (b > 0);
}
static void notes(const Car *p) {
    if (!codriver || (g.mode != M_RACE && g.mode != M_TRIAL && g.mode != M_KNOCKOUT) || g.wanted || p->vf < 12 || nqueue) return;
    float far = clampf(p->vf * 2.6f, 35, 190); int s = node_from(p->seg, g.dir, far);
    if (s == was.bend) return;
    if (was.bend < 0) was.bend = s;
    float d = (start_of[s] - start_of[was.bend]) * g.dir; if (d > tracklen / 2) d -= tracklen; if (d < -tracklen / 2) d += tracklen;
    if (d <= 0) return;                                  /* slower: that far it was looked at already */
    for (int k = 0; was.bend != s && k < 40; k++) {
        was.bend = wrapn(was.bend + g.dir); int l = bend_at(was.bend, NULL); if (l < 0) continue;
        line(l, 1.2f); if (fast[was.bend] < p->vf - 14) line(L_SLOW, 1.6f);
        was.bend = s;
    }
}

/* ---------------------------------------------------- speaker, police */
static void police(const Car *p, float dt) {
    int blocks = 0, wrecks = 0; float near = 1e9f;
    for (int i = COP; i < NCAR; i++) if (cars[i].on) { blocks += cars[i].cop == C_BLOCK; wrecks += cars[i].cop == C_WRECK; if (cars[i].cop == C_CHASE && cars[i].target == 0) near = fminf(near, hypotf(cars[i].x - p->x, cars[i].z - p->z)); }
    if (g.wanted && !was.wanted) { line(L_HALT, 2); line(L_UNIT, 4); line(L_SEEN, 6); line(L_GOAHEAD, 8); was.halt = 9; was.over = 0; }
    else if (g.wanted > was.wanted) { line(L_UNIT, 4); line(L_HELP, 6); }
    if (!g.wanted && was.wanted && !g.busted && p->hold <= 0) { line(L_LOSTHIM, 4); line(L_UNDERSTOOD, 6); }
    if (g.wanted) {
        if ((was.halt -= dt) < 0 && near < 30) { line(L_HALT, 1.5f); was.halt = 9; }
        static const float mph[4] = { 44.7f, 53.6f, 62.6f, 71.5f }; int o = was.over; while (o < 4 && p->vf > mph[o]) o++;
        if (o > was.over) { line(L_OVER + o - 1, 2); was.over = o; }
        if (blocks > was.blocks) { line(L_ASKBLOCK, 4); line(L_BLOCKALLOWED, 7); line(L_BLOCKREADY, 10); }
        else if (blocks < was.blocks) line(L_BLOCKFAILED, 4);
        if (heli.on == H_HERE && !was.heli) { line(L_HELP, 4); line(L_GOAHEAD, 7); }
        was.heli = heli.on == H_HERE;
        if ((was.crash -= dt) < 0 && g.events & E_CRASH) { line(L_CRASHED, 2); was.crash = 12; }
    }
    if (wrecks > was.wrecks) line(L_DISABLED, 5);
    if (p->tickets > was.tickets && !g.busted) line(p->tickets == 1 ? L_WARNING : L_LASTWARNING, 3);
    was.wanted = g.wanted; was.blocks = blocks; was.wrecks = wrecks; was.tickets = p->tickets;
}
static void result(const Car *p) {
    nqueue = 0;
    if (g.mode == M_GETAWAY || (g.busted && g.mode != M_PATROL)) { if (g.busted) { line(L_ARREST, 5); line(L_CUSTODY, 9); } else line(L_WANTED, 6); }
    else if (g.mode == M_PATROL) { if (!g.busted) line(L_TOPCOP, 6); }
    else if (g.mode == M_KNOCKOUT && p->place == 1) line(L_WINNER, 6);
    else if (g.mode != M_TRIAL && !p->out) line(p->place >= g.ncar ? L_LAST : L_FIRST + (p->place > 5 ? 5 : p->place) - 1, 6);
}
static void places(const Car *p, float dt) {
    if (p->place != was.place) { was.place = p->place; was.place_for = 0; if (was.said_place < 0) was.said_place = p->place; return; }
    if ((was.place_for += dt) > 1.6f && p->place != was.said_place && g.t > 8) { was.said_place = p->place; line(p->place == 1 ? L_LEAD : p->place >= g.ncar ? L_LASTPLACE : L_PLACE1 + (p->place > 5 ? 5 : p->place) - 1, 2); was.gap = 25; }
    if ((was.gap -= dt) > 0 || p->place == 1) return;
    was.gap = 35; const Car *a = NULL; for (int i = 1; i < g.ncar; i++) if (cars[i].place == 1) a = &cars[i];
    if (!a || a->done) return;
    int s = (int)((a->progress - p->progress) / fmaxf(p->vf, 25) + .5f); if (s >= 1) line(s <= 10 ? L_BACK1 + s - 1 : L_FARBACK, 2);
}
void radio_frame(float dt) {
    const Car *p = &cars[0]; now += dt; if (g.attract || g.party) return;
    if (g.state == S_FINISH) { if (was.state != S_FINISH) result(p); was.state = g.state; return; }
    if (g.state != S_DRIVE) return;
    if (was.state != S_DRIVE && g.mode == M_PATROL) { line(L_UNIT, 4); line(L_GOAHEAD, 6); }
    was.state = S_DRIVE;
    if (p->lap > was.lap) {
        if (p->best > 0 && was.best > 0 && p->best < was.best) line(g.newbest ? L_RECORD : L_BEST, 4);
        if (g.mode != M_TRIAL && g.mode != M_PATROL) { if (p->lap == g.laps) line(L_FINAL, 5); else if (p->lap < g.laps && p->lap <= 7) line(L_LAP2 + p->lap - 2, 5); }
        was.lap = p->lap; was.best = p->best;
    }
    police(p, dt);
    if (g.mode == M_PATROL && g.stopped > was.stopped) { line(L_UNIT, 4); line(L_CUSTODY, 6); line(L_UNDERSTOOD, 8); was.stopped = g.stopped; }
    if (g.mode == M_RACE || g.mode == M_KNOCKOUT) places(p, dt);
    if (p->vf > 68 && was.cook > 0 && (was.cook -= dt) <= 0 && !g.wanted) line(L_COOKING, 1);
    notes(p);
}
