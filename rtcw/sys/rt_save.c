/* Saved games. They have 200 KB, too much for a memory card and for keeping several in memory.
 * So they are packed while the game writes them (to about 45 KB) and unpacked while it reads
 * them, and stay in memory in this form. Packing takes half a second, so when there is enough
 * memory the game only writes them down, and the thread packs them while the game waits for the
 * next picture. The thread also copies them to the memory card (VMU).
 * On the PC the same code works with a folder in place of the card: RT_SAVES=folder.
 * GPL-3.0-or-later. */
#define _GNU_SOURCE
#define _LARGEFILE64_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#ifdef __DREAMCAST__
#include <kos.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#endif
#include "rt_save.h"
#ifdef __DREAMCAST__
typedef off_t saveOffset_t;
#else
typedef off64_t saveOffset_t;
#endif

/* ---- packing: matches in the last 16 KB and an adaptive range coder in the manner of LZMA */
#define WINDOW 16384
#define CHUNK 8192
#define MIN_MATCH 3
#define MAX_MATCH 258
#define TOP ( 1u << 24 )
typedef uint16_t prob_t;
typedef struct {
	prob_t match[3], rep[3], literal[8][256], length[256], slot[16], low[16];
} model_t;
typedef struct {
	model_t m;
	uint8_t *out;
	int size, room, failed;
	uint64_t low;
	uint32_t range, cacheSize;
	uint8_t cache, last;
	int state, dist;
	uint8_t data[WINDOW + CHUNK];
	int have, done;             // bytes in data[]; how many of them are encoded
	uint32_t base;              // position of data[0]
	uint32_t head[4096];        // position + 1
	uint32_t prev[WINDOW];
} pack_t;
typedef struct {
	model_t m;
	const uint8_t *in, *end;
	uint32_t range, code, at;
	int state, dist, left;
	uint8_t last, ring[WINDOW];
} unpack_t;

