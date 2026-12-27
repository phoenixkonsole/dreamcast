/*
 * Saved games. The original keeps a folder of files for each, half a megabyte and more. Here they are
 * packed while they are written and stay packed in memory. A finished game (save/save0 ...) goes to
 * the memory card as one file. The settings (config.cfg) go there, too.
 * On the PC a folder takes the place of the card: RT_SAVES=folder. GPL-3.0-or-later.
 */
#define _GNU_SOURCE
#undef fopen           /* the real ones, see q_port.h */
#undef remove
#ifdef __DREAMCAST__
#include <kos.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#endif
#include <ctype.h>
#include <malloc.h>
#include "q_pack.h"
#include "../../engine/quake2/qcommon/qcommon.h"
#include "q_local.h"

#define FILES 160
#ifdef KINGPIN
#define CARDNAME "KINGP"
#define TITLE "Kingpin"
#else
#define CARDNAME "QUAK2"
#define TITLE "Quake II"
#endif
typedef struct { byte *data; int size, raw, users; } packed_t;     /* copies share it */
typedef struct { char name[48]; packed_t *p; } file_t_;
static file_t_ files[FILES];
static int changed[16];         /* slot + 1: has to go to the card; 15: settings */
static char message[96];

static void Drop( file_t_ *f )
{
	if ( f->p && !--f->p->users )
	{
		free( f->p->data );
		free( f->p );
	}
	memset( f, 0, sizeof( *f ) );
}
static file_t_ *Find( const char *name )
{
	int i;
	for ( i = 0 ; i < FILES ; i++ )
		if ( files[i].p && !Q_stricmp( files[i].name, (char *)name ) )
			return &files[i];
	return NULL;
}
static file_t_ *Place( const char *name )
{
	file_t_ *f = Find( name );
	int i;
	if ( f )
	{
		Drop( f );
		return f;
	}
	for ( i = 0 ; i < FILES ; i++ )
		if ( !files[i].p )
			return &files[i];
	return NULL;
}
static qboolean Store( const char *name, byte *data, int size, int raw )
{
	file_t_ *f = Place( name );
	packed_t *p = f ? malloc( sizeof( *p ) ) : NULL;
	if ( !p )
	{
		free( data );
		return false;
	}
	p->data = data;
	p->size = size;
	p->raw = raw;
	p->users = 1;
	strncpy( f->name, name, sizeof( f->name ) - 1 );
	f->p = p;
	if ( !strcmp( name, "config.cfg" ) )
		changed[15] = 1;
	return true;
}

