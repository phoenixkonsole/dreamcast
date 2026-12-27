// What tools/racerdata/pack.py writes and the console reads. Little endian, places are from the start of the file.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef DATA_H
#define DATA_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PACK_ID 0x31435052              // "RPC1"
#define TAG(a,b,c,d) ((a)|(b)<<8|(c)<<16|(uint32_t)(d)<<24)

typedef struct { uint32_t tag,at,size,count; } PackPart;
typedef struct { uint32_t id,size,parts,tex_size; PackPart part[]; } Pack;

// ---- pictures: one after another in the .TEX file
enum { TEX_565,TEX_1555,TEX_4444 };                     // all of them compressed (VQ)
enum { TEX_MIP=1,TEX_CLAMP=2 };
typedef struct { uint32_t at,size; uint16_t w,h; uint8_t format,flags,pad[2]; } TexInfo;        // TEXI

// ---- what is drawn
enum { LIST_SOLID,LIST_HOLES,LIST_CLEAR };
enum { BATCH_SKY=1,BATCH_FOLLOW=2,BATCH_TWOSIDED=4,BATCH_DECAL=8,BATCH_SHINY=16 };
typedef struct
{
  float c[3],r;                         // middle and size
  uint32_t vfirst,vcount,ifirst,icount; // strips; the last corner of a strip has STRIP_END
  uint16_t tex; uint8_t list,flags;
  uint32_t color,emission;              // of cars
  uint32_t pad;
} Batch;                                                // BATC
                                                        // TNAM: char[24] for each picture
#define STRIP_END 0x8000
typedef struct { float p[3],uv[2]; uint32_t color; } TrackVertex;       // VERT of a track
typedef struct { float p[3],n[3],uv[2]; } CarVertex;                    // VERT of a car
                                                                        // INDX: uint16_t

// ---- tracks
typedef struct
{
  char name[48],maker[48];
  float sky[3],sun[3],fog[3],fog_density;
  float box[2][3];
  int32_t closed;
} TrackInfo;                                            // INFO
typedef struct { float from[3],to[3]; } Line;           // TIME, GRID and SPLI (left and right edge)
typedef struct
{
  float pos[3],dir[3],dolly[3],radius,zoom_edge,zoom_close,zoom_far;
  int32_t flags;
} TrackCam;                                             // TCAM
typedef struct { int32_t type; float grip,roll; } Surface;      // SURF
enum { HIT_WHEEL=1,HIT_BODY=2 };
typedef struct { uint16_t v[3]; uint8_t surface,flags; } HitTri;  // HTRI; the corners are HVER, three floats each
typedef struct { float x,z,cell; int32_t nx,nz; uint32_t start[]; } HitGrid;    // HGRI; HLIS: uint32_t
#define HIT_SPLINE 0x40000000               // in HLIS: triangle of the spline
typedef struct { float p[3],left,right,bend,speed,at; } PathNode;       // PATH: the line to take

// ---- cars
typedef struct { char file[24]; float box[2][3]; int32_t first,count; } CarPart;        // PART; first the full model, then "name#1" with less
enum { GAUGE_STILL,GAUGE_RPM,GAUGE_SPEED };
typedef struct
{
  float x,y,w,h,px,py;                  // middle on a screen of 800x600, up from the bottom; px, py: pivot
  float from,to,angle_from,angle_to;
  int32_t what,tex,inside;     // inside: in the dashboard, in metres
  float z,tilt;                // only there
} Gauge;                                                // GAUG
typedef struct { char name[48],maker[48]; float shadow[2]; int32_t shadow_tex,env_tex; } CarInfo;       // INFO

typedef struct { float u0,v0,u1,v1,w,h; } Letter;       // FONT: the signs from 32 to 126

static inline const void *pack_part(const Pack *p,uint32_t tag,int *count)
{
  uint32_t i;
  for(i=0;i<p->parts;i++)
    if(p->part[i].tag==tag){ if(count)*count=(int)p->part[i].count; return (const char *)p+p->part[i].at; }
  if(count)*count=0;
  return 0;
}

#ifdef __cplusplus
}
#endif
#endif