static void modelInit( model_t *m ) {
	prob_t *p = (prob_t *)m;
	unsigned i;
	for ( i = 0; i < sizeof( *m ) / sizeof( *p ); i++ ) {
		p[i] = 1024;
	}
}
static void putByte( pack_t *p, uint8_t b ) {
	if ( p->size == p->room ) {
		uint8_t *n = realloc( p->out, p->room + 8192 );
		if ( !n ) {
			p->failed = 1;
			return;
		}
		p->out = n;
		p->room += 8192;
	}
	p->out[p->size++] = b;
}
static void shiftLow( pack_t *p ) {
	if ( (uint32_t)p->low < 0xff000000u || ( p->low >> 32 ) ) {
		uint8_t carry = p->low >> 32, b = p->cache;
		do {
			putByte( p, b + carry );
			b = 0xff;
		} while ( --p->cacheSize );
		p->cache = p->low >> 24;
	}
	p->cacheSize++;
	p->low = ( p->low & 0x00ffffff ) << 8;
}
static void putBit( pack_t *p, prob_t *prob, int bit ) {
	uint32_t bound = ( p->range >> 11 ) * *prob;
	if ( !bit ) {
		p->range = bound;
		*prob += ( 2048 - *prob ) >> 4;
	} else {
		p->low += bound;
		p->range -= bound;
		*prob -= *prob >> 4;
	}
	while ( p->range < TOP ) {
		p->range <<= 8;
		shiftLow( p );
	}
}
static void putTree( pack_t *p, prob_t *t, int bits, int v ) {
	int n = 1;
	while ( bits-- ) {
		int b = ( v >> bits ) & 1;
		putBit( p, t + n, b );
		n = n * 2 + b;
	}
}
static void putRaw( pack_t *p, int bits, int v ) {
	while ( bits-- ) {
		p->range >>= 1;
		if ( ( v >> bits ) & 1 ) {
			p->low += p->range;
		}
		while ( p->range < TOP ) {
			p->range <<= 8;
			shiftLow( p );
		}
	}
}
static int hash3( const uint8_t *d ) {
	return ( ( d[0] | d[1] << 8 | d[2] << 16 ) * 2654435761u ) >> 20;
}
static int same( const uint8_t *a, const uint8_t *b, int max ) {
	int n = 0;
	while ( n < max && a[n] == b[n] ) {
		n++;
	}
	return n;
}
static void packChunk( pack_t *p ) {
	while ( p->done < p->have ) {
		const uint8_t *d = p->data + p->done;
		uint32_t pos = p->base + p->done;
		int left = p->have - p->done, best = 0, dist = 0, n, i, max = left < MAX_MATCH ? left : MAX_MATCH, rep = 0;
		if ( p->dist && p->dist <= p->done && ( n = same( d, d - p->dist, max ) ) >= MIN_MATCH ) {
			best = n + 1;       // costs less than another distance
			dist = p->dist;
			rep = 1;
		}
		if ( left >= 3 ) {
			uint32_t c = p->head[hash3( d )];
			for ( i = 0; i < 32 && c && pos - ( c - 1 ) < WINDOW && c - 1 >= p->base; i++ ) {
				int o = pos - ( c - 1 );
				n = same( d, d - o, max );
				if ( n > best && !( n == 3 && o > 2048 ) ) {
					best = n;
					dist = o;
					rep = 0;
				}
				c = p->prev[( c - 1 ) & ( WINDOW - 1 )];
			}
		}
		if ( rep ) {
			best--;
		}
		if ( best >= MIN_MATCH ) {
			putBit( p, &p->m.match[p->state], 1 );
			putBit( p, &p->m.rep[p->state], rep );
			putTree( p, p->m.length, 8, best - MIN_MATCH );
			if ( !rep ) {
				int slot = 0;
				while ( dist >> ( slot + 1 ) ) {
					slot++;     // dist has slot + 1 bits
				}
				putTree( p, p->m.slot, 4, slot );
				if ( slot > 4 ) {
					putRaw( p, slot - 4, ( dist >> 4 ) & ( ( 1 << ( slot - 4 ) ) - 1 ) );
				}
				putTree( p, p->m.low, 4, dist & 15 );
			}
			p->dist = dist;
			p->state = rep ? 2 : 1;
			n = best;
		} else {
			putBit( p, &p->m.match[p->state], 0 );
			putTree( p, p->m.literal[p->last >> 5], 8, *d );
			p->state = 0;
			n = 1;
		}
		for ( i = 0; i < n; i++, pos++ ) {
			if ( p->done + i + 3 <= p->have ) {
				int h = hash3( d + i );
				p->prev[pos & ( WINDOW - 1 )] = p->head[h];
				p->head[h] = pos + 1;
			}
		}
		p->last = d[n - 1];
		p->done += n;
	}
	if ( p->have > WINDOW ) {
		int gone = p->have - WINDOW;
		memmove( p->data, p->data + gone, WINDOW );
		p->have = p->done = WINDOW;
		p->base += gone;
	}
}
static pack_t *packStart( void ) {
	pack_t *p = calloc( 1, sizeof( *p ) );
	if ( p ) {
		modelInit( &p->m );
		p->range = 0xffffffffu;
		p->cacheSize = 1;
	}
	return p;
}
static void packWrite( pack_t *p, const uint8_t *d, int n ) {
	while ( n > 0 ) {
		int k = (int)sizeof( p->data ) - p->have;
		if ( k > n ) {
			k = n;
		}
		memcpy( p->data + p->have, d, k );
		p->have += k;
		d += k;
		n -= k;
		if ( p->have == sizeof( p->data ) ) {
			packChunk( p );
		}
	}
}
static void packEnd( pack_t *p ) {
	int i;
	packChunk( p );
	for ( i = 0; i < 5; i++ ) {
		shiftLow( p );
	}
}

static int nextByte( unpack_t *u ) { return u->in < u->end ? *u->in++ : 0; }
static void unpackStart( unpack_t *u, const uint8_t *d, int size ) {
	int i;
	memset( u, 0, sizeof( *u ) );
	modelInit( &u->m );
	u->in = d;
	u->end = d + size;
	u->range = 0xffffffffu;
	for ( i = 0; i < 5; i++ ) {
		u->code = u->code << 8 | nextByte( u );
	}
}
static int getBit( unpack_t *u, prob_t *prob ) {
	uint32_t bound = ( u->range >> 11 ) * *prob;
	int bit = u->code >= bound;
	if ( !bit ) {
		u->range = bound;
		*prob += ( 2048 - *prob ) >> 4;
	} else {
		u->code -= bound;
		u->range -= bound;
		*prob -= *prob >> 4;
	}
	while ( u->range < TOP ) {
		u->range <<= 8;
		u->code = u->code << 8 | nextByte( u );
	}
	return bit;
}
static int getTree( unpack_t *u, prob_t *t, int bits ) {
	int n = 1, i;
	for ( i = 0; i < bits; i++ ) {
		n = n * 2 + getBit( u, t + n );
	}
	return n - ( 1 << bits );
}
static int getRaw( unpack_t *u, int bits ) {
	int v = 0;
	while ( bits-- ) {
		u->range >>= 1;
		v *= 2;
		if ( u->code >= u->range ) {
			u->code -= u->range;
			v++;
		}
		while ( u->range < TOP ) {
			u->range <<= 8;
			u->code = u->code << 8 | nextByte( u );
		}
	}
	return v;
}
static void unpackRead( unpack_t *u, uint8_t *out, int n ) {
	while ( n > 0 ) {
		if ( !u->left ) {
			if ( !getBit( u, &u->m.match[u->state] ) ) {
				u->last = getTree( u, u->m.literal[u->last >> 5], 8 );
				u->ring[u->at++ & ( WINDOW - 1 )] = u->last;
				u->state = 0;
				if ( out ) {
					*out++ = u->last;
				}
				n--;
				continue;
			} else {
				int rep = getBit( u, &u->m.rep[u->state] );
				u->left = getTree( u, u->m.length, 8 ) + MIN_MATCH;
				if ( !rep ) {
					int slot = getTree( u, u->m.slot, 4 ), v = 0;
					if ( slot > 4 ) {
						v = getRaw( u, slot - 4 ) << 4;
					}
					v |= getTree( u, u->m.low, 4 );
					u->dist = slot >= 4 ? v | 1 << slot : v;
				}
				u->state = rep ? 2 : 1;
			}
		}
		while ( u->left && n > 0 ) {
			u->last = u->ring[( u->at - u->dist ) & ( WINDOW - 1 )];
			u->ring[u->at++ & ( WINDOW - 1 )] = u->last;
			if ( out ) {
				*out++ = u->last;
			}
			u->left--;
			n--;
		}
	}
}

