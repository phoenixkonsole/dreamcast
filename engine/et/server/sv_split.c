/* The server's side of the split screen, see qcommon/split.h. GPL-3.0-or-later, like the engine. */
#include "server.h"

rtSplit_t rtSplit = { 1 };

#define KEPT 16
static char commands[MAX_SPLIT][KEPT][MAX_STRING_CHARS / 2];
static int written[MAX_SPLIT], taken[MAX_SPLIT];

qboolean SV_IsSplit( client_t *cl ) {
	int n = cl - svs.clients;
	return n > 0 && n < rtSplit.players && cl->netchan.remoteAddress.type == NA_BOT;
}

/* what the engine would send: the configstrings reach the client over the connection of player 0 */
void SV_SplitAddCommand( client_t *cl, const char *cmd ) {
	int n = cl - svs.clients;
	if ( !strncmp( cmd, "cs ", 3 ) || !strncmp( cmd, "bcs", 3 ) ) {
		return;
	}
	Q_strncpyz( commands[n][written[n]++ % KEPT], cmd, sizeof( commands[0][0] ) );
}
const char *SV_SplitServerCommand( int n ) {
	if ( taken[n] == written[n] ) {
		return NULL;
	}
	if ( written[n] - taken[n] > KEPT ) {
		taken[n] = written[n] - KEPT;
	}
	return commands[n][taken[n]++ % KEPT];
}

int SV_SplitJoin( void ) {
	int n = rtSplit.players;
	client_t *cl;
	char *denied;

	if ( n >= MAX_SPLIT || !com_sv_running->integer || sv.state != SS_GAME || n >= sv_maxclients->integer
		 || svs.clients[0].state != CS_ACTIVE ) {
		return -1;
	}
	cl = &svs.clients[n];
	if ( cl->state != CS_FREE ) {
		return -1;
	}
	Com_Memset( cl, 0, sizeof( *cl ) );
	cl->gentity = SV_GentityNum( n );
	cl->gentity->s.number = n;
	cl->netchan.remoteAddress.type = NA_BOT;
	cl->rate = 25000;
	cl->lastPacketTime = svs.time;
	Com_sprintf( cl->userinfo, sizeof( cl->userinfo ), "\\name\\Player %i\\ip\\localhost\\rate\\25000\\snaps\\20\\cg_uinfo\\13 0 30", n + 1 );
	Q_strncpyz( cl->name, va( "Player %i", n + 1 ), sizeof( cl->name ) );
	written[n] = taken[n] = 0;
	rtSplit.menu[n] = 0;

	denied = VM_ExplicitArgPtr( gvm, VM_Call( gvm, GAME_CLIENT_CONNECT, n, qtrue, qfalse ) );
	if ( denied ) {
		Com_Printf( "Player %i: %s\n", n + 1, denied );
		cl->state = CS_FREE;
		return -1;
	}
	cl->state = CS_ACTIVE;
	cl->deltaMessage = -1;
	cl->lastUsercmd.serverTime = svs.time;
	rtSplit.players = n + 1;
	VM_Call( gvm, GAME_CLIENT_BEGIN, n );
	return n;
}
void SV_SplitLeave( void ) {
	int n = rtSplit.players - 1;
	if ( n > 0 && com_sv_running->integer && svs.clients[n].state >= CS_CONNECTED ) {
		SV_DropClient( &svs.clients[n], "has left" );
	}
	if ( n > 0 ) {
		rtSplit.players = n;
	}
}

static playerState_t states[MAX_SPLIT - 1][PACKET_BACKUP];
static int stateOf[MAX_SPLIT - 1][PACKET_BACKUP];       /* number of the message + 1, 0: none */
void SV_SplitKeepState( int n, int messageNum ) {
	states[n - 1][messageNum & PACKET_MASK] = *SV_GameClientNum( n );
	stateOf[n - 1][messageNum & PACKET_MASK] = messageNum + 1;
}
int SV_SplitPlayerState( int n, int messageNum, playerState_t *ps ) {
	if ( n < 1 || n >= rtSplit.players || stateOf[n - 1][messageNum & PACKET_MASK] != messageNum + 1 ) {
		return 0;
	}
	*ps = states[n - 1][messageNum & PACKET_MASK];
	return 1;
}

void SV_SplitThink( int n, usercmd_t *cmd ) {
	client_t *cl = &svs.clients[n];
	if ( !com_sv_running->integer || sv.state != SS_GAME || !SV_IsSplit( cl ) || cl->state != CS_ACTIVE
		 || cmd->serverTime <= cl->lastUsercmd.serverTime ) {
		return;
	}
	cl->lastPacketTime = svs.time;
	SV_ClientThink( cl, cmd );
}
void SV_SplitClientCommand( int n, const char *text ) {
	if ( com_sv_running->integer && sv.state == SS_GAME && SV_IsSplit( &svs.clients[n] ) ) {
		SV_ExecuteClientCommand( &svs.clients[n], text, qtrue, qfalse );
	}
}
