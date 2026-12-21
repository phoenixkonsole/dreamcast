#pragma once
#include "dc_visibility.h"
#include <cmath>

namespace collision {
using visibility::Point;
using visibility::Bounds;
constexpr float radius=8;

inline Point sub(Point a,Point b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Point cross(Point a,Point b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline float dot(Point a,Point b) { return a.x*b.x+a.y*b.y+a.z*b.z; }

// With one axis moving, the swept camera box is itself a box.
inline Bounds sweep(Point a,Point b) {
    Bounds box={a,a};
    box.include(b);
    box.lo=sub(box.lo,{radius,radius,radius});
    box.hi=sub(box.hi,{-radius,-radius,-radius});
    return box;
}

inline bool overlaps(const Bounds &a,const Bounds &b) {
    return a.lo.x<b.hi.x && a.hi.x>b.lo.x && a.lo.y<b.hi.y &&
           a.hi.y>b.lo.y && a.lo.z<b.hi.z && a.hi.z>b.lo.z;
}

inline bool separates(Point axis,Point half,const Point *v) {
    float r=fabsf(axis.x)*half.x+fabsf(axis.y)*half.y+fabsf(axis.z)*half.z;
    if (r==0) return false;
    float a=dot(axis,v[0]),b=dot(axis,v[1]),c=dot(axis,v[2]);
    return (a>=r && b>=r && c>=r) || (a<=-r && b<=-r && c<=-r);
}

// Separating axis test: three box axes, face normal and nine edge axes.
// Tangent contact is allowed so the camera can slide along a wall.
inline bool intersects(const Bounds &box,const Point *p) {
    Bounds tri={p[0],p[0]};
    tri.include(p[1]);
    tri.include(p[2]);
    if (!overlaps(box,tri)) return false;
    Point half={(box.hi.x-box.lo.x)*0.5f,(box.hi.y-box.lo.y)*0.5f,
                (box.hi.z-box.lo.z)*0.5f};
    Point centre=sub(box.hi,half);
    Point v[]={sub(p[0],centre),sub(p[1],centre),sub(p[2],centre)};
    Point normal=cross(sub(p[1],p[0]),sub(p[2],p[0]));
    if ((!normal.x && !normal.y && !normal.z) || separates(normal,half,v)) return false;
    for (int i=0;i<3;++i) {
        Point e=sub(p[(i+1)%3],p[i]);
        if (separates({0,e.z,-e.y},half,v) || separates({-e.z,0,e.x},half,v) ||
            separates({e.y,-e.x,0},half,v)) return false;
    }
    return true;
}
}
