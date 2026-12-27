/* The world around the driving physics of Stunt Rally: moves the chassis, finds what it touches, loads the tyres and surfaces.
   Takes the place of Bullet and of game.cpp of the original. (c) 2026 Pascal Papara, GPL v3 */
#include "cardynamics.h"
#include "configfile.h"
#include "sim.h"
#include "tobullet.h"
#include <cstring>
#ifndef SR_FS
#define SR_FS ""
#endif

const btCollisionObject COLLISION_WORLD::solid;
CARTIRE *TRACKSURFACE::pTireDefault = nullptr;
void LogO(const std::string &s) { printf("SR %s\n", s.c_str()); }
std::string toStr(int v) { char b[16]; snprintf(b, sizeof b, "%d", v); return b; }
std::string fToStr(float v, int prec, int width) { char b[40]; snprintf(b, sizeof b, "%*.*f", width, prec, (double)v); return b; }

void btRigidBody::matrix() {
    float x = rot.q[0], y = rot.q[1], z = rot.q[2], w = rot.q[3], l = x * x + y * y + z * z + w * w, s = 2 / (l > 1e-9f ? l : 1);
    R[0] = 1 - s * (y * y + z * z); R[1] = s * (x * y - w * z); R[2] = s * (x * z + w * y);
    R[3] = s * (x * y + w * z); R[4] = 1 - s * (x * x + z * z); R[5] = s * (y * z - w * x);
    R[6] = s * (x * z - w * y); R[7] = s * (y * z + w * x); R[8] = 1 - s * (x * x + y * y);
}

/* what lies under a wheel */
bool COLLISION_WORLD::CastRay(const MATHVECTOR<float, 3> &o, const MATHVECTOR<float, 3> &d, float length, const btCollisionObject *, COLLISION_CONTACT &contact,
                              CARDYNAMICS *cd, int wheel, bool, bool, bool) const {
    float from[3] = {o[0], o[1], o[2]}, dir[3] = {d[0], d[1], d[2]}; rkHit h; const TRACKSURFACE *s = TRACKSURFACE::None(); MATHVECTOR<float, 3> p, n;
    contact.pipe = false;
    if (!rk_ray(w, from, dir, length, &h)) {
        p = o + d * length; n = d * -1.f; contact.Set(p, n, length, s, nullptr);
        if (cd) { cd->iWhOnRoad[wheel] = 0; cd->whTerMtr[wheel] = 0; cd->whRoadMtr[wheel] = 60; }
        return false;
    }
    int kind = h.surf & RK_KIND, m = h.surf & ~RK_KIND, on = 0; const TerData &td = scene->td; int id = -1;
    if (kind == RK_ROAD) { on = 1; if (m < (int)td.layerRoad.size()) id = td.layerRoad[m].surfId; }
    else if (kind == RK_PIPE) { on = 2; contact.pipe = true; if (td.layerRoad.size()) id = td.layerRoad[0].surfId; }
    else if (kind == RK_TERRAIN) { if (m < (int)td.layers.size()) id = td.layersAll[td.layers[m]].surfId; }
    else if (td.layerRoad.size()) id = td.layerRoad[0].surfId;
    if (id >= 0 && id < (int)surfaces->size()) s = &(*surfaces)[id];
    p.Set(h.p[0], h.p[1], h.p[2]); n.Set(h.n[0], h.n[1], h.n[2]); contact.Set(p, n, h.d, s, &solid);
    if (cd) { cd->iWhOnRoad[wheel] = on; cd->whTerMtr[wheel] = kind == RK_TERRAIN ? m + 1 : 0; cd->whRoadMtr[wheel] = on == 2 ? m + 30 : on ? m : 60; }
    return true;
}

