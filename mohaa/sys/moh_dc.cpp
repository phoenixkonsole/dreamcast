// The game on the Dreamcast: starts the server with a map and runs it.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_game.h"
#define matrix_t kos_matrix_t
#include <kos.h>
#undef matrix_t

KOS_INIT_FLAGS(INIT_DEFAULT);

namespace {
void *game(void *) {
    static char line[] = "+set dedicated 1 +set g_gametype 0 +map m3l3";
    MOH_Memory("start");
    uint64_t begin = timer_ms_gettime64();
    Com_Init(line);
    MOH_Memory("engine ready");
    NET_Init();
    Com_Frame();
    MOH_Memory("map ready");
    printf("[moh] loaded in %lu ms, state %d, entities %d\n", (unsigned long)(timer_ms_gettime64() - begin), sv.state, ge ? ge->num_entities : 0);
    for (int round = 0;; ++round) {
        uint64_t since = timer_us_gettime64(), most = 0, busy = 0;
        int frames = 60, before = svs.time;
        for (int i = 0; i < frames; ++i) {
            uint64_t one = timer_us_gettime64();
            Com_Frame();
            one = timer_us_gettime64() - one;
            busy += one;
            if (one > most) most = one;
        }
        printf("[moh] %d frames in %lu ms, longest %lu us, game time +%d ms\n", frames, (unsigned long)((timer_us_gettime64() - since) / 1000), (unsigned long)most, svs.time - before);
        if (round == 2) MOH_Memory("running");
    }
    return nullptr;
}
}

int main() {
    kthread_attr_t attr = {};
    attr.stack_size = 160 * 1024;           // the engine has large local arrays
    attr.label = "game";
    thd_join(thd_create_ex(&attr, game, nullptr), nullptr);
}
