/* Files of the game: read from the disc, settings and saved games in memory (a_save.c on the Dreamcast). */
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
FILE *A_SaveOpen( const char *name, int write );
FILE *OpenGameFile( const char *name, int mode, int type )
{
	char path[256];
	FILE *f;
	if ( type == FILETYPE_CONFIG || mode != FILEMODE_READONLY )
		return A_SaveOpen( name, mode != FILEMODE_READONLY );
	f = find( path, sizeof( path ), name ) ? fopen( path, "rb" ) : NULL;
	if ( !f )
		printf( "[AVP] not there: %s\n", name );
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
void *OpenGameDirectory( const char *name, const char *pattern, int type ) { return NULL; }
GameDirectoryFile *ScanGameDirectory( void *d ) { return NULL; }
int CloseGameDirectory( void *d ) { return 0; }
int SetGameDirectories( const char *l, const char *g ) { return 0; }
void InitGameDirectories( char *a, char *d ) { }
char *I_GetUserDir( void ) { return ""; }
