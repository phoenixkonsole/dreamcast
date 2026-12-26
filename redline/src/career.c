/* (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <string.h>
#include "career.h"
#define MOST 9999999u

uint32_t text_id(const char *s, uint32_t start) { uint32_t h = 2166136261u + start; for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u; return h | 1; }

Event career_event(int n, int ntrack) {
    static const struct { const char *title; uint8_t mode, laps, time, reverse, traffic, police; } list[NEVENT] = {
        { "FIRST LIGHT", M_RACE, 2, D_DAY, 0, 0, 0 },        { "SUNDAY DRIVERS", M_RACE, 2, D_DAY, 0, 1, 0 },     { "AGAINST THE CLOCK", M_TRIAL, 3, D_DAY, 0, 0, 0 },  { "SHORT STRAW", M_KNOCKOUT, 5, D_DUSK, 0, 0, 0 },
        { "RADIO SILENCE", M_RACE, 2, D_DUSK, 0, 0, 1 },     { "FIRST RUN", M_GETAWAY, 2, D_DAY, 0, 1, 1 },       { "WRONG WAY ROUND", M_RACE, 3, D_DAY, 1, 1, 0 },     { "ON DUTY", M_PATROL, 1, D_DAY, 0, 1, 1 },
        { "EVENING RUSH", M_RACE, 3, D_DUSK, 0, 2, 0 },      { "BLUE LIGHT", M_RACE, 3, D_NIGHT, 0, 1, 1 },       { "GHOST ROAD", M_TRIAL, 3, D_NIGHT, 1, 0, 0 },       { "MUSICAL CHAIRS", M_KNOCKOUT, 5, D_DAY, 1, 1, 0 },
        { "NIGHT SHIFT", M_PATROL, 1, D_NIGHT, 0, 1, 1 },    { "LONG WAY HOME", M_RACE, 4, D_DAY, 0, 1, 1 },      { "NO WITNESSES", M_GETAWAY, 2, D_NIGHT, 1, 1, 1 },   { "LAST CHAIR", M_KNOCKOUT, 5, D_NIGHT, 0, 1, 1 },
        { "THIN AIR", M_TRIAL, 3, D_DUSK, 0, 0, 0 },         { "RUSH HOUR", M_RACE, 3, D_DAY, 1, 2, 1 },          { "ALL UNITS", M_GETAWAY, 3, D_DUSK, 0, 2, 1 },       { "ZERO TOLERANCE", M_PATROL, 1, D_DUSK, 1, 2, 1 },
        { "THE CIRCLE CLOSES", M_KNOCKOUT, 5, D_NIGHT, 1, 2, 1 }, { "MIDNIGHT MAIL", M_RACE, 4, D_NIGHT, 0, 2, 1 }, { "OUT OF THE ATLAS", M_GETAWAY, 3, D_NIGHT, 0, 2, 1 }, { "REDLINE", M_RACE, 5, D_DUSK, 0, 2, 1 },
    };
    Event e = { .track = (n * 7 + n / 5) % ntrack, .mode = list[n].mode, .laps = list[n].laps, .time = list[n].time, .reverse = list[n].reverse, .traffic = list[n].traffic, .police = list[n].police };
    snprintf(e.title, sizeof e.title, "%s", list[n].title);
    if (n < PERCHAPTER) e.track = n % (ntrack < 3 ? ntrack : 3);         /* the first ones on roads of our own */
    e.rain = n == 8 || n == 14 || n == 16 || n == 21;
    e.prize = 2500 + 1500 * (n / PERCHAPTER); e.level = -0.06f + 0.022f * (n / PERCHAPTER);
    return e;
}
int career_points(const Career *c) { int n = 0; for (int i = 0; i < NEVENT; i++) n += c->medal[i]; return n; }
int career_need(int chapter) { return chapter * 6; }     /* half of what the chapters before can give */

