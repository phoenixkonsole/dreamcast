/* The picture on the PC with OpenGL 1.4: takes the strips that go to the PowerVR2 of the Dreamcast, in the order of
 * its three lists. GPL-3.0-or-later. */
#undef fopen           /* the real one, see q_port.h */
#include <SDL_opengl.h>
#include <malloc.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "q_win.h"
#include "r_local.h"
#include "r_texture.h"

enum { W = 640, H = 480, MAXTEX = 1024, NEAREST = 2 };
static struct { int used, w, h, size, fresh; GLuint gl; uint32_t *px; } tex[MAXTEX];
typedef struct { float x, y, z, w, u, v; uint8_t c[4], add[4]; } corner_t;
typedef struct { rtState_t s; int first, n, clip[4]; } run_t;
static struct { corner_t *v; run_t *r; int nv, av, nr, ar; } list[3];
static int cx0, cy0, cx1 = W, cy1 = H, frame;
static float fogDensity, fogColor[3];
static PFNGLSECONDARYCOLORPOINTERPROC secondary;

int RT_HeapUsed( void ) { return 0; }
void RTB_Init( void ) {
	Win_Open();
	secondary = (PFNGLSECONDARYCOLORPOINTERPROC)Win_GL( "glSecondaryColorPointer" );
	glClearColor( 0, 0, 0, 1 );
	glClearDepth( 0 );
	glPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
	glDisable( GL_DITHER );
}
int RTB_NewTexture( void ) {
	int i;
	for ( i = 0; i < MAXTEX - 1 && tex[i].used; i++ ) { }
	tex[i].used = 1;
	return i;
}
void RTB_FreeTexture( int t ) {
	free( tex[t].px );
	if ( tex[t].gl ) { glDeleteTextures( 1, &tex[t].gl ); }
	memset( &tex[t], 0, sizeof( tex[t] ) );
}
static uint32_t *room( int t, int w, int h, int size ) {
	free( tex[t].px );
	tex[t].w = w;
	tex[t].h = h;
	tex[t].size = size;
	tex[t].fresh = 1;
	return tex[t].px = malloc( w * h * 4 );
}
void RTB_Upload( int t, int w, int h, const uint8_t *p, int alpha ) {
	uint32_t *o = room( t, w, h, w * h * 2 );
	int i;
	for ( i = 0; i < w * h; i++, p += 4 ) { o[i] = ( alpha ? (uint32_t)p[3] << 24 : 0xff000000u ) | p[0] << 16 | p[1] << 8 | p[2]; }
}
int RTB_UploadPacked( int t, const void *data, int size ) {
	const rtTexture_t *h = data;
	RT_DecodeTexture( h, room( t, h->w, h->h, size - sizeof( *h ) ) );
	return 1;
}
void RTB_Rect( int t, int x, int y, int w, int h, const uint16_t *p ) {
	int i, j;
	for ( j = 0; j < h; j++ ) {
		for ( i = 0; i < w; i++, p++ ) {
			tex[t].px[( y + j ) * tex[t].w + x + i] = 0xff000000u | ( *p >> 11 ) * 255 / 31 << 16 | ( *p >> 5 & 63 ) * 255 / 63 << 8 | ( *p & 31 ) * 255 / 31;
		}
	}
	tex[t].fresh = 1;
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
void RTB_Fog( float density, float r, float g, float b ) {
	fogDensity = density;
	fogColor[0] = r;
	fogColor[1] = g;
	fogColor[2] = b;
}
void RTB_Clip( int x0, int y0, int x1, int y1 ) { cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1; }

static void corner( corner_t *o, const rtVertex_t *v, int fog ) {
	float w = v->z > 0 ? 1 / v->z : 0;
	int k;
	o->x = ( v->x / ( W / 2 ) - 1 ) * w;
	o->y = ( 1 - v->y / ( H / 2 ) ) * w;
	o->z = v->z < 1 ? ( 2 * v->z - 1 ) * w : w;     /* 0 is infinitely far away, everything from 1 on is in front */
	o->w = w;
	o->u = v->u;
	o->v = v->v;
	for ( k = 0; k < 3; k++ ) { o->c[k] = v->argb >> ( 16 - 8 * k ); }
	o->c[3] = v->argb >> 24;
	memset( o->add, 0, 4 );
	if ( fog && w ) {
		float f = 1 - expf( -fogDensity * fogDensity * w * w );
		for ( k = 0; k < 3; k++ ) {
			o->c[k] *= 1 - f;
			o->add[k] = 255 * f * ( fog == 2 ? 1 : fogColor[k] );
		}
	}
}
void RTB_BeginFrame( void ) {
	int i;
	for ( i = 0; i < 3; i++ ) { list[i].nv = list[i].nr = 0; }
}
void RTB_Strips( const rtState_t *s, const rtVertex_t *v, const unsigned short *strip, int n ) {
	int l = s->list, i, k, start = 0, clip[4] = { cx0, cy0, cx1, cy1 };
	run_t *r;
	if ( n < 3 ) { return; }
	r = list[l].nr ? &list[l].r[list[l].nr - 1] : NULL;
	if ( !r || memcmp( &r->s, s, sizeof( *s ) ) || memcmp( r->clip, clip, sizeof( clip ) ) ) {
		if ( list[l].nr == list[l].ar ) { list[l].r = realloc( list[l].r, ( list[l].ar = list[l].ar * 2 + 256 ) * sizeof( run_t ) ); }
		r = &list[l].r[list[l].nr++];
		r->s = *s;
		r->first = list[l].nv;
		r->n = 0;
		memcpy( r->clip, clip, sizeof( clip ) );
	}
	while ( list[l].nv + n * 3 > list[l].av ) { list[l].v = realloc( list[l].v, ( list[l].av = list[l].av * 2 + 4096 ) * sizeof( corner_t ) ); }
	for ( i = 0; i < n; i++ ) {
		if ( i - start >= 2 ) {
			for ( k = 0; k < 3; k++ ) { corner( &list[l].v[list[l].nv++], &v[strip[i - 2 + k] & ~RT_LAST], s->fog ); }
			r->n += 3;
		}
		if ( strip[i] & RT_LAST ) { start = i + 1; }
	}
}

static void texture( const rtState_t *s ) {
	int t = s->texture;
	if ( t < 0 || !tex[t].px ) {
		glDisable( GL_TEXTURE_2D );
		return;
	}
	glEnable( GL_TEXTURE_2D );
	if ( !tex[t].gl ) { glGenTextures( 1, &tex[t].gl ); }
	glBindTexture( GL_TEXTURE_2D, tex[t].gl );
	if ( tex[t].fresh ) {
		glTexParameteri( GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE );
		glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA, tex[t].w, tex[t].h, 0, GL_BGRA, GL_UNSIGNED_BYTE, tex[t].px );
		tex[t].fresh = 0;
	}
	/* pictures of the menu and letters are exact, walls far away are not to flicker */
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, s->nearest ? GL_NEAREST : GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, s->nearest ? GL_NEAREST : s->depth == RT_DEPTH_ALWAYS ? GL_LINEAR : GL_LINEAR_MIPMAP_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, s->clampU ? GL_CLAMP_TO_EDGE : GL_REPEAT );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, s->clampV ? GL_CLAMP_TO_EDGE : GL_REPEAT );
}
static GLenum factor( int f, int source ) {
	static const GLenum all[] = { GL_ZERO, GL_ONE, 0, 0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA };
	if ( f == RT_OTHER ) { return source ? GL_DST_COLOR : GL_SRC_COLOR; }
	if ( f == RT_INV_OTHER ) { return source ? GL_ONE_MINUS_DST_COLOR : GL_ONE_MINUS_SRC_COLOR; }
	return all[f];
}
static void screenshot( const char *name, int w, int h ) {
	uint8_t *p = malloc( w * h * 3 );
	FILE *f = fopen( name, "wb" );
	int y;
	glPixelStorei( GL_PACK_ALIGNMENT, 1 );
	glReadPixels( 0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, p );
	if ( f ) {
		fprintf( f, "P6\n%d %d\n255\n", w, h );
		for ( y = h - 1; y >= 0; y-- ) { fwrite( p + y * w * 3, w, 3, f ); }
		fclose( f );
	}
	free( p );
}
void RTB_EndFrame( void ) {
	int l, i, w, h, x = 0, y = 0, every = getenv( "RT_SHOT" ) ? atoi( getenv( "RT_SHOT" ) ) : 0;
	int ww, wh;
	Win_Size( &ww, &wh );
	w = ww;
	h = wh;
	if ( w * 3 > h * 4 ) { w = h * 4 / 3; } else { h = w * 3 / 4; }
	x = ( ww - w ) / 2;
	y = ( wh - h ) / 2;
	glDisable( GL_SCISSOR_TEST );
	glDepthMask( GL_TRUE );
	glClear( GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT );
	glViewport( x, y, w, h );
	glEnable( GL_SCISSOR_TEST );
	glEnable( GL_DEPTH_TEST );
	glEnableClientState( GL_VERTEX_ARRAY );
	glEnableClientState( GL_TEXTURE_COORD_ARRAY );
	glEnableClientState( GL_COLOR_ARRAY );
	if ( secondary ) {
		glEnable( GL_COLOR_SUM );
		glEnableClientState( GL_SECONDARY_COLOR_ARRAY );
	}
	for ( l = 0; l < 3; l++ ) {
		if ( !list[l].nr ) { continue; }
		glVertexPointer( 4, GL_FLOAT, sizeof( corner_t ), &list[l].v[0].x );
		glTexCoordPointer( 2, GL_FLOAT, sizeof( corner_t ), &list[l].v[0].u );
		glColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( corner_t ), list[l].v[0].c );
		if ( secondary ) { secondary( 3, GL_UNSIGNED_BYTE, sizeof( corner_t ), list[l].v[0].add ); }
		if ( l == RT_LIST_PUNCH ) { glEnable( GL_ALPHA_TEST ); glAlphaFunc( GL_GEQUAL, .5f ); } else { glDisable( GL_ALPHA_TEST ); }
		for ( i = 0; i < list[l].nr; i++ ) {
			run_t *r = &list[l].r[i];
			glScissor( x + r->clip[0] * w / W, y + h - r->clip[3] * h / H, ( r->clip[2] - r->clip[0] ) * w / W, ( r->clip[3] - r->clip[1] ) * h / H );
			texture( &r->s );
			if ( l == RT_LIST_BLEND ) { glEnable( GL_BLEND ); glBlendFunc( factor( r->s.src, 1 ), factor( r->s.dst, 0 ) ); } else { glDisable( GL_BLEND ); }
			glDepthFunc( r->s.depth == RT_DEPTH_ALWAYS ? GL_ALWAYS : GL_GEQUAL );
			glDepthMask( r->s.depthWrite ? GL_TRUE : GL_FALSE );
			glDrawArrays( GL_TRIANGLES, r->first, r->n );
		}
	}
	frame++;
	if ( every && frame % every == 0 ) {
		char n[256];
		snprintf( n, sizeof( n ), "%s/shot%04d.ppm", getenv( "RT_SHOTDIR" ) ? getenv( "RT_SHOTDIR" ) : ".", frame );
		screenshot( n, ww, wh );
	}
	Win_Show();
	if ( getenv( "RT_FRAMES" ) && frame >= atoi( getenv( "RT_FRAMES" ) ) ) {
		printf( "[Q2] %d frames, end\n", frame );
		exit( 0 );
	}
}
