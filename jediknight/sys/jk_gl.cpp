/*
 * The OpenGL calls of the renderer, turned into triangles for jk_pvr.cpp (Dreamcast)
 * or jk_soft.cpp (PC). Only what the renderer needs: one texture unit, no
 * stencil, no lines. GPL-2.0-or-later.
 */
#ifdef __DREAMCAST__
#include <dc/matrix.h>
#include <dc/fmath.h>
#endif
#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "rd-common/tr_types.h"
#include "sys/sys_public.h"
#include "jk_gl.h"
#include "jk_local.h"
typedef int glIndex_t;
#define SHADER_MAX_VERTEXES 1000

typedef struct { const byte *p; int stride, type, size; qboolean on; } array_t;

static struct {
	float m[2][8][16];
	int sp[2], mode;
	float mvp[16];
	qboolean dirty;
	array_t pos, st, col;
	float color[4];
	uint32_t argb;
	int tex;
	qboolean texOn, blend, depthTest, cull, alphaTest, depthWrite, replace, scissor;
	GLenum src, dst, depthFunc, cullFace;
	float zNear, zFar;
	int vx, vy, vw, vh;
	int sx, sy, sw, sh;
	int screenW, screenH;
	/* glBegin */
	GLenum prim;
	int n;
} gl;

#define MAX_TMP 8192
static float imXyz[1024][4];
static float imSt[1024][2];
static uint32_t imCol[1024];
static float curSt[2];
static jkVertex_t out[SHADER_MAX_VERTEXES + 8] __attribute__(( aligned( 32 ) ));
static unsigned short idxOut[MAX_TMP];

#define TEXTURES 1280
static struct { short slot; byte clampU, clampV; } texs[TEXTURES];

static struct {
	qboolean on, points, triangles;     // locked; what of the last call is still right
	const GLuint *idx;
	const byte *p;
	int nv, count, n, cull, locked, any, all;
} same;     // the passes of a surface have the same points: they are calculated once
static void lock( GLint f, GLsizei n ) { same.on = qtrue; same.points = same.triangles = qfalse; same.locked = n; }
static void unlock( void ) { same.on = qfalse; }
/* ------------------------------------------------------------- matrices */
#define CUR gl.m[gl.mode][gl.sp[gl.mode]]
static void mul( const float *a, const float *b, float *o ) {
	int i, j;
	for ( i = 0; i < 4; i++ ) {
		for ( j = 0; j < 4; j++ ) {
			o[i * 4 + j] = b[i * 4] * a[j] + b[i * 4 + 1] * a[4 + j] + b[i * 4 + 2] * a[8 + j] + b[i * 4 + 3] * a[12 + j];
		}
	}
}
void glMatrixMode( GLenum m ) { gl.mode = m == GL_PROJECTION; }
void glLoadMatrixf( const GLfloat *m ) { memcpy( CUR, m, 64 ); gl.dirty = qtrue; }
void glLoadIdentity( void ) {
	memset( CUR, 0, 64 );
	CUR[0] = CUR[5] = CUR[10] = CUR[15] = 1;
	gl.dirty = qtrue;
}
void glPushMatrix( void ) { if ( gl.sp[gl.mode] < 7 ) { memcpy( gl.m[gl.mode][gl.sp[gl.mode] + 1], CUR, 64 ); gl.sp[gl.mode]++; } }
void glPopMatrix( void ) { if ( gl.sp[gl.mode] ) { gl.sp[gl.mode]--; gl.dirty = qtrue; } }
static void multiply( const float *m ) {
	float o[16];
	mul( CUR, m, o );
	glLoadMatrixf( o );
}
void glTranslatef( GLfloat x, GLfloat y, GLfloat z ) {
	float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1 };
	multiply( m );
}
void glOrtho( GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f ) {
	float m[16] = { 2 / ( r - l ), 0, 0, 0, 0, 2 / ( t - b ), 0, 0, 0, 0, -2 / ( f - n ), 0,
					-( r + l ) / ( r - l ), -( t + b ) / ( t - b ), -( f + n ) / ( f - n ), 1 };
	multiply( m );
}

/* ---------------------------------------------------------------- state */
static qboolean fogOn, fogOwn;     /* own: the color of the fog, not black or white for a pass that adds or multiplies */
static jkFog_t fog;
static qboolean *cap( GLenum c ) {
	static qboolean other;
	switch ( c ) {
	case GL_TEXTURE_2D: return &gl.texOn;
	case GL_BLEND: return &gl.blend;
	case GL_DEPTH_TEST: return &gl.depthTest;
	case GL_CULL_FACE: return &gl.cull;
	case GL_ALPHA_TEST: return &gl.alphaTest;
	case GL_SCISSOR_TEST: return &gl.scissor;
	case GL_FOG: return &fogOn;
	}
	other = qfalse;
	return &other;
}
void glEnable( GLenum c ) { *cap( c ) = qtrue; }
void glDisable( GLenum c ) { *cap( c ) = qfalse; }
GLboolean glIsEnabled( GLenum c ) { return (GLboolean)*cap( c ); }
void glBlendFunc( GLenum s, GLenum d ) { gl.src = s; gl.dst = d; }
void glDepthFunc( GLenum f ) { gl.depthFunc = f; }
void glDepthMask( GLboolean f ) { gl.depthWrite = (qboolean)f; }
void glDepthRange( GLclampd n, GLclampd f ) { gl.zNear = n; gl.zFar = f; }
void glCullFace( GLenum m ) { gl.cullFace = m; }
void glAlphaFunc( GLenum f, GLclampf r ) { }
void glViewport( GLint x, GLint y, GLsizei w, GLsizei h ) { gl.vx = x; gl.vy = y; gl.vw = w; gl.vh = h; }
void glScissor( GLint x, GLint y, GLsizei w, GLsizei h ) { gl.sx = x; gl.sy = y; gl.sw = w; gl.sh = h; }
void glTexEnvf( GLenum t, GLenum p, GLfloat v ) { if ( p == GL_TEXTURE_ENV_MODE ) { gl.replace = (qboolean)( v == GL_REPLACE ); } }
static void setColor( float r, float g, float b, float a ) {
#define C8( x ) ( (uint32_t)( ( x ) <= 0 ? 0 : ( x ) >= 1 ? 255 : ( x ) * 255 ) )
	gl.argb = C8( a ) << 24 | C8( r ) << 16 | C8( g ) << 8 | C8( b );
}
void glColor4f( GLfloat r, GLfloat g, GLfloat b, GLfloat a ) { setColor( r, g, b, a ); }
void glColor3f( GLfloat r, GLfloat g, GLfloat b ) { setColor( r, g, b, 1 ); }
void glColor3fv( const GLfloat *v ) { setColor( v[0], v[1], v[2], 1 ); }
static uint32_t rgba( const byte *c ) { return (uint32_t)c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2]; }
void glColor4ubv( const GLubyte *v ) { gl.argb = rgba( v ); }
/* nothing to do */
void glClearColor( GLclampf r, GLclampf g, GLclampf b, GLclampf a ) { }
/* The transparent surfaces are only drawn at the end of the picture, so the depth cannot be cleared
 * between the sky scene and the world: every scene lies in front of all of the one before. */
