/*
 * Return to Castle Wolfenstein for the Dreamcast - system layer (KallistiOS and
 * 32-bit Linux). The three game modules are linked into the program.
 * GPL-3.0-or-later, like the engine.
 */
#include "../../engine/rtcw/qcommon/q_shared.h"
#include "../../engine/rtcw/qcommon/qcommon.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "rt_local.h"
#include "rt_save.h"

/* the entry points, renamed by the Makefile (objcopy) */
#define MODULE( m ) \
	extern intptr_t m##_vmMain( intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t ); \
	extern void m##_dllEntry( intptr_t ( *syscallptr )( intptr_t, ... ) );
MODULE( qagame )
MODULE( cgame )
MODULE( ui )

/* The modules count on being loaded anew for every level: all their variables have to be as at the
 * start of the program. Else pointers into the memory of the level before survive. */
extern int RT_edge0_data[], RT_edge1_data[], RT_edge2_data[], RT_edge3_data[];
extern int RT_edge0_bss[], RT_edge1_bss[], RT_edge2_bss[], RT_edge3_bss[];
static void fresh( int n, int *data, int *dataEnd, int *bss, int *bssEnd ) {
	static struct { void *packed; int size; } start[3];
	int size = (char *)dataEnd - (char *)data, room = (char *)bssEnd - (char *)bss;
	if ( size < 0 || room < 0 || size > 1 << 20 ) {
		Sys_Error( "RT_LoadModule: the modules are linked in the wrong order" );
	}
	if ( !start[n].packed ) {
		start[n].packed = RT_Pack( data, size, &start[n].size );
		if ( !start[n].packed ) {
			Sys_Error( "RT_LoadModule: no memory" );
		}
		printf( "[RT] module %d: %d KB, %d KB with values, %d KB of them kept\n", n, room / 1024, size / 1024, start[n].size / 1024 );
		return;
	}
	memset( bss, 0, room );
	if ( !RT_Unpack( start[n].packed, start[n].size, data, size ) ) {
		Sys_Error( "RT_LoadModule: no memory" );
	}
}
void *RT_LoadModule( const char *name, void **entry, intptr_t ( *syscalls )( intptr_t, ... ) ) {
#define TRY( m, n, o ) if ( !strcmp( name, #m ) ) { \
		fresh( n, RT_edge##n##_data + 8, RT_edge##o##_data, RT_edge##n##_bss + 8, RT_edge##o##_bss ); \
		m##_dllEntry( syscalls ); *entry = (void *)m##_vmMain; return (void *)m##_vmMain; }
	TRY( qagame, 0, 1 )
	TRY( cgame, 1, 2 )
	TRY( ui, 2, 3 )
	return NULL;
}
void Sys_UnloadDll( void *h ) { }
void *Sys_LoadGameDll( const char *n, vmMainProc *e, intptr_t ( *s )( intptr_t, ... ) ) { return NULL; }
qboolean Sys_DllExtension( const char *name ) { return qfalse; }
char *Sys_GetDLLName( const char *name ) { return (char *)name; }

#ifndef __DREAMCAST__
int rt_fast;            /* RT_FAST=33: every picture takes 33 ms, however long the PC needs */
static int fastClock( void ) {
	static int calls;
	return rt_fast + ( ++calls >> 4 );      /* somebody may wait for the clock */
}
void RT_FastTick( void ) {
	const char *n = getenv( "RT_FAST" );
	rt_fast += n ? atoi( n ) : 0;
}
#endif
int Sys_Milliseconds( void ) {
	static long base;
	struct timeval tv;
#ifndef __DREAMCAST__
	if ( rt_fast ) {
		return fastClock();
	}
#endif
	gettimeofday( &tv, NULL );
	if ( !base ) {
		base = tv.tv_sec;
	}
	return ( tv.tv_sec - base ) * 1000 + tv.tv_usec / 1000;
}
void Sys_Sleep( int ms ) {
#ifndef __DREAMCAST__
	if ( rt_fast ) {
		rt_fast += ms > 0 ? ms : 0;
		return;
	}
#endif
	if ( ms > 0 ) {
		usleep( ms * 1000 );
	}
}

void Sys_Print( const char *msg ) {
	fputs( msg, stdout );
	fflush( stdout );
}
void Sys_Error( const char *fmt, ... ) {
	va_list ap;
	printf( "[RT] FATAL: " );
	va_start( ap, fmt );
	vprintf( fmt, ap );
	va_end( ap );
	printf( "\n" );
	fflush( stdout );
	RT_Fatal();
}
void Sys_Quit( void ) {
	printf( "[RT] quit\n" );
	fflush( stdout );
	exit( 0 );
}
void Sys_Init( void ) {
	Cvar_Set( "arch", "dreamcast" );
	Cvar_Set( "username", "player" );
}

qboolean Sys_RandomBytes( byte *s, int len ) { return qfalse; }
char *Sys_GetCurrentUser( void ) { return "player"; }
char *Sys_GetClipboardData( void ) { return NULL; }
char *Sys_ConsoleInput( void ) { return NULL; }
qboolean Sys_LowPhysicalMemory( void ) { return qtrue; }
int Sys_GetHighQualityCPU( void ) { return 0; }
cpuFeatures_t Sys_GetProcessorFeatures( void ) { return 0; }
void Sys_SetEnv( const char *n, const char *v ) { }
void Sys_GLimpSafeInit( void ) { }
void Sys_GLimpInit( void ) { }
dialogResult_t Sys_Dialog( dialogType_t t, const char *m, const char *title ) { Com_Printf( "%s: %s\n", title, m ); return DR_OK; }
void Sys_RemovePIDFile( const char *g ) { }
void Sys_InitPIDFile( const char *g ) { }
void Sys_StartProcess( char *c, qboolean e ) { }
void Sys_OpenURL( char *u, qboolean e ) { }

/* files */
static char installPath[MAX_OSPATH] = RT_BASEPATH;
char *Sys_DefaultInstallPath( void ) { return installPath; }
char *Sys_DefaultHomePath( void ) { return RT_HOMEPATH; }
char *Sys_DefaultAppPath( void ) { return installPath; }
char *Sys_SteamPath( void ) { return ""; }
char *Sys_GogPath( void ) { return ""; }
char *Sys_Cwd( void ) { return installPath; }
const char *Sys_Basename( char *path ) { char *s = strrchr( path, '/' ); return s ? s + 1 : path; }
const char *Sys_Dirname( char *path ) { return "."; }
FILE *Sys_FOpen( const char *path, const char *mode ) {
	struct stat st;
	FILE *saved;
	if ( RT_SaveOpen( path, mode, &saved ) ) {
		return saved;
	}
#ifdef __DREAMCAST__
	/* the RAM disk has no folders */
	static char flat[MAX_OSPATH];
	if ( !strncmp( path, "/ram/", 5 ) ) {
		char *c;
		Q_strncpyz( flat, path, sizeof( flat ) );
		for ( c = flat + 5; *c; c++ ) {
			if ( *c == '/' ) {
				*c = '_';
			}
		}
		return fopen( flat, mode );
	}
#endif
	if ( mode[0] == 'r' && ( stat( path, &st ) || S_ISDIR( st.st_mode ) ) ) {
		return NULL;
	}
	return fopen( path, mode );
}
FILE *Sys_Mkfifo( const char *p ) { return NULL; }
qboolean Sys_Mkdir( const char *path ) { return !strncmp( path, "/ram", 4 ) || mkdir( path, 0750 ) == 0 || errno == EEXIST; }

#define MAX_FOUND_FILES 512
char **Sys_ListFiles( const char *dir, const char *ext, char *filter, int *num, qboolean wantsubs ) {
	static char *found[MAX_FOUND_FILES];
	struct dirent *d;
	struct stat st;
	char path[MAX_OSPATH], **list;
	int n = 0, i, el;
	const char *names[64];
	DIR *f;
	*num = 0;
	if ( ext && ( i = RT_SaveList( dir, ext, names, 64 ) ) >= 0 ) {
		if ( !i ) {
			return NULL;
		}
		list = Z_Malloc( ( i + 1 ) * sizeof( *list ) );
		for ( n = 0; n < i; n++ ) {
			list[n] = CopyString( names[n] );
		}
		list[n] = NULL;
		*num = n;
		return list;
	}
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
	list = Z_Malloc( ( n + 1 ) * sizeof( *list ) );
	for ( i = 0; i < n; i++ ) {
		list[i] = found[i];
	}
	*num = n;
	return list;
}
void Sys_FreeFileList( char **list ) {
	int i;
	if ( !list ) {
		return;
	}
	for ( i = 0; list[i]; i++ ) {
		Z_Free( list[i] );
	}
	Z_Free( list );
}

/* network: only the loopback of net_chan.c */
void NET_Init( void ) { }
void NET_Shutdown( void ) { }
void NET_Restart_f( void ) { }
void NET_Config( qboolean e ) { }
void NET_JoinMulticast6( void ) { }
void NET_LeaveMulticast6( void ) { }
void NET_Sleep( int msec ) { Sys_Sleep( msec > 5 ? 5 : msec ); }
qboolean NET_CompareBaseAdrMask( netadr_t a, netadr_t b, int mask ) { return a.type == b.type && a.type == NA_LOOPBACK; }
qboolean NET_CompareBaseAdr( netadr_t a, netadr_t b ) { return NET_CompareBaseAdrMask( a, b, -1 ); }
qboolean NET_CompareAdr( netadr_t a, netadr_t b ) { return NET_CompareBaseAdrMask( a, b, -1 ); }
qboolean NET_IsLocalAddress( netadr_t a ) { return a.type == NA_LOOPBACK; }
const char *NET_AdrToString( netadr_t a ) { return a.type == NA_LOOPBACK ? "loopback" : a.type == NA_BOT ? "bot" : "none"; }
const char *NET_AdrToStringwPort( netadr_t a ) { return NET_AdrToString( a ); }
void Sys_SendPacket( int len, const void *d, netadr_t to ) { }
qboolean Sys_StringToAdr( const char *s, netadr_t *a, netadrtype_t f ) { return qfalse; }
qboolean Sys_IsLANAddress( netadr_t a ) { return qtrue; }
void Sys_ShowIP( void ) { }

/* For tests, RT_STEPS (PC) or a file rtcw.steps on the disc:
 * "100:hunksmalllog;200:key 178;210:mouse 40 -3": console commands, keys and mouse by picture */
void RT_Steps( void ) {
	static int frame;
	static char *next;
	static int up;
	if ( !frame++ ) {
#ifdef __DREAMCAST__
		static char text[4096];
		FILE *f = fopen( RT_BASEPATH "/rtcw.steps", "r" );
		if ( f ) {
			fread( text, 1, sizeof( text ) - 1, f );
			fclose( f );
			next = text;
		}
#else
		next = getenv( "RT_STEPS" );
#endif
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
		} else if ( sscanf( cmd, "pad %d", &a ) == 1 ) {    // PAD_*, held until the next pad
			extern int rt_padTest;
			rt_padTest = a;
		} else if ( !strncmp( cmd, "auto", 4 ) ) {          // auto X Y X Y ...: rt_auto.c
			RT_AutoStart( cmd + 4 );
		} else if ( !strncmp( cmd, "tour", 4 ) ) {          // the rest is the tour
			RT_TourStart( strchr( c, '\n' ) );
			next = NULL;
		} else if ( sscanf( cmd, "mouse %d %d", &a, &b ) == 2 ) {
			Com_QueueEvent( 0, SE_MOUSE, a, b, 0, NULL );
		} else {
			Cbuf_AddText( va( "%s\n", cmd ) );
		}
	}
}

