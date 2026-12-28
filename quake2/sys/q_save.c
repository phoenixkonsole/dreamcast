/*
 * Saved games. The original keeps a folder of files for each, half a megabyte and more. Here they are
 * packed while they are written and stay packed in memory. A finished game (save/save0 ...) goes to
 * the memory card as one file, a real .xz behind a short head (q_xz.h). The settings (config.cfg) go there, too.
 * On the PC a folder takes the place of the card: RT_SAVES=folder. GPL-3.0-or-later.
 */
#define _GNU_SOURCE
#undef fopen           /* the real ones, see q_port.h */
#undef fclose
#undef remove
#ifdef __DREAMCAST__
#include <kos.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#endif
#include <ctype.h>
#include <malloc.h>
#include <stddef.h>
#include "q_pack.h"
#include "q_xz.h"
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
typedef struct { byte *data; int size, raw, plain, users; } packed_t;     /* copies share it */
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
static qboolean Store( const char *name, byte *data, int size, int raw, int plain )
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
	p->plain = plain;
	p->users = 1;
	strncpy( f->name, name, sizeof( f->name ) - 1 );
	f->p = p;
	if ( !strcmp( name, "config.cfg" ) )
		changed[15] = 1;
	return true;
}

/* ---- as files of the C library. Most words are the same as the one before: what is packed is, again and
 * again, how many are, how many follow that are not, and these. That is a tenth, and packs better. */
