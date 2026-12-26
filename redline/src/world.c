/* Other people on the road, and the police. The rules are our own: who is seen speeding is chased; who is stopped
   pays with time, who gets away earns points. (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <string.h>
#include "game.h"
#define LIMIT 24.0f                                      /* m/s a patrol car lets pass */
#define SIGHT 75.0f

Heli heli; Spikes spikes[NSPIKES]; Barrel barrels[NBARRELS]; static int turn; static float trap;    /* trap: seconds until the police may lay spikes again */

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

int offender(int i) { return i < g.ncar && (g.party ? g.cops > 0 : g.mode == M_PATROL && i > 0); }
static int duty(void) { return g.mode == M_PATROL || g.cops > 0; }
static int hunter(const Car *c) { return g.party ? c->human && c->role == R_COP : g.mode == M_PATROL && c == &cars[0]; }
static int hot_on(int who) { return !g.party && who == 0; }      /* he has the whole police after him, with heat and all */
static const Car *close_to(const Car *c) {               /* the player next to this car */
    const Car *p = &cars[0]; for (int h = 0; h < g.party; h++) { const Car *q = &cars[g.who[h].car]; if (!h || fabsf(gap_to(q, c)) < fabsf(gap_to(p, c))) p = q; }
    return p;
}
static float heard(float x, float z) { float d = 1e9f; for (int h = 0; h < (g.party ? g.party : 1); h++) { const Car *p = &cars[g.party ? g.who[h].car : 0]; d = fminf(d, hypotf(x - p->x, z - p->z)); } return d; }
static const Car *ahead_one(void) { const Car *p = &cars[0]; for (int i = 1; i < g.ncar && g.party; i++) if (!cars[i].out && (p->out || cars[i].progress > p->progress)) p = &cars[i]; return p; }

/* ------------------------------------------------------------ traffic */
static void new_civil(Car *c, float dist) {              /* DIST metres before the player */
    const Car *p = g.party ? &cars[g.who[(c - cars) % g.party].car] : &cars[0]; int s = node_from(p->seg, g.dir, fminf(dist, tracklen * 0.6f)), with = chance(5) > 1 ? 1 : -1; float room = fmaxf(fminf(node[s].left, node[s].right) - 1.6f, 0);
    c->way = g.dir * with; c->lane = clampf(half_road(s) * 0.45f, 1.7f, 3.6f); float lat = clampf(c->lane * c->way, -room, room);
    int near = 0; for (int h = 0; h < g.party; h++) { const Car *q = &cars[g.who[h].car]; near |= q != p && hypotf(q->x - node[s].p[0], q->z - node[s].p[2]) < 190; }      /* not before the eyes of another one */
    if (near || !free_place(c, s, lat)) { c->on = 0; return; }
    c->on = 1; c->hit = c->near = 0; c->cruise = 12 + chance(8); put_on_road(c, s, lat, c->way); c->vf = c->cruise; c->pitch = c->roll = c->brake = 0;
}
static void civil(Car *c, float dt) {
    const Car *p = g.party ? close_to(c) : &cars[0]; float gap = gap_to(p, c);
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
    if (g.party) return;
    float side = fabsf(p->lat - c->lat) - (p->s.wid + c->s.wid) * 0.5f;
    if (c->near > 0) c->near -= dt;
    else if (fabsf(gap) < 3 && side > 0 && side < 1.5f && fabsf(p->vf - speed_along(c, g.dir)) > 14 && p->vf > 16 && !p->done) {
        c->near = 4; g.combo++;
        if (g.mode == M_GETAWAY) { int n = 40 * (g.combo > 5 ? 5 : g.combo); char b[40]; g.score += n; snprintf(b, sizeof b, "CLOSE  +%d", n); say(b, 1); }
    }
}

