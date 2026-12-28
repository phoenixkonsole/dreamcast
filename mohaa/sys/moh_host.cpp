// PC test of the game logic: loads a map, runs it and reports memory and entities.
//   mohgame FRAMES [+set name value ...] +map m3l3
// MOH_PLAYERS=2: so many players against each other (g_gametype above 0, sv_maxclients 2).
// MOH_ARMS=1: they take every weapon in turns, to load all of them once.
// MOH_SAVE=100: saves at this frame, into the file MOH_SAVED when that is set. MOH_LOAD=200: loads at this frame.
// MOH_SIDE=allies: all of them on this side, for data without figures of the other one.
#include <initializer_list>
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_game.h"
#include "moh_play.h"
#include "moh_walk.h"
#include "moh_save.h"
#include "../../engine/mohaa/code/tiki/tiki_shared.h"
#include "../../engine/mohaa/code/tiki/tiki_files.h"
#include "../../engine/mohaa/code/tiki/tiki_skel.h"
#include "../../engine/mohaa/code/tiki/tiki_cache.h"
#include <unistd.h>
extern "C" void MOH_Profile(const char *file);
void look(const char *mapFile);            // moh_look.cpp

// The PC test has no sounds, but the scripts wait for the ends of some: every one takes a second.
static void silentSounds() {
    static struct { int end, entity, channel; char name[64]; } waiting[32];
    for (auto &w : waiting) if (w.end && svs.time >= w.end) { w.end = 0; SV_SoundCallback(w.entity, w.channel, w.name); }
    for (int n = 0; n < playCount; ++n) {
        client_t &c = svs.clients[n];
        for (int i = 0; i < c.number_of_server_sounds && !n; ++i) {
            const server_sound_t &s = c.server_sounds[i];
            if (s.stop_flag || !(s.entity_number & S_FLAG_DO_CALLBACK)) continue;
            for (auto &w : waiting) if (!w.end) {
                w.end = svs.time + 1000;
                w.entity = s.entity_number & ~S_FLAG_DO_CALLBACK;
                w.channel = s.channel;
                Q_strncpyz(w.name, sv.configstrings[CS_SOUNDS + s.sound_index], sizeof(w.name));
                break;
            }
        }
        c.number_of_server_sounds = 0;
    }
}

static bool played;         // the walk is at its end
static bool matchOver;      // like moh_dc.cpp: a limit is reached, there is no second map in memory

