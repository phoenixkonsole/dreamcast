// Diagnostic only. Capture drawMesh's actual submission bytes on SH-4.
// Timings include the RAM copy, not the TA or the display wait.
#include <dc/pvr.h>
#include <cstring>
#include <cstdlib>
#include <utility>

static unsigned captured;
alignas(32) static unsigned char streamBytes[3600*3*sizeof(pvr_vertex_t)];
alignas(32) static unsigned char baseline[sizeof(streamBytes)];
static void capture(const void *src,unsigned bytes) {
    if (bytes>sizeof(streamBytes)-captured) abort();
    memcpy(streamBytes+captured,src,bytes);
    captured+=bytes;
}

#define DC_VERTEX_PROBE
#define pvr_prim capture
#include "../sys/dc_area.cpp"
#undef pvr_prim

bool dcReferenceGeometry,dcCheckVertices;
uint32_t dcVertexHash;

// Compare each hardware triangle with the next baseline triangle. A cyclic
// rotation preserves winding, a reversal does not. Only the EOL flag differs.
static unsigned longStrips,maxFacesPerStrip;
static bool compareStrips(unsigned expected,unsigned &pairs) {
    unsigned consumed=0,len=0;
    pvr_vertex_t strip[groupSize+2];
    for (unsigned i=0;i<captured;i+=sizeof(pvr_vertex_t)) {
        if (len==groupSize+2) return false;
        memcpy(strip+len,streamBytes+i,sizeof(pvr_vertex_t));
        unsigned command=strip[len].flags;
        strip[len++].flags=PVR_CMD_VERTEX;
        if (command==PVR_CMD_VERTEX) continue;
        if (command!=PVR_CMD_VERTEX_EOL || len<3) return false;
        if (len==4) ++pairs;
        if (len>4) ++longStrips;
        if (len-2>maxFacesPerStrip) maxFacesPerStrip=len-2;
        for (unsigned j=2;j<len;++j) {
            pvr_vertex_t triangle[]={strip[j-2],strip[j-1],strip[j]};
            if (j&1) std::swap(triangle[0],triangle[1]);
            if (consumed+sizeof(triangle)>expected) return false;
            pvr_vertex_t ref[3];
            memcpy(ref,baseline+consumed,sizeof(ref));
            if (ref[0].flags!=PVR_CMD_VERTEX || ref[1].flags!=PVR_CMD_VERTEX ||
                ref[2].flags!=PVR_CMD_VERTEX_EOL) return false;
            ref[2].flags=PVR_CMD_VERTEX;
            unsigned shift=0;
            for (;shift<3;++shift) {
                unsigned k=0;
                for (;k<3;++k)
                    if (memcmp(&triangle[(k+shift)%3],&ref[k],sizeof(ref[k]))) break;
                if (k==3) break;
            }
            if (shift==3) return false;
            consumed+=sizeof(ref);
        }
        len=0;
    }
    return !len && consumed==expected;
}

static bool checkFan(unsigned limit,bool clip,bool recolor) {
    Point a={64,0,0},b={64,16,0},c={64,0,16},d={64,clip ? -96.f : -16.f,0},e={64,0,-16};
    Triangle fan[]={{{a,b,c},0x887766},{{a,c,d},recolor ? 0x112233u : 0x887766u},{{a,d,e},0x887766}};
    visibility::Bounds box;
    prepareFaces(fan,3,&box);
    dc::Camera camera(0,0);
    eye={};
    unsigned expected=0,hash=0,pairs=0;
    dcCheckVertices=true;
    for (unsigned pass=0;pass<2;++pass) {
        bypassStrips=!pass;
        captured=0;
        dcVertexHash=2166136261u;
        unsigned submitted=3600-limit,skipped=0;
        VertexBatch batch;
        camera.load();
        drawMesh(camera,fan,3,&box,-1,batch,submitted,skipped);
        batch.flush();
        if (submitted>3600 || !captured) return false;
        if (!pass) {
            hash=dcVertexHash;
            expected=captured;
            memcpy(baseline,streamBytes,captured);
        } else if (hash!=dcVertexHash || !compareStrips(expected,pairs)) return false;
    }
    dcCheckVertices=false;
    return clip || pairs==unsigned(!recolor && limit>=2);
}

