// Vectors and matrices of the Renegade program for the Dreamcast. Z is up, one unit is a metre.
// (c) 2026 Pascal Papara. GPL v3 or later.
#pragma once
#include <cmath>
#include <cstdint>

struct Vec { float x, y, z; };
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec &operator+=(Vec &a, Vec b) { return a = a + b; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec a) { return sqrtf(dot(a, a)); }
inline float flat(Vec a) { return sqrtf(a.x * a.x + a.y * a.y); }
inline Vec unit(Vec a) { float l = length(a); return l > 1e-6f ? a * (1 / l) : Vec{0, 0, 1}; }
inline float clamp(float v, float low, float high) { return v < low ? low : v > high ? high : v; }
inline float smaller(float a, float b) { return a < b ? a : b; }
inline float larger(float a, float b) { return a > b ? a : b; }
constexpr float kPi = 3.14159265f;
inline float turned(float a) { while (a > kPi) a -= 2 * kPi; while (a < -kPi) a += 2 * kPi; return a; }
inline Vec ahead(float yaw, float pitch) { return {cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch)}; }

struct Quat { float x, y, z, w; };
struct Mat { Vec x, y, z, at; };            // columns
inline Vec turn(const Mat &m, Vec v) { return m.x * v.x + m.y * v.y + m.z * v.z; }
inline Vec operator*(const Mat &m, Vec v) { return turn(m, v) + m.at; }
inline Vec back(const Mat &m, Vec v) { return {dot(m.x, v), dot(m.y, v), dot(m.z, v)}; }     // without the place
inline Mat operator*(const Mat &a, const Mat &b) { return {turn(a, b.x), turn(a, b.y), turn(a, b.z), a * b.at}; }
inline Mat matrix(Quat q, Vec at) {
    return {{1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y)},
            {2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.w * q.x)},
            {2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)}, at};
}
// x looks along yaw and pitch
inline Mat facing(float yaw, float pitch, Vec at) {
    float c = cosf(yaw), s = sinf(yaw), d = cosf(pitch), t = sinf(pitch);
    return {{c * d, s * d, t}, {-s, c, 0}, {-c * t, -s * t, d}, at};
}