/* one step of the chassis: gravity and what pulled at it, contacts with friction (sequential impulses as in Bullet), then it moves */
static float friction_of(uint8_t surf) { switch (surf & RK_KIND) { case RK_WALL: return .1f; case RK_POST: return .5f; default: return .8f; } }
float sim_gravity = 9.81f;                                 /* of the track: less on the moon */
void sim_step(CARDYNAMICS &cd, const COLLISION_WORLD &world, float dt) {
    btRigidBody &b = *cd.chassis; const btVector3 before = b.vel;
    cd.velPrev = b.vel;
    b.vel += b.force * (dt / b.mass) + btVector3(0, 0, -sim_gravity * dt); b.omega += b.spin(b.torque) * dt; b.omega = b.omega * powf(1 - (b.damping < 1 ? b.damping : .99f), dt);
    struct Contact { btVector3 n, t, at, st, sn; float bias, mn, mt, jn, jt, mu; uint8_t surf; } c[24]; int n = 0;
    btVector3 at[14]; float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (int i = 0; i < b.nball; i++) { at[i] = b.turn(b.ball[i]) + b.pos; for (int k = 0; k < 3; k++) { lo[k] = fminf(lo[k], at[i][k] - b.radius[i]); hi[k] = fmaxf(hi[k], at[i][k] + b.radius[i]); } }
    rkNear near; rk_near(world.w, lo, hi, &near);
    for (int i = 0; i < b.nball && n < 24; i++) {
        rkHit h[4]; int m = rk_ball(&near, at[i], b.radius[i], h, 4);
        for (int k = 0; k < m && n < 24; k++) {
            Contact &q = c[n++]; q.n = btVector3(h[k].n[0], h[k].n[1], h[k].n[2]); q.at = btVector3(h[k].p[0], h[k].p[1], h[k].p[2]) - b.pos; q.surf = h[k].surf; q.jn = q.jt = 0; q.mu = b.friction * friction_of(h[k].surf);
            float deep = h[k].d - .01f; q.bias = deep > 0 ? fminf(.2f * deep / dt, 3.f) : 0;
            btVector3 v = b.vel + b.omega.cross(q.at); q.t = v - q.n * v.dot(q.n); float l = q.t.length(); if (l > 1e-4f) q.t = q.t * (1 / l); else q.t = btVector3();
            q.sn = b.spin(q.at.cross(q.n)); q.mn = 1 / (1 / b.mass + q.sn.cross(q.at).dot(q.n)); q.st = b.spin(q.at.cross(q.t)); q.mt = 1 / (1 / b.mass + q.st.cross(q.at).dot(q.t));
        }
    }
    for (int round = 0; round < 8 && n; round++) for (int i = 0; i < n; i++) {
        Contact &q = c[i]; btVector3 v = b.vel + b.omega.cross(q.at); float j = (q.bias - v.dot(q.n)) * q.mn, was = q.jn; q.jn = fmaxf(was + j, 0); j = q.jn - was;
        b.vel += q.n * (j / b.mass); b.omega += q.sn * j;
        v = b.vel + b.omega.cross(q.at); j = -v.dot(q.t) * q.mt; was = q.jt; float most = q.mu * q.jn; q.jt = fmaxf(-most, fminf(most, was + j)); j = q.jt - was;
        b.vel += q.t * (j / b.mass); b.omega += q.st * j;
    }
    /* for sound, sparks and damage: IntTickCallback and COLLISION_WORLD::Update of the original */
    cd.fHitForce = cd.fHitForce2 = 0; int hard = -1; float force = 0;
    for (int i = 0; i < n; i++) if (c[i].jn > force) { force = c[i].jn; hard = i; }
    if (hard >= 0) {
        const Contact &q = c[hard]; float speed = before.length(), into = fabsf(before.dot(q.n)); force /= 1000;      /* Ns, about what m_appliedImpulse / 1000 gives there */
        btVector3 p = q.at + b.pos, l = b.back(q.at); float s = l.length(); if (s > 1e-3f) l = l * (1 / s);
        cd.vHitPos = Ogre::Vector3(p[0], p[1], p[2]); cd.vHitNorm = Ogre::Vector3(q.n[0], q.n[1], q.n[2]); cd.vHitCarN = Ogre::Vector3(l[0], l[1], l[2]); cd.fParIntens = 10 + 30 * speed; cd.fParVel = 3 + .4f * speed;
        float x = fabsf(l[0]), y = fabsf(l[1]), z = fabsf(l[2]);
        cd.fHitDmgA = x * (1 - y) * (1 - z) * (l[0] > 0 ? 1.f : .3f) + (1 - x) * y * (1 - z) * .3f + (1 - x) * (1 - y) * z * (l[2] > 0 ? 1.f : .1f);
        cd.fHitForce = into * .02f; cd.fHitForce2 = force * .1f; float a = fminf(1, fminf(speed, 2.2f) * .1f * powf(force, .4f)); if (a > cd.fCarScrap) cd.fCarScrap = a;
        a = fminf(1, .2f * force); if (a > cd.fCarScreech) cd.fCarScreech = a;
        cd.fHitTime = 1;
    }
    b.pos += b.vel * dt; float ang = b.omega.length(), h = .5f * ang * dt, k = ang > 1e-5f ? sinf(h) / ang : .5f * dt, w = cosf(h);
    btQuaternion d(b.omega[0] * k, b.omega[1] * k, b.omega[2] * k, w), r = b.rot;
    b.rot = btQuaternion(d.q[3] * r.q[0] + d.q[0] * r.q[3] + d.q[1] * r.q[2] - d.q[2] * r.q[1], d.q[3] * r.q[1] - d.q[0] * r.q[2] + d.q[1] * r.q[3] + d.q[2] * r.q[0],
                         d.q[3] * r.q[2] + d.q[0] * r.q[1] - d.q[1] * r.q[0] + d.q[2] * r.q[3], d.q[3] * r.q[3] - d.q[0] * r.q[0] - d.q[1] * r.q[1] - d.q[2] * r.q[2]);
    float l = 1 / sqrtf(b.rot.q[0] * b.rot.q[0] + b.rot.q[1] * b.rot.q[1] + b.rot.q[2] * b.rot.q[2] + b.rot.q[3] * b.rot.q[3]); for (float &v : b.rot.q) v *= l;
    b.matrix(); b.force = b.torque = btVector3();
    cd.updateAction(nullptr, dt);
}