/* ---- as files of the C library */
typedef struct { char name[48]; pack_t *w; unpack_t u; packed_t *p; int raw, at; } stream_t;
static ssize_t Stream_Write( void *c, const char *d, size_t n )
{
	stream_t *s = c;
	packWrite( s->w, (const uint8_t *)d, n );
	s->raw += n;
	return s->w->failed ? 0 : (ssize_t)n;
}
static ssize_t Stream_Read( void *c, char *d, size_t n )
{
	stream_t *s = c;
	if ( n > (size_t)( s->p->raw - s->at ) )
		n = s->p->raw - s->at;
	unpackRead( &s->u, (uint8_t *)d, n );
	s->at += n;
	return n;
}
static int Stream_Close( void *c )
{
	stream_t *s = c;
	int ok = 1;
	if ( s->w )
	{
		packEnd( s->w );
		if ( s->w->failed )
		{
			free( s->w->out );
			ok = 0;
		}
		else
			ok = Store( s->name, realloc( s->w->out, s->w->size ), s->w->size, s->raw );
		free( s->w );
	}
	free( s );
	return ok ? 0 : -1;
}
FILE *Q_fopen( const char *path, const char *mode )
{
	static cookie_io_functions_t reads = { .read = Stream_Read, .close = Stream_Close };
	static cookie_io_functions_t writes = { .write = Stream_Write, .close = Stream_Close };
	const char *name = !strncmp( path, "game/", 5 ) ? path + 5 : path;
	file_t_ *f = Find( name );
	stream_t *s;
	FILE *out;
	if ( ( mode[0] == 'r' && ( !f || strchr( mode, '+' ) ) ) || strlen( name ) >= sizeof( s->name ) || !( s = calloc( 1, sizeof( *s ) ) ) )
		return NULL;
	strcpy( s->name, name );
	if ( mode[0] == 'r' )
	{
		s->p = f->p;
		unpackStart( &s->u, f->p->data, f->p->size );
	}
	else if ( !( s->w = packStart() ) )
	{
		free( s );
		return NULL;
	}
	out = fopencookie( s, mode[0] == 'r' ? "rb" : "wb", mode[0] == 'r' ? reads : writes );
	if ( !out )
		Stream_Close( s );
	return out;
}
int Q_remove( const char *path )
{
	file_t_ *f = Find( !strncmp( path, "game/", 5 ) ? path + 5 : path );
	if ( f )
		Drop( f );
	return f ? 0 : -1;
}
/* the search of the original, only for save/... */
static char findPart[48], findEnd[8], findPath[64];
static int findAt;
char *Sys_FindNext( unsigned a, unsigned b )
{
	while ( findAt < FILES )
	{
		file_t_ *f = &files[findAt++];
		int n = strlen( f->name ), e = strlen( findEnd );
		if ( f->p && !strncmp( f->name, findPart, strlen( findPart ) ) && n > e && !strcmp( f->name + n - e, findEnd ) )
		{
			Com_sprintf( findPath, sizeof( findPath ), "game/%s", f->name );
			return findPath;
		}
	}
	return NULL;
}
char *Sys_FindFirst( char *path, unsigned a, unsigned b )
{
	char *star = strchr( path, '*' );
	if ( strncmp( path, "game/", 5 ) || !star )
		return NULL;
	Com_sprintf( findPart, sizeof( findPart ), "%.*s", (int)( star - path - 5 ), path + 5 );
	Com_sprintf( findEnd, sizeof( findEnd ), "%s", star + 1 );
	findAt = 0;
	return Sys_FindNext( a, b );
}
void Sys_FindClose( void ) { }

/* ---- in place of sv_ccmds.c: nothing is unpacked for a copy */
static int Slot( const char *name ) { return !strncmp( name, "save", 4 ) && isdigit( (byte)name[4] ) ? atoi( name + 4 ) : -1; }
void SV_WipeSavegame( char *name )
{
	char part[32];
	int i;
	Com_sprintf( part, sizeof( part ), "save/%s/", name );
	for ( i = 0 ; i < FILES ; i++ )
		if ( files[i].p && !strncmp( files[i].name, part, strlen( part ) ) )
			Drop( &files[i] );
}
void SV_CopySaveGame( char *from, char *to )
{
	char part[32], name[64];
	int i, k, n = Slot( to );
	SV_WipeSavegame( to );
	Com_sprintf( part, sizeof( part ), "save/%s/", from );
	for ( i = 0 ; i < FILES ; i++ )
	{
		if ( !files[i].p || strncmp( files[i].name, part, strlen( part ) ) )
			continue;
		Com_sprintf( name, sizeof( name ), "save/%s/%s", to, files[i].name + strlen( part ) );
		for ( k = 0 ; k < FILES && files[k].p ; k++ ) { }
		if ( k == FILES )
		{
			Com_Printf( "too many saved games\n" );
			return;
		}
		strncpy( files[k].name, name, sizeof( files[k].name ) - 1 );
		files[k].p = files[i].p;
		files[k].p->users++;
	}
	if ( n >= 0 && n < 15 )
		changed[n] = 1;
}

