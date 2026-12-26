/*
 * The OpenGL calls of the renderer, turned into triangles for rt_pvr.c (Dreamcast)
 * or rt_soft.c (PC). Only what the renderer needs: one texture unit, no
 * stencil, no lines. GPL-3.0-or-later.
 */
#ifdef __DREAMCAST__
#include <dc/matrix.h>
#endif
#include "../../engine/et/renderer/tr_local.h"
#include "et_local.h"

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
	qboolean texOn, blend, depthTest, cull, alphaTest, depthWrite, replace;
	GLenum src, dst, depthFunc, cullFace;
	float zNear, zFar;
	int vx, vy, vw, vh;
	int screenH;
	/* glBegin */
	GLenum prim;
	int n;
} gl;

#define MAX_TMP 8192
static float imXyz[1024][4];
static float imSt[1024][2];
static uint32_t imCol[1024];
static float curSt[2];
static rtVertex_t out[SHADER_MAX_VERTEXES + 8];
static float clipPos[SHADER_MAX_VERTEXES][4];
static unsigned short idxOut[MAX_TMP];

#define TEXTURES 1280
static struct { short slot; byte clampU, clampV; } texs[TEXTURES];

int qglMajorVersion = 1, qglMinorVersion = 1, qglesMajorVersion, qglesMinorVersion;
void ( APIENTRYP qglActiveTextureARB )( GLenum );
void ( APIENTRYP qglClientActiveTextureARB )( GLenum );
void ( APIENTRYP qglMultiTexCoord2fARB )( GLenum, GLfloat, GLfloat );
/* set, so that the renderer draws with qglDrawElements */
static struct {
	qboolean on, points, triangles;     // locked; what of the last call is still right
	const GLuint *idx;
	int nv, count, n, cull;
} same;     // the passes of a surface have the same points: they are calculated once
static void lock( GLint f, GLsizei n ) { same.on = qtrue; same.points = same.triangles = qfalse; }
static void unlock( void ) { same.on = qfalse; }
void ( APIENTRYP qglLockArraysEXT )( GLint, GLsizei ) = lock;
void ( APIENTRYP qglUnlockArraysEXT )( void ) = unlock;
const GLubyte *( *qglGetStringi )( GLenum, GLuint );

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
void qglMatrixMode( GLenum m ) { gl.mode = m == GL_PROJECTION; }
void qglLoadMatrixf( const GLfloat *m ) { memcpy( CUR, m, 64 ); gl.dirty = qtrue; }
void qglLoadIdentity( void ) {
	memset( CUR, 0, 64 );
	CUR[0] = CUR[5] = CUR[10] = CUR[15] = 1;
	gl.dirty = qtrue;
}
void qglPushMatrix( void ) { if ( gl.sp[gl.mode] < 7 ) { memcpy( gl.m[gl.mode][gl.sp[gl.mode] + 1], CUR, 64 ); gl.sp[gl.mode]++; } }
void qglPopMatrix( void ) { if ( gl.sp[gl.mode] ) { gl.sp[gl.mode]--; gl.dirty = qtrue; } }
static void multiply( const float *m ) {
	float o[16];
	mul( CUR, m, o );
	qglLoadMatrixf( o );
}
void qglTranslatef( GLfloat x, GLfloat y, GLfloat z ) {
	float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1 };
	multiply( m );
}
void qglOrtho( GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f ) {
	float m[16] = { 2 / ( r - l ), 0, 0, 0, 0, 2 / ( t - b ), 0, 0, 0, 0, -2 / ( f - n ), 0,
					-( r + l ) / ( r - l ), -( t + b ) / ( t - b ), -( f + n ) / ( f - n ), 1 };
	multiply( m );
}

