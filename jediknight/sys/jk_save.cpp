/* Saved games. The game writes down some 500 KB; without the zeros and packed (jk_pack.h) that is
 * 26 KB (Jedi Academy) or 45 KB (Jedi Outcast) of the 100 KB of a memory card (VMU). Places: "auto" is the last checkpoint and
 * stays in memory, "slot1" to "slot3" are on the card. A thread writes them while the game goes on.
 * On the PC the card is the folder JK_SAVES. GPL-2.0-or-later. */
#include <time.h>
#ifdef __DREAMCAST__
#include <kos.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#undef EV_NONE
#undef CT_NONE
#endif
#include "client/client.h"
#include "server/server.h"
#include "jk_local.h"
#include "jk_pack.h"

#define FORMAT 1                /* another one for each change of what the game writes down */
#define MOST ( 72 * 1024 )      /* packed: a card has 100 KB */
#define NEEDED ( 80 * 1024 )   /* free memory: for the parts of the game that write, and for the file */
enum { SLOTS = 3, LABEL = 32 };
#ifdef JK2_MODE
#define CARDNAME "JEDI_JO_"
#define TITLE "Jedi Outcast"
#else
#define CARDNAME "JEDI_JA_"
#define TITLE "Jedi Academy"
#endif
int JK_HeapLeft( void );

typedef struct {
	uint32_t magic, format, raw, size, sum;
	char map[16];
} head_t;
#define MAGIC 0x31534b4a        /* "JKS1" */

static uint32_t sum( const void *d, int n ) {
	const uint8_t *b = (const uint8_t *)d;
	uint32_t s = 2166136261u;
	while ( n-- > 0 ) { s = ( s ^ *b++ ) * 16777619u; }
	return s;
}

/* ---- what is said to the player */
static char text[96];
static volatile int haveText;
static void say( const char *fmt, ... ) {
	va_list ap;
	va_start( ap, fmt );
	vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	haveText = 1;
}
static char labels[SLOTS][LABEL + 1];           /* what is in the slots, "": nothing */
static uint32_t numbers[SLOTS];                 /* the higher, the later it was saved */
static volatile int labelsNew = 1, cards;

