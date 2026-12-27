/* Real .xz files (LZMA2, CRC32) for saved games, small enough for the Dreamcast: the packer needs about
 * 260 KB while it works, the way back nothing but the result. `xz -d` opens what it makes. Written after
 * the description of the format (xz-file-format.txt, public domain). GPL-3.0-or-later. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define XZ_WINDOW 65536u
#define XZ_CHUNK 60000          /* packed never more than the 64 KB a part may have */
#define XZ_NICE 64
#define XZ_TOP ( 1u << 24 )
typedef struct { uint16_t choice[2], low[4][8], mid[4][8], high[256]; } xzLen_t;
typedef struct {
	uint16_t match[12][4], rep[12], rep0[12], rep1[12], rep2[12], longRep[12][4];
	uint16_t slot[4][64], spec[128], align[16], literal[8][768];
	xzLen_t len, again;
	int state;
	uint32_t dist[4];
} xzModel_t;

static uint32_t xzCrc( const uint8_t *p, int n ) {
	uint32_t c = ~0u;
	int k;
	while ( n-- > 0 ) {
		c ^= *p++;
		for ( k = 0; k < 8; k++ ) { c = c >> 1 ^ ( c & 1 ? 0xedb88320u : 0 ); }
	}
	return ~c;
}
static void xzModelInit( xzModel_t *m ) {
	uint16_t *p = (uint16_t *)m;
	int i;
	for ( i = 0; i < (int)( offsetof( xzModel_t, state ) / 2 ); i++ ) { p[i] = 1024; }
	m->state = 0;
	memset( m->dist, 0, sizeof( m->dist ) );
}
static void xzPut32( uint8_t *o, uint32_t v ) { o[0] = v; o[1] = v >> 8; o[2] = v >> 16; o[3] = v >> 24; }
static uint32_t xzGet32( const uint8_t *o ) { return o[0] | o[1] << 8 | o[2] << 16 | (uint32_t)o[3] << 24; }

