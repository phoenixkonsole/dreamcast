/* Stunt Rally for the Dreamcast: the rules of a race, ghosts, and what the driving physics gives to the drawer.
   Rules and numbers from the original (GPL v3, CryHam): Update_Poses, car.cpp, SceneInit. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include "cardynamics.h"
#include "sim.h"
#include "rk_game.h"
#include <cstring>
#define HZ 120
static const Option options[] = {
    { { "Ghost", "Geist" }, 3, { { "Track", "Strecke" }, { "Own best", "Eigener" }, { "Off", "Aus" } }, 0 },
    { { "Handling", "Steuerung" }, 2, { { "Easy", "Leicht" }, { "Normal", "Normal" } }, 0 },
    { { "Boost", "Schub" }, 2, { { "On", "An" }, { "Off", "Aus" } }, 0 },
    { { "Damage", "Schaden" }, 2, { { "Off", "Aus" }, { "On", "An" } }, 0 } };
extern "C" { const GameInfo game_info = { "STUNT RALLY", "STUNTRAL.S", "STUNTRALLY", "Stunt Rally", 0xff58b8ff, { "for the Dreamcast", "für die Dreamcast" },
    { "Original game by CryHam and others, GPL v3", "Originalspiel von CryHam und anderen, GPL v3" }, options, 4, 0 }; Race race; }

struct Extra { int32_t nchk, first, dir, closed; float box[3], length, wind, nline, tires, pad; char surf[8][20]; float dmg[4]; };      /* K_GAME of tools/srdata/track.py, then the places to pass and the middle of the road */
struct Ghost { float t, p[3], q[4]; };
static GAME game; static Scene scene; static FluidsXml fluid_kinds; static COLLISION_WORLD cw; static SETTINGS set; static CARDYNAMICS *car; static std::vector<Ghost> own, record, best; static const Ghost *ghost; static int nghost;
static const Extra *ex; static const float (*chk)[4]; static const float (*mid)[3]; static float posL[3], rotL[4], pos0[3], rot0[4], dmgL, left_over, start_m[3][3], ghost_lap; static int next_chk, cur_chk, num_chk, in_wrong; static CarState state, spirit; static float spin[8], rec_t; static uint8_t *ghostfile; static int nwheel_ghost;
static void rotate(const float *q, float m[3][3]) {      /* rows: where x, y, z of the car look */
    float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0][0] = 1 - 2 * (y * y + z * z); m[0][1] = 2 * (x * y + w * z); m[0][2] = 2 * (x * z - w * y);
    m[1][0] = 2 * (x * y - w * z); m[1][1] = 1 - 2 * (x * x + z * z); m[1][2] = 2 * (y * z + w * x);
    m[2][0] = 2 * (x * z + w * y); m[2][1] = 2 * (y * z - w * x); m[2][2] = 1 - 2 * (x * x + y * y);
}
extern "C" int game_init(void) {
    if (!game.LoadAll("/cd/")) return -1;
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
    static const struct { const char *n; uint32_t c; } know[] = { { "Asphalt", 0x30b0b0b0 }, { "Concrete", 0x30b8b8b8 }, { "Gravel", 0x88b0a088 }, { "Grass", 0x58807858 }, { "Sand", 0x90d8c090 }, { "Snow", 0x90f4f8ff }, { "Ice", 0x50e8f4ff }, { "Mud", 0x78605038 }, { "Dirt", 0x889c8060 }, { "Jungle", 0x58706048 }, { "Volcano", 0x80605048 } };
    memset(rk_dust, 0, sizeof rk_dust); for (int i = 0; i < 8; i++) { uint32_t c = 0x60a09080; for (auto &k : know) if (strstr(ex->surf[i], k.n)) { c = k.c; break; } rk_dust[i < 4 ? 8 + i : i - 4] = c; }
}
extern "C" int game_load(const uint8_t *f, const char *carfile) {
    delete car; car = nullptr; ex = (const Extra *)(f + trk->at[K_GAME]); chk = (const float (*)[4])(ex + 1); mid = (const float (*)[3])(chk + ex->nchk); scene.td.layerRoad.clear(); scene.td.layersAll.clear(); scene.td.layers.clear(); scene.fluids.clear(); scene.windAmt = ex->wind;
    for (int i = 0; i < 8; i++) { auto it = game.surf_map.find(ex->surf[i]); int id = it == game.surf_map.end() ? 0 : it->second - 1; if (i < 4) scene.td.layerRoad.push_back({ 0, id }); else { scene.td.layersAll.push_back({ ex->dmg[i - 4], id }); scene.td.layers.push_back(i - 4); } }
    const FluidRec *r = (const FluidRec *)(f + trk->at[K_FLUID]); for (uint32_t i = 0; i < trk->n[K_FLUID]; i++, r++) scene.fluids.push_back({ { r->x, r->z, r->y }, { r->wx, r->depth, r->wy }, (int)(r->kind < fluid_kinds.fls.size() ? r->kind : 0), r->yaw });
    cw.w = &world; cw.scene = &scene; cw.surfaces = &game.surfaces; dust_colours(); const float *s = race.reverse ? trk->start2 : trk->start; memcpy(pos0, s, 12); memcpy(rot0, s + 4, 16);
    set.game.boost_type = race.option[2] ? 0 : 2; set.game.damage_type = race.option[3] ? 1 : 0; car = new CARDYNAMICS; char b[40]; snprintf(b, sizeof b, "/cd/%s", carfile); if (!sim_car(*car, game, b, set, scene, fluid_kinds, cw, pos0, rot0)) return -1;
    car->boostFuelStart = clampf(ex->length / 1000 * set.game.boost_per_km, set.game.boost_min, set.game.boost_max); auto p = car->chassis->pos; for (int k = 0; k < 3; k++) pos0[k] = p[k];
    free(ghostfile); ghostfile = NULL; ghost = NULL; nghost = 0; best.clear(); size_t n; char g[16]; snprintf(g, sizeof g, "T%02d.GH%d", race.track, race.reverse); ghostfile = (uint8_t *)rk_load(g, &n, 0); if (ghostfile) { ghost = (const Ghost *)ghostfile; nghost = n / sizeof *ghost; }
    race.checks = ex->nchk; race.cars = 1; race.place = 1; game_start(); return 0;
}
static void checks_reset(void) { cur_chk = -1; num_chk = 0; next_chk = race.reverse ? (ex->first - ex->dir + ex->nchk) % (ex->nchk ? ex->nchk : 1) : ex->first; in_wrong = -1; }
static void keep_place(void) { btRigidBody &b = *car->chassis; for (int k = 0; k < 3; k++) posL[k] = b.pos[k]; memcpy(rotL, b.rot.q, 16); dmgL = car->fDamage; }
static void settle(const float *p, const float *q) { sim_place(*car, p, q); if (car->vtype == V_Sphere) { float m[3][3]; rotate(q, m); car->sphereYaw = -atan2f(m[0][1], m[0][0]); } }
extern "C" void game_start(void) {
    if (!car) return;
    settle(pos0, rot0); keep_place(); rotate(rot0, start_m); car->boostFuel = race.option[2] ? 0 : car->boostFuelStart; car->fDamage = 0; dmgL = 0; checks_reset(); left_over = 0; own.clear(); record.clear(); rec_t = 0; ghost_lap = 0; memset(spin, 0, sizeof spin); memset(&state, 0, sizeof state);
    race.count = 3.5f; race.time = race.laptime = race.last = 0; race.best = 0; race.lap = 1; race.check = race.wrong = race.finished = race.events = race.points = 0; race.ahead = 1e9f; race.percent = 0; look_at_car(0); draw_effects_reset();
}
extern "C" void game_back(void) {
    if (!car || race.count > 0) return;
    settle(posL, rotL); car->fDamage = dmgL; race.events |= EV_BACK; draw_effects_reset();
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
        else if (in != cur_chk) { race.wrong = 60; if (in_wrong != in) { in_wrong = in; race.events |= EV_WRONG; } }
    } else in_wrong = -1;
    race.check = num_chk;
    if (n && num_chk < n) memcpy(race.gate, chk[next_chk], 16); else { memcpy(race.gate, pos0, 12); race.gate[3] = 5; }
    race.percent = n ? 100.f * num_chk / (n + 1) : 0;
}
extern "C" void game_step(float dt, const Drive *in) {
    race.events = 0; if (!car) return;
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
/* follows the ghost of the track */
extern "C" void game_pilot(Drive *d) {
    if (!car || !ghost || nghost < 10 || race.count > 0) return;
    static int at; if (race.laptime < .3f) at = 0;
    float b0 = 1e18f; int b = at; for (int i = at; i < nghost && i < at + 60; i++) { float s = 0; for (int k = 0; k < 3; k++) s += (ghost[i].p[k] - state.pos[k]) * (ghost[i].p[k] - state.pos[k]); if (s < b0) { b0 = s; b = i; } }
    at = b; int j = b; float look = 6 + state.speed * .45f, run = 0; while (j + 1 < nghost && run < look) { float s = 0; for (int k = 0; k < 3; k++) s += (ghost[j + 1].p[k] - ghost[j].p[k]) * (ghost[j + 1].p[k] - ghost[j].p[k]); run += sqrtf(s); j++; }
    int n = b + 2 < nghost ? b + 2 : nghost - 1; float v[3], f = 0, l = 0, want = 0; for (int k = 0; k < 3; k++) { v[k] = ghost[j].p[k] - state.pos[k]; f += v[k] * state.m[0][k]; l += v[k] * state.m[1][k]; want += (ghost[n].p[k] - ghost[b].p[k]) * (ghost[n].p[k] - ghost[b].p[k]); }
    want = n > b ? sqrtf(want) / (ghost[n].t - ghost[b].t) : 20; d->steer = clampf(-atan2f(l, f) * 2.2f, -1, 1); float e = want * .96f - state.speed; d->gas = clampf(e * .5f + .3f, 0, 1); d->brake = clampf(-e * .15f - .2f, 0, 1); if (j + 1 >= nghost) { d->gas = .6f; d->brake = 0; }
    static float stuck, last_; float t = race.time; if (t < last_) stuck = 0; stuck = state.speed < 1.5f ? stuck + (t - last_) : 0; last_ = t; if (stuck > 3) { game_back(); stuck = 0; at = 0; }
}