/* for other data in memory; NULL when there is no memory */
void *RT_Pack( const void *data, int size, int *packedSize ) {
	pack_t *p = packStart();
	uint8_t *out = NULL;
	if ( p ) {
		packWrite( p, data, size );
		packEnd( p );
		if ( p->failed ) {
			free( p->out );
		} else {
			*packedSize = p->size;
			out = realloc( p->out, p->size );
		}
		free( p );
	}
	return out;
}
int RT_Unpack( const void *packed, int packedSize, void *data, int size ) {
	unpack_t *u = malloc( sizeof( *u ) );
	if ( !u ) {
		return 0;
	}
	unpackStart( u, packed, packedSize );
	unpackRead( u, data, size );
	free( u );
	return 1;
}

/* ---- the saved games in memory */
#define SAVES 24
#define KEY 32
#define MAGIC 0x31565352        // "RSV1"
typedef struct { uint32_t magic, raw, sum; } packed_t;      // in front of the packed data
#define BLOCK 16384
#define BLOCKS 32
typedef struct { uint32_t raw; uint8_t *block[BLOCKS]; } plain_t;       // not packed yet
typedef struct {
	char key[KEY];              // "autosave/escape1.svg"
	uint8_t *data;              // packed_t and so on, or a plain_t
	int size, users, plain;
	volatile int toCard, offCard;
} save_t;
static save_t saves[SAVES];
static char message[96];
static volatile int haveMessage;
#ifdef __DREAMCAST__
static mutex_t lock = MUTEX_INITIALIZER;
#define LOCK() mutex_lock( &lock )
#define UNLOCK() mutex_unlock( &lock )
#else
#define LOCK()
#define UNLOCK()
static const char *folder( void ) { return getenv( "RT_SAVES" ); }
#endif