/* ---- the memory card */
#ifdef __DREAMCAST__
static maple_device_t *card( int n ) { return maple_enum_type( n, MAPLE_FUNC_MEMCARD ); }
typedef struct { vmu_dir_t entry[2]; uint32_t number[2]; char label[2][LABEL + 1]; } found_t;
/* A slot is written under a new name before the old one is deleted, when there is room: so there are two names */
static void cardName( char *to, int slot, int which ) { sprintf( to, CARDNAME "%d%c", slot + 1, 'A' + which ); }
static int look( maple_device_t *d, int first, int slots, found_t *f ) {       /* f: one for each slot; the directory is slow to read */
	static uint8_t block[512] __attribute__( ( aligned( 32 ) ) );
	vmu_dir_t *dir = NULL;
	int n = 0, i, k;
	memset( f, 0, sizeof( *f ) * slots );
	if ( vmufs_readdir( d, &dir, &n ) < 0 ) {
		return 0;
	}
	for ( i = 0; i < n; i++ ) {
		for ( k = 0; dir[i].filetype && k < 2 * slots; k++ ) {
			char name[13];
			cardName( name, first + k / 2, k & 1 );
			if ( !strncmp( dir[i].filename, name, 12 ) && vmu_block_read( d, dir[i].firstblk, block ) == MAPLE_EOK ) {
				char id[17];
				memcpy( id, block + 48, 16 );   /* the head of a file: 16 letters, 32 letters, 16 of the program */
				id[16] = 0;
				found_t *g = f + k / 2;
				char *l = g->label[k & 1];
				g->entry[k & 1] = dir[i];
				g->number[k & 1] = strtoul( id + 5, NULL, 16 );
				memcpy( l, block + 16, LABEL );
				for ( int e = LABEL - 1; e >= 0 && ( l[e] == ' ' || !l[e] ); e-- ) { l[e] = 0; }
			}
		}
	}
	free( dir );
	return 1;
}
static void scan( void ) {
	maple_device_t *d;
	int i, s, k;
	found_t f[SLOTS];
	char best[SLOTS][LABEL + 1] = {};
	uint32_t number[SLOTS] = {};
	for ( i = 0; ( d = card( i ) ); i++ ) {
		if ( !look( d, 0, SLOTS, f ) ) {
			continue;
		}
		for ( s = 0; s < SLOTS; s++ ) {
			for ( k = 0; k < 2; k++ ) {
				if ( f[s].entry[k].filetype && f[s].number[k] >= number[s] ) {
					number[s] = f[s].number[k];
					strcpy( best[s], f[s].label[k] );
				}
			}
		}
	}
	memcpy( labels, best, sizeof( labels ) );
	memcpy( numbers, number, sizeof( numbers ) );
	cards = i > 0;
	labelsNew = 1;
}
/* a blade on dark blue */
static void icon( vmu_pkg_t *p, uint8_t *bits ) {
	int x, y;
	p->icon_cnt = 1;
	p->icon_pal[1] = 0xf114;
	p->icon_pal[2] = 0xffff;
	p->icon_pal[3] = 0xf4af;
	p->icon_pal[4] = 0xf888;
	for ( y = 0; y < 32; y++ ) {
		for ( x = 0; x < 32; x++ ) {
			const int a = abs( x + y - 31 ), c = y > 22 ? ( a < 3 ? 4 : 1 ) : y < 3 ? 1 : a < 1 ? 2 : a < 3 ? 3 : 1;
			bits[y * 16 + x / 2] |= c << ( x & 1 ? 0 : 4 );
		}
	}
	p->icon_data = bits;
}
static void cardWrite( int slot, uint8_t *data, int size, const char *label ) {
	static uint8_t bits[512];
	vmu_pkg_t p;
	uint8_t *file = NULL;
	maple_device_t *d;
	uint32_t number = 0;
	int bytes = 0, need, i, k, pass, had = 0;
	for ( i = 0; i < SLOTS; i++ ) { number = numbers[i] > number ? numbers[i] : number; }
	number++;
	memset( &p, 0, sizeof( p ) );
	memset( bits, 0, sizeof( bits ) );
	strcpy( p.desc_short, TITLE );
	strncpy( p.desc_long, label, LABEL );
	snprintf( p.app_id, sizeof( p.app_id ), "JEDI %08lx", (unsigned long)number );
	icon( &p, bits );
	p.data = data;
	p.data_len = size;
	if ( vmu_pkg_build( &p, &file, &bytes ) < 0 || !file ) {
		say( "Not enough memory to save" );
		return;
	}
	need = ( bytes + 511 ) / 512;
	for ( pass = 0; pass < 2; pass++ ) {            /* first where this slot already is */
		for ( i = 0; ( d = card( i ) ); i++ ) {
			found_t f;
			char name[13], old[13];
			had = 1;
			if ( !look( d, slot, 1, &f ) ) {
				continue;
			}
			const int used[2] = { f.entry[0].filetype ? f.entry[0].filesize : 0, f.entry[1].filetype ? f.entry[1].filesize : 0 };
			if ( !( used[0] + used[1] ) != pass ) {
				continue;
			}
			k = used[0] && used[1] ? f.number[1] < f.number[0] : !used[0] ? 0 : 1;      /* the older or the free one */
			const int room = vmufs_free_blocks( d );
			cardName( name, slot, k );
			cardName( old, slot, !k );
			if ( room + used[k] < need ) {
				if ( room + used[0] + used[1] < need ) {
					continue;
				}
				vmufs_delete( d, old );         /* no room for both */
			}
			if ( vmufs_write( d, name, file, bytes, VMUFS_OVERWRITE ) >= 0 ) {
				if ( used[!k] ) {
					vmufs_delete( d, old );
				}
				free( file );
				scan();
				say( "Saved on memory card %c%d", 'A' + d->port, d->unit );
				return;
			}
		}
	}
	free( file );
	if ( had ) {
		say( "Not saved: %d free blocks needed", need );
	} else {
		say( "Not saved: no memory card" );
	}
}
/* the file from the card, *data within it; the caller frees it */
static void *cardRead( int slot, uint8_t **data, int *size, int which ) {
	maple_device_t *d, *from = NULL;
	vmu_dir_t entry;
	uint32_t best = 0;
	void *file = NULL;
	vmu_pkg_t p;
	found_t f;
	int i, k, n = 0;
	for ( i = 0; ( d = card( i ) ); i++ ) {
		if ( !look( d, slot, 1, &f ) ) {
			continue;
		}
		for ( k = 0; k < 2; k++ ) {
			if ( f.entry[k].filetype && ( ( f.number[k] >= best ) != which || !from ) ) {
				best = f.number[k];
				entry = f.entry[k];
				from = d;
			}
		}
	}
	if ( !from || vmufs_read_dirent( from, &entry, &file, &n ) < 0 ) {
		return NULL;
	}
	if ( vmu_pkg_parse( (uint8_t *)file, n, &p ) < 0 ) {
		free( file );
		return NULL;
	}
	*data = (uint8_t *)p.data;
	*size = p.data_len;
	return file;
}
#else
static const char *path( int slot ) {
	static char p[512];
	snprintf( p, sizeof( p ), "%s/" CARDNAME "%d", getenv( "JK_SAVES" ) ? getenv( "JK_SAVES" ) : ".", slot + 1 );
	return p;
}
static void scan( void ) {
	cards = getenv( "JK_SAVES" ) != NULL;
	for ( int s = 0; s < SLOTS; s++ ) {
		FILE *f = cards ? fopen( path( s ), "rb" ) : NULL;
		memset( labels[s], 0, sizeof( labels[s] ) );
		numbers[s] = 0;
		if ( f ) {
			fread( labels[s], 1, LABEL, f );
			fread( &numbers[s], 4, 1, f );
			fclose( f );
		}
	}
	labelsNew = 1;
}
static void cardWrite( int slot, uint8_t *data, int size, const char *label ) {
	char l[LABEL] = "";
	uint32_t number = 0;
	FILE *f = cards ? fopen( path( slot ), "wb" ) : NULL;
	if ( !f ) {
		say( "Not saved: no memory card" );
		return;
	}
	for ( int i = 0; i < SLOTS; i++ ) { number = numbers[i] > number ? numbers[i] : number; }
	number++;
	strncpy( l, label, LABEL - 1 );
	fwrite( l, 1, LABEL, f );
	fwrite( &number, 4, 1, f );
	fwrite( data, 1, size, f );
	fclose( f );
	scan();
	say( "Saved on memory card A1" );
	printf( "[JK] saved: %d KB\n", size / 1024 );
}
static void *cardRead( int slot, uint8_t **data, int *size, int which ) {
	FILE *f = cards && !which ? fopen( path( slot ), "rb" ) : NULL;
	uint8_t *d;
	if ( !f ) {
		return NULL;
	}
	d = (uint8_t *)malloc( MOST + 256 );
	*size = fread( d, 1, MOST + 256, f ) - LABEL - 4;
	*data = d + LABEL + 4;
	fclose( f );
	return d;
}
#endif