#define LITS 512
typedef struct {
	char name[48];
	pack_t *w;
	unpack_t u;
	packed_t *p;
	int raw, at, plain;
	uint32_t before;
	unsigned short same, lits;
	union { uint32_t w; byte b[4]; } word;
	int have;
	uint32_t lit[LITS];
} stream_t;
static void Lits( stream_t *s )
{
	unsigned short h[2] = { s->same, s->lits };
	packWrite( s->w, (const uint8_t *)h, 4 );
	packWrite( s->w, (const uint8_t *)s->lit, s->lits * 4 );
	s->plain += 4 + s->lits * 4;
	s->same = s->lits = 0;
}
static void Word( stream_t *s, uint32_t w )
{
	int n = s->lits;
	if ( w == s->before && ( !n || ( n > 2 && s->lit[n - 2] == w ) ) )
	{	/* two of them wait with the others, a third one makes it worth it */
		if ( n )
		{
			s->lits -= 1;
			s->lit[s->lits] = 0;
			Lits( s );
			s->same = 1;
		}
		if ( ++s->same == 0xffff )
			Lits( s );
		return;
	}
	s->lit[s->lits++] = s->before = w;
	if ( s->lits == LITS )
		Lits( s );
}
static ssize_t Stream_Write( void *c, const char *d, size_t n )
{
	stream_t *s = c;
	size_t i;
	for ( i = 0 ; i < n ; i++ )
	{
		s->word.b[s->have++] = d[i];
		if ( s->have == 4 )
		{
			Word( s, s->word.w );
			s->have = 0;
		}
	}
	s->raw += n;
	return s->w->failed ? 0 : (ssize_t)n;
}
static ssize_t Stream_Read( void *c, char *d, size_t n )
{
	stream_t *s = c;
	size_t i;
	if ( n > (size_t)( s->p->raw - s->at ) )
		n = s->p->raw - s->at;
	for ( i = 0 ; i < n ; i++ )
	{
		if ( !s->have )
		{
			while ( !s->same && !s->lits )
			{
				unsigned short h[2];
				if ( s->plain + 4 > s->p->plain )
					return i;
				unpackRead( &s->u, (uint8_t *)h, 4 );
				s->plain += 4;
				s->same = h[0];
				s->lits = h[1];
			}
			if ( s->same )
				s->same--;
			else
			{
				if ( s->plain + 4 > s->p->plain )
					return i;
				unpackRead( &s->u, (uint8_t *)&s->before, 4 );
				s->plain += 4;
				s->lits--;
			}
			s->word.w = s->before;
			s->have = 4;
		}
		d[i] = s->word.b[4 - s->have--];
	}
	s->at += n;
	return n;
}
static int Stream_Close( void *c )
{
	stream_t *s = c;
	int ok = 1;
	if ( s->w )
	{
		while ( s->have )
		{
			static const char zero;
			Stream_Write( s, &zero, 1 );
			s->raw--;
		}
		if ( s->same || s->lits )
			Lits( s );
		packEnd( s->w );
		if ( s->w->failed )
		{
			free( s->w->out );
			ok = 0;
		}
		else
			ok = Store( s->name, realloc( s->w->out, s->w->size ), s->w->size, s->raw, s->plain );
		free( s->w );
	}
	free( s );
	return ok ? 0 : -1;
}
#ifdef _WIN32
/* a file on the disk stands in between, it goes when it is closed */
static struct { FILE *f; stream_t *s; } open_[8];
int Q_fclose( FILE *f )
{
	int i, n, bad = 0;
	char part[1024];
	for ( i = 0 ; i < 8 && open_[i].f != f ; i++ ) { }
	if ( i < 8 )
	{
		stream_t *s = open_[i].s;
		open_[i].f = NULL;
		if ( s->w )
		{
			bad = ferror( f ) || fflush( f );
			rewind( f );
			while ( ( n = fread( part, 1, sizeof( part ), f ) ) > 0 )
				Stream_Write( s, part, n );
		}
		bad |= Stream_Close( s );
	}
	return fclose( f ) || bad ? -1 : 0;
}
static FILE *Stand_In( stream_t *s )
{
	char part[1024];
	int i, n;
	FILE *f;
	for ( i = 0 ; i < 8 && open_[i].f ; i++ ) { }
	sprintf( part, "saves/open%d", i );
	if ( i == 8 || !( f = fopen( part, "w+bTD" ) ) )
		return NULL;
	if ( !s->w )
	{
		while ( ( n = Stream_Read( s, part, sizeof( part ) ) ) > 0 )
			fwrite( part, 1, n, f );
		rewind( f );
	}
	open_[i].f = f;
	open_[i].s = s;
	return f;
}
#endif
FILE *Q_fopen( const char *path, const char *mode )
{
#ifndef _WIN32
	static cookie_io_functions_t reads = { .read = Stream_Read, .close = Stream_Close };
	static cookie_io_functions_t writes = { .write = Stream_Write, .close = Stream_Close };
#endif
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
#ifdef _WIN32
	out = Stand_In( s );
#else
	out = fopencookie( s, mode[0] == 'r' ? "rb" : "wb", mode[0] == 'r' ? reads : writes );
#endif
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

/* ---- one file for the card: head (what it is, its size, a sum, the size of what is packed), then .xz:
 * for each file its name, its size, its size as words, these. Without memory for that the packed files
 * follow as they are. All of it is done by the thread, with files that only it holds. */
#define MAGIC 0x33533251        /* "Q2S3" */
#define MAGIC_XZ 0x32533251     /* "Q2S2" */
#define HEAD 60
static uint32_t Sum( const byte *d, int n )
{
	uint32_t s = 2166136261u;
	while ( n-- )
		s = ( s ^ *d++ ) * 16777619u;
	return s;
}
static file_t_ held[40];
static int holds;
static qboolean Hold( int slot )
{
	static const char *ends[] = { ".cfg", ".sav", ".ssv", ".sv2" };       /* the same kinds together */
	char part[32];
	int i, k;
	if ( slot == 15 )
		strcpy( part, "config.cfg" );
	else
		Com_sprintf( part, sizeof( part ), "save/save%d/", slot );
	holds = 0;
	for ( k = 0 ; k < 4 ; k++ )
		for ( i = 0 ; i < FILES && holds < 40 ; i++ )
		{
			int n = strlen( files[i].name );
			if ( files[i].p && !strncmp( files[i].name, part, strlen( part ) ) && n > 4 && !strcmp( files[i].name + n - 4, ends[k] ) )
			{
				held[holds] = files[i];
				held[holds++].p->users++;
			}
		}
	return holds > 0;
}
static void Let_Go( void )
{
	while ( holds )
		Drop( &held[--holds] );
}
static void Entry( byte *p, const file_t_ *f )
{
	memcpy( p, f->name, 48 );
	memcpy( p + 48, &f->p->size, 4 );
	memcpy( p + 52, &f->p->raw, 4 );
	memcpy( p + 56, &f->p->plain, 4 );
}
static byte *Join( int *size )
{
	int i, n = 16, plain = 0, packed = 0;
	byte *o, *all, *p;
	uint32_t h[4] = { MAGIC_XZ };
	unpack_t *u;
	for ( i = 0 ; i < holds ; i++ )
	{
		n += HEAD + ( ( held[i].p->size + 3 ) & ~3 );
		plain += HEAD + held[i].p->plain;
	}
	if ( !( o = malloc( n ) ) )
		return NULL;
	all = malloc( plain );
	u = malloc( sizeof( *u ) );
	if ( all && u )
	{
		for ( i = 0, p = all ; i < holds ; i++ )
		{
			Entry( p, &held[i] );
			memset( p + 48, 0, 4 );
			unpackStart( u, held[i].p->data, held[i].p->size );
			unpackRead( u, p + HEAD, held[i].p->plain );
			p += HEAD + held[i].p->plain;
		}
		free( u );
		u = NULL;
		packed = xzPack( all, plain, o + 16, n - 16 );
	}
	free( u );
	free( all );
	if ( packed > 0 )
		n = 16 + packed;
	else
	{
		h[0] = MAGIC;
		for ( i = 0, p = o + 16 ; i < holds ; i++ )
		{
			int z = ( held[i].p->size + 3 ) & ~3;
			Entry( p, &held[i] );
			memset( p + HEAD + z - 4, 0, 4 );
			memcpy( p + HEAD, held[i].p->data, held[i].p->size );
			p += HEAD + z;
		}
	}
	h[1] = n;
	h[2] = Sum( o + 16, n - 16 );
	h[3] = plain;
	memcpy( o, h, 16 );
	*size = n;
	printf( "[Q2] saved game: %d files, %d KB as words, %d KB %s\n", holds, plain / 1024, n / 1024, packed > 0 ? "as .xz" : "without .xz" );
	return o;
}
static qboolean Split( const byte *d, int size )
{
	uint32_t h[4];
	byte *all = NULL;
	const byte *from = d + 16;
	int at, end;
	if ( size < 16 )
		return false;
	memcpy( h, d, 16 );
	if ( ( h[0] != MAGIC && h[0] != MAGIC_XZ ) || h[1] < 16 || h[1] > (uint32_t)size || Sum( d + 16, h[1] - 16 ) != h[2] )
		return false;
	end = h[1] - 16;
	if ( h[0] == MAGIC_XZ )
	{
		if ( h[3] < 1 || h[3] > 4 << 20 || !( all = malloc( h[3] ) ) || !xzUnpack( d + 16, end, all, h[3] ) )
		{
			free( all );
			return false;
		}
		from = all;
		end = h[3];
	}
	for ( at = 0 ; at + HEAD <= end ; )
	{
		char name[49] = "";
		int n, raw, plain, there;
		byte *copy = NULL;
		memcpy( name, from + at, 48 );
		memcpy( &n, from + at + 48, 4 );
		memcpy( &raw, from + at + 52, 4 );
		memcpy( &plain, from + at + 56, 4 );
		at += HEAD;
		there = all ? plain : n;
		if ( there < 0 || there > end - at || raw < 0 || plain < 0 )
			break;
		if ( all )
		{
			pack_t *w = packStart();
			if ( !w )
				break;
			packWrite( w, from + at, plain );
			packEnd( w );
			n = w->size;
			if ( w->failed )
				free( w->out );
			else
				copy = realloc( w->out, n );
			free( w );
		}
		else if ( ( copy = malloc( n + 1 ) ) )
			memcpy( copy, from + at, n );
		if ( !copy )
			break;
		Store( name, copy, n, raw, plain );
		at += all ? plain : ( n + 3 ) & ~3;
	}
	free( all );
	return at >= end;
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
static struct { int slot; volatile int state; } job;   /* 1: for the thread, 2: done */
static void Card_Write( void )
{
	vmu_pkg_t p = { 0 };
	byte bits[512] = { 0 }, *file = NULL;
	char name[13];
	maple_device_t *d;
	int bytes = 0, need, i, done = 0, size;
	byte *data = Join( &size );
	SAY( "Not enough memory to save\n" );
	if ( !data )
		return;
	Com_sprintf( name, sizeof( name ), CARDNAME "_%02d", job.slot );
	strcpy( p.desc_short, TITLE );
	if ( job.slot == 15 )
		strcpy( p.desc_long, TITLE " settings" );
	else
		sprintf( p.desc_long, TITLE " game %d", job.slot );
	strcpy( p.app_id, TITLE );
	Icon( &p, bits );
	p.data = data;
	p.data_len = size;
	i = vmu_pkg_build( &p, &file, &bytes );
	free( data );
	if ( i < 0 )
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
		Let_Go();
		Com_Printf( "%s", message );
		job.state = 0;
	}
	for ( i = 0 ; i < 16 && !job.state ; i++ )
		if ( changed[i] )
		{
			changed[i] = 0;
			job.slot = i;
			if ( Hold( i ) )
				job.state = 1;
		}
}
#else
#ifdef Q_WINDOW
static const char *Folder( void ) { return getenv( "RT_SAVES" ) ? getenv( "RT_SAVES" ) : "saves"; }
#else
static const char *Folder( void ) { return getenv( "RT_SAVES" ); }
#endif
static void Path( char *o, int slot ) { sprintf( o, "%.200s/" CARDNAME "_%02d", Folder(), slot ); }
void Q_SaveInit( void )
{
	int i;
	for ( i = 0 ; Folder() && i < 16 ; i++ )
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
		if ( !Hold( i ) )
			continue;
		d = Join( &size );
		Let_Go();
		if ( !d )
			continue;
		printf( "[Q2] saved game %d: %d KB\n", i, size / 1024 );
		if ( Folder() )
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
