// Diagnostic only. Capture drawMesh's actual submission bytes on SH-4.
// Timings include the RAM copy, not the TA or the display wait.
#include <dc/pvr.h>
#include <cstring>
#include <cstdlib>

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

int main() {
    const Point starts[]={{-24,0,0},{68,48,0},{68,-48,0},{184,0,0},{288,0,0}};
    unsigned time[2]={},transforms[2]={},views=0,bytes=0;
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
            bytes+=expected;
            ++views;
        }
        room.clear();
    }
    printf("[vertex] views=%u identical_bytes=%u rotations=%u cached_rotations=%u us=%u cached_us=%u\n",
           views,bytes,transforms[0],transforms[1],time[0],time[1]);
    for (;;) thd_sleep(100);
}
