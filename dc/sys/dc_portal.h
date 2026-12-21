#pragma once
#include "dc_visibility.h"
#include <cmath>
#include <cstdint>

namespace portal {
using visibility::Point;
using visibility::Bounds;
constexpr unsigned maxDoors=15;

struct Door {
    float x,y0,y1,z0,z1;
    uint32_t closed;

    bool valid(float last) const {
        return x>last && x<=65536 && y0>=-65536 && y0<y1 && y1<=65536 &&
               z0>=-65536 && z0<z1 && z1<=65536 && closed<=1;
    }
    bool inside(Point p) const {
        return p.y>=y0 && p.y<=y1 && p.z>=z0 && p.z<=z1;
    }
    bool crosses(Point from, Point to) const {
        if (closed || from.x==to.x) return false;
        float t=(x-from.x)/(to.x-from.x);
        return t>=0 && t<=1 && inside({x,from.y+t*(to.y-from.y),from.z+t*(to.z-from.z)});
    }
    bool visible(Point eye,float c,float s,float cp,float sp) const {
        // Keep a near opening visible while the camera crosses the near plane.
        Bounds box={{x-2,y0-2,z0-2},{x+2,y1+2,z1+2}};
        return !box.outside(eye,c,s,cp,sp);
    }
    // Project the four edges of the opening into the adjacent room.
    // Reject only if every vertex in the box lies beyond the same edge.
    bool hides(const Bounds &box,Point eye) const {
        float d=fabsf(x-eye.x);
        if (d<0.01f) return false;
        float a=eye.x<x ? box.lo.x-eye.x : eye.x-box.hi.x;
        float b=eye.x<x ? box.hi.x-eye.x : eye.x-box.lo.x;
        if (a<d) return false;
        return (box.hi.y-eye.y)*d < (y0-eye.y)*(y0>eye.y?a:b)-1 ||
               (box.lo.y-eye.y)*d > (y1-eye.y)*(y1>eye.y?b:a)+1 ||
               (box.hi.z-eye.z)*d < (z0-eye.z)*(z0>eye.z?a:b)-1 ||
               (box.lo.z-eye.z)*d > (z1-eye.z)*(z1>eye.z?b:a)+1;
    }
};
static_assert(sizeof(Door)==24,"DCP1 door layout");
}