#ifdef __DREAMCAST__
static uint32_t checksum( const uint8_t *d, int n ) {
	uint32_t s = 2166136261u;
	while ( n-- > 0 ) {
		s = ( s ^ *d++ ) * 16777619u;
	}
	return s;
}
#endif
/* the part of a path behind "/save/", or NULL when this is no saved game */
static const char *keyOf( const char *path ) {
	const char *k = strstr( path, "/save/" ), *dot = strrchr( path, '.' );
#ifndef __DREAMCAST__
	if ( !folder() ) {
		return NULL;
	}
#endif
	return k && dot && !strcasecmp( dot, ".svg" ) && strlen( k + 6 ) < KEY ? k + 6 : NULL;
}
static save_t *find( const char *key ) {
	int i;
	for ( i = 0; i < SAVES; i++ ) {
		if ( saves[i].data && !strcasecmp( saves[i].key, key ) ) {
			return &saves[i];
		}
	}
	return NULL;
}
static int forCard( const char *key ) {     // these two are only for handing over
	return strcasecmp( key, "current.svg" ) && strcasecmp( key, "temp.svg" );
}
static void freeData( uint8_t *data, int plain ) {
	int i;
	if ( data && plain ) {
		for ( i = 0; i < BLOCKS; i++ ) {
			free( ( (plain_t *)data )->block[i] );
		}
	}
	free( data );
}
static uint32_t sumOf( uint32_t s, const uint8_t *d, int n ) {
	while ( n-- > 0 ) {
		s = ( s ^ *d++ ) * 16777619u;
	}
	return s;
}
/* 0: no memory */
static int plainWrite( plain_t *p, const uint8_t *d, int n ) {
	while ( n > 0 ) {
		int b = p->raw / BLOCK, at = p->raw % BLOCK, k = BLOCK - at < n ? BLOCK - at : n;
		if ( b >= BLOCKS || ( !p->block[b] && !( p->block[b] = malloc( BLOCK ) ) ) ) {
			return 0;
		}
		memcpy( p->block[b] + at, d, k );
		p->raw += k;
		d += k;
		n -= k;
	}
	return 1;
}
static void plainRead( const plain_t *p, uint32_t at, uint8_t *d, int n ) {
	while ( n > 0 ) {
		int from = at % BLOCK, k = BLOCK - from < n ? BLOCK - from : n;
		memcpy( d, p->block[at / BLOCK] + from, k );
		at += k;
		d += k;
		n -= k;
	}
}
static pack_t *packFile( void ) {       // with room for the packed_t
	pack_t *p = packStart();
	unsigned i;
	for ( i = 0; p && i < sizeof( packed_t ); i++ ) {
		putByte( p, 0 );
	}
	return p;
}
static uint8_t *packFileEnd( pack_t *p, uint32_t raw, uint32_t sum, int *size ) {
	packed_t h = { MAGIC, raw, sum };
	uint8_t *d = NULL;
	packEnd( p );
	if ( p->failed ) {
		free( p->out );
	} else {
		if ( !( d = realloc( p->out, p->size ) ) ) {
			d = p->out;
		}
		memcpy( d, &h, sizeof( h ) );
		*size = p->size;
	}
	free( p );
	return d;
}
/* packs the first bytes of a plain_t; NULL: no memory */
static pack_t *packPlain( const plain_t *q, uint32_t raw, uint32_t *sum ) {
	pack_t *p = packFile();
	uint32_t at, k;
	*sum = 2166136261u;
	for ( at = 0; p && at < raw; at += k ) {
		k = raw - at < BLOCK ? raw - at : BLOCK;
		packWrite( p, q->block[at / BLOCK], k );
		*sum = sumOf( *sum, q->block[at / BLOCK], k );
	}
	return p;
}
/* for the thread, with the lock */
static void packSaved( save_t *s ) {
	if ( s->data && s->plain && !s->users && strcasecmp( s->key, "temp.svg" ) ) {
		uint32_t sum, raw = ( (plain_t *)s->data )->raw;
		pack_t *p = packPlain( (plain_t *)s->data, raw, &sum );
		int size;
		uint8_t *d = p ? packFileEnd( p, raw, sum, &size ) : NULL;
		if ( d ) {                  // else later
			freeData( s->data, 1 );
			s->data = d;
			s->size = size;
			s->plain = 0;
		}
	}
}
/* takes over data; 0 when there is no place */
static int store( const char *key, uint8_t *data, int size, int plain, int toCard ) {
	save_t *s;
	int i;
	LOCK();
	s = find( key );
	for ( i = 0; !s && i < SAVES; i++ ) {
		if ( !saves[i].data ) {
			s = &saves[i];
		}
	}
	if ( !s || s->users ) {
		UNLOCK();
		freeData( data, plain );
		return 0;
	}
	freeData( s->data, s->plain );
	if ( s->key != key ) {
		snprintf( s->key, KEY, "%s", key );
	}
	s->data = data;
	s->size = size;
	s->plain = plain;
	s->toCard = toCard;
	s->offCard = 0;
	UNLOCK();
	return 1;
}

/* ---- as files of the C library */
typedef struct {
	char key[KEY];
	pack_t *p;                  // writing: one of these two
	plain_t *w;
	uint32_t raw, sum;
	save_t *s;
	unpack_t u;
	uint32_t at, size, want;
	int writing, failed;
} stream_t;