/* ---------------------------------------------------------------- state */
static qboolean *cap( GLenum c ) {
	static qboolean other;
	switch ( c ) {
	case GL_TEXTURE_2D: return &gl.texOn;
	case GL_BLEND: return &gl.blend;
	case GL_DEPTH_TEST: return &gl.depthTest;
	case GL_CULL_FACE: return &gl.cull;
	case GL_ALPHA_TEST: return &gl.alphaTest;
	}
	other = qfalse;
	return &other;
}
void qglEnable( GLenum c ) { *cap( c ) = qtrue; }
void qglDisable( GLenum c ) { *cap( c ) = qfalse; }
GLboolean qglIsEnabled( GLenum c ) { return *cap( c ); }
void qglBlendFunc( GLenum s, GLenum d ) { gl.src = s; gl.dst = d; }
void qglDepthFunc( GLenum f ) { gl.depthFunc = f; }
void qglDepthMask( GLboolean f ) { gl.depthWrite = f; }
void qglDepthRange( GLclampd n, GLclampd f ) { gl.zNear = n; gl.zFar = f; }
void qglCullFace( GLenum m ) { gl.cullFace = m; }
void qglAlphaFunc( GLenum f, GLclampf r ) { }
void qglViewport( GLint x, GLint y, GLsizei w, GLsizei h ) { gl.vx = x; gl.vy = y; gl.vw = w; gl.vh = h; }
void qglScissor( GLint x, GLint y, GLsizei w, GLsizei h ) { }
void qglTexEnvf( GLenum t, GLenum p, GLfloat v ) { if ( p == GL_TEXTURE_ENV_MODE ) { gl.replace = v == GL_REPLACE; } }
static void setColor( float r, float g, float b, float a ) {
#define C8( x ) ( (uint32_t)( ( x ) <= 0 ? 0 : ( x ) >= 1 ? 255 : ( x ) * 255 ) )
	gl.argb = C8( a ) << 24 | C8( r ) << 16 | C8( g ) << 8 | C8( b );
}
void qglColor4f( GLfloat r, GLfloat g, GLfloat b, GLfloat a ) { setColor( r, g, b, a ); }
void qglColor3f( GLfloat r, GLfloat g, GLfloat b ) { setColor( r, g, b, 1 ); }
void qglColor3fv( const GLfloat *v ) { setColor( v[0], v[1], v[2], 1 ); }
static uint32_t rgba( const byte *c ) { return (uint32_t)c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2]; }
void qglColor4ubv( const GLubyte *v ) { gl.argb = rgba( v ); }
/* where nothing is drawn, from the next picture on */
void qglClearColor( GLclampf r, GLclampf g, GLclampf b, GLclampf a ) {
	uint32_t old = gl.argb;
	setColor( r, g, b, 1 );
	RTB_ClearColor( gl.argb & 0xffffff );
	gl.argb = old;
}
/* The transparent surfaces are only drawn at the end of the picture, so the depth cannot be cleared
 * between the sky scene and the world: every scene lies in front of all of the one before. */
static float sceneDepth = 1;
static qboolean sceneUsed;
void qglClear( GLbitfield m ) {
	if ( ( m & GL_DEPTH_BUFFER_BIT ) && sceneUsed ) {
		sceneDepth *= 16384.0f;
		sceneUsed = qfalse;
	}
}
void qglClearDepth( GLclampd d ) { }
void qglClearStencil( GLint s ) { }
void qglColorMask( GLboolean r, GLboolean g, GLboolean b, GLboolean a ) { }
void qglStencilFunc( GLenum f, GLint r, GLuint m ) { }
void qglStencilMask( GLuint m ) { }
void qglStencilOp( GLenum a, GLenum b, GLenum c ) { }
void qglLineWidth( GLfloat w ) { }
void qglPolygonOffset( GLfloat f, GLfloat u ) { }
void qglPolygonMode( GLenum f, GLenum m ) { }
void qglShadeModel( GLenum m ) { }
void qglHint( GLenum t, GLenum m ) { }
void qglFogf( GLenum p, GLfloat v ) { }
void qglFogi( GLenum p, GLint v ) { }
void qglFogfv( GLenum p, const GLfloat *v ) { }
void qglClipPlane( GLenum p, const GLdouble *e ) { }
void qglPixelStorei( GLenum p, GLint v ) { }
void qglDrawBuffer( GLenum m ) { }
void qglFinish( void ) { }
void qglFlush( void ) { }
GLenum qglGetError( void ) { return GL_NO_ERROR; }
const GLubyte *qglGetString( GLenum n ) { return (const GLubyte *)""; }
void qglGetBooleanv( GLenum p, GLboolean *v ) { *v = 0; }
void qglGetFloatv( GLenum p, GLfloat *v ) { *v = 0; }
void qglGetIntegerv( GLenum p, GLint *v ) { *v = p == GL_MAX_TEXTURE_SIZE ? 256 : 0; }
void qglReadPixels( GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, GLvoid *p ) { }
void qglCopyTexSubImage2D( GLenum t, GLint l, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h ) { }

