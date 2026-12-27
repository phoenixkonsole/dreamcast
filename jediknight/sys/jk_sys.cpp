/*
 * Jedi Outcast and Jedi Academy for the Dreamcast - system layer (KallistiOS and
 * 32-bit Linux). The renderer and the game are linked into the program.
 * GPL-2.0-or-later.
 */
#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "client/client.h"
#include "sys/sys_local.h"
#include "sys/sys_loadlib.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "jk_local.h"

/* ---- modules */
extern "C" {
void *GetGameAPI( void * );
void *GetRefAPI( int, void * );
void game_dllEntry( intptr_t ( *syscallptr )( intptr_t, ... ) );
intptr_t game_vmMain( int, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t );
extern int JK_edge0_data[], JK_edge1_data[], JK_edge0_bss[], JK_edge1_bss[];
}

/* The game counts on being loaded anew for every level: all its variables have to be as at the
 * start of the program (after the constructors). Else pointers into the level before survive. */
static struct { char *data; int ndata; int *spans; } start;
#ifdef __SANITIZE_ADDRESS__      /* it does not like the space between the variables */
#pragma GCC push_options
#pragma GCC optimize( "no-tree-loop-distribute-patterns" )
__attribute__(( no_sanitize_address )) static void rawCopy( void *d, const void *s, int n ) { char *a = (char *)d; const char *b = (const char *)s; while ( n-- > 0 ) *a++ = *b++; }
__attribute__(( no_sanitize_address )) static void rawZero( void *d, int n ) { char *a = (char *)d; while ( n-- > 0 ) *a++ = 0; }
#pragma GCC pop_options
#define memcpy rawCopy
#define memset( d, v, n ) rawZero( d, n )
__attribute__(( no_sanitize_address ))
#endif
static void fresh( void ) {
	char *d = (char *)( JK_edge0_data + 8 ), *b = (char *)( JK_edge0_bss + 8 );
	int nd = (char *)JK_edge1_data - d, nb = (char *)JK_edge1_bss - b, i, k, n = 0;
	int *w = (int *)b;
	if ( nd < 0 || nb < 0 ) {
		Sys_Error( "the game is linked in the wrong order" );
	}
	if ( !start.data ) {
		start.ndata = nd;
		start.data = (char *)malloc( nd );
		memcpy( start.data, d, nd );
		/* what the constructors wrote: place, length, words */
		for ( k = 0; k < 2; k++ ) {
			for ( n = i = 0; i < nb / 4; ) {
				int from = i;
				if ( !w[i] ) { i++; continue; }
				while ( i < nb / 4 && w[i] ) { i++; }
				if ( k ) {
					start.spans[n] = from;
					start.spans[n + 1] = i - from;
					memcpy( start.spans + n + 2, w + from, ( i - from ) * 4 );
				}
				n += 2 + i - from;
			}
			if ( !k ) {
				start.spans = (int *)calloc( n + 2, 4 );
			}
		}
		printf( "[JK] game: %d KB of variables, %d KB with values, %d KB from constructors\n", nb / 1024, nd / 1024, n / 256 );
		return;
	}
	memcpy( d, start.data, nd );
	memset( b, 0, nb );
	for ( int *s = start.spans; s[1]; s += 2 + s[1] ) {
		memcpy( w + s[0], s + 2, s[1] * 4 );
	}
}
#undef memcpy
#undef memset
void *Sys_LoadSPGameDll( const char *name, GetGameAPIProc **api ) {
	fresh();
	*api = GetGameAPI;
	return (void *)&start;
}
void *Sys_LoadDll( const char *name, qboolean useSystemLib ) { return (void *)GetRefAPI; }
void Sys_UnloadDll( void *h ) { }
void JK_UnloadLibrary( void *h ) { }
void *JK_LoadFunction( void *h, const char *name ) {
	return !strcmp( name, "GetRefAPI" ) ? (void *)GetRefAPI : !strcmp( name, "GetGameAPI" ) ? (void *)GetGameAPI
		: !strcmp( name, "dllEntry" ) ? (void *)game_dllEntry : !strcmp( name, "vmMain" ) ? (void *)game_vmMain : NULL;
}