static ssize_t streamWrite( void *c, const char *d, size_t n ) {
	stream_t *f = c;
	if ( f->w ) {
		if ( plainWrite( f->w, (const uint8_t *)d, n ) ) {
			f->raw += n;
			return n;
		}
		f->p = packPlain( f->w, f->raw, &f->sum );      // no memory left: so pack at once
		freeData( (uint8_t *)f->w, 1 );
		f->w = NULL;
		if ( !f->p ) {
			f->failed = 1;
		}
	}
	if ( f->failed ) {
		return 0;
	}
	packWrite( f->p, (const uint8_t *)d, n );
	f->sum = sumOf( f->sum, (const uint8_t *)d, n );
	f->raw += n;
	return f->p->failed ? 0 : (ssize_t)n;
}
static ssize_t streamRead( void *c, char *d, size_t n ) {
	stream_t *f = c;
	if ( f->s->plain ) {
		if ( n > f->size - f->want ) {
			n = f->size - f->want;
		}
		plainRead( (plain_t *)f->s->data, f->want, (uint8_t *)d, n );
		f->want += n;
		return n;
	}
	if ( f->want != f->at ) {
		if ( f->want < f->at ) {
			unpackStart( &f->u, f->s->data + sizeof( packed_t ), f->s->size - sizeof( packed_t ) );
			f->at = 0;
		}
		unpackRead( &f->u, NULL, f->want - f->at );
		f->at = f->want;
	}
	if ( n > f->size - f->at ) {
		n = f->size - f->at;
	}
	unpackRead( &f->u, (uint8_t *)d, n );
	f->at = f->want = f->at + n;
	return n;
}
static int streamSeek( void *c, saveOffset_t *to, int how ) {
	stream_t *f = c;
	int64_t t = *to + ( how == SEEK_CUR ? ( f->writing ? f->raw : f->want ) : how == SEEK_END ? ( f->writing ? f->raw : f->size ) : 0 );
	if ( t < 0 || ( f->writing ? t != f->raw : t > f->size ) ) {
		return -1;
	}
	f->want = t;
	*to = t;
	return 0;
}
static int streamClose( void *c ) {
	stream_t *f = c;
	int ok = 1;
	if ( f->w ) {
		ok = store( f->key, (uint8_t *)f->w, f->raw, 1, forCard( f->key ) );
	} else if ( f->p ) {
		int size;
		uint8_t *d = packFileEnd( f->p, f->raw, f->sum, &size );
		ok = d && store( f->key, d, size, 0, forCard( f->key ) );
	} else if ( f->writing ) {
		ok = 0;
	} else {
		f->s->users--;
	}
	free( f );
	return ok ? 0 : -1;
}