/* ---- one file for the card: head, then for each file its name, two sizes, its data */
#define MAGIC 0x31533251        /* "Q2S1" */
static uint32_t Sum( const byte *d, int n )
{
	uint32_t s = 2166136261u;
	while ( n-- )
		s = ( s ^ *d++ ) * 16777619u;
	return s;
}
static byte *Join( int slot, int *size )
{
	char part[32];
	int i, n = 16;
	byte *o, *p;
	if ( slot == 15 )
		strcpy( part, "config.cfg" );
	else
		Com_sprintf( part, sizeof( part ), "save/save%d/", slot );
	for ( i = 0 ; i < FILES ; i++ )
		if ( files[i].p && !strncmp( files[i].name, part, strlen( part ) ) )
			n += 56 + ( ( files[i].p->size + 3 ) & ~3 );
	if ( n == 16 || !( o = calloc( 1, n ) ) )
		return NULL;
	for ( i = 0, p = o + 16 ; i < FILES ; i++ )
		if ( files[i].p && !strncmp( files[i].name, part, strlen( part ) ) )
		{
#ifndef __DREAMCAST__
			if ( getenv( "RT_SAVESIZES" ) )
				printf( "[Q2]   %s: %d of %d\n", files[i].name, files[i].p->size, files[i].p->raw );
#endif
			memcpy( p, files[i].name, 48 );
			memcpy( p + 48, &files[i].p->size, 4 );
			memcpy( p + 52, &files[i].p->raw, 4 );
			memcpy( p + 56, files[i].p->data, files[i].p->size );
			p += 56 + ( ( files[i].p->size + 3 ) & ~3 );
		}
	( (uint32_t *)o )[0] = MAGIC;
	( (uint32_t *)o )[1] = n;
	( (uint32_t *)o )[2] = Sum( o + 16, n - 16 );
	( (uint32_t *)o )[3] = slot;
	*size = n;
	return o;
}
static qboolean Split( const byte *d, int size )
{
	uint32_t h[4];
	int at;
	if ( size < 16 )
		return false;
	memcpy( h, d, 16 );
	if ( h[0] != MAGIC || h[1] < 16 || h[1] > (uint32_t)size || Sum( d + 16, h[1] - 16 ) != h[2] )
		return false;
	for ( at = 16 ; at + 56 <= (int)h[1] ; )
	{
		char name[49] = "";
		int n, raw;
		byte *copy;
		memcpy( name, d + at, 48 );
		memcpy( &n, d + at + 48, 4 );
		memcpy( &raw, d + at + 52, 4 );
		if ( n < 0 || n > (int)h[1] - at - 56 || !( copy = malloc( n + 1 ) ) )
			return false;
		memcpy( copy, d + at + 56, n );
		Store( name, copy, n, raw );
		at += 56 + ( ( n + 3 ) & ~3 );
	}
	return true;
}
#define SAY( ... ) Com_sprintf( message, sizeof( message ), __VA_ARGS__ )

