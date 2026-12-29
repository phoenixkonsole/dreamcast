/* The controllers in the menu of the engine: buttons become keys, whoever presses them. In the game
 * client/cl_split.c reads rtPads itself. GPL-3.0-or-later. */
#include "../../engine/et/client/client.h"
#include "et_local.h"

static const struct { int button, menu; } map[] = {
	{ RT_BTN_A, K_ENTER }, { RT_BTN_B, K_ESCAPE }, { RT_BTN_START, K_JOY1 },
	{ RT_BTN_UP, K_UPARROW }, { RT_BTN_DOWN, K_DOWNARROW }, { RT_BTN_LEFT, K_LEFTARROW }, { RT_BTN_RIGHT, K_RIGHTARROW },
};
#define BUTTONS (int)( sizeof( map ) / sizeof( map[0] ) )

void RT_PadInit( void ) { }
/* once per picture, after rtPads has been filled */
void RT_Pad( void ) {
	static int held;
	int i, n, buttons = 0, only = cls.state == CA_ACTIVE ? CL_SplitSocket() : -1;     /* the others play on */
	for ( n = 0; n < MAX_SPLIT; n++ ) {
		if ( rtPads[n].connected && ( only < 0 || n == only || !rtPads[only].connected ) ) {
			buttons |= rtPads[n].buttons;
			if ( ( rtPads[n].buttons & ( RT_BTN_A | RT_BTN_START ) ) && cls.keyCatchers && cls.state != CA_ACTIVE ) {
				CL_SplitFirst( n );
			}
			if ( rtPads[n].y < -0.6f ) {
				buttons |= RT_BTN_UP;
			} else if ( rtPads[n].y > 0.6f ) {
				buttons |= RT_BTN_DOWN;
			}
			if ( rtPads[n].x < -0.6f ) {
				buttons |= RT_BTN_LEFT;
			} else if ( rtPads[n].x > 0.6f ) {
				buttons |= RT_BTN_RIGHT;
			}
		}
	}
	for ( i = 0; i < BUTTONS; i++ ) {
		if ( ( buttons & ~held & map[i].button ) && cls.keyCatchers ) {
			Com_QueueEvent( 0, SE_KEY, map[i].menu, qtrue, 0, NULL );
			Com_QueueEvent( 0, SE_KEY, map[i].menu, qfalse, 0, NULL );
		}
	}
	held = buttons;
}
