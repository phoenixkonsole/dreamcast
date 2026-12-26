/* Other people on the road, and the police. The rules are our own: who is seen speeding is chased; who is stopped
   pays with time, who gets away earns points. (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <string.h>
#include "game.h"
#define LIMIT 24.0f                                      /* m/s a patrol car lets pass */
#define SIGHT 75.0f

static float half_road(int s) {                          /* from the middle to where the ground gets rough */
    const NodeRec *n = &node[s]; float step = (n->left + n->right) / (PROFILE - 1); int m = (int)(n->left / step + 0.5f), a = m, b = m;
    if (m < 0 || m >= PROFILE) return 4;
    while (a > 0 && !(n->rough >> (a - 1) & 1)) a--;
    while (b < PROFILE - 1 && !(n->rough >> (b + 1) & 1)) b++;
    return clampf((b - a) * step * 0.5f, 3, 9);
}
static float speed_along(const Car *o, int way) { return (o->vx * dirx[o->seg] + o->vz * dirz[o->seg]) * way; }
static int free_place(const Car *c, int s, float lat) {
    float x = node[s].p[0] + dirz[s] * lat, z = node[s].p[2] - dirx[s] * lat;
    for (int k = 0; k < NCAR; k++) if (&cars[k] != c && cars[k].on && fabsf(cars[k].x - x) + fabsf(cars[k].z - z) < 22) return 0;
    return 1;
}

/* ------------------------------------------------------------ traffic */
static void new_civil(Car *c, float dist) {              /* DIST metres before the player */
    int s = node_from(cars[0].seg, g.dir, fminf(dist, tracklen * 0.6f)), with = chance(5) > 1 ? 1 : -1; float room = fmaxf(fminf(node[s].left, node[s].right) - 1.6f, 0);
    c->way = g.dir * with; c->lane = clampf(half_road(s) * 0.45f, 1.7f, 3.6f); float lat = clampf(c->lane * c->way, -room, room);
    if (!free_place(c, s, lat)) { c->on = 0; return; }
    c->on = 1; c->hit = c->near = 0; c->cruise = 12 + chance(8); put_on_road(c, s, lat, c->way); c->vf = c->cruise; c->pitch = c->roll = c->brake = 0;
}
static void civil(Car *c, float dt) {
    float gap = gap_to(&cars[0], c);
    if (!c->on || gap < -130 || gap > 470) { new_civil(c, 300 + chance(120)); return; }
    if (c->hit > 0) { c->hit -= dt; drive(c, 0, 0, c->vf > 0.4f ? 0.7f : 0, 0, dt); return; }
    int far = node_from(c->seg, c->way, 9 + c->vf * 0.35f); float want = fminf(c->cruise, fast[far] * 0.7f), lane = c->lane;
    for (int k = 0; k < NCAR; k++) {
        const Car *o = &cars[k]; if (o == c || !o->on) continue;
        float d = gap_to(c, o) * c->way * g.dir, side = fabsf(o->lat - c->lat);
        if (o->siren > 0 && d < 0 && d > -70) { lane = c->lane + 1.6f; want = fminf(want, 8); }     /* makes way */
        if (d > 0 && d < 7 + c->vf * 1.3f + o->s.len * 0.5f && side < 2.1f) want = fminf(want, clampf(speed_along(o, c->way), 0, 30) * clampf((d - 6) * 0.15f, 0, 1));
    }
    float room = fmaxf(fminf(node[far].left, node[far].right) - 1.5f, 0), lat = clampf(lane * c->way, -room, room), v = c->vf;
    c->brake = want < v - 1.5f; v += clampf(want - v, -9 * dt, 2.5f * dt); if (v < 0) v = 0;
    float err = wrap(atan2f(node[far].p[0] + dirz[far] * lat - c->x, node[far].p[2] - dirx[far] * lat - c->z) - c->yaw), rate = 0.25f + v * 0.09f;
    c->turn = clampf(err * 2.5f, -rate, rate); c->yaw = wrap(c->yaw + c->turn * dt); c->steer = clampf(err * 2, -1, 1);
    float fx = sinf(c->yaw), fz = cosf(c->yaw); c->vx = fx * v; c->vz = fz * v; c->vf = v; c->vl = 0; c->x += c->vx * dt; c->z += c->vz * dt;
    float al, l; int r; c->y = ground_at(c->x, c->z, &c->seg, &l, &al, &r, NULL); c->lat = l; c->along = al; c->ground = 1; c->vy = 0; c->skid = 0;
    lean(c, dt); c->spin += v * dt / 0.33f; if (c->spin > 2 * PI) c->spin -= 2 * PI;
    /* a close pass at speed counts */
    const Car *p = &cars[0]; float side = fabsf(p->lat - c->lat) - (p->s.wid + c->s.wid) * 0.5f;
    if (c->near > 0) c->near -= dt;
    else if (fabsf(gap) < 3 && side > 0 && side < 1.5f && fabsf(p->vf - speed_along(c, g.dir)) > 14 && p->vf > 16 && !p->done) {
        c->near = 4; g.combo++;
        if (g.mode == M_GETAWAY) { int n = 40 * (g.combo > 5 ? 5 : g.combo); char b[40]; g.score += n; snprintf(b, sizeof b, "CLOSE  +%d", n); say(b, 1); }
    }
}