/* ------------------------------------------------------------- police */
static void park(Car *c, float dist) {                   /* waits beside the road */
    int s = node_from(ahead_one()->seg, g.dir, fminf(dist, tracklen * 0.7f)); float room = fmaxf(node[s].right - 1.6f, 0), lat = fminf(half_road(s) + 0.6f, room);
    if (g.dir < 0) lat = -fminf(half_road(s) + 0.6f, fmaxf(node[s].left - 1.6f, 0));
    c->on = 1; c->cop = C_WAIT; c->siren = 0; c->health = 1; c->warm = 0; c->hit = 0; c->way = g.dir; put_on_road(c, s, lat, g.dir); c->brake = 0;
}
static void chase(Car *c, int who) { c->cop = C_CHASE; c->target = who; c->siren = 1; c->warm = 0; c->stuck = 0; if (g.party || (who == 0 && !g.wanted)) tell(&cars[who], "POLICE BEHIND YOU", 1.6f); if (hot_on(who)) { if (g.heat < 1) g.heat = 1; g.lost = 0; if (!g.wanted) g.events |= E_COP; g.wanted++; } }
static void leave(Car *c) { if (c->cop == C_CHASE && hot_on(c->target) && g.wanted) g.wanted--; c->cop = C_LEAVE; c->siren = 0; c->warm = 0; }
static void heli_leave(void);
static void all_leave(void) { heli_leave(); for (int i = COP; i < NCAR; i++) if (cars[i].on && cars[i].cop != C_WAIT && cars[i].cop != C_WRECK) leave(&cars[i]); g.wanted = 0; g.bust = 0; g.lost = 0; }

