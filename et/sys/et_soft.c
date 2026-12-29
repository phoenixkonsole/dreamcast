/* The picture on the PC: a small software rasterizer that behaves like the
 * lists of the PowerVR2, for tests. GPL-3.0-or-later. */
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "et_local.h"
#include "et_texture.h"
extern struct { float least, flat, perUnit, part; } rt_detail;

enum { W = 640, H = 480, MAXTEX = 1280 };
static uint32_t *color;
static float *depth;
static struct { int used, w, h, size; uint32_t *px; } tex[MAXTEX];
static struct { rtState_t s; int n; rtVertex_t *v; } *blend;
static int nblend, ablend, frame, shots, every, triangles;

void RT_Init( void ) { }
void RT_Fatal( void ) { exit( 1 ); }
/* RT_PIXEL="x y": say what is drawn there in the pictures that are saved */
static int pickX = -1, pickY;
int RT_HeapUsed( void ) { struct mallinfo2 m = mallinfo2(); return (int)( m.uordblks + m.hblkhd ); }

void RTB_Init( int *w, int *h ) {
	*w = W;
	*h = H;
	if ( !color ) {
		color = calloc( W * H, 4 );
		depth = calloc( W * H, 4 );
	}
	if ( getenv( "RT_PIXEL" ) ) { sscanf( getenv( "RT_PIXEL" ), "%d %d", &pickX, &pickY ); }
	every = getenv( "RT_SHOT" ) ? atoi( getenv( "RT_SHOT" ) ) : 0;
}
int RTB_NewTexture( void ) {
	int i;
	for ( i = 0; i < MAXTEX - 1 && tex[i].used; i++ ) { }
	tex[i].used = 1;
	return i;
}
void RTB_FreeTexture( int t ) { free( tex[t].px ); memset( &tex[t], 0, sizeof( tex[t] ) ); }
void RTB_Upload( int t, int w, int h, const uint8_t *p, int alpha ) {
	int i;
	free( tex[t].px );
	tex[t].w = w;
	tex[t].h = h;
	tex[t].size = w * h * 2;
	tex[t].px = malloc( w * h * 4 );
	for ( i = 0; i < w * h; i++, p += 4 ) {
		tex[t].px[i] = ( alpha ? (uint32_t)p[3] << 24 : 0xff000000u ) | p[0] << 16 | p[1] << 8 | p[2];
	}
}
void RTB_UploadPacked( int t, const void *data, int size ) {
	const rtTexture_t *h = data;
	free( tex[t].px );
	tex[t].w = h->w;
	tex[t].h = h->h;
	tex[t].size = size - sizeof( *h );
	tex[t].px = malloc( h->w * h->h * 4 );
	RT_DecodeTexture( h, tex[t].px );
}
int RTB_TextureMemory( void ) {
	int i, n = 0;
	for ( i = 0; i < MAXTEX; i++ ) { n += tex[i].size; }
	return n;
}