#define FIRST_DEPTH ( 1.0f / 128.0f )   /* the same for each view: there is one table of fog for all */
static float sceneDepth = FIRST_DEPTH;
static qboolean sceneUsed;
typedef struct { int x, y, w, h; float depth; } scene_t;
static scene_t sceneAt[8], sceneNow;        /* the ones of this picture, the last one that was drawn */
static int scenes;
void glClear( GLbitfield m ) {
	int i;
	float most = 0;
	if ( !( m & GL_DEPTH_BUFFER_BIT ) || !sceneUsed ) {
		return;
	}
	/* in front of what is there already, but only in this part of the screen: the views of several
	   players on top of each other are more than the depth can hold */
	if ( scenes == 8 ) {
		scenes--;
		sceneAt[7].x = sceneAt[7].y = 0;
		sceneAt[7].w = sceneAt[7].h = 4096;
	} else {
		sceneAt[scenes] = sceneNow;
	}
	sceneAt[scenes++].depth = sceneDepth;
	for ( i = 0; i < scenes; i++ ) {
		const scene_t *o = &sceneAt[i];
		if ( gl.vx < o->x + o->w && o->x < gl.vx + gl.vw && gl.vy < o->y + o->h && o->y < gl.vy + gl.vh ) {
			most = Q_max( most, o->depth );
		}
	}
	sceneDepth = most ? most * 16384.0f : FIRST_DEPTH;
	sceneUsed = qfalse;
}
/* a scene nobody would see: the next one there gets the same depth as if it had been drawn */
void JK_SkipScene( int x, int y, int w, int h ) {
	gl.vx = x;
	gl.vy = gl.screenH - y - h;
	gl.vw = w;
	gl.vh = h;
	glClear( GL_DEPTH_BUFFER_BIT );
	sceneNow.x = gl.vx;
	sceneNow.y = gl.vy;
	sceneNow.w = w;
	sceneNow.h = h;
	sceneUsed = qtrue;
}
void glClearDepth( GLclampd d ) { }
void glClearStencil( GLint s ) { }
void glColorMask( GLboolean r, GLboolean g, GLboolean b, GLboolean a ) { }
void glStencilFunc( GLenum f, GLint r, GLuint m ) { }
void glStencilMask( GLuint m ) { }
void glStencilOp( GLenum a, GLenum b, GLenum c ) { }
void glLineWidth( GLfloat w ) { }
void glPolygonOffset( GLfloat f, GLfloat u ) { }
void glPolygonMode( GLenum f, GLenum m ) { }
void glShadeModel( GLenum m ) { }
void glHint( GLenum t, GLenum m ) { }
static float fogDensity, fogMode;
void glFogf( GLenum p, GLfloat v ) {
	switch ( p ) {
	case GL_FOG_MODE: fogMode = v; break;
	case GL_FOG_DENSITY: fogDensity = v; break;
	case GL_FOG_START: fog.start = v; break;
	case GL_FOG_END: fog.end = v; break;
	}
	fog.density = fogMode == GL_LINEAR ? 0 : fogDensity;
}
void glFogi( GLenum p, GLint v ) { glFogf( p, v ); }
void glFogfv( GLenum p, const GLfloat *v ) {
	fogOwn = (qboolean)!( v[0] == v[1] && v[1] == v[2] && ( v[0] == 0 || v[0] == 1 ) );
	if ( fogOwn ) {
		VectorCopy( v, fog.color );
	}
}
void glClipPlane( GLenum p, const GLdouble *e ) { }
void glPixelStorei( GLenum p, GLint v ) { }
void glDrawBuffer( GLenum m ) { }
void glFinish( void ) { }
void glFlush( void ) { }
GLenum glGetError( void ) { return GL_NO_ERROR; }
const GLubyte *glGetString( GLenum n ) { return (const GLubyte *)""; }
void glGetBooleanv( GLenum p, GLboolean *v ) { *v = 0; }
void glGetFloatv( GLenum p, GLfloat *v ) { *v = 0; }
void glGetIntegerv( GLenum p, GLint *v ) { *v = p == GL_MAX_TEXTURE_SIZE ? 256 : 0; }
void glReadPixels( GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, GLvoid *p ) { }
void glCopyTexSubImage2D( GLenum t, GLint l, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h ) { }

/* ------------------------------------------------------------- textures */
void glGenTextures( GLsizei n, GLuint *t ) {
	int i;
	while ( n-- ) {
		for ( i = 1; i < TEXTURES && texs[i].slot; i++ ) {
		}
		if ( i == TEXTURES ) {
			Com_Error( ERR_DROP, "out of textures" );
		}
		texs[i].slot = JKB_NewTexture() + 1;
		*t++ = i;
	}
}
void glDeleteTextures( GLsizei n, const GLuint *t ) {
	while ( n-- ) {
		if ( *t < TEXTURES && texs[*t].slot ) {
			JKB_FreeTexture( texs[*t].slot - 1 );
			memset( &texs[*t], 0, sizeof( texs[0] ) );
		}
		t++;
	}
}
void glBindTexture( GLenum t, GLuint n ) { gl.tex = n < TEXTURES ? n : 0; }
void glTexParameterf( GLenum t, GLenum p, GLfloat v ) {
	if ( p == GL_TEXTURE_WRAP_S ) { texs[gl.tex].clampU = v != GL_REPEAT; }
	if ( p == GL_TEXTURE_WRAP_T ) { texs[gl.tex].clampV = v != GL_REPEAT; }
}
void glTexParameteri( GLenum t, GLenum p, GLint v ) { glTexParameterf( t, p, v ); }
void glTexImage2D( GLenum t, GLint level, GLint inf, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const GLvoid *p ) {
	if ( level == 0 && gl.tex && texs[gl.tex].slot ) {
		JKB_Upload( texs[gl.tex].slot - 1, w, h, (const uint8_t *)p, inf == GL_RGBA || inf == GL_RGBA4 || inf == GL_RGBA8 );
	}
}
void glTexSubImage2D( GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const GLvoid *p ) {
	if ( !x && !y && l == 0 && gl.tex && texs[gl.tex].slot ) {
		JKB_Upload( texs[gl.tex].slot - 1, w, h, (const uint8_t *)p, 1 );
	}
}
void JK_UploadPacked( const void *data, int size ) {
	if ( gl.tex && texs[gl.tex].slot ) {
		JKB_UploadPacked( texs[gl.tex].slot - 1, data, size );
	}
}

