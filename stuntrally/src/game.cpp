/* Stunt Rally for the Dreamcast: the rules of a race, ghosts, and what the driving physics gives to the drawer.
   Rules and numbers from the original (GPL v3, CryHam): Update_Poses, car.cpp, SceneInit. (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <stdlib.h>
#include "cardynamics.h"
#include "sim.h"
#include "rk_game.h"
#include <cstring>
#define HZ 120
#ifdef __DREAMCAST__
#define DISC "/cd/"
#else
#define DISC ""                                          /* tests: in the folder of the data */
#endif
static const Option options[] = {
    { { "Ghost", "Geist" }, 3, { { "Track", "Strecke" }, { "Own best", "Eigener" }, { "Off", "Aus" } }, 0 },
    { { "Handling", "Steuerung" }, 2, { { "Easy", "Leicht" }, { "Normal", "Normal" } }, 0 },
    { { "Boost", "Schub" }, 2, { { "On", "An" }, { "Off", "Aus" } }, 0 },
    { { "Damage", "Schaden" }, 2, { { "Off", "Aus" }, { "On", "An" } }, 0 } };
extern "C" { const GameInfo game_info = { "STUNT RALLY", "STUNTRAL.S", "STUNTRALLY", "Stunt Rally", 0xff58b8ff, { "for the Dreamcast", "für die Dreamcast" },
    { "Original game by CryHam and others, GPL v3", "Originalspiel von CryHam und anderen, GPL v3" }, options, 4, 0 }; Race race; }

