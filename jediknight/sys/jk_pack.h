/* Packs saved games: matches in the last few KB and an adaptive range coder. Made for little memory:
 * 33 KB while packing, 14 KB while reading. GPL-2.0-or-later. */
#ifndef JK_PACK_H
#define JK_PACK_H
#include <stdint.h>
#include <string.h>

enum { PACK_WINDOW = 8192, PACK_CHUNK = 2048, PACK_HASH = 1024, PACK_MIN = 3, PACK_MAX = PACK_MIN + 255, PACK_TRIES = 24 };

typedef struct {                /* chances for a 0, of 4096 */
	uint16_t match[3], again[3], literal[5][256], length[2][256], high[2][64], low[128];
} packModel_t;
typedef struct {
	packModel_t m;
	void ( *put )( void *to, uint8_t b );
	void *to;
	uint64_t low;
	uint32_t range, held;       /* held: bytes that a carry could still change */
	uint8_t cache;
	int state, dist;
	int have, done;             /* in data[] */
	uint32_t base;              /* position of data[0] */
	uint32_t words;             /* where numbers of 4 bytes began, 0: none */
	uint8_t data[PACK_WINDOW + PACK_CHUNK];
	uint16_t head[PACK_HASH], prev[PACK_WINDOW];    /* the low bits of a position */
} pack_t;
typedef struct {
	packModel_t m;
	int ( *get )( void *from );
	void *from;
	uint32_t range, code, at, words;
	int state, dist, left;
	uint8_t ring[PACK_WINDOW];
} unpack_t;

static void packModel( packModel_t *m ) {
	uint16_t *p = (uint16_t *)m;
	for ( unsigned i = 0; i < sizeof( *m ) / 2; i++ ) { p[i] = 2048; }
}
static void packShift( pack_t *p ) {
	if ( (uint32_t)p->low < 0xff000000u || ( p->low >> 32 ) ) {
		const uint8_t carry = (uint8_t)( p->low >> 32 );
		uint8_t b = p->cache;
		for ( ; p->held; p->held-- ) {
			p->put( p->to, (uint8_t)( b + carry ) );
			b = 0xff;
		}
		p->cache = (uint8_t)( p->low >> 24 );
	}
	p->held++;
	p->low = ( p->low & 0xffffff ) << 8;
}
static void packBit( pack_t *p, uint16_t *c, int bit ) {
	const uint32_t part = ( p->range >> 12 ) * *c;
	if ( bit ) {
		p->low += part;
		p->range -= part;
		*c -= *c >> 4;
	} else {
		p->range = part;
		*c += ( 4096 - *c ) >> 4;
	}
	while ( p->range < 1u << 24 ) {
		p->range <<= 8;
		packShift( p );
	}
}
static void packTree( pack_t *p, uint16_t *t, int bits, int v ) {
	int n = 1;
	while ( bits-- ) {
		const int b = v >> bits & 1;
		packBit( p, t + n, b );
		n = n * 2 + b;
	}
}
static void packStart( pack_t *p, void ( *put )( void *, uint8_t ), void *to ) {
	memset( p, 0, sizeof( *p ) );
	packModel( &p->m );
	p->put = put;
	p->to = to;
	p->range = 0xffffffffu;
	p->base = 1;                /* so that 0 in head[] is far away or wrong, both are checked */
}
static int packHash( const uint8_t *d ) { return ( ( d[0] | d[1] << 8 | (uint32_t)d[2] << 16 ) * 2654435761u ) >> 22; }
static int packSame( const uint8_t *a, const uint8_t *b, int max ) {
	int n = 0;
	while ( n < max && a[n] == b[n] ) { n++; }
	return n;
}
static void packSome( pack_t *p ) {
	while ( p->done < p->have ) {
		const uint8_t *d = p->data + p->done;
		const int left = p->have - p->done, max = left < PACK_MAX ? left : PACK_MAX;
		int best = 0, dist = 0, again = 0, n, i;
		if ( p->dist && p->dist <= p->done && ( n = packSame( d, d - p->dist, max ) ) >= PACK_MIN ) {
			best = n;
			dist = p->dist;
			again = 1;
		}
		if ( left >= PACK_MIN && best < 64 ) {
			const uint32_t pos = p->base + p->done;
			uint32_t c = p->head[packHash( d )];
			int before = 0;
			for ( i = 0; i < PACK_TRIES; i++ ) {
				const int o = (int)( ( pos - c ) & 0xffff );
				if ( o <= before || o > PACK_WINDOW - PACK_MAX || o > p->done ) { break; }
				n = packSame( d, d - o, max );
				if ( n > best + again && !( n == PACK_MIN && o > 1024 ) ) {     /* another distance costs more */
					best = n;
					dist = o;
					again = 0;
				}
				before = o;
				c = p->prev[c & ( PACK_WINDOW - 1 )];
			}
		}
		if ( best >= PACK_MIN ) {
			packBit( p, &p->m.match[p->state], 1 );
			packBit( p, &p->m.again[p->state], again );
			packTree( p, p->m.length[again], 8, best - PACK_MIN );
			if ( !again ) {
				packTree( p, p->m.high[best > 5], 6, dist >> 7 );
				packTree( p, p->m.low, 7, dist & 127 );
			}
			p->dist = dist;
			p->state = 1 + again;
			n = best;
		} else {
			packBit( p, &p->m.match[p->state], 0 );
			packTree( p, p->m.literal[p->words ? 1 + ( ( p->base + p->done - p->words ) & 3 ) : 0], 8, *d );
			p->state = 0;
			n = 1;
		}
		for ( i = 0; i < n; i++ ) {
			if ( p->done + i + PACK_MIN <= p->have ) {
				const int h = packHash( d + i ), pos = p->base + p->done + i;
				p->prev[pos & ( PACK_WINDOW - 1 )] = p->head[h];
				p->head[h] = (uint16_t)pos;
			}
		}
		p->done += n;
	}
	if ( p->have > PACK_WINDOW ) {
		const int gone = p->have - PACK_WINDOW;
		memmove( p->data, p->data + gone, PACK_WINDOW );
		p->have = p->done = PACK_WINDOW;
		p->base += gone;
	}
}
static void packWrite( pack_t *p, const void *from, int n ) {
	const uint8_t *d = (const uint8_t *)from;
	while ( n > 0 ) {
		int k = (int)sizeof( p->data ) - p->have;
		k = k > n ? n : k;
		memcpy( p->data + p->have, d, k );
		p->have += k;
		d += k;
		n -= k;
		if ( p->have == (int)sizeof( p->data ) ) { packSome( p ); }
	}
}
/* numbers of 4 bytes, packed by themselves */
static void packWords( pack_t *p, const uint32_t *d, int n ) {
	packSome( p );
	p->words = p->base + p->done;
	packWrite( p, d, n * 4 );
	packSome( p );
	p->words = 0;
}
static void packEnd( pack_t *p ) {
	packSome( p );
	for ( int i = 0; i < 5; i++ ) { packShift( p ); }
}