/* ---- work for the thread */
static struct { int slot, size; uint8_t *data; char label[LABEL + 1]; } job;
static volatile int busy, hurry;
/* Where there is room, what is to be saved is only copied and packed while the game goes on. */
enum { RECORD = 1300 * 1024, PACKS = 150 * 1024 };
static struct { uint8_t *data; int size; } record;
static void packRecord( void );
static void *work( void *unused ) {
	if ( record.data ) {
		packRecord();
	}
	if ( job.data ) {
		const int began = Sys_Milliseconds2();
		cardWrite( job.slot, job.data, job.size, job.label );
		free( job.data );
		job.data = NULL;
		printf( "[JK] the memory card took %d ms\n", Sys_Milliseconds2() - began );
	} else if ( job.slot < SLOTS ) {
		scan();
	}
	job.slot = 0;
	busy = 0;
	return NULL;
}
static void startWork( void ) {
	busy = 1;
#ifdef __DREAMCAST__
	kthread_attr_t a;
	memset( &a, 0, sizeof( a ) );
	a.create_detached = 1;
	a.stack_size = 12288;
	a.prio = PRIO_DEFAULT;
	a.label = "card";
	if ( thd_create_ex( &a, work, NULL ) ) {
		return;
	}
#endif
	work( NULL );
}
static void waitForWork( void ) {
	hurry = 1;
	while ( busy ) { Sys_Sleep( 10 ); }
	hurry = 0;
}
/* a level that starts needs the memory */
void JK_SaveWait( void ) {
	hurry = 1;
	while ( busy && record.data ) { Sys_Sleep( 10 ); }
	hurry = 0;
}

