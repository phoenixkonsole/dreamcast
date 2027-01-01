/* What the parts of the system layer share. GPL-3.0-or-later. */
#ifndef RT_LOCAL_H
#define RT_LOCAL_H
#include <stdint.h>

#ifdef __DREAMCAST__
#define RT_BASEPATH "/cd"
#define RT_HOMEPATH "/ram"
#else
#define RT_BASEPATH "."
#define RT_HOMEPATH "/tmp/rtcw-home"
#endif
#ifndef RT_COMMANDLINE
#define RT_COMMANDLINE "+set com_basegame demomain +set vm_game 0 +set vm_cgame 0 +set vm_ui 0"
#endif

void *RT_LoadModule( const char *name, void **entry, intptr_t ( *syscalls )( intptr_t, ... ) );
void RT_Init( void );
void RT_Fatal( void ) __attribute__( ( noreturn ) );
int RT_HeapUsed( void );
int RT_HunkSize( void );
void RT_Steps( void );
void RT_Memory( const char *what );

/* ---- the controller: rt_pad.c */
enum { PAD_A = 1, PAD_B = 2, PAD_X = 4, PAD_Y = 8, PAD_START = 16, PAD_UP = 32, PAD_DOWN = 64, PAD_LEFT = 128, PAD_RIGHT = 256,
	PAD_L = 512, PAD_R = 1024 };
void RT_PadInit( void );
void RT_Pad( int buttons, int ms );
float RT_PadStick( float down, int menu );
float RT_AimHelp( int busy, int ms );        /* rt_aim.c */
void RT_AutoStart( const char *places );    /* rt_auto.c */
void RT_TourStart( const char *text );
void RT_Auto( int ms );

/* ---- the picture: rt_gl.c turns OpenGL calls into triangles on the screen */
typedef struct {
	float x, y, z;      /* pixels; z = 1/w, larger is nearer */
	float u, v;
	uint32_t argb;
} rtVertex_t;

enum { RT_LIST_OPAQUE, RT_LIST_PUNCH, RT_LIST_BLEND };
enum { RT_DEPTH_GEQUAL, RT_DEPTH_EQUAL, RT_DEPTH_ALWAYS };

typedef struct {
	int list;
	int texture;        /* -1: none */
	uint8_t src, dst;   /* GL factors & 15, RT_BLEND_* */
	uint8_t depth, depthWrite;
	uint8_t clampU, clampV;
	uint16_t zero;      /* states are compared as memory: no gaps with random contents */
} rtState_t;

/* blend factors in the order of the PowerVR2 */
enum { RT_ZERO, RT_ONE, RT_OTHER, RT_INV_OTHER, RT_SRC_ALPHA, RT_INV_SRC_ALPHA, RT_DST_ALPHA, RT_INV_DST_ALPHA };

void RTB_Init( int *w, int *h );
void RTB_BeginFrame( void );
void RTB_EndFrame( void );
void RTB_Triangles( const rtState_t *s, const rtVertex_t *v, const unsigned short *idx, int count );
/* format 0: RGBA8888 as OpenGL takes it; returns a slot */
int RTB_NewTexture( void );
void RTB_FreeTexture( int t );
void RTB_Upload( int t, int w, int h, const uint8_t *rgba, int alpha );
void RTB_UploadPacked( int t, const void *data, int size );
void RTB_Screenshot( const char *name );
int RTB_TextureMemory( void );
#endif