/* the boxes of water and mud: solveConstraints of the original */
void sim_fluids(CARDYNAMICS &cd, Scene &scene) {
    cd.inFluids.clear(); for (auto &l : cd.inFluidsWh) l.clear();
    auto in = [](const FluidBox &f, float x, float y, float z, float r) {
        float dx = x - f.pos.x, dy = y - f.pos.z, c = cosf(f.yaw), s = sinf(f.yaw), u = c * dx + s * dy, v = c * dy - s * dx;
        return fabsf(u) < f.size.x * .5f + r && fabsf(v) < f.size.z * .5f + r && z - r < f.pos.y && z + r > f.pos.y - f.size.y; };
    for (auto &f : scene.fluids) {
        const auto &p = cd.GetPosition(); if (cd.inFluids.empty() && in(f, p[0], p[1], p[2], 1.2f)) cd.inFluids.push_back(&f);
        for (int w = 0; w < cd.numWheels; w++) if (cd.inFluidsWh[w].empty()) { auto q = cd.GetWheelPosition((WHEEL_POSITION)w, 0); if (in(f, q[0], q[1], q[2], cd.GetWheel((WHEEL_POSITION)w).GetRadius() * 1.2f)) cd.inFluidsWh[w].push_back(&f); }
    }
}

/* ------------------------------------------------------- tyres, surfaces, springs: from game.cpp of the original */
static bool load_tire(CARTIRE &t, const std::string &path) {
    CONFIGFILE c; if (!c.Load(path)) return false; float v; char b[24];
    for (int i = 0; i < 15; i++) { snprintf(b, sizeof b, "params.a%d", i == 11 ? 111 : i == 12 ? 112 : i > 12 ? i - 1 : i); if (!c.GetParamE(b, v)) return false; t.lateral[i] = v; }
    for (int i = 0; i < 11; i++) { snprintf(b, sizeof b, "params.b%d", i); if (!c.GetParamE(b, v)) return false; t.longitudinal[i] = v; }
    for (int i = 0; i < 18; i++) { snprintf(b, sizeof b, "params.c%d", i); if (!c.GetParamE(b, v)) return false; t.aligning[i] = v; }
    t.CalculateSigmaHatAlphaHat(); return true;
}
bool GAME::LoadAll(const std::string &folder) {
    static const char *const names[] = {"gravel", "asphalt"}, *const files[] = {"GRAVEL.TIR", "ASPHALT.TIR"}; tires.clear(); tires.reserve(2);
    for (int i = 0; i < 2; i++) { CARTIRE t; t.name = names[i]; if (!load_tire(t, folder + files[i])) return false; tires.push_back(t); tires_map[names[i]] = i + 1; }
    CONFIGFILE c; if (!c.Load(folder + "SURFACES.CFG")) return false;
    std::list<std::string> all; c.GetSectionList(all); surfaces.clear();
    for (const auto &s : all) {
        if (s.empty()) continue;
        TRACKSURFACE u; u.name = s; int id = 0; float f = 0; std::string tire = "gravel"; c.GetParam(s + ".ID", id); u.setType(id);
        c.GetParam(s + ".BumpWaveLength", u.bumpWaveLength); c.GetParam(s + ".BumpAmplitude", u.bumpAmplitude); c.GetParam(s + ".FrictionTread", u.friction); c.GetParam(s + ".FrictionX", u.frictionX);
        c.GetParam(s + ".FrictionY", u.frictionY); if (c.GetParam(s + ".RollResistance", f)) u.rollingResist = f; if (c.GetParam(s + ".RollingDrag", f)) u.rollingDrag = f;
        c.GetParam(s + ".Tire", tire); id = tires_map[tire] - 1; u.tire = &tires[id < 0 ? 0 : id]; u.tireName = tire; surfaces.push_back(u); surf_map[s] = surfaces.size();
    }
    for (const char *n : {"first"}) {
        CONFIGFILE d; if (!d.Load(folder + "FIRST.SUS")) return false;
        std::vector<std::pair<float, float>> damper, spring; d.GetPoints("suspension", "damper-factor", damper); d.GetPoints("suspension", "spring-factor", spring);
        suspS.emplace_back(spring.begin(), spring.end()); suspD.emplace_back(damper.begin(), damper.end()); suspS_map[n] = suspS.size(); suspD_map[n] = suspD.size();
    }
    return true;
}

