/* PC: no input, the test script speaks to the console. Sound is off. GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
void IN_Init( void *w ) { }
/* RT_STEPS="100:hunksmalllog;200:key 178;210:mouse 40 -3": console commands, keys and mouse by picture */
void IN_Frame( void ) {
	static int frame;
	static char *next;
	static int up;
	if ( !frame++ ) {
		next = getenv( "RT_STEPS" );
	}
	if ( up ) {
		Com_QueueEvent( 0, SE_KEY, up, qfalse, 0, NULL );
		up = 0;
	}
	while ( next && *next && atoi( next ) <= frame ) {
		char cmd[256], *c = strchr( next, ':' ), *e = strchr( next, ';' );
		int a, b;
		if ( !c ) {
			next = NULL;
			break;
		}
		Q_strncpyz( cmd, c + 1, e ? MIN( (int)( e - c ), (int)sizeof( cmd ) ) : (int)sizeof( cmd ) );
		next = e ? e + 1 : NULL;
		if ( sscanf( cmd, "key %d", &a ) == 1 ) {
			Com_QueueEvent( 0, SE_KEY, a, qtrue, 0, NULL );
			up = a;
			break;
		} else if ( sscanf( cmd, "down %d", &a ) == 1 ) {
			Com_QueueEvent( 0, SE_KEY, a, qtrue, 0, NULL );
		} else if ( sscanf( cmd, "mouse %d %d", &a, &b ) == 2 ) {
			Com_QueueEvent( 0, SE_MOUSE, a, b, 0, NULL );
		} else {
			Cbuf_AddText( va( "%s\n", cmd ) );
		}
	}
}
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
qboolean SNDDMA_Init( void ) { return qfalse; }
int SNDDMA_GetDMAPos( void ) { return 0; }
void SNDDMA_Shutdown( void ) { }
void SNDDMA_BeginPainting( void ) { }
void SNDDMA_Submit( void ) { }
