// Diagnostic only. Compare strips against triangles, then enable shadows.
#include <kos/thread.h>
#include <dc/pvr/pvr_regs.h>
#define DC_VERTEX_PROBE
#include "../sys/dc_area.cpp"
bool dcReferenceGeometry,dcCheckVertices;
uint32_t dcVertexHash;
static uint16_t ref[480*640];
int main() {
    if (DC_InitPVR()<0 || !DC_OpenArea() || !dummy::enabled) return 1;
    eye.x=-40;
    pitch=-0.26f;
    for (int f=0;f<=58;f++) {
        pvr_wait_ready();
        if (f==22 || f==34 || f==46 || f==58) {
            auto screen=(const volatile uint16_t *)(PVR_RAM_BASE+(PVR_GET(PVR_FB_ADDR)&0x7fffff));
            unsigned diff=0,lit=0,dark=0,peak[3]={};
            for (unsigned i=0;i<640*480;++i) {
                unsigned short px=screen[i];
                if (px) ++lit;
                if (f!=22 && ref[i]!=px) {
                    ++diff;
                    for (int c=0;c<3;++c) {
                        int shift=c==0 ? 11 : c==1 ? 5 : 0;
                        int mask=c==1 ? 63 : 31;
                        unsigned delta=abs(((px>>shift)&mask)-((ref[i]>>shift)&mask));
                        if (delta>peak[c]) peak[c]=delta;
                    }
                    if (px<ref[i]) ++dark;
                }
                ref[i]=px;
            }
            printf("[probe] frame=%d lit=%u diff=%u darker=%u max_rgb=%u,%u,%u\n",
                   f,lit,diff,dark,peak[0],peak[1],peak[2]);
        }
        bypassStrips=f<34;
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        dummy::tick=0;
        dummy::clock.phase=0;
        dummy::rig.pose(0);
        dummy::build();
        lastTick=timer_ms_gettime64();
        DC_DrawArea(0,0,0,0,0);
        pvr_list_finish();
        if (f>=46) DC_DrawModifiers();
        pvr_scene_finish();
    }
    for (;;) thd_sleep(100);
}