/* ------------------------------------------------------------- textures */
void qglGenTextures( GLsizei n, GLuint *t ) {
	int i;
	while ( n-- ) {
		for ( i = 1; i < TEXTURES && texs[i].slot; i++ ) {
		}
		if ( i == TEXTURES ) {
			ri.Error( ERR_DROP, "out of textures" );
		}
		texs[i].slot = RTB_NewTexture() + 1;
		*t++ = i;
	}
}
void qglDeleteTextures( GLsizei n, const GLuint *t ) {
	while ( n-- ) {
		if ( *t < TEXTURES && texs[*t].slot ) {
			RTB_FreeTexture( texs[*t].slot - 1 );
			memset( &texs[*t], 0, sizeof( texs[0] ) );
		}
		t++;
	}
}
void qglBindTexture( GLenum t, GLuint n ) { gl.tex = n < TEXTURES ? n : 0; }
void qglTexParameterf( GLenum t, GLenum p, GLfloat v ) {
	if ( p == GL_TEXTURE_WRAP_S ) { texs[gl.tex].clampU = v != GL_REPEAT; }
	if ( p == GL_TEXTURE_WRAP_T ) { texs[gl.tex].clampV = v != GL_REPEAT; }
}
void qglTexParameteri( GLenum t, GLenum p, GLint v ) { qglTexParameterf( t, p, v ); }
void qglTexImage2D( GLenum t, GLint level, GLint inf, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const GLvoid *p ) {
	if ( level == 0 && gl.tex && texs[gl.tex].slot ) {
		RTB_Upload( texs[gl.tex].slot - 1, w, h, p, inf == GL_RGBA || inf == GL_RGBA4 || inf == GL_RGBA8 );
	}
}
void qglTexSubImage2D( GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const GLvoid *p ) {
	if ( !x && !y && l == 0 && gl.tex && texs[gl.tex].slot ) {
		RTB_Upload( texs[gl.tex].slot - 1, w, h, p, 1 );
	}
}
void RT_UploadPacked( const void *data, int size ) {
	if ( gl.tex && texs[gl.tex].slot ) {
		RTB_UploadPacked( texs[gl.tex].slot - 1, data, size );
	}
}

/* -------------------------------------------------------------- drawing */
static int factor( GLenum f ) {
	switch ( f ) {
	case GL_ZERO: return RT_ZERO;
	case GL_ONE: case GL_SRC_ALPHA_SATURATE: return RT_ONE;
	case GL_DST_COLOR: case GL_SRC_COLOR: return RT_OTHER;
	case GL_ONE_MINUS_DST_COLOR: case GL_ONE_MINUS_SRC_COLOR: return RT_INV_OTHER;
	case GL_SRC_ALPHA: return RT_SRC_ALPHA;
	case GL_ONE_MINUS_SRC_ALPHA: return RT_INV_SRC_ALPHA;
	case GL_DST_ALPHA: return RT_DST_ALPHA;
	}
	return RT_INV_DST_ALPHA;
}

/* from clip space to the screen; set by window() */
static float winX, winY, winW, winH, winZ, winRight, winTop, winBottom;
static qboolean part;            // the view is not the whole screen
static void window( void ) {
	winW = 0.5f * gl.vw;
	winX = gl.vx + winW;
	winH = -0.5f * gl.vh;
	winY = gl.screenH - gl.vy + winH;
	/* the range of the depth: the weapon in front of everything, the sky behind */
	winZ = sceneDepth * ( gl.zNear >= 1 ? 0.0005f : gl.zFar < 0.5f ? 16.0f : 1.0f );
	winRight = gl.vx + gl.vw;
	winBottom = gl.screenH - gl.vy;
	winTop = winBottom - gl.vh;
	part = gl.vx > 0 || winTop > 0 || winRight < glConfig.vidWidth || gl.vy > 0;
}
static inline void project( rtVertex_t *o, const float *c ) {
	float w = 1.0f / c[3];
	o->x = winX + c[0] * w * winW;
	o->y = winY + c[1] * w * winH;
	o->z = winZ * w;
}
/* where a corner is outside: before the near plane, left, above, right, below */
enum { OUT_NEAR = 1, OUT_LEFT = 2, OUT_TOP = 4, OUT_RIGHT = 8, OUT_BOTTOM = 16, OUT_SIDES = 30 };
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