/* CAR::Load of the original: where the balls sit; then the engine, wheels and so on */
bool sim_car(CARDYNAMICS &cd, GAME &game, const std::string &path, SETTINGS &set, Scene &scene, FluidsXml &fluids, COLLISION_WORLD &world, const float at[3], const float rot[4]) {
    CONFIGFILE c; if (!c.Load(path)) return false;
    struct { const char *n; float *v; float d; } p[] = {{"com_ofs_L", &cd.com_ofs_L, 0}, {"com_ofs_H", &cd.com_ofs_H, 0}, {"radius", &cd.coll_R, .3f}, {"radius2mul", &cd.coll_R2m, .6f}, {"height", &cd.coll_H, .45f}, {"width", &cd.coll_W, .5f},
        {"offsetL", &cd.coll_Lofs, 0}, {"offsetW", &cd.coll_Wofs, 0}, {"offsetH", &cd.coll_Hofs, 0}, {"posLfront", &cd.coll_posLfront, 1.9f}, {"posLrear", &cd.coll_posLback, -1.9f}, {"FrWmul", &cd.coll_FrWmul, .2f}, {"FrHmul", &cd.coll_FrHmul, 1},
        {"TopWmul", &cd.coll_TopWmul, .8f}, {"TopFr", &cd.coll_TopFr, .4f}, {"TopMid", &cd.coll_TopMid, -.3f}, {"TopBack", &cd.coll_TopBack, -1.1f}, {"TopFrHm", &cd.coll_TopFrHm, .2f}, {"TopMidHm", &cd.coll_TopMidHm, .4f}, {"TopBackHm", &cd.coll_TopBackHm, .2f},
        {"FrontWm", &cd.coll_FrontWm, 1}, {"friction", &cd.coll_friction, .4f}, {"fluidTrigH", &cd.coll_flTrig_H, 0}, {"buoy_X", &cd.buoy_X, 1.2f}, {"buoy_Y", &cd.buoy_Y, .7f}, {"buoy_Z", &cd.buoy_Z, .4f}, {"buoy_Mul", &cd.buoy_Mul, 1}};
    for (auto &q : p) { *q.v = q.d; c.GetParam(std::string("collision.") + q.n, *q.v); }
    cd.coll_Lofs -= cd.com_ofs_L; cd.coll_Hofs -= cd.com_ofs_H; cd.coll_flTrig_H -= cd.com_ofs_H;
    if (!cd.Load(&game, c)) return false;
    float up = 0; c.GetParam("collision.start-offsetY", up); MATHVECTOR<Dbl, 3> pos; pos.Set(at[0], at[1], at[2] + up - .4f + cd.com_ofs_H); QUATERNION<Dbl> q(rot[0], rot[1], rot[2], rot[3]);
    cd.Init(&set, &scene, &fluids, world, pos, q); cd.ShiftGear(1); return true;
}
void sim_place(CARDYNAMICS &cd, const float at[3], const float rot[4], const float *vel, const float *omega) {
    btRigidBody &b = *cd.chassis; b.pos = btVector3(at[0], at[1], at[2]); b.rot = btQuaternion(rot[0], rot[1], rot[2], rot[3]); b.matrix(); b.vel = vel ? btVector3(vel[0], vel[1], vel[2]) : btVector3(); b.omega = omega ? btVector3(omega[0], omega[1], omega[2]) : btVector3();
    b.force = b.torque = btVector3(); cd.SynchronizeBody(); MATHVECTOR<Dbl, 3> zero(0);
    if (!vel) for (int i = 0; i < cd.numWheels; i++) { cd.wheel_velocity[i] = zero; cd.wheel[i].SetAngularVelocity(0); cd.suspension[i].displacement = 0; }
    if (!vel) { cd.ShiftGear(1); cd.engine.SetInitialConditions(); }
    cd.UpdateWheelTransform(); cd.UpdateWheelContacts(); cd.Update();
}
