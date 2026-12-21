// Diagnostic only. Compare a static view before and after the modifier list.
#include <kos/thread.h>
#include <dc/pvr/pvr_regs.h>
#include "../sys/dc_area.cpp"
bool dcReferenceGeometry,dcCheckVertices;
uint32_t dcVertexHash;
static uint16_t ref[480*640];
int main() {
    if (DC_InitPVR()<0 || !DC_OpenArea() || !dummy::enabled) return 1;
    eye.x=-40;
    pitch=-0.26f;
    for (int f=0;f<=34;f++) {
        pvr_wait_ready();
        if (f==22 || f==34) {
            auto screen=(const volatile uint16_t *)(PVR_RAM_BASE+(PVR_GET(PVR_FB_ADDR)&0x7fffff));
            unsigned diff=0,lit=0,dark=0;
            for (unsigned i=0;i<640*480;++i) {
                unsigned short px=screen[i];
                if (px) ++lit;
                if (f==22) ref[i]=px;
                else if (ref[i]!=px) {
                    ++diff;
                    if (px<ref[i]) ++dark;
                }
            }
            printf("[probe] frame=%d lit=%u diff=%u darker=%u\n",f,lit,diff,dark);
        }
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        dummy::tick=0;
        dummy::clock.phase=0;
        dummy::rig.pose(0);
        dummy::build();
        lastTick=timer_ms_gettime64();
        DC_DrawArea(0,0,0,0,0);
        pvr_list_finish();
        if (f>=22) DC_DrawModifiers();
        pvr_scene_finish();
    }
    for (;;) thd_sleep(100);
}