struct Extra { int32_t nchk, first, dir, closed; float box[3], length, wind, nline, tires, pad; char surf[8][20]; float dmg[4]; uint32_t dust[8]; float gravity, damage, nowrong, pad2; };      /* K_GAME of tools/srdata/track.py, then the places to pass and the middle of the road */
struct Ghost { float t, p[3], q[4]; };
static GAME game; static Scene scene; static FluidsXml fluid_kinds; static COLLISION_WORLD cw; static SETTINGS set; static CARDYNAMICS *car; static std::vector<Ghost> own, record, best; static const Ghost *ghost; static int nghost;
static const Extra *ex; static const float (*chk)[4]; static const float (*mid)[3]; static float posL[3], pos0[3], rot0[4], left_over, start_m[3][3], ghost_lap; static int put_back, next_chk, cur_chk, num_chk, in_wrong; static CarState state, spirit; static float spin[8], rec_t; static uint8_t *ghostfile; static int nwheel_ghost;
static void rotate(const float *q, float m[3][3]) {      /* rows: where x, y, z of the car look */
    float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0][0] = 1 - 2 * (y * y + z * z); m[0][1] = 2 * (x * y + w * z); m[0][2] = 2 * (x * z - w * y);
    m[1][0] = 2 * (x * y - w * z); m[1][1] = 1 - 2 * (x * x + z * z); m[1][2] = 2 * (y * z + w * x);
    m[2][0] = 2 * (x * z + w * y); m[2][1] = 2 * (y * z - w * x); m[2][2] = 1 - 2 * (x * x + y * y);
}
extern "C" int game_init(void) {
    if (!game.LoadAll(DISC)) return -1;
    size_t n; FluidParams *f = (FluidParams *)rk_load("FLUIDS.BIN", &n, 1); if (!f) return -1;
    fluid_kinds.fls.assign(f, f + n / sizeof *f); free(f); set.dyn_iter = 8; return 0;
}
static float squeal(const CARDYNAMICS &d, WHEEL_POSITION i, float *slide) {      /* CAR::GetTireSquealAmount */
    const TRACKSURFACE *s = d.GetWheelContact(i).GetSurfacePtr(); *slide = 0; if (!s || s->type == TRACKSURFACE::NONE || d.GetWheelContact(i).GetDepth() > 2 * d.GetWheel(i).GetRadius()) return 0;
    MATHVECTOR<float, 3> v = d.GetWheelVelocity(i); (-d.GetUprightOrientation(i)).RotateVector(v); float along = v[0], turn = d.GetWheel(i).GetAngularVelocity() * d.GetWheel(i).GetRadius(); v[0] -= turn; v[1] *= 2; v[2] = 0;
    float q = (v.Magnitude() - 3) * .2f; *slide = q + .6f; q *= fmaxf(0, fmaxf(fabsf(d.wheel[i].slips.slideratio), fabsf(d.wheel[i].slips.slipratio)) - 1); return clampf(q + fmaxf(0, fabsf(along - turn) * (1 - .1f * fabsf(turn))), 0, 1);
}
static void look_at_car(float dt) {
    CARDYNAMICS &d = *car; CarState &s = state; const auto &p = d.GetPosition(); const auto &q = d.GetOrientation(); float r[4] = { q[0], q[1], q[2], q[3] }; rotate(r, s.m); auto v = d.GetVelocity();
    for (int k = 0; k < 3; k++) { s.pos[k] = p[k]; s.vel[k] = v[k]; s.way[k] = s.m[0][k]; }
    s.round = d.vtype == V_Sphere; if (s.round) { s.way[0] = cosf(d.sphereYaw); s.way[1] = -sinf(d.sphereYaw); s.way[2] = 0; }
    s.nwheel = d.vtype == V_Car ? d.numWheels : 0; s.speed = v.Magnitude(); s.gas = d.vtype == V_Car ? d.GetThrottle() : d.hov_throttle; s.brake = d.vtype == V_Car && d.brake.size() ? d.brake[0].GetBrakeFactor() : 0; s.turns = d.GetTachoRPM(); s.rpm = clampf(s.turns / fmaxf(d.GetEngine().GetRpmMax(), 1000), 0, 1); s.gear = d.GetTransmission().GetGear(); s.damage = d.fDamage; s.boost = d.boostFuelStart > 0 ? d.boostFuel / d.boostFuelStart : 0; s.boosting = d.boostVal; s.skid = 0; s.hit = fmaxf(s.hit - dt * 3, clampf(d.fHitForce * 1.6f, 0, 1)); s.inwater = 0;
    if (d.vtype != V_Car) { s.rpm = clampf(s.speed / 60, 0, 1); s.turns = 0; }
    for (int w = 0; w < s.nwheel; w++) {
        const WHEEL_POSITION i = (WHEEL_POSITION)w; auto &o = s.wheel[w]; auto c = d.GetWheelPosition(i); float slide, q = squeal(d, i, &slide); const COLLISION_CONTACT &t = d.GetWheelContact(i); o.r = d.GetWheel(i).GetRadius();
        for (int k = 0; k < 3; k++) { o.pos[k] = c[k]; o.down[k] = c[k] - s.m[2][k] * o.r; }
        o.on = t.GetColObj() != nullptr && t.GetDepth() < 2 * o.r + .1f; spin[w] = fmodf(spin[w] + d.wheel[w].GetAngularVelocity() * dt, 2 * PI); o.spin = spin[w]; o.steer = w < 2 ? -d.GetSteering() * d.GetMaxSteeringAngle() * PI / 180 : 0; o.slip = o.on ? clampf(fmaxf(slide * .5f, q), 0, 2) : 0;
        if (o.on) { int m = d.whTerMtr[w]; o.surf = d.iWhOnRoad[w] ? 8 + (d.whRoadMtr[w] % 30) % 4 : m > 0 ? (m - 1) & 7 : 0; s.skid = fmaxf(s.skid, q); }
        if (d.whH[w] > s.inwater) s.inwater = d.whH[w];
    }
    if (d.numWheels == 2 && s.nwheel) for (int w = 0; w < 2; w++) s.wheel[w].steer = w ? 0 : -d.GetSteering() * d.GetMaxSteeringAngle() * PI / 180;
}
static void dust_colours(void) {
    memset(rk_dust, 0, sizeof rk_dust); for (int i = 0; i < 8; i++) rk_dust[i < 4 ? 8 + i : i - 4] = ex->dust[i];
}
extern "C" int game_load(const uint8_t *f, const char *carfile) {
    delete car; car = nullptr; ex = (const Extra *)(f + trk->at[K_GAME]); chk = (const float (*)[4])(ex + 1); mid = (const float (*)[3])(chk + ex->nchk); scene.td.layerRoad.clear(); scene.td.layersAll.clear(); scene.td.layers.clear(); scene.fluids.clear(); scene.windAmt = ex->wind;
    for (int i = 0; i < 8; i++) { auto it = game.surf_map.find(ex->surf[i]); int id = it == game.surf_map.end() ? 0 : it->second - 1; if (i < 4) scene.td.layerRoad.push_back({ 0, id }); else { scene.td.layersAll.push_back({ ex->dmg[i - 4], id }); scene.td.layers.push_back(i - 4); } }
    const FluidRec *r = (const FluidRec *)(f + trk->at[K_FLUID]); for (uint32_t i = 0; i < trk->n[K_FLUID]; i++, r++) scene.fluids.push_back({ { r->x, r->z, r->y }, { r->wx, r->depth, r->wy }, (int)(r->kind < fluid_kinds.fls.size() ? r->kind : 0), r->yaw });
    cw.w = &world; cw.scene = &scene; cw.surfaces = &game.surfaces; sim_gravity = ex->gravity; dust_colours(); const float *s = race.reverse ? trk->start2 : trk->start; memcpy(pos0, s, 12); memcpy(rot0, s + 4, 16);
    set.game.boost_type = race.option[2] ? 0 : 2; set.game.damage_type = race.option[3] ? 1 : 0; car = new CARDYNAMICS; char b[40]; snprintf(b, sizeof b, DISC "%s", carfile); if (!sim_car(*car, game, b, set, scene, fluid_kinds, cw, pos0, rot0)) return -1;
    car->boostFuelStart = clampf(ex->length / 1000 * set.game.boost_per_km, set.game.boost_min, set.game.boost_max); auto p = car->chassis->pos; for (int k = 0; k < 3; k++) pos0[k] = p[k];
    free(ghostfile); ghostfile = NULL; ghost = NULL; nghost = 0; best.clear(); size_t n; char g[16]; snprintf(g, sizeof g, "T%02d.GH%d", race.track, race.reverse); ghostfile = (uint8_t *)rk_load(g, &n, 0); if (ghostfile) { ghost = (const Ghost *)ghostfile; nghost = n / sizeof *ghost; }
    race.checks = ex->nchk; race.cars = 1; race.place = 1; game_start(); return 0;
}
static void checks_reset(void) { cur_chk = -1; num_chk = 0; next_chk = race.reverse ? (ex->first - ex->dir + ex->nchk) % (ex->nchk ? ex->nchk : 1) : ex->first; in_wrong = -1; }
/* The last places passed. Not one where the car hangs on a wall or upside down in a loop: from there it would never get on. */
struct Spot { float p[3], q[4], dmg; }; static Spot places[4]; static int nplaces, further, behind; static float back_at;
static void keep_place(void) {
    btRigidBody &b = *car->chassis; behind = further = 0; back_at = -99; if (nplaces && car->vtype == V_Car && state.m[2][2] < .3f) return;
    if (nplaces == 4) { memmove(places, places + 1, 3 * sizeof *places); nplaces = 3; }
    Spot &l = places[nplaces++]; for (int k = 0; k < 3; k++) l.p[k] = b.pos[k]; memcpy(l.q, b.rot.q, 16); l.dmg = car->fDamage;
}
static void settle(const float *p, const float *q) { sim_place(*car, p, q); if (car->vtype == V_Sphere) { float m[3][3]; rotate(q, m); car->sphereYaw = -atan2f(m[0][1], m[0][0]); } }
extern "C" void game_start(void) {
    if (!car) return;
    settle(pos0, rot0); nplaces = 0; keep_place(); rotate(rot0, start_m); car->boostFuel = race.option[2] ? 0 : car->boostFuelStart; car->fDamage = places[0].dmg = 0; checks_reset(); left_over = 0; own.clear(); record.clear(); rec_t = 0; ghost_lap = 0; memset(spin, 0, sizeof spin); memset(&state, 0, sizeof state);
    race.count = 3.5f; race.time = race.laptime = race.last = 0; race.best = 0; race.lap = 1; race.check = race.wrong = race.finished = race.events = race.points = 0; race.ahead = 1e9f; race.percent = 0; look_at_car(0); draw_effects_reset();
}
static std::vector<Ghost> way; static int pilot_from = -1; extern float pilot_off;
extern "C" void game_show(float part) {
    if (!car) return;
    Drive d = {}; race.count = 0; game_pilot(&d); if (way.empty()) return;
    const Ghost &g = way[(int)(part * (way.size() - 1))], &n = way[(int)(part * (way.size() - 1)) + 1]; float q[4]; memcpy(q, g.q, 16); if (nghost < 10) { float a = atan2f(n.p[1] - g.p[1], n.p[0] - g.p[0]) / 2; q[0] = q[1] = 0; q[2] = sinf(a); q[3] = cosf(a); }
    settle(g.p, q); draw_effects_reset();
}
const void *game_best(int *n) { *n = best.size(); return best.data(); }       /* tests: the ghost of the best lap */
float game_relay(int from, float seconds) {                /* tests: on from here as fast as the ghost was; how far from its way it is then, 1e9: the ghost is over */
    if (!car || from < 1 || from + 2 + (int)(seconds * 5) >= nghost) return 1e9f;
    const Ghost &g = ghost[from], &o = ghost[from - 1], &n = ghost[from + 1]; settle(g.p, g.q); auto &v = car->chassis->vel; float l = 0; for (int k = 0; k < 3; k++) { v[k] = (n.p[k] - o.p[k]) / (n.t - o.t); l += v[k] * v[k]; }
    l = sqrtf(l); for (int w = 0; w < car->numWheels; w++) car->wheel[w].SetAngularVelocity(l / car->wheel[w].GetRadius());
    for (int k = 0; k < 4; k++) car->ShiftGear(l < 12 ? 1 : l < 20 ? 2 : l < 30 ? 3 : 4); race.count = 0; race.laptime = g.t; race.finished = 0; left_over = 0; look_at_car(0); float worst = 0;
    for (int i = 0; i < seconds * 60; i++) { Drive d = {}; pilot_from = from; game_pilot(&d); pilot_from = -1; game_step(1 / 60.f, &d); if (pilot_off > worst) worst = pilot_off; }
    return state.m[2][2] < -2 ? 99 : pilot_off;
}
extern "C" void game_back(void) {
    if (!car || race.count > 0) return;
    further = race.time - back_at < 12 ? (further + 1) % nplaces : 0; back_at = race.time; behind |= further;         /* again so soon: one place further back, there is more run-up */
    const Spot &l = places[nplaces - 1 - further]; memcpy(posL, l.p, 12); settle(l.p, l.q); car->fDamage = l.dmg; put_back = 1; draw_effects_reset();
}
static int find(const Ghost *g, int n, float t) { int a = 0, b = n - 1; while (b - a > 1) { int m = (a + b) / 2; if (g[m].t <= t) a = m; else b = m; } return a; }
static float nearest_time(const Ghost *g, int n) {        /* when the ghost was here: how far we are behind it */
    static int at; const float *p = state.pos; if (at >= n || race.laptime < .2f) at = 0;
    float d0 = 1e18f; int b = at; for (int i = at > 6 ? at - 6 : 0; i < n && i < at + 40; i++) { float x = g[i].p[0] - p[0], y = g[i].p[1] - p[1], z = g[i].p[2] - p[2], d = x * x + y * y + z * z; if (d < d0) { d0 = d; b = i; } }
    at = b; return d0 < 900 ? g[b].t : -1;
}
static void lap_done(void) {
    float t = race.laptime; race.last = t; race.events |= EV_LAP; if (race.best <= 0 || t < race.best) { race.best = t; race.events |= EV_BEST; best = record; }
    record.clear(); rec_t = 0; race.laptime = 0; ghost_lap = 0; checks_reset(); if (race.lap >= race.laps) { race.finished = 1; race.events |= EV_FINISH; float par = ghost && nghost ? ghost[nghost - 1].t : ex->length / 25; race.points = (int)clampf(10 * (2.f - race.best / par), 1, 12); } else race.lap++;
}
static void rules(float dt) {
    const float *p = state.pos; float d[3] = { p[0] - pos0[0], p[1] - pos0[1], p[2] - pos0[2] }, l[3]; for (int k = 0; k < 3; k++) l[k] = fabsf(d[0] * start_m[k][0] + d[1] * start_m[k][1] + d[2] * start_m[k][2]);
    int in_start = l[0] < ex->box[0] + state.speed * dt && l[2] < ex->box[1] && l[1] < ex->box[2], n = ex->nchk, in = -1; race.wrong = race.wrong > 0 ? race.wrong - 1 : 0;
    if (n && in_start && num_chk == n && cur_chk != -1) { lap_done(); return; }
    for (int i = 0; i < n; i++) { float x = p[0] - chk[i][0], y = p[1] - chk[i][1], z = p[2] - chk[i][2]; if (x * x + y * y + z * z < chk[i][3] * chk[i][3]) { in = i; break; } }
    if (in >= 0) {
        if (in == next_chk && num_chk < n) { cur_chk = in; num_chk++; next_chk = (in + (race.reverse ? -1 : 1) * ex->dir + n) % n; keep_place(); race.events |= EV_CHECK; in_wrong = -1; }
        else if (in != cur_chk && !behind && !ex->nowrong) { race.wrong = 60; if (in_wrong != in) { in_wrong = in; race.events |= EV_WRONG; } }
    } else in_wrong = -1;
    race.check = num_chk;
    if (n && num_chk < n) memcpy(race.gate, chk[next_chk], 16); else { memcpy(race.gate, pos0, 12); race.gate[3] = 5; }
    race.percent = n ? 100.f * num_chk / (n + 1) : 0;
}
extern "C" void game_step(float dt, const Drive *in) {
    race.events = put_back ? EV_BACK : 0; put_back = 0; if (!car) return;
    CARDYNAMICS &c = *car; int waits = race.count > 0; float was = race.count;
    if (waits) { race.count -= dt; if (race.count <= 0) race.events |= EV_GO; else if ((int)was != (int)race.count) race.events |= EV_COUNT; }
    left_over += dt; int steps = 0; const float h = 1.f / HZ; const int easy = !race.option[1]; float dmg0 = c.fDamage;
    int rear = c.GetTransmission().GetGear() == -1; float gas = in->gas, brake = in->brake; if (race.finished) { gas = 0; brake = .5f; } game.timer.pretime = waits ? race.count : 0;
    while (left_over >= h) {
        left_over -= h; if (++steps > 12) { left_over = 0; break; }
        c.SetBrake(waits ? 1 : rear ? gas : brake); c.SetHandBrake(waits ? 1 : in->hand); c.doBoost = waits || race.option[2] ? 0 : in->boost; c.doFlip = in->flip; c.SetSteering(clampf(in->steer, -1, 1), easy ? .65f : .9f); c.SetThrottle(waits && c.vtype != V_Car ? 0 : rear ? brake : gas); c.SetClutch(1);
        if (steps == 1 && (in->up || in->down)) c.ShiftGear(c.GetTransmission().GetGear() + (in->up ? 1 : -1));
        if (scene.fluids.size()) sim_fluids(c, scene); if (waits && c.vtype == V_Car) c.SetClutch(0);
        sim_step(c, cw, h); if (c.fCarScrap > 0) { float g = fminf(1, c.fCarScrap); c.fCarScrap = fmaxf(0, c.fCarScrap - (1.2f - .8f * g) * h); if (set.game.damage_type) c.fDamage = fminf(100, c.fDamage + g * h * c.fHitDmgA); }
        if (c.fCarScreech > 0) c.fCarScreech = fmaxf(0, c.fCarScreech - 3 * h);
    }
    if (!set.game.damage_type) c.fDamage = 0; else if (c.fDamage > dmg0 + 1) state.hit = 1;
    c.Update(); look_at_car(dt); if (c.fHitForce > .25f) race.events |= EV_HIT;
    if (waits) return;
    if (!race.finished) {
        race.time += dt; race.laptime += dt; ghost_lap += dt; if ((rec_t -= dt) <= 0) { rec_t = .2f; Ghost g; g.t = race.laptime; for (int k = 0; k < 3; k++) g.p[k] = state.pos[k]; const auto &q = c.GetOrientation(); for (int k = 0; k < 4; k++) g.q[k] = q[k]; if (record.size() < 6000) record.push_back(g); }
        const Ghost *g = race.option[0] == 0 ? ghost : best.data(); int n = race.option[0] == 0 ? nghost : race.option[0] == 1 ? (int)best.size() : 0; float t = n > 1 ? nearest_time(g, n) : -1; race.ahead = t < 0 ? 1e9f : race.laptime - t; rules(dt);
    }
}
extern "C" int game_cars(Shown *out, int most) {
    int n = 0; if (!car || most < 2) return 0;
    out[n++] = (Shown){ &state, 0, 0 }; const Ghost *g = race.option[0] == 0 ? ghost : best.data(); int m = race.option[0] == 0 ? nghost : race.option[0] == 1 ? (int)best.size() : 0;
    if (m > 1 && race.count <= 0 && !race.finished && race.laptime < g[m - 1].t) {
        int i = find(g, m, race.laptime); const Ghost &a = g[i], &b = g[i + 1]; float k = clampf((race.laptime - a.t) / fmaxf(b.t - a.t, .001f), 0, 1), q[4], s = 0, l = 0; for (int j = 0; j < 4; j++) s += a.q[j] * b.q[j];
        for (int j = 0; j < 4; j++) { q[j] = a.q[j] * (1 - k) + (s < 0 ? -k : k) * b.q[j]; l += q[j] * q[j]; } l = 1 / sqrtf(l + 1e-9f); for (float &v : q) v *= l;
        memset(&spirit, 0, sizeof spirit); rotate(q, spirit.m); float d2 = 0; for (int j = 0; j < 3; j++) { spirit.pos[j] = a.p[j] + (b.p[j] - a.p[j]) * k; d2 += (spirit.pos[j] - state.pos[j]) * (spirit.pos[j] - state.pos[j]); }
        spirit.round = state.round; spirit.nwheel = state.nwheel; for (int w = 0; w < state.nwheel; w++) { auto r = car->GetLocalWheelPosition((WHEEL_POSITION)w, .4f); for (int j = 0; j < 3; j++) spirit.wheel[w].pos[j] = spirit.pos[j] + spirit.m[0][j] * r[0] + spirit.m[1][j] * r[1] + spirit.m[2][j] * r[2]; spirit.wheel[w].spin = race.laptime * 40; }
        if (d2 > 9) out[n++] = (Shown){ &spirit, 0, clampf(.45f + 4 / sqrtf(d2), .45f, .85f) };
    }
    return n;
}
extern "C" void game_bar(char *o, int n) { *o = 0; if (race.option[3] && car) snprintf(o, n, "%d%%", (int)car->fDamage); }
extern "C" int game_model(int, char *, int) { return -1; }
/* how a good driver would do it: the way of the ghost of the track, or the middle of the road; for tests and shows */
static float far2(const float *a, const float *b) { float s = 0; for (int k = 0; k < 3; k++) s += (a[k] - b[k]) * (a[k] - b[k]); return s; }
float pilot_off;                                          /* how far it is from its way, for the tests */
float pilot_gain = 4.5f, pilot_boost = 12, pilot_look = .4f, pilot_first = .96f;
extern "C" void game_pilot(Drive *d) {
    if (!car || race.count > 0 || race.finished) return;
    static const Ghost *of; static const void *with; static int at, top; static float since, was, careful = 1; static int tries, stuck; static const float manner[8][3] = { { 0, 0, 1 }, { 0, .4f, 1.1f }, { 3, .3f, .94f }, { 6, .35f, 1.2f }, { 0, .25f, 1.05f }, { 4, .5f, .84f }, { 3, .2f, 1.3f }, { 0, .3f, .94f } };     /* steering, how far ahead, how fast; the next one when it is stuck */
    if (with != (const void *)mid || of != ghost) {
        with = mid; of = ghost; at = top = 0; if (nghost > 9) way.assign(ghost, ghost + nghost);
        else { way.clear(); int n = (int)ex->nline, from = 0; for (int i = 1; i < n; i++) if (far2(mid[i], pos0) < far2(mid[from], pos0)) from = i; float t = 0; int up = 1; { const float *a = mid[from], *b = mid[(from + 3) % n]; if ((b[0] - a[0]) * start_m[0][0] + (b[1] - a[1]) * start_m[0][1] + (b[2] - a[2]) * start_m[0][2] < 0) up = -1; }
            for (int i = 0; i < n; i++) for (int q = 0; q < 4; q++) { Ghost g = {}; const float *a = mid[((from + i * up) % n + n) % n], *b = mid[((from + (i + 1) * up) % n + n) % n]; for (int k = 0; k < 3; k++) g.p[k] = a[k] + (b[k] - a[k]) * q / 4; if (way.size()) t += sqrtf(far2(g.p, way.back().p)) / 25; g.t = t; if (way.empty() || g.t > way.back().t + .02f) way.push_back(g); } }
    }
    const Ghost *g = way.data(); const int n = way.size(); if (n < 10) return;
    if (pilot_from >= 0 && (at < pilot_from || at > pilot_from + 40)) at = top = pilot_from, since = race.time;
    if (race.laptime < .3f) at = top = 0, since = race.time, careful = pilot_first, tries = stuck = 0;
    if (tries && top > stuck + 40) tries = 0, careful = pilot_first;          /* past the hard place: as before */
    const float gain = tries % 8 ? manner[tries % 8][0] : pilot_gain, far = tries % 8 ? manner[tries % 8][1] : pilot_look;
    if (race.time < was) since = race.time;
    was = race.time; int b = at; float b0 = 1e18f; for (int i = at > 5 ? at - 5 : 0; i < n && i < at + 25; i++) { float s = far2(g[i].p, state.pos); if (s < b0) { b0 = s; b = i; } }
    pilot_off = sqrtf(b0); at = b; if (at > top) { top = at; since = race.time; }
    if (race.time - since > 5 && at < n - 4) { careful = manner[++tries % 8][2] * pilot_first; stuck = top; game_back(); since = race.time; b0 = 1e18f; for (int i = 0; i <= top; i++) { float s = far2(g[i].p, posL); if (s < b0) { b0 = s; at = i; } } top = at; return; }
    float run = 0, want = 90, look = 5 + state.speed * far; int j = b; for (int i = b; i + 1 < n && run < 90; i++) { float w = sqrtf(far2(g[i + 1].p, g[i].p)), v = w / fmaxf(g[i + 1].t - g[i].t, .01f); if (v < 6) v = 6; want = fminf(want, sqrtf(v * v * careful * careful + 2 * 4.5f * run)); run += w; if (run < look) j = i + 1; }
    float f = 0, l = 0; for (int k = 0; k < 3; k++) { float v = g[j].p[k] - state.pos[k]; f += v * state.m[0][k]; l += v * state.m[1][k]; }
    float e = want - state.speed; float dist = sqrtf(l * l + f * f) + .1f; d->steer = clampf(gain <= 0 ? -atan2f(l, f) * 2 : f < 0 ? l > 0 ? -1 : 1 : -(5.2f * l / (dist * dist)) * gain, -1, 1); d->gas = clampf(e * .5f + .35f, 0, 1); d->brake = clampf(-e * .15f - .2f, 0, 1); d->boost = e > pilot_boost && fabsf(d->steer) < .3f; if (j + 1 >= n) { d->gas = .6f; d->brake = 0; }
}
