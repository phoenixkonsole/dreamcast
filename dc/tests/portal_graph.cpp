// Exercise the real traversal without a controller, drive or PowerVR.
#include "../sys/dc_portal.h"
#include "../sys/dc_collision.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <new>
#include "host_disc.h"

namespace test {
using visibility::Point;
struct Triangle { Point p[3]; uint32_t color; };
Point eye;
constexpr unsigned maxFaces=2400, groupSize=8;
void prepareFaces(Triangle *faces,unsigned n,visibility::Bounds *bounds) {
    for (unsigned i=0;i<n;++i) {
        auto &b=bounds[i/groupSize];
        if (i%groupSize==0) b={faces[i].p[0],faces[i].p[0]};
        for (auto v:faces[i].p) b.include(v);
    }
}
bool initPanels() { return true; }
FILE *fixture;
FILE *fopen(const char *,const char *) {
    if (fixture) {
        FILE *f=fixture;
        fixture=nullptr;
        return f;
    }
    FILE *f=tmpfile();
    assert(f);
    unsigned count=65;
    fwrite("DCA1",1,4,f);
    fwrite(&count,4,1,f);
    Triangle faces[65]={};
    fwrite(faces,sizeof(faces),1,f);
    rewind(f);
    return f;
}
#include "../sys/dc_stream.inl"

void testStripEdges() {
    rooms::IndexedFace faces[]={{{2,0,1},1,2},{{2,1,3},1,2},
                                {{2,3,4},1,2},{{4,3,5},1,2}};
    rooms::IndexedMesh mesh;
    mesh.triangles=faces;
    assert(mesh.extendsStrip(2,2) && mesh.extendsStrip(3,3));
    assert(!mesh.extendsStrip(3,2));
    faces[2].hi|=0x1800; // Reuse and SameRGB are not material bits.
    assert(mesh.extendsStrip(2,2));
    faces[2].hi|=0x0100; // Different texture projection.
    assert(!mesh.extendsStrip(2,2));
    faces[2].hi=2;
    faces[2].lo=3;
    assert(!mesh.extendsStrip(2,2));
    faces[2].lo=1;
    faces[2].index[0]=3;
    faces[2].index[1]=2;
    assert(!mesh.extendsStrip(2,2));
}

void testIndexed(bool baked) {
    using namespace rooms;
    for (unsigned fault=0;fault<=(baked ? 8u : 7u);++fault) {
        fixture=tmpfile();
        assert(fixture);
        unsigned size=65,vertices=fault==1 ? 196 : 3;
        int32_t base[3]={-160,-160,-768};
        if (fault==2) base[0]=65536*16;
        GridPoint points[]={{0,0,0},{320,0,0},{0,320,0}};
        IndexedFace face={{0,1,2},0x1234,0xff56};
        fwrite(baked ? "DCA3" : "DCA2",1,4,fixture);
        fwrite(&size,4,1,fixture);
        fwrite(&vertices,4,1,fixture);
        fwrite(base,sizeof(base),1,fixture);
        fwrite(points,sizeof(points),1,fixture);
        uint16_t samples[]={0,32768,65535};
        if (baked) fwrite(samples,2,fault==8 ? 2 : 3,fixture);
        if (fault!=8) {
            for (unsigned i=0;i<64;++i) fwrite(&face,sizeof(face),1,fixture);
            if (fault==3) face.index[2]=3;
            if (fault==4) face.index[2]=1;
            fwrite(&face,1,sizeof(face)-(fault==5),fixture);
            if (fault==6) fputc(0,fixture);
            if (fault==7) {
                fseek(fixture,8,SEEK_SET);
                unsigned zero=0;
                fwrite(&zero,4,1,fixture);
            }
        }
        rewind(fixture);
        Slot r;
        if (r.begin(0)) {
            assert(r.step() && !r.ready());
            r.step();
        }
        assert(r.ready()==(fault==0));
        if (!fault) {
            assert(!r.faces && r.bytes()==18+(baked ? 6 : 0)+650+9*sizeof(visibility::Bounds));
            if (baked) assert(!memcmp(r.indexed.lighting,samples,sizeof(samples)));
            else assert(!r.indexed.lighting);
            Triangle t;
            r.indexed.decode(64,t);
            assert(t.p[0].x==-10 && t.p[1].x==10 && t.p[2].y==10);
            assert(t.color==0xff561234);
            assert(blocked(r,{{-6,-6,-49},{-4,-4,-47}}));
            assert(!blocked(r,{{4,4,-49},{6,6,-47}}));
        } else assert(!r.file && !r.indexed.lighting && !r.indexed.vertices && !r.indexed.triangles && !r.boxes);
        r.clear();
    }
}

void testGeometryLod() {
    using namespace rooms;
    for (unsigned fault=0;fault<6;++fault) {
        fixture=tmpfile();
        assert(fixture);
        unsigned header[]={2,4,0,0,0};
        GridPoint points[]={{0,0,0},{320,0,0},{320,320,0},{0,320,0}};
        IndexedFace faces[]={{{0,1,2},1,2},{{0,2,3},1,2},{{0,1,2},1,2}};
        unsigned lod[]={fault==1 ? 0u : fault==2 ? 2u : 1u,fault==3 ? 2u : 0u};
        if (fault==4) faces[2].index[2]=4;
        fwrite("DCA4",1,4,fixture);
        fwrite(header,1,sizeof(header),fixture);
        fwrite(points,1,sizeof(points),fixture);
        fwrite(lod,1,sizeof(lod),fixture);
        fwrite(faces,1,sizeof(faces)-(fault==5),fixture);
        rewind(fixture);
        Slot r;
        if (r.begin(1)) {
            assert(r.step() && !r.ready());
            r.step();
        }
        assert(r.ready()==(fault==0));
        if (!fault) {
            assert(r.bytes()==24+30+2*sizeof(visibility::Bounds));
            assert(r.farMesh().vertices==r.indexed.vertices && !r.indexed.lighting);
            viewCount=2;
            views[1].room=1;
            views[1].window.x=160;
            assert(r.useDistant());
            views[1].window.x=130;
            assert(r.useDistant());
            views[2]=views[1];
            views[2].window.x=127;
            viewCount=3;
            assert(!r.useDistant());
            viewCount=2;
            assert(!r.useDistant());
            viewCount=0;
            // Only the second full-detail triangle covers this corner.
            assert(blocked(r,{{1,17,-1},{3,19,1}}));
        } else assert(!r.file && !r.farFaces && !r.farBoxes && !r.indexed.vertices);
        r.clear();
    }
}

void testPvs() {
    for (unsigned fault=0;fault<5;++fault) {
        FILE *f=tmpfile();
        assert(f);
        unsigned n=1;
        portal::Link link={0,1};
        portal::Door door={48,8,88,-48,48,1};
        uint16_t masks[portal::maxRooms];
        for (unsigned i=0;i<portal::maxRooms;++i) masks[i]=1u<<i;
        if (fault!=1) masks[0]=masks[1]=3;
        if (fault==2) masks[1]=2;
        if (fault==3) masks[0]=2;
        fwrite("DCP3",1,4,f);
        fwrite(&n,4,1,f);
        fwrite(&link,sizeof(link),1,f);
        fwrite(&door,sizeof(door),1,f);
        fwrite(masks,1,sizeof(masks)-(fault==4),f);
        rewind(f);
        assert(rooms::open(f)==(fault==0));
        if (!fault) assert(rooms::hasPvs && rooms::pvs[0]==3);
        rooms::close();
    }
}

void settle() {
    for (unsigned frame=0;frame<24;++frame) {
        awaitDisc();
        rooms::traverse(1,0,1,0);
        unsigned loaded=rooms::pending>=0 ? 1 : 0;
        for (auto &s:rooms::slots) if (s.faces || s.indexed.triangles) ++loaded;
        assert(loaded<=portal::resident);
    }
}
unsigned paths(unsigned room) {
    unsigned n=0;
    for (unsigned i=0;i<rooms::viewCount;++i) n+=rooms::views[i].room==room;
    return n;
}
void testMotion() {
    using namespace rooms;
    rooms::close();
    Slot &r=slot(0);
    assert(r.begin(0));
    while (r.file) assert(r.step());
    // Flat floor, 12-unit step, then a 20-unit wall above that step.
    r.faces[0]={{{-200,-200,-48},{200,-200,-48},{0,200,-48}},0};
    r.faces[1]={{{24,-60,-48},{24,60,-48},{24,0,-36}},0};
    r.faces[2]={{{24,-60,-36},{24,60,-36},{96,0,-36}},0};
    r.faces[3]={{{64,-60,-36},{64,60,-36},{64,0,-16}},0};
    prepareFaces(r.faces,r.size,r.boxes);
    eye={0,0,20};
    for (int i=0;i<60;++i) walk(0,0,1.0f/60,false);
    assert(motion.grounded && fabsf(eye.z)<0.05f);
    walk(0,0,1.0f/60,true);
    assert(!motion.grounded && motion.velocity>0);
    float launch=motion.velocity,peak=eye.z;
    for (int i=0;i<60;++i) {
        walk(0,0,1.0f/60,i==10);
        if (i==10) assert(motion.velocity<launch/2); // No double jump.
        if (eye.z>peak) peak=eye.z;
    }
    assert(peak>29 && peak<31 && motion.grounded);
    for (int i=0;i<20;++i) walk(2,0,1.0f/60,false);
    assert(eye.x==40 && fabsf(eye.z-12)<0.05f);
    for (int i=0;i<20;++i) walk(2,0,1.0f/60,false);
    assert(eye.x==56);
    for (int i=0;i<25;++i) walk(-2,0,1.0f/60,false);
    assert(eye.x==6 && fabsf(eye.z)<0.05f);
    // Head clearance blocks the same step, and cuts short a jump.
    r.faces[4]={{{-100,-100,14},{150,-100,14},{0,150,14}},0};
    prepareFaces(r.faces,r.size,r.boxes);
    for (int i=0;i<12;++i) walk(2,0,1.0f/60,false);
    assert(eye.x==16);
    walk(0,0,0.08f,true);
    assert(eye.z<=6 && motion.velocity<=0);
    rooms::close();
}

void run() {
    using namespace rooms;
    portal::Door d[]={{48,8,88,-48,48,0},{48,-88,-8,-48,48,0},
                      {160,8,88,-48,48,0},{160,-88,-8,-48,48,0},
                      {272,-80,80,-48,48,0}};
    portal::Link e[]={{0,1},{0,2},{1,3},{2,3},{3,4}};
    assert(portal::validGraph(e,d,5));
    memcpy(links,e,sizeof(e));
    memcpy(doors,d,sizeof(d));
    doorCount=5;
    assert(slot(0).begin(0));
    assert(slot(0).step() && !slot(0).ready());
    assert(slot(0).step() && slot(0).ready());
    settle();
    assert(paths(3)==2 && paths(4)==2);
    assert(hidden(4,{{290,-1,-1},{300,1,1}}));
    assert(!hidden(4,{{290,60,-1},{300,65,1}}));
    doors[0].closed=1;
    settle();
    assert(slot(1).ready() && !paths(1) && paths(3)==1 && paths(4)==1);
    assert(hidden(4,{{290,60,-1},{300,65,1}}));
    doors[1].closed=1;
    settle();
    assert(viewCount==1 && slot(3).ready() && slot(4).ready());
    doors[0].closed=0;
    doors[2].closed=1;
    settle();
    assert(paths(1)==1 && !paths(3) && panel[2]);
    doors[2].closed=0;
    doors[2].y0=-88;
    doors[2].y1=-8;
    settle();
    assert(!paths(3)); // No ray can cross both openings.
    rooms::close();
    doorCount=12;
    for (unsigned i=0;i<doorCount;++i) {
        links[i]={i,i+1};
        doors[i]={float(48+112*i),-32,32,-48,48,0};
    }
    assert(slot(0).begin(0));
    while (slot(0).file) assert(slot(0).step());
    settle();
    assert(viewCount==portal::resident && panel[portal::resident-1]);
    // The camera is still partly inside the first opening when its
    // next step would hit the second door, 17 units further along.
    doors[1].x=65;
    doors[1].closed=1;
    eye={39,0,0};
    moveAxis({51,0,0});
    assert(current==1);
    moveAxis({63,0,0});
    assert(eye.x==51);
    doors[1].closed=0;
    moveAxis({63,0,0});
    moveAxis({67,0,0});
    assert(current==2);
    // A lateral step cannot clip the frame while straddling a doorway.
    moveAxis({67,25,0});
    assert(eye.y==0);
    moveAxis({67,24,0});
    assert(eye.y==24);
    rooms::close();
}
}
int main() { test::testStripEdges(); test::testIndexed(false); test::testIndexed(true); test::testGeometryLod(); test::testPvs(); test::run(); test::testMotion(); disc::stop(); }
