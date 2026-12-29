/*
 * Wolfenstein: Enemy Territory for the Dreamcast - system layer (KallistiOS and
 * 32-bit Linux). The three game modules are linked into the program.
 * GPL-3.0-or-later, like the engine.
 */
#include "../../engine/et/game/q_shared.h"
#include "../../engine/et/qcommon/qcommon.h"
#include "../../engine/et/qcommon/split.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "et_local.h"

/* the entry points, renamed by the Makefile (objcopy) */
#define MODULE( m ) \
	extern int m##_vmMain( int, int, int, int, int, int, int, int, int, int, int, int, int ); \
	extern void m##_dllEntry( int ( *syscallptr )( int, ... ) );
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
void *RT_LoadModule( const char *name, void **entry, int ( *syscalls )( int, ... ) ) {
#define TRY( m, n, o ) if ( !strcmp( name, #m ) ) { \
		fresh( n, RT_edge##n##_data + 8, RT_edge##o##_data, RT_edge##n##_bss + 8, RT_edge##o##_bss ); \
		m##_dllEntry( syscalls ); *entry = (void *)m##_vmMain; return (void *)m##_vmMain; }
	TRY( qagame, 0, 1 )
	TRY( cgame, 1, 2 )
	TRY( ui, 2, 3 )
	return NULL;
}
void Sys_UnloadDll( void *h ) { }
char *Sys_GetDLLName( const char *name ) { return (char *)name; }
void *Sys_LoadDll( const char *name, char *path, int ( **entry )( int, ... ), int ( *syscalls )( int, ... ) ) {
	*path = 0;
	return RT_LoadModule( name, (void **)entry, syscalls );
}

#define MAX_EVENTS 256
static sysEvent_t events[MAX_EVENTS];
static unsigned eventHead, eventTail;
void Com_QueueEvent( int time, sysEventType_t type, int value, int value2, int length, void *ptr ) {
	sysEvent_t *e = &events[eventHead % MAX_EVENTS];
	if ( eventHead - eventTail >= MAX_EVENTS ) {
		if ( e->evPtr ) {
			Z_Free( e->evPtr );
		}
		eventTail++;
	}
	eventHead++;
	e->evTime = time ? time : Sys_Milliseconds();
	e->evType = type;
	e->evValue = value;
	e->evValue2 = value2;
	e->evPtrLength = length;
	e->evPtr = ptr;
}
sysEvent_t Sys_GetEvent( void ) {
	sysEvent_t none;
	if ( eventHead == eventTail ) {
		static int polled;
		if ( polled != com_frameTime ) {
			polled = com_frameTime;
			IN_Frame();
		}
	}
	if ( eventHead != eventTail ) {
		return events[eventTail++ % MAX_EVENTS];
	}
	memset( &none, 0, sizeof( none ) );
	none.evTime = Sys_Milliseconds();
	return none;
}

int Sys_Milliseconds( void ) {
	static long base;
	struct timeval tv;
	gettimeofday( &tv, NULL );
	if ( !base ) {
		base = tv.tv_sec;
	}
	return ( tv.tv_sec - base ) * 1000 + tv.tv_usec / 1000;
}
static void Sys_Sleep( int ms ) {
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

char *Sys_GetCurrentUser( void ) { return "player"; }
char *Sys_GetClipboardData( void ) { return NULL; }
qboolean Sys_LowPhysicalMemory( void ) { return qtrue; }
int Sys_GetHighQualityCPU( void ) { return 0; }
unsigned int Sys_ProcessorCount( void ) { return 1; }
int Sys_GetProcessorId( void ) { return CPUID_GENERIC; }
float Sys_GetCPUSpeed( void ) { return 200; }
qboolean Sys_IsNumLockDown( void ) { return qfalse; }
qboolean Sys_CheckCD( void ) { return qtrue; }
void Sys_ShowConsole( int level, qboolean quit ) { }
void Sys_DisplaySystemConsole( qboolean show ) { }
void Sys_SetErrorText( const char *text ) { }
void Sys_BeginProfiling( void ) { }
void Sys_EndProfiling( void ) { }
void Sys_Chmod( char *file, int mode ) { }
void Sys_StartProcess( char *c, qboolean e ) { }
void Sys_OpenURL( const char *u, qboolean e ) { }
void *Sys_InitializeCriticalSection( void ) { return (void *)1; }
void Sys_EnterCriticalSection( void *p ) { }
void Sys_LeaveCriticalSection( void *p ) { }
void Sys_BeginStreamedFile( fileHandle_t f, int ahead ) { }
void Sys_EndStreamedFile( fileHandle_t f ) { }
int Sys_StreamedRead( void *b, int size, int n, fileHandle_t f ) { return FS_Read( b, size * n, f ); }
void Sys_StreamSeek( fileHandle_t f, int offset, int origin ) { FS_Seek( f, offset, origin ); }
void Sys_SnapVector( float *v ) { v[0] = rint( v[0] ); v[1] = rint( v[1] ); v[2] = rint( v[2] ); }

/* files */
static char installPath[MAX_OSPATH] = RT_BASEPATH;
char *Sys_DefaultInstallPath( void ) { return installPath; }
char *Sys_DefaultHomePath( void ) { return RT_HOMEPATH; }
char *Sys_DefaultBasePath( void ) { return installPath; }
char *Sys_DefaultCDPath( void ) { return ""; }
char *Sys_Cwd( void ) { return installPath; }
FILE *Sys_FOpen( const char *path, const char *mode ) {
	struct stat st;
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
void Sys_Mkdir( const char *path ) { if ( strncmp( path, "/ram", 4 ) ) { mkdir( path, 0750 ); } }

#define MAX_FOUND_FILES 512
char **Sys_ListFiles( const char *dir, const char *ext, char *filter, int *num, qboolean wantsubs ) {
	static char *found[MAX_FOUND_FILES];
	struct dirent *d;
	struct stat st;
	char path[MAX_OSPATH], **list;
	int n = 0, i, el;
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
void NET_Restart( void ) { }
void NET_Config( qboolean e ) { }
void NET_Sleep( int msec ) { Sys_Sleep( msec > 5 ? 5 : msec ); }
void Sys_SendPacket( int len, const void *d, netadr_t to ) { }
qboolean Sys_StringToAdr( const char *s, netadr_t *a ) { return qfalse; }
qboolean Sys_IsLANAddress( netadr_t a ) { return qtrue; }
void Sys_ShowIP( void ) { }

/* For tests, RT_STEPS (PC) or a file et.steps on the disc:
 * "100:hunksmalllog;200:key 178;210:mouse 40 -3": console commands, keys and mouse by picture */
int rtPictures;                 // shown so far
void RT_Steps( void ) {
	static int begun;
	int frame = rtPictures;
	static char *next;
	static int up;
	static rtPad_t pads[MAX_SPLIT];         // instead of real ones
	int i;
	if ( !begun++ ) {
#ifdef __DREAMCAST__
		static char text[4096];
		FILE *f = fopen( RT_BASEPATH "/et.steps", "r" );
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
		Q_strncpyz( cmd, c + 1, e ? ( e - c < (int)sizeof( cmd ) ? (int)( e - c ) : (int)sizeof( cmd ) ) : (int)sizeof( cmd ) );
		next = e ? e + 1 : NULL;
		if ( sscanf( cmd, "key %d", &a ) == 1 ) {
			Com_QueueEvent( 0, SE_KEY, a, qtrue, 0, NULL );
			up = a;
			break;
		} else if ( sscanf( cmd, "down %d", &a ) == 1 ) {
			Com_QueueEvent( 0, SE_KEY, a, qtrue, 0, NULL );
		} else if ( !strncmp( cmd, "pad ", 4 ) ) {          // socket, RT_BTN_*, stick x and y in percent: held until the next one
			int x = 0, y = 0;
			if ( sscanf( cmd, "pad %d %d %d %d", &a, &b, &x, &y ) >= 2 && a >= 0 && a < MAX_SPLIT ) {
				pads[a].connected = b >= 0;             // -1: pulled out
				pads[a].buttons = b;
				pads[a].x = x / 100.0f;
				pads[a].y = y / 100.0f;
			}
		} else if ( sscanf( cmd, "mouse %d %d", &a, &b ) == 2 ) {
			Com_QueueEvent( 0, SE_MOUSE, a, b, 0, NULL );
		} else {
			Cbuf_AddText( va( "%s\n", cmd ) );
		}
	}
	for ( i = 0; i < MAX_SPLIT; i++ ) {
		if ( pads[i].connected ) {
			rtPads[i] = pads[i];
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
		void RT_DiscUse( void );
		RT_SoundLog();
		printf( "[RT] %i KB left outside of the hunk\n", RT_HeapLeft() / 1024 );
		RT_DiscUse();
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
		FILE *f = fopen( RT_BASEPATH "/et.cmd", "r" );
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
		Com_Frame();
		if ( i == 1 || i == 60 || !( i % 600 ) ) {
			RT_Memory( va( "frame %i", i ) );
		}
	}
}