/* ---- one saved game on its way out or in */
typedef struct fields_s fields_t;
static struct {
	pack_t *p;
	fields_t *f;
	uint8_t *out;
	int size, failed, zeros, first;
	uint32_t raw;
} w;
static struct {
	unpack_t *u;
	fields_t *f;
	void *file;
	const uint8_t *data;
	int size, at, zeros;
	uint32_t raw;
	int first;
} r;
static struct { uint8_t *data; head_t head; } checkpoint;
static struct { int slot; char map[16]; } last = { -1 };        /* what a dead player gets back: SLOTS is the checkpoint */

/* Two thirds of a saved game are the entities. For each field the chances are learned that it is 0 or as it
 * was in an entity before; only the others are written down. */
enum { WORDS = 400, ENTITY = INT_ID( 'G', 'E', 'N', 'T' ) };
struct fields_s {
	uint16_t some[WORDS][3], same[WORDS][3];        /* by what the field before was: 0, the same, new */
	uint32_t before[WORDS], number, rest[WORDS], values[WORDS];
};
static void startFields( fields_t *f ) {
	memset( f, 0, sizeof( *f ) );
	for ( int i = 0; i < WORDS; i++ ) {
		for ( int k = 0; k < 3; k++ ) { f->some[i][k] = f->same[i][k] = 2048; }
	}
}

/* What packs and what is packed is where the renderer collects a picture: between two pictures that is
 * free (R_Init in tr_init.cpp tells the place). */
static uint8_t *scratch;
static int began;
static int scratchSize;
void JK_SetScratch( void *at, int size ) {
	scratch = (uint8_t *)at;
	scratchSize = size;
}
void *JK_GetScratch( int *size ) {
	*size = scratchSize;
	return scratch;
}

