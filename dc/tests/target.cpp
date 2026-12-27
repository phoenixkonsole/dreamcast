#include "../sys/dc_target.h"
#include "../sys/dc_camera.h"
#include <cassert>
#include <cstdio>
namespace calibration {
using visibility::Point;
struct Triangle { Point p[3]; unsigned color; };
constexpr unsigned groupSize=8;
Point eye;
namespace rooms { int current; }
void prepareFaces(Triangle *,unsigned,visibility::Bounds *) {}
#include "../sys/dc_dummy.inl"

void testInstances() {
    dummy::Actor a,b;
    eye={-60,0,-15};
    a.origin={-12,-20,0};
    b.origin={38,83,0};
    a.selectPeriod();
    b.selectPeriod();
    assert(a.period==2 && b.period==6);
    a.pose(0);
    a.build();
    b.pose(0);
    b.build();
    assert(a.faceCount==60 && b.faceCount>0 && b.faceCount<60);
    assert(a.rig.hit({-60,-20,-6},{1,0,0})==target::Chest);
    assert(b.rig.hit({-60,-20,-6},{1,0,0})==-1);
    assert(b.rig.hit({-60,83,-6},{1,0,0})==target::Chest);
    auto before=a.rig.corners[target::Head][0];
    b.pose(30,8);
    b.build(target::Chest);
    assert(a.rig.corners[target::Head][0].y==before.y);
    assert(a.faces[12].color==0x459aaa);
}

void testCadence() {
    dummy::reset();
    dummy::enabled=true;
    for (unsigned level=0;level<3;++level) {
        eye={level==0 ? 0.f : level==1 ? -28.f : -56.f,0,0};
        dummy::update(0,false,1,0,1,0);
        unsigned poses=0;
        for (int step=0;step<100;++step) {
            float previous=dummy::actor.rig.corners[target::Head][0].y;
            dummy::update(.01f,false,1,0,1,0);
            if (previous!=dummy::actor.rig.corners[target::Head][0].y) ++poses;
        }
        assert(poses==60/(2+2*level));
        assert(level ? dummy::actor.faceCount>0 && dummy::actor.faceCount<60 : dummy::actor.faceCount==60);
    }
    assert(target::posePeriod(52*52,2)==2 && target::posePeriod(52*52,4)==4);
    assert(target::posePeriod(84*84,4)==4 && target::posePeriod(84*84,6)==6);
    float previous=dummy::actor.rig.corners[target::Head][0].y;
    dummy::update(.017f,true,1,0,1,0);
    assert(dummy::tick==181 && dummy::selected==target::Chest && dummy::flash==12);
    assert(dummy::actor.rig.corners[target::Head][0].y!=previous);
    eye.y=9;
    dummy::update(0,false,1,0,1,0);
    assert(dummy::actor.builtAt.y==9);
    dummy::update(.2f,false,1,0,1,0);
    assert(!dummy::flash);
    rooms::current=1;
    dummy::update(.1f,false,1,0,1,0);
    assert(!dummy::visible && dummy::tick==193);
}
}

int main() {
    calibration::testInstances();
    calibration::testCadence();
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
    // two players: steps of two tics, from an even or an odd one on. Everybody
    // has as many turns as before.
    dcRates::ticsPerStep()=2;
    for (unsigned first=0;first<2;++first) for (unsigned id=0;id<12;++id) {
        unsigned half=0,quarter=0,twelfth=0;
        for (unsigned frame=first+2;frame<=first+240;frame+=2) {
            half+=dcRates::due(frame,2,id);
            quarter+=dcRates::due(frame,4,id);
            twelfth+=dcRates::due(frame,12,id);
        }
        assert(half==120 && quarter==60 && twelfth==20);
    }
    dcRates::ticsPerStep()=1;
}
