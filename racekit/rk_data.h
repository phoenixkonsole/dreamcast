/* What tools/rk writes and the console reads; whole numbers and floats of the SH4, little end first. z is up, metres.
   (c) 2026 Pascal Papara, GPL v3 */
#ifndef RK_DATA_H
#define RK_DATA_H
#include <stdint.h>
enum { K_TEX, K_BLOCK, K_BATCH, K_VERT, K_INDEX, K_HGT, K_TRI, K_POST, K_GROUND, K_LAYER, K_TREE, K_TREEKIND, K_TREEGRID, K_FLUID, K_GAME, K_MORE, K_PARTS };
typedef struct { char magic[4]; uint32_t bytes, at[K_PARTS], n[K_PARTS];      /* RKT1; n: how many, of K_GAME the bytes */
    char name[32]; float sun[3]; uint32_t ambient, direct, fog; float fog0, fog1; uint16_t sky, map; float skyyaw, mapx, mapy, mapsize;     /* to the sun; no picture: 0xffff */
    float start[8], start2[8];                           /* x, y, z, 0, turn x, y, z, w; the second for the other way round */
    float treex, treey, treecell; uint32_t treenx, treeny; uint32_t texbytes, pad[5]; } TrackHead;
typedef struct { uint32_t at; uint16_t w, h, flags, pad; uint32_t pad2; } TexRec;      /* in the file of the pictures, RKX1; flags: 1 holes, 2 no smaller copies */
typedef struct { float x, y, z, r, scale, near, far; uint32_t vert, batch; uint16_t nvert, nbatch; } BlockRec;    /* seen from near to far */
enum { B_SOLID, B_HOLES, B_GLASS, B_FADE };              /* glass: alpha of the batch; fade: gone where u is 0 or 1, for the edges of roads */
typedef struct { uint16_t tex; uint8_t kind, alpha; uint32_t index, n; } BatchRec;
typedef struct { int16_t p[3]; uint16_t c; int16_t uv[2]; } VertRec;     /* 565; uv: 1024 is once the picture. The last index of a row of triangles has 0x8000 */
typedef struct { uint16_t tex, pad; float per; } LayerRec;               /* pictures per metre */
typedef struct { float x, y, z; uint16_t kind, size; } TreeRec;          /* size: 256 is once */
typedef struct { uint16_t tex, pad; float w, low, high, far; } TreeKind;
typedef struct { float x, y, z, wx, wy, depth, yaw; uint32_t kind, colour; } FluidRec;   /* the middle of the surface; colour with alpha */

typedef struct { float x, y, z, r, h; uint32_t block, n; } LooseRec;       /* K_MORE: things that fly away when a car comes: the middle, and the blocks that show it */

/* cars, RKC1: head, then the meshes, then the pictures; the car looks along x, y is left, z up. The first picture is there once for each colour */
typedef struct { int16_t p[3]; int8_t n[4]; int16_t uv[2]; } CarVert;    /* 4096 is one metre; uv: 1024 is once the picture; n[3]: how much it shines */
typedef struct { uint32_t at; uint16_t nv, ni, pic, pad; } MeshRec;      /* corners, then rows of triangles like those of a track */
typedef struct { uint32_t at, bytes; uint16_t w, h, flags, pad; } PicRec;
enum { M_BODY, M_INSIDE, M_GLASS, M_FRONT, M_REAR, M_KINDS, M_MESHES = 2 * M_KINDS };    /* the second half is for afar */
enum { P_BODY, P_INSIDE, P_GLASS, P_FRONT, P_REAR, P_CARPICS };
typedef struct { char magic[4]; uint32_t bytes, nskin, nwheel; char name[32]; float r, shine; MeshRec mesh[M_MESHES]; PicRec pic[P_CARPICS]; uint32_t skinstep, pad[1]; uint32_t paint[8]; float wheel[8][3]; } CarHead;    /* wheel: where they are when it stands */
#endif
