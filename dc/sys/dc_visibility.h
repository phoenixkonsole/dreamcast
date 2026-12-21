#pragma once

namespace visibility {
struct Point { float x,y,z; };

struct Bounds {
    Point lo,hi;

    void include(Point p) {
        if (p.x<lo.x) lo.x=p.x;
        if (p.y<lo.y) lo.y=p.y;
        if (p.z<lo.z) lo.z=p.z;
        if (p.x>hi.x) hi.x=p.x;
        if (p.y>hi.y) hi.y=p.y;
        if (p.z>hi.z) hi.z=p.z;
    }

    // Bound each camera coordinate separately, in the same arithmetic order
    // as the vertex transform. Pitch is limited to +/-1.45, so cp is positive.
    bool outside(Point eye, float c, float s, float cp, float sp) const {
        float x0=lo.x-eye.x, x1=hi.x-eye.x;
        float y0=lo.y-eye.y, y1=hi.y-eye.y;
        float z0=lo.z-eye.z, z1=hi.z-eye.z;
        float farDepth=(c<0 ? x0:x1)*c+(s<0 ? y0:y1)*s;
        float farZ=farDepth*cp+(sp<0 ? z0:z1)*sp;
        if (farZ<2) return true;
        float left=(s<0 ? x1:x0)*s-(c<0 ? y0:y1)*c;
        float right=(s<0 ? x0:x1)*s-(c<0 ? y1:y0)*c;
        if (left>farZ || right< -farZ) return true;
        float nearDepth=(c<0 ? x1:x0)*c+(s<0 ? y1:y0)*s;
        float bottom=z0*cp-(sp<0 ? nearDepth:farDepth)*sp;
        float top=z1*cp-(sp<0 ? farDepth:nearDepth)*sp;
        return bottom>0.75f*farZ || top< -0.75f*farZ;
    }
};
}