/* ------------------------------------------------------------- police */
static void park(Car *c, float dist) {                   /* waits beside the road */
    int s = node_from(cars[0].seg, g.dir, fminf(dist, tracklen * 0.7f)); float room = fmaxf(node[s].right - 1.6f, 0), lat = fminf(half_road(s) + 0.6f, room);
    if (g.dir < 0) lat = -fminf(half_road(s) + 0.6f, fmaxf(node[s].left - 1.6f, 0));
    c->on = 1; c->cop = C_WAIT; c->siren = 0; c->health = 1; c->warm = 0; c->hit = 0; c->way = g.dir; put_on_road(c, s, lat, g.dir); c->brake = 0;
}
static void chase(Car *c, int who) { c->cop = C_CHASE; c->target = who; c->siren = 1; c->warm = 0; c->stuck = 0; if (who == 0) { if (g.heat < 1) g.heat = 1; g.lost = 0; if (!g.wanted) { g.events |= E_COP; say("POLICE BEHIND YOU", 1.6f); } g.wanted++; } }
static void leave(Car *c) { if (c->cop == C_CHASE && c->target == 0 && g.wanted) g.wanted--; c->cop = C_LEAVE; c->siren = 0; c->warm = 0; }
static void all_leave(void) { for (int i = COP; i < NCAR; i++) if (cars[i].on && cars[i].cop != C_WAIT && cars[i].cop != C_WRECK) leave(&cars[i]); g.wanted = 0; g.bust = 0; g.lost = 0; }