int main() {
    for (unsigned limit=1;limit<=5;++limit)
        for (unsigned mode=0;mode<4;++mode)
            if (!checkFan(limit,mode&1,mode&2)) {
                printf("[strip] fan mismatch limit=%u mode=%u\n",limit,mode);
                return 5;
            }
    longStrips=maxFacesPerStrip=0;
    unsigned pairs=0,stripBytes=0,stripTime=0;
    const Point starts[]={{-24,0,0},{68,48,0},{68,-48,0},{184,0,0},{288,0,0}};
    unsigned time[2]={},transforms[2]={},views=0,bytes=0;
    unsigned lodViews=0,lodRotations[2]={},lodSubmitted[2]={},lodTime[2]={};
    for (unsigned id=0;id<5;++id) {
        rooms::Slot room;
        if (!room.begin(id)) return 1;
        while (room.file) if (!room.step()) return 2;
        if (!room.indexed.triangles) return 3;
        for (unsigned n=0;n<32;++n) {
            eye=starts[id];
            eye.x+=float(n%4)*8;
            eye.z+=float(n%3)*6;
            dc::Camera camera(n*0.19634954f,(int(n%5)-2)*0.18f);
            unsigned expected=0;
            bypassStrips=true;
            for (unsigned pass=0;pass<2;++pass) {
                unsigned cached=(n&1)^pass;
                bypassCache=!cached;
                captured=rotations=0;
                unsigned submitted=0,skipped=0;
                VertexBatch batch;
                camera.load();
                uint64_t start=timer_us_gettime64();
                drawMesh(camera,nullptr,room.size,room.boxes,-1,batch,submitted,skipped,&room.indexed);
                batch.flush();
                time[cached]+=unsigned(timer_us_gettime64()-start);
                transforms[cached]+=rotations;
                if (!pass) {
                    expected=captured;
                    memcpy(baseline,streamBytes,captured);
                } else if (expected!=captured || memcmp(baseline,streamBytes,captured)) {
                    printf("[vertex] mismatch room=%u view=%u\n",id,n);
                    return 4;
                }
            }
            bypassCache=bypassStrips=false;
            captured=0;
            unsigned submitted=0,skipped=0;
            VertexBatch batch;
            camera.load();
            uint64_t start=timer_us_gettime64();
            drawMesh(camera,nullptr,room.size,room.boxes,-1,batch,submitted,skipped,&room.indexed);
            batch.flush();
            stripTime+=unsigned(timer_us_gettime64()-start);
            if (!compareStrips(expected,pairs)) {
                printf("[strip] mismatch room=%u view=%u\n",id,n);
                return 6;
            }
            stripBytes+=captured;
            bytes+=expected;
            ++views;
        }
        // Measure the two levels from identical distant viewpoints without
        // portal clipping or vertical sync. Alternate order to balance warmup.
        if (room.farCount) {
            auto reduced=room.farMesh();
            for (unsigned n=0;n<16;++n) {
                eye=starts[id];
                eye.x=room.indexed.base[0]/16.f-176.f-(n%4)*16;
                dc::Camera camera((int(n%5)-2)*0.1f,(int(n%3)-1)*0.12f);
                for (unsigned pass=0;pass<2;++pass) {
                    unsigned far=pass^(n&1);
                    captured=rotations=0;
                    unsigned submitted=0,skipped=0;
                    VertexBatch batch;
                    camera.load();
                    uint64_t start=timer_us_gettime64();
                    drawMesh(camera,nullptr,far ? room.farCount : room.size,
                             far ? room.farBoxes : room.boxes,-1,batch,submitted,skipped,
                             far ? &reduced : &room.indexed);
                    batch.flush();
                    lodTime[far]+=unsigned(timer_us_gettime64()-start);
                    if (!submitted || !rotations) return 7;
                    lodSubmitted[far]+=submitted;
                    lodRotations[far]+=rotations;
                }
                ++lodViews;
            }
        }
        room.clear();
    }
    if (lodViews) printf("[lod] views=%u submitted=%u far_submitted=%u rotations=%u far_rotations=%u us=%u far_us=%u\n",
                         lodViews,lodSubmitted[0],lodSubmitted[1],lodRotations[0],lodRotations[1],
                         lodTime[0],lodTime[1]);
    printf("[vertex] views=%u identical_bytes=%u rotations=%u cached_rotations=%u us=%u cached_us=%u\n",
           views,bytes,transforms[0],transforms[1],time[0],time[1]);
    printf("[strip] views=%u pairs=%u original_bytes=%u strip_bytes=%u us=%u\n",
           views,pairs,bytes,stripBytes,stripTime);
    printf("[strip] long_strips=%u max_triangles=%u\n",longStrips,maxFacesPerStrip);
    for (;;) thd_sleep(100);
}
