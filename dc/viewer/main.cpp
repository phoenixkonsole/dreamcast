// Standalone frontend for the shared PowerVR area renderer.
#include <dc/pvr.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <cstdio>
#include <kos/timer.h>
#include <algorithm>
#include "../sys/dc_area.h"
#include "../sys/dc_camera.h"
#include "../sys/dc_bench.h"

// No benchmark controller or engine session in this executable.
bool dcReferenceGeometry;
bool dcCheckVertices;
uint32_t dcVertexHash;

// Include streaming and the wait for the previous frame. Only the scripted
// fork run collects samples, after the initial ten frames.
static void sample(unsigned frame) {
    constexpr unsigned first=10, count=645;
    static uint32_t times[count];
    static uint32_t previous,total,previousReads,readFrames,longestRead,longestOther,worstFrame;
    if (frame<first || frame>first+count) return;
    uint32_t now=timer_us_gettime64();
    unsigned reads=DC_StreamReads();
    if (frame>first) {
        bool streaming=reads!=previousReads;
        readFrames+=streaming;
        uint32_t &peak=streaming ? longestRead : longestOther;
        if (now-previous>std::max(longestRead,longestOther)) worstFrame=frame-1;
        peak=std::max(peak,now-previous);
        times[frame-first-1]=now-previous;
        total+=now-previous;
    }
    previousReads=reads;
    previous=now;
    if (frame==first+count) {
        printf("[io] read_frames=%lu read_max_us=%lu other_max_us=%lu worst_frame=%lu\n",
               (unsigned long)readFrames,(unsigned long)longestRead,
               (unsigned long)longestOther,(unsigned long)worstFrame);
        std::sort(times,times+count);
        printf("[fork] n=%u total_us=%lu p95_us=%lu max_us=%lu\n",count,
               (unsigned long)total,(unsigned long)times[(95*count+99)/100-1],
               (unsigned long)times[count-1]);
    }
}

int main() {
    for (int i=0;i<32;++i) {
        dc::Camera camera(i*0.21f,i*0.09f-1.4f);
        camera.load();
        auto a=camera.rotate(63,-41,12), b=camera.rotate(63,-41,12,true);
        if (!(fabsf(a.x-b.x)<0.01f && fabsf(a.y-b.y)<0.01f && fabsf(a.z-b.z)<0.01f)) {
            printf("[viewer] camera transform mismatch\n");
            return 3;
        }
    }
    printf("[viewer] camera checks passed\n");
    if (DC_InitPVR() < 0) return 1;
    pvr_set_bg_color(0.035f,0.055f,0.075f);
    if (!DC_OpenArea()) {
        printf("[viewer] invalid or missing area data\n");
        return 2;
    }
    FILE *walk=fopen("/cd/walk.flag","rb");
    const bool walkthrough=walk!=nullptr;
    if (walk) fclose(walk);
    FILE *forkTest=fopen("/cd/fork.flag","rb");
    const bool branches=forkTest!=nullptr;
    if (forkTest) fclose(forkTest);
    FILE *jumpTest=fopen("/cd/jump.flag","rb");
    const bool jump=jumpTest!=nullptr;
    if (jumpTest) fclose(jumpTest);
    unsigned previous=0;
    unsigned frames=0;
    for (;;) {
        maple_device_t *pad=maple_enum_type(0,MAPLE_FUNC_CONTROLLER);
        cont_state_t *state=pad ? static_cast<cont_state_t *>(maple_dev_status(pad)) : nullptr;
        unsigned buttons=state ? state->buttons : 0;
        if (branches) {
            sample(frames);
            state=nullptr;
            buttons=0;
            if (frames==6) buttons=CONT_Y;
            if (frames>=10 && frames<29) buttons=CONT_DPAD_LEFT;
            if (frames==35 || frames==45) buttons=CONT_A;
            if ((frames>=55 && frames<190) || (frames>=380 && frames<515))
                buttons=CONT_DPAD_UP;
            if ((frames>=190 && frames<325) || (frames>=515 && frames<650))
                buttons=CONT_DPAD_DOWN;
            if (frames>=330 && frames<368) buttons=CONT_DPAD_RIGHT;
            if (jump && frames==420) buttons|=CONT_X;
            if (jump) {
                static float stairsPeak=0, jumpPeak=0;
                if (frames<190) stairsPeak=std::max(stairsPeak,DC_EyeHeight());
                if (frames>=420) jumpPeak=std::max(jumpPeak,DC_EyeHeight());
                if (frames==655)
                    printf("[motion] stairs_centiunits=%d jump_centiunits=%d final_centiunits=%d\n",
                           int(stairsPeak*100),int(jumpPeak*100),int(DC_EyeHeight()*100));
            }
            if (frames==655) printf("[viewer] branches complete\n");
        } else if (walkthrough) {
            state=nullptr;
            buttons=0;
            if (frames==10 || frames==20 || frames==30) buttons=CONT_A;
            if (frames>=40 && frames<175) buttons=CONT_DPAD_UP;
            if (frames>=175 && frames<310) buttons=CONT_DPAD_DOWN;
            if (frames==315) printf("[viewer] walk complete\n");
        }
        if (!DC_IsRoute() && (buttons & ~previous & CONT_A) && !DC_SwitchArea())
            printf("[viewer] switch failed, keeping current area\n");
        previous=buttons;
        pvr_wait_ready();
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        DC_DrawArea(buttons,state ? state->joyx : 0,state ? state->joyy : 0,
                    state ? state->ltrig : 0,state ? state->rtrig : 0);
        pvr_list_finish();
        DC_DrawModifiers();
        pvr_scene_finish();
        if (++frames==120) printf("[viewer] 120 frames submitted\n");
    }
}