/* 0: this is no saved game */
#ifdef __DREAMCAST__
int RT_HeapLeft( void );
#else
static int heapLeft = 1 << 30;
#define RT_HeapLeft() heapLeft
#endif
#define PLAIN_KB 650           // 200 KB for it, 160 KB for packing it, the rest for others
int RT_SaveOpen( const char *path, const char *mode, FILE **out ) {
	const char *key = keyOf( path );
	cookie_io_functions_t io = { 0 };
	stream_t *f;
	*out = NULL;
	if ( !key ) {
		return 0;
	}
	if ( !( f = calloc( 1, sizeof( *f ) ) ) ) {
		return 1;
	}
	snprintf( f->key, KEY, "%s", key );
	io.seek = streamSeek;
	io.close = streamClose;
	if ( mode[0] == 'r' ) {
		packed_t h;
		LOCK();
		if ( ( f->s = find( key ) ) ) {
			f->s->users++;
		}
		UNLOCK();
		if ( !f->s ) {
			free( f );
			return 1;
		}
		if ( f->s->plain ) {
			f->size = f->s->size;
		} else {
			memcpy( &h, f->s->data, sizeof( h ) );
			f->size = h.raw;
			unpackStart( &f->u, f->s->data + sizeof( h ), f->s->size - sizeof( h ) );
		}
		io.read = streamRead;
	} else {
		f->writing = 1;
		f->sum = 2166136261u;
		if ( RT_HeapLeft() > PLAIN_KB * 1024 ) {
			f->w = calloc( 1, sizeof( plain_t ) );
		}
		if ( !f->w && !( f->p = packFile() ) ) {
			free( f );
			return 1;
		}
		io.write = streamWrite;
	}
	if ( !( *out = fopencookie( f, mode[0] == 'r' ? "rb" : "wb", io ) ) ) {
		streamClose( f );
	}
	return 1;
}
int RT_SaveRename( const char *from, const char *to ) {
	const char *a = keyOf( from ), *b = keyOf( to );
	save_t *s;
	uint8_t *d;
	int n, plain;
	if ( !a || !b ) {
		return rename( from, to );
	}
	LOCK();
	s = find( a );
	if ( !s || s->users ) {
		UNLOCK();
		return -1;
	}
	d = s->data;
	n = s->size;
	plain = s->plain;
	s->data = NULL;
	s->toCard = 0;
	UNLOCK();
	return store( b, d, n, plain, forCard( b ) ) ? 0 : -1;
}
int RT_SaveRemove( const char *path ) {
	const char *key = keyOf( path );
	save_t *s;
	int ok = -1;
	if ( !key ) {
		return remove( path );
	}
	LOCK();
	s = find( key );
	if ( s && !s->users ) {
		freeData( s->data, s->plain );
		s->data = NULL;
		s->toCard = 0;
		s->offCard = forCard( key );
		ok = 0;
	}
	UNLOCK();
	return ok;
}
/* names in a folder of saved games; returns -1 when it is none */
int RT_SaveList( const char *dir, const char *ext, const char **names, int max ) {
	const char *k = strstr( dir, "/save" );
	char start[KEY];
	int i, n = 0, len;
#ifndef __DREAMCAST__
	if ( !folder() ) {
		return -1;
	}
#endif
	if ( !k || ( k[5] && k[5] != '/' ) ) {
		return -1;
	}
	k += k[5] ? 6 : 5;
	len = snprintf( start, KEY, "%s", k );
	if ( len >= KEY - 1 || !strstr( ext, "svg" ) ) {
		return 0;
	}
	if ( len && start[len - 1] != '/' ) {
		strcpy( start + len++, "/" );
	}
	for ( i = 0; i < SAVES && n < max; i++ ) {
		if ( saves[i].data && strcasecmp( saves[i].key, RT_SETTINGS ) && !strncasecmp( saves[i].key, start, len ) && !strchr( saves[i].key + len, '/' ) ) {
			names[n++] = saves[i].key + len;
		}
	}
	return n;
}
static int good( const uint8_t *d, int size ) {
	packed_t h;
	unpack_t *u;
	uint8_t part[256];
	uint32_t s = 2166136261u, at;
	if ( size < (int)sizeof( h ) ) {
		return 0;
	}
	memcpy( &h, d, sizeof( h ) );
	if ( h.magic != MAGIC || h.raw > 4u << 20 || !( u = malloc( sizeof( *u ) ) ) ) {
		return 0;
	}
	unpackStart( u, d + sizeof( h ), size - sizeof( h ) );
	for ( at = 0; at < h.raw; ) {
		uint32_t n = h.raw - at < sizeof( part ) ? h.raw - at : sizeof( part ), i;
		unpackRead( u, part, n );
		for ( i = 0; i < n; i++ ) {
			s = ( s ^ part[i] ) * 16777619u;
		}
		at += n;
	}
	free( u );
	return s == h.sum;
}
const char *RT_SaveMessage( void ) {
	if ( !haveMessage ) {
		return NULL;
	}
	haveMessage = 0;
	return message;
}
#define SAY( ... ) ( snprintf( message, sizeof( message ), __VA_ARGS__ ), haveMessage = 1 )

