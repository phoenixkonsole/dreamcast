// Exercise the production scheduler with a simulated disc and VRAM allocator.
#include "../sys/dc_vq.h"
#include <cassert>
#include <cstdlib>
namespace portal { constexpr unsigned maxRooms=16; }
namespace rooms {
struct View { unsigned room; };
View views[16];
unsigned viewCount,reads;
}
using pvr_ptr_t=void *;
using pvr_poly_hdr_t=void *;
pvr_poly_hdr_t panelHeader;
unsigned allocated,writes,opens[16],waits;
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

void tick(unsigned n) {
    while (n--) {
        writes=0;
        textures::update();
        assert(allocated==textures::used);
    }
}
int main() {
    using namespace textures;
    rooms::viewCount=5;
    for (unsigned i=0;i<5;++i) rooms::views[i].room=i;
    tick(5);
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
    assert(waits==1 && header(0)!=&panelHeader);
    busy=false;
    tick(30);
    assert(waits==2 && header(0)==&panelHeader && header(4)!=&panelHeader);
    assert(opens[1]==1 && opens[2]==1 && opens[3]==1);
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
    assert(job.file);
    textures::close();
    assert(!allocated && !job.file);
}
