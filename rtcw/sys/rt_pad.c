/* The buttons of the controller. There are more actions than buttons, so L is a second layer: held
 * down, the other buttons do something else, and a short press of L alone takes the next weapon.
 * GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "rt_local.h"

#define TAP 350         /* ms: longer is not a short press */

static const struct { int button, game, second, menu; const char *does, *doesSecond; } map[] = {
	{ PAD_A, K_JOY1, K_JOY5, K_MOUSE1, "+activate", "+kick" },
	{ PAD_B, K_JOY2, K_JOY6, K_ESCAPE, "+reload", "weapprev" },
	{ PAD_X, K_JOY3, K_JOY7, 0, "+moveup", "+zoom" },
	{ PAD_Y, K_JOY4, K_JOY8, 0, "+movedown", "+useitem" },
	{ PAD_START, K_ESCAPE, K_ESCAPE, K_ESCAPE },
	{ PAD_UP, K_UPARROW, K_JOY9, K_UPARROW, "+forward", "+forward;+sprint" },
	{ PAD_DOWN, K_DOWNARROW, K_JOY10, K_DOWNARROW, "+back", "notebook" },
	{ PAD_LEFT, K_LEFTARROW, K_JOY11, K_LEFTARROW, "+moveleft", "itemprev" },
	{ PAD_RIGHT, K_RIGHTARROW, K_JOY12, K_RIGHTARROW, "+moveright", "itemnext" },
	{ PAD_R, K_MOUSE1, K_JOY13, K_MOUSE1, "+attack", "weapalt" },
};
#define BUTTONS (int)( sizeof( map ) / sizeof( map[0] ) )
#define NEXT K_JOY14

int rt_padTest;         /* buttons that the test script holds down */

static void key( int k, int down ) { Com_QueueEvent( 0, SE_KEY, k, down, 0, NULL ); }

void RT_PadInit( void ) {
	int i;
	for ( i = 0; i < BUTTONS; i++ ) {
		if ( map[i].does ) {
			Cbuf_AddText( va( "bind %s \"%s\"\n", Key_KeynumToString( map[i].game, qfalse ), map[i].does ) );
			Cbuf_AddText( va( "bind %s \"%s\"\n", Key_KeynumToString( map[i].second, qfalse ), map[i].doesSecond ) );
		}
	}
	Cbuf_AddText( va( "bind %s weapnext\n", Key_KeynumToString( NEXT, qfalse ) ) );
	Cbuf_AddText( "bind MOUSE2 weapnext; bind MWHEELUP weapprev; bind MWHEELDOWN weapnext\n" );
}
/* once per picture: which buttons are down, and how many ms have passed */
void RT_Pad( int buttons, int ms ) {
	static int held[BUTTONS], layer, layerTime;     /* layer: 1 L is down, 2 and was used or is no longer short */
	int i, menu = Key_GetCatcher() != 0;
	RT_Auto( ms );
	buttons |= rt_padTest;
	if ( buttons & PAD_L ) {
		if ( !layer ) {
			layer = menu ? 2 : 1;
			layerTime = 0;
		} else if ( ( layerTime += ms ) > TAP ) {
			layer = 2;
		}
	}
	for ( i = 0; i < BUTTONS; i++ ) {
		int down = ( buttons & map[i].button ) != 0;
		if ( down && !held[i] ) {
			held[i] = menu ? map[i].menu : layer ? map[i].second : map[i].game;
			if ( held[i] ) {
				key( held[i], qtrue );
			}
			if ( layer ) {
				layer = 2;
			}
		} else if ( !down && held[i] ) {            /* the key it was, also if L was let go before */
			key( held[i], qfalse );
			held[i] = 0;
		}
	}
	if ( layer && !( buttons & PAD_L ) ) {
		if ( layer == 1 && !menu ) {
			key( NEXT, qtrue );
			key( NEXT, qfalse );
		}
		layer = 0;
	}
}