#define NEARW 1.0f

/* a polygon on the screen, cut at the four sides of the view. The PowerVR2 could do this only for
 * whole tiles of 32 pixels, and half of 480 is none. Returns the number of corners, up to 7. */
static int cutSides( rtVertex_t *p, int n ) {
	rtVertex_t q[9];
	int side, i;
	for ( side = 0; side < 4 && n > 2; side++ ) {
		float edge = side == 0 ? gl.vx : side == 1 ? winRight : side == 2 ? winTop : winBottom, sign = side & 1 ? -1 : 1;
		int m = 0;
#define DIST( v ) ( ( ( side < 2 ? ( v )->x : ( v )->y ) - edge ) * sign )
		for ( i = 0; i < n; i++ ) {
			const rtVertex_t *a = &p[i], *b = &p[i + 1 == n ? 0 : i + 1];
			float da = DIST( a ), db = DIST( b );
			if ( da >= 0 && m < 8 ) {
				q[m++] = *a;
			}
			if ( ( da >= 0 ) != ( db >= 0 ) && m < 8 ) {
				float t = da / ( da - db ), ka, kb;
				rtVertex_t *o = &q[m++];
				o->x = a->x + ( b->x - a->x ) * t;
				o->y = a->y + ( b->y - a->y ) * t;
				o->z = a->z + ( b->z - a->z ) * t;
				ka = a->z * ( 1 - t ) / o->z;       /* z is 1/w: linear on the screen, u and v are not */
				kb = b->z * t / o->z;
				o->u = a->u * ka + b->u * kb;
				o->v = a->v * ka + b->v * kb;
				o->argb = mix( a->argb, b->argb, kb );
				o->more = mix( a->more, b->more, kb );
			}
		}
#undef DIST
		memcpy( p, q, m * sizeof( *p ) );
		n = m;
	}
	return n;
}

static float fogScale;
static uint32_t fogAt[SHADER_MAX_VERTEXES];     /* 0..255 */
void RT_Fog( float depth, const byte *rgb ) {
	fogScale = depth > 0 ? 255 / depth : 0;
	if ( fogScale ) {
		RTB_FogColor( rgb[0] << 16 | rgb[1] << 8 | rgb[2] );
	}
	same.points = qfalse;
}
/* What the fog does to the corners. With what is already there multiplied, white has to stay in the
 * distance and not the color of the fog; where something is added, nothing. */
static int fog( const rtState_t *s, int nv ) {
	int i, half = s->src == RT_OTHER && s->dst == RT_OTHER;
	if ( s->src == RT_ONE && s->dst == RT_ZERO || s->src == RT_SRC_ALPHA && s->dst == RT_INV_SRC_ALPHA ) {
		for ( i = 0; i < nv; i++ ) {
			out[i].more = fogAt[i] << 24;
		}
		return RT_MORE_FOG;
	}
	for ( i = 0; i < nv; i++ ) {
		uint32_t c = out[i].argb, f = fogAt[i], k = 256 - f;
		out[i].argb = ( c & 0xff000000 ) | ( ( c & 0xff00ff ) * k >> 8 & 0xff00ff ) | ( ( c & 0xff00 ) * k >> 8 & 0xff00 );
		out[i].more = s->src == RT_OTHER || s->dst == RT_OTHER ? ( half ? f >> 1 : f ) * 0x10101 : 0;
	}
	return RT_MORE_COLOR;
}