#ifdef __DREAMCAST__
static void Icon( vmu_pkg_t *p, byte *bits )
{	/* a rust-brown stone with a green mark */
	static const byte w[8] = { 0x7e, 0x42, 0x42, 0x42, 0x5a, 0x7e, 0x18, 0x18 };
	int x, y;
	p->icon_cnt = 1;
	p->icon_pal[1] = 0xf532;
	p->icon_pal[2] = 0xf6d3;
	for ( y = 0 ; y < 32 ; y++ )
		for ( x = 0 ; x < 32 ; x++ )
		{
			int in = x >= 4 && x < 28 && y >= 4 && y < 28 && ( w[( y - 4 ) / 3] >> ( ( x - 4 ) / 3 ) & 1 );
			bits[y * 16 + x / 2] |= ( in ? 2 : 1 ) << ( x & 1 ? 0 : 4 );
		}
	p->icon_data = bits;
}
static int Card_Blocks( maple_device_t *d, const char *name )
{
	vmu_dir_t *dir = NULL;
	int n = 0, i, blocks = 0;
	if ( vmufs_readdir( d, &dir, &n ) < 0 )
		return -1;
	for ( i = 0 ; i < n ; i++ )
		if ( dir[i].filetype && !strncmp( dir[i].filename, name, 12 ) )
			blocks = dir[i].filesize;
	free( dir );
	return blocks;
}
static struct { byte *data; int size, slot; volatile int state; } job;   /* 1: for the thread, 2: done */
static void Card_Write( void )
{
	vmu_pkg_t p = { 0 };
	byte bits[512] = { 0 }, *file = NULL;
	char name[13];
	maple_device_t *d;
	int bytes = 0, need, i, done = 0;
	Com_sprintf( name, sizeof( name ), CARDNAME "_%02d", job.slot );
	strcpy( p.desc_short, TITLE );
	if ( job.slot == 15 )
		strcpy( p.desc_long, TITLE " settings" );
	else
		sprintf( p.desc_long, TITLE " game %d", job.slot );
	strcpy( p.app_id, TITLE );
	Icon( &p, bits );
	p.data = job.data;
	p.data_len = job.size;
	if ( vmu_pkg_build( &p, &file, &bytes ) < 0 )
		return;
	need = ( bytes + 511 ) / 512;
	for ( i = 0 ; !done && ( d = maple_enum_type( i, MAPLE_FUNC_MEMCARD ) ) ; i++ )
	{
		int old = Card_Blocks( d, name );
		if ( old >= 0 && vmufs_free_blocks( d ) + old >= need && !vmufs_write( d, name, file, bytes, VMUFS_OVERWRITE ) )
		{
			SAY( "Saved on memory card %c%d (%d blocks)\n", 'A' + d->port, d->unit, need );
			done = 1;
		}
	}
	if ( !done )
		SAY( i ? "Memory card: %d free blocks are needed\n" : "No memory card (%d blocks needed)\n", need );
	free( file );
}
static void *Cards( void *unused )
{
	for ( ;; )
	{
		thd_sleep( 100 );
		if ( job.state == 1 )
		{
			Card_Write();
			job.state = 2;
		}
	}
	return NULL;
}
void Q_SaveInit( void )
{
	kthread_attr_t a = { .create_detached = 1, .stack_size = 16384, .prio = PRIO_DEFAULT + 1, .label = "cards" };
	maple_device_t *d;
	int i, k, n;
	for ( i = 0 ; ( d = maple_enum_type( i, MAPLE_FUNC_MEMCARD ) ) ; i++ )
	{
		vmu_dir_t *dir = NULL;
		if ( vmufs_readdir( d, &dir, &n ) < 0 )
			continue;
		for ( k = 0 ; k < n ; k++ )
		{
			void *file = NULL;
			vmu_pkg_t p;
			int size;
			if ( !dir[k].filetype || strncmp( dir[k].filename, CARDNAME "_", 6 ) || vmufs_read_dirent( d, &dir[k], &file, &size ) < 0 )
				continue;
			if ( !vmu_pkg_parse( file, size, &p ) && Split( p.data, p.data_len ) )
				printf( "[Q2] from the memory card: %.12s\n", dir[k].filename );
			free( file );
		}
		free( dir );
	}
	memset( changed, 0, sizeof( changed ) );
	thd_create_ex( &a, Cards, NULL );
}
/* once per picture */
void Q_SaveIdle( void )
{
	int i;
	if ( job.state == 2 )
	{
		free( job.data );
		Com_Printf( "%s", message );
		job.state = 0;
	}
	for ( i = 0 ; i < 16 && !job.state ; i++ )
		if ( changed[i] )
		{
			changed[i] = 0;
			job.slot = i;
			if ( ( job.data = Join( i, &job.size ) ) )
				job.state = 1;
		}
}
#else
static void Path( char *o, int slot ) { sprintf( o, "%.200s/" CARDNAME "_%02d", getenv( "RT_SAVES" ), slot ); }
void Q_SaveInit( void )
{
	int i;
	for ( i = 0 ; getenv( "RT_SAVES" ) && i < 16 ; i++ )
	{
		static byte data[1 << 20];
		char path[256];
		FILE *f;
		Path( path, i );
		if ( ( f = fopen( path, "rb" ) ) )
		{
			int n = fread( data, 1, sizeof( data ), f );
			fclose( f );
			printf( "[Q2] %s: %s\n", path, Split( data, n ) ? "read" : "damaged" );
		}
	}
	memset( changed, 0, sizeof( changed ) );
}
void Q_SaveIdle( void )
{
	int i, size;
	for ( i = 0 ; i < 16 ; i++ )
	{
		byte *d;
		char path[256];
		FILE *f;
		if ( !changed[i] )
			continue;
		changed[i] = 0;
		if ( !( d = Join( i, &size ) ) )
			continue;
		printf( "[Q2] saved game %d: %d KB\n", i, size / 1024 );
		if ( getenv( "RT_SAVES" ) )
		{
			Path( path, i );
			if ( ( f = fopen( path, "wb" ) ) )
			{
				fwrite( d, 1, size, f );
				fclose( f );
			}
		}
		free( d );
	}
}
#endif