/* ---- time */
int Sys_Milliseconds( bool baseTime ) {
	static long base;
	struct timeval tv;
	gettimeofday( &tv, NULL );
	if ( !base ) {
		base = tv.tv_sec;
	}
	return ( tv.tv_sec - base ) * 1000 + tv.tv_usec / 1000;
}
int Sys_Milliseconds2( void ) { return Sys_Milliseconds( false ); }
void Sys_Sleep( int ms ) {
	if ( ms > 0 ) {
		usleep( ms * 1000 );
	}
}

/* ---- text */
void Sys_Print( const char *msg ) {
	fputs( msg, stdout );
	fflush( stdout );
}
void NORETURN QDECL Sys_Error( const char *fmt, ... ) {
	va_list ap;
	printf( "[JK] FATAL: " );
	va_start( ap, fmt );
	vprintf( fmt, ap );
	va_end( ap );
	printf( "\n" );
	fflush( stdout );
	JK_Fatal();
}
void NORETURN Sys_Quit( void ) {
	printf( "[JK] quit\n" );
	fflush( stdout );
	_exit( 0 );      /* without destructors: fresh() set back what they would free */
}
cvar_t *com_unfocused, *com_minimized, *com_maxfps, *com_maxfpsUnfocused, *com_maxfpsMinimized;
void Sys_Init( void ) {
	Cvar_Get( "arch", "dreamcast", CVAR_ROM );
	Cvar_Get( "username", "player", CVAR_ROM );
	com_unfocused = Cvar_Get( "com_unfocused", "0", CVAR_ROM );
	com_minimized = Cvar_Get( "com_minimized", "0", CVAR_ROM );
	com_maxfps = Cvar_Get( "com_maxfps", "60", 0 );
	com_maxfpsUnfocused = Cvar_Get( "com_maxfpsUnfocused", "0", 0 );
	com_maxfpsMinimized = Cvar_Get( "com_maxfpsMinimized", "0", 0 );
}
char *Sys_ConsoleInput( void ) { return NULL; }
char *Sys_GetCurrentUser( void ) { return (char *)"player"; }
char *Sys_GetClipboardData( void ) { return NULL; }
bool Sys_RandomBytes( byte *s, int len ) { return false; }
qboolean Sys_LowPhysicalMemory( void ) { return qtrue; }
void Sys_SetErrorText( const char *t ) { }
void Sys_SetProcessorAffinity( void ) { }
qboolean Sys_CheckCD( void ) { return qtrue; }

/* ---- files */
static char installPath[MAX_OSPATH] = JK_BASEPATH;
char *Sys_Cwd( void ) { return installPath; }
void Sys_SetDefaultInstallPath( const char *p ) { Q_strncpyz( installPath, p, sizeof( installPath ) ); }
char *Sys_DefaultInstallPath( void ) { return installPath; }
char *Sys_DefaultHomePath( void ) { return (char *)JK_HOMEPATH; }
const char *Sys_Basename( const char *path ) { const char *s = strrchr( path, '/' ); return s ? s + 1 : path; }
const char *Sys_Dirname( const char *path ) { return "."; }
bool Sys_PathCmp( const char *a, const char *b ) { return !Q_stricmp( a, b ); }
time_t Sys_FileTime( const char *path ) { struct stat st; return stat( path, &st ) ? -1 : st.st_mtime; }
qboolean Sys_Mkdir( const char *path ) { return (qboolean)( !strncmp( path, "/ram", 4 ) || mkdir( path, 0750 ) == 0 || errno == EEXIST ); }

