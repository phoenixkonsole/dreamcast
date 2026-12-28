/* Start, clock, memory and the parts of the original that a console does not have. GPL-2.0-or-later. */
#undef fopen           /* the real ones, see q_port.h */
#undef remove
#include <malloc.h>
#include <stdarg.h>
#include <sys/time.h>
#include <unistd.h>
#include "../../engine/quake2/client/client.h"
#include "../../engine/quake2/client/qmenu.h"
#include "../../engine/quake2/game/game.h"
#include "q_local.h"

int curtime;
unsigned sys_frame_time;

#ifndef __DREAMCAST__
int q_fast;             /* RT_FAST=33: every picture takes 33 ms, however long the PC needs */
#endif
int Sys_Milliseconds( void )
{
	static long base;
	struct timeval tv;
#ifndef __DREAMCAST__
	if ( q_fast )
		return curtime = q_fast;
#endif
	gettimeofday( &tv, NULL );
	if ( !base )
		base = tv.tv_sec - 1;
	return curtime = ( tv.tv_sec - base ) * 1000 + tv.tv_usec / 1000;
}
void Sys_Error( char *error, ... )
{
	static char text[1024];
	va_list ap;
	va_start( ap, error );
	vsnprintf( text, sizeof( text ), error, ap );
	va_end( ap );
	printf( "[Q2] FATAL: %s\n", text );
	fflush( stdout );
	Q_Fatal( text );
}
void Sys_Quit( void )
{
	printf( "[Q2] quit\n" );
	fflush( stdout );
	exit( 0 );
}
void Sys_Init( void ) { }
void Sys_AppActivate( void ) { }
void Sys_CopyProtect( void ) { }
char *Sys_GetClipboardData( void ) { return NULL; }
#if defined( __DREAMCAST__ ) || defined( _WIN32 )
char *Sys_ConsoleInput( void ) { return NULL; }
#else
#include <sys/select.h>
/* a server is told what to do on the terminal */
char *Sys_ConsoleInput( void )
{
	static char line[256];
	static qboolean closed;
	struct timeval none = { 0, 0 };
	fd_set in;
	int n;
	if ( closed || !dedicated->value )
		return NULL;
	FD_ZERO( &in );
	FD_SET( 0, &in );
	if ( select( 1, &in, NULL, NULL, &none ) < 1 )
		return NULL;
	n = read( 0, line, sizeof( line ) - 1 );
	closed = n <= 0;
	if ( closed )
		return NULL;
	line[n] = 0;
	line[strcspn( line, "\r\n" )] = 0;
	return line;
}
#endif
void Sys_ConsoleOutput( char *s ) { fputs( s, stdout ); fflush( stdout ); }
void Sys_Mkdir( char *path ) { }
/* the game is linked into the program */
game_export_t *GetGameAPI( game_import_t *import );
void *Sys_GetGameAPI( void *parms ) { return GetGameAPI( parms ); }
void Sys_UnloadGame( void ) { }

/* ---- input: the clock of the keys, see Key_Event() */
void Sys_SendKeyEvents( void )
{
	static int before;
	int now = Sys_Milliseconds(), ms = before ? now - before : 0;
	before = now;
	Q_Steps();
	Q_Input( ms > 100 ? 100 : ms );
	sys_frame_time = now;
}
static float lookX, lookY, stickX, stickY;
static int mouseX, mouseY;
void Q_PadStick( float x, float y ) { stickX = x; stickY = y; }
void Q_Mouse( int x, int y ) { mouseX += x; mouseY += y; }
void Q_PadLook( float x, float y ) { lookX = x; lookY = y; }
static cvar_t *look_x, *look_y, *look_invert;
void IN_Init( void )
{
	look_x = Cvar_Get( "look_x", "190", CVAR_ARCHIVE );
	look_y = Cvar_Get( "look_y", "120", CVAR_ARCHIVE );
	look_invert = Cvar_Get( "look_invert", "0", CVAR_ARCHIVE );
	Q_PadInit();
}
void IN_Shutdown( void ) { }
void IN_Commands( void ) { }
void IN_Frame( void ) { }
void IN_Activate( qboolean a ) { }
void IN_Move( usercmd_t *cmd )
{
	int x = mouseX, y = mouseY;
	mouseX = mouseY = 0;
	if ( cls.key_dest != key_game || cl_paused->value )
		return;
	cl.viewangles[YAW] -= x * 0.12f + ( lookX + stickX ) * look_x->value * cls.frametime;
	cl.viewangles[PITCH] += ( y * 0.1f + ( lookY + stickY ) * look_y->value * cls.frametime ) * ( look_invert->value ? -1 : 1 );
}