/* ---- the memory card */
#ifdef __DREAMCAST__
static void cardName( char *out, const char *key ) {
	char low[KEY];
	int i;
	for ( i = 0; key[i]; i++ ) {
		low[i] = tolower( (unsigned char)key[i] );
	}
	sprintf( out, "RTCW%07lX", (unsigned long)( checksum( (uint8_t *)low, i ) >> 4 ) );
}
/* a grey stone with a yellow W */
static void icon( vmu_pkg_t *p, uint8_t *bits ) {
	static const uint8_t w[8] = { 0x81, 0x81, 0x81, 0x99, 0x99, 0x5a, 0x66, 0x42 };
	int x, y;
	p->icon_cnt = 1;
	p->icon_pal[1] = 0xf444;
	p->icon_pal[2] = 0xffc2;
	for ( y = 0; y < 32; y++ ) {
		for ( x = 0; x < 32; x++ ) {
			int in = x >= 4 && x < 28 && y >= 4 && y < 28 && ( w[( y - 4 ) / 3] >> ( ( x - 4 ) / 3 ) & 1 );
			bits[y * 16 + x / 2] |= ( in ? 2 : 1 ) << ( x & 1 ? 0 : 4 );
		}
	}
	p->icon_data = bits;
}
static maple_device_t *card( int n ) { return maple_enum_type( n, MAPLE_FUNC_MEMCARD ); }
static int onCard( maple_device_t *d, const char *name ) {
	vmu_dir_t *dir = NULL;
	int n = 0, i, blocks = 0;
	if ( vmufs_readdir( d, &dir, &n ) < 0 ) {
		return -1;
	}
	for ( i = 0; i < n; i++ ) {
		if ( dir[i].filetype && !strncmp( dir[i].filename, name, 11 ) ) {
			blocks = dir[i].filesize;
		}
	}
	free( dir );
	return blocks;
}
/* The game saves at the start of every level. Of these only the last one has to stay. */
static void dropAutosaves( maple_device_t *d, const char *but ) {
	char name[12];
	int i, k;
	for ( i = 0; i < SAVES; i++ ) {
		char key[KEY];
		LOCK();
		k = saves[i].data && !strncmp( saves[i].key, "autosave/", 9 ) && strcasecmp( saves[i].key, but );
		memcpy( key, saves[i].key, KEY );
		UNLOCK();
		if ( k ) {
			cardName( name, key );
			if ( onCard( d, name ) > 0 ) {
				vmufs_delete( d, name );
			}
		}
	}
}
static void writeCard( const char *key, uint8_t *data, int size ) {
	vmu_pkg_t p = { 0 };
	uint8_t bits[512] = { 0 }, *file = NULL;
	char name[12];
	maple_device_t *d;
	int bytes = 0, need, i, pass, done = 0, settings = !strcasecmp( key, RT_SETTINGS );
	cardName( name, key );
	strcpy( p.desc_short, "Wolfenstein" );
	memcpy( p.desc_long, key, strlen( key ) );
	strcpy( p.app_id, "RTCW" );
	icon( &p, bits );
	p.data = data;
	p.data_len = size;
	if ( vmu_pkg_build( &p, &file, &bytes ) < 0 ) {
		return;
	}
	need = ( bytes + 511 ) / 512;
	for ( pass = 0; pass < ( settings ? 1 : 2 ) && !done; pass++ ) {
		for ( i = 0; !done && ( d = card( i ) ); i++ ) {
			int old = onCard( d, name ), room;
			if ( old < 0 ) {
				continue;
			}
			if ( pass ) {
				dropAutosaves( d, key );
			}
			room = vmufs_free_blocks( d );
			if ( room + old >= need && !vmufs_write( d, name, file, bytes, VMUFS_OVERWRITE ) ) {
				SAY( "%s on memory card %c%d (%d blocks)", settings ? "Settings" : "Saved", 'A' + d->port, d->unit, need );
				done = 1;
			}
		}
	}
	if ( !done && !settings ) {
		SAY( card( 0 ) ? "Memory card: %d free blocks are needed. The saved game is lost when switching off"
			 : "No memory card (%d blocks needed). The saved game is lost when switching off", need );
	}
	free( file );
}
static void readCards( void ) {
	maple_device_t *d;
	int i, k, n;
	for ( i = 0; ( d = card( i ) ); i++ ) {
		vmu_dir_t *dir = NULL;
		if ( vmufs_readdir( d, &dir, &n ) < 0 ) {
			continue;
		}
		for ( k = 0; k < n; k++ ) {
			char key[KEY];
			void *file = NULL;
			uint8_t *data;
			vmu_pkg_t p;
			int size;
			if ( !dir[k].filetype || strncmp( dir[k].filename, "RTCW", 4 ) || vmufs_read_dirent( d, &dir[k], &file, &size ) < 0 ) {
				continue;
			}
			if ( !vmu_pkg_parse( file, size, &p ) && good( p.data, p.data_len ) && ( data = malloc( p.data_len ) ) ) {
				memcpy( key, p.desc_long, KEY );
				for ( size = KEY - 1; size >= 0 && ( key[size] == ' ' || !key[size] ); size-- ) {
					key[size] = 0;
				}
				key[KEY - 1] = 0;
				memcpy( data, p.data, p.data_len );
				if ( store( key, data, p.data_len, 0, 0 ) ) {
					printf( "[RT] from the memory card: %s\n", key );
				}
			}
			free( file );
		}
		free( dir );
	}
}
static void *cards( void *unused ) {
	int i;
	for ( ;; ) {
		thd_sleep( 250 );
		for ( i = 0; i < SAVES; i++ ) {
			char key[KEY], name[12];
			uint8_t *copy = NULL;
			int size = 0, gone = 0;
			LOCK();
			packSaved( &saves[i] );
			memcpy( key, saves[i].key, KEY );
			if ( saves[i].data && saves[i].toCard && !saves[i].plain ) {
				size = saves[i].size;
				if ( ( copy = malloc( size ) ) ) {      // else later
					memcpy( copy, saves[i].data, size );
					saves[i].toCard = 0;
				}
			} else if ( !saves[i].data && saves[i].offCard ) {
				gone = 1;
				saves[i].offCard = 0;
			}
			UNLOCK();
			if ( copy ) {
				writeCard( key, copy, size );
				free( copy );
			}
			if ( gone ) {
				maple_device_t *d;
				int k;
				cardName( name, key );
				for ( k = 0; ( d = card( k ) ); k++ ) {
					if ( onCard( d, name ) > 0 ) {
						vmufs_delete( d, name );
					}
				}
			}
		}
	}
	return NULL;
}
void RT_SaveInit( void ) {
	kthread_attr_t a = { .create_detached = 1, .stack_size = 16384, .prio = PRIO_DEFAULT + 1, .label = "cards" };
	readCards();
	thd_create_ex( &a, cards, NULL );
}
void RT_SaveIdle( void ) { }
#else
static void fileName( char *out, int size, const char *key ) {
	char *c;
	int n = snprintf( out, size, "%s/", folder() );
	snprintf( out + n, size - n, "%s", key );
	for ( c = out + n; *c; c++ ) {
		*c = *c == '/' ? '@' : *c;
	}
}
void RT_SaveInit( void ) {
	struct dirent *e;
	DIR *d = folder() ? opendir( folder() ) : NULL;
	while ( d && ( e = readdir( d ) ) ) {
		char path[512], key[KEY], *c;
		uint8_t *data;
		int size;
		FILE *f;
		if ( e->d_name[0] == '.' || strlen( e->d_name ) >= KEY ) {
			continue;
		}
		strcpy( key, e->d_name );
		for ( c = key; *c; c++ ) {
			*c = *c == '@' ? '/' : *c;
		}
		fileName( path, sizeof( path ), key );
		if ( !( f = fopen( path, "rb" ) ) ) {
			continue;
		}
		data = malloc( 1 << 20 );
		size = fread( data, 1, 1 << 20, f );
		fclose( f );
		if ( good( data, size ) ) {
			store( key, data, size, 0, 0 );
			printf( "[RT] from the memory card: %s\n", key );
		} else {
			printf( "[RT] %s is damaged\n", path );
			free( data );
		}
	}
	if ( d ) {
		closedir( d );
	}
}
void RT_SaveIdle( void ) {
	int i;
	for ( i = 0; i < SAVES; i++ ) {
		char path[512];
		FILE *f;
		packSaved( &saves[i] );
		if ( saves[i].data && saves[i].toCard && !saves[i].plain ) {
			saves[i].toCard = 0;
			fileName( path, sizeof( path ), saves[i].key );
			if ( ( f = fopen( path, "wb" ) ) ) {
				fwrite( saves[i].data, 1, saves[i].size, f );
				fclose( f );
				SAY( "Saved: %s (%d KB)", saves[i].key, saves[i].size / 1024 );
			}
		} else if ( !saves[i].data && saves[i].offCard ) {
			saves[i].offCard = 0;
			fileName( path, sizeof( path ), saves[i].key );
			remove( path );
		}
	}
}
#endif