/* -------------------------------------------------------------- drawing */
static int factor( GLenum f ) {
	switch ( f ) {
	case GL_ZERO: return JK_ZERO;
	case GL_ONE: case GL_SRC_ALPHA_SATURATE: return JK_ONE;
	case GL_DST_COLOR: case GL_SRC_COLOR: return JK_OTHER;
	case GL_ONE_MINUS_DST_COLOR: case GL_ONE_MINUS_SRC_COLOR: return JK_INV_OTHER;
	case GL_SRC_ALPHA: return JK_SRC_ALPHA;
	case GL_ONE_MINUS_SRC_ALPHA: return JK_INV_SRC_ALPHA;
	case GL_DST_ALPHA: return JK_DST_ALPHA;
	}
	return JK_INV_DST_ALPHA;
}

/* from clip space to the screen; set by window() */
static float winX, winY, winW, winH, winZ, winLeft, winTop, winRight, winBottom;
static jkClip_t winClip;
static void window( void ) {
	winW = 0.5f * gl.vw;
	winX = gl.vx + winW;
	winH = -0.5f * gl.vh;
	winY = gl.screenH - gl.vy + winH;
	/* the range of the depth: the weapon in front of everything, the sky behind */
	winZ = sceneDepth * ( gl.zNear >= 1 ? 0.0005f : gl.zFar < 0.5f ? 16.0f : 1.0f );
	/* what is outside of the view does not have to be drawn; several players have a part of the screen each */
	winLeft = gl.vx;
	winRight = gl.vx + gl.vw;
	winTop = gl.screenH - gl.vy - gl.vh;
	winBottom = gl.screenH - gl.vy;
	if ( gl.scissor && gl.sw > 0 && gl.sh > 0 ) {
		int top = gl.screenH - gl.sy - gl.sh, bottom = gl.screenH - gl.sy;
		winClip.x0 = Q_max( gl.sx, 0 ) >> 5;
		winClip.x1 = ( Q_min( gl.sx + gl.sw, gl.screenW ) - 1 ) >> 5;
		winClip.y0 = Q_max( top, 0 ) >> 5;
		winClip.y1 = ( Q_min( bottom, gl.screenH ) - 1 ) >> 5;
	} else {
		winClip.x0 = winClip.y0 = 0;
		winClip.x1 = ( gl.screenW - 1 ) >> 5;
		winClip.y1 = ( gl.screenH - 1 ) >> 5;
	}
}
#define NEARW 1.0f
/* The matrix with the window in it: x / w and y / w are pixels */
static float toScreen[16];
static void screenMatrix( const float *m ) {
	int i;
	for ( i = 0; i < 16; i += 4 ) {
		toScreen[i] = m[i] * winW + m[i + 3] * winX;
		toScreen[i + 1] = m[i + 1] * winH + m[i + 3] * winY;
		toScreen[i + 2] = 0;
		toScreen[i + 3] = m[i + 3];
	}
}
static inline void project( jkVertex_t *o, float x, float y, float w ) {
#ifdef __DREAMCAST__
	w = frsqrt( w * w );        /* quicker than dividing; w > 0 */
#else
	w = 1.0f / w;
#endif
	o->x = x * w;
	o->y = y * w;
	o->z = winZ * w;
}
/* for what is cut at the near plane */
static void corner( const array_t *pos, int i, float *c ) {
	const float *p = (const float *)( pos->p + i * pos->stride ), *m = toScreen;
	float z = pos->size > 2 ? p[2] : 0;
	c[0] = m[0] * p[0] + m[4] * p[1] + m[8] * z + m[12];
	c[1] = m[1] * p[0] + m[5] * p[1] + m[9] * z + m[13];
	c[2] = m[3] * p[0] + m[7] * p[1] + m[11] * z + m[15];
}
/* where a corner is outside: before the near plane, left, above, right, below */
enum { OUT_NEAR = 1, OUT_LEFT = 2, OUT_TOP = 4, OUT_RIGHT = 8, OUT_BOTTOM = 16 };
static unsigned char outside[SHADER_MAX_VERTEXES];

static uint32_t mix( uint32_t a, uint32_t b, float t ) {
	uint32_t r = 0;
	int i;
	for ( i = 0; i < 32; i += 8 ) {
		int x = a >> i & 255, y = b >> i & 255;
		r |= (uint32_t)( x + ( y - x ) * t ) << i;
	}
	return r;
}


#ifdef JK_BENCH
#include <arch/timer.h>
extern int jk_ct[8];
#define COUNT( n, by ) ( jk_ct[n] += ( by ) )
#else
#define COUNT( n, by )
#endif
/* The usual case of what draw() does with the corners: three floats every 16 bytes, not the flat projection.
 * COLORS: they have one each. Written from the end to the start, which the SH4 has instructions for. -> any | all << 8 */