static void put( void *to, uint8_t b ) {
	if ( w.size >= MOST ) {
		w.failed = 1;
	} else {
		w.out[w.size++] = b;
	}
}
static int get( void *from ) {
	const int at = r.at++;
	return at >= r.size ? 0 : r.data[at];
}
static void dropCheckpoint( void ) {
	free( checkpoint.data );
	checkpoint.data = NULL;
	if ( last.slot == SLOTS ) {
		last.slot = -1;
	}
}
static void endWrite( void ) { memset( &w, 0, sizeof( w ) ); }
static void beginWrite( void *place ) {
	w.p = (pack_t *)place;
	w.f = (fields_t *)( w.p + 1 );
	w.out = (uint8_t *)( w.f + 1 );
	startFields( w.f );
	packStart( w.p, put, NULL );
}
enum { PLACE = sizeof( pack_t ) + sizeof( fields_t ) + MOST };
qboolean JK_SaveCreate( void ) {
	void *piece;
	if ( busy && ( job.slot == SLOTS || ( !job.data && !record.data ) ) ) {     /* only a checkpoint, or it looks what is there */
		waitForWork();
	}
	if ( busy ) {               /* two of them would be in memory */
		say( "Wait, the memory card is still busy" );
		return qfalse;
	}
	endWrite();
	began = Sys_Milliseconds2();
	record.size = 0;
	if ( JK_HeapLeft() > RECORD + PACKS + 2 * NEEDED && ( record.data = (uint8_t *)malloc( RECORD ) ) ) {
		return qtrue;
	}
	piece = malloc( 40 * 1024 );            /* what is left may be many small pieces */
	free( piece );
	if ( !piece || JK_HeapLeft() < NEEDED || !scratch || scratchSize < PLACE ) {
		say( "Not enough memory to save here" );
		return qfalse;
	}
	beginWrite( scratch );
	return qtrue;
}
static int keepRecord( uint32_t id, const void *data, int size ) {
	const int all = 8 + ( ( size + 3 ) & ~3 );
	if ( w.failed || record.size + all > RECORD ) {
		w.failed = 1;
		return 0;
	}
	memcpy( record.data + record.size, &id, 4 );
	memcpy( record.data + record.size + 4, &size, 4 );
	memcpy( record.data + record.size + 8, data, size );
	record.size += all;
	return size;
}
static void writeByte( uint8_t b ) { packWrite( w.p, &b, 1 ); }
static void writeZeros( void ) {
	if ( w.zeros ) {
		writeByte( 0 );
		writeByte( (uint8_t)w.zeros );
		w.zeros = 0;
	}
}
/* most of it is 0: these as a 0 and their number */
static int writePlain( const void *from, int size ) {
	const uint8_t *d = (const uint8_t *)from;
	int i, k;
	for ( i = 0; i < size; i = k ) {
		for ( k = i; k < size && d[k]; k++ );
		if ( k > i ) {
			writeZeros();
			packWrite( w.p, d + i, k - i );
		}
		for ( ; k < size && !d[k]; k++ ) {
			if ( w.zeros == 255 ) {
				writeZeros();
			}
			w.zeros++;
		}
	}
	w.raw += size;
	return w.failed ? 0 : size;
}
int JK_SaveWrite( const void *from, int size, fileHandle_t f ) {
	return record.data ? keepRecord( 0, from, size ) : writePlain( from, size );
}
int JK_SaveRead( void *to, int size, fileHandle_t f ) {
	uint8_t *d = (uint8_t *)to, b;
	int i;
	if ( !r.u || (uint32_t)size > r.raw ) {
		return 0;
	}
	r.raw -= size;
	for ( i = 0; i < size; ) {
		if ( r.zeros ) {
			const int n = r.zeros < size - i ? r.zeros : size - i;
			memset( d + i, 0, n );
			i += n;
			r.zeros -= n;
			continue;
		}
		unpackRead( r.u, &b, 1 );
		if ( b ) {
			d[i++] = b;
		} else {
			unpackRead( r.u, &b, 1 );
			if ( !b ) {
				return 0;       /* damaged */
			}
			r.zeros = b;
		}
	}
	return size;
}

