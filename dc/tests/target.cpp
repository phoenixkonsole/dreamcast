#include "../sys/dc_target.h"
#include "../sys/dc_camera.h"
#include <cassert>
int main() {
    target::Rig rig;
    rig.pose(0);
    for (int i=0;i<target::Zones;++i) {
        auto b=rig.zones[i];
        assert(rig.hit({0,(b.lo.y+b.hi.y)/2,(b.lo.z+b.hi.z)/2},{1,0,0})==i);
    }
    assert(rig.hit({0,0,0},{-1,0,0})==-1);
    assert(rig.hit({0,100,0},{1,0,0})==-1);
    rig.pose(0.18f);
    assert(rig.zones[target::Head].lo.y < -10);
    assert(rig.zones[target::LeftLeg].lo.z == -48);
    assert(rig.hit({0,0,0},{1,0,0})==target::Chest);
    dcRates::Clock clock;
    unsigned ticks=0,poses=0,near=0,far=0;
    int total=0;
    unsigned char pending=0;
    for (int ms=0;ms<1000;ms+=10) ticks+=clock.advance(10);
    assert(ticks==60);
    for (unsigned frame=1;frame<=ticks;++frame) {
        total+=dcRates::rigidStep(frame,0,frame*1000/60-(frame-1)*1000/60,pending);
        poses+=dcRates::due(frame,2);
        near+=dcRates::due(frame,dcRates::aiPeriod(1024));
        far+=dcRates::due(frame,dcRates::aiPeriod(2048*2048));
    }
    assert(total==1000 && poses==30 && near==15 && far==5);
}