static bool checkpoint;
static bool own(const char *command) {          // of the walk: ": checkpoint", ": back"
    if (!strcmp(command, "checkpoint")) return checkpoint = true;
    if (strcmp(command, "back")) return false;
    printf("[moh] back: %s\n", saveLoad() ? "good" : "FAILED");
    playerState_t *ps = SV_GameClientNum(0);
    for (int i = 0; i < 3; ++i) ps->delta_angles[i] = ANGLE2SHORT(ps->viewangles[i]);
    walkAnew();
    return true;
}
int main(int argc, char **argv) {
    static char line[MAX_STRING_CHARS];
    int frames = argc > 1 ? atoi(argv[1]) : 100;
    for (int i = 2; i < argc; ++i) { Q_strcat(line, sizeof(line), argv[i]); Q_strcat(line, sizeof(line), " "); }
    const int players = getenv("MOH_PLAYERS") ? atoi(getenv("MOH_PLAYERS")) : 1;
    const char *side = getenv("MOH_SIDE");
    FILE *walk = getenv("MOH_WALK") ? fopen(getenv("MOH_WALK"), "r") : nullptr;     // moh_walk.h
    MOH_testClock = 0;
    srand(1);
    MOH_Memory("start");
    Com_Init(line);
    MOH_Memory("engine ready");
    NET_Init();
    for (int i = 0; i < frames; ++i) {
        Com_Frame();
        if (!i && players > 1) for (const char *name : {"gamemap", "map", "restart"}) { Cmd_RemoveCommand(name); Cmd_AddCommand(name, [] { matchOver = true; }); }
        if (!i && players == 1) for (const char *name : {"gamemap", "map", "spmap", "devmap", "restart", "loadlastgame", "loadgame", "savegame"}) {
            Cmd_RemoveCommand(name);
            Cmd_AddCommand(name, [] {
                printf("[moh] at %d ms the game says: %s %s\n", svs.time, Cmd_Argv(0), Cmd_Argv(1));
                checkpoint |= !strcmp(Cmd_Argv(0), "savegame");
            });
        }
        silentSounds();
        if (checkpoint) { checkpoint = false; if (!saveGame()) printf("[moh] save: FAILED\n"); }
        if (played) { printf("[moh] played to the end, %d ms\n", svs.time); break; }
        if (matchOver) { printf("[moh] the match is over at frame %d\n", i); break; }
        if (i > 2 && sv.state == SS_DEAD) { printf("[moh] Error: the server stopped at frame %d\n", i); fflush(stdout); _exit(1); }
        if (i == 2 && getenv("MOH_LOOK")) { look(getenv("MOH_LOOK")); fflush(stdout); _exit(0); }
        if (i == 2) for (int n = 0; n < players; ++n) printf("[moh] player joined: %d\n", playJoin());
        static const int saveAt = getenv("MOH_SAVE") ? atoi(getenv("MOH_SAVE")) : -1, loadAt = getenv("MOH_LOAD") ? atoi(getenv("MOH_LOAD")) : -1;
        const char *saved = getenv("MOH_SAVED");
        if (i == saveAt) {
            const uint8_t *data;
            printf("[moh] save: %s\n", saveGame() ? "good" : "FAILED");
            if (FILE *f = saved ? fopen(saved, "wb") : nullptr) { int n = saveBytes(data); fwrite(data, 1, n, f); fclose(f); }
        }
        if (i == loadAt) {
            if (FILE *f = saved && saveAt < 0 ? fopen(saved, "rb") : nullptr) {
                static uint8_t data[200000];
                int n = fread(data, 1, sizeof(data), f);
                fclose(f);
                if (!savePut(data, n)) printf("[moh] save: FAILED, not for this game\n");
            }
            MOH_Memory("before loading");
            printf("[moh] load: %s\n", saveLoad() ? "good" : "FAILED");
            MOH_Memory("after loading");
        }
        if (players > 1 && i > 20) {
            for (int n = 0; n < players; ++n) {
                if (i == 30) playSay(n, side ? va("join_team %s", side) : n & 1 ? "join_team axis" : "join_team allies");
                static constexpr const char *arms[] = {"rifle", "smg", "mg", "sniper", "shotgun", "heavy"};
                if (getenv("MOH_ARMS")) {
                    if (i % 80 == 40) playSay(n, va("primarydmweapon %s", arms[(i / 80 + n / 2) % 6]));
                    if (i % 80 == 60) playSay(n, "kill");
                } else if (i == 40) playSay(n, n & 1 ? "primarydmweapon smg" : "primarydmweapon rifle");
                playMove(n, walkOther(n, 0.05f), svs.time);
            }
        }
        if (i == 2 && walk) { Cvar_Set("thereisnomonkey", "1"); Cvar_Set("cheats", "1"); walkLoad(walk, own, [](bool last) { played = last; MOH_Memory("place"); fflush(stdout); }); }
        if (players > 1) ;
        else if (i > 20 && walk) playMove(0, walkInput(0.05f), svs.time);
        else if (i > 20) playMove(0, {i % 200 < 100 ? 1.f : 0.f, 0, 0, i * 0.7f, 0, BUTTON_RUN}, svs.time);
        for (int n = 0; n < playCount; ++n) while (const char *text = playCommand(n)) printf("[to player %d] %s\n", n + 1, text);
        if (i < 3 || i == frames - 1) MOH_Memory(va("frame %d", i));
    }
    Cbuf_ExecuteText(EXEC_NOW, "meminfo\n");
    printf("[moh] state %d, time %d, entities %d\n", sv.state, svs.time, ge ? ge->num_entities : 0);
    for (int n = 0; n < playCount; ++n) { playerState_t *p = SV_GameClientNum(n); if (players > 1) printf("[moh] player %d: %d kills, %d deaths, team %d\n", n + 1, p->stats[STAT_KILLS], p->stats[STAT_DEATHS], p->stats[STAT_TEAM]); printf("[moh] player at %.1f %.1f %.1f, health %d, type %d, fov %.0f\n", p->origin[0], p->origin[1], p->origin[2], p->stats[STAT_HEALTH], p->pm_type, p->fov); }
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
    for (int i = 1; i < MAX_MODELS; ++i) {              // for tools/mohdata/figures.py: all models, how many are there now
        const char *name = sv.configstrings[CS_MODELS + i];
        int used = 0;
        for (int k = 0; k < ge->num_entities; ++k) used += SV_GentityNum(k)->inuse && !SV_GentityNum(k)->r.bmodel && SV_GentityNum(k)->s.modelindex == i;
        if (!name || !name[0] || name[0] == '*') continue;
        printf("[model] %d %d %s\n", i, used, name);
        dtiki_t *tiki = strstr(name, ".tik") ? TIKI_RegisterTiki(name) : nullptr;
        for (int k = 0; tiki && k < tiki->numMeshes; ++k) printf("[mesh] %s\n", TIKI_FindSkelByHeader(TIKI_GetSkel(tiki->mesh[k]))->path);
        for (int k = 0; tiki && k < tiki->num_surfaces; ++k)
            for (int n = 0; n < tiki->surfaces[k].numskins; ++n) printf("[skin] %s\n", tiki->surfaces[k].shader[n]);
    }
    if (const char *file = getenv("MOH_PROFILE")) MOH_Profile(file);
    fflush(stdout);
    _exit(0);
}
