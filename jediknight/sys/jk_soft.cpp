/* The picture on the PC: a small software rasterizer that behaves like the
 * lists of the PowerVR2, for tests. GPL-2.0-or-later. */
#include <unistd.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jk_local.h"
#include "jk_texture.h"

enum { W = 640, H = 480, MAXTEX = 1280 };
static uint32_t *color;
static float *depth;
static struct { int used, w, h, size; uint32_t *px; } tex[MAXTEX];
static struct { jkState_t s; int n; jkVertex_t *v; } *blend;
static int nblend, ablend, frame, shots, every, triangles;

/* JK_PIXEL="x y": say what is drawn there in the pictures that are saved */
static int pickX = -1, pickY;
int JK_HeapUsed( void ) { struct mallinfo2 m = mallinfo2(); return (int)( m.uordblks + m.hblkhd ); }

void JKB_Init( int *w, int *h ) {
	*w = W;
	*h = H;
	if ( !color ) {
		color = (decltype(color))calloc( W * H, 4 );
		depth = (decltype(depth))calloc( W * H, 4 );
	}
	if ( getenv( "JK_PIXEL" ) ) { sscanf( getenv( "JK_PIXEL" ), "%d %d", &pickX, &pickY ); }
	every = getenv( "JK_SHOT" ) ? atoi( getenv( "JK_SHOT" ) ) : 0;
}
int JKB_NewTexture( void ) {
	int i;
	for ( i = 0; i < MAXTEX - 1 && tex[i].used; i++ ) { }
	tex[i].used = 1;
	return i;
}
void JKB_FreeTexture( int t ) { free( tex[t].px ); memset( &tex[t], 0, sizeof( tex[t] ) ); }
void JKB_Upload( int t, int w, int h, const uint8_t *p, int alpha ) {
	int i;
	free( tex[t].px );
	tex[t].w = w;
	tex[t].h = h;
	tex[t].size = w * h * 2;
	tex[t].px = (decltype(tex[t].px))malloc( w * h * 4 );
	for ( i = 0; i < w * h; i++, p += 4 ) {
		tex[t].px[i] = ( alpha ? (uint32_t)p[3] << 24 : 0xff000000u ) | p[0] << 16 | p[1] << 8 | p[2];
	}
}
void JKB_UploadPacked( int t, const void *data, int size ) {
	const jkTexture_t *h = (const jkTexture_t *)data;
	free( tex[t].px );
	tex[t].w = h->w;
	tex[t].h = h->h;
	tex[t].size = size - sizeof( *h );
	tex[t].px = (decltype(tex[t].px))malloc( h->w * h->h * 4 );
	JK_DecodeTexture( h, tex[t].px );
}
int JKB_TextureMemory( void ) {
	int i, n = 0;
	for ( i = 0; i < MAXTEX; i++ ) { n += tex[i].size; }
	return n;
}