static void heli_leave(void) { if (heli.on == H_HERE) { heli.on = H_LEAVES; heli.t = 0; heli.lit = 0; } }
void busted(Car *c) {
    int me = c == &cars[0] && !g.party; c->tickets++; c->hold = me ? 5 : 4; char b[40];
    if (me) {
        all_leave(); g.calm = 14; g.heat = 0; g.events |= E_OUT;
        if (g.mode == M_GETAWAY) { g.busted = 1; c->done = 0; g.state = S_FINISH; g.count = 0; say("CAUGHT", 3); }
        else if (c->tickets >= 3) { c->out = c->lap > 1 ? c->lap : 1; g.busted = 1; g.state = S_FINISH; g.count = 0; say("LICENCE GONE", 3); }
        else { snprintf(b, sizeof b, "TICKET %d OF 3", c->tickets); say(b, 3); }
    } else if (g.party && c->human) { snprintf(b, sizeof b, "TICKET %d", c->tickets); tell(c, b, 3); g.events |= E_OUT; }
}
static void cop_chase(Car *c, float dt) {
    Car *t = &cars[c->target]; float gap = gap_to(c, t), d = hypotf(t->x - c->x, t->z - c->z), far = fabsf(gap);
    int way = far > 5 ? (gap > 0 ? g.dir : -g.dir) : speed_along(t, g.dir) >= 0 ? g.dir : -g.dir; c->way = way;
    if (!t->on || t->done || t->out) { leave(c); return; }
    float hot = hot_on(c->target) ? g.heat : 2, pace = 1 + clampf((far - 25) * 0.004f, 0, 0.22f), own = c->s.top, may = fast[c->seg] * sqrtf(c->s.grip) * (0.94f + hot * 0.022f) * pace;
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
    if (hot_on(c->target)) return;
    c->warm += d < 15 ? dt : -dt * 0.3f;                 /* rivals are stopped too */
    if (c->warm > 6 && t->hold <= 0) { busted(t); leave(c); }
    else if (c->warm < -9) leave(c);
}
static void cop(Car *c, float dt) {
    const Car *p = g.party ? close_to(c) : &cars[0]; float gap = gap_to(p, c);
    switch (c->cop) {
    case C_WAIT:
        if (gap < -160) { park(c, 420 + chance(500)); break; }
        for (int i = 0; i < g.ncar && g.calm <= 0 && g.mode != M_PATROL; i++) {
            const Car *o = &cars[i]; if (!o->on || o->done || o->hold > 0 || o->vf < LIMIT || fabsf(o->x - c->x) + fabsf(o->z - c->z) > SIGHT) continue;
            int busy = 0; for (int k = COP; k < NCAR; k++) busy += cars[k].on && cars[k].cop == C_CHASE && (g.party ? cars[k].target == i : !cars[k].target == !i);
            if (busy >= (i || g.party ? 1 : 1 + (int)(g.heat / 1.7f)) || (i && chance(40))) continue;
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
/* ------------------------------------------------------------- spikes */
static Spikes *lay_at(int k, float lat, float half, int seen) {      /* SEEN: of a hundred drivers so many notice it in time */
    Spikes *s = &spikes[0]; for (int i = 0; i < NSPIKES; i++) { if (!spikes[i].on) { s = &spikes[i]; break; } if (spikes[i].age > s->age) s = &spikes[i]; }
    const NodeRec *n = &node[k]; int q = k, r; float l, a;
    memset(s, 0, sizeof *s); s->on = 1; s->dx = dirx[k]; s->dz = dirz[k]; s->half = half; s->lat = lat; s->x = n->p[0] + dirz[k] * lat; s->z = n->p[2] - dirx[k] * lat;
    s->y = ground_at(s->x, s->z, &q, &l, &a, &r, NULL); s->along = a; for (int i = 0; i < NRACER; i++) s->sees |= (uint32_t)(chance(100) < seen) << i;
    return s;
}
static void lay(const Car *p, float dist, float lat, float half, int seen) { lay_at(node_from(p->seg, dist > 0 ? g.dir : -g.dir, fabsf(dist)), lat, half, seen); }
static void across_road(const Car *p, float dist, int seen) {      /* leaves a gap at one side */
    int k = node_from(p->seg, g.dir, dist); float w = fminf(half_road(k), fminf(node[k].left, node[k].right) - 1), side = chance(2) ? 1 : -1, gap = 3.6f, half = fmaxf((2 * w + 0.6f - gap) * 0.5f, 1.4f);
    lay(p, dist, side * (w + 0.6f - half), half, seen);
}
static void hurt(Car *c, float k) { if (!c->done && c->safe <= 0) c->health -= k; }
static void run_over(float dt) {
    for (int i = 0; i < NSPIKES; i++) {
        Spikes *s = &spikes[i]; if (!s->on) continue;
        s->age += dt; if (s->fall > 0) { s->vy += 14 * dt; s->fall = fmaxf(0, s->fall - s->vy * dt); if (s->fall <= 0 && heard(s->x, s->z) < 90) g.events |= E_THUD; }
        float past = (cars[0].along - s->along) * g.dir; if (past < -tracklen / 2) past += tracklen; if (past > tracklen / 2) past -= tracklen;
        if (s->age > 70 || (past > 90 && !duty())) { s->on = 0; continue; }
        if (s->fall > 0) continue;
        for (int k = 0; k < NCAR; k++) {
            Car *c = &cars[k]; if (!c->on || c->role == R_COP || !c->ground || s->hit >> k & 1 || (g.mode == M_PATROL && k == 0)) continue;     /* the police drives on tyres that bear it */
            float x = c->x - s->x, z = c->z - s->z, f = x * s->dx + z * s->dz; if (fabsf(f) > c->s.len * 0.5f || fabsf(x * s->dz - z * s->dx) > s->half + c->s.wid * 0.4f || fabsf(c->y - s->y) > 1) continue;
            s->hit |= 1u << k;
            if (c->role == R_CIVIL) { c->hit = fmaxf(c->hit, 3); continue; }
            c->flat = 9; tell(c, "TYRES GONE", 1.8f); if (k == 0 && !g.party) { g.events |= E_FLAT; g.combo = 0; continue; }
            if (heard(c->x, c->z) < 120) g.events |= E_FLAT;
            if (g.party && offender(k)) hurt(c, 0.25f); else if (g.mode == M_PATROL && !c->done) { c->health -= 0.25f; g.score += 150; say("SPIKES HIT  +150", 1.8f); }
        }
    }
}
/* ----------------------------------------------------------- barrels */
static int blocked(void);
static void blow_up(Barrel *b) {
    b->on = B_BURNS; b->age = 0; float d0 = heard(b->x, b->z); if (d0 < 220) g.events |= E_BOOM;
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; if (!c->on) continue;
        float x = c->x - b->x, z = c->z - b->z, d = hypotf(x, z), k = 1 - d / BLAST; if (k <= 0 || fabsf(c->y - b->y) > 6) continue;
        if (d < 0.5f) { x = cosf(c->yaw); z = -sinf(c->yaw); d = 1; }
        k = fminf(1, k * 1.4f); c->vx = c->vx * (1 - 0.3f * k) + x / d * 5 * k; c->vz = c->vz * (1 - 0.3f * k) + z / d * 5 * k; c->vy = fmaxf(c->vy, 0) + 5.5f * k; c->ground = 0;
        c->turn += (x * cosf(c->yaw) - z * sinf(c->yaw) > 0 ? 1 : -1) * 1.5f * k; c->bump = fmaxf(c->bump, 6 * k);
        if (c->role == R_CIVIL) c->hit = fmaxf(c->hit, 4);
        if (i == 0) g.combo = 0;
        if (g.party) { if (offender(i) && k > 0.4f) hurt(c, 0.3f); } else if (g.mode == M_PATROL && i && c->role == R_RACER && !c->done && k > 0.4f) { c->health -= 0.3f; g.score += 200; say("BARREL HIT  +200", 1.8f); }
    }
}
static void roll(float dt) {
    for (int i = 0; i < NBARRELS; i++) {
        Barrel *b = &barrels[i]; if (!b->on) continue;
        b->age += dt; if (b->on == B_BURNS) { if (b->age > 2.5f) b->on = B_NONE; continue; }
        b->vy -= 14 * dt; b->x += b->vx * dt; b->y += b->vy * dt; b->z += b->vz * dt; float a; int r; b->floor = ground_at(b->x, b->z, &b->seg, &b->lat, &a, &r, NULL); b->along = a;
        const NodeRec *n = &node[b->seg]; float side = b->vx * dirz[b->seg] - b->vz * dirx[b->seg]; if ((b->lat > n->right - 0.7f && side > 0) || (b->lat < 0.7f - n->left && side < 0)) { b->vx -= 1.5f * side * dirz[b->seg]; b->vz += 1.5f * side * dirx[b->seg]; }
        if (b->y <= b->floor + 0.42f) {
            if (b->on == B_FALLS && heard(b->x, b->z) < 120) g.events |= E_THUD;
            b->on = B_ROLLS; b->y = b->floor + 0.42f; b->vy = b->vy < -3 ? -b->vy * 0.35f : 0;
        }
        float v = hypotf(b->vx, b->vz), w = fmaxf(0, v - (b->on == B_ROLLS ? 2.2f : 0) * dt); if (v > 0.01f) { b->vx *= w / v; b->vz *= w / v; } b->spin = wrap(b->spin + w * dt / 0.42f);
        int gone = b->age > 13;
        for (int k = 0; k < NCAR && !gone; k++) {
            const Car *c = &cars[k]; if (!c->on || b->y - c->y > 1.6f || b->y < c->y - 1) continue;
            float x = b->x - c->x, z = b->z - c->z, s = sinf(c->yaw), o = cosf(c->yaw); gone = fabsf(x * s + z * o) < c->s.len * 0.5f + 0.45f && fabsf(x * o - z * s) < c->s.wid * 0.5f + 0.5f;
        }
        if (gone) blow_up(b);
    }
}
/* -------------------------------------------------------- helicopter */
/* onto the line the car is on; more than one of them would be unfair */
static void drop(const Car *t) {
    float a, l; int r, k = t->seg; k = node_from(k, g.dir, heli.before); ground_at(heli.x, heli.z, &k, &l, &a, &r, NULL); float w = fmaxf(half_road(k) - 1.8f, 0.5f), lat = clampf(t->lat + (chance(21) - 10) * 0.12f, -w, w);
    int seen = duty() ? 35 : 65;
    if (heli.load == 1) { Spikes *s = lay_at(k, lat, 1.7f, seen); s->fall = fmaxf(heli.y - s->y - 1, 1); if (g.mode != M_PATROL) tell(t, "SPIKES FROM ABOVE", 1.6f); }
    else {
        Barrel *b = &barrels[0]; for (int i = 1; i < NBARRELS; i++) if (!barrels[i].on || (b->on && barrels[i].age > b->age)) b = &barrels[i];
        memset(b, 0, sizeof *b); b->on = B_FALLS; b->seg = k; b->x = node[k].p[0] + dirz[k] * lat; b->z = node[k].p[2] - dirx[k] * lat; b->y = heli.y - 1.2f; b->floor = b->y; b->lat = lat; b->along = start_of[k];
        float v = fmaxf(t->vf, 0) * 0.35f; b->vx = dirx[k] * g.dir * v; b->vz = dirz[k] * g.dir * v; b->yaw = atan2f(b->vx, b->vz); for (int i = 0; i < NCAR; i++) if (i < COP + NPATROL || cars[i].on) b->sees |= (uint32_t)(chance(100) < (cars[i].role == R_COP ? 90 : seen)) << i;
        if (g.mode != M_PATROL) tell(t, "LOOK OUT: BARREL", 1.6f);
    }
    heli.load = 0; heli.drop = (duty() ? 6 : 10) + chance(6);
}
static void heli_come(int target, float seconds) {
    const Car *t = &cars[target]; heli.on = H_HERE; heli.target = target; heli.left = seconds; heli.t = 0; heli.lit = 0; heli.load = 0; heli.drop = 8 + chance(4); heli.before = 36;
    float dx = dirx[t->seg] * g.dir, dz = dirz[t->seg] * g.dir; heli.x = t->x - dx * 150 + dz * 60; heli.y = t->y + 55; heli.z = t->z - dz * 150 - dx * 60; heli.vx = dx * 45; heli.vz = dz * 45; heli.vy = 0; heli.yaw = atan2f(dx, dz);
    heli.lx = t->x - dx * 40; heli.ly = t->y; heli.lz = t->z - dz * 40;
}
static void fly(float dt) {
    if (heli.rest > 0) heli.rest -= dt;
    if (!heli.on) return;
    heli.t += dt; heli.spin += 34 * dt; if (heli.spin > 2 * PI) heli.spin -= 2 * PI;
    const Car *t = &cars[heli.target]; float wx, wy, wz, ox = heli.vx, oz = heli.vz;
    if (heli.on == H_HERE) {
        heli.left -= dt; /* before the car, or nobody would see it; far before it when it is about to drop something */
        heli.drop -= dt; if (heli.drop < -8) { heli.load = 0; heli.drop = 6; }
        if (heli.drop <= 0 && !heli.load && g.state == S_DRIVE && t->vf > 14 && heli.left > 6 && tracklen > 500 && !blocked()) heli.load = turn++ % 3 == 1 ? 2 : 1;
        float far = heli.load ? 48 + t->vf * 1.1f : 36 + sinf(heli.t * 0.3f) * 6, side = sinf(heli.t * 0.45f) * (heli.load ? 3 : 8); heli.before += (far - heli.before) * fminf(1, 1.6f * dt); int k = node_from(t->seg, g.dir, heli.before);
        if (heli.load && hypotf(heli.x - t->x, heli.z - t->z) > far - 14 && hypotf(node[k].p[0] - heli.x, node[k].p[2] - heli.z) < 22) drop(t);
        float ex = node[k].p[0] + dirz[k] * side - heli.x, ez = node[k].p[2] - dirx[k] * side - heli.z, ey = fmaxf(node[k].p[1], t->y) + 12.5f + sinf(heli.t * 0.8f) + clampf(hypotf(ex, ez) * 0.4f - 25, 0, 45) - heli.y;
        wx = t->vx + ex * 1.1f; wy = ey * 1.2f; wz = t->vz + ez * 1.1f;
        /* its light is always a little behind */
        float lx = t->x + sinf(heli.t * 1.3f) * 1.6f - heli.lx, lz = t->z + cosf(heli.t * 1.7f) * 1.6f - heli.lz, vx = t->vx * 0.9f + lx * 1.7f, vz = t->vz * 0.9f + lz * 1.7f, v = hypotf(vx, vz), most = 70;
        if (v > most) { vx *= most / v; vz *= most / v; }
        heli.lx += vx * dt; heli.lz += vz * dt; heli.ly += (t->y - heli.ly) * fminf(1, 6 * dt); heli.lit = hypotf(t->x - heli.lx, t->z - heli.lz) < 5.5f;
        if (heli.left <= 0) { heli_leave(); if (g.state == S_DRIVE) say("HELICOPTER TURNS BACK", 2); }
    } else {
        wx = sinf(heli.yaw) * 50; wz = cosf(heli.yaw) * 50; wy = 9;
        if (heli.t > 9) { heli.on = H_AWAY; heli.rest = 45 + chance(30); return; }
    }
    float v = hypotf(wx, wz); if (v > 78) { wx *= 78 / v; wz *= 78 / v; }
    float k = fminf(1, 1.8f * dt); heli.vx += (wx - heli.vx) * k; heli.vy += (clampf(wy, -14, 14) - heli.vy) * k; heli.vz += (wz - heli.vz) * k; heli.x += heli.vx * dt; heli.y += heli.vy * dt; heli.z += heli.vz * dt;
    int s = t->seg; if (hypotf(heli.x - t->x, heli.z - t->z) < 70) { float l, a; int r; s = node_from(s, g.dir, 30); float low = ground_at(heli.x, heli.z, &s, &l, &a, &r, NULL) + 7; if (heli.y < low) { heli.y = low; heli.vy = fmaxf(heli.vy, 0); } }
    /* the nose down when it is fast, over when it turns */
    float want = heli.on == H_HERE && hypotf(heli.vx, heli.vz) > 6 ? atan2f(heli.vx, heli.vz) + 0.5f * sinf(heli.t * 0.35f) : heli.yaw, turn = clampf(wrap(want - heli.yaw) * 2, -1.4f, 1.4f), fx = sinf(heli.yaw), fz = cosf(heli.yaw);
    float push = dt > 0 ? ((heli.vx - ox) * fx + (heli.vz - oz) * fz) / dt : 0, slide = dt > 0 ? ((heli.vx - ox) * fz - (heli.vz - oz) * fx) / dt : 0; heli.yaw = wrap(heli.yaw + turn * dt); k = fminf(1, 3 * dt);
    heli.pitch += (clampf(-0.05f - (heli.vx * fx + heli.vz * fz) * 0.0025f - push * 0.02f, -0.35f, 0.25f) - heli.pitch) * k; heli.roll += (clampf(-turn * 0.22f - slide * 0.02f, -0.4f, 0.4f) - heli.roll) * k;
}
static const Car *speeder(const Car *p) {                /* the nearest one that is still driving */
    const Car *o = NULL; for (int i = 0; i < g.ncar; i++) if (offender(i) && !cars[i].done && !cars[i].out && (!o || fabsf(gap_to(p, &cars[i])) < fabsf(gap_to(p, o)))) o = &cars[i];
    return o;
}
void order_spikes(const Car *p) {                        /* behind the own car if somebody follows, else colleagues lay them before the next one */
    const Car *o = speeder(p); if (!o || heli.strips <= 0) return;
    float d = gap_to(p, o); heli.strips--; g.events |= E_COP;
    if (d < 0 && d > -160) lay(p, -(p->s.len * 0.5f + 1.5f), p->lat, 2.6f, 25);
    else across_road(p, fminf(fmaxf(d, 0) + 130 + fmaxf(o->vf, 0) * 1.5f, tracklen * 0.8f), 30);
    tell(p, "SPIKES ARE OUT", 1.4f);
}
void order_heli(const Car *p) { const Car *o = speeder(p); if (!o || heli.calls <= 0 || heli.on) return; heli.calls--; heli_come((int)(o - cars), 45); g.events |= E_COP; tell(p, "HELICOPTER IS COMING", 1.6f); if (g.party) tell(o, "HELICOPTER ABOVE YOU", 2); }

static int blocked(void) {                               /* one thing in the way is enough */
    int n = 0; for (int i = 0; i < NSPIKES; i++) n |= spikes[i].on && !duty();
    for (int i = 0; i < NBARRELS; i++) n |= barrels[i].on;
    return n;
}
static void more_police(void) {                          /* when it gets hot: from behind, or across the road */
    int need = 1 + (int)(g.heat / 1.7f), busy = 0; if (need > NPATROL) need = NPATROL;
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
    if (heli.on == H_HERE && heli.lit) g.heat = fminf(5, g.heat + dt * 0.02f);
    const float hot = g.heat + (g.mode == M_GETAWAY ? 0.6f : 0);
    if (hot >= 2.4f && !heli.on && heli.rest <= 0) { heli_come(0, 40 + chance(15)); say("HELICOPTER ABOVE YOU", 2); g.events |= E_COP; }
    if ((trap -= dt) <= 0) {
        trap = 1; int free = hot >= 2 && tracklen > 700 && p->vf > 12 && p->hold <= 0; for (int i = COP; i < NCAR; i++) free &= !(cars[i].on && cars[i].cop == C_BLOCK); free &= !blocked() && !(heli.on && heli.load);
        if (free) { across_road(p, 230 + p->vf * 1.2f, 66); trap = 24 - g.heat * 2 + chance(16); say("SPIKES AHEAD", 1.8f); g.events |= E_COP; }
    }
    float near = 1e9f; int close = 0;
    for (int i = COP; i < NCAR; i++) if (cars[i].on && cars[i].cop == C_CHASE && cars[i].target == 0) { float d = hypotf(cars[i].x - p->x, cars[i].z - p->z); if (d < near) near = d; close += d < 9; }
    g.score += g.mode == M_GETAWAY ? fmaxf(p->vf, 0) * dt * g.heat * 0.25f : 0;
    g.bust = clampf(g.bust + (close && fabsf(p->vf) < 5 ? dt * (0.4f + 0.15f * close) : -dt * 0.7f), 0, 1);
    if (g.bust >= 1) { busted(p); return; }
    g.lost = near > 130 && p->vf > 5 && !(heli.on == H_HERE && heli.lit) ? g.lost + dt : fmaxf(0, g.lost - 2 * dt);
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
            if (c->cop == C_WAIT && !c->human && o - cars < (g.party ? g.ncar : 1) && speed > 2 && g.mode != M_PATROL && !o->done) chase(c, (int)(o - cars));
            if (speed > 4 && c->cop != C_WRECK && !c->human) {
                c->health -= (speed - 3) * 0.035f; if (o == &cars[0]) g.heat = fminf(5, g.heat + 0.12f);
                if (c->health <= 0) { leave(c); c->cop = C_WRECK; if (o == &cars[0] && g.mode == M_GETAWAY) { g.score += 300; say("PATROL CAR OUT  +300", 2); } }
            }
        }
        if (g.party) { if (hunter(o) && offender((int)(c - cars)) && speed > 1) hurt(c, clampf(speed * 0.03f, 0, 0.35f)); }
        else if (g.mode == M_PATROL && o == &cars[0] && c->role == R_RACER && !c->done && speed > 1) c->health -= clampf(speed * 0.035f, 0, 0.45f);
    }
}
static void patrol(float dt) {                           /* the player is the police */
    Car *p = &cars[0]; p->siren = 1; if (g.state != S_DRIVE) return;
    int all = g.ncar - 1; g.left -= dt;
    for (int i = 1; i < g.ncar; i++) {
        Car *c = &cars[i]; if (c->done) continue;
        if (hypotf(c->x - p->x, c->z - p->z) < 14) c->health -= dt * 0.07f;
        if (heli.on == H_HERE && heli.lit && heli.target == i) c->health -= dt * 0.012f;
        if (c->health > 0) continue;
        c->done = 1; c->finish = g.t; g.stopped++; g.score += 500 + fmaxf(g.left, 0) * 5; char b[40]; snprintf(b, sizeof b, "STOPPED %d OF %d", g.stopped, all); say(b, 2.2f); g.events |= E_COIN; g.left += 35;
    }
    if (heli.on == H_HERE && cars[heli.target].done) { const Car *o = speeder(p); if (!o) heli_leave(); else if (hypotf(o->x - heli.x, o->z - heli.z) > 400) heli_come((int)(o - cars), heli.left); else { heli.target = (int)(o - cars); heli.t = 0; } }
    if (g.stopped >= all || g.left <= 0) { heli_leave(); if (g.left < 0) g.left = 0; g.state = S_FINISH; g.count = 0; p->done = 1; p->finish = g.t; if (g.stopped < all) { g.busted = 1; say("OUT OF TIME", 2.5f); } }
}