int rt_sameTriangles;      /* the list is that of the last call: the strips are known */
/* index: 32 bits or, with idx NULL, 0..count-1 */
static void draw( const array_t *pos, const array_t *st, const array_t *col, int nv, const glIndex_t *idx, int count ) {
	rtState_t s;
	int i, n = 0;
	const float *m = gl.mvp;
	qboolean ortho, reuse, front, whole = qtrue;

	if ( nv <= 0 || nv > SHADER_MAX_VERTEXES ) {
		return;
	}
	reuse = same.on && same.points && !gl.dirty && same.nv == nv;
	same.points = same.on;
	same.nv = nv;
	if ( gl.dirty ) {
		mul( gl.m[1][gl.sp[1]], gl.m[0][gl.sp[0]], gl.mvp );
		gl.dirty = qfalse;
	}
	sceneUsed |= gl.depthTest;
#ifdef __DREAMCAST__
	if ( !reuse ) {
		static matrix_t forLoad;        // has the alignment
		memcpy( forLoad, m, sizeof( forLoad ) );
		mat_load( &forLoad );
	}
#endif
	ortho = m[3] == 0 && m[7] == 0 && m[11] == 0;
	window();
	if ( ortho ) {
		winZ = sceneDepth * 32;     // text lies over the weapon
	}
	for ( i = 0; i < nv && !reuse; i++ ) {
		const float *p = (const float *)( pos->p + i * pos->stride );
		float z = pos->size > 2 ? p[2] : 0, *c = clipPos[i];
#ifdef __DREAMCAST__
		float x = p[0], y = p[1], w = 1;
		mat_trans_nodiv( x, y, z, w );
		c[0] = x;
		c[1] = y;
		c[3] = w;
#else
		c[0] = m[0] * p[0] + m[4] * p[1] + m[8] * z + m[12];
		c[1] = m[1] * p[0] + m[5] * p[1] + m[9] * z + m[13];
		c[3] = m[3] * p[0] + m[7] * p[1] + m[11] * z + m[15];
#endif
		if ( fogScale ) {
			int f = c[3] * fogScale;
			fogAt[i] = f < 0 ? 0 : f > 255 ? 255 : f;
		}
		if ( ortho ) {
			project( &out[i], c );
			outside[i] = 0;
		} else if ( c[3] >= NEARW ) {
			rtVertex_t *o = &out[i];
			project( o, c );
			outside[i] = ( o->x < gl.vx ? OUT_LEFT : o->x > winRight ? OUT_RIGHT : 0 ) | ( o->y < winTop ? OUT_TOP : o->y > winBottom ? OUT_BOTTOM : 0 );
		} else {
			outside[i] = OUT_NEAR;
		}
	}
	if ( st ) {
		const char *t = (const char *)st->p;
		for ( i = 0; i < nv; i++, t += st->stride ) {
			out[i].u = ( (const float *)t )[0];
			out[i].v = ( (const float *)t )[1];
		}
	}
	if ( gl.replace || !col ) {
		uint32_t argb = gl.replace ? 0xffffffff : gl.argb;
		for ( i = 0; i < nv; i++ ) {
			out[i].argb = argb;
		}
	} else {
		for ( i = 0; i < nv; i++ ) {
			out[i].argb = rgba( col->p + i * col->stride );
		}
	}

	s.texture = gl.texOn && gl.tex && texs[gl.tex].slot && st ? texs[gl.tex].slot - 1 : -1;
	s.clampU = texs[gl.tex].clampU;
	s.clampV = texs[gl.tex].clampV;
	s.src = gl.blend ? factor( gl.src ) : RT_ONE;
	s.dst = gl.blend ? factor( gl.dst ) : RT_ZERO;
	s.depth = !gl.depthTest ? RT_DEPTH_ALWAYS : gl.depthFunc == GL_EQUAL ? RT_DEPTH_EQUAL : RT_DEPTH_GEQUAL;
	s.depthWrite = gl.depthWrite && gl.depthTest;
	/* the picture of the menu and the status bar has to lie over blended surfaces */
	s.list = gl.alphaTest && !gl.blend && gl.depthTest ? RT_LIST_PUNCH : gl.blend || !gl.depthTest ? RT_LIST_BLEND : RT_LIST_OPAQUE;
	if ( gl.alphaTest && s.list == RT_LIST_BLEND && !gl.blend ) {
		s.src = RT_SRC_ALPHA;
		s.dst = RT_INV_SRC_ALPHA;
	}
	s.pad = 0;
	s.more = fogScale && !ortho ? fog( &s, nv ) : RT_MORE_NONE;
	if ( !s.more ) {
		for ( i = 0; i < nv; i++ ) {
			out[i].more = 0;
		}
	}

	i = gl.cull ? gl.cullFace : 0;
	if ( reuse && same.triangles && same.idx == idx && same.count == count && same.cull == i ) {
		if ( same.n ) {
			rt_sameTriangles = 1;
			RTB_Triangles( &s, out, idxOut, same.n );
			rt_sameTriangles = 0;
		}
		return;
	}
	same.idx = idx;
	same.count = count;
	same.cull = i;
	front = gl.cullFace == GL_FRONT;
	for ( i = 0; i + 2 < count; i += 3 ) {
		int a = idx ? idx[i] : i, b = idx ? idx[i + 1] : i + 1, c = idx ? idx[i + 2] : i + 2;
		int oa = outside[a], ob = outside[b], oc = outside[c];
		if ( oa & ob & oc ) {
			continue;
		}
		if ( !( ( oa | ob | oc ) & ( part ? OUT_NEAR | OUT_SIDES : OUT_NEAR ) ) ) {
			if ( gl.cull ) {
				float ax = out[a].x, ay = out[a].y;
				float area = ( out[b].x - ax ) * ( out[c].y - ay ) - ( out[c].x - ax ) * ( out[b].y - ay );
				if ( front ? area <= 0 : area >= 0 ) {
					continue;
				}
			}
			idxOut[n++] = a;
			idxOut[n++] = b;
			idxOut[n++] = c;
			if ( n > MAX_TMP - 3 ) {
				RTB_Triangles( &s, out, idxOut, n );
				n = 0;
				whole = qfalse;
			}
		} else {
			/* cut at the near plane: three or four corners; at the sides of a view of a split screen: up to eight */
			static const unsigned short fan[18] = { 0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5, 0, 5, 6, 0, 6, 7 };
			rtVertex_t p[9];
			int v[3], k, q = 0;
			whole = qfalse;
			v[0] = a; v[1] = b; v[2] = c;
			for ( k = 0; k < 3; k++ ) {
				int x = v[k], y = v[( k + 1 ) % 3];
				qboolean ix = clipPos[x][3] >= NEARW, iy = clipPos[y][3] >= NEARW;
				if ( ix ) {
					p[q++] = out[x];
				}
				if ( ix != iy ) {
					float t = ( NEARW - clipPos[x][3] ) / ( clipPos[y][3] - clipPos[x][3] ), e[4];
					e[0] = clipPos[x][0] + ( clipPos[y][0] - clipPos[x][0] ) * t;
					e[1] = clipPos[x][1] + ( clipPos[y][1] - clipPos[x][1] ) * t;
					e[3] = NEARW;
					p[q].u = out[x].u + ( out[y].u - out[x].u ) * t;
					p[q].v = out[x].v + ( out[y].v - out[x].v ) * t;
					p[q].argb = mix( out[x].argb, out[y].argb, t );
					p[q].more = mix( out[x].more, out[y].more, t );
					project( &p[q++], e );
				}
			}
			if ( gl.cull ) {
				float area = ( p[1].x - p[0].x ) * ( p[2].y - p[0].y ) - ( p[2].x - p[0].x ) * ( p[1].y - p[0].y );
				if ( gl.cullFace == GL_FRONT ? area <= 0 : area >= 0 ) {
					continue;
				}
			}
			if ( part ) {
				q = cutSides( p, q );
			}
			if ( q > 2 ) {
				RTB_Triangles( &s, p, fan, ( q - 2 ) * 3 );
			}
		}
	}
	same.triangles = whole && same.on;
	same.n = n;
	if ( n ) {
		RTB_Triangles( &s, out, idxOut, n );
	}
}