/* ---- packing */
typedef struct {
	xzModel_t m;
	uint8_t *out;
	int at, room, full;
	uint64_t low;
	uint32_t range, pending;
	uint8_t cache;
	uint32_t head[16384];
	uint32_t prev[XZ_WINDOW / 2];       /* two of 16 bits each: how far back the one before is */
} xzPack_t;
static void xzByte( xzPack_t *p, uint8_t b ) {
	if ( p->at < p->room ) { p->out[p->at++] = b; } else { p->full = 1; }
}
static void xzShift( xzPack_t *p ) {
	if ( (uint32_t)p->low < 0xff000000u || p->low >> 32 ) {
		uint8_t carry = p->low >> 32, b = p->cache;
		do { xzByte( p, b + carry ); b = 0xff; } while ( --p->pending );
		p->cache = p->low >> 24;
	}
	p->pending++;
	p->low = (uint32_t)p->low << 8;
}
static void xzBit( xzPack_t *p, uint16_t *q, int bit ) {
	uint32_t bound = ( p->range >> 11 ) * *q;
	if ( bit ) {
		p->low += bound;
		p->range -= bound;
		*q -= *q >> 5;
	} else {
		p->range = bound;
		*q += ( 2048 - *q ) >> 5;
	}
	while ( p->range < XZ_TOP ) { p->range <<= 8; xzShift( p ); }
}
static void xzTree( xzPack_t *p, uint16_t *q, int bits, int v ) {
	int n = 1;
	while ( bits-- ) { int b = v >> bits & 1; xzBit( p, q + n, b ); n = n * 2 + b; }
}
static void xzTreeBack( xzPack_t *p, uint16_t *q, int bits, uint32_t v ) {
	int n = 1;
	while ( bits-- ) { int b = v & 1; v >>= 1; xzBit( p, q + n, b ); n = n * 2 + b; }
}
static void xzLength( xzPack_t *p, xzLen_t *l, int n, int pos ) {
	n -= 2;
	xzBit( p, &l->choice[0], n >= 8 );
	if ( n < 8 ) { xzTree( p, l->low[pos], 3, n ); return; }
	xzBit( p, &l->choice[1], n >= 16 );
	if ( n < 16 ) { xzTree( p, l->mid[pos], 3, n - 8 ); } else { xzTree( p, l->high, 8, n - 16 ); }
}
static void xzLiteral( xzPack_t *p, const uint8_t *d, int i ) {
	xzModel_t *m = &p->m;
	uint16_t *q = m->literal[i ? d[i - 1] >> 5 : 0];
	int n = 1, c = d[i];
	xzBit( p, &m->match[m->state][i & 3], 0 );
	if ( m->state >= 7 ) {
		int was = d[i - m->dist[0] - 1], k = 256;
		do {
			int b = c >> 7 & 1, w;
			was <<= 1;
			w = was & k;
			xzBit( p, q + k + w + n, b );
			n = n * 2 + b;
			c <<= 1;
			k &= b ? w : ~w;
		} while ( n < 256 );
	} else {
		do { int b = c >> 7 & 1; xzBit( p, q + n, b ); n = n * 2 + b; c <<= 1; } while ( n < 256 );
	}
	m->state = m->state < 4 ? 0 : m->state < 10 ? m->state - 3 : m->state - 6;
}
static void xzRep( xzPack_t *p, int which, int n, int i ) {
	xzModel_t *m = &p->m;
	int s = m->state, k;
	uint32_t d = m->dist[which];
	xzBit( p, &m->match[s][i & 3], 1 );
	xzBit( p, &m->rep[s], 1 );
	xzBit( p, &m->rep0[s], which != 0 );
	if ( !which ) {
		xzBit( p, &m->longRep[s][i & 3], n != 1 );
		if ( n == 1 ) { m->state = s < 7 ? 9 : 11; return; }
	} else {
		xzBit( p, &m->rep1[s], which != 1 );
		if ( which > 1 ) { xzBit( p, &m->rep2[s], which != 2 ); }
	}
	for ( k = which; k; k-- ) { m->dist[k] = m->dist[k - 1]; }
	m->dist[0] = d;
	xzLength( p, &m->again, n, i & 3 );
	m->state = s < 7 ? 8 : 11;
}
static void xzMatch( xzPack_t *p, uint32_t d, int n, int i ) {
	xzModel_t *m = &p->m;
	int s = m->state, group = n < 6 ? n - 2 : 3, slot = d;
	xzBit( p, &m->match[s][i & 3], 1 );
	xzBit( p, &m->rep[s], 0 );
	xzLength( p, &m->len, n, i & 3 );
	if ( d >= 4 ) {
		int top = 31 - __builtin_clz( d );
		slot = top * 2 | ( d >> ( top - 1 ) & 1 );
	}
	xzTree( p, m->slot[group], 6, slot );
	if ( slot >= 4 ) {
		int bits = ( slot >> 1 ) - 1;
		uint32_t base = ( 2u | ( slot & 1 ) ) << bits, rest = d - base;
		if ( slot < 14 ) {
			xzTreeBack( p, m->spec + base - slot, bits, rest );
		} else {
			int k;
			for ( k = bits - 1; k >= 4; k-- ) {
				p->range >>= 1;
				if ( rest >> k & 1 ) { p->low += p->range; }
				while ( p->range < XZ_TOP ) { p->range <<= 8; xzShift( p ); }
			}
			xzTreeBack( p, m->align, 4, rest & 15 );
		}
	}
	m->dist[3] = m->dist[2];
	m->dist[2] = m->dist[1];
	m->dist[1] = m->dist[0];
	m->dist[0] = d;
	m->state = s < 7 ? 7 : 10;
}
static int xzSame( const uint8_t *a, const uint8_t *b, int most ) {
	int n = 0;
	while ( n < most && a[n] == b[n] ) { n++; }
	return n;
}
static uint32_t xzHash( const uint8_t *d ) { return ( ( d[0] | d[1] << 8 | d[2] << 16 ) * 2654435761u ) >> 18; }
/* the best way to go on at i; *what: 0 to 3 a repeated distance, else distance + 4. Enters i into the chains */
static int xzFind( xzPack_t *p, const uint8_t *d, int i, int end, uint32_t *what, int tries ) {
	uint16_t *prev = (uint16_t *)p->prev;
	int most = end - i > 273 ? 273 : end - i, best = 0, k, repeated = 0, by = 0;
	uint32_t h, at;
	for ( k = 0; k < 4; k++ ) {
		uint32_t dist = p->m.dist[k];
		if ( dist < (uint32_t)i ) {
			int n = xzSame( d + i, d + i - dist - 1, most );
			if ( n > repeated ) { repeated = n; by = k; }
		}
	}
	if ( end - i >= 3 ) {
		uint32_t dist = 0;
		h = xzHash( d + i );
		at = p->head[h];
		p->head[h] = i + 1;
		prev[i & ( XZ_WINDOW - 1 )] = at && i + 1 - at < XZ_WINDOW ? i + 1 - at : 0;
		for ( at = i, k = 0; k < tries; k++ ) {
			uint32_t back = prev[at & ( XZ_WINDOW - 1 )];
			int n;
			dist += back;
			if ( !back || dist >= XZ_WINDOW ) { break; }
			at -= back;
			if ( best && d[at + best] != d[i + best] ) { continue; }
			n = xzSame( d + i, d + at, most );
			if ( n > best && ( n > 3 || dist < 4096 ) ) {
				best = n;
				*what = dist + 3;
				if ( n >= XZ_NICE || n == most ) { break; }
			}
		}
	}
	if ( best < 3 ) { best = 0; }
	/* a known distance costs next to nothing */
	if ( repeated >= 2 && ( repeated + 1 >= best || ( repeated + 2 >= best && *what > 512 + 3 ) || ( repeated + 3 >= best && *what > 32768 + 3 ) ) ) {
		*what = by;
		return repeated;
	}
	return best;
}
static int xzNumber( uint8_t *o, uint32_t v ) {
	int n = 0;
	for ( ; v >= 128; v >>= 7 ) { o[n++] = v | 128; }
	o[n++] = v;
	return n;
}
/* size of the .xz file in out, or -1 */
static int xzPack( const uint8_t *d, int size, uint8_t *out, int room ) {
	static const uint8_t start[24] = { 0xfd, '7', 'z', 'X', 'Z', 0, 0, 1, 0, 0, 0, 0, 2, 0, 0x21, 1, 8 };
	xzPack_t *p;
	uint8_t index[24] = { 0, 1 };
	int i = 0, first = 1, n, packed, ahead = 0;
	uint32_t what = 0;
	if ( room < 96 || size < 1 || !( p = malloc( sizeof( *p ) ) ) ) { return -1; }
	memset( p->head, 0, sizeof( p->head ) );
	xzModelInit( &p->m );
	p->out = out;
	p->room = room - 48;
	p->full = 0;
	memcpy( out, start, 24 );
	xzPut32( out + 8, xzCrc( out + 6, 2 ) );
	xzPut32( out + 20, xzCrc( out + 12, 8 ) );
	p->at = 24;
	while ( i < size && !p->full ) {
		int from = i, end = size - i > XZ_CHUNK ? i + XZ_CHUNK : size, top = p->at, bytes;
		p->at += first ? 6 : 5;
		p->low = 0;
		p->range = ~0u;
		p->pending = 1;
		p->cache = 0;
		ahead = 0;
		while ( i < end && !p->full ) {
			uint32_t next;
			n = ahead ? ahead : xzFind( p, d, i, end, &what, 48 );
			ahead = 0;
			if ( n >= 2 ) {
				if ( n < XZ_NICE && i + 1 < end ) {     /* perhaps one letter more is worth it */
					int k = xzFind( p, d, i + 1, end, &next, 48 );
					if ( k > n + 1 || ( k > n && !( what < 4 && next >= 4 ) ) || ( k == n && k >= 3 && next < 4 && what >= 4 ) ) {
						xzLiteral( p, d, i++ );
						ahead = k;
						what = next;
						continue;
					}
					ahead = 1;
				}
				if ( what < 4 ) { xzRep( p, what, n, i ); } else { xzMatch( p, what - 4, n, i ); }
				{
					int k = 1 + ahead;
					uint32_t none;
					for ( ; k < n; k++ ) { xzFind( p, d, i + k, end, &none, 0 ); }
				}
				ahead = 0;
				i += n;
			} else if ( p->m.dist[0] < (uint32_t)i && d[i] == d[i - p->m.dist[0] - 1] ) {
				xzRep( p, 0, 1, i++ );
			} else {
				xzLiteral( p, d, i++ );
			}
		}
		for ( n = 0; n < 5; n++ ) { xzShift( p ); }
		if ( p->full ) { break; }
		bytes = p->at - top - ( first ? 6 : 5 );
		n = i - from - 1;
		out[top] = ( first ? 0xe0 : 0x80 ) | n >> 16;
		out[top + 1] = n >> 8;
		out[top + 2] = n;
		out[top + 3] = ( bytes - 1 ) >> 8;
		out[top + 4] = bytes - 1;
		if ( first ) { out[top + 5] = 2 * 45 + 3; }     /* pb 2, lp 0, lc 3 */
		first = 0;
	}
	n = p->at;
	i = p->full;
	free( p );
	if ( i ) { return -1; }
	out[n++] = 0;
	packed = n - 12 + 4;
	while ( n & 3 ) { out[n++] = 0; }
	xzPut32( out + n, xzCrc( d, size ) );
	n += 4;
	i = 2;
	i += xzNumber( index + i, packed );
	i += xzNumber( index + i, size );
	while ( i & 3 ) { index[i++] = 0; }
	xzPut32( index + i, xzCrc( index, i ) );
	i += 4;
	memcpy( out + n, index, i );
	n += i;
	xzPut32( out + n + 4, i / 4 - 1 );
	out[n + 8] = 0;
	out[n + 9] = 1;
	xzPut32( out + n, xzCrc( out + n + 4, 6 ) );
	out[n + 10] = 'Y';
	out[n + 11] = 'Z';
	return n + 12;
}

