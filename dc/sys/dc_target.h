#pragma once
#include "dc_visibility.h"
#include "../include/dc_rates.h"
#include <cmath>
#ifdef __sh__
#include <dc/matrix.h>
#include <dc/fmath.h>
#endif

namespace target {
using visibility::Point;
using visibility::Bounds;
enum Zone { Head, Chest, Pelvis, LeftLeg, RightLeg, Zones };
constexpr Bounds bind[Zones]={
    {{-5,-5,4},{5,5,15}},{{-6,-8,-16},{6,8,4}},{{-5,-7,-24},{5,7,-16}},
    {{-4,1,-48},{4,7,-24}},{{-4,-7,-48},{4,-1,-24}}
};
// Hysteresis avoids repeatedly changing cadence near a distance boundary.
inline unsigned posePeriod(float distanceSquared,unsigned previous) {
    float farLimit=previous==6 ? 80.f : 88.f;
    float midLimit=previous>=4 ? 48.f : 56.f;
    return distanceSquared>=farLimit*farLimit ? 6 : distanceSquared>=midLimit*midLimit ? 4 : 2;
}

inline float distance2(Point a,Point b) {
    float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
    return x*x+y*y+z*z;
}

// Omit only outward-wound faces that stay back-facing throughout the
// eight-unit camera movement allowed between mesh rebuilds.
inline bool behind(const Point *p,Point eye) {
    Point a=p[0],b=p[1],c=p[2];
    float u=b.x-a.x,v=b.y-a.y,w=b.z-a.z;
    float i=c.x-a.x,j=c.y-a.y,k=c.z-a.z;
    float x=v*k-w*j,y=w*i-u*k,z=u*j-v*i;
    float dot=x*(eye.x-a.x)+y*(eye.y-a.y)+z*(eye.z-a.z);
    return dot<0 && dot*dot>64*(x*x+y*y+z*z);
}

// Two-bone rig. The base is fixed and the upper bone rotates about the hip.
inline Point skin(Point p,float weight,float c,float s) {
    Point q;
#ifdef __sh__
    mat_trans_single3_nodiv_nomod(p.x,p.y,p.z,q.x,q.y,q.z);
    (void)c; (void)s;
    q.y=fipr(p.y,q.y,0,0,1-weight,weight,0,0);
    q.z=fipr(p.z,q.z,0,0,1-weight,weight,0,0);
#else
    q.y=(1-weight)*p.y+weight*(p.y*c-(p.z+24)*s);
    q.z=(1-weight)*p.z+weight*(p.y*s+(p.z+24)*c-24);
#endif
    return {p.x,q.y,q.z};
}

struct Rig {
    Point corners[Zones][8];
    Bounds zones[Zones];
    void pose(float angle,Point origin={36,0,0}) {
        float c=cosf(angle),s=sinf(angle);
#ifdef __sh__
        matrix_t bone={{1,0,0,0},{0,c,s,0},{0,-s,c,0},{0,-24*s,24*c-24,1}};
        mat_load(&bone);
#endif
        for (int i=0;i<Zones;++i) {
            const Bounds &b=bind[i];
            for (int j=0;j<8;++j) {
                Point p={j&1?b.hi.x:b.lo.x,j&2?b.hi.y:b.lo.y,j&4?b.hi.z:b.lo.z};
                float w=p.z<=-24 ? 0 : p.z<=-16 ? 0.5f : 1;
                Point q=skin(p,w,c,s);
                q.x+=origin.x; q.y+=origin.y; q.z+=origin.z;
                corners[i][j]=q;
                if (!j) zones[i]={q,q};
                else zones[i].include(q);
            }
        }
    }

    // Closest positive intersection with the five posed hit boxes.
    int hit(Point origin,Point ray) const {
        int result=-1;
        float best=65536;
        for (int i=0;i<Zones;++i) {
            const Bounds &b=zones[i];
            float nearT=0,farT=best;
            if (slab(origin.x,ray.x,b.lo.x,b.hi.x,nearT,farT) &&
                slab(origin.y,ray.y,b.lo.y,b.hi.y,nearT,farT) &&
                slab(origin.z,ray.z,b.lo.z,b.hi.z,nearT,farT) && nearT<best) {
                best=nearT;
                result=i;
            }
        }
        return result;
    }
    static bool slab(float orig,float dir,float lo,float hi,float &a,float &b) {
        if (fabsf(dir)<0.000001f) return orig>=lo && orig<=hi;
        float t=(lo-orig)/dir,u=(hi-orig)/dir;
        a=fmaxf(a,fminf(t,u));
        b=fminf(b,fmaxf(t,u));
        return a<=b;
    }
};

constexpr unsigned char boxFaces[12][3]={
    {0,2,3},{0,3,1},{4,5,7},{4,7,6},{0,1,5},{0,5,4},
    {2,6,7},{2,7,3},{0,4,6},{0,6,2},{1,3,7},{1,7,5}
};
}