/* several players: some race, some are the police perhaps. The police wins with enough arrests before a racer is through */
static void the_end(int police) { heli_leave(); g.busted = police; g.state = S_FINISH; g.count = 0; g.events |= E_LAP; }
static void arrest(Car *c) {
    Human *w = NULL; float near = 1e9f; char b[40]; for (int h = 0; h < g.party; h++) if (g.who[h].role == R_COP) { const Car *p = &cars[g.who[h].car]; float d = hypotf(p->x - c->x, p->z - c->z); if (d < near) { near = d; w = &g.who[h]; } }
    c->tickets++; c->hold = 5; c->safe = 13; c->health = 1; g.arrests++; if (w) w->arrests++;
    snprintf(b, sizeof b, "ARREST %d OF %d", g.arrests, g.quota); for (int h = 0; h < g.party; h++) if (g.who[h].role == R_COP) put_text(&g.who[h], b, 2.2f);
    tell(c, "ARRESTED", 2.5f); g.events |= E_COIN;
}
static void party(float dt) {
    if (g.calm > 0) g.calm -= dt;
    for (int i = COP; i < NCAR; i++) if (cars[i].on && !cars[i].human && cars[i].gear) cop(&cars[i], dt);
    if (g.state != S_DRIVE) return;
    int driving = 0, racers = 0, through = 0;
    for (int i = 0; i < g.ncar; i++) {
        Car *c = &cars[i]; if (c->human) { racers++; driving += !c->done && !c->out; through += c->done; }
        if (!g.cops || g.left > 0 || c->done || c->out) continue;      /* once somebody is through it is decided */
        if (c->safe > 0) { c->safe -= dt; continue; }
        int by = 0; float near = 1e9f; for (int h = 0; h < g.party; h++) if (g.who[h].role == R_COP) { float d = hypotf(cars[g.who[h].car].x - c->x, cars[g.who[h].car].z - c->z); by += d < 12; near = fminf(near, d); }
        hurt(c, dt * 0.04f * (by > 2 ? 2 : by) + (heli.on == H_HERE && heli.lit && heli.target == i ? dt * 0.012f : 0));
        if (near > 70) c->health = fminf(1, c->health + dt * 0.012f);
        if (c->health <= 0) arrest(c);
    }
    if (!racers) for (int i = 0; i < g.ncar; i++) through += cars[i].done;
    for (int h = 0; h < g.party; h++) if (g.who[h].role == R_COP) {      /* who has lost them all gets the car of a colleague */
        Human *w = &g.who[h]; Car *p = &cars[w->car]; const Car *o = speeder(p); float d = o ? hypotf(o->x - p->x, o->z - p->z) : 0; p->siren = d < 260; w->far = d > 320 ? w->far + dt : 0;
        if (w->far < 5 || !o) continue;
        o = ahead_one(); int s = node_from(o->seg, -g.dir, 110); if (!free_place(p, s, 2)) continue;
        float v = fmaxf(o->vf, 12) * 0.95f; put_on_road(p, s, clampf(2, -fmaxf(node[s].left - 1.5f, 0), fmaxf(node[s].right - 1.5f, 0)), g.dir); p->vx = sinf(p->yaw) * v; p->vz = cosf(p->yaw) * v; p->vf = v; w->far = 0; w->camyaw = p->yaw; put_text(w, "ANOTHER PATROL CAR", 2);
    }
    if (heli.on == H_HERE && (cars[heli.target].done || cars[heli.target].out)) { const Car *o = speeder(&cars[heli.target]); if (o) { float left = heli.left; heli_come((int)(o - cars), left); } else heli_leave(); }
    if (g.cops && g.arrests >= g.quota && !through) { the_end(1); return; }
    if (g.mode != M_KNOCKOUT && through) {               /* the others have a minute */
        if (g.left <= 0) g.left = 60;
        g.left -= dt; if (!driving || g.left <= 0) the_end(0);
    }
}