#ifdef RT_SAVE_TEST
/* cc -DRT_SAVE_TEST rt_save.c && ./a.out FILE... : packs, unpacks in uneven steps, compares */
int main( int argc, char **argv ) {
	int i, way, bad = 0;
	setenv( "RT_SAVES", "/nonexistent", 1 );
	for ( i = 1; i < argc; i++ ) for ( way = 0; way < 3; way++ ) {      // packed at once, later, never before reading
		FILE *f = fopen( argv[i], "rb" ), *g;
		static uint8_t a[1 << 22], b[1 << 22];
		int n = fread( a, 1, sizeof( a ), f ), at = 0, k, step = 1;
		fclose( f );
		heapLeft = way ? 1 << 30 : 0;
		RT_SaveOpen( "x/save/t.svg", "wb", &g );
		for ( at = 0; at < n; at += k, step = step * 7 % 9973 ) {
			k = step < n - at ? step : n - at;
			fwrite( a + at, 1, k, g );
		}
		k = fclose( g );
		if ( way == 1 ) {
			packSaved( find( "t.svg" ) );
		}
		RT_SaveOpen( "x/save/t.svg", "rb", &g );
		fseek( g, 0, SEEK_END );
		k |= ftell( g ) != n;
		fseek( g, 0, SEEK_SET );
		k |= fread( b, 1, sizeof( b ), g ) != (size_t)n || memcmp( a, b, n );
		if ( n > 5000 ) {
			fseek( g, n / 3, SEEK_SET );
			k |= fread( b, 1, 5000, g ) != 5000 && n / 3 >= 5000;
			k |= memcmp( a + n / 3, b, n / 3 < 5000 ? n / 3 : 5000 );
		}
		fclose( g );
		packSaved( find( "t.svg" ) );
		k |= !good( find( "t.svg" )->data, find( "t.svg" )->size );
		printf( "%s %d %8d -> %7d %s\n", k ? "FAIL" : "ok  ", way, n, find( "t.svg" )->size, argv[i] );
		bad |= k != 0;
	}
	return bad;
}
#endif
