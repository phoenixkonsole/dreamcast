// Exercise the production scheduler with a simulated disc and VRAM allocator.
#include "../sys/dc_vq.h"
#include <cassert>
#include <cstdlib>
#include <initializer_list>
#include "../sys/dc_portal.h"
#include <malloc.h>
#include "host_disc.h"
portal::Point eye;
sem_t gate;
#include "../sys/dc_collision.h"
using visibility::Point;
struct Triangle { Point p[3]; uint32_t color; };
constexpr unsigned maxFaces=2400,groupSize=8;
bool initPanels() { return true; }
void prepareFaces(Triangle *,unsigned,visibility::Bounds *) {}
FILE *openRoom(const char *path,const char *) {
    unsigned id;
    assert(sscanf(path,"/cd/r%u.bin",&id)==1);
    if (id==1) sem_wait(&gate);
    FILE *f=tmpfile();
    assert(f);
    unsigned n=65;
    fwrite("DCA1",4,1,f);
    fwrite(&n,4,1,f);
    Triangle faces[65]={};
    fwrite(faces,sizeof(Triangle),id==2 ? 64 : n,f);
    rewind(f);
    return f;
}
#define fopen openRoom
#include "../sys/dc_stream.inl"
#undef fopen
using pvr_ptr_t=void *;
using pvr_poly_hdr_t=void *;
pvr_poly_hdr_t panelHeader;
unsigned allocated,writes,opens[32],waits;
bool busy;
int pvr_wait_render_done() { ++waits; return busy ? -1 : 0; }
void *pvr_mem_malloc(unsigned n) {
    assert(n==23904);
    allocated+=n;
    assert(allocated<=96*1024);
    return malloc(n);
}
void pvr_mem_free(void *p) {
    assert(p && allocated>=23904);
    allocated-=23904;
    free(p);
}
void pvr_txr_load(void *src,void *dst,unsigned n) {
    writes+=n;
    assert(writes<=4096);
    memcpy(dst,src,n);
}
void compilePanel(pvr_poly_hdr_t &poly,void *texture,unsigned side,bool vq,bool mip) {
    assert(side==256 && vq && mip);
    poly=texture;
}
FILE *openPanel(const char *path,const char *) {
    unsigned id;
    assert(sscanf(path,"/cd/r%u.dt",&id)==1);
    ++opens[id];
    if (id==8) sem_wait(&gate);
    if (id==6) return nullptr;
    FILE *f=tmpfile();
    assert(f);
    vq::Header h={{'D','c','T','x'},23936,0,0,255,0,256,256,0xc800022d,{}};
    fwrite(&h,sizeof(h),1,f);
    static uint8_t bytes[23904];
    fwrite(bytes,1,id==7 ? 5000 : sizeof(bytes),f);
    rewind(f);
    return f;
}
#define fopen openPanel
#include "../sys/dc_room_textures.inl"
#undef fopen

void tick(unsigned n,float dx=0,float dy=0) {
    while (n--) {
        writes=0;
        // Force deterministic frame boundaries without mocking the worker.
        if (textures::job.phase==textures::Reading) awaitDisc();
        textures::update(dx,dy);
        assert(allocated==textures::used);
    }
}
void testMaterials() {
    using namespace textures;
    unsigned char table[37]={'D','C','M','1'};
    table[5]=16;
    table[7]=31;
    for (unsigned n:{35u,37u,36u}) {
        FILE *f=tmpfile();
        assert(f);
        fwrite(table,1,n,f);
        rewind(f);
        assert(readMapping(f)==(n==36));
        fclose(f);
    }
    rooms::viewCount=2;
    rooms::views[0].room=0;
    rooms::views[1].room=1;
    rooms::views[1].window.x=140;
    tick(8);
    assert(header(0)==header(1) && allocated==23904 && opens[0]==1);
    rooms::views[1].window.x=160;
    tick(1);
    assert(header(1)==header(0) && job.id==31);
    tick(6);
    assert(header(1)==&entries[31].poly && allocated==47808);
    rooms::views[1].window.x=140;
    tick(1);
    assert(selected(1)==31);
    rooms::views[2]=rooms::views[1];
    rooms::views[2].window.x=127;
    rooms::viewCount=3;
    tick(1);
    assert(selected(1)==0);
    rooms::viewCount=2;
    rooms::views[1].window.x=170;
    selectLevels(1);
    assert(selected(1)==0);
    textures::close();
    assert(!mapping.enabled && selected(1)==1 && !allocated);
    table[7]=32;
    FILE *f=tmpfile();
    assert(f);
    fwrite(table,1,36,f);
    rewind(f);
    assert(!readMapping(f) && selected(1)==1);
    fclose(f);
    memset(opens,0,sizeof(opens));
    waits=0;
}

