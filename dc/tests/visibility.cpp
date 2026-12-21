#include "../sys/dc_visibility.h"
#include <cassert>
#include <cmath>
#include <random>

using namespace visibility;

static unsigned mask(Point p, Point eye, float c, float s, float cp, float sp) {
    float x=p.x-eye.x, y=p.y-eye.y, z=p.z-eye.z;
    float depth=x*c+y*s;
    float u=x*s-y*c, v=z*cp-depth*sp, w=depth*cp+z*sp;
    return (w<2) | ((u < -w)<<1) | ((u>w)<<2) |
           ((v < -0.75f*w)<<3) | ((v>0.75f*w)<<4);
}

int main() {
    auto outside=[](Point p) {
        return Bounds{p,p}.outside({},1,0,1,0);
    };
    assert(!outside({2,2,1.5f}));
    assert(!outside({2,-2,-1.5f}));
    assert(outside({1.99f,0,0}));
    assert(outside({2,2.01f,0}));
    assert(outside({2,-2.01f,0}));
    assert(outside({2,0,1.51f}));
    assert(outside({2,0,-1.51f}));
    Bounds spanning={{-10,-50,-50},{-10,-50,-50}};
    spanning.include({10,50,50});
    assert(!spanning.outside({},1,0,1,0));

    std::mt19937 rng(29);
    std::uniform_real_distribution<float> pos(-3000,3000), extent(0,500);
    std::uniform_real_distribution<float> yaw(-3.15f,3.15f), pitch(-1.45f,1.45f);
    unsigned rejected=0;
    for (unsigned i=0;i<50000;++i) {
        Point eye={pos(rng),pos(rng),pos(rng)};
        Point a={pos(rng),pos(rng),pos(rng)};
        Point b={a.x+extent(rng),a.y+extent(rng),a.z+extent(rng)};
        float h=yaw(rng), v=pitch(rng);
        float c=cosf(h), s=sinf(h), cp=cosf(v), sp=sinf(v);
        Bounds box={a,b};
        if (!box.outside(eye,c,s,cp,sp)) continue;
        ++rejected;
        unsigned shared=31;
        for (int j=0;j<8;++j) {
            Point p={j&1 ? a.x:b.x, j&2 ? a.y:b.y, j&4 ? a.z:b.z};
            shared &= mask(p,eye,c,s,cp,sp);
        }
        // Every rejected box must lie entirely outside a single clip plane.
        assert(shared);
    }
    assert(rejected>10000);
}
