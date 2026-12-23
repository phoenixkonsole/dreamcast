#pragma once
#include "dc_visibility.h"
#include <cmath>
#include <cstdint>

namespace portal {
using visibility::Point;
using visibility::Bounds;
constexpr unsigned maxDoors=32, maxRooms=16, resident=6;
struct Link { uint32_t from,to; };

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
    bool narrow(const Door &parent, Point eye) {
        float nearX=parent.x-eye.x;
        if (fabsf(nearX)<0.001f) return true;
        float ratio=(x-eye.x)/nearX;
        if (ratio<=1) return false;
        y0=fmaxf(y0,eye.y+(parent.y0-eye.y)*ratio);
        y1=fminf(y1,eye.y+(parent.y1-eye.y)*ratio);
        z0=fmaxf(z0,eye.z+(parent.z0-eye.z)*ratio);
        z1=fminf(z1,eye.z+(parent.z1-eye.z)*ratio);
        return y0<=y1 && z0<=z1;
    }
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
// Each room has at most one entry and one exit plane. Several disjoint
// openings may share either plane. Increasing X makes cycles impossible.
inline bool validGraph(const Link *links,const Door *doors,unsigned n) {
    unsigned used=1, reachable=1;
    for (unsigned i=0;i<n;++i) {
        Link a=links[i];
        const Door &d=doors[i];
        if (a.from>=maxRooms || a.to>=maxRooms || a.from==a.to ||
            !a.to || !d.valid(2)) return false;
        used |= (1u<<a.from)|(1u<<a.to);
        for (unsigned j=0;j<i;++j) {
            Link b=links[j];
            const Door &e=doors[j];
            if (a.from==b.from || a.to==b.to) {
                if (d.x!=e.x || (d.y0<e.y1 && d.y1>e.y0 &&
                    d.z0<e.z1 && d.z1>e.z0)) return false;
            }
            if ((a.from==b.to && d.x<=e.x+16) ||
                (a.to==b.from && e.x<=d.x+16)) return false;
        }
    }
    for (unsigned pass=0;pass<maxRooms;++pass)
        for (unsigned i=0;i<n;++i)
            if (reachable&(1u<<links[i].from)) reachable|=1u<<links[i].to;
    return used==reachable;
}
static_assert(sizeof(Door)==24,"DCP1 door layout");
}
