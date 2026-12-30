/* The beginning: nine to five in an open-plan office, enough of it, down in the lift, and a car park with
   other people's cars. Only the action; intro_draw.h draws it. The set stands in a world of its own:
   the office around x = 0, the lift at 40, the car park around 100. */
#include <string.h>
#include "game.h"

Intro intro;
static const float length[NSCENE] = { 5.5f, 5, 3.4f, 4.6f, 7, 5, 5, 0, 2.7f, 4 };
static int once(float at, float dt) { return intro.t >= at && intro.t - dt < at; }

static void cam(float x, float y, float z, float lx, float ly, float lz, float fov) {
    g.cam[0] = x; g.cam[1] = y; g.cam[2] = z; g.look[0] = lx; g.look[1] = ly; g.look[2] = lz; g.fov = fov;
}
static void papers(float x, float y, float z, int n) {
    for (int i = 0; i < n; i++) part(P_SHARD, x, y, z, (frnd() - 0.5f) * 5, 2 + frnd() * 4, (frnd() - 0.5f) * 5, 1.6f, 0.12f, 0xfffffff0);
}
static void enter(int scene) {
    Intro *q = &intro;
    q->scene = scene; q->t = 0; q->hidden = 0; q->pose = MP_STAND;
    switch (scene) {
    case IN_HALL: case IN_DESK: case IN_ENOUGH: q->x = 0; q->z = 0; q->yaw = 0; q->pose = MP_BORED; break;
    case IN_LEAVE: q->x = 0; q->z = -1.8f; q->yaw = PI / 2; break;
    case IN_LIFT: q->x = 40.5f; q->z = 0.2f; q->yaw = PI; break;
    case IN_WRECK: q->x = LOTX - 11.4f; q->z = 1.6f; q->yaw = -0.45f; break;
    case IN_CARS: q->yaw = 0.6f; break;
    case IN_PICK: q->x = lotcar_x(q->pick) + 1.7f; q->z = 2.6f; q->yaw = -0.4f; q->camx = lotcar_x(q->pick); break;
    case IN_STEAL: q->yaw = -PI / 2; q->carz = 0; q->carv = 0; break;
    }
}
void intro_start(int scene, int menu) {
    memset(&intro, 0, sizeof intro); memset(parts, 0, sizeof parts);
    g.state = S_INTRO; g.msgt = g.subt = 0; g.shake = 0;
    intro.menu = menu; intro.pick = cars[0].model & 3;
    enter(scene);
}
static void walk(float x, float z, float v, float dt) {         /* towards a place, and stands there */
    Intro *q = &intro; float dx = x - q->x, dz = z - q->z, d = hypotf(dx, dz), s = v * dt;
    if (d <= s) { q->x = x; q->z = z; if (q->pose < 6) q->pose = MP_STAND; return; }
    q->x += dx / d * s; q->z += dz / d * s; q->phase += s * 2.4f; q->pose = (int)q->phase % 6;
    q->yaw = wrap(q->yaw + wrap(atan2f(dx, dz) - q->yaw) * fminf(1, 12 * dt));
}
/* the colours of the cars; the player's own keeps its paint */
uint32_t lotcar_color(int k) {
    static const uint8_t own[4] = { 0, 3, 4, 6 };
    return k == (cars[0].model & 3) ? cars[0].color : paints[own[k & 3]];
}
static void leave(void) {
    int menu = intro.menu;
    memset(parts, 0, sizeof parts); g.slow = 1; g.camyaw = cars[0].yaw; g.fov = 1.1f;
    if (menu) { game_title(); return; }
    g.autopilot = 0; g.events |= E_GO;
    if (cars[0].wreck > 0) game_title(), g.autopilot = 0;
    game_start(G_FREE);
}
static void take(void) {
    static const uint8_t own[4] = { 0, 3, 4, 6 };
    if (intro.pick != (cars[0].model & 3)) { g.paint = own[intro.pick]; g.stripe = 0; }
    cars[0].model = intro.pick; cars[0].color = paints[g.paint]; cars[0].stripe = stripes[g.stripe];
    g.seen = 1; g.dirty = 1;
}
void intro_frame(const Input *in, float dt) {
    Intro *q = &intro; float t, cx = lotcar_x(q->pick);
    if (dt > 0.1f) dt = 0.1f;
    q->clock += dt; t = q->t += dt;                /* a clock of its own: the drawbridges of the city wait like its cars */
    for (int i = 0; i < NPART; i++) {
        Part *p = &parts[i];
        if (!p->kind) continue;
        if ((p->life -= dt) <= 0) { p->kind = P_NONE; continue; }
        if (p->kind == P_SMOKE) p->size += (q->scene == IN_WRECK || q->scene == IN_CARS ? 0.35f : 1.2f) * dt;
        else { p->vy -= (q->scene < IN_LIFT ? 3.5f : 12) * dt; if (p->y < 0.05f) { p->y = 0.05f; p->vx = p->vz = 0; p->vy = 0; } }
        p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt;
    }
    switch (q->scene) {
    case IN_HALL:
        cam(-9.6f + t * 0.9f, 2.65f - t * 0.05f, -5.6f + t * 0.25f, 1 - t * 0.1f, 0.5f, 2.2f - t * 0.2f, 1.05f);
        q->pose = (int)(t * 0.8f) & 1 ? MP_TYPE : MP_BORED;
        break;
    case IN_DESK:
        cam(-0.52f + t * 0.03f, 1.36f, 1.2f - t * 0.02f, 0.03f, 1.0f, 0.15f, 1.05f);
        if (once(1.6f, dt)) g.events |= E_DING;
        q->pose = t > 0.6f && t < 1.5f && ((int)(t * 6) & 1) ? MP_TYPE : t > 1.8f && t < 2.6f ? MP_SIT : MP_BORED;
        break;
    case IN_ENOUGH:
        cam(1.7f, 2.0f, 2.7f, 0, 1.3f, 0, 1.0f + 0.25f * clampf((0.9f - t) * 4, 0, 1));
        q->pose = t < 0.7f ? MP_SIT : t < 2.5f ? MP_RAGE : MP_STAND; q->z = t < 0.7f ? 0 : -0.2f;
        if (once(0.7f, dt)) { g.events |= E_HIT; g.shake = 0.5f; papers(0, 1.4f, 0.6f, 26); }
        if (once(1.3f, dt)) papers(-0.7f, 1.2f, 0.7f, 14);
        break;
    case IN_LEAVE:
        walk(9.6f, -1.8f, 1.7f, dt); cam(fminf(q->x + 3.1f, 10.4f), 1.62f, -2.2f, q->x, 1.12f, -1.6f, 0.95f);
        break;
    case IN_LIFT:
        cam(40, 1.5f, -2.75f, 40, 1.2f, 0, 0.8f); q->door = clampf(fminf(t / 0.7f, (7 - t) / 0.7f), 0, 1);
        if (once(6.2f, dt)) g.events |= E_DING;
        break;
    case IN_WRECK: {
        float jx = lotcar_x(-2);
        cam(jx + 3.4f - t * 0.1f, 1.75f, -1.9f + t * 0.06f, jx + 0.3f, 0.85f, 4.5f, 1.0f);
        if (((int)(t * 6)) != ((int)((t - dt) * 6))) part(P_SMOKE, jx + (frnd() - 0.5f) * 0.6f, 0.95f, 4.6f, 0.3f, 1.1f, -0.2f, 1.5f, 0.16f, 0xffb0a8b8);
        if (once(2.2f, dt)) { g.events |= E_HIT; for (int i = 0; i < 8; i++) part(P_SHARD, jx - 0.6f, 0.4f, 3.7f, (frnd() - 0.5f) * 4, 1 + frnd() * 2, -frnd() * 3, 1.5f, 0.12f, 0xff907060); }
        if (t > 2.8f) q->pose = MP_RAGE;
        if (t > 3.7f) q->pose = MP_STAND;
        break; }
    case IN_CARS: {
        float k = clampf((t - 0.5f) / 3.2f, 0, 1); k = k * k * (3 - 2 * k);
        float x0 = lotcar_x(-2), a = x0 + 3.1f, b = lotcar_x(3) - 1.5f;
        cam(a + (b - a) * k, 1.75f + 0.5f * sinf(k * PI), -2.2f - 0.5f * sinf(k * PI), x0 + 1 + (lotcar_x(2) - x0) * k, 0.75f, 5, 1.02f);
        q->yaw = 0.3f + 0.9f * clampf(t, 0, 1);
        if (t > 1.6f) walk(LOTX, 1.4f, 3.2f, dt);
        break; }
    case IN_PICK: {
        int d = in->right - in->left;
        if (d) { q->pick = (q->pick + d + 4) & 3; g.events |= E_MENU; }
        cx = lotcar_x(q->pick); q->camx += (cx - q->camx) * (1 - expf(-7 * dt));
        cam(q->camx - 1.5f + 0.35f * sinf(intro.clock * 0.6f), 1.5f, -2.1f, q->camx + 0.35f, 0.62f, 5.2f, 1.0f);
        walk(cx + 1.7f, 2.6f, 5, dt);
        if (q->pose == MP_STAND) q->yaw = wrap(q->yaw + wrap(-0.45f - q->yaw) * fminf(1, 10 * dt));
        if (in->b && q->menu) { g.events |= E_MENU; leave(); return; }
        if (in->a || in->start) { take(); g.events |= E_PICK; enter(IN_STEAL); }
        return; }
    case IN_STEAL:
        cam(cx + 3.0f - t * 0.25f, 1.7f, 1.9f - t * 0.1f, cx + 0.5f, 0.95f, 5.6f, 0.98f);
        if (t < 0.85f) { walk(cx + 1.62f, 5.7f, 5, dt); if (q->pose == MP_STAND) q->pose = MP_SWING; }
        else if (t < 1.35f) q->pose = MP_STRIKE;
        if (q->pose >= 6) q->yaw = wrap(q->yaw + wrap(-PI / 2 - q->yaw) * fminf(1, 14 * dt));
        if (once(0.9f, dt)) {
            g.events |= E_GLASS; g.shake = 0.35f;
            for (int i = 0; i < 26; i++) part(i & 1 ? P_SHARD : P_SPARK, cx + 0.85f, 1.05f, 5.7f, 1 + frnd() * 3, 1 + frnd() * 3, (frnd() - 0.5f) * 4, 1.2f, 0.1f, 0xffb0e8ff);
        }
        if (t > 1.0f && (int)(t * 2.2f) != (int)((t - dt) * 2.2f)) g.events |= E_HORN;
        q->alarm = t > 0.9f; q->hidden = t > 1.7f;
        if (once(1.7f, dt)) g.events |= E_HIT;
        break;
    case IN_DRIVE:
        q->hidden = 1; q->alarm = t < 0.6f;
        if (t > 0.5f) { q->carv += 11 * dt; q->carz -= q->carv * dt; }
        if (once(0.5f, dt)) { g.events |= E_BOOST; g.shake = 0.5f; }
        if (t > 0.5f && t < 1.6f) for (int s = -1; s <= 1; s += 2) part(P_SMOKE, cx + s * 0.8f, 0.2f, 6 + q->carz + 1.6f, s * frnd(), 0.6f + frnd(), 1 + frnd() * 2, 0.9f, 0.3f, 0xffe8e8f0);
        cam(cx - 2.7f, 0.85f, -5.5f, cx, 0.8f, 6 + q->carz, 1.05f);
        break;
    }
    g.shake = fmaxf(0, g.shake - dt * 1.6f);
    if (g.shake > 0) for (int i = 0; i < 3; i++) g.cam[i] += (frnd() - 0.5f) * 0.12f * g.shake;
    if (in->start && q->scene < IN_PICK) { g.events |= E_MENU; enter(IN_PICK); }
    else if ((in->start || in->a) && q->scene > IN_PICK) leave();
    else if (in->a && q->scene < IN_PICK) { g.events |= E_MENU; enter(q->scene + 1); }
    else if (q->t >= length[q->scene]) { if (q->scene == IN_DRIVE) leave(); else enter(q->scene + 1); }
}
