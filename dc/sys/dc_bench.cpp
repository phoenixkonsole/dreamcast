#include "dc_bench.h"
#include <kos/timer.h>
#include <cstdio>
#include <algorithm>

bool dcReferenceGeometry;
bool dcCheckVertices;
uint32_t dcVertexHash;

namespace {
const int warmup=15, samples=90;
// Reverse the pair order on the second pass to expose ordering effects.
struct Case { int scene; bool reference; };
const Case cases[] = {{0,false},{1,true},{1,false},{2,true},{2,false},
                      {2,false},{2,true},{1,false},{1,true}};
const char *names[] = {"menu","hall","bay"};
bool active;
unsigned caseIndex;
int frame;
uint32_t beginTime, drawTime, elapsed[samples], drawTotal;
uint32_t referenceHash[3];
}

void DC_BenchBegin() {
    static bool checked=false;
    if (!checked) {
        checked=true;
        FILE *f=fopen("/cd/bench.flag","rb");
        if (f) { fclose(f); active=true; }
    }
    if (!active) return;
    if (frame==0) {
        dcReferenceGeometry=cases[caseIndex].reference;
        drawTotal=0;
        if (!DC_BenchScene(cases[caseIndex].scene)) {
            printf("[bench] missing scene\n");
            active=dcReferenceGeometry=false;
            return;
        }
    }
    dcCheckVertices=frame==warmup-2 && cases[caseIndex].scene!=0;
    if (dcCheckVertices) dcVertexHash=2166136261u;
    beginTime=timer_us_gettime64();
}

void DC_BenchDraw() {
    if (active) drawTime=timer_us_gettime64();
}

void DC_BenchEnd() {
    if (!active) return;
    uint32_t now=timer_us_gettime64();
    const Case &test=cases[caseIndex];
    if (dcCheckVertices) {
        uint32_t &expected=referenceHash[test.scene];
        if (!expected) expected=dcVertexHash;
        printf("[bench] vertices %s %08lx %s\n",names[test.scene],
               (unsigned long)dcVertexHash,expected==dcVertexHash ? "OK" : "MISMATCH");
        dcCheckVertices=false;
    }
    if (frame>=warmup) {
        elapsed[frame-warmup]=now-beginTime;
        drawTotal+=now-drawTime;
    }
    if (++frame<warmup+samples) return;
    std::sort(elapsed,elapsed+samples);
    unsigned long total=0;
    for (auto v:elapsed) total+=v;
    printf("[bench] %s %s n=%d total_us=%lu p95_us=%lu max_us=%lu draw_us=%lu\n",
           names[test.scene],test.reference ? "base" : "fast",samples,total,
           (unsigned long)elapsed[(samples*95+99)/100-1],(unsigned long)elapsed[samples-1],
           (unsigned long)drawTotal);
    frame=0;
    if (++caseIndex==sizeof(cases)/sizeof(cases[0])) {
        active=dcReferenceGeometry=false;
        DC_BenchScene(0);
        printf("[bench] complete\n");
    }
}
