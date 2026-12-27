/* The buttons of the controllers. There are more actions than buttons, so L is a second layer: held
 * down, the other buttons do something else, and a short press of L alone takes the next weapon.
 * Player 1 is the player of the game and gets its commands, player 2 is asked for by the
 * game itself (engine/openjk/shared/jk/jk_split.cpp). GPL-2.0-or-later. */
#include "client/client.h"
#include "sys/sys_local.h"
#include "jk_local.h"
#include "../../engine/openjk/shared/jk/jk_split.h"

#define TAP 350         /* ms: longer is not a short press */
#define DEAD 14         /* of 128: the stick does not come back to exactly 0 */

extern "C" { unsigned char jk_isLocal[1024]; int jk_foes; }
jkPad_t jk_pads[JK_PADS], jk_padTest[JK_PADS];
static_assert( JK_PADS == JK_PLAYERS, "a controller for each player" );
float jk_view[JK_PLAYERS][3];
static struct {
	int before;                 /* buttons */
	int layer, layerTime;       /* 1: L is down, 2: and was used, or is no longer short */
	int second;                 /* buttons that were pressed while L was down */
	int hold, tap;              /* BUTTON_*: now, and since the last command */
	int forward, right, up, upTap;
	int actions;                /* JK_ACT_* */
} player[JK_PLAYERS];
static cvar_t *invert, *speed;

static const struct { int pad, first, second; } acts[] = {
	{ PAD_B, 0, JK_ACT_STYLE }, { PAD_X, 0, JK_ACT_BACTA }, { PAD_R, 0, JK_ACT_PUSH },
	{ PAD_UP, 0, JK_ACT_USEITEM }, { PAD_DOWN, 0, JK_ACT_NEXTITEM }, { PAD_LEFT, 0, JK_ACT_PREVFORCE },
	{ PAD_RIGHT, 0, JK_ACT_NEXTFORCE }, { PAD_START, 0, JK_ACT_JOIN },
};
static const char *const commands[] = {     /* in the order of JK_ACT_* */
	"weapnext", "saberAttackCycle", "use_bacta", "force_throw", "invuse", "invnext", "forceprev", "forcenext"
};
static const struct { int pad, key; } menuKeys[] = {
	{ PAD_A, A_ENTER }, { PAD_R, A_ENTER }, { PAD_X, A_ENTER }, { PAD_B, A_ESCAPE }, { PAD_START, A_ESCAPE },
	{ PAD_UP, A_CURSOR_UP }, { PAD_DOWN, A_CURSOR_DOWN }, { PAD_LEFT, A_CURSOR_LEFT }, { PAD_RIGHT, A_CURSOR_RIGHT },
};

void JK_PadInit( void ) {
	invert = Cvar_Get( "jk_invert", "0", CVAR_ARCHIVE );
	speed = Cvar_Get( "jk_lookspeed", "1", CVAR_ARCHIVE );
}
int JK_Players( void ) {
	static cvar_t *players;
	if ( !players ) {
		players = Cvar_Get( "jk_players", "1", 0 );
	}
	const int n = players->integer;
	return n < 1 ? 1 : n > JK_PLAYERS ? JK_PLAYERS : n;
}
int JK_Versus( void ) {
	static cvar_t *versus;
	if ( !versus ) {
		versus = Cvar_Get( "jk_versus", "0", 0 );
	}
	return versus->integer;
}