template<bool COLORS> static int corners( const float *p, const byte *t, int tStep, const byte *c, int cStep, uint32_t argb, int n ) {
	const float left = winLeft, right = winRight, top = winTop, bottom = winBottom, depth = winZ;
	unsigned char *where = outside;
	float *o = &out[0].v + 1;
	uint32_t was = COLORS ? ~*(const uint32_t *)c : 0;
	int any = 0, all = 255;
	do {
		float x = *p++, y = *p++, z = *p++, w = 1;
		int at = OUT_NEAR;
		p++;
#ifdef __DREAMCAST__
		mat_trans_nodiv( x, y, z, w );
#else
		const float *m = toScreen, px = x, py = y;
		x = m[0] * px + m[4] * py + m[8] * z + m[12];
		y = m[1] * px + m[5] * py + m[9] * z + m[13];
		w = m[3] * px + m[7] * py + m[11] * z + m[15];
#endif
		if ( COLORS ) {
			const uint32_t now = *(const uint32_t *)c;
			c += cStep;
			if ( now != was ) {
				was = now;
				argb = ( now & 0xff00ff00 ) | ( now >> 16 & 255 ) | ( now & 255 ) << 16;
			}
		}
		*(uint32_t *)o = argb;
		*--o = ( (const float *)t )[1];
		*--o = ( (const float *)t )[0];
		t += tStep;
		if ( w >= NEARW ) {
#ifdef __DREAMCAST__
			w = frsqrt( w * w );
#else
			w = 1.0f / w;
#endif
			x *= w;
			y *= w;
			*--o = depth * w;
			*--o = y;
			*--o = x;
			o += 3;
			at = 0;
			if ( x < left ) { at = OUT_LEFT; } else if ( x > right ) { at = OUT_RIGHT; }
			if ( y < top ) { at |= OUT_TOP; } else if ( y > bottom ) { at |= OUT_BOTTOM; }
		}
		o += 10;
		*where++ = at;
		any |= at;
		all &= at;
	} while ( --n );
	return any | all << 8;
}
int jk_skySeen;            /* counts the pieces of sky in the pictures of the level: without one nothing behind it is drawn */
float jk_coarse = 1;       /* 1-10: how much coarser far things have to be, so that the corners fit in the memory of the chip */
int jk_sameTriangles;      /* the list is that of the last call: the strips are known */
static float fogSent;
static void setState( jkState_t &s, bool st ) {
	s.texture = gl.texOn && gl.tex && texs[gl.tex].slot && st ? texs[gl.tex].slot - 1 : -1;
	s.clip = winClip;
	s.clampU = texs[gl.tex].clampU;
	s.clampV = texs[gl.tex].clampV;
	s.src = gl.blend ? factor( gl.src ) : JK_ONE;
	s.dst = gl.blend ? factor( gl.dst ) : JK_ZERO;
	s.depth = !gl.depthTest ? JK_DEPTH_ALWAYS : gl.depthFunc == GL_EQUAL ? JK_DEPTH_EQUAL : JK_DEPTH_GEQUAL;
	s.depthWrite = gl.depthWrite && gl.depthTest;
	/* the picture of the menu and the status bar has to lie over blended surfaces */
	s.list = gl.alphaTest && !gl.blend && gl.depthTest ? JK_LIST_PUNCH : gl.blend || !gl.depthTest ? JK_LIST_BLEND : JK_LIST_OPAQUE;
	if ( gl.alphaTest && s.list == JK_LIST_BLEND && !gl.blend ) {
		s.src = JK_SRC_ALPHA;
		s.dst = JK_INV_SRC_ALPHA;
	}
	if ( fogOn && fogOwn && gl.zNear < 1 && gl.zFar >= 0.5f && ( s.list != JK_LIST_BLEND || ( s.src == JK_SRC_ALPHA && s.dst == JK_INV_SRC_ALPHA ) ) ) {
		s.fog = 1;
		if ( fog.depth != winZ || fogSent != fog.density + fog.color[0] + fog.color[1] + fog.color[2] + fog.start + fog.end ) {
			fog.depth = winZ;
			fogSent = fog.density + fog.color[0] + fog.color[1] + fog.color[2] + fog.start + fog.end;
			JKB_Fog( &fog );
		}
	}
}
/* index: 32 bits or, with idx NULL, 0..count-1 */
static void draw( const array_t *pos, const array_t *st, const array_t *col, int nv, const glIndex_t *idx, int count ) {
	jkState_t s = {};
	int i, n = 0;
	int any, all;
	uint32_t argb;
	float sign;
	qboolean ortho, reuse, whole = qtrue;

	if ( nv <= 0 || nv > SHADER_MAX_VERTEXES ) {
		return;
	}
	reuse = (qboolean)( same.on && same.points && !gl.dirty && same.nv == nv && same.p == pos->p );
	COUNT( 0, 1 ); COUNT( reuse ? 1 : 2, reuse ? 1 : nv ); COUNT( 3, count );
	same.points = same.on;
	same.nv = nv;
	same.p = pos->p;
	if ( gl.dirty ) {
		mul( gl.m[1][gl.sp[1]], gl.m[0][gl.sp[0]], gl.mvp );
		gl.dirty = qfalse;
	}
	if ( gl.depthTest ) {
		sceneUsed = qtrue;
		sceneNow.x = gl.vx;
		sceneNow.y = gl.vy;
		sceneNow.w = gl.vw;
		sceneNow.h = gl.vh;
	}
	window();
	{
		/* everything of a corner at once; what is the same for all has the step 0 */
		static const float none[2] = { 0, 0 };
		const byte *t = st ? st->p : (const byte *)none, *c = (const byte *)&argb;
		int tStep = st ? st->stride : 0, cStep = 0;
		uint32_t was, now;
		jkVertex_t *o = out;
		argb = gl.replace ? 0xffffffff : gl.argb;
		if ( !gl.replace && col ) {
			c = col->p;
			cStep = col->stride;
			was = ~*(const uint32_t *)c;
		} else {
			was = argb;
		}
		if ( reuse ) {
			for ( i = nv; i > 0; i--, o++, t += tStep, c += cStep ) {
				o->u = ( (const float *)t )[0];
				o->v = ( (const float *)t )[1];
				if ( ( now = *(const uint32_t *)c ) != was ) {
					was = now;
					argb = ( now & 0xff00ff00 ) | ( now >> 16 & 255 ) | ( now & 255 ) << 16;
				}
				o->argb = argb;
			}
			any = same.any;
			all = same.all;
		} else {
			const byte *p = pos->p;
			const int step = pos->stride;
			const bool flat = pos->size < 3;
			const float left = winLeft, right = winRight, top = winTop, bottom = winBottom;
			unsigned char *where = outside;
			screenMatrix( gl.mvp );
			ortho = (qboolean)( gl.mvp[3] == 0 && gl.mvp[7] == 0 && gl.mvp[11] == 0 );
#ifdef __DREAMCAST__
			{
				static matrix_t forLoad;        // has the alignment
				memcpy( forLoad, toScreen, sizeof( forLoad ) );
				mat_load( &forLoad );
			}
#endif
			any = 0;
			all = 255;
			i = nv;
			if ( !ortho && !flat && step == 16 ) {
				all = cStep ? corners<true>( (const float *)p, t, tStep, c, cStep, argb, nv ) : corners<false>( (const float *)p, t, tStep, c, cStep, argb, nv );
				any = all & 255;
				all >>= 8;
				i = 0;
			}
			for ( ; i > 0; i--, o++, t += tStep, c += cStep, p += step ) {
				float x = ( (const float *)p )[0], y = ( (const float *)p )[1], z = flat ? 0 : ( (const float *)p )[2], w = 1;
				int at;
#ifdef __DREAMCAST__
				mat_trans_nodiv( x, y, z, w );
#else
				const float *m = toScreen, px = x, py = y;
				x = m[0] * px + m[4] * py + m[8] * z + m[12];
				y = m[1] * px + m[5] * py + m[9] * z + m[13];
				w = m[3] * px + m[7] * py + m[11] * z + m[15];
#endif
				o->u = ( (const float *)t )[0];
				o->v = ( (const float *)t )[1];
				if ( ( now = *(const uint32_t *)c ) != was ) {
					was = now;
					argb = ( now & 0xff00ff00 ) | ( now >> 16 & 255 ) | ( now & 255 ) << 16;
				}
				o->argb = argb;
				at = OUT_NEAR;
				if ( ortho ) {
					project( o, x, y, w );
					at = 0;
				} else if ( w >= NEARW ) {
					project( o, x, y, w );
					at = 0;
					if ( o->x < left ) { at = OUT_LEFT; } else if ( o->x > right ) { at = OUT_RIGHT; }
					if ( o->y < top ) { at |= OUT_TOP; } else if ( o->y > bottom ) { at |= OUT_BOTTOM; }
				}
				*where++ = at;
				any |= at;
				all &= at;
			}
			same.any = any;
			same.all = all;
		}
	}
	if ( all ) {
		return;             /* nothing of it is on the screen */
	}

	setState( s, st != NULL );

	i = gl.cull ? gl.cullFace : 0;
	if ( reuse && same.triangles && same.idx == (const GLuint *)idx && same.count == count && same.cull == i ) {
		if ( same.n ) {
			jk_sameTriangles = 1;
			JKB_Triangles( &s, out, idxOut, same.n );
			jk_sameTriangles = 0;
		}
		return;
	}
	same.idx = (const GLuint *)idx;
	same.count = count;
	same.cull = i;
	sign = gl.cullFace == GL_FRONT ? 1 : -1;
	i = 0;
	if ( idx && !any && count < MAX_TMP - 3 ) {      /* all of it is inside: the usual case */
		const glIndex_t *t = idx, *end = idx + count / 3 * 3;
		unsigned short *to = idxOut;
		i = count;
		for ( ; t < end; t += 3 ) {
			const int a = t[0], b = t[1], c = t[2];
			if ( gl.cull ) {
				const jkVertex_t *va = &out[a], *vb = &out[b], *vc = &out[c];
				const float ax = va->x, ay = va->y;
				if ( ( ( vb->x - ax ) * ( vc->y - ay ) - ( vc->x - ax ) * ( vb->y - ay ) ) * sign <= 0 ) {
					COUNT( 5, 3 );
					continue;
				}
			}
			to[0] = a;
			to[1] = b;
			to[2] = c;
			to += 3;
		}
		n = to - idxOut;
	}
	for ( ; i + 2 < count; i += 3 ) {
		int a = idx ? idx[i] : i, b = idx ? idx[i + 1] : i + 1, c = idx ? idx[i + 2] : i + 2;
		int oa = outside[a], ob = outside[b], oc = outside[c];
		if ( oa & ob & oc ) {
			COUNT( 4, 3 );
			continue;
		}
		if ( !( ( oa | ob | oc ) & OUT_NEAR ) ) {
			if ( gl.cull ) {
				float ax = out[a].x, ay = out[a].y;
				if ( ( ( out[b].x - ax ) * ( out[c].y - ay ) - ( out[c].x - ax ) * ( out[b].y - ay ) ) * sign <= 0 ) {
					COUNT( 5, 3 );
					continue;
				}
			}
			idxOut[n++] = a;
			idxOut[n++] = b;
			idxOut[n++] = c;
			if ( n > MAX_TMP - 3 ) {
				JKB_Triangles( &s, out, idxOut, n );
				n = 0;
				whole = qfalse;
			}
		} else {
			/* cut at the near plane: three or four corners */
			static const unsigned short fan[6] = { 0, 1, 2, 0, 2, 3 };
			jkVertex_t p[4];
			float cp[3][3];
			int v[3], k, q = 0;
			whole = qfalse;
			v[0] = a; v[1] = b; v[2] = c;
			for ( k = 0; k < 3; k++ ) {
				corner( pos, v[k], cp[k] );
			}
			for ( k = 0; k < 3; k++ ) {
				int x = v[k], y = v[( k + 1 ) % 3];
				const float *cx = cp[k], *cy = cp[( k + 1 ) % 3];
				bool ix = !( outside[x] & OUT_NEAR ), iy = !( outside[y] & OUT_NEAR );
				if ( ix ) {
					p[q++] = out[x];
				}
				if ( ix != iy ) {
					float t = ( NEARW - cx[2] ) / ( cy[2] - cx[2] );
					p[q].u = out[x].u + ( out[y].u - out[x].u ) * t;
					p[q].v = out[x].v + ( out[y].v - out[x].v ) * t;
					p[q].argb = mix( out[x].argb, out[y].argb, t );
					project( &p[q++], cx[0] + ( cy[0] - cx[0] ) * t, cx[1] + ( cy[1] - cx[1] ) * t, NEARW );
				}
			}
			if ( gl.cull ) {
				float area = ( p[1].x - p[0].x ) * ( p[2].y - p[0].y ) - ( p[2].x - p[0].x ) * ( p[1].y - p[0].y );
				if ( gl.cullFace == GL_FRONT ? area <= 0 : area >= 0 ) {
					continue;
				}
			}
			JKB_Triangles( &s, p, fan, q == 4 ? 6 : 3 );
		}
	}
	same.triangles = (qboolean)( whole && same.on );
	same.n = n;
	if ( n ) {
		JKB_Triangles( &s, out, idxOut, n );
	}
}

