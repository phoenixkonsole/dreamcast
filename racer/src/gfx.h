// Pictures, models and letters on the PowerVR.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef GFX_H
#define GFX_H
#include <dc/pvr.h>
#include "data.h"

#define SKINS 5

typedef struct
{
  const Pack *pack;
  const TexInfo *tex; const char (*names)[24];
  pvr_ptr_t *where;                     // of each picture
  int count;
  pvr_ptr_t skin[SKINS]; int skin_tex;  // other colours of one of them
} Pictures;

typedef struct { float eye[3],left[3],up[3],ahead[3],fov; } View;
typedef struct { float x,y,w,h; } Window;               // on the screen

typedef struct
{
  Pictures pic;
  const Batch *batch; int batches;
  const TrackVertex *tv; const CarVertex *cv; const uint16_t *index;
  pvr_poly_hdr_t *head,*glow;           // glow: what shines on top
} Model;

void gfx_init(void);
int pictures_open(Pictures *p,const Pack *pack,const char *file);
void pictures_close(Pictures *p);
int picture(const Pictures *p,const char *name);        // -1 if it is not there
void model_open(Model *m,const Pack *pack,const char *file,int car);
void model_close(Model *m);
void model_skins(Model *m,const char *name);            // makes cars in other colours

void gfx_begin(const float *back,const float *fog,float density);
void gfx_list(int list);                // LIST_...
void gfx_end(void);
void gfx_view(const Window *w,const View *v);           // for what comes next, once for each list
void gfx_track(const Model *m);
void gfx_part(const Model *m,int first,int count,const float *place,int skin,const float *sun,float shine);
int gfx_seen(const float *p,float r,float *far);

typedef struct { float p[3],u,v; uint32_t color; } Corner;
void gfx_quad(const Pictures *p,int tex,const Corner *c,float nearer);  // in the world; LIST_CLEAR only
void gfx_flat(const Pictures *p,int tex,float x,float y,float w,float h,float turn,uint32_t color,float z); // on the screen
void gfx_box(float x,float y,float w,float h,uint32_t color,float z);
void gfx_lines(const float *xy,int count,int closed,float wide,uint32_t color,float z);
void gfx_font(const Pictures *p);
float gfx_width(const char *s,float size);
void gfx_text(const char *s,float x,float y,float size,uint32_t color,int align);       // align -1 left, 0 middle, 1 right
extern int gfx_triangles;               // corners, in this frame
extern float gfx_far;                   // how far one can see, metres
#endif
