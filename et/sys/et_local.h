/* What the parts of the system layer share. GPL-3.0-or-later. */
#ifndef RT_LOCAL_H
#define RT_LOCAL_H
#include <stdint.h>

#ifdef __DREAMCAST__
#define RT_BASEPATH "/cd"
#define RT_HOMEPATH "/ram"
#else
#define RT_BASEPATH "."
#define RT_HOMEPATH "/tmp/et-home"
#endif
#ifndef RT_COMMANDLINE
#define RT_COMMANDLINE "+set vm_game 0 +set vm_cgame 0 +set vm_ui 0"
#endif

void *RT_LoadModule( const char *name, void **entry, int ( *syscalls )( int, ... ) );
void *RT_Pack( const void *data, int size, int *packedSize );
int RT_Unpack( const void *packed, int packedSize, void *data, int size );
void RT_Init( void );
void RT_Fatal( void ) __attribute__( ( noreturn ) );
int RT_HeapUsed( void );
int RT_HunkSize( void );
void RT_Steps( void );
void RT_Memory( const char *what );

/* ---- the controllers: et_pad.c; their state is in rtPads (qcommon/split.h) */
void RT_PadInit( void );
void RT_Pad( void );

/* ---- the picture: rt_gl.c turns OpenGL calls into triangles on the screen */
typedef struct {
	float x, y, z;      /* pixels; z = 1/w, larger is nearer */
	float u, v;
	uint32_t argb;
	uint32_t more;      /* added to the color; the highest byte: how much fog there is */
} rtVertex_t;

enum { RT_LIST_OPAQUE, RT_LIST_PUNCH, RT_LIST_BLEND };
enum { RT_DEPTH_GEQUAL, RT_DEPTH_EQUAL, RT_DEPTH_ALWAYS };

typedef struct {
	int list;
	int texture;        /* -1: none */
	uint8_t src, dst;   /* GL factors & 15, RT_BLEND_* */
	uint8_t depth, depthWrite;
	uint8_t clampU, clampV;
	uint8_t more, pad;  /* RT_MORE_* */
} rtState_t;

enum { RT_MORE_NONE, RT_MORE_COLOR, RT_MORE_FOG };

/* blend factors in the order of the PowerVR2 */
enum { RT_ZERO, RT_ONE, RT_OTHER, RT_INV_OTHER, RT_SRC_ALPHA, RT_INV_SRC_ALPHA, RT_DST_ALPHA, RT_INV_DST_ALPHA };

void IN_Init( void *window );
void IN_Frame( void );
void IN_Shutdown( void );
void RTB_Init( int *w, int *h );
void RTB_BeginFrame( void );
void RTB_EndFrame( void );
void RTB_ClearColor( uint32_t rgb );
void RTB_FogColor( uint32_t rgb );      /* one for the whole picture */
void RTB_Triangles( const rtState_t *s, const rtVertex_t *v, const unsigned short *idx, int count );
/* format 0: RGBA8888 as OpenGL takes it; returns a slot */
int RTB_NewTexture( void );
void RTB_FreeTexture( int t );
void RTB_Upload( int t, int w, int h, const uint8_t *rgba, int alpha );
void RTB_UploadPacked( int t, const void *data, int size );
void RTB_Screenshot( const char *name );
int RTB_TextureMemory( void );
int RTB_Corners( void );            /* of this picture */
#endif