void busted(Car *c) {
    int me = c == &cars[0]; c->tickets++; c->hold = me ? 5 : 4; char b[40];
    if (me) {
        all_leave(); g.calm = 14; g.heat = 0; g.events |= E_OUT;
        if (g.mode == M_GETAWAY) { g.busted = 1; c->done = 0; g.state = S_FINISH; g.count = 0; say("CAUGHT", 3); }
        else if (c->tickets >= 3) { c->out = c->lap > 1 ? c->lap : 1; g.busted = 1; g.state = S_FINISH; g.count = 0; say("LICENCE GONE", 3); }
        else { snprintf(b, sizeof b, "TICKET %d OF 3", c->tickets); say(b, 3); }
    }
}
static void cop_chase(Car *c, float dt) {
    Car *t = &cars[c->target]; float gap = gap_to(c, t), d = hypotf(t->x - c->x, t->z - c->z), far = fabsf(gap);
    int way = far > 5 ? (gap > 0 ? g.dir : -g.dir) : speed_along(t, g.dir) >= 0 ? g.dir : -g.dir; c->way = way;
    if (!t->on || t->done || t->out) { leave(c); return; }
    float hot = c->target ? 2 : g.heat, pace = 1 + clampf((far - 25) * 0.004f, 0, 0.22f), own = c->s.top, may = fast[c->seg] * sqrtf(c->s.grip) * (0.94f + hot * 0.022f) * pace;
    { float tv = fmaxf(speed_along(t, way), 0); may = fminf(may, sqrtf(tv * tv + 2 * 7.5f * fmaxf(d - 6, 0)) + 5); }      /* so that it can still stop beside him */
    c->s.top = own * pace; c->line = t->lat;
    if (d > 16) follow(c, way, t->lat, may, 1, dt);
    else {                                               /* beside, then before him, and then slowly */
        float ahead = gap * way * g.dir, tv = fabsf(speed_along(t, way)), want = t->lat, v = tv + 7;
        if (ahead > 0 && ahead < 7 && fabsf(t->lat - c->lat) < 2.2f && hot < 3) want = t->lat + (t->lat > 0 ? -2.4f : 2.4f);      /* passes; when it is hot it pushes */
        if (ahead < -3) { v = tv * 0.72f - 1; want = t->lat; }
        follow(c, way, want, fmaxf(v, 2.5f), 0, dt); c->stuck = 0;
    }
    c->s.top = own;
    if (c->target == 0) return;
    c->warm += d < 15 ? dt : -dt * 0.3f;                 /* rivals are stopped too */
    if (c->warm > 6 && t->hold <= 0) { busted(t); leave(c); }
    else if (c->warm < -9) leave(c);
}
static void cop(Car *c, float dt) {
    const Car *p = &cars[0]; float gap = gap_to(p, c);
    switch (c->cop) {
    case C_WAIT:
        if (gap < -160) { park(c, 420 + chance(500)); break; }
        for (int i = 0; i < g.ncar && g.calm <= 0 && g.mode != M_PATROL; i++) {
            const Car *o = &cars[i]; if (!o->on || o->done || o->hold > 0 || o->vf < LIMIT || fabsf(o->x - c->x) + fabsf(o->z - c->z) > SIGHT) continue;
            int busy = 0; for (int k = COP; k < NCAR; k++) busy += cars[k].on && cars[k].cop == C_CHASE && !cars[k].target == !i;
            if (busy >= (i ? 1 : 1 + (int)(g.heat / 1.7f)) || (i && chance(40))) continue;
            chase(c, i); break;
        }
        break;
    case C_CHASE: cop_chase(c, dt); break;
    case C_BLOCK:
        c->siren = 1; { float a, l; int r; c->y = ground_at(c->x, c->z, &c->seg, &l, &a, &r, NULL); c->lat = l; c->along = a; } c->vx *= 1 - 3 * dt; c->vz *= 1 - 3 * dt; c->x += c->vx * dt; c->z += c->vz * dt; c->vf = 0;
        if (!g.wanted) leave(c); else if (gap < -12) { put_on_road(c, c->seg, c->lat, g.dir); chase(c, 0); }
        break;
    case C_LEAVE: c->way = g.dir; follow(c, g.dir, c->line = 2.4f * g.dir, 13, 1, dt); if (fabsf(gap) > 190) park(c, 480 + chance(400)); break;
    case C_WRECK: c->siren = 0; drive(c, 0, 0, c->vf > 0.4f, 0, dt); if (gap < -170 || gap > 300) park(c, 600 + chance(400)); break;
    }
    if (c->cop != C_BLOCK && fabsf(c->lat) > 60) park(c, 500);
}
static void more_police(void) {                          /* when it gets hot: from behind, or across the road */
    int need = 1 + (int)(g.heat / 1.7f), busy = 0; if (need > NCOP) need = NCOP;
    for (int i = COP; i < NCAR; i++) busy += cars[i].on && ((cars[i].cop == C_CHASE && cars[i].target == 0) || cars[i].cop == C_BLOCK);
    for (int i = COP; i < NCAR && busy < need; i++) {
        Car *c = &cars[i]; if (!c->on || (c->cop != C_WAIT && c->cop != C_LEAVE) || fabsf(gap_to(&cars[0], c)) < 130) continue;
        busy++;
        if (g.heat >= 3 && chance(3) && tracklen > 900) {
            int s = node_from(cars[0].seg, g.dir, 330); float w = half_road(s), lat = chance(2) ? w * 0.45f : -w * 0.45f; if (!free_place(c, s, lat)) continue;
            put_on_road(c, s, lat, g.dir); c->yaw = wrap(c->yaw + PI / 2); c->cop = C_BLOCK; c->siren = 1; c->health = 1; say("ROAD BLOCK AHEAD", 1.6f); g.events |= E_COP;
        } else {
            int s = node_from(cars[0].seg, -g.dir, 120); float lat = chance(2) ? 2 : -2; if (!free_place(c, s, lat)) continue;
            put_on_road(c, s, lat, g.dir); float v = fmaxf(cars[0].vf, 15); c->vx = sinf(c->yaw) * v; c->vz = cosf(c->yaw) * v; c->vf = v; c->health = 1; chase(c, 0);
        }
    }
}
static void police(float dt) {
    Car *p = &cars[0]; if (g.calm > 0) g.calm -= dt;
    for (int i = COP; i < NCAR; i++) if (cars[i].on) cop(&cars[i], dt);
    if (g.mode == M_PATROL || p->done || g.state != S_DRIVE) { g.bust = 0; return; }
    if (!g.wanted) { g.heat = fmaxf(0, g.heat - dt * 0.2f); g.bust = 0; return; }
    g.heat = fminf(5, g.heat + dt * 0.03f); static float every; if ((every += dt) > 1.5f) { every = 0; more_police(); }
    float near = 1e9f; int close = 0;
    for (int i = COP; i < NCAR; i++) if (cars[i].on && cars[i].cop == C_CHASE && cars[i].target == 0) { float d = hypotf(cars[i].x - p->x, cars[i].z - p->z); if (d < near) near = d; close += d < 9; }
    g.score += g.mode == M_GETAWAY ? fmaxf(p->vf, 0) * dt * g.heat * 0.25f : 0;
    g.bust = clampf(g.bust + (close && fabsf(p->vf) < 5 ? dt * (0.4f + 0.15f * close) : -dt * 0.7f), 0, 1);
    if (g.bust >= 1) { busted(p); return; }
    g.lost = near > 130 && p->vf > 5 ? g.lost + dt : fmaxf(0, g.lost - 2 * dt);
    if (g.lost > 5) {
        int n = 250 * (int)g.heat; char b[40]; all_leave(); g.calm = g.mode == M_GETAWAY ? 5 : 12; g.heat *= 0.5f; g.events |= E_COIN;
        if (g.mode == M_GETAWAY) { g.score += n; snprintf(b, sizeof b, "YOU LOST THEM  +%d", n); say(b, 2.2f); } else say("YOU LOST THEM", 2);
    }
}