/* ---- and back. Nothing in the file is trusted. */
typedef struct { const uint8_t *in, *end; uint32_t range, code; int bad; } xzRead_t;
static void xzMore( xzRead_t *r ) {
	if ( r->range < XZ_TOP ) {
		r->range <<= 8;
		if ( r->in < r->end ) { r->code = r->code << 8 | *r->in++; } else { r->code <<= 8; r->bad = 1; }
	}
}
static int xzGet( xzRead_t *r, uint16_t *q ) {
	uint32_t bound;
	xzMore( r );
	bound = ( r->range >> 11 ) * *q;
	if ( r->code < bound ) {
		r->range = bound;
		*q += ( 2048 - *q ) >> 5;
		return 0;
	}
	r->range -= bound;
	r->code -= bound;
	*q -= *q >> 5;
	return 1;
}
static int xzGetTree( xzRead_t *r, uint16_t *q, int bits ) {
	int n = 1, k = bits;
	while ( k-- ) { n = n * 2 + xzGet( r, q + n ); }
	return n - ( 1 << bits );
}
static uint32_t xzGetBack( xzRead_t *r, uint16_t *q, int bits ) {
	int n = 1, k;
	uint32_t v = 0;
	for ( k = 0; k < bits; k++ ) { int b = xzGet( r, q + n ); n = n * 2 + b; v |= (uint32_t)b << k; }
	return v;
}
static int xzGetLength( xzRead_t *r, xzLen_t *l, int pos ) {
	if ( !xzGet( r, &l->choice[0] ) ) { return 2 + xzGetTree( r, l->low[pos], 3 ); }
	if ( !xzGet( r, &l->choice[1] ) ) { return 10 + xzGetTree( r, l->mid[pos], 3 ); }
	return 18 + xzGetTree( r, l->high, 8 );
}
/* size is what comes out; 1: all of it is there and right. Only for files of xzPack(). */
static int xzUnpack( const uint8_t *in, int packed, uint8_t *o, int size ) {
	const uint8_t *end = in + packed;
	xzModel_t *m;
	int at = 0, ok = 0, first = 1;
	if ( packed < 24 + 4 || size < 1 || memcmp( in, "\375" "7zXZ\0\0\1", 8 ) || in[12] != 2 || in[14] != 0x21 || in[16] != 8
		|| xzGet32( in + 20 ) != xzCrc( in + 12, 8 ) || !( m = malloc( sizeof( *m ) ) ) ) { return 0; }
	in += 24;
	while ( end - in >= 6 && ( *in & 0x80 ) ) {
		int stop = at + ( ( in[0] & 31 ) << 16 | in[1] << 8 | in[2] ) + 1, bytes = ( in[3] << 8 | in[4] ) + 1, reset = in[0] >> 5 & 3;
		xzRead_t r = { 0 };
		in += 5;
		if ( reset != ( first ? 3 : 0 ) || ( first && *in++ != 93 ) || stop > size || end - in < bytes || bytes < 5 ) { break; }
		if ( first ) { xzModelInit( m ); }
		first = 0;
		r.in = in + 5;
		r.end = in + bytes;
		r.range = ~0u;
		r.code = (uint32_t)in[1] << 24 | in[2] << 16 | in[3] << 8 | in[4];
		in += bytes;
		while ( at < stop && !r.bad ) {
			int s = m->state, pos = at & 3, n;
			if ( !xzGet( &r, &m->match[s][pos] ) ) {
				uint16_t *q = m->literal[at ? o[at - 1] >> 5 : 0];
				n = 1;
				if ( s >= 7 ) {
					int was, k = 256;
					if ( m->dist[0] >= (uint32_t)at ) { r.bad = 1; break; }
					was = o[at - m->dist[0] - 1];
					do {
						int w, b;
						was <<= 1;
						w = was & k;
						b = xzGet( &r, q + k + w + n );
						n = n * 2 + b;
						k &= b ? w : ~w;
					} while ( n < 256 );
				} else {
					do { n = n * 2 + xzGet( &r, q + n ); } while ( n < 256 );
				}
				o[at++] = n;
				m->state = s < 4 ? 0 : s < 10 ? s - 3 : s - 6;
				continue;
			}
			if ( !xzGet( &r, &m->rep[s] ) ) {
				uint32_t d;
				n = xzGetLength( &r, &m->len, pos );
				d = xzGetTree( &r, m->slot[n < 6 ? n - 2 : 3], 6 );
				if ( d >= 4 ) {
					int slot = d, bits = ( slot >> 1 ) - 1, k;
					d = ( 2u | ( slot & 1 ) ) << bits;
					if ( slot < 14 ) {
						d += xzGetBack( &r, m->spec + d - slot, bits );
					} else {
						uint32_t rest = 0;
						for ( k = bits - 4; k; k-- ) {
							xzMore( &r );
							r.range >>= 1;
							rest <<= 1;
							if ( r.code >= r.range ) { r.code -= r.range; rest |= 1; }
						}
						d += ( rest << 4 ) + xzGetBack( &r, m->align, 4 );
					}
				}
				m->dist[3] = m->dist[2];
				m->dist[2] = m->dist[1];
				m->dist[1] = m->dist[0];
				m->dist[0] = d;
				m->state = s < 7 ? 7 : 10;
			} else {
				int which = 0;
				uint32_t d;
				if ( !xzGet( &r, &m->rep0[s] ) ) {
					if ( !xzGet( &r, &m->longRep[s][pos] ) ) {
						if ( m->dist[0] >= (uint32_t)at ) { r.bad = 1; break; }
						o[at] = o[at - m->dist[0] - 1];
						at++;
						m->state = s < 7 ? 9 : 11;
						continue;
					}
				} else {
					which = !xzGet( &r, &m->rep1[s] ) ? 1 : 2 + xzGet( &r, &m->rep2[s] );
				}
				d = m->dist[which];
				for ( ; which; which-- ) { m->dist[which] = m->dist[which - 1]; }
				m->dist[0] = d;
				n = xzGetLength( &r, &m->again, pos );
				m->state = s < 7 ? 8 : 11;
			}
			if ( m->dist[0] >= (uint32_t)at || n > stop - at ) { r.bad = 1; break; }
			for ( ; n; n--, at++ ) { o[at] = o[at - m->dist[0] - 1]; }
		}
		if ( r.bad ) { break; }
		ok = at == size;
	}
	free( m );
	if ( !ok || in >= end || *in ) { return 0; }
	in++;
	while ( ( packed - ( end - in ) ) & 3 ) { in++; }
	return end - in >= 4 && xzGet32( in ) == xzCrc( o, size );
}