/* ---- surfaces of the level, straight from the packed corners to the screen: tr_surface.cpp, RB_Direct.
 * They wait in out[], which nobody else uses between RB_BeginSurface and RB_EndSurface. */
static int worldVerts, worldIndexes;
/* Textures: st[0], st[1] + st[2], st[3] per unit. uv, light: also kept there, if not NULL. -> 1: done;
 * 2: no room, first JK_WorldEnd() */
template<bool MODEL> static int directAdd( const packedVert_t *v, const short *xyz, const short *mst, int nv, const float *st, float scale,
		const unsigned short *idx, int count, int cull, float *uv, float *light, const jkLight_t *lit ) {
	/* room for some cuts, which make up to four corners and six indexes of a triangle */
	if ( worldVerts + nv + nv / 4 + 16 > SHADER_MAX_VERTEXES || worldIndexes + count + count / 4 + 48 > MAX_TMP - 3 ) {
		return 2;
	}
	if ( !worldVerts ) {
		if ( gl.dirty ) {
			mul( gl.m[1][gl.sp[1]], gl.m[0][gl.sp[0]], gl.mvp );
			gl.dirty = qfalse;
		}
		if ( gl.depthTest ) {
			sceneUsed = qtrue;
			sceneNow.x = gl.vx;
			sceneNow.y = gl.vy;
			sceneNow.w = gl.vw;
			sceneNow.h = gl.vh;
		}
		window();
		screenMatrix( gl.mvp );
		for ( int i = 0; i < 12; i++ ) {
			toScreen[i] *= scale;
		}
#ifdef __DREAMCAST__
		static matrix_t forLoad;        // has the alignment
		memcpy( forLoad, toScreen, sizeof( forLoad ) );
		mat_load( &forLoad );
#endif
		same.points = qfalse;
	}
	COUNT( 6, nv );
	const float left = winLeft, right = winRight, top = winTop, bottom = winBottom, depth = winZ;
	const float s0 = st[0], t0 = st[1], s1 = st[2], t1 = st[3];
	const int first = worldVerts;
	unsigned char *where = outside + first;
	float *o = &out[first].v + 1;
	const packedVert_t *p = v;
	const short *q3 = xyz, *qt = mst;
	const int step = MODEL ? 4 : sizeof( packedVert_t ) / 2;
	uint32_t was = MODEL ? 0 : ~*(const uint32_t *)p->color, argb = 0;
	int any = 0, all = 255, n = nv;
	do {
		float x = q3[0], y = q3[1], z = q3[2], w = 1;
		int at = 0;
#ifdef __DREAMCAST__
		mat_trans_nodiv( x, y, z, w );
#else
		const float *m = toScreen, px = x, py = y;
		x = m[0] * px + m[4] * py + m[8] * z + m[12];
		y = m[1] * px + m[5] * py + m[9] * z + m[13];
		w = m[3] * px + m[7] * py + m[11] * z + m[15];
#endif
		if ( MODEL ) {
			*--o = qt[1] * t1;
			*--o = qt[0] * s1;
			qt += 2;
		} else {
			const uint32_t now = *(const uint32_t *)p->color;
			if ( now != was ) {
				was = now;
				argb = ( now & 0xff00ff00 ) | ( now >> 16 & 255 ) | ( now & 255 ) << 16;
			}
			*(uint32_t *)o = argb;
			*--o = t0 + p->st[1] * t1;
			*--o = s0 + p->st[0] * s1;
			p++;
		}
		q3 += step;
		if ( w < NEARW ) {
			at = OUT_NEAR;
			o += 10;
		} else {
#ifdef __DREAMCAST__
			w = frsqrt( w * w );
#else
			w = 1.0f / w;
#endif
			x *= w;
			y *= w;
			*--o = depth * w;
			*--o = y;
			*--o = x;
			o += 13;
			if ( x < left ) { at = OUT_LEFT; } else if ( x > right ) { at = OUT_RIGHT; }
			if ( y < top ) { at |= OUT_TOP; } else if ( y > bottom ) { at |= OUT_BOTTOM; }
		}
		*where++ = at;
		any |= at;
		all &= at;
	} while ( --n );
	if ( all ) {
		return 1;
	}
	if ( MODEL && lit ) {		/* what RB_CalcDiffuseColor does */
		const float *sine = lit->sine, d0 = lit->dir[0], d1 = lit->dir[1], d2 = lit->dir[2];
		const float a0 = lit->ambient[0], a1 = lit->ambient[1], a2 = lit->ambient[2], l0 = lit->directed[0], l1 = lit->directed[1], l2 = lit->directed[2];
		const float m0 = lit->most[0], m1 = lit->most[1], m2 = lit->most[2];
		const uint32_t alpha = lit->alpha << 24;
		const uint32_t dark = alpha | (int)a0 << 16 | (int)a1 << 8 | (int)a2;
		jkVertex_t *c = out + first;
		for ( q3 = xyz + 3, n = nv; n > 0; n--, q3 += 4, c++ ) {
			const int k = *q3, lat = ( k >> 8 & 255 ) * 4, lng = ( k & 255 ) * 4;
			const float side = sine[lng], in = ( sine[( lat + 256 ) & 1023] * d0 + sine[lat] * d1 ) * side + sine[( lng + 256 ) & 1023] * d2;
			if ( in <= 0 ) {
				c->argb = dark;
			} else {
				float r = a0 + in * l0, g = a1 + in * l1, b = a2 + in * l2;
				if ( r > m0 ) { r = m0; }
				if ( g > m1 ) { g = m1; }
				if ( b > m2 ) { b = m2; }
				c->argb = alpha | (int)r << 16 | (int)g << 8 | (int)b;
			}
		}
	}
	int more = first + nv;          /* corners that the near plane makes */
	unsigned short *to = idxOut + worldIndexes;
	const unsigned short *end = idx + count / 3 * 3;
	const float sign = gl.cullFace == GL_FRONT ? 1 : -1;
	cull = cull && gl.cull;
	if ( !any && !cull ) {
		while ( idx < end ) {
			*to++ = *idx++ + first;
		}
	} else for ( ; idx < end; idx += 3 ) {
		const int a = idx[0] + first, b = idx[1] + first, c = idx[2] + first;
		if ( outside[a] & outside[b] & outside[c] ) {
			continue;
		}
		if ( ( outside[a] | outside[b] | outside[c] ) & OUT_NEAR ) {
			float cp[3][3];
			int k, q = more;
			if ( more + 4 > SHADER_MAX_VERTEXES || to - idxOut > MAX_TMP - 8 ) {
				continue;
			}
			for ( k = 0; k < 3; k++ ) {
				const short *c3 = xyz + idx[k] * step;
				const float *m = toScreen;
				cp[k][0] = m[0] * c3[0] + m[4] * c3[1] + m[8] * c3[2] + m[12];
				cp[k][1] = m[1] * c3[0] + m[5] * c3[1] + m[9] * c3[2] + m[13];
				cp[k][2] = m[3] * c3[0] + m[7] * c3[1] + m[11] * c3[2] + m[15];
			}
			for ( k = 0; k < 3; k++ ) {
				const int l = k == 2 ? 0 : k + 1, x = idx[k], y = idx[l];
				const jkVertex_t *ox = &out[x + first], *oy = &out[y + first];
				const bool ix = cp[k][2] >= NEARW, iy = cp[l][2] >= NEARW;
				if ( ix ) {
					out[q] = *ox;
					if ( !MODEL && light ) {
						light[q * 2] = v[x].light[0] * ( 1.0f / 65535 );
						light[q * 2 + 1] = v[x].light[1] * ( 1.0f / 65535 );
					}
					q++;
				}
				if ( ix != iy ) {
					const float t = ( NEARW - cp[k][2] ) / ( cp[l][2] - cp[k][2] );
					out[q].u = ox->u + ( oy->u - ox->u ) * t;
					out[q].v = ox->v + ( oy->v - ox->v ) * t;
					out[q].argb = mix( ox->argb, oy->argb, t );
					if ( !MODEL && light ) {
						light[q * 2] = ( v[x].light[0] + ( v[y].light[0] - v[x].light[0] ) * t ) * ( 1.0f / 65535 );
						light[q * 2 + 1] = ( v[x].light[1] + ( v[y].light[1] - v[x].light[1] ) * t ) * ( 1.0f / 65535 );
					}
					project( &out[q++], cp[k][0] + ( cp[l][0] - cp[k][0] ) * t, cp[k][1] + ( cp[l][1] - cp[k][1] ) * t, NEARW );
				}
			}
			if ( q - more < 3 ) {
				continue;
			}
			if ( cull ) {
				const jkVertex_t *p0 = &out[more];
				if ( ( ( p0[1].x - p0->x ) * ( p0[2].y - p0->y ) - ( p0[2].x - p0->x ) * ( p0[1].y - p0->y ) ) * sign <= 0 ) {
					continue;
				}
			}
			for ( k = more + 2; k < q; k++ ) {
				*to++ = more;
				*to++ = k - 1;
				*to++ = k;
			}
			more = q;
			continue;
		}
		if ( cull ) {
			const float ax = out[a].x, ay = out[a].y;
			if ( ( ( out[b].x - ax ) * ( out[c].y - ay ) - ( out[c].x - ax ) * ( out[b].y - ay ) ) * sign <= 0 ) {
				continue;
			}
		}
		to[0] = a;
		to[1] = b;
		to[2] = c;
		to += 3;
	}
	if ( uv ) {
		uv += first * 2;
		for ( int i = first; i < more; i++ ) {
			*uv++ = out[i].u;
			*uv++ = out[i].v;
		}
	}
	if ( !MODEL && light ) {
		light += first * 2;
		for ( p = v, n = nv; n > 0; n--, p++ ) {
			*light++ = p->light[0] * ( 1.0f / 65535 );
			*light++ = p->light[1] * ( 1.0f / 65535 );
		}
	}
	worldVerts = more;
	worldIndexes = to - idxOut;
	return 1;
}
int JK_WorldAdd( const packedVert_t *v, int nv, const float *st, float scale, const unsigned short *idx, int count, int cull, float *uv, float *light ) {
	return directAdd<false>( v, v->xyz, NULL, nv, st, scale, idx, count, cull, uv, light, NULL );
}
/* the same for a model that does not move inside: MD3 corners with their normals, shorts for the texture; lit: NULL if its light is not needed */
int JK_ModelAdd( const short *xyz, const short *mst, int nv, float stScale, float scale, const unsigned short *idx, int count, const jkLight_t *lit ) {
	const float st[4] = { 0, 0, stScale, stScale };
	return directAdd<true>( NULL, xyz, mst, nv, st, scale, idx, count, 1, NULL, NULL, lit );
}
int JK_WorldWaits( void ) { return worldIndexes; }
/* One stage of all that waits, with the state of GL. argb 0: the colors of the corners, only before another color was used;
 * uv: other places in the texture, NULL: as they are */
