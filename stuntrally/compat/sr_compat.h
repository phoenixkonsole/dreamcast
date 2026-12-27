/* What the driving physics of Stunt Rally wants from Bullet, Ogre and the rest of the game, as small as it goes.
   One rigid body for each car against the world of racekit. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include <cstdio>
#include <cmath>
#include <cassert>
#include <list>
#include <map>
#include <string>
#include <vector>
#include "rk_world.h"

typedef float btScalar;
class btVector3 {
    float v[3];
public:
    btVector3() : v{0, 0, 0} {}
    btVector3(float x, float y, float z) : v{x, y, z} {}
    float x() const { return v[0]; } float y() const { return v[1]; } float z() const { return v[2]; }
    float getX() const { return v[0]; } float getY() const { return v[1]; } float getZ() const { return v[2]; }
    float &operator[](int i) { return v[i]; } float operator[](int i) const { return v[i]; }
    operator const float *() const { return v; }
    btVector3 operator+(const btVector3 &o) const { return {v[0] + o.v[0], v[1] + o.v[1], v[2] + o.v[2]}; }
    btVector3 operator-(const btVector3 &o) const { return {v[0] - o.v[0], v[1] - o.v[1], v[2] - o.v[2]}; }
    btVector3 operator*(float s) const { return {v[0] * s, v[1] * s, v[2] * s}; }
    btVector3 &operator+=(const btVector3 &o) { for (int i = 0; i < 3; i++) v[i] += o.v[i]; return *this; }
    float dot(const btVector3 &o) const { return v[0] * o.v[0] + v[1] * o.v[1] + v[2] * o.v[2]; }
    btVector3 cross(const btVector3 &o) const { return {v[1] * o.v[2] - v[2] * o.v[1], v[2] * o.v[0] - v[0] * o.v[2], v[0] * o.v[1] - v[1] * o.v[0]}; }
    float length() const { return sqrtf(dot(*this)); }
};
inline btVector3 operator*(float s, const btVector3 &v) { return v * s; }

class btQuaternion {
public:
    float q[4];
    btQuaternion(float x = 0, float y = 0, float z = 0, float w = 1) : q{x, y, z, w} {}
    float x() const { return q[0]; } float y() const { return q[1]; } float z() const { return q[2]; } float w() const { return q[3]; }
};
class btMatrix3x3 { public: float m[9]; btMatrix3x3(float a, float b, float c, float d, float e, float f, float g, float h, float i) : m{a, b, c, d, e, f, g, h, i} {} };
class btCollisionObject {};
class btCollisionWorld;
class btActionInterface { public: virtual ~btActionInterface() {} };

/* the chassis: balls on a stiff body, like the btMultiSphereShape of the original */
class btRigidBody : public btCollisionObject {
public:
    btVector3 pos, vel, omega, force, torque, inertia; btQuaternion rot; float mass = 1, damping = 0, friction = .4f; int nball = 0;
    btVector3 ball[14]; float radius[14], R[9];          /* R: rows of the matrix of rot */
    void matrix();
    btVector3 turn(const btVector3 &a) const { return {R[0] * a[0] + R[1] * a[1] + R[2] * a[2], R[3] * a[0] + R[4] * a[1] + R[5] * a[2], R[6] * a[0] + R[7] * a[1] + R[8] * a[2]}; }
    btVector3 back(const btVector3 &a) const { return {R[0] * a[0] + R[3] * a[1] + R[6] * a[2], R[1] * a[0] + R[4] * a[1] + R[7] * a[2], R[2] * a[0] + R[5] * a[1] + R[8] * a[2]}; }
    btVector3 spin(const btVector3 &t) const { btVector3 l = back(t); return turn({l[0] / inertia[0], l[1] / inertia[1], l[2] / inertia[2]}); }     /* what a torque does */
    const btVector3 &getLinearVelocity() const { return vel; } void setLinearVelocity(const btVector3 &v) { vel = v; }
    const btVector3 &getAngularVelocity() const { return omega; } void setAngularVelocity(const btVector3 &v) { omega = v; }
    const btVector3 &getCenterOfMassPosition() const { return pos; } const btQuaternion &getOrientation() const { return rot; }
    void translate(const btVector3 &v) { pos += v; }
    void applyCentralForce(const btVector3 &f) { force += f; }
    void applyTorque(const btVector3 &t) { torque += t; }
    void applyForce(const btVector3 &f, const btVector3 &at) { force += f; torque += at.cross(f); }
};

namespace Ogre {
    struct Vector3 { float x, y, z; Vector3(float a = 0, float b = 0, float c = 0) : x(a), y(b), z(c) {}
        float length() const { return sqrtf(x * x + y * y + z * z); } void normalise() { float l = length(); if (l > 1e-8f) { x /= l; y /= l; z /= l; } } };
}
void LogO(const std::string &s);
std::string toStr(int v); std::string fToStr(float v, int prec = 2, int width = 0);

struct FluidParams { float density, angularDrag, linearDrag, linearDrag2, heightVelRes, fDamage, whMaxAngVel, bumpFqX, bumpFqY, whForceLong, whForceUp, whSteerMul, bumpAng, whSpinDamp, bumpAmp; int bWhForce, idParticles; };
struct FluidsXml { std::vector<FluidParams> fls; };
struct FluidBox { Ogre::Vector3 pos, size; int id; float yaw; };     /* pos.y: the height of the surface, as in the original; x, z: x and y of the physics */
struct TerLayer { float fDamage; int surfId; };
struct TerData { std::vector<TerLayer> layersAll; std::vector<int> layers; std::vector<TerLayer> layerRoad; };
struct Scene { std::vector<FluidBox> fluids; TerData td; float windAmt = 0, fHDamage = 0, fogHeight = -300, fogHDensity = 100; };
struct SETTINGS {
    struct { int damage_type = 1, flip_type = 2, boost_type = 2; float boost_power = 1, boost_max = 6, boost_min = 2, boost_per_km = 1, boost_add_sec = .1f; bool collis_cars = false; } game;
    int dyn_iter = 12; float fov_smooth = 5;
};

#include "tracksurface.h"
class CARDYNAMICS; class CONFIGFILE; class COLLISION_CONTACT;
enum { SU_Road = 1, SU_Pipe = 2, SU_RoadWall = 3 };
class COLLISION_WORLD {
public:
    const rkWorld *w = nullptr; const Scene *scene = nullptr; std::vector<TRACKSURFACE> *surfaces = nullptr;
    bool CastRay(const MATHVECTOR<float, 3> &origin, const MATHVECTOR<float, 3> &direction, float length, const btCollisionObject *caster, COLLISION_CONTACT &contact,
                 CARDYNAMICS *cd, int wheel, bool ignoreCars, bool camTilt, bool camDist = false) const;
    static const btCollisionObject solid;                /* stands for whatever a wheel touches */
};
class GAME {
public:
    struct { float pretime = 0; } timer;
    std::vector<CARTIRE> tires; std::map<std::string, int> tires_map, surf_map, suspS_map, suspD_map; std::vector<TRACKSURFACE> surfaces;
    std::vector<std::vector<std::pair<float, float>>> suspS, suspD;
    bool LoadAll(const std::string &folder);
};
