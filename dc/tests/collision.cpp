#include "../sys/dc_collision.h"
#include <cassert>

int main() {
    using namespace collision;
    Point wall[]={{10,-60,-60},{10,60,-60},{10,0,60}};
    assert(intersects(sweep({-90,0,0},{90,0,0}),wall));
    assert(intersects(sweep({90,0,0},{-90,0,0}),wall));
    assert(!intersects(sweep({0,0,0},{2,0,0}),wall));
    assert(!intersects(sweep({2,0,0},{2,12,0}),wall));
    assert(intersects(sweep({2,0,0},{2.1f,0,0}),wall));
    // Inside the triangle's bounding box but outside its slanted edge.
    assert(!intersects(sweep({0,50,45},{20,50,45}),wall));
    Point ramp[]={{-40,-50,-40},{40,-50,40},{0,60,0}};
    assert(intersects(sweep({0,0,30},{0,0,-30}),ramp));
    assert(!intersects(sweep({0,0,30},{0,0,20}),ramp));
    Point floor[]={{-100,-100,-48},{100,-100,-48},{0,100,-48}};
    assert(!intersects(sweep({0,0,0},{0,0,-40}),floor));
    assert(intersects(sweep({0,0,0},{0,0,-41}),floor));
    Point line[]={{0,0,0},{1,1,1},{2,2,2}};
    assert(!intersects(sweep({0,0,0},{1,0,0}),line));
}
