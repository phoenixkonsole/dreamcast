// Standalone frontend for the shared PowerVR area renderer.
#include <dc/pvr.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <cstdio>
#include "../sys/dc_area.h"
#include "../sys/dc_bench.h"

// No benchmark controller or engine session in this executable.
bool dcReferenceGeometry;
bool dcCheckVertices;
uint32_t dcVertexHash;

int main() {
    if (pvr_init_defaults() < 0) return 1;
    pvr_set_bg_color(0.035f,0.055f,0.075f);
    if (!DC_OpenArea()) {
        printf("[viewer] invalid or missing area.bin\n");
        return 2;
    }
    unsigned previous=0;
    unsigned frames=0;
    for (;;) {
        maple_device_t *pad=maple_enum_type(0,MAPLE_FUNC_CONTROLLER);
        cont_state_t *state=pad ? static_cast<cont_state_t *>(maple_dev_status(pad)) : nullptr;
        unsigned buttons=state ? state->buttons : 0;
        if (!DC_IsRoute() && (buttons & ~previous & CONT_A) && !DC_SwitchArea())
            printf("[viewer] switch failed, keeping current area\n");
        previous=buttons;
        pvr_wait_ready();
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        DC_DrawArea(buttons,state ? state->joyx : 0,state ? state->joyy : 0,
                    state ? state->ltrig : 0,state ? state->rtrig : 0);
        pvr_list_finish();
        pvr_scene_finish();
        if (++frames==120) printf("[viewer] 120 frames submitted\n");
    }
}