static void key( int k, qboolean down ) { Sys_QueEvent( 0, SE_KEY, k, down, 0, NULL ); }
/* slow near the middle: -1 to 1 */
static float stick( int v ) {
	float f = ( abs( v ) - DEAD ) / (float)( 120 - DEAD );
	if ( f <= 0 ) {
		return 0;
	}
	f = f > 1 ? 1 : f;
	f = f * ( 0.35f + 0.65f * f );
	return v < 0 ? -f : f;
}
/* once per picture; ms: since the one before */
void JK_Pad( int ms ) {
	const int menu = Key_GetCatcher() != 0, players = JK_Players();
	int n, i;
	for ( n = 0; n < JK_PLAYERS; n++ ) {
		jkPad_t p = jk_pads[n];
		float *view = n ? jk_view[n] : cl.viewangles, turn;
		if ( jk_padTest[n].present ) {
			p = jk_padTest[n];
		}
		const int went = p.buttons & ~player[n].before;
		int down;
		if ( ( went & PAD_START ) && !( p.buttons & PAD_L ) && !menu && ( !n || n < players ) ) {
			key( A_ESCAPE, qtrue );
			key( A_ESCAPE, qfalse );
		} else if ( menu ) {
			for ( i = 0; i < (int)( sizeof( menuKeys ) / sizeof( menuKeys[0] ) ); i++ ) {
				if ( went & menuKeys[i].pad ) {
					key( menuKeys[i].key, qtrue );
					key( menuKeys[i].key, qfalse );
				}
			}
		}
		player[n].before = p.buttons;
		if ( menu ) {               /* what is held down now does nothing until it was let go */
			player[n].second = ~0;
			player[n].layer = p.buttons & PAD_L ? 2 : 0;
			player[n].hold = player[n].tap = player[n].actions = 0;
			player[n].forward = player[n].right = player[n].up = player[n].upTap = 0;
			continue;
		}
		player[n].second &= p.buttons;
		if ( p.buttons & PAD_L ) {
			if ( !player[n].layer ) {
				player[n].layer = 1;
				player[n].layerTime = 0;
			} else if ( ( player[n].layerTime += ms ) > TAP ) {
				player[n].layer = 2;
			}
			if ( went & ~PAD_L ) {
				player[n].layer = 2;
				player[n].second |= went & ~PAD_L;
			}
			for ( i = 0; i < (int)( sizeof( acts ) / sizeof( acts[0] ) ); i++ ) {
				if ( went & acts[i].pad ) {
					player[n].actions |= acts[i].second;
				}
			}
		} else {
			if ( player[n].layer == 1 ) {
				player[n].actions |= JK_ACT_WEAPON;
			}
			player[n].layer = 0;
		}
		down = p.buttons & ~player[n].second;
		player[n].hold = ( down & PAD_R ? BUTTON_ATTACK : 0 ) | ( down & PAD_B ? BUTTON_ALT_ATTACK : 0 ) |
			( down & PAD_X ? BUTTON_USE : 0 ) | ( down & PAD_Y ? BUTTON_USE_FORCE : 0 );
		player[n].tap |= player[n].hold;
		player[n].forward = ( down & PAD_UP ? 127 : 0 ) - ( down & PAD_DOWN ? 127 : 0 );
		player[n].right = ( down & PAD_RIGHT ? 127 : 0 ) - ( down & PAD_LEFT ? 127 : 0 );
		player[n].up = down & PAD_A ? 127 : ( p.buttons & PAD_L ) && ( p.buttons & PAD_A ) ? -127 : 0;
		if ( player[n].up ) {
			player[n].upTap = player[n].up;
		}
		turn = ms * 0.001f * speed->value * ( n ? 1 : cl.cgameSensitivity > 0 ? cl.cgameSensitivity : 1 );
		view[YAW] -= stick( p.x ) * 210 * turn;
		view[PITCH] += stick( p.y ) * 130 * turn * ( invert->integer ? -1 : 1 );
		if ( n ) {
			view[YAW] = AngleNormalize180( view[YAW] );
			view[PITCH] = view[PITCH] > 85 ? 85 : view[PITCH] < -85 ? -85 : view[PITCH];
		} else {
			for ( i = 0; i < (int)( sizeof( commands ) / sizeof( commands[0] ) ); i++ ) {
				if ( player[0].actions & ( 1 << i ) ) {
					Cbuf_AddText( va( "%s\n", commands[i] ) );
				}
			}
			player[0].actions = 0;
		}
	}
}
/* what the player does, added to a command */
void JK_PadCmd( int n, usercmd_t *cmd ) {
	const int up = player[n].upTap;
	cmd->buttons |= player[n].hold | player[n].tap;
	if ( player[n].forward ) {
		cmd->forwardmove = player[n].forward;
	}
	if ( player[n].right ) {
		cmd->rightmove = player[n].right;
	}
	if ( up ) {
		cmd->upmove = up;
	}
	player[n].tap = 0;
	player[n].upTap = 0;
}
int JK_PadActions( int n ) {
	const int a = player[n].actions;
	player[n].actions = 0;
	return a;
}
