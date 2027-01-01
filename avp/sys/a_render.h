/* The picture: engine/avp/src/renderer/opengl.c hands over triangles on the screen, a_pvr.c (Dreamcast)
 * or a_soft.c (PC, for tests) draws them. */
#ifndef A_RENDER_H
#define A_RENDER_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* pixels; z: larger is nearer, proportional to 1/w within one triangle. oargb is added after the texture. */
typedef struct { float x, y, z, u, v; uint32_t argb, oargb; } arVertex_t;

/* blend factors in the order of the PowerVR2 */
enum { AR_ZERO, AR_ONE, AR_OTHER, AR_INV_OTHER, AR_SRC_ALPHA, AR_INV_SRC_ALPHA };
enum { AR_OPAQUE, AR_PUNCH, AR_BLEND };

/* compared as memory: fill every byte */
typedef struct {
	int16_t texture;            /* 0: none */
	uint8_t list, src, dst;
	uint8_t always;             /* no test of the depth */
	uint8_t write;              /* of the depth */
	uint8_t nearest;
} arState_t;

/* a triangle, or with AR_POLYGON in a: c corners from b on, convex */
typedef struct { unsigned short a, b, c; } arTriangle_t;
#define AR_POLYGON 0xffff

void AR_Init( void );
void AR_Begin( void );          /* may be called again before AR_End() */
void AR_End( void );            /* shows the picture */
void AR_Background( uint32_t rgb );
void AR_Triangles( const arState_t *s, const arVertex_t *v, int corners, const arTriangle_t *t, int n );

/* what the head of a finished texture says; the data follows */
typedef struct {
	uint32_t magic;
	uint16_t w, h;              /* of the picture */
	uint16_t tw, th;            /* of the texture; 0: rows of RGB565 for the menu */
	uint8_t format, vq, mips, holes;
	uint32_t size, unused[3];
} arPacked_t;                   /* 32 bytes; made by tools/convert.py */
#define AR_MAGIC 0x54505641     /* "AVPT" */
enum { AR_1555, AR_565 };

int AR_NewTexture( int w, int h, const uint8_t *rgba );     /* powers of two; 0: no room */
int AR_NewPacked( const arPacked_t *p );
void AR_Unpack( const arPacked_t *p, uint16_t *rgb565 );    /* w * h */
void AR_UpdateTexture( int t, int x, int y, int w, int h, const uint8_t *rgba );
void AR_FreeTexture( int t );
int AR_HasHoles( int t );
/* the menu: 640x480, RGB565 */
void AR_ShowSurface( const uint16_t *p );
#ifdef __cplusplus
}
#endif
#endif
