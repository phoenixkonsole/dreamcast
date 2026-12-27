/* The picture: r_main.c makes strips of triangles on the screen, r_pvr.c (Dreamcast) or r_soft.c
 * (PC, for tests) draws them. GPL-2.0-or-later, the backends GPL-3.0-or-later. */
#ifndef R_LOCAL_H
#define R_LOCAL_H
#include <stdint.h>

typedef struct {
	float x, y, z;      /* pixels; z = 1/w, larger is nearer */
	float u, v;
	uint32_t argb;
} rtVertex_t;

enum { RT_LIST_OPAQUE, RT_LIST_PUNCH, RT_LIST_BLEND };
enum { RT_DEPTH_GEQUAL, RT_DEPTH_EQUAL, RT_DEPTH_ALWAYS };
/* blend factors in the order of the PowerVR2 */
enum { RT_ZERO, RT_ONE, RT_OTHER, RT_INV_OTHER, RT_SRC_ALPHA, RT_INV_SRC_ALPHA, RT_DST_ALPHA, RT_INV_DST_ALPHA };

typedef struct {
	int list;
	int texture;        /* -1: none */
	uint8_t src, dst;   /* RT_* */
	uint8_t depth, depthWrite;
	uint8_t clampU, clampV;
	uint8_t nearest;
	uint8_t fog;        /* 1: into the fog, 2: a factor for it, becomes white. States are compared as memory: no gaps with random contents */
} rtState_t;

#define RT_LAST 0x8000  /* with the index of the last corner of a strip */

void RTB_Init( void );
void RTB_BeginFrame( void );
void RTB_EndFrame( void );
/* what follows is seen only inside; the borders are multiples of 32 */
void RTB_Clip( int x0, int y0, int x1, int y1 );
void RTB_Strips( const rtState_t *s, const rtVertex_t *v, const unsigned short *strip, int n );
int RTB_NewTexture( void );
void RTB_FreeTexture( int t );
void RTB_Upload( int t, int w, int h, const uint8_t *rgba, int alpha );
int RTB_UploadPacked( int t, const void *data, int size );
/* colours of a picture that is not packed (RGB565), for light that changes */
void RTB_Rect( int t, int x, int y, int w, int h, const uint16_t *p );
unsigned RTB_Texel( int t, int x, int y );
int RTB_TextureMemory( void );
/* how thick it is and its colour; density 0: none */
void RTB_Fog( float density, float r, float g, float b );
int RT_HeapUsed( void );
#endif
