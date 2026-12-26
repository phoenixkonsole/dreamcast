// GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_play.h"

int playCount;
float playKick[kPlayers][2];

bool playJoin() {
    const int n = playCount;
    if (n >= kPlayers || n >= sv_maxclients->integer) return false;
    client_t *c = &svs.clients[n];
    usercmd_t cmd = {};
    Com_Memset(c, 0, sizeof(*c));
    c->gentity = SV_GentityNum(n);
    c->netchan.remoteAddress.type = NA_BOT;             // no timeout, no packets
    c->netchan_end_queue = &c->netchan_start_queue;
    if (n || g_gametype->integer != GT_SINGLE_PLAYER) Com_sprintf(c->userinfo, sizeof(c->userinfo), "\\name\\Player %d\\rate\\25000\\snaps\\20\\password\\", n + 1);
    else Q_strncpyz(c->userinfo, "\\name\\Player\\rate\\25000\\snaps\\20\\password\\", sizeof(c->userinfo));
    if (const char *no = ge->ClientConnect(n, qtrue, qfalse)) { Com_Printf("join: %s\n", no); return false; }
    SV_UserinfoChanged(c);
    c->state = CS_PRIMED;
    c->lastPacketTime = c->lastConnectTime = svs.time;
    cmd.serverTime = svs.time;
    SV_ClientEnterWorld(c, &cmd);
    ++playCount;
    return true;
}

void playMove(int player, const PlayInput &in, int time) {
    client_t *c = &svs.clients[player];
    usercmd_t cmd = {};
    auto part = [](float v) { return (signed char)(v < -1 ? -127 : v > 1 ? 127 : v * 127); };
    if (player >= playCount || c->state != CS_ACTIVE) return;
    c->lastPacketTime = svs.time;
    cmd.serverTime = time;
    cmd.msec = time - c->lastUsercmd.serverTime;
    cmd.buttons = in.buttons;
    cmd.angles[PITCH] = ANGLE2SHORT(in.pitch);          // the game adds its own turns
    cmd.angles[YAW] = ANGLE2SHORT(in.yaw);
    cmd.forwardmove = part(in.forward);
    cmd.rightmove = part(in.side);
    cmd.upmove = part(in.up);
    // the eyes: shots start there, and the enemies look for them
    const playerState_t *ps = SV_GameClientNum(player);
    c->lastEyeinfo.ofs[0] = c->lastEyeinfo.ofs[1] = 0;
    c->lastEyeinfo.ofs[2] = (signed char)ps->viewheight;
    for (int i = 0; i < 2; ++i) c->lastEyeinfo.angles[i] = ps->viewangles[i] + playKick[player][i];
    SV_ClientThink(c, &cmd);
}

void playSay(int player, const char *command) {
    Cmd_TokenizeString(command);
    ge->ClientCommand(SV_GentityNum(player));
}

const char *playCommand(int player) {
    client_t *c = &svs.clients[player];
    if (player >= playCount || c->reliableAcknowledge >= c->reliableSequence) return nullptr;
    return c->reliableCommands[++c->reliableAcknowledge & (MAX_RELIABLE_COMMANDS - 1)];
}
