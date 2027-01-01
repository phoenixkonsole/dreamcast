/* The PowerVR2 as a program, for tests on the PC: the same three lists, depth 1/w, second colour. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <string.h>
#include <math.h>
#include "a_tex.h"
#define W 640
#define H 480
typedef struct { int w, h, holes; uint8_t *p; size_t size; } tex_t;
static tex_t tex[1024];
static float depth[W * H];
uint8_t a_picture[W * H * 3];
static uint32_t background;
typedef struct { arState_t s; arVertex_t v[3]; } waiting_t;
static waiting_t *list[2];
static int count[2], room[2], open_, drawn;
int a_triangles, a_blended;
int a_wanted = 1;        /* 0: only counts, nobody looks at this picture */

void AR_Init( void ) { }
void AR_Background( uint32_t rgb ) { background = rgb; }
void AR_Begin( void )
{
	int i;
	if ( open_ )
		return;
	open_ = 1;
	drawn = 0;
	for ( i = 0; i < W * H && a_wanted; i++ )
	{
		depth[i] = 0;
		a_picture[i * 3] = background >> 16;
		a_picture[i * 3 + 1] = background >> 8;
		a_picture[i * 3 + 2] = background;
	}
	count[0] = count[1] = 0;
}
static int ch( uint32_t c, int s ) { return c >> s & 255; }
static float factor( int f, int other, int alpha )
{
	switch ( f )
	{
	case AR_ZERO: return 0;
	case AR_ONE: return 1;
	case AR_OTHER: return other / 255.0f;
	case AR_INV_OTHER: return 1 - other / 255.0f;
	case AR_SRC_ALPHA: return alpha / 255.0f;
	default: return 1 - alpha / 255.0f;
	}
}
static void draw( const arState_t *s, const arVertex_t *a, const arVertex_t *b, const arVertex_t *c )
{
	float area = ( b->x - a->x ) * ( c->y - a->y ) - ( b->y - a->y ) * ( c->x - a->x );
	int x0, x1, y0, y1, x, y, k;
	const tex_t *t = s->texture ? &tex[s->texture] : NULL;
	if ( fabsf( area ) < 1e-4f || !isfinite( area ) )
		return;
	x0 = fmaxf( 0, floorf( fminf( a->x, fminf( b->x, c->x ) ) ) );
	x1 = fminf( W - 1, ceilf( fmaxf( a->x, fmaxf( b->x, c->x ) ) ) );
	y0 = fmaxf( 0, floorf( fminf( a->y, fminf( b->y, c->y ) ) ) );
	y1 = fminf( H - 1, ceilf( fmaxf( a->y, fmaxf( b->y, c->y ) ) ) );
	for ( y = y0; y <= y1; y++ )
		for ( x = x0; x <= x1; x++ )
		{
			float px = x + 0.5f, py = y + 0.5f, q[3], z, src[3];
			int alpha, i = y * W + x, base[4], tx[4] = { 255, 255, 255, 255 };
			q[0] = ( ( b->x - px ) * ( c->y - py ) - ( b->y - py ) * ( c->x - px ) ) / area;
			q[1] = ( ( c->x - px ) * ( a->y - py ) - ( c->y - py ) * ( a->x - px ) ) / area;
			q[2] = 1 - q[0] - q[1];
			if ( q[0] < 0 || q[1] < 0 || q[2] < 0 )
				continue;
			z = q[0] * a->z + q[1] * b->z + q[2] * c->z;
			if ( !s->always && z < depth[i] )
				continue;
			q[0] *= a->z / z;
			q[1] *= b->z / z;
			q[2] *= c->z / z;
			for ( k = 0; k < 4; k++ )
				base[k] = q[0] * ch( a->argb, k * 8 ) + q[1] * ch( b->argb, k * 8 ) + q[2] * ch( c->argb, k * 8 );
			if ( t && t->p )
			{
				float u = ( q[0] * a->u + q[1] * b->u + q[2] * c->u ) * t->w, v = ( q[0] * a->v + q[1] * b->v + q[2] * c->v ) * t->h;
				int j, n = s->nearest ? 1 : 4;
				float sum[4] = { 0 };
				if ( n == 4 )
					u -= 0.5f, v -= 0.5f;
				for ( j = 0; j < n; j++ )
				{
					int iu = (int)floorf( u ), iv = (int)floorf( v );
					float fu = u - iu, fv = v - iv, w = n == 1 ? 1 : ( j & 1 ? fu : 1 - fu ) * ( j & 2 ? fv : 1 - fv );
					const uint8_t *p = t->p + ( ( ( iv + ( j >> 1 ) ) & ( t->h - 1 ) ) * t->w + ( ( iu + ( j & 1 ) ) & ( t->w - 1 ) ) ) * 4;
					for ( k = 0; k < 4; k++ )
						sum[k] += p[k] * w;
				}
				tx[2] = sum[0];
				tx[1] = sum[1];
				tx[0] = sum[2];
				tx[3] = sum[3];
			}
			alpha = tx[3] * base[3] / 255;
			if ( s->list == AR_PUNCH && alpha < 128 )
				continue;
			if ( s->write )
				depth[i] = z;
			for ( k = 0; k < 3; k++ )
			{
				uint8_t *d = &a_picture[i * 3 + 2 - k];
				float o = q[0] * ch( a->oargb, k * 8 ) + q[1] * ch( b->oargb, k * 8 ) + q[2] * ch( c->oargb, k * 8 );
				src[k] = fminf( 255, tx[k] * base[k] / 255.0f + o );
				if ( s->list == AR_BLEND )
					src[k] = src[k] * factor( s->src, *d, alpha ) + *d * factor( s->dst, src[k], alpha );
				*d = fminf( 255, src[k] );
			}
		}
}
void AR_Triangles( const arState_t *s, const arVertex_t *v, int corners, const arTriangle_t *t, int n )
{
	int i;
	drawn += n;
	if ( !a_wanted )
		return;
	for ( i = 0; i < n; i++, t++ )
	{
		if ( t->a == AR_POLYGON )
		{
			arTriangle_t one = { t->b };
			for ( one.b = t->b + 1; one.b + 1 < t->b + t->c; one.b++ )
			{
				one.c = one.b + 1;
				AR_Triangles( s, v, corners, &one, 1 );
			}
			continue;
		}
		if ( s->list == AR_OPAQUE )
			draw( s, &v[t->a], &v[t->b], &v[t->c] );
		else
		{
			int l = s->list - 1;
			waiting_t *w;
			if ( count[l] == room[l] )
				list[l] = realloc( list[l], sizeof( waiting_t ) * ( room[l] = room[l] * 2 + 256 ) );
			w = &list[l][count[l]++];
			w->s = *s;
			w->v[0] = v[t->a];
			w->v[1] = v[t->b];
			w->v[2] = v[t->c];
		}
	}
}
void AR_End( void )
{
	int l, i;
	for ( l = 0; l < 2; l++ )
		for ( i = 0; i < count[l]; i++ )
			draw( &list[l][i].s, &list[l][i].v[0], &list[l][i].v[1], &list[l][i].v[2] );
	a_triangles = drawn;
	a_blended = count[1];
	open_ = 0;
}
void AR_ShowSurface( const uint16_t *p )
{
	int i;
	for ( i = 0; i < W * H; i++ )
	{
		a_picture[i * 3] = ( p[i] >> 11 ) * 255 / 31;
		a_picture[i * 3 + 1] = ( p[i] >> 5 & 63 ) * 255 / 63;
		a_picture[i * 3 + 2] = ( p[i] & 31 ) * 255 / 31;
	}
	open_ = 0;
}
int AR_NewTexture( int w, int h, const uint8_t *rgba )
{
	int i, k;
	for ( i = 1; i < 1024 && tex[i].w; i++ ) { }
	if ( i == 1024 )
		return 0;
	tex[i].w = w;
	tex[i].h = h;
	tex[i].size = w * h * 4;
	tex[i].p = mmap( NULL, w * h * 4, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0 );   /* not in the heap: it is video memory */
	memcpy( tex[i].p, rgba, w * h * 4 );
	tex[i].holes = 0;
	for ( k = 0; k < w * h; k++ )
		tex[i].holes |= rgba[k * 4 + 3] < 128;
	return i;
}
int AR_NewPacked( const arPacked_t *p )
{
	static uint8_t rgba[1024 * 1024 * 4];
	int x, y, t;
	for ( y = 0; y < p->th; y++ )
		for ( x = 0; x < p->tw; x++ )
		{
			unsigned c = A_Texel( p, x, y );
			uint8_t *o = rgba + ( y * p->tw + x ) * 4;
			o[0] = ( p->format == AR_565 ? c >> 11 : c >> 10 & 31 ) * 255 / 31;
			o[1] = p->format == AR_565 ? ( c >> 5 & 63 ) * 255 / 63 : ( c >> 5 & 31 ) * 255 / 31;
			o[2] = ( c & 31 ) * 255 / 31;
			o[3] = p->format == AR_565 || c & 0x8000 ? 255 : 0;
		}
	t = AR_NewTexture( p->tw, p->th, rgba );
	return t;
}
void AR_UpdateTexture( int t, int x, int y, int w, int h, const uint8_t *rgba )
{
	for ( ; t && h > 0; h--, y++, rgba += w * 4 )
		memcpy( tex[t].p + ( y * tex[t].w + x ) * 4, rgba, w * 4 );
}
void AR_FreeTexture( int t )
{
	munmap( tex[t].p, tex[t].size );
	memset( &tex[t], 0, sizeof( tex[t] ) );
}
int AR_HasHoles( int t ) { return tex[t].holes; }
