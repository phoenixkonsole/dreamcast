/* The picture on the PC: a small software rasterizer that behaves like the
 * lists of the PowerVR2, for tests. GPL-3.0-or-later. */
#undef fopen           /* the real one, see q_port.h */
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "r_local.h"
#include "r_texture.h"

enum { W = 640, H = 480, MAXTEX = 1024 };
static uint32_t *color;
static float *depth;
static struct { int used, w, h, size; uint32_t *px; } tex[MAXTEX];
static struct { rtState_t s; int n; rtVertex_t *v; int clip[4]; } *blend;
static int nblend, ablend, frame, shots, every, triangles;

/* RT_PIXEL="x y": say what is drawn there in the pictures that are saved */
static int pickX = -1, pickY;
int RT_HeapUsed( void ) { struct mallinfo2 m = mallinfo2(); return (int)( m.uordblks + m.hblkhd ); }

void RTB_Init( void ) {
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
int RTB_UploadPacked( int t, const void *data, int size ) {
	const rtTexture_t *h = data;
	free( tex[t].px );
	tex[t].w = h->w;
	tex[t].h = h->h;
	tex[t].size = size - sizeof( *h );
	tex[t].px = malloc( h->w * h->h * 4 );
	RT_DecodeTexture( h, tex[t].px );
	return 1;
}
void RTB_Rect( int t, int x, int y, int w, int h, const uint16_t *p ) {
	int i, j;
	for ( j = 0; j < h; j++ ) {
		for ( i = 0; i < w; i++, p++ ) {
			tex[t].px[( y + j ) * tex[t].w + x + i] = 0xff000000u | ( *p >> 11 ) * 255 / 31 << 16 | ( *p >> 5 & 63 ) * 255 / 63 << 8 | ( *p & 31 ) * 255 / 31;
		}
	}
}
unsigned RTB_Texel( int t, int x, int y ) {
	uint32_t c = tex[t].px ? tex[t].px[y * tex[t].w + x] : 0xffffffff;
	return ( c >> 19 & 31 ) << 11 | ( c >> 10 & 63 ) << 5 | ( c >> 3 & 31 );
}
int RTB_TextureMemory( void ) {
	int i, n = 0;
	for ( i = 0; i < MAXTEX; i++ ) { n += tex[i].size; }
	return n;
}

static float fogDensity, fogColor[3];
void RTB_Fog( float density, float r, float g, float b ) {
	fogDensity = density;
	fogColor[2] = r;
	fogColor[1] = g;
	fogColor[0] = b;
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
static int cx0, cy0, cx1 = W, cy1 = H;
void RTB_Clip( int x0, int y0, int x1, int y1 ) { cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1; }
static void raster( const rtState_t *s, const rtVertex_t *a, const rtVertex_t *b, const rtVertex_t *c ) {
	float area = ( b->x - a->x ) * ( c->y - a->y ) - ( c->x - a->x ) * ( b->y - a->y );
	int x, y, k, x0, x1, y0, y1;
	if ( area == 0 || !isfinite( area ) ) { return; }
	x0 = fmaxf( cx0, fminf( a->x, fminf( b->x, c->x ) ) );
	x1 = fminf( cx1 - 1, fmaxf( a->x, fmaxf( b->x, c->x ) ) );
	y0 = fmaxf( cy0, fminf( a->y, fminf( b->y, c->y ) ) );
	y1 = fminf( cy1 - 1, fmaxf( a->y, fmaxf( b->y, c->y ) ) );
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
				if ( s->fog && k < 3 ) {
					float f = 1 - expf( -fogDensity * fogDensity / ( z * z ) );
					o[k] = fminf( 1, o[k] * ( 1 - f ) + ( s->fog == 2 ? 1 : fogColor[k] ) * f );
				}
				d[k] = ( color[at] >> sh & 255 ) / 255.0f;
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
				printf( "[Q2] list %d blend %d,%d depth %d texture %d %dx%d colour %08x z %g now %08x\n", s->list, s->src, s->dst, s->depth,
						s->texture, s->texture >= 0 ? tex[s->texture].w : 0, s->texture >= 0 ? tex[s->texture].h : 0, a->argb, z, color[at] );
			}
		}
	}
}
void RTB_BeginFrame( void ) {
	memset( color, 0, W * H * 4 );
	memset( depth, 0, W * H * 4 );
	triangles = 0;
}
static int drawing( void ) { return every && ( frame + 1 ) % every == 0; }
void RTB_Strips( const rtState_t *s, const rtVertex_t *v, const unsigned short *strip, int n ) {
	int i, k, start = 0;
	if ( n < 3 ) { return; }
	for ( i = 0; i < n; i++ ) {
		if ( i - start >= 2 ) {
			triangles++;
			if ( drawing() ) {
				const rtVertex_t *c[3];
				for ( k = 0; k < 3; k++ ) { c[k] = &v[strip[i - 2 + k] & ~RT_LAST]; }
				if ( s->list != RT_LIST_BLEND ) {
					raster( s, c[0], c[1], c[2] );
				} else {
					if ( nblend == ablend ) { blend = realloc( blend, ( ablend = ablend * 2 + 64 ) * sizeof( *blend ) ); }
					blend[nblend].s = *s;
					blend[nblend].n = 3;
					blend[nblend].clip[0] = cx0;
					blend[nblend].clip[1] = cy0;
					blend[nblend].clip[2] = cx1;
					blend[nblend].clip[3] = cy1;
					blend[nblend].v = malloc( 3 * sizeof( *v ) );
					for ( k = 0; k < 3; k++ ) { blend[nblend].v[k] = *c[k]; }
					nblend++;
				}
			}
		}
		if ( strip[i] & RT_LAST ) { start = i + 1; }
	}
}
void RTB_Screenshot( const char *name ) {
	FILE *f = fopen( name, "wb" );
	int i;
	if ( !f ) { return; }
	fprintf( f, "P6\n%d %d\n255\n", W, H );
	for ( i = 0; i < W * H; i++ ) { fputc( color[i] >> 16, f ); fputc( color[i] >> 8, f ); fputc( color[i], f ); }
	fclose( f );
}
void RTB_EndFrame( void ) {
	int i, k;
	for ( i = 0; i < nblend; i++ ) {
		RTB_Clip( blend[i].clip[0], blend[i].clip[1], blend[i].clip[2], blend[i].clip[3] );
		for ( k = 0; k < blend[i].n; k += 3 ) { raster( &blend[i].s, &blend[i].v[k], &blend[i].v[k + 1], &blend[i].v[k + 2] ); }
		free( blend[i].v );
	}
	nblend = 0;
	if ( drawing() ) {
		char n[256];
		snprintf( n, sizeof( n ), "%s/shot%04d.ppm", getenv( "RT_SHOTDIR" ) ? getenv( "RT_SHOTDIR" ) : "/tmp", frame + 1 );
		RTB_Screenshot( n );
		printf( "[Q2] picture %s: %d triangles, %d KB textures\n", n, triangles, RTB_TextureMemory() / 1024 );
		shots++;
	}
	frame++;
	if ( getenv( "RT_FRAMES" ) && frame >= atoi( getenv( "RT_FRAMES" ) ) ) {
		printf( "[Q2] %d frames, end\n", frame );
		exit( 0 );
	}
}

