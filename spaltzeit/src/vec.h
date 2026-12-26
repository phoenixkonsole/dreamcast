#pragma once
#include <cmath>

struct Vec { float x = 0, y = 0, z = 0; };
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec a) { return sqrtf(dot(a, a)); }
inline Vec unit(Vec a) { float d = dot(a, a); return d > 1e-12f ? a * (1 / sqrtf(d)) : Vec{0, 0, 1}; }
inline Vec mix(Vec a, Vec b, float t) { return a + (b - a) * t; }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
inline float flat(Vec a, Vec b) { float x = a.x - b.x, y = a.y - b.y; return sqrtf(x * x + y * y); }
constexpr float PI = 3.14159265f;
inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
inline float approach(float v, float to, float step) { return v < to ? fminf(v + step, to) : fmaxf(v - step, to); }
