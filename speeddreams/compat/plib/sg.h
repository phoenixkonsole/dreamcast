/* The few vector functions of PLIB's sg.h that the games use, written anew. (c) 2026 Pascal Papara, GPL v3 */
#ifndef SD_SG_H
#define SD_SG_H
#include <math.h>
#include <string.h>
typedef float SGfloat;
typedef SGfloat sgVec2[2], sgVec3[3], sgVec4[4], sgMat4[4][4], sgQuat[4];
struct sgCoord { sgVec3 xyz, hpr; };
#ifndef SG_DEGREES_TO_RADIANS
#define SG_DEGREES_TO_RADIANS .017453292519943f
#define SG_RADIANS_TO_DEGREES 57.29577951308f
#endif
static inline void sgSetVec2(SGfloat *d, float x, float y) { d[0] = x; d[1] = y; }
static inline void sgCopyVec2(SGfloat *d, const SGfloat *a) { d[0] = a[0]; d[1] = a[1]; }
static inline void sgAddVec2(SGfloat *d, const SGfloat *a) { d[0] += a[0]; d[1] += a[1]; }
static inline void sgAddVec2(SGfloat *d, const SGfloat *a, const SGfloat *b) { d[0] = a[0] + b[0]; d[1] = a[1] + b[1]; }
static inline void sgSubVec2(SGfloat *d, const SGfloat *a) { d[0] -= a[0]; d[1] -= a[1]; }
static inline void sgSubVec2(SGfloat *d, const SGfloat *a, const SGfloat *b) { d[0] = a[0] - b[0]; d[1] = a[1] - b[1]; }
static inline void sgNegateVec2(SGfloat *d) { d[0] = -d[0]; d[1] = -d[1]; }
static inline void sgScaleVec2(SGfloat *d, const SGfloat s) { d[0] *= s; d[1] *= s; }
static inline void sgScaleVec2(SGfloat *d, const SGfloat *a, const SGfloat s) { d[0] = a[0] * s; d[1] = a[1] * s; }
static inline SGfloat sgScalarProductVec2(const SGfloat *a, const SGfloat *b) { return a[0] * b[0] + a[1] * b[1]; }
static inline SGfloat sgLengthVec2(const SGfloat *a) { return sqrtf(a[0] * a[0] + a[1] * a[1]); }
static inline SGfloat sgDistanceVec2(const SGfloat *a, const SGfloat *b) { float x = a[0] - b[0], y = a[1] - b[1]; return sqrtf(x * x + y * y); }
static inline void sgNormaliseVec2(SGfloat *d) { float l = sgLengthVec2(d); if (l > 0) { d[0] /= l; d[1] /= l; } }
static inline void sgCopyVec3(SGfloat *d, const SGfloat *a) { d[0] = a[0]; d[1] = a[1]; d[2] = a[2]; }
static inline void sgSetVec3(SGfloat *d, float x, float y, float z) { d[0] = x; d[1] = y; d[2] = z; }
/* row vectors, as in PLIB: the translation is in m[3] */
static inline void sgMakeCoordMat4(sgMat4 m, float x, float y, float z, float h, float p, float r) {
    h *= SG_DEGREES_TO_RADIANS; p *= SG_DEGREES_TO_RADIANS; r *= SG_DEGREES_TO_RADIANS;
    float sh = sinf(h), ch = cosf(h), sp = sinf(p), cp = cosf(p), sr = sinf(r), cr = cosf(r);
    m[0][0] = ch * cr - sh * sr * sp; m[0][1] = sh * cr + ch * sr * sp; m[0][2] = -sr * cp; m[0][3] = 0;
    m[1][0] = -sh * cp; m[1][1] = ch * cp; m[1][2] = sp; m[1][3] = 0;
    m[2][0] = ch * sr + sh * cr * sp; m[2][1] = sh * sr - ch * cr * sp; m[2][2] = cr * cp; m[2][3] = 0;
    m[3][0] = x; m[3][1] = y; m[3][2] = z; m[3][3] = 1;
}
static inline void sgXformPnt3(SGfloat *d, const SGfloat *s, const sgMat4 m) {
    float x = s[0], y = s[1], z = s[2];
    for (int i = 0; i < 3; i++) d[i] = x * m[0][i] + y * m[1][i] + z * m[2][i] + m[3][i];
}
static inline void sgXformPnt3(SGfloat *d, const sgMat4 m) { sgXformPnt3(d, d, m); }
static inline void sgFullXformPnt3(SGfloat *d, const SGfloat *s, const sgMat4 m) { sgXformPnt3(d, s, m); }
static inline void sgFullXformPnt3(SGfloat *d, const sgMat4 m) { sgXformPnt3(d, d, m); }
static inline void sgXformVec3(SGfloat *d, const SGfloat *s, const sgMat4 m) {
    float x = s[0], y = s[1], z = s[2];
    for (int i = 0; i < 3; i++) d[i] = x * m[0][i] + y * m[1][i] + z * m[2][i];
}
static inline void sgXformVec3(SGfloat *d, const sgMat4 m) { sgXformVec3(d, d, m); }
#endif