/* ---- the screen has one size; 2D pictures count in points of viddef */
viddef_t viddef;
refexport_t re;
refexport_t GetRefAPI( refimport_t r );
cvar_t *vid_ref, *vid_xpos, *vid_ypos, *vid_fullscreen;
void VID_Init( void )
{
	refimport_t none;
	memset( &none, 0, sizeof( none ) );
	viddef.width = 320;
	viddef.height = 240;
	re = GetRefAPI( none );
	re.Init( NULL, NULL );
	cls.disable_screen = 0;
}
void VID_Shutdown( void ) { if ( re.Shutdown ) re.Shutdown(); }
void VID_CheckChanges( void ) { }
/* ---- the loop */
void Q_Loop( char *commands )
{
	static char *argv[64] = { "quake2" };
	int argc = 1, before, now, frame;
#ifndef __DREAMCAST__
	if ( getenv( "RT_FAST" ) )
		q_fast = 1000;
#endif
	while ( commands && argc < 64 && ( commands = strtok( argc == 1 ? commands : NULL, " \r\n\t" ) ) )
		argv[argc++] = commands;
	Q_Init();
	Q_SaveInit();
	Qcommon_Init( argc, argv );
	Q_Memory( "engine ready" );
	before = Sys_Milliseconds();
	for ( frame = 1 ; ; frame++ )
	{
#ifndef __DREAMCAST__
		if ( getenv( "RT_FAST" ) )
			q_fast += atoi( getenv( "RT_FAST" ) );
#endif
#ifdef __DREAMCAST__
		do
			now = Sys_Milliseconds();
		while ( now - before < 1 );
#else
		while ( ( now = Sys_Milliseconds() ) - before < 12 )
			usleep( 1000 );
#endif
		Qcommon_Frame( now - before > 200 ? 200 : now - before );
		before = now;
		Q_SaveIdle();
		if ( frame == 60 || frame % 600 == 0 )
			Q_Memory( va( "picture %d", frame ) );
	}
}

/* ---- for tests: RT_STEPS (PC) or a file q2.steps on the disc: "100:map base1;200:pad 1024;210:pad 0":
 * console commands and buttons by picture; "look X Y" holds the stick */
#ifdef __DREAMCAST__
#define STEPS_FILE Q_BASE "/q2.steps"
#endif
struct pad_s q_padOther[4];
void Q_Steps( void )
{
	static int frame;
	static char *next;
	float x, y;
	int a, n;
	if ( !frame++ )
	{
#ifdef STEPS_FILE
		static char text[4096];
		FILE *f = fopen( STEPS_FILE, "r" );
		if ( f )
		{
			fread( text, 1, sizeof( text ) - 1, f );
			fclose( f );
			next = text;
		}
#else
		next = getenv( "RT_STEPS" );
#endif
	}
	while ( next && *next && atoi( next ) <= frame )
	{
		char cmd[256], *c = strchr( next, ':' ), *e = strchr( next, ';' );
		if ( !c )
		{
			next = NULL;
			break;
		}
		Com_sprintf( cmd, sizeof( cmd ), "%.*s", e ? (int)( e - c - 1 ) : (int)strcspn( c + 1, "\r\n" ), c + 1 );
		next = e ? e + 1 : NULL;
		if ( sscanf( cmd, "pad %d", &a ) == 1 )
			q_padTest = a;
		else if ( sscanf( cmd, "pad%d %d %f %f", &n, &a, &x, &y ) == 4 && n > 1 && n < 5 )
			q_padOther[n - 1] = (struct pad_s){ a, x, y };
		else if ( sscanf( cmd, "look %f %f", &x, &y ) == 2 )
			Q_PadLook( x, y );
		else
			Cbuf_AddText( va( "%s\n", cmd ) );
	}
}
