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
    // Exercise the real update loop at all three distances before rendering.
    for (unsigned level=0;level<3;++level) {
        eye={level==0 ? 0.f : level==1 ? -28.f : -56.f,0,0};
        dummy::update(0,false,1,0,1,0);
        unsigned poses=0;
        for (int step=0;step<100;++step) {
            float previous=dummy::actor.rig.corners[target::Head][0].y;
            dummy::update(.01f,false,1,0,1,0);
            if (previous!=dummy::actor.rig.corners[target::Head][0].y) ++poses;
        }
        printf("[pose] level=%u updates=%u faces=%u\n",level,poses,dummy::actor.faceCount);
        if (poses!=60/(2+2*level) || !dummy::actor.faceCount ||
            (level && dummy::actor.faceCount>=60)) return 2;
    }
    dummy::update(.017f,true,1,0,1,0);
    if (dummy::selected!=target::Chest) return 3;
    dummy::start();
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
        dummy::actor.rig.pose(0);
        dummy::actor.build();
        lastTick=timer_ms_gettime64();
        DC_DrawArea(0,0,0,0,0);
        pvr_list_finish();
        if (f>=46) DC_DrawModifiers();
        pvr_scene_finish();
    }
    for (;;) thd_sleep(100);
}