int car_price(const CarEntry *e) {
    float p = fmaxf(e->top - 40, 0) * 180 + fmaxf(e->accel - 4, 0) * 1500 + fmaxf(e->grip - 0.8f, 0) * 20000;
    return ((int)p + 499) / 500 * 500 + 1000;
}
int upgrade_price(const CarEntry *e, int level) { return level >= 3 ? 0 : (car_price(e) / 10 * (level + 1) + 99) / 100 * 100; }
Spec career_spec(const CarEntry *e, const Owned *o) {
    Spec s = { e->mass, e->top, e->accel, e->grip, 4.4f, 1.8f };
    s.accel *= 1 + 0.05f * o->up[U_ENGINE]; s.top *= 1 + 0.03f * o->up[U_GEARS] + 0.01f * o->up[U_ENGINE]; s.grip *= 1 + 0.035f * o->up[U_TYRES];
    return s;
}
int career_owns(const Career *c, uint32_t id) { for (int i = 0; i < c->nown; i++) if (c->own[i].id == id) return i; return -1; }
int career_buy(Career *c, const CarEntry *e) {
    uint32_t id = text_id(e->name, 0), p = car_price(e);
    if (career_owns(c, id) >= 0 || c->nown >= NOWN || (c->money < p && c->nown)) return 0;
    if (c->nown) c->money -= p;                          /* the first one is a present */
    c->own[c->nown] = (Owned){ .id = id }; c->sel = c->nown++; return 1;
}
static float goal_time(const Spec *s, int medal) { static const float k[4] = { 0, 1.24f, 1.13f, 1.05f }; return par_time(s) * k[medal]; }
static int goal_score(const Event *e, int medal) { return medal < 2 ? 0 : e->laps * (int)(tracklen * (medal == 3 ? 0.8f : 0.45f) / 50) * 50; }
static float goal_left(int medal) { return medal == 3 ? 45 : medal == 2 ? 20 : 0; }
int career_medal(const Event *e, const Spec *s) {
    const Car *p = &cars[0]; if (g.busted || p->out) return 0;
    if (e->mode == M_RACE || e->mode == M_KNOCKOUT) return p->done && p->place < 4 ? 4 - p->place : 0;
    for (int m = 3; m; m--) {
        if (e->mode == M_TRIAL && p->best > 0 && p->best <= goal_time(s, m)) return m;
        if (e->mode == M_GETAWAY && p->done && g.score >= goal_score(e, m)) return m;
        if (e->mode == M_PATROL && g.stopped >= g.ncar - 1 && g.left >= goal_left(m)) return m;
    }
    return 0;
}
int career_pay(Career *c, int n, const Event *e, int medal) {
    static const float part[4] = { 0, 0.35f, 0.6f, 1 }; if (n < 0 || n >= NEVENT || medal < 1 || medal > 3) return 0;
    int m = (int)(e->prize * part[medal]); if (c->medal[n] >= medal) m = m * 2 / 5; else c->medal[n] = medal;       /* again: less */
    c->money = c->money + m > MOST ? MOST : c->money + m; return m;
}
const char *career_goal(const Event *e, const Spec *s, char *b, int size) {
    if (e->mode == M_RACE) snprintf(b, size, "%d laps, first three win", e->laps);
    else if (e->mode == M_KNOCKOUT) snprintf(b, size, "The last car of every lap is out");
    else if (e->mode == M_TRIAL) { float t = goal_time(s, 3), q = goal_time(s, 1); snprintf(b, size, "Lap: gold %d:%04.1f  bronze %d:%04.1f", (int)t / 60, (double)fmodf(t, 60), (int)q / 60, (double)fmodf(q, 60)); }
    else if (e->mode == M_GETAWAY) snprintf(b, size, "%d laps free, %d points for gold", e->laps, goal_score(e, 3));
    else snprintf(b, size, "Stop %d speeders, 45 s left for gold", NOFFENDER);
    return b;
}