static float fac( int f, float self, float other, float sa, float da ) {
	switch ( f ) {
	case RT_ZERO: return 0;
	case RT_ONE: return 1;
	case RT_OTHER: return other;
	case RT_INV_OTHER: return 1 - other;
	case RT_SRC_ALPHA: return sa;
	case RT_INV_SRC_ALPHA: return 1 - sa;
	case RT_DST_ALPHA: return da;
	}
	return 1 - da;
}
static int wrap( float f, int n, int clamp ) {
	int i = (int)floorf( f * n );
	if ( clamp ) { return i < 0 ? 0 : i >= n ? n - 1 : i; }
	return i & ( n - 1 );
}
static uint32_t fogColor;
void RTB_FogColor( uint32_t rgb ) { fogColor = rgb; }
static void raster( const rtState_t *s, const rtVertex_t *a, const rtVertex_t *b, const rtVertex_t *c ) {
	float area = ( b->x - a->x ) * ( c->y - a->y ) - ( c->x - a->x ) * ( b->y - a->y );
	int x, y, k, x0, x1, y0, y1;
	if ( area == 0 || !isfinite( area ) ) { return; }
	x0 = fmaxf( 0, fminf( a->x, fminf( b->x, c->x ) ) );
	x1 = fminf( W - 1, fmaxf( a->x, fmaxf( b->x, c->x ) ) );
	y0 = fmaxf( 0, fminf( a->y, fminf( b->y, c->y ) ) );
	y1 = fminf( H - 1, fmaxf( a->y, fmaxf( b->y, c->y ) ) );
	for ( y = y0; y <= y1; y++ ) {
		for ( x = x0; x <= x1; x++ ) {
			float px = x + 0.5f, py = y + 0.5f, z, o[4], d[4], sc[4];
			float wa = ( ( b->x - px ) * ( c->y - py ) - ( c->x - px ) * ( b->y - py ) ) / area;
			float wb = ( ( c->x - px ) * ( a->y - py ) - ( a->x - px ) * ( c->y - py ) ) / area;
			float wc = 1 - wa - wb;
			int at = y * W + x;
			uint32_t t = 0xffffffff;
			if ( wa < 0 || wb < 0 || wc < 0 ) { continue; }
			z = wa * a->z + wb * b->z + wc * c->z;
			if ( s->depth == RT_DEPTH_GEQUAL && z < depth[at] * 0.99999f ) { continue; }
			if ( s->depth == RT_DEPTH_EQUAL && fabsf( z - depth[at] ) > depth[at] * 0.0001f ) { continue; }
			wa *= a->z / z;
			wb *= b->z / z;
			wc *= c->z / z;
			if ( s->texture >= 0 && tex[s->texture].px ) {
				t = tex[s->texture].px[wrap( wa * a->v + wb * b->v + wc * c->v, tex[s->texture].h, s->clampV ) * tex[s->texture].w
									   + wrap( wa * a->u + wb * b->u + wc * c->u, tex[s->texture].w, s->clampU )];
			}
			for ( k = 0; k < 4; k++ ) {
				int sh = k * 8;
				o[k] = ( wa * ( a->argb >> sh & 255 ) + wb * ( b->argb >> sh & 255 ) + wc * ( c->argb >> sh & 255 ) ) / 255 * ( t >> sh & 255 ) / 255;
				d[k] = ( color[at] >> sh & 255 ) / 255.0f;
			}
			if ( s->more ) {
				float m[4];
				for ( k = 0; k < 4; k++ ) {
					int sh = k * 8;
					m[k] = ( wa * ( a->more >> sh & 255 ) + wb * ( b->more >> sh & 255 ) + wc * ( c->more >> sh & 255 ) ) / 255;
				}
				for ( k = 0; k < 3; k++ ) {
					o[k] = fminf( 1, o[k] + m[k] );
					if ( s->more == RT_MORE_FOG ) { o[k] += ( ( fogColor >> k * 8 & 255 ) / 255.0f - o[k] ) * m[3]; }
				}
			}
			if ( s->list == RT_LIST_PUNCH && o[3] < 0.5f ) { continue; }
			t = 0;
			for ( k = 0; k < 4; k++ ) {
				sc[k] = o[k] * fac( s->src, o[k], d[k], o[3], d[3] ) + d[k] * fac( s->dst, d[k], o[k], o[3], d[3] );
				t |= (uint32_t)( fminf( 1, fmaxf( 0, sc[k] ) ) * 255 ) << k * 8;
			}
			color[at] = t;
			if ( s->depthWrite ) { depth[at] = z; }
			if ( x == pickX && y == pickY ) {
				printf( "[RT] list %d blend %d,%d depth %d texture %d %dx%d colour %08x z %g now %08x\n", s->list, s->src, s->dst, s->depth,
						s->texture, s->texture >= 0 ? tex[s->texture].w : 0, s->texture >= 0 ? tex[s->texture].h : 0, a->argb, z, color[at] );
			}
		}
	}
}
static uint32_t clearColor;
void RTB_ClearColor( uint32_t rgb ) { clearColor = rgb; }
void RTB_BeginFrame( void ) {
	int i;
	for ( i = 0; i < W * H; i++ ) { color[i] = clearColor; }
	memset( depth, 0, W * H * 4 );
	triangles = 0;
}
static int drawing( void ) { return every && ( frame + 1 ) % every == 0; }
void RTB_Triangles( const rtState_t *s, const rtVertex_t *v, const unsigned short *idx, int count ) {
	int i;
	triangles += count / 3;
	if ( !drawing() ) { return; }
	if ( s->list != RT_LIST_BLEND ) {
		for ( i = 0; i < count; i += 3 ) { raster( s, &v[idx[i]], &v[idx[i + 1]], &v[idx[i + 2]] ); }
		return;
	}
	if ( nblend == ablend ) { blend = realloc( blend, ( ablend = ablend * 2 + 64 ) * sizeof( *blend ) ); }
	blend[nblend].s = *s;
	blend[nblend].n = count;
	blend[nblend].v = malloc( count * sizeof( *v ) );
	for ( i = 0; i < count; i++ ) { blend[nblend].v[i] = v[idx[i]]; }
	nblend++;
}
void RTB_Screenshot( const char *name ) {
	FILE *f = fopen( name, "wb" );
	int i;
	if ( !f ) { return; }
	fprintf( f, "P6\n%d %d\n255\n", W, H );
	for ( i = 0; i < W * H; i++ ) { fputc( color[i] >> 16, f ); fputc( color[i] >> 8, f ); fputc( color[i], f ); }
	fclose( f );
}
int RTB_Corners( void ) { return triangles * 8 / 5; }   /* what the strips of the Dreamcast need */
void RTB_EndFrame( void ) {
	int i, k;
	for ( i = 0; i < nblend; i++ ) {
		for ( k = 0; k < blend[i].n; k += 3 ) { raster( &blend[i].s, &blend[i].v[k], &blend[i].v[k + 1], &blend[i].v[k + 2] ); }
		free( blend[i].v );
	}
	nblend = 0;
	if ( drawing() ) {
		char n[256];
		snprintf( n, sizeof( n ), "%s/shot%04d.ppm", getenv( "RT_SHOTDIR" ) ? getenv( "RT_SHOTDIR" ) : "/tmp", frame + 1 );
		RTB_Screenshot( n );
		printf( "[RT] picture %s: %d triangles, %d KB textures, detail %.1f\n", n, triangles, RTB_TextureMemory() / 1024, rt_detail.least );
		shots++;
	}
	frame++;
	if ( getenv( "RT_FRAMES" ) && frame >= atoi( getenv( "RT_FRAMES" ) ) ) {
		printf( "[RT] %d frames, end\n", frame );
		exit( 0 );
	}
}

/* see tr_local.h */
static void *slow[8];
void *RT_SlowAlloc( int slot, int size ) {
	free( slow[slot] );
	return slow[slot] = calloc( 1, size + 4 );
}
void RT_SlowWrite( void *to, const void *from, int size ) { memcpy( to, from, size ); }
void RT_SlowRead( void *to, const void *from, int size ) { memcpy( to, from, size ); }