static float fac( int f, float self, float other, float sa, float da ) {
	switch ( f ) {
	case JK_ZERO: return 0;
	case JK_ONE: return 1;
	case JK_OTHER: return other;
	case JK_INV_OTHER: return 1 - other;
	case JK_SRC_ALPHA: return sa;
	case JK_INV_SRC_ALPHA: return 1 - sa;
	case JK_DST_ALPHA: return da;
	}
	return 1 - da;
}
static int wrap( float f, int n, int clamp ) {
	int i = (int)floorf( f * n );
	if ( clamp ) { return i < 0 ? 0 : i >= n ? n - 1 : i; }
	return i & ( n - 1 );
}
static void raster( const jkState_t *s, const jkVertex_t *a, const jkVertex_t *b, const jkVertex_t *c ) {
	float area = ( b->x - a->x ) * ( c->y - a->y ) - ( c->x - a->x ) * ( b->y - a->y );
	int x, y, k, x0, x1, y0, y1;
	if ( area == 0 || !isfinite( area ) ) { return; }
	x0 = fmaxf( 0, fminf( a->x, fminf( b->x, c->x ) ) );
	x1 = fminf( W - 1, fmaxf( a->x, fmaxf( b->x, c->x ) ) );
	y0 = fmaxf( 0, fminf( a->y, fminf( b->y, c->y ) ) );
	y1 = fminf( H - 1, fmaxf( a->y, fmaxf( b->y, c->y ) ) );
	x0 = x0 < s->clip.x0 * 32 ? s->clip.x0 * 32 : x0;
	x1 = x1 > s->clip.x1 * 32 + 31 ? s->clip.x1 * 32 + 31 : x1;
	y0 = y0 < s->clip.y0 * 32 ? s->clip.y0 * 32 : y0;
	y1 = y1 > s->clip.y1 * 32 + 31 ? s->clip.y1 * 32 + 31 : y1;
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
			if ( s->depth == JK_DEPTH_GEQUAL && z < depth[at] * 0.99999f ) { continue; }
			if ( s->depth == JK_DEPTH_EQUAL && fabsf( z - depth[at] ) > depth[at] * 0.0001f ) { continue; }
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
			if ( s->list == JK_LIST_PUNCH && o[3] < 0.5f ) { continue; }
			t = 0;
			for ( k = 0; k < 4; k++ ) {
				sc[k] = o[k] * fac( s->src, o[k], d[k], o[3], d[3] ) + d[k] * fac( s->dst, d[k], o[k], o[3], d[3] );
				t |= (uint32_t)( fminf( 1, fmaxf( 0, sc[k] ) ) * 255 ) << k * 8;
			}
			color[at] = t;
			if ( s->depthWrite ) { depth[at] = z; }
			if ( x == pickX && y == pickY ) {
				printf( "[JK] list %d blend %d,%d depth %d texture %d %dx%d colour %08x z %g now %08x\n", s->list, s->src, s->dst, s->depth,
						s->texture, s->texture >= 0 ? tex[s->texture].w : 0, s->texture >= 0 ? tex[s->texture].h : 0, a->argb, z, color[at] );
			}
		}
	}
}
void JKB_BeginFrame( void ) {
	memset( color, 0, W * H * 4 );
	memset( depth, 0, W * H * 4 );
	triangles = 0;
}
static int drawing( void ) { return every && ( frame + 1 ) % every == 0; }
void JKB_Fog( const jkFog_t *f ) { }
void JKB_Triangles( const jkState_t *s, const jkVertex_t *v, const unsigned short *idx, int count ) {
	int i;
	triangles += count / 3;
	if ( !drawing() ) { return; }
	if ( s->list != JK_LIST_BLEND ) {
		for ( i = 0; i < count; i += 3 ) { raster( s, &v[idx[i]], &v[idx[i + 1]], &v[idx[i + 2]] ); }
		return;
	}
	if ( nblend == ablend ) { ablend = ablend * 2 + 64; blend = (decltype(blend))realloc( blend, ablend * sizeof( *blend ) ); }
	blend[nblend].s = *s;
	blend[nblend].n = count;
	blend[nblend].v = (decltype(blend[nblend].v))malloc( count * sizeof( *v ) );
	for ( i = 0; i < count; i++ ) { blend[nblend].v[i] = v[idx[i]]; }
	nblend++;
}
void JKB_Screenshot( const char *name ) {
	FILE *f = fopen( name, "wb" );
	int i;
	if ( !f ) { return; }
	fprintf( f, "P6\n%d %d\n255\n", W, H );
	for ( i = 0; i < W * H; i++ ) { fputc( color[i] >> 16, f ); fputc( color[i] >> 8, f ); fputc( color[i], f ); }
	fclose( f );
}
void JKB_EndFrame( void ) {
	int i, k;
	for ( i = 0; i < nblend; i++ ) {
		for ( k = 0; k < blend[i].n; k += 3 ) { raster( &blend[i].s, &blend[i].v[k], &blend[i].v[k + 1], &blend[i].v[k + 2] ); }
		free( blend[i].v );
	}
	nblend = 0;
	if ( drawing() ) {
		char n[256];
		snprintf( n, sizeof( n ), "%s/shot%04d.ppm", getenv( "JK_SHOTDIR" ) ? getenv( "JK_SHOTDIR" ) : ".", frame + 1 );
		JKB_Screenshot( n );
		printf( "[JK] picture %s: %d triangles, %d KB textures\n", n, triangles, JKB_TextureMemory() / 1024 );
		shots++;
	}
	frame++;
	if ( getenv( "JK_FRAMES" ) && frame >= atoi( getenv( "JK_FRAMES" ) ) ) {
		printf( "[JK] %d frames, end\n", frame );
		fflush( NULL );
		_exit( 0 );
	}
}

