/*
 * Data from the disc. One archive, data.q2d (tools/q2data writes it), holds all files in the order
 * in which the levels need them; a file that several levels need is there several times, and the
 * next copy behind the last read is taken, so that the drive does not jump. GPL-2.0-or-later.
 */
#undef fopen           /* the real ones, see q_port.h */
#undef remove
#ifdef __DREAMCAST__
#include <kos.h>
#endif
#include <ctype.h>
#include <stdlib.h>
#include <malloc.h>
#include <fcntl.h>
#include "../../engine/quake2/qcommon/qcommon.h"
#include "q_local.h"

#define SECTOR 2048
typedef struct { unsigned hash, sector, size; } entry_t;
static entry_t *dir;
static int entries;
static unsigned at;             /* sector behind the last read */
static char gamedir[MAX_OSPATH], archive[MAX_OSPATH];
static unsigned char tail[SECTOR] __attribute__( ( aligned( 32 ) ) );
int fs_reads, fs_jumps, fs_kb, fs_ms;

/* ---- the disc */
#ifdef __DREAMCAST__
static file_t disc = FILEHND_INVALID;
static mutex_t lock = MUTEX_INITIALIZER;
static qboolean Disc_Open( const char *name ) { return ( disc = fs_open( name, O_RDONLY ) ) != FILEHND_INVALID; }
#else
static FILE *disc;
static qboolean Disc_Open( const char *name ) { return ( disc = fopen( name, "rb" ) ) != NULL; }
#endif
/* whole sectors to a place that divides by 32; from any thread */
qboolean Q_DiscRead( unsigned sector, void *to, int size )
{
	int got = 0, n;
#ifdef __DREAMCAST__
	uint64_t t = timer_ms_gettime64();
	mutex_lock( &lock );
#endif
	fs_reads++;
	fs_jumps += sector != at;
	fs_kb += size / 1024;
#ifdef __DREAMCAST__
#ifdef Q_SLOWDISC           /* make DISC=1: about as slow as a real drive */
	thd_sleep( ( sector != at ? 150 : 1 ) + size / 1024 );
#endif
	fs_seek( disc, sector * SECTOR, SEEK_SET );
	while ( got < size && ( n = fs_read( disc, (char *)to + got, size - got ) ) > 0 )
		got += n;
#else
	fseek( disc, sector * SECTOR, SEEK_SET );
	while ( got < size && ( n = fread( (char *)to + got, 1, size - got, disc ) ) > 0 )
		got += n;
#endif
	at = sector + ( size + SECTOR - 1 ) / SECTOR;
#ifdef __DREAMCAST__
	mutex_unlock( &lock );
	fs_ms += timer_ms_gettime64() - t;
#endif
	return got == size;
}

/* ---- names */
static unsigned Hash( const char *n )
{
	unsigned h = 2166136261u;
	for ( ; *n ; n++ )
		h = ( h ^ (unsigned char)( *n == '\\' ? '/' : tolower( (unsigned char)*n ) ) ) * 16777619u;
	return h;
}
/* the place of a file: its sector, or -1 */
int Q_FileAt( const char *name, int *size )
{
	unsigned h = Hash( name );
	int a = 0, b = entries, best = -1;
	while ( a < b )
	{
		int m = ( a + b ) / 2;
		if ( dir[m].hash < h )
			a = m + 1;
		else
			b = m;
	}
	for ( ; a < entries && dir[a].hash == h ; a++ )     /* they are in the order of their places */
		if ( best < 0 || ( dir[best].sector < at && dir[a].sector >= at ) )
			best = a;
	if ( best < 0 )
		return -1;
#ifndef __DREAMCAST__
	if ( getenv( "RT_FILES" ) )     /* for tools/q2data/order.py */
	{
		static FILE *log;
		if ( !log )
			log = fopen( getenv( "RT_FILES" ), "w" );
		fprintf( log, "%s\n", name );
	}
#endif
	*size = dir[best].size;
	return dir[best].sector;
}

