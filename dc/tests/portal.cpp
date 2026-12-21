#include "../sys/dc_portal.h"
#include <cassert>
#include <limits>

int main() {
    portal::Door d={10,-2,2,-3,3,0};
    assert(d.valid(0) && !d.valid(10));
    assert(d.visible({},1,0,1,0));
    assert(!d.visible({},-1,0,1,0));
    assert(d.visible({9,0,0},1,0,1,0));
    assert(d.crosses({8,0,0},{12,0,0}));
    assert(d.crosses({12,0,0},{8,0,0}));
    assert(!d.crosses({8,0,0},{9,0,0}));
    assert(!d.crosses({8,5,0},{12,0,0}));
    assert(!d.crosses({8,0,4},{12,0,4}));
    assert(d.crosses({8,3,0},{12,1,0}));
    d.closed=1;
    assert(!d.crosses({8,0,0},{12,0,0}));
    assert(d.hides({{20,9,0},{30,10,1}},{}));
    assert(d.hides({{20,-1,-20},{30,1,-11}},{}));
    assert(!d.hides({{20,4,0},{30,8,1}},{}));
    assert(!d.hides({{20,-100,0},{30,100,1}},{}));
    assert(d.hides({{-10,8,0},{0,10,1}},{20,0,0}));
    assert(!d.hides({{-10,4,0},{0,10,1}},{20,0,0}));
    d.closed=2;
    assert(!d.valid(0));
    d.closed=0;
    d.z1=std::numeric_limits<float>::quiet_NaN();
    assert(!d.valid(0));
}
