// Fixed-camera SH-4 workload. Use the same geometry and culling in every run.
#include <algorithm>
#include <kos/thread.h>
#include "../sys/dc_area.cpp"
bool dcReferenceGeometry,dcCheckVertices;
uint32_t dcVertexHash;

namespace {
constexpr Point starts[]={{-12,-20,0},{-12,20,0},
                          {10,-44,0},{10,0,0},{10,44,0},
                          {38,-83,0},{38,-18,0},{38,18,0},{38,83,0}};
constexpr unsigned original=sizeof(starts)/sizeof(starts[0]),warmup=60,frames=240;
constexpr unsigned capacity=64;

// Keep the front ranks fixed. Add one column per eight distant actors,
// rotating the column order across rows to distribute sight lines.
Point position(unsigned id) {
    if (id<3) return {-122.f,22.f*(int(id)-1),0};
    if (id<8) return {-100.f,22.f*(int(id)-5),0};
    unsigned row=(id-8)%8;
    unsigned col=((id-8)/8+row*3)%7;
    return {-76.f+16*row,22.f*(int(col)-3),0};
}

dummy::Actor crowd[capacity];
enum Mode { Fixed, Adaptive, Staggered };

bool run(unsigned actors,Mode mode,const char *label) {
    bool scale=actors!=original;
    unsigned maxSubmitted=0;
    unsigned updatesUs[frames],samples[frames],poses[3]={},peak=0,total=0,updateUs=0,triangles=0;
    for (unsigned i=0;i<actors;++i) {
        auto &a=crowd[i];
        a.origin=scale ? position(i) : starts[i];
        a.period=2;
        a.selectPeriod();
        a.pose(0,i);
        a.build();
    }
    auto &room=rooms::slot(0);
    dc::Camera camera(0,0);
    pvr_wait_ready();
    for (unsigned tick=1;tick<=warmup+frames;++tick) {
        unsigned now=timer_us_gettime64(),updates=0;
        for (unsigned i=0;i<actors;++i) {
            auto &a=crowd[i];
            unsigned period=mode==Fixed ? 2 : a.period;
            if (!dcRates::due(tick,period,mode==Staggered ? i : 0)) continue;
            a.pose(tick,i);
            a.build();
            ++updates;
            if (tick>warmup) ++poses[a.period/2-1];
        }
        unsigned elapsed=unsigned(timer_us_gettime64())-now;
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        pvr_prim(&panelHeader,sizeof(panelHeader));
        camera.load(); // Skinning uses the SH-4 matrix registers.
        VertexBatch batch;
        unsigned submitted=0,skipped=0;
        drawMesh(camera,nullptr,room.size,room.boxes,-1,batch,submitted,skipped,&room.indexed);
        unsigned background=submitted;
        for (unsigned i=0;i<actors;++i) {
            auto &a=crowd[i];
            unsigned before=submitted;
            drawMesh(camera,a.faces,a.faceCount,a.boxes,-1,batch,submitted,skipped);
            if (before==submitted || submitted>=3600 || (scale && submitted-before!=a.faceCount)) {
                printf("[crowd] invalid tick=%u actor=%u expected=%u actual=%u scene=%u\n",
                       tick,i,a.faceCount,submitted-before,submitted);
                batch.flush();
                pvr_list_finish();
                pvr_scene_finish();
                pvr_wait_ready();
                return false;
            }
        }
        batch.flush();
        pvr_list_finish();
        pvr_scene_finish();
        pvr_wait_ready();
        if (tick<=warmup) continue;
        unsigned duration=unsigned(timer_us_gettime64())-now;
        samples[tick-warmup-1]=duration;
        total+=duration;
        updatesUs[tick-warmup-1]=elapsed;
        updateUs+=elapsed;
        peak=std::max(peak,updates);
        triangles+=submitted-background;
        maxSubmitted=std::max(maxSubmitted,submitted);
    }
    std::sort(samples,samples+frames);
    std::sort(updatesUs,updatesUs+frames);
    constexpr unsigned p95=(95*frames+99)/100-1;
    printf("[crowd] mode=%s actors=%u frames=%u near=%u mid=%u far=%u peak=%u update_us=%u update_p95_us=%u update_max_us=%u triangles=%u scene_peak=%u total_us=%u p95_us=%u max_us=%u\n",
           label,actors,frames,poses[0],poses[1],poses[2],peak,updateUs,
           updatesUs[p95],updatesUs[frames-1],triangles,maxSubmitted,total,
           samples[p95],samples[frames-1]);
    return true;
}
}

int main() {
    if (DC_InitPVR()<0 || !DC_OpenArea() || !rooms::slot(0).indexed.triangles) return 1;
    FILE *flag=fopen("/cd/scale.flag","rb");
    bool scale=flag!=nullptr;
    if (flag) fclose(flag);
    eye=scale ? Point{-172,0,-16} : Point{-60,0,-15};
    for (unsigned n=scale ? 16 : original;n<=capacity;n*=2) {
        printf("[crowd] actors=%u active_bytes=%u pool_bytes=%u\n",n,
               unsigned(n*sizeof(crowd[0])),unsigned(sizeof(crowd)));
        if (!run(n,Fixed,"fixed") || !run(n,Adaptive,"adaptive") || !run(n,Staggered,"staggered")) {
            printf("[crowd] incomplete submission\n");
            return 2;
        }
        if (!scale) break;
    }
    printf("[crowd] complete\n");
    for (;;) thd_sleep(100);
}