#define MAX_FOUND_FILES 256
char **Sys_ListFiles( const char *dir, const char *ext, char *filter, int *num, qboolean wantsubs ) {
	static char *found[MAX_FOUND_FILES];
	struct dirent *d;
	struct stat st;
	char path[MAX_OSPATH], **list;
	int n = 0, el;
	DIR *f;
	*num = 0;
	if ( !( f = opendir( dir ) ) ) {
		return NULL;
	}
	if ( !ext ) {
		ext = "";
	}
	if ( ext[0] == '/' && !ext[1] ) {
		ext = "";
		wantsubs = qtrue;
	}
	el = strlen( ext );
	while ( ( d = readdir( f ) ) && n < MAX_FOUND_FILES - 1 ) {
		int len = strlen( d->d_name );
		Com_sprintf( path, sizeof( path ), "%s/%s", dir, d->d_name );
		if ( stat( path, &st ) || ( S_ISDIR( st.st_mode ) != 0 ) != wantsubs ) {
			continue;
		}
		if ( filter ? !Com_FilterPath( filter, d->d_name, qfalse ) : ( len < el || Q_stricmp( d->d_name + len - el, ext ) ) ) {
			continue;
		}
		found[n++] = CopyString( d->d_name );
	}
	closedir( f );
	if ( !n ) {
		return NULL;
	}
	list = (char **)Z_Malloc( ( n + 1 ) * sizeof( *list ), TAG_LISTFILES, qtrue );
	memcpy( list, found, n * sizeof( *list ) );
	*num = n;
	return list;
}
void Sys_FreeFileList( char **list ) {
	if ( list ) {
		for ( int i = 0; list[i]; i++ ) {
			Z_Free( list[i] );
		}
		Z_Free( list );
	}
}

/* ---- events */
#define EVENTS 256
static sysEvent_t queue[EVENTS];
static unsigned head, tail;
void Sys_QueEvent( int t, sysEventType_t type, int value, int value2, int len, void *ptr ) {
	sysEvent_t *e;
	if ( head - tail >= EVENTS ) {
		return;
	}
	e = &queue[head++ % EVENTS];
	e->evTime = t ? t : Sys_Milliseconds();
	e->evType = type;
	e->evValue = value;
	e->evValue2 = value2;
	e->evPtrLength = len;
	e->evPtr = ptr;
}
sysEvent_t Sys_GetEvent( void ) {
	sysEvent_t e;
	if ( head != tail ) {
		return queue[tail++ % EVENTS];
	}
	memset( &e, 0, sizeof( e ) );
	e.evTime = Sys_Milliseconds();
	return e;
}

/* ---- network: only the loopback of net_chan.cpp */
void Sys_SendPacket( int len, const void *d, const netadr_t *to ) { }
qboolean Sys_GetPacket( netadr_t *from, msg_t *m ) { return qfalse; }
qboolean Sys_StringToAdr( const char *s, netadr_t *a ) { return qfalse; }
qboolean Sys_IsLANAddress( const netadr_t *a ) { return qtrue; }
void Sys_ShowIP( void ) { }

/* For tests, JK_STEPS (PC) or a file jk.steps on the disc:
 * "100:map demo;200:key 178;210:mouse 40 -3;300:pad 0 32 0 0": console commands, keys, mouse and
 * controllers (number, buttons, stick) by picture */
#ifdef JK_BENCH
int jk_stepFrame;
#endif
int jk_testing;     /* only then the state is printed while playing: the serial port holds everything up for 40 ms */
void JK_Steps( void ) {
#ifdef JK_BENCH
	int &frame = jk_stepFrame;          /* two for each picture: before the server and before the client */
#else
	static int frame;
#endif
	static char *next;
	static int up;
	if ( !frame++ ) {
#ifdef __DREAMCAST__
		static char text[4096];
		FILE *f = fopen( JK_BASEPATH "/jk.steps", "r" );
		if ( f ) {
			fread( text, 1, sizeof( text ) - 1, f );
			fclose( f );
			next = text;
		}
#else
		next = getenv( "JK_STEPS" );
#endif
		jk_testing = next != NULL;
	}
	if ( up ) {
		Sys_QueEvent( 0, SE_KEY, up, qfalse, 0, NULL );
		up = 0;
	}
	while ( next && *next && atoi( next ) <= frame ) {
		char cmd[256], *c = strchr( next, ':' ), *e = strchr( next, ';' );
		int a, b, x = 0, y = 0;
		if ( !c ) {
			next = NULL;
			break;
		}
		Q_strncpyz( cmd, c + 1, e ? Q_min( (int)( e - c ), (int)sizeof( cmd ) ) : (int)sizeof( cmd ) );
		next = e ? e + 1 : NULL;
		if ( sscanf( cmd, "key %d", &a ) == 1 ) {
			Sys_QueEvent( 0, SE_KEY, a, qtrue, 0, NULL );
			up = a;
			break;
		} else if ( sscanf( cmd, "pad %d %d %d %d", &a, &b, &x, &y ) >= 2 && a >= 0 && a < JK_PADS ) {
			jk_padTest[a].present = 1;
			jk_padTest[a].buttons = b;
			jk_padTest[a].x = x;
			jk_padTest[a].y = y;
		} else if ( sscanf( cmd, "mouse %d %d", &a, &b ) == 2 ) {
			Sys_QueEvent( 0, SE_MOUSE, a, b, 0, NULL );
		} else {
			Cbuf_AddText( va( "%s\n", cmd ) );
		}
	}
}