/* the loop */
void RT_Memory( const char *what ) {
	int RT_StackFree( void );
	printf( "[RT] %s: hunk %i KB free, heap %i KB used, stack %i KB free\n", what, Hunk_MemoryRemaining() / 1024, RT_HeapUsed() / 1024, RT_StackFree() / 1024 );
#ifdef __DREAMCAST__
	{
		void RT_SoundLog( void );
		int RT_HeapLeft( void );
		RT_SoundLog();
		printf( "[RT] %i KB left outside of the hunk\n", RT_HeapLeft() / 1024 );
	}
#endif
	fflush( stdout );
}

#ifdef __DREAMCAST__
int RT_Game( int argc, char **argv ) {      /* main() in rt_dc.c gives it a larger stack */
#else
int main( int argc, char **argv ) {
#endif
	static char line[MAX_STRING_CHARS];
	int i;

	RT_Init();
	RT_SaveInit();
	Q_strcat( line, sizeof( line ), RT_COMMANDLINE );
	for ( i = 1; i < argc; i++ ) {
		qboolean q = strchr( argv[i], ' ' ) != NULL;
		Q_strcat( line, sizeof( line ), q ? " \"" : " " );
		Q_strcat( line, sizeof( line ), argv[i] );
		if ( q ) {
			Q_strcat( line, sizeof( line ), "\"" );
		}
	}
#ifdef __DREAMCAST__
	{
		/* a disc can bring its own commands: "+spdevmap escape1" */
		FILE *f = fopen( RT_BASEPATH "/rtcw.cmd", "r" );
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
	printf( "[RT] main\n" );
	Com_Init( line );
	NET_Init();
	RT_Memory( "engine ready" );
	for ( i = 1;; i++ ) {
		const char *text;
		Com_Frame();
		RT_SaveIdle();
		if ( ( text = RT_SaveMessage() ) ) {
			Com_Printf( "%s\n", text );
		}
		if ( i == 1 || i == 60 || !( i % 600 ) ) {
			RT_Memory( va( "frame %i", i ) );
		}
	}
}
