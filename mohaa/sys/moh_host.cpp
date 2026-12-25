// PC test of the game logic: loads a map, runs it and reports memory and entities.
//   mohgame FRAMES [+set name value ...] +map m3l3
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_game.h"
#include <unistd.h>
extern "C" void MOH_Profile(const char *file);

int main(int argc, char **argv) {
    static char line[MAX_STRING_CHARS];
    int frames = argc > 1 ? atoi(argv[1]) : 100;
    for (int i = 2; i < argc; ++i) { Q_strcat(line, sizeof(line), argv[i]); Q_strcat(line, sizeof(line), " "); }
    MOH_Memory("start");
    Com_Init(line);
    MOH_Memory("engine ready");
    NET_Init();
    for (int i = 0; i < frames; ++i) {
        Com_Frame();
        if (i < 3 || i == frames - 1) MOH_Memory(va("frame %d", i));
    }
    Cbuf_ExecuteText(EXEC_NOW, "meminfo\n");
    printf("[moh] state %d, time %d, entities %d\n", sv.state, svs.time, ge ? ge->num_entities : 0);
    if (const char *file = getenv("MOH_PROFILE")) MOH_Profile(file);
    fflush(stdout);
    _exit(0);
}
