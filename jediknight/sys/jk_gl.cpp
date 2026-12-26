/*
 * The OpenGL calls of the renderer, turned into triangles for jk_pvr.cpp (Dreamcast)
 * or jk_soft.cpp (PC). Only what the renderer needs: one texture unit, no
 * stencil, no lines. GPL-2.0-or-later.
 */
#ifdef __DREAMCAST__
#include <dc/matrix.h>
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
static jkVertex_t out[SHADER_MAX_VERTEXES + 8];
static float clipPos[SHADER_MAX_VERTEXES][4];
static unsigned short idxOut[MAX_TMP];

#define TEXTURES 1280
static struct { short slot; byte clampU, clampV; } texs[TEXTURES];

static struct {
	qboolean on, points, triangles;     // locked; what of the last call is still right
	const GLuint *idx;
	int nv, count, n, cull;
} same;     // the passes of a surface have the same points: they are calculated once
static void lock( GLint f, GLsizei n ) { same.on = qtrue; same.points = same.triangles = qfalse; }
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
static qboolean *cap( GLenum c ) {
	static qboolean other;
	switch ( c ) {
	case GL_TEXTURE_2D: return &gl.texOn;
	case GL_BLEND: return &gl.blend;
	case GL_DEPTH_TEST: return &gl.depthTest;
	case GL_CULL_FACE: return &gl.cull;
	case GL_ALPHA_TEST: return &gl.alphaTest;
	case GL_SCISSOR_TEST: return &gl.scissor;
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
static float sceneDepth = 1;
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
	sceneDepth = most ? most * 16384.0f : 1;
	sceneUsed = qfalse;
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
void glFogf( GLenum p, GLfloat v ) { }
void glFogi( GLenum p, GLint v ) { }
void glFogfv( GLenum p, const GLfloat *v ) { }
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
static inline void project( jkVertex_t *o, const float *c ) {
	float w = 1.0f / c[3];
	o->x = winX + c[0] * w * winW;
	o->y = winY + c[1] * w * winH;
	o->z = winZ * w;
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

#define NEARW 1.0f

int jk_sameTriangles;      /* the list is that of the last call: the strips are known */
/* index: 32 bits or, with idx NULL, 0..count-1 */
static void draw( const array_t *pos, const array_t *st, const array_t *col, int nv, const glIndex_t *idx, int count ) {
	jkState_t s = {};
	int i, n = 0;
	const float *m = gl.mvp;
	qboolean ortho, reuse, front, whole = qtrue;

	if ( nv <= 0 || nv > SHADER_MAX_VERTEXES ) {
		return;
	}
	reuse = (qboolean)( same.on && same.points && !gl.dirty && same.nv == nv );
	same.points = same.on;
	same.nv = nv;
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
#ifdef __DREAMCAST__
	if ( !reuse ) {
		static matrix_t forLoad;        // has the alignment
		memcpy( forLoad, m, sizeof( forLoad ) );
		mat_load( &forLoad );
	}
#endif
	ortho = (qboolean)( m[3] == 0 && m[7] == 0 && m[11] == 0 );
	window();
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
		if ( ortho ) {
			project( &out[i], c );
			outside[i] = 0;
		} else if ( c[3] >= NEARW ) {
			jkVertex_t *o = &out[i];
			project( o, c );
			outside[i] = ( o->x < winLeft ? OUT_LEFT : o->x > winRight ? OUT_RIGHT : 0 ) | ( o->y < winTop ? OUT_TOP : o->y > winBottom ? OUT_BOTTOM : 0 );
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
	front = (qboolean)( gl.cullFace == GL_FRONT );
	for ( i = 0; i + 2 < count; i += 3 ) {
		int a = idx ? idx[i] : i, b = idx ? idx[i + 1] : i + 1, c = idx ? idx[i + 2] : i + 2;
		int oa = outside[a], ob = outside[b], oc = outside[c];
		if ( oa & ob & oc ) {
			continue;
		}
		if ( !( ( oa | ob | oc ) & OUT_NEAR ) ) {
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
				JKB_Triangles( &s, out, idxOut, n );
				n = 0;
				whole = qfalse;
			}
		} else {
			/* cut at the near plane: three or four corners */
			static const unsigned short fan[6] = { 0, 1, 2, 0, 2, 3 };
			jkVertex_t p[4];
			int v[3], k, q = 0;
			whole = qfalse;
			v[0] = a; v[1] = b; v[2] = c;
			for ( k = 0; k < 3; k++ ) {
				int x = v[k], y = v[( k + 1 ) % 3];
				bool ix = clipPos[x][3] >= NEARW, iy = clipPos[y][3] >= NEARW;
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
					project( &p[q++], e );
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
	if ( same.on && same.points && same.idx == (const GLuint *)idx && same.count == count ) {
		max = same.nv - 1;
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
	sceneDepth = 1.0f / 128.0f;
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
void WIN_Present( window_t *window ) {
	JKB_EndFrame();
	beginFrame();
}
void WIN_SetGamma( glconfig_t *c, byte r[256], byte g[256], byte b[256] ) { }
void WIN_Shutdown( void ) { }
void *WIN_GL_GetProcAddress( const char *n ) {
	return !strcmp( n, "glLockArraysEXT" ) ? (void *)lock : !strcmp( n, "glUnlockArraysEXT" ) ? (void *)unlock : NULL;
}
qboolean WIN_GL_ExtensionSupported( const char *n ) { return (qboolean)!strcmp( n, "GL_EXT_compiled_vertex_array" ); }