void world_hit(Car *a, Car *b, float speed) {
    for (int k = 0; k < 2; k++) {
        Car *c = k ? b : a, *o = k ? a : b;
        if (c->role == R_CIVIL && speed > 1.5f) { c->hit = fmaxf(c->hit, clampf(speed * 0.35f, 1.2f, 4)); if (o == &cars[0]) g.combo = 0; }
        if (c->role == R_COP) {
            if (c->cop == C_WAIT && o == &cars[0] && speed > 2 && g.mode != M_PATROL && !o->done) chase(c, 0);
            if (speed > 4 && c->cop != C_WRECK) {
                c->health -= (speed - 3) * 0.035f; if (o == &cars[0]) g.heat = fminf(5, g.heat + 0.12f);
                if (c->health <= 0) { leave(c); c->cop = C_WRECK; if (o == &cars[0] && g.mode == M_GETAWAY) { g.score += 300; say("PATROL CAR OUT  +300", 2); } }
            }
        }
        if (g.mode == M_PATROL && o == &cars[0] && c->role == R_RACER && !c->done && speed > 1) c->health -= clampf(speed * 0.035f, 0, 0.45f);
    }
}
static void patrol(float dt) {                           /* the player is the police */
    Car *p = &cars[0]; p->siren = 1; if (g.state != S_DRIVE) return;
    int all = g.ncar - 1; g.left -= dt;
    for (int i = 1; i < g.ncar; i++) {
        Car *c = &cars[i]; if (c->done) continue;
        if (hypotf(c->x - p->x, c->z - p->z) < 14) c->health -= dt * 0.07f;
        if (c->health > 0) continue;
        c->done = 1; c->finish = g.t; g.stopped++; g.score += 500 + fmaxf(g.left, 0) * 5; char b[40]; snprintf(b, sizeof b, "STOPPED %d OF %d", g.stopped, all); say(b, 2.2f); g.events |= E_COIN; g.left += 35;
    }
    if (g.stopped >= all || g.left <= 0) { if (g.left < 0) g.left = 0; g.state = S_FINISH; g.count = 0; p->done = 1; p->finish = g.t; if (g.stopped < all) { g.busted = 1; say("OUT OF TIME", 2.5f); } }
}

void world_start(void) {
    g.wanted = g.busted = g.stopped = g.combo = 0; g.heat = g.bust = g.lost = g.score = 0; g.calm = g.mode == M_GETAWAY ? 0 : 6; g.left = 110 + tracklen * 0.035f;
    for (int i = 0; i < NCAR; i++) cars[i].role = i < CIVIL ? R_RACER : i < COP ? R_CIVIL : R_COP;
    if (g.mode == M_TRIAL || g.attract) return;
    for (int i = 0; i < (g.traffic == 0 ? 0 : g.traffic == 1 ? 3 : NCIVIL); i++) { Car *c = &cars[CIVIL + i]; if (c->s.len <= 0) c->s = (Spec){ 1200, 40, 4, 0.9f, 4.2f, 1.8f }; c->gear = 1; c->health = 1; new_civil(c, 90 + i * 62); }
    if (g.mode == M_GETAWAY || (g.police && g.mode != M_PATROL)) for (int i = COP; i < NCAR; i++) {
        Car *c = &cars[i]; if (c->s.len <= 0) c->s = (Spec){ 1640, 80, 9.2f, 1.1f, 4.7f, 1.9f };
        c->gear = 1; c->skill = 1; park(c, 350 + (i - COP) * (tracklen * 0.6f - 350) / NCOP + chance(150));
    }
    if (g.mode == M_GETAWAY) { Car *c = &cars[COP]; put_on_road(c, node_from(cars[0].seg, -g.dir, 60), 0, g.dir); chase(c, 0); g.message = 0; }
}
void world_tick(float dt) {
    static int turn; turn ^= 1;
    if (g.mode == M_TRIAL || g.attract) return;
    if (turn && g.traffic) for (int i = CIVIL; i < COP; i++) if (cars[i].role == R_CIVIL && cars[i].gear) civil(&cars[i], 2 * dt);
    if (g.mode == M_PATROL) patrol(dt); else if (cars[COP].gear) police(dt);
}
