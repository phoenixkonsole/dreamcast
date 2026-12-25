// PC test of the game logic: loads a map, runs it and reports memory and entities.
//   mohgame FRAMES [+set name value ...] +map m3l3
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_game.h"
#include "moh_play.h"
#include <unistd.h>
extern "C" void MOH_Profile(const char *file);

int main(int argc, char **argv) {
    static char line[MAX_STRING_CHARS];
    int frames = argc > 1 ? atoi(argv[1]) : 100;
    for (int i = 2; i < argc; ++i) { Q_strcat(line, sizeof(line), argv[i]); Q_strcat(line, sizeof(line), " "); }
    MOH_testClock = 0;
    srand(1);
    MOH_Memory("start");
    Com_Init(line);
    MOH_Memory("engine ready");
    NET_Init();
    for (int i = 0; i < frames; ++i) {
        Com_Frame();
        if (i == 2) printf("[moh] player joined: %d\n", playJoin());
        if (i > 20) playMove({i % 200 < 100 ? 1.f : 0.f, 0, 0, i * 0.7f, 0, BUTTON_RUN}, svs.time);
        while (const char *text = playCommand()) printf("[to player] %s\n", text);
        if (i < 3 || i == frames - 1) MOH_Memory(va("frame %d", i));
    }
    Cbuf_ExecuteText(EXEC_NOW, "meminfo\n");
    printf("[moh] state %d, time %d, entities %d\n", sv.state, svs.time, ge ? ge->num_entities : 0);
    { playerState_t *p = SV_GameClientNum(0); printf("[moh] player at %.1f %.1f %.1f, health %d, type %d, fov %.0f\n", p->origin[0], p->origin[1], p->origin[2], p->stats[STAT_HEALTH], p->pm_type, p->fov); }
    if (const char *file = getenv("MOH_STATE")) {       // to compare two versions
        FILE *f = fopen(file, "w");
        for (int i = 0; i < ge->num_entities; ++i) {
            gentity_t *e = SV_GentityNum(i);
            if (!e->inuse) continue;
            fprintf(f, "%d type %d model %d at %.2f %.2f %.2f turn %.2f %.2f %.2f solid %d flags %x anim", i, e->s.eType, e->s.modelindex,
                e->s.origin[0], e->s.origin[1], e->s.origin[2], e->s.angles[0], e->s.angles[1], e->s.angles[2], e->s.solid, e->s.renderfx);
            for (int k = 0; k < MAX_FRAMEINFOS; ++k) if (e->s.frameInfo[k].weight > 0) fprintf(f, " %d:%.2f:%.2f", e->s.frameInfo[k].index, e->s.frameInfo[k].time, e->s.frameInfo[k].weight);
            fputc('\n', f);
        }
        fclose(f);
    }
    if (const char *file = getenv("MOH_PROFILE")) MOH_Profile(file);
    fflush(stdout);
    _exit(0);
}