static void unpackStart( unpack_t *u, int ( *get )( void * ), void *from ) {
	memset( u, 0, sizeof( *u ) );
	packModel( &u->m );
	u->get = get;
	u->from = from;
	u->range = 0xffffffffu;
	u->at = 1;
	for ( int i = 0; i < 4; i++ ) { u->code = u->code << 8 | (uint8_t)get( from ); }
}
static int unpackBit( unpack_t *u, uint16_t *c ) {
	const uint32_t part = ( u->range >> 12 ) * *c;
	const int bit = u->code >= part;
	if ( bit ) {
		u->code -= part;
		u->range -= part;
		*c -= *c >> 4;
	} else {
		u->range = part;
		*c += ( 4096 - *c ) >> 4;
	}
	while ( u->range < 1u << 24 ) {
		u->range <<= 8;
		u->code = u->code << 8 | (uint8_t)u->get( u->from );
	}
	return bit;
}
static int unpackTree( unpack_t *u, uint16_t *t, int bits ) {
	int n = 1;
	for ( int i = 0; i < bits; i++ ) { n = n * 2 + unpackBit( u, t + n ); }
	return n - ( 1 << bits );
}
static void unpackRead( unpack_t *u, void *to, int n ) {
	uint8_t *out = (uint8_t *)to, b;
	while ( n > 0 ) {
		if ( !u->left ) {
			if ( !unpackBit( u, &u->m.match[u->state] ) ) {
				b = (uint8_t)unpackTree( u, u->m.literal[u->words ? 1 + ( ( u->at - u->words ) & 3 ) : 0], 8 );
				u->ring[u->at++ & ( PACK_WINDOW - 1 )] = b;
				u->state = 0;
				*out++ = b;
				n--;
				continue;
			}
			const int again = unpackBit( u, &u->m.again[u->state] );
			u->left = unpackTree( u, u->m.length[again], 8 ) + PACK_MIN;
			if ( !again ) {
				const int high = unpackTree( u, u->m.high[u->left > 5], 6 );
				u->dist = high << 7 | unpackTree( u, u->m.low, 7 );
			}
			u->state = 1 + again;
		}
		for ( ; u->left && n > 0; u->left--, n-- ) {
			b = u->ring[( u->at - u->dist ) & ( PACK_WINDOW - 1 )];
			u->ring[u->at++ & ( PACK_WINDOW - 1 )] = b;
			*out++ = b;
		}
	}
}
static void unpackWords( unpack_t *u, uint32_t *d, int n ) {
	u->words = u->at;
	unpackRead( u, d, n * 4 );
	u->words = 0;
}
#endif
