/* Files of the game: read from the disc, settings and saved games in memory (a_save.c on the Dreamcast). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include "files.h"
#include "a_sys.h"

static int find( char *o, int size, const char *name )
{
	char part[128], *e;
	const char *p = name;
	DIR *d;
	struct dirent *f;
	int n;

	snprintf( o, size, "%s", a_base );
#ifdef __DREAMCAST__
	snprintf( o + strlen( o ), size - strlen( o ), "%s", name );
	for ( ; *o; o++ )
		if ( *o == '\\' )
			*o = '/';
	return 1;
#endif
	/* the names come from Windows */
	while ( *p )
	{
		n = strcspn( p, "/\\" );
		snprintf( part, sizeof( part ), "%.*s", n, p );
		e = o + strlen( o );
		if ( !( d = opendir( o ) ) )
			return 0;
		while ( ( f = readdir( d ) ) && strcasecmp( f->d_name, part ) ) { }
		if ( !f )
		{
			closedir( d );
			return 0;
		}
		snprintf( e, size - ( e - o ), "%s%s", f->d_name, p[n] ? "/" : "" );
		closedir( d );
		p += n;
		p += strspn( p, "/\\" );
	}
	return 1;
}
#ifdef __DREAMCAST__
/* The engine reads a few bytes at a time and jumps about, the drive wants long pieces: all files
 * share some blocks in memory. */
#include <kos/fs.h>
#define BLOCK 16384
#define BLOCKS 4
static uint8_t blocks[BLOCKS][BLOCK] __attribute__( ( aligned( 32 ) ) );
static struct { int file, number, used; } held[BLOCKS];
typedef struct { file_t f; int id, at, size; } disc_t;
static ssize_t discRead( void *c, char *o, size_t want )
{
	static int clock;
	disc_t *d = c;
	int done = 0, n, i, k, b;
	if ( (int)want > d->size - d->at )
		want = d->size - d->at;
	while ( done < (int)want )
	{
		b = d->at / BLOCK;
		for ( i = k = 0; i < BLOCKS && !( held[i].file == d->id && held[i].number == b ); i++ )
			if ( held[i].used < held[k].used )
				k = i;
		if ( i == BLOCKS )
		{
			i = k;
			held[i].file = 0;
			fs_seek( d->f, b * BLOCK, SEEK_SET );
			for ( n = 0; n < BLOCK && b * BLOCK + n < d->size; n += k )
				if ( ( k = fs_read( d->f, blocks[i] + n, BLOCK - n ) ) <= 0 )
					A_Fatal( "The disc cannot be read" );
			held[i].file = d->id;
			held[i].number = b;
		}
		held[i].used = ++clock;
		n = BLOCK - d->at % BLOCK;
		n = n > (int)want - done ? (int)want - done : n;
		memcpy( o + done, blocks[i] + d->at % BLOCK, n );
		done += n;
		d->at += n;
	}
	return done;
}
static int discSeek( void *c, off_t *to, int from )
{
	disc_t *d = c;
	int at = (int)*to + ( from == SEEK_CUR ? d->at : from == SEEK_END ? d->size : 0 );
	if ( at < 0 || at > d->size )
		return -1;
	*to = d->at = at;
	return 0;
}
static int discClose( void *c )
{
	disc_t *d = c;
	fs_close( d->f );
	free( d );
	return 0;
}
static FILE *discOpen( const char *path )
{
	static int ids;
	cookie_io_functions_t io = { discRead, NULL, discSeek, discClose };
	file_t f = fs_open( path, O_RDONLY );
	disc_t *d;
	if ( f == FILEHND_INVALID )
		return NULL;
	d = malloc( sizeof( *d ) );
	d->f = f;
	d->id = ++ids;
	d->at = 0;
	d->size = fs_total( f );
	return fopencookie( d, "rb", io );
}
#define fopen( path, mode ) discOpen( path )
#endif
FILE *A_SaveOpen( const char *name, int write );
FILE *OpenGameFile( const char *name, int mode, int type )
{
	char path[256];
	FILE *f;
	if ( type == FILETYPE_CONFIG || mode != FILEMODE_READONLY )
		return A_SaveOpen( name, mode != FILEMODE_READONLY );
	f = find( path, sizeof( path ), name ) ? fopen( path, "rb" ) : NULL;
	if ( !f )
		printf( "[AVP] not there: %s (%p)\n", name, __builtin_return_address( 0 ) );
	return f;
}
int CloseGameFile( FILE *f ) { return fclose( f ); }
int GetGameFileAttributes( const char *name, int type )
{
	char path[256];
	FILE *f = type != FILETYPE_CONFIG && find( path, sizeof( path ), name ) ? fopen( path, "rb" ) : NULL;
	if ( !f )
		return 0;
	fclose( f );
	return FILEATTR_READABLE;
}
int DeleteGameFile( const char *name ) { return 0; }
int CreateGameDirectory( const char *name ) { return 0; }
/* only asked for the profiles of the players; there is one, "player.prf", and it goes before the empty one of now */
static int listed;
void *OpenGameDirectory( const char *name, const char *pattern, int type )
{
	FILE *f = A_SaveOpen( "User_Profiles/player.prf", 0 );
	if ( !f )
		return NULL;
	fclose( f );
	listed = 0;
	return &listed;
}
GameDirectoryFile *ScanGameDirectory( void *d )
{
	static GameDirectoryFile one = { "player.prf", FILEATTR_READABLE, 0x7fffffff };
	return listed++ ? NULL : &one;
}
int CloseGameDirectory( void *d ) { return 0; }
int SetGameDirectories( const char *l, const char *g ) { return 0; }
void InitGameDirectories( char *a, char *d ) { }
char *I_GetUserDir( void ) { return ""; }