void JK_Memory( const char *what ) {
	int JK_StackFree( void ), JK_HeapLeft( void ), JK_ZoneUsed( void );
	printf( "[JK] %s: heap %i KB used (zone %i), %i KB left, stack %i KB free\n", what, JK_HeapUsed() / 1024, JK_ZoneUsed() / 1024, JK_HeapLeft() / 1024, JK_StackFree() / 1024 );
	fflush( stdout );
}

/* ---- commands of the menus (tools/jkdata/menus.py) */
static void JK_Start_f( void ) { JK_SaveForget(); Cbuf_AddText( va( "map %s\n", Cvar_VariableString( "jk_map" ) ) ); }
static void JK_Leave_f( void ) { Cbuf_AddText( "disconnect\n" ); }
static void JK_Commands( void ) {
#ifdef JK2_MODE
	Cvar_Get( "jk_map", "demo", 0 );
#else
	Cvar_Get( "jk_map", "t1_sour", 0 );
#endif
	Cvar_Get( "jk_players", "1", 0 );
	Cvar_Get( "jk_versus", "0", 0 );
	Cmd_AddCommand( "jk_start", JK_Start_f );
	Cmd_AddCommand( "jk_leave", JK_Leave_f );
}

/* ---- the loop */
#ifdef __DREAMCAST__
int JK_Game( int argc, char **argv ) {      /* main() in jk_dc.cpp gives it a larger stack */
#else
int main( int argc, char **argv ) {
#endif
	static char line[MAX_STRING_CHARS];
	int i;

	JK_Init();
	Q_strcat( line, sizeof( line ), "+set com_basegame demo +set fs_game demo" );
	for ( i = 1; i < argc; i++ ) {
		qboolean q = (qboolean)( strchr( argv[i], ' ' ) != NULL );
		Q_strcat( line, sizeof( line ), q ? " \"" : " " );
		Q_strcat( line, sizeof( line ), argv[i] );
		if ( q ) {
			Q_strcat( line, sizeof( line ), "\"" );
		}
	}
#ifdef __DREAMCAST__
	{
		/* a disc can bring its own commands: "+map demo" */
		FILE *f = fopen( JK_BASEPATH "/jk.cmd", "r" );
		int n = strlen( line );
		if ( f ) {
			line[n++] = ' ';
			n += fread( line + n, 1, sizeof( line ) - 1 - n, f );
			line[n] = 0;
			fclose( f );
			for ( i = 0; i < n; i++ ) {
				if ( line[i] < ' ' ) {
					line[i] = ' ';
				}
			}
		}
	}
#endif
	printf( "[JK] main\n" );
	Com_Init( line );
	{
		extern cvar_t *in_joystick;
		in_joystick = Cvar_Get( "in_joystick", "0", CVAR_ROM );
	}
	JK_Commands();
	JK_SaveInit();
	IN_Init( NULL );
	NET_Init();
	JK_Memory( "engine ready" );
	for ( i = 1;; i++ ) {
		IN_Frame();
		JK_SaveFrame();
		Com_Frame();
		if ( i == 1 || i == 60 || !( i % 600 ) ) {
			if ( jk_testing ) { JK_Memory( va( "frame %i", i ) ); }
		}
	}
}