/* the place is in an entity up to five times */
static void place( uint32_t *d ) {      /* the same again takes it back */
	enum { MINS = offsetof( gentity_t, mins ) / 4, MAXS = offsetof( gentity_t, maxs ) / 4, ABSMIN = offsetof( gentity_t, absmin ) / 4,
		ABSMAX = offsetof( gentity_t, absmax ) / 4, ORIGIN = offsetof( gentity_t, currentOrigin ) / 4,
		BASE = offsetof( gentity_t, s.pos.trBase ) / 4, SORIGIN = offsetof( gentity_t, s.origin ) / 4 };
	for ( int i = 0; i < 3; i++ ) {
		float at, low, high;
		uint32_t l, h;
		memcpy( &at, d + ORIGIN + i, 4 );
		memcpy( &low, d + MINS + i, 4 );
		memcpy( &high, d + MAXS + i, 4 );
		volatile float a = at + low, b = at + high;
		a = a - 1;
		b = b + 1;
		low = a;
		high = b;
		memcpy( &l, &low, 4 );
		memcpy( &h, &high, 4 );
		d[ABSMIN + i] ^= l;
		d[ABSMAX + i] ^= h;
		d[BASE + i] ^= d[ORIGIN + i];
		d[SORIGIN + i] ^= d[ORIGIN + i];
	}
}
static qboolean isEntity( uint32_t id, int size ) {
	return (qboolean)( id == ENTITY && !( size & 3 ) && size >= (int)sizeof( gentity_t ) && size <= WORDS * 4 );
}
/* the contents of one part of the saved game; data is changed */
#ifndef __DREAMCAST__
static uint32_t allOut, allIn;  /* the same after a save and its load, or something is lost */
static qboolean readChunk( uint32_t id, void *data, int size );
static qboolean writeChunk( uint32_t id, void *data, int size );
qboolean JK_SaveWriteChunk( uint32_t id, void *data, int size ) {
	allOut = ( w.first ? allOut * 31 : 0 ) + sum( data, size );
	w.first = 1;
	return record.data ? (qboolean)( keepRecord( id, data, size ) == size ) : writeChunk( id, data, size );
}
qboolean JK_SaveReadChunk( uint32_t id, void *data, int size ) {
	const qboolean ok = readChunk( id, data, size );
	allIn = ( r.first ? allIn * 31 : 0 ) + sum( data, size );
	r.first = 1;
	return ok;
}
#define JK_SaveReadChunk readChunk
#else
static qboolean writeChunk( uint32_t id, void *data, int size );
qboolean JK_SaveWriteChunk( uint32_t id, void *data, int size ) {
	return record.data ? (qboolean)( keepRecord( id, data, size ) == size ) : writeChunk( id, data, size );
}
#endif
static qboolean writeChunk( uint32_t id, void *data, int size ) {
	uint32_t *d = (uint32_t *)data;
	int i, n = 0, was = 0;
	if ( !isEntity( id, size ) ) {
		return (qboolean)( writePlain( data, size ) == size );
	}
	writeZeros();
	packSome( w.p );
	place( d );
	const uint32_t number = d[0];
	d[0] -= w.f->number;
	w.f->number = number;
	for ( i = 0; i < size / 4; i++ ) {
		packBit( w.p, &w.f->some[i][was], d[i] != 0 );
		if ( !d[i] ) {
			was = 0;
			continue;
		}
		packBit( w.p, &w.f->same[i][was], d[i] == w.f->before[i] );
		was = d[i] == w.f->before[i] ? 1 : 2;
		if ( was == 2 ) {
			w.f->rest[n++] = w.f->before[i] = d[i];
		}
	}
	packWords( w.p, w.f->rest, n );
	w.raw += size;
	return (qboolean)!w.failed;
}
qboolean JK_SaveReadChunk( uint32_t id, void *data, int size ) {
	uint32_t *d = (uint32_t *)data;
	int i, n = 0, was = 0;
	if ( !isEntity( id, size ) ) {
		return (qboolean)( JK_SaveRead( data, size, 0 ) == size );
	}
	if ( !r.u || (uint32_t)size > r.raw ) {
		return qfalse;
	}
	r.raw -= size;
	for ( i = 0; i < size / 4; i++ ) {
		d[i] = 0;
		if ( !unpackBit( r.u, &r.f->some[i][was] ) ) {
			was = 0;
		} else if ( unpackBit( r.u, &r.f->same[i][was] ) ) {
			was = 1;
			d[i] = r.f->before[i];
		} else {
			was = 2;
			r.f->rest[n++] = i;
		}
	}
	unpackWords( r.u, r.f->values, n );
	for ( i = 0; i < n; i++ ) { d[r.f->rest[i]] = r.f->before[r.f->rest[i]] = r.f->values[i]; }
	r.f->number = d[0] += r.f->number;
	place( d );
	return qtrue;
}
static const char *levelName( const char *map ) {
	static const char *const names[][2] = { { "t1_sour", "Tatooine" }, { "t3_rift", "Rift" }, { "demo", "Demo level" } };
	for ( unsigned i = 0; i < sizeof( names ) / sizeof( names[0] ); i++ ) {
		if ( !Q_stricmp( map, names[i][0] ) ) {
			return names[i][1];
		}
	}
	return map;
}
static int slotOf( const char *name ) {
	return !Q_stricmpn( name, "slot", 4 ) && name[4] >= '1' && name[4] < '1' + SLOTS && !name[5] ? name[4] - '1' : !Q_stricmp( name, "auto" ) ? SLOTS : -1;
}
static head_t head;
static int copied;
/* all is in w: closes it and puts it where the thread finds it, or into the checkpoint */
static qboolean finish( int slot ) {
	uint8_t *copy;
	writeZeros();
	packEnd( w.p );
	if ( w.failed ) {
		say( "Not enough memory to save here" );
		return qfalse;
	}
	head.size = w.size;
	head.raw = w.raw;
	printf( "[JK] saved slot%d: %d KB, packed %d bytes in %d ms, the game waited %d ms, heap %d KB left\n", slot + 1, (int)( w.raw / 1024 ), (int)head.size,
		Sys_Milliseconds2() - began, copied, JK_HeapLeft() / 1024 );
	if ( slot == SLOTS ) {
		dropCheckpoint();
		if ( JK_HeapLeft() > 2 * NEEDED && ( checkpoint.data = (uint8_t *)malloc( w.size ) ) ) {        /* it stays there */
			memcpy( checkpoint.data, w.out, w.size );
			checkpoint.head = head;
			last.slot = SLOTS;
		}
		return qtrue;
	}
	if ( !( copy = (uint8_t *)malloc( sizeof( head ) + w.size ) ) ) {
		say( "Not enough memory to save here" );
		return qfalse;
	}
	memcpy( copy + sizeof( head ), w.out, w.size );
	head.sum = sum( copy + sizeof( head ), head.size );
	memcpy( copy, &head, sizeof( head ) );
	job.data = copy;
	job.size = sizeof( head ) + head.size;
	last.slot = slot;
	return qtrue;
}
/* in the thread: a quarter of the time is for this */
static void packRecord( void ) {
	void *place = malloc( PLACE );
	int at = 0, since = Sys_Milliseconds2();
	if ( !place ) {
		say( "Not enough memory to save here" );
	} else {
		beginWrite( place );
		while ( at < record.size ) {
			uint32_t id;
			int size;
			memcpy( &id, record.data + at, 4 );
			memcpy( &size, record.data + at + 4, 4 );
			at += 8;
			for ( int done = 0; done < size || !size; ) {   /* large ones in pieces */
				const int n = id && isEntity( id, size ) ? size : size - done < 2048 ? size - done : 2048;
				if ( n == size ) {
					writeChunk( id, record.data + at, size );
				} else {
					writePlain( record.data + at + done, n );
				}
				done += n;
				if ( !hurry && Sys_Milliseconds2() - since >= 5 ) {
					Sys_Sleep( 15 );
					since = Sys_Milliseconds2();
				}
				if ( !size ) {
					break;
				}
			}
			at += ( size + 3 ) & ~3;
		}
		finish( job.slot );
		endWrite();
		free( place );
	}
	free( record.data );
	record.data = NULL;
}
/* the end of it; name: where it goes, NULL: nowhere */
qboolean JK_SaveKeep( const char *name ) {
	const int slot = name ? slotOf( name ) : -1;
	if ( busy ) {
		return qfalse;
	}
	if ( ( !w.p && !record.data ) || slot < 0 || ( record.data && w.failed ) ) {
		if ( w.failed ) {
			say( "Not enough memory to save here" );
		}
		free( record.data );
		record.data = NULL;
		endWrite();
		return qfalse;
	}
	memset( &head, 0, sizeof( head ) );
	head.magic = MAGIC;
	head.format = FORMAT;
	Q_strncpyz( head.map, sv_mapname->string, sizeof( head.map ) );
	Q_strncpyz( last.map, head.map, sizeof( last.map ) );
	copied = Sys_Milliseconds2() - began;
	job.slot = slot;
	if ( slot < SLOTS ) {
		const time_t now = time( NULL );
		const struct tm *t = localtime( &now );
		static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
		snprintf( job.label, sizeof( job.label ), "%s, %d %.3s %02d:%02d", levelName( head.map ), t->tm_mday, months + t->tm_mon * 3, t->tm_hour, t->tm_min );
	}
	if ( record.data ) {
		endWrite();
	} else {
		const qboolean ok = finish( slot );
		endWrite();
		if ( !ok || slot == SLOTS ) {
			job.slot = 0;
			return ok;
		}
	}
	if ( slot < SLOTS ) {
		say( "Saving, leave the memory card in" );
	}
	startWork();
	return qtrue;
}
void JK_SaveClose( void ) {     /* reading */
#ifndef __DREAMCAST__
	if ( r.u ) {
		printf( "[JK] read %08x, written %08x, %d left\n", allIn, allOut, (int)r.raw );
	}
#endif
	free( r.u );
	free( r.file );
	memset( &r, 0, sizeof( r ) );
}
qboolean JK_SaveOpen( const char *name ) {
	const int slot = slotOf( name );
	head_t h;
	JK_SaveClose();
	waitForWork();
	if ( slot == SLOTS && checkpoint.data ) {
		h = checkpoint.head;
		r.data = checkpoint.data;
	} else if ( slot >= 0 && slot < SLOTS ) {
		for ( int which = 0; which < 2; which++ ) {
			uint8_t *data = NULL;
			int size = 0;
			if ( !( r.file = cardRead( slot, &data, &size, which ) ) ) {
				break;
			}
			if ( size > (int)sizeof( h ) ) {
				memcpy( &h, data, sizeof( h ) );
				if ( h.magic == MAGIC && h.format == FORMAT && h.size <= size - sizeof( h ) && sum( data + sizeof( h ), h.size ) == h.sum ) {
					r.data = data + sizeof( h );
					break;
				}
			}
			free( r.file );
			r.file = NULL;
		}
	}
	if ( !r.data || !( r.u = (unpack_t *)malloc( sizeof( *r.u ) + sizeof( *r.f ) ) ) ) {
		JK_SaveClose();
		say( slot >= 0 && slot < SLOTS && labels[slot][0] ? "This saved game cannot be read" : "Nothing is saved here" );
		return qfalse;
	}
	r.f = (fields_t *)( r.u + 1 );
	startFields( r.f );
	r.size = h.size;
	r.raw = h.raw;
	unpackStart( r.u, get, NULL );
	last.slot = slot;
	Q_strncpyz( last.map, h.map, sizeof( last.map ) );
	Cvar_Set( "jk_map", h.map );        /* for "Start the level again" */
	return qtrue;
}
/* for a dead player: the newest of this level, NULL: it begins again */
const char *JK_SaveLast( void ) {
	static const char *const names[SLOTS + 1] = { "slot1", "slot2", "slot3", "auto" };
	return last.slot >= 0 && sv_mapname && !Q_stricmp( last.map, sv_mapname->string ) ? names[last.slot] : NULL;
}
void JK_SaveForget( void ) {    /* the level begins again */
	dropCheckpoint();
	last.slot = -1;
}

void JK_SaveNotNow( void ) { say( "You cannot save right now" ); }

/* once per picture */
void JK_SaveFrame( void ) {
	if ( labelsNew ) {
		labelsNew = 0;
		for ( int i = 0; i < SLOTS; i++ ) {
			Cvar_Set( va( "jk_slot%d", i + 1 ), labels[i][0] ? labels[i] : cards ? "empty" : "no memory card" );
		}
	}
	if ( haveText ) {
		haveText = 0;
		printf( "[JK] %s\n", text );
		Cvar_Set( "jk_saveText", text );
		if ( com_sv_running && com_sv_running->integer && sv.state == SS_GAME ) {
			SV_SendServerCommand( NULL, "cp \"%s\n\"", text );
		}
	}
}
static void JK_Slots_f( void ) {        /* a menu shows them */
	Cvar_Set( "jk_saveText", "" );
	if ( !busy ) {
		startWork();
	}
}
void JK_SaveInit( void ) {
	Cvar_Get( "jk_saveText", "", 0 );
	for ( int i = 1; i <= SLOTS; i++ ) { Cvar_Get( va( "jk_slot%d", i ), "", 0 ); }
	Cmd_AddCommand( "jk_slots", JK_Slots_f );
	startWork();
}