void JK_WorldStage( int stage, unsigned argb, const float *uv ) {
	jkState_t s = {};
	int i;
	if ( argb ) {
		for ( i = 0; i < worldVerts; i++ ) {
			out[i].argb = argb;
		}
	}
	if ( uv ) {
		for ( i = 0; i < worldVerts; i++, uv += 2 ) {
			out[i].u = uv[0];
			out[i].v = uv[1];
		}
	}
	setState( s, true );
	jk_sameTriangles = stage > 0;
	JKB_Triangles( &s, out, idxOut, worldIndexes );
	jk_sameTriangles = 0;
}
void JK_WorldEnd( void ) { worldVerts = worldIndexes = 0; }

#define PTR( a ) void gl##a##Pointer
static void setArray( array_t *a, int size, int type, int stride, const void *p, int elem ) {
	a->p = (const byte *)p;
	a->size = size;
	a->type = type;
	a->stride = stride ? stride : elem;
}
PTR( Vertex )( GLint n, GLenum t, GLsizei s, const GLvoid *p ) { setArray( &gl.pos, n, t, s, p, n * 4 ); }
PTR( TexCoord )( GLint n, GLenum t, GLsizei s, const GLvoid *p ) { setArray( &gl.st, n, t, s, p, n * 4 ); }
PTR( Color )( GLint n, GLenum t, GLsizei s, const GLvoid *p ) { setArray( &gl.col, n, t, s, p, n ); }
PTR( Normal )( GLenum t, GLsizei s, const GLvoid *p ) { }
static void clientState( GLenum a, qboolean on ) {
	if ( a == GL_VERTEX_ARRAY ) { gl.pos.on = on; }
	if ( a == GL_TEXTURE_COORD_ARRAY ) { gl.st.on = on; }
	if ( a == GL_COLOR_ARRAY ) { gl.col.on = on; }
}
void glEnableClientState( GLenum a ) { clientState( a, qtrue ); }
void glDisableClientState( GLenum a ) { clientState( a, qfalse ); }

