#include "../sys/dc_route.h"
#include <cassert>

int main() {
    using namespace route;
    float x=0, y=0;
    move(false,x,y,0,500);
    assert(y<=176 && y>170);
    move(false,x,y,300,0);
    assert(x<=52 && x>46); // hall rib
    x=0; y=140;
    move(true,x,y,500,0);
    assert(x<=92 && x>86); // first crate, even for one large step
    move(true,x,y,0,-140);
    move(true,x,y,800,0);
    assert(x<=496 && x>490);
    assert(action(false,false,600,0,false)==EnterBay);
    assert(action(false,false,600,80,false)==Stay);
    assert(action(true,false,210,0,false)==Stay);
    assert(action(true,false,210,0,true)==Collect);
    assert(action(true,true,210,0,true)==Stay);
    assert(action(true,true,-90,0,false)==EnterHall);
    assert(action(false,false,10,0,false)==Stay);
    assert(action(false,true,10,0,false)==Finish);
}