/* ---- the interface of the original */
typedef struct { unsigned magic, pad[7]; } block_t;
#define BLOCK 0x51424c4b
static void *Block( int size )
{
	block_t *b = memalign( 32, sizeof( *b ) + ( ( size + 1 + 31 ) & ~31 ) );
	if ( !b )
		Com_Error( ERR_DROP, "no memory for a file of %d KB", size / 1024 );
	b->magic = BLOCK;
	return b + 1;
}
int FS_LoadFile( char *path, void **buffer )
{
	int size, sector = Q_FileAt( path, &size ), whole;
	byte *b;
	if ( buffer )
		*buffer = NULL;
	if ( sector < 0 )
	{	/* settings, from the memory card */
		FILE *f = strchr( path, '/' ) ? NULL : Q_fopen( path, "rb" );
		if ( !f )
			return -1;
		b = Block( 32768 );
		size = fread( b, 1, 32767, f );
		fclose( f );
		b[size] = 0;
		if ( buffer )
			*buffer = b;
		else
			FS_FreeFile( b );
		return size;
	}
	if ( !buffer )
		return size;
	b = Block( size );
	whole = size & ~( SECTOR - 1 );
	if ( ( whole && !Q_DiscRead( sector, b, whole ) ) ||
		 ( size > whole && !Q_DiscRead( sector + whole / SECTOR, tail, SECTOR ) ) )
		Com_Error( ERR_FATAL, "cannot read %s from the disc", path );
	memcpy( b + whole, tail, size - whole );
	b[size] = 0;
	*buffer = b;
	return size;
}
void FS_FreeFile( void *buffer )
{
	block_t *b = (block_t *)buffer - 1;
	if ( b->magic != BLOCK )
		Com_Error( ERR_FATAL, "FS_FreeFile: not a file" );
	b->magic = 0;
	free( b );
}
/* films and recordings are read bit by bit */
int file_from_pak;
int FS_FOpenFile( char *name, FILE **file )
{
	int size, sector = Q_FileAt( name, &size );
	*file = NULL;
	if ( sector < 0 || !( *file = fopen( archive, "rb" ) ) )
		return -1;
	fseek( *file, sector * SECTOR, SEEK_SET );
	file_from_pak = 1;
	return size;
}
void FS_FCloseFile( FILE *f ) { fclose( f ); }
void FS_Read( void *buffer, int len, FILE *f )
{
	if ( fread( buffer, 1, len, f ) != (size_t)len )
		Com_Error( ERR_DROP, "FS_Read: the file is too short" );
}
char *FS_Gamedir( void ) { return gamedir; }
char *FS_NextPath( char *prev ) { return prev ? NULL : gamedir; }
void FS_CreatePath( char *path ) { }
void FS_ExecAutoexec( void ) { }
void FS_SetGamedir( char *dir ) { }
char **FS_ListFiles( char *findname, int *numfiles, unsigned musthave, unsigned canthave ) { *numfiles = 0; return NULL; }

void FS_InitFilesystem( void )
{
	int *h;
	strcpy( gamedir, "game" );
	Com_sprintf( archive, sizeof( archive ), "%s/data.q2d", Q_BASE );
	if ( !Disc_Open( archive ) )
		Sys_Error( "There is no game data on this disc (data.q2d)." );
	at = 0;
	if ( !Q_DiscRead( 0, tail, SECTOR ) || memcmp( tail, "Q2D1", 4 ) )
		Sys_Error( "The game data on this disc is not from this converter." );
	h = (int *)tail;
	entries = h[1];
	dir = memalign( 32, ( entries * sizeof( entry_t ) + SECTOR ) & ~( SECTOR - 1 ) );
	if ( !dir || !Q_DiscRead( 1, dir, ( entries * sizeof( entry_t ) + SECTOR - 1 ) & ~( SECTOR - 1 ) ) )
		Sys_Error( "The game data cannot be read." );
	Cvar_Get( "basedir", Q_BASE, CVAR_NOSET );
	Cvar_Get( "gamedir", "", CVAR_LATCH|CVAR_SERVERINFO );
	Com_Printf( "%d files on the disc\n", entries );
}
