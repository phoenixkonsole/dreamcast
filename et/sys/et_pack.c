/* Packing of data in memory, from the port of Return to Castle Wolfenstein. GPL-3.0-or-later. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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
