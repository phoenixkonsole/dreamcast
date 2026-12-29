/*
 * The client's side of the split screen, see qcommon/split.h: controllers become the commands
 * (usercmd_t) of up to four players. GPL-3.0-or-later, like the engine.
 */
#include "client.h"
#include "../qcommon/split.h"

rtPad_t rtPads[MAX_SPLIT];

typedef struct {
	int pad;                    /* socket + 1 */
	int found;                  /* the controller has been there */
	usercmd_t cmds[CMD_BACKUP];
	vec3_t angles;
	int weapon, flags, ident;
	float sensitivity;
	int held;                   /* buttons of the picture before */
	int layer, layerTime;       /* L: 1 is down, 2 has been used or is no longer short */
	int zoom, crouch;
	float turn, pitch;
} player_t;
static player_t players[MAX_SPLIT];

static cvar_t *cl_padYaw, *cl_padPitch, *cl_padInvert, *et_players;

/* commands of the cgame for the server wait until the cgame has returned */
static char waiting[16][MAX_STRING_CHARS / 2];
static int waitingFor[16], numWaiting;

#define TAP 350                 /* ms: longer is not a short press */

/* a command of the console for the cgame, as if player n had typed it */
static void console( int n, const char *text ) {
	if ( !cgvm ) {
		return;
	}
	rtSplit.view = n;
	Cmd_TokenizeString( text );
	VM_Call( cgvm, CG_CONSOLE_COMMAND );
	rtSplit.view = 0;
}

static float curve( float v ) {     /* dead zone, slow in the middle */
	float a = fabs( v );
	if ( a < 0.12f ) {
		return 0;
	}
	a = ( a - 0.12f ) / 0.88f;
	a = a > 1 ? 1 : a;
	a = 0.35f * a + 0.65f * a * a;
	return v < 0 ? -a : a;
}

