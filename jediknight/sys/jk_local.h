/* What the parts of the system layer share. GPL-2.0-or-later. */
#ifndef JK_LOCAL_H
#define JK_LOCAL_H
#include <stdint.h>

#ifdef JK2_MODE
#define JK_NAME "jk2"
#else
#define JK_NAME "ja"
#endif
#ifdef __DREAMCAST__
#define JK_BASEPATH "/cd"
#define JK_HOMEPATH "/ram"
#else
#define JK_BASEPATH "."
#define JK_HOMEPATH "/tmp/jk-home"
#endif

void JK_Init( void );
void JK_Fatal( void ) __attribute__( ( noreturn ) );
int JK_HeapUsed( void );
void JK_Steps( void );
void JK_Memory( const char *what );

#include "jk_slow.h"
/* ---- jk_save.cpp */
void JK_SaveInit( void );
void JK_SaveFrame( void );
void JK_SaveForget( void );
extern int jk_piecesRead, jk_piecesMs;

/* ---- the controllers: jk_pad.cpp. Up to two, player 0 is that of the game */
enum { PAD_A = 1, PAD_B = 2, PAD_X = 4, PAD_Y = 8, PAD_START = 16, PAD_UP = 32, PAD_DOWN = 64, PAD_LEFT = 128, PAD_RIGHT = 256,
	PAD_L = 512, PAD_R = 1024 };
typedef struct { int present, buttons, x, y; } jkPad_t;     /* stick: -128..127 */
enum { JK_PADS = 2 };            /* as JK_PLAYERS in jk_split.h */
extern jkPad_t jk_pads[JK_PADS], jk_padTest[JK_PADS];
void JK_PadInit( void );
void JK_Pad( int ms );

/* ---- the picture: jk_gl.cpp turns OpenGL calls into triangles on the screen */
typedef struct {        /* in the order of the PowerVR2 */
	uint32_t flags;
	float x, y, z;      /* pixels; z = 1/w, larger is nearer */
	float u, v;
	uint32_t argb, zero;
} jkVertex_t;

enum { JK_LIST_OPAQUE, JK_LIST_PUNCH, JK_LIST_BLEND };
enum { JK_DEPTH_GEQUAL, JK_DEPTH_EQUAL, JK_DEPTH_ALWAYS };

typedef struct {
	uint8_t x0, y0, x1, y1;         /* the part of the screen that is drawn, in tiles of 32 pixels, last ones included */
} jkClip_t;
typedef struct {
	int list;
	int texture;        /* -1: none */
	uint8_t src, dst;   /* GL factors & 15, JK_* */
	uint8_t depth, depthWrite;
	uint8_t clampU, clampV, fog, pad1;
	jkClip_t clip;
} jkState_t;

/* blend factors in the order of the PowerVR2 */
enum { JK_ZERO, JK_ONE, JK_OTHER, JK_INV_OTHER, JK_SRC_ALPHA, JK_INV_SRC_ALPHA, JK_DST_ALPHA, JK_INV_DST_ALPHA };

/* the fog of the level: a table in the chip, one for the whole picture. density: as GL_EXP2, or 0: from start to end; depth: z of a corner at distance 1 */
typedef struct { float color[3], density, start, end, depth; } jkFog_t;
void JKB_Fog( const jkFog_t *f );       /* from the next picture on */
void JKB_Init( int *w, int *h );
void JKB_BeginFrame( void );
void JKB_EndFrame( void );
void JKB_Triangles( const jkState_t *s, const jkVertex_t *v, const unsigned short *idx, int count );
int JKB_NewTexture( void );
void JKB_FreeTexture( int t );
/* RGBA8888 as OpenGL takes it */
void JKB_Upload( int t, int w, int h, const uint8_t *rgba, int alpha );
void JKB_UploadPacked( int t, const void *data, int size );
void JKB_Screenshot( const char *name );
int JKB_TextureMemory( void );
#endif