int main() {
    testMaterials();
    using namespace textures;
    rooms::viewCount=5;
    for (unsigned i=0;i<5;++i) rooms::views[i].room=i;
    tick(6);
    assert(header(0)==&panelHeader);
    tick(1);
    assert(header(0)!=&panelHeader);
    tick(60);
    assert(allocated==4*23904 && opens[4]==1 && !waits);
    assert(header(4)==&panelHeader);
    rooms::views[0].room=4;
    rooms::views[4].room=0;
    busy=true;
    tick(1);
    header(0); // Last frame still rendering.
    tick(1);
    assert(!waits && entries[0].texture && header(0)==&panelHeader);
    assert(job.phase==Staged && allocated==4*23904);
    busy=false;
    tick(30);
    assert(!waits && header(0)==&panelHeader && header(4)!=&panelHeader);
    assert(opens[1]==1 && opens[2]==1 && opens[3]==1);
    // A cold victim can be recycled even if the PVR is busy.
    rooms::views[0].room=0;
    rooms::views[4].room=4;
    busy=true;
    tick(10);
    assert(header(0)!=&panelHeader && !waits);
    busy=false;
    textures::close();
    assert(!allocated);
    rooms::viewCount=1;
    for (unsigned i=6;i<=7;++i) {
        rooms::views[0].room=i;
        tick(20);
        assert(opens[i]==1 && !allocated && header(i)==&panelHeader);
    }
    rooms::views[0].room=0;
    tick(1);
    assert(job.phase==Reading);
    textures::close();
    assert(!allocated && !disc::active && job.phase==Idle);
    tick(2);
    assert(job.phase==Uploading);
    textures::close();
    assert(!allocated);

    // Invisible portals can be prefetched while walking backwards.
    rooms::doorCount=2;
    rooms::links[0]={8,0};
    rooms::links[1]={9,0};
    rooms::doors[0]={-64,-5,5,-10,10,0};
    rooms::doors[1]={-100,-5,5,-10,10,0};
    assert(predict(-1,0)==8);
    assert(predict(-1,1)==portal::maxRooms);
    assert(predict(1,0)==portal::maxRooms);
    rooms::doors[0].closed=1;
    assert(predict(-1,0)==9);
    eye.x=50;
    assert(predict(-1,0)==portal::maxRooms);
    eye.x=0;
    rooms::doors[0].closed=0;
    sem_init(&gate,0);
    tick(7);
    tick(1,-1);
    assert(job.phase==Reading && job.id==8);
    for (int i=0;i<20;++i) update(-1,0);
    assert(header(0)!=&panelHeader && header(8)==&panelHeader);
    sem_post(&gate);
    tick(1,1); // Direction reversed during I/O. Drop the obsolete result.
    assert(job.phase==Idle && allocated==23904);
    sem_post(&gate);
    tick(7,-1);
    assert(header(8)!=&panelHeader && allocated==47808);
    textures::close();
    rooms::close();

    // Hold a geometry request in the worker. Collision and the texture
    // scheduler must see neither a partial mesh nor an idle reader.
    unsigned order[]={0,1};
    bool wanted[portal::maxRooms]={true,true};
    rooms::stream(wanted,order,2);
    rooms::viewCount=1;
    rooms::views[0].room=0;
    tick(5);
    assert(job.phase==Idle && rooms::pending==1 && !rooms::slot(1).ready());
    wanted[1]=false;
    sem_post(&gate);
    awaitDisc();
    rooms::stream(wanted,order,1);
    assert(rooms::pending==-1 && rooms::slot(1).id==-1);
    wanted[1]=true;
    sem_post(&gate);
    rooms::stream(wanted,order,2);
    awaitDisc();
    rooms::stream(wanted,order,2);
    assert(rooms::slot(1).ready() && rooms::slot(1).size==65);
    rooms::current=1;
    assert(!rooms::reset() && rooms::resetQueued);
    rooms::traverse(1,0,1,0);
    assert(rooms::pending==0 && rooms::current==1);
    awaitDisc();
    rooms::traverse(1,0,1,0);
    assert(rooms::reset() && rooms::current==0 && !rooms::resetQueued);
    order[1]=2;
    wanted[2]=true;
    rooms::stream(wanted,order,2);
    awaitDisc();
    rooms::stream(wanted,order,2);
    assert(!rooms::slot(2).ready() && rooms::pending==-1);
    rooms::close();
    order[1]=0;
    rooms::stream(wanted,order,2);
    rooms::close();
    disc::stop();
    assert(!disc::reader && !disc::active && rooms::pending==-1);
    sem_destroy(&gate);
    assert(!allocated);
}