static void pad( int n, usercmd_t *cmd, float *angles, int ms ) {
	player_t *p = &players[n];
	static const rtPad_t none;
	const rtPad_t *pd = p->pad && rtPads[p->pad - 1].connected ? &rtPads[p->pad - 1] : &none;
	int b = pd->buttons, press, i;
	float t;

	if ( rtSplit.menu[n] ) {        /* there the stick is a second cross */
		b |= ( pd->y < -0.6f ? RT_BTN_UP : pd->y > 0.6f ? RT_BTN_DOWN : 0 ) | ( pd->x < -0.6f ? RT_BTN_LEFT : pd->x > 0.6f ? RT_BTN_RIGHT : 0 );
	}
	press = b & ~p->held;
	p->held = b;
	if ( cl.snap.ps.pm_type == PM_INTERMISSION ) {
		if ( press & ( RT_BTN_A | RT_BTN_START ) ) {
			console( n, "splitmenu ready" );
		}
		return;
	}
	if ( rtSplit.menu[n] ) {
		static const struct { int button; const char *name; } nav[] = {
			{ RT_BTN_UP, "up" }, { RT_BTN_DOWN, "down" }, { RT_BTN_LEFT, "left" }, { RT_BTN_RIGHT, "right" },
			{ RT_BTN_A, "ok" }, { RT_BTN_R, "ok" }, { RT_BTN_B, "back" }, { RT_BTN_START, "close" } };
		for ( i = 0; i < (int)( sizeof( nav ) / sizeof( nav[0] ) ) && rtSplit.menu[n]; i++ ) {
			if ( press & nav[i].button ) {
				console( n, va( "splitmenu %s", nav[i].name ) );
			}
		}
		p->layer = 2;
		cmd->buttons |= BUTTON_TALK;
		if ( p->zoom ) {
			p->zoom = 0;
			console( n, "-zoom" );
		}
		return;
	}
	if ( press & RT_BTN_START ) {
		console( n, "splitmenu open" );
		return;
	}
	if ( b & RT_BTN_L ) {
		if ( !p->layer ) {
			p->layer = 1;
			p->layerTime = 0;
		} else if ( ( p->layerTime += ms ) > TAP ) {
			p->layer = 2;
		}
		if ( b & ~RT_BTN_L ) {
			p->layer = 2;
		}
	} else if ( p->layer ) {
		if ( p->layer == 1 ) {
			console( n, "weapnext" );
		}
		p->layer = 0;
	}

	/* the stick looks around; it speeds up while it is all the way to the side */
	t = curve( pd->x );
	p->turn = fabs( t ) > 0.9f ? p->turn + ms * 0.0015f : 0;
	p->turn = p->turn > 0.8f ? 0.8f : p->turn;
	angles[YAW] -= t * ( 1 + p->turn ) * cl_padYaw->value * p->sensitivity * ms * 0.001f;
	angles[PITCH] += curve( pd->y ) * cl_padPitch->value * p->sensitivity * ms * 0.001f * ( cl_padInvert->integer ? -1 : 1 );

	/* the cross walks */
	if ( b & RT_BTN_UP ) {
		cmd->forwardmove = 127;
	}
	if ( p->layer ) {
		if ( b & RT_BTN_UP ) {
			cmd->buttons |= BUTTON_SPRINT;
		}
		if ( b & RT_BTN_LEFT ) {
			cmd->wbuttons |= WBUTTON_LEANLEFT;
		}
		if ( b & RT_BTN_RIGHT ) {
			cmd->wbuttons |= WBUTTON_LEANRIGHT;
		}
		if ( press & RT_BTN_B ) {
			console( n, "weapprev" );
		}
		if ( b & RT_BTN_Y ) {
			cmd->wbuttons |= WBUTTON_PRONE;
		}
		if ( press & RT_BTN_R ) {
			console( n, "weapalt" );
		}
		if ( press & RT_BTN_A ) {
			console( n, "splitmenu kit" );
		}
		if ( press & RT_BTN_DOWN ) {
			console( n, "+scores" );
		}
		if ( ( b & RT_BTN_X ) && !p->zoom ) {
			p->zoom = 1;
			console( n, "+zoom" );
		}
	} else {
		if ( b & RT_BTN_DOWN ) {
			cmd->forwardmove = -127;
		}
		if ( b & RT_BTN_RIGHT ) {
			cmd->rightmove = 127;
		}
		if ( b & RT_BTN_LEFT ) {
			cmd->rightmove = -127;
		}
		if ( b & RT_BTN_X ) {
			cmd->upmove = 127;
		}
		if ( b & RT_BTN_Y ) {
			cmd->upmove = -127;
		}
		if ( b & RT_BTN_A ) {
			cmd->buttons |= BUTTON_ACTIVATE;
		}
		if ( b & RT_BTN_B ) {
			cmd->wbuttons |= WBUTTON_RELOAD;
		}
		if ( b & RT_BTN_R ) {
			cmd->buttons |= BUTTON_ATTACK;
		}
	}
	if ( p->zoom && !( b & RT_BTN_X ) ) {
		p->zoom = 0;
		console( n, "-zoom" );
	}
	if ( b ) {
		cmd->buttons |= BUTTON_ANY;
	}
}

static void finish( int n, usercmd_t *cmd, vec3_t angles ) {
	int i;
	if ( rtSplit.recoil[n] && fabs( angles[PITCH] + rtSplit.recoil[n] ) < 40 ) {
		angles[PITCH] += rtSplit.recoil[n];
	}
	rtSplit.recoil[n] = 0;
	/* the angles are relative to those of the server: only differences are limited here */
	for ( i = 0; i < 3; i++ ) {
		cmd->angles[i] = ANGLE2SHORT( angles[i] );
	}
}