void world_start(void) {
    memset(&heli, 0, sizeof heli); memset(spikes, 0, sizeof spikes); memset(barrels, 0, sizeof barrels); turn = chance(2); trap = 8; heli.calls = 1; heli.strips = 4;
    g.wanted = g.busted = g.stopped = g.combo = 0; g.heat = g.bust = g.lost = g.score = 0; g.calm = g.mode == M_GETAWAY ? 0 : 6; g.left = g.party ? 0 : 110 + tracklen * 0.035f; if (g.cops) { heli.strips = 2 + 2 * g.cops; heli.calls = 2; }
    for (int i = 0; i < NCAR; i++) cars[i].role = i < CIVIL ? R_RACER : i < COP ? R_CIVIL : R_COP;
    if (g.mode == M_TRIAL || g.attract) return;
    for (int i = 0; i < (g.traffic == 0 ? 0 : g.traffic == 1 ? 3 : NCIVIL); i++) { Car *c = &cars[CIVIL + i]; if (c->s.len <= 0) c->s = (Spec){ 1200, 40, 4, 0.9f, 4.2f, 1.8f }; c->gear = 1; c->health = 1; new_civil(c, 90 + i * 62); }
    if (g.mode == M_GETAWAY || (g.police && g.mode != M_PATROL && !g.cops)) for (int i = COP; i < COP + NPATROL; i++) {
        Car *c = &cars[i]; if (c->s.len <= 0) c->s = (Spec){ 1640, 80, 9.2f, 1.1f, 4.7f, 1.9f };
        c->gear = 1; c->skill = 1; park(c, 350 + (i - COP) * (tracklen * 0.6f - 350) / NPATROL + chance(150));
    }
    if (g.mode == M_GETAWAY) { Car *c = &cars[COP]; put_on_road(c, node_from(cars[0].seg, -g.dir, 60), 0, g.dir); chase(c, 0); g.message = 0; }
}
void world_tick(float dt) {
    static int turn; turn ^= 1;
    if (g.mode == M_TRIAL || g.attract) return;
    if (turn && g.traffic) for (int i = CIVIL; i < COP; i++) if (cars[i].role == R_CIVIL && cars[i].gear) civil(&cars[i], 2 * dt);
    if (g.party) party(dt); else if (g.mode == M_PATROL) patrol(dt); else if (cars[COP].gear) police(dt); else return;
    if (g.state != S_DRIVE && g.state != S_GRID) heli_leave();
    run_over(dt); fly(dt); roll(dt);
}