void glDrawElements( GLenum mode, GLsizei count, GLenum type, const GLvoid *indices ) {
	const glIndex_t *idx = (const glIndex_t *)indices;
	int i, max = -1;
	if ( mode != GL_TRIANGLES || !gl.pos.p ) {
		return;
	}
	if ( same.on && same.locked > 0 ) {
		max = same.locked - 1;
	} else for ( i = 0; i < count; i++ ) {
		if ( (int)idx[i] > max ) {
			max = idx[i];
		}
	}
	draw( &gl.pos, gl.st.on ? &gl.st : NULL, gl.col.on ? &gl.col : NULL, max + 1, idx, count );
}
void glDrawArrays( GLenum mode, GLint first, GLsizei count ) { }
void glArrayElement( GLint i ) { }

void glBegin( GLenum p ) { gl.prim = p; gl.n = 0; }
void glVertex3f( GLfloat x, GLfloat y, GLfloat z ) {
	if ( gl.n < 1024 ) {
		float *v = imXyz[gl.n];
		v[0] = x; v[1] = y; v[2] = z;
		imSt[gl.n][0] = curSt[0];
		imSt[gl.n][1] = curSt[1];
		imCol[gl.n++] = ( gl.argb & 0xff00ff00 ) | ( gl.argb >> 16 & 255 ) | ( gl.argb & 255 ) << 16;
	}
}
void glVertex2f( GLfloat x, GLfloat y ) { glVertex3f( x, y, 0 ); }
void glVertex3fv( const GLfloat *v ) { glVertex3f( v[0], v[1], v[2] ); }
void glTexCoord2f( GLfloat s, GLfloat t ) { curSt[0] = s; curSt[1] = t; }
void glTexCoord2fv( const GLfloat *v ) { curSt[0] = v[0]; curSt[1] = v[1]; }
void glEnd( void ) {
	static glIndex_t idx[3072];
	array_t p = { (byte *)imXyz, 16, GL_FLOAT, 3 }, t = { (byte *)imSt, 8, GL_FLOAT, 2 }, c = { (byte *)imCol, 4, 0, 4 };
	int i, n = 0;
#define TRI( a, b, d ) ( idx[n] = a, idx[n + 1] = b, idx[n + 2] = d, n += 3 )
	switch ( gl.prim ) {
	case GL_TRIANGLES:
		for ( i = 0; i + 2 < gl.n; i += 3 ) { TRI( i, i + 1, i + 2 ); }
		break;
	case GL_TRIANGLE_STRIP:
		for ( i = 0; i + 2 < gl.n; i++ ) { if ( i & 1 ) { TRI( i + 1, i, i + 2 ); } else { TRI( i, i + 1, i + 2 ); } }
		break;
	case GL_TRIANGLE_FAN:
	case GL_POLYGON:
		for ( i = 1; i + 1 < gl.n; i++ ) { TRI( 0, i, i + 1 ); }
		break;
	case GL_QUADS:
		for ( i = 0; i + 3 < gl.n; i += 4 ) { TRI( i, i + 1, i + 2 ); TRI( i, i + 2, i + 3 ); }
		break;
	}
	draw( &p, &t, &c, gl.n, idx, n );
	gl.n = 0;
}