/* a socket nobody plays with: Start joins */
static void join( void ) {
	int i, n, used = 0;
	/* as many as asked for in the menu, also if their controllers come later */
	while ( rtSplit.players < et_players->integer && ( n = SV_SplitJoin() ) > 0 ) {
		memset( &players[n], 0, sizeof( players[n] ) );
		players[n].sensitivity = 1;
	}
	for ( n = 0; n < rtSplit.players; n++ ) {
		used |= 1 << players[n].pad;
	}
	/* any socket will do: who has no controller yet gets the first free one, who has lost it the one
	 * on which START is pressed */
	for ( n = 0; n < rtSplit.players; n++ ) {
		player_t *p = &players[n];
		if ( p->pad && rtPads[p->pad - 1].connected ) {
			continue;
		}
		for ( i = 0; i < MAX_SPLIT; i++ ) {
			if ( rtPads[i].connected && !( used & 2 << i ) && ( !p->found || rtPads[i].buttons & RT_BTN_START ) ) {
				used = ( used & ~( 1 << p->pad ) ) | 2 << i;
				p->pad = i + 1;
				p->found = 1;
				p->held = rtPads[i].buttons;
				break;
			}
		}
	}
	for ( i = 0; i < MAX_SPLIT; i++ ) {
		if ( ( rtPads[i].buttons & RT_BTN_START ) && !( used & 2 << i ) && rtSplit.players < MAX_SPLIT ) {
			if ( ( n = SV_SplitJoin() ) > 0 ) {
				memset( &players[n], 0, sizeof( players[n] ) );
				players[n].pad = i + 1;
				players[n].found = 1;
				players[n].sensitivity = 1;
				players[n].held = rtPads[i].buttons;
				used |= 2 << i;
			}
		}
	}
}
/* who starts the level is player 1 */
void CL_SplitFirst( int socket ) {
	int n;
	players[0].pad = socket + 1;
	players[0].found = 1;
	for ( n = 1; n < MAX_SPLIT; n++ ) {
		players[n].pad = players[n].found = 0;
	}
}
/* the socket of player 1, -1 if none yet */
int CL_SplitSocket( void ) { return players[0].pad - 1; }

void CL_SplitCommands( void ) {
	static int last;
	int n, ms = com_frameTime - last;
	usercmd_t *cmd = &cl.cmds[cl.cmdNumber & CMD_MASK];

	last = com_frameTime;
	ms = ms > 200 ? 200 : ms < 0 ? 0 : ms;
	for ( n = 0; n < numWaiting; n++ ) {
		if ( waitingFor[n] < 0 ) {
			SV_SplitLeave();
			Cvar_Set( "et_players", va( "%i", rtSplit.players ) );
		} else {
			SV_SplitClientCommand( waitingFor[n], waiting[n] );
		}
	}
	numWaiting = 0;
	if ( cls.state != CA_ACTIVE || !cl.snap.valid ) {
		return;
	}
	join();
	if ( !cls.keyCatchers ) {       /* else the controllers move in the menu of the engine */
		players[0].sensitivity = cl.cgameSensitivity;
		pad( 0, cmd, cl.viewangles, ms );
	} else {
		players[0].held = -1;
	}
	finish( 0, cmd, cl.viewangles );
	for ( n = 1; n < rtSplit.players; n++ ) {
		player_t *p = &players[n];
		cmd = &p->cmds[cl.cmdNumber & CMD_MASK];
		memset( cmd, 0, sizeof( *cmd ) );
		pad( n, cmd, p->angles, ms );
		finish( n, cmd, p->angles );
		cmd->weapon = p->weapon;
		cmd->flags = p->flags;
		cmd->identClient = p->ident;
		cmd->serverTime = cl.serverTime;
		SV_SplitThink( n, cmd );
	}
}
int CL_SplitUserCmd( int n, int number, usercmd_t *cmd ) {
	*cmd = players[n].cmds[number & CMD_MASK];
	return 1;
}
void CL_SplitUserCmdValue( int n, int weapon, int flags, float sensitivity, int ident ) {
	players[n].weapon = weapon;
	players[n].flags = flags;
	players[n].sensitivity = sensitivity;
	players[n].ident = ident;
}
/* n -1: the last player leaves */
void CL_SplitSendCommand( int n, const char *text ) {
	if ( numWaiting < (int)( sizeof( waiting ) / sizeof( waiting[0] ) ) ) {
		waitingFor[numWaiting] = n;
		Q_strncpyz( waiting[numWaiting++], text, sizeof( waiting[0] ) );
	}
}
static void leave_f( void ) { CL_SplitSendCommand( -1, "" ); }
void CL_SplitInit( void ) {
	et_players = Cvar_Get( "et_players", "1", 0 );
	cl_padYaw = Cvar_Get( "cl_padYaw", "170", CVAR_ARCHIVE );
	cl_padPitch = Cvar_Get( "cl_padPitch", "110", CVAR_ARCHIVE );
	cl_padInvert = Cvar_Get( "cl_padInvert", "0", CVAR_ARCHIVE );
	Cmd_AddCommand( "splitleave", leave_f );
}