#define PTR( a ) void qgl##a##Pointer
static void setArray( array_t *a, int size, int type, int stride, const void *p, int elem ) {
	a->p = p;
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
void qglEnableClientState( GLenum a ) { clientState( a, qtrue ); }
void qglDisableClientState( GLenum a ) { clientState( a, qfalse ); }

void qglDrawElements( GLenum mode, GLsizei count, GLenum type, const GLvoid *indices ) {
	const glIndex_t *idx = indices;
	int i, max = -1;
	if ( mode != GL_TRIANGLES || !gl.pos.p ) {
		return;
	}
	if ( same.on && same.points && same.idx == idx && same.count == count ) {
		max = same.nv - 1;
	} else for ( i = 0; i < count; i++ ) {
		if ( (int)idx[i] > max ) {
			max = idx[i];
		}
	}
	draw( &gl.pos, gl.st.on ? &gl.st : NULL, gl.col.on ? &gl.col : NULL, max + 1, idx, count );
}
void qglDrawArrays( GLenum mode, GLint first, GLsizei count ) { }
void qglArrayElement( GLint i ) { }

void qglBegin( GLenum p ) { gl.prim = p; gl.n = 0; }
void qglVertex3f( GLfloat x, GLfloat y, GLfloat z ) {
	if ( gl.n < 1024 ) {
		float *v = imXyz[gl.n];
		v[0] = x; v[1] = y; v[2] = z;
		imSt[gl.n][0] = curSt[0];
		imSt[gl.n][1] = curSt[1];
		imCol[gl.n++] = ( gl.argb & 0xff00ff00 ) | ( gl.argb >> 16 & 255 ) | ( gl.argb & 255 ) << 16;
	}
}
void qglVertex2f( GLfloat x, GLfloat y ) { qglVertex3f( x, y, 0 ); }
void qglVertex3fv( const GLfloat *v ) { qglVertex3f( v[0], v[1], v[2] ); }
void qglTexCoord2f( GLfloat s, GLfloat t ) { curSt[0] = s; curSt[1] = t; }
void qglTexCoord2fv( const GLfloat *v ) { curSt[0] = v[0]; curSt[1] = v[1]; }
void qglEnd( void ) {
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

/* --------------------------------------------------------------- window */
static qboolean inFrame;
static void beginFrame( void ) {
	RTB_BeginFrame();
	sceneDepth = 1.0f / 128.0f;
	sceneUsed = qfalse;
}
void GLimp_Init( void ) {
	memset( &gl, 0, sizeof( gl ) );
	gl.zFar = 1;
	gl.argb = 0xffffffff;
	gl.texOn = gl.depthTest = gl.depthWrite = qtrue;
	gl.depthFunc = GL_LEQUAL;
	gl.mode = 1;
	qglLoadIdentity();
	gl.mode = 0;
	qglLoadIdentity();
	RTB_Init( &glConfig.vidWidth, &glConfig.vidHeight );
	gl.screenH = glConfig.vidHeight;
	glConfig.windowAspect = (float)glConfig.vidWidth / glConfig.vidHeight;
	glConfig.colorBits = 16;
	glConfig.depthBits = 32;
	glConfig.stencilBits = 0;
	glConfig.displayFrequency = 60;
	glConfig.maxActiveTextures = 1;
	glConfig.textureCompression = TC_NONE;
	glConfig.driverType = GLDRV_ICD;
	glConfig.hardwareType = GLHW_GENERIC;
	Q_strncpyz( glConfig.vendor_string, "NEC", sizeof( glConfig.vendor_string ) );
	Q_strncpyz( glConfig.renderer_string, "PowerVR2", sizeof( glConfig.renderer_string ) );
	Q_strncpyz( glConfig.version_string, "1.1", sizeof( glConfig.version_string ) );
	if ( !inFrame ) {
		beginFrame();
		inFrame = qtrue;
	}
	IN_Init( NULL );
}
void GLimp_Shutdown( void ) { IN_Shutdown(); }
void GLimp_EndFrame( void ) {
	extern int rtPictures;
	rtPictures++;
	R_SetDetail( RTB_Corners() );
	RTB_EndFrame();
	beginFrame();
}
void GLimp_LogComment( char *c ) { }
void GLimp_Minimize( void ) { }
void GLimp_SetGamma( unsigned char r[256], unsigned char g[256], unsigned char b[256] ) { }

/* what this port has no use for */
void qglColor4fv( const GLfloat *v ) { setColor( v[0], v[1], v[2], v[3] ); }
void qglPointSize( GLfloat s ) { }
void qglTexParameterfv( GLenum t, GLenum p, const GLfloat *v ) { }
void qglCopyTexImage2D( GLenum t, GLint l, GLenum f, GLint x, GLint y, GLsizei w, GLsizei h, GLint b ) { }
void qglPushAttrib( GLbitfield m ) { }
void qglPopAttrib( void ) { }
void qglRasterPos3fv( const GLfloat *v ) { }
void qglListBase( GLuint b ) { }
void qglCallList( GLuint l ) { }
void qglCallLists( GLsizei n, GLenum t, const GLvoid *l ) { }
void ( *qglPNTrianglesiATI )( GLenum pname, GLint param );
void ( *qglPNTrianglesfATI )( GLenum pname, GLfloat param );
char *glx_extensions_string = "";
int gl_NormalFontBase;
qboolean GLimp_SpawnRenderThread( void ( *function )( void ) ) { return qfalse; }
void *GLimp_RendererSleep( void ) { return NULL; }
void GLimp_FrontEndSleep( void ) { }
void GLimp_WakeRenderer( void *data ) { }