void glColor4ub( GLubyte r, GLubyte g, GLubyte b, GLubyte a ) { gl.argb = (uint32_t)a << 24 | r << 16 | g << 8 | b; }
void glCallList( GLuint l ) { }
GLuint glGenLists( GLsizei n ) { return 1; }
void glDeleteLists( GLuint l, GLsizei n ) { }
void glNewList( GLuint l, GLenum m ) { }
void glEndList( void ) { }
void glCopyTexImage2D( GLenum t, GLint l, GLenum f, GLint x, GLint y, GLsizei w, GLsizei h, GLint b ) { }
void glGetDoublev( GLenum p, GLdouble *v ) { *v = 0; }
void glTexParameterfv( GLenum t, GLenum p, const GLfloat *v ) { }

/* --------------------------------------------------------------- window */
static qboolean inFrame;
static void beginFrame( void ) {
	JKB_BeginFrame();
	sceneDepth = FIRST_DEPTH;
	scenes = 0;
	sceneUsed = qfalse;
}
window_t WIN_Init( const windowDesc_t *desc, glconfig_t *c ) {
	window_t w = {};
	memset( &gl, 0, sizeof( gl ) );
	gl.zFar = 1;
	gl.argb = 0xffffffff;
	gl.texOn = gl.depthTest = gl.depthWrite = qtrue;
	gl.depthFunc = GL_LEQUAL;
	gl.mode = 1;
	glLoadIdentity();
	gl.mode = 0;
	glLoadIdentity();
	JKB_Init( &c->vidWidth, &c->vidHeight );
	gl.screenW = c->vidWidth;
	gl.screenH = c->vidHeight;
	c->colorBits = 16;
	c->depthBits = 32;
	c->stencilBits = 0;
	c->displayFrequency = 60;
	c->isFullscreen = qtrue;
	if ( !inFrame ) {
		beginFrame();
		inFrame = qtrue;
	}
	w.handle = &gl;
	w.api = GRAPHICS_API_OPENGL;
	return w;
}
#ifdef JK_BENCH
int jk_ct[8];
#endif
void WIN_Present( window_t *window ) {
#ifdef JK_BENCH         /* EXTRA=-DJK_BENCH: time and amounts for comparisons of two programs */
	extern int jk_stepFrame;
	if ( jk_stepFrame % 20 == 0 ) {
		printf( "[FT] %d %llu\n[CT] draws %d reuse %d corners %d indices %d outside %d culled %d\n", jk_stepFrame, (unsigned long long)timer_us_gettime64(),
				jk_ct[0], jk_ct[1], jk_ct[2], jk_ct[3], jk_ct[4], jk_ct[5] );
	}
	memset( jk_ct, 0, sizeof( jk_ct ) );
#endif
	JKB_EndFrame();
	beginFrame();
}
void WIN_SetGamma( glconfig_t *c, byte r[256], byte g[256], byte b[256] ) { }
void WIN_Shutdown( void ) { }
void *WIN_GL_GetProcAddress( const char *n ) {
	return !strcmp( n, "glLockArraysEXT" ) ? (void *)lock : !strcmp( n, "glUnlockArraysEXT" ) ? (void *)unlock : NULL;
}
qboolean WIN_GL_ExtensionSupported( const char *n ) { return (qboolean)!strcmp( n, "GL_EXT_compiled_vertex_array" ); }
