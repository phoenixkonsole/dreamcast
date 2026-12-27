// Pictures, models and letters on the PowerVR.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <kos.h>
#include <math.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"

#define NEAR .12f
#define ROOM 4096                       // corners of a batch, as in tools/racerdata/convert.py

static pvr_vertex_t room[ROOM] __attribute__((aligned(32)));
static float cam[4][4];                 // rows x, y, 0, w on the screen
static float plane[4][4],eye[3],ahead_of[3],view_left[3],view_up[3];
static int list_now;
int gfx_triangles;
float gfx_far=900;

// ------------------------------------------------------------- pictures
void gfx_init(void)
{
  pvr_init_params_t p;
  memset(&p,0,sizeof p);
  p.opb_sizes[0]=PVR_BINSIZE_16;
  p.opb_sizes[2]=PVR_BINSIZE_16;
  p.opb_sizes[4]=PVR_BINSIZE_16;
  p.vertex_buf_size=1024*1024;
  p.opb_overflow_count=3;
  pvr_init(&p);
  pvr_set_zclip(0);
}

static const int modes[]={ PVR_TXRFMT_RGB565,PVR_TXRFMT_ARGB1555,PVR_TXRFMT_ARGB4444 };

int pictures_open(Pictures *p,const Pack *pack,const char *file)
{
  file_t f; char *data; int i;
  memset(p,0,sizeof *p);
  p->pack=pack; p->skin_tex=-1;
  p->tex=pack_part(pack,TAG('T','E','X','I'),&p->count);
  p->names=pack_part(pack,TAG('T','N','A','M'),0);
  p->where=calloc(p->count+1,sizeof *p->where);
  data=memalign(32,pack->tex_size+32);
  f=fs_open(file,O_RDONLY);
  if(f<0||!data){ free(data); return 0; }
  fs_read(f,data,pack->tex_size);
  fs_close(f);
  for(i=0;i<p->count;i++)
  {
    p->where[i]=pvr_mem_malloc(p->tex[i].size);
    if(p->where[i])pvr_txr_load(data+p->tex[i].at,p->where[i],p->tex[i].size);
    else printf("racer: no room for picture %s\n",p->names[i]);
  }
  free(data);
  return 1;
}
void pictures_close(Pictures *p)
{
  int i;
  for(i=0;i<p->count;i++)if(p->where[i])pvr_mem_free(p->where[i]);
  for(i=0;i<SKINS;i++)if(p->skin[i])pvr_mem_free(p->skin[i]);
  free(p->where);
  memset(p,0,sizeof *p);
}
int picture(const Pictures *p,const char *name)
{
  int i;
  for(i=0;i<p->count;i++)if(!strcasecmp(p->names[i],name))return i;
  return -1;
}

static void header(pvr_poly_hdr_t *h,const Pictures *p,int tex,int list,int flags,pvr_ptr_t other)
{
  static const int lists[]={ PVR_LIST_OP_POLY,PVR_LIST_PT_POLY,PVR_LIST_TR_POLY };
  pvr_poly_cxt_t c;
  if(p&&tex>=0&&tex<p->count&&(p->where[tex]||other))
  {
    const TexInfo *t=p->tex+tex;
    pvr_poly_cxt_txr(&c,lists[list],modes[t->format]|PVR_TXRFMT_VQ_ENABLE|PVR_TXRFMT_TWIDDLED,
      t->w,t->h,other?other:p->where[tex],PVR_FILTER_BILINEAR);
    c.txr.mipmap=(t->flags&TEX_MIP)!=0;
    c.txr.uv_clamp=t->flags&TEX_CLAMP?PVR_UVCLAMP_UV:PVR_UVCLAMP_NONE;
    c.txr.env=list==LIST_CLEAR?PVR_TXRENV_MODULATEALPHA:PVR_TXRENV_MODULATE;
  } else pvr_poly_cxt_col(&c,lists[list]);
  c.gen.culling=flags&BATCH_TWOSIDED?PVR_CULLING_NONE:PVR_CULLING_CW;
  c.gen.fog_type=flags&BATCH_SKY?PVR_FOG_DISABLE:PVR_FOG_TABLE;
  c.gen.clip_mode=PVR_USERCLIP_INSIDE;
  if(flags&BATCH_DECAL||(list==LIST_CLEAR))c.depth.write=false;
  pvr_poly_compile(h,&c);
}

// --------------------------------------------------------------- models
void model_open(Model *m,const Pack *pack,const char *file,int car)
{
  int i;
  memset(m,0,sizeof *m);
  pictures_open(&m->pic,pack,file);
  m->batch=pack_part(pack,TAG('B','A','T','C'),&m->batches);
  m->index=pack_part(pack,TAG('I','N','D','X'),0);
  if(car)m->cv=pack_part(pack,TAG('V','E','R','T'),0);
  else m->tv=pack_part(pack,TAG('V','E','R','T'),0);
  m->head=memalign(32,m->batches*sizeof *m->head+32);
  for(i=0;i<m->batches;i++)
    header(m->head+i,&m->pic,(int16_t)m->batch[i].tex,m->batch[i].list,m->batch[i].flags,0);
  if(car)
  {
    const CarInfo *c=pack_part(pack,TAG('I','N','F','O'),0);
    pvr_poly_cxt_t x;
    m->glow=memalign(32,sizeof *m->glow);
    header(m->glow,&m->pic,c->env_tex,LIST_CLEAR,0,0);
    if(c->env_tex>=0)
    {
      const TexInfo *t=m->pic.tex+c->env_tex;
      pvr_poly_cxt_txr(&x,PVR_LIST_TR_POLY,modes[t->format]|PVR_TXRFMT_VQ_ENABLE|PVR_TXRFMT_TWIDDLED,t->w,t->h,
        m->pic.where[c->env_tex],PVR_FILTER_BILINEAR);
      x.txr.mipmap=true;
      x.txr.env=PVR_TXRENV_MODULATE;
      x.gen.culling=PVR_CULLING_CW;
      x.gen.fog_type=PVR_FOG_DISABLE;
      x.gen.clip_mode=PVR_USERCLIP_INSIDE;
      x.blend.src=PVR_BLEND_ONE; x.blend.dst=PVR_BLEND_ONE;
      x.depth.write=false;
      pvr_poly_compile(m->glow,&x);
    }
  }
}
void model_close(Model *m)
{
  if(!m->pic.pack)return;
  pictures_close(&m->pic);
  free(m->head); free(m->glow);
  memset(m,0,sizeof *m);
}

static uint16_t repaint(uint16_t c,int skin)
{ // turns the bright colours, leaves glass, chrome and rubber
  int r=c>>11,g=c>>5&63,b=c&31,hi,lo,t;
  g>>=1;
  hi=r>g?r>b?r:b:g>b?g:b; lo=r<g?r<b?r:b:g<b?g:b;
  if(hi-lo<hi*2/5||hi<4)return c;
  if(r>g*2&&r>b*2)return c;             // rear lights
  t=g>r?r+(g-r)/2:g;
  switch(skin)
  {
    case 1: g=lo+(t-lo)/6; b=lo+(t-lo)/6; break;        // red
    case 2: t=r; r=lo; g=lo+(t-lo)*2/5; b=t; break;     // blue
    case 3: t=r; r=lo; g=lo+(t-lo)*2/3; b=lo+(t-lo)/4; break;   // green
    case 4: b=r*15/16; g=r; break;                      // white
  }
  return r<<11|g<<6|b;
}
void model_skins(Model *m,const char *name)
{
  int t=picture(&m->pic,name),i,k;
  if(t<0||m->pic.tex[t].format!=TEX_565)return;
  m->pic.skin_tex=t;
  for(i=1;i<SKINS;i++)
  {
    uint32_t size=m->pic.tex[t].size;
    uint16_t *a=memalign(32,size);
    volatile uint32_t *from=(volatile uint32_t *)m->pic.where[t];
    if(!a||!(m->pic.skin[i]=pvr_mem_malloc(size))){ free(a); return; }
    for(k=0;k<(int)size/4;k++)((uint32_t *)a)[k]=from[k];
    for(k=0;k<1024;k++)a[k]=repaint(a[k],i);
    pvr_txr_load(a,m->pic.skin[i],size);
    free(a);
  }
}

// ---------------------------------------------------------------- scene
void gfx_begin(const float *back,const float *fog,float density)
{
  pvr_wait_ready();
  pvr_set_bg_color(back[0],back[1],back[2]);
  if(fog)
  {
    static float old=-1;
    if(old!=density)
    {
      pvr_fog_table_color(1,fog[0],fog[1],fog[2]);
      // the table of KallistiOS ends at 260 m, this one at 1040
      pvr_fog_table_exp(density*4);
      pvr_fog_far_depth(1039.9f);
      old=density;
    }
  }
  pvr_scene_begin();
  gfx_triangles=0;
}
void gfx_list(int list)
{
  static const int lists[]={ PVR_LIST_OP_POLY,PVR_LIST_PT_POLY,PVR_LIST_TR_POLY };
  if(list)pvr_list_finish();
  list_now=list;
  pvr_list_begin(lists[list]);
}
void gfx_end(void)
{
  pvr_list_finish();
  pvr_scene_finish();
}

static inline void to_ta(const void *data)
{
  const uint32_t *s=data;
  uint32_t *d=pvr_dr_target();
  d[0]=s[0]; d[1]=s[1]; d[2]=s[2]; d[3]=s[3]; d[4]=s[4]; d[5]=s[5]; d[6]=s[6]; d[7]=s[7];
  pvr_dr_commit(d);
}

static void clip(float x,float y,float w,float h)
{ // in tiles of 32 points
  uint32_t c[8]={ 0x20000000,0,0,0,(uint32_t)x/32,(uint32_t)y/32,(uint32_t)(x+w)/32-1,(uint32_t)(y+h)/32-1 };
  to_ta(c);
}

void gfx_view(const Window *w,const View *v)
{
  float far=(w->h*.5f)/tanf(v->fov*(3.14159265f/360)),cx=w->x+w->w*.5f,cy=w->y+w->h*.5f;
  int i,k;
  for(i=0;i<3;i++)
  {
    cam[0][i]=cx*v->ahead[i]-far*v->left[i];
    cam[1][i]=cy*v->ahead[i]-far*v->up[i];
    cam[2][i]=0;
    cam[3][i]=v->ahead[i];
    // the sides of what is seen
    plane[0][i]=v->ahead[i]*w->w*.5f-v->left[i]*far;
    plane[1][i]=v->ahead[i]*w->w*.5f+v->left[i]*far;
    plane[2][i]=v->ahead[i]*w->h*.5f-v->up[i]*far;
    plane[3][i]=v->ahead[i]*w->h*.5f+v->up[i]*far;
    eye[i]=v->eye[i]; ahead_of[i]=v->ahead[i]; view_left[i]=v->left[i]; view_up[i]=v->up[i];
  }
  for(k=0;k<4;k++)
  {
    float s=0,d=0;
    for(i=0;i<3;i++){ s+=plane[k][i]*plane[k][i]; d+=cam[k][i]*eye[i]; }
    s=1/sqrtf(s);
    for(i=0;i<3;i++)plane[k][i]*=s;
    plane[k][3]=-(plane[k][0]*eye[0]+plane[k][1]*eye[1]+plane[k][2]*eye[2]);
    cam[k][3]=-d;
  }
  clip(w->x,w->y,w->w,w->h);
}

int gfx_seen(const float *p,float r,float *far)
{ // 0 no, 1 yes, 2 reaches behind the eye
  int k;
  float d=(p[0]-eye[0])*ahead_of[0]+(p[1]-eye[1])*ahead_of[1]+(p[2]-eye[2])*ahead_of[2];
  if(d<-r)return 0;
  for(k=0;k<4;k++)if(plane[k][0]*p[0]+plane[k][1]*p[1]+plane[k][2]*p[2]+plane[k][3]<-r)return 0;
  if(far)*far=d;
  return d-r<NEAR?2:1;
}

static void load(const float *place)
{ // place: columns; 0 = the world itself
  static matrix_t m __attribute__((aligned(32)));
  int i,k;
  if(!place)for(i=0;i<4;i++)for(k=0;k<4;k++)m[i][k]=cam[k][i];
  else for(i=0;i<4;i++)for(k=0;k<4;k++)
    m[i][k]=cam[k][0]*place[i*4]+cam[k][1]*place[i*4+1]+cam[k][2]*place[i*4+2]+(i==3?cam[k][3]:0);
  mat_load(&m);
}

static pvr_vertex_t cut(const pvr_vertex_t *a,const pvr_vertex_t *b)
{ // where the side from a (seen) to b (not) comes too near
  pvr_vertex_t o=*a;
  float wa=1/a->z,wb=1/b->z,t=(wa-NEAR)/(wa-wb),w=1/NEAR;
  int i;
  o.x=(a->x*wa+t*(b->x*wb-a->x*wa))*w;
  o.y=(a->y*wa+t*(b->y*wb-a->y*wa))*w;
  o.z=w;
  o.u=a->u+t*(b->u-a->u); o.v=a->v+t*(b->v-a->v);
  o.argb=0;
  for(i=0;i<32;i+=8)
  {
    int p=a->argb>>i&255,q=b->argb>>i&255;
    o.argb|=(uint32_t)(p+(int)(t*(q-p)))<<i;
  }
  return o;
}
static inline int seen(const pvr_vertex_t *v){ return v->z>0&&v->z<=1/NEAR; }

static void triangle(const pvr_vertex_t *a,const pvr_vertex_t *b,const pvr_vertex_t *c)
{
  int n=seen(a)+seen(b)+seen(c);
  pvr_vertex_t v[4]; int i,count=3;
  if(!n)return;
  if(n==3){ v[0]=*a; v[1]=*b; v[2]=*c; }
  else
  {
    while(n==1?!seen(a):seen(c)||!seen(a)){ const pvr_vertex_t *t=a; a=b; b=c; c=t; }
    if(n==1){ v[0]=*a; v[1]=cut(a,b); v[2]=cut(a,c); }
    else { v[0]=*a; v[1]=*b; v[2]=cut(a,c); v[3]=cut(b,c); count=4; }
  }
  for(i=0;i<count;i++)
  {
    v[i].flags=i==count-1?PVR_CMD_VERTEX_EOL:PVR_CMD_VERTEX;
    to_ta(v+i);
  }
}

static void draw(const uint16_t *index,int count,int careful)
{
  int i;
  gfx_triangles+=count;
  if(!careful)
  {
    for(i=0;i<count;i++)
    {
      int n=index[i]; const pvr_vertex_t *v=room+(n&~STRIP_END);
      const uint32_t *s=(const uint32_t *)v;
      uint32_t *d=pvr_dr_target();
      d[0]=n&STRIP_END?PVR_CMD_VERTEX_EOL:PVR_CMD_VERTEX;
      d[1]=s[1]; d[2]=s[2]; d[3]=s[3]; d[4]=s[4]; d[5]=s[5]; d[6]=s[6]; d[7]=0;
      pvr_dr_commit(d);
    }
    return;
  }
  while(count>0)
  {
    int n=0;
    while(!(index[n]&STRIP_END))n++;
    for(i=0;i+2<=n;i++)
    {
      const pvr_vertex_t *a=room+index[i],*b=room+index[i+1],*c=room+(index[i+2]&~STRIP_END);
      if(i&1)triangle(b,a,c); else triangle(a,b,c);
    }
    index+=n+1; count-=n+1;
  }
}

void gfx_track(const Model *m)
{
  int i,k,now=0;
  float shift[16]={ 1,0,0,0, 0,1,0,0, 0,0,1,0, eye[0],0,eye[2],1 };
  load(0);
  for(i=0;i<m->batches;i++)
  {
    const Batch *b=m->batch+i;
    const TrackVertex *v=m->tv+b->vfirst;
    int how=1; float far=0,back=1;
    if(b->list!=list_now)continue;
    if(b->flags&BATCH_SKY)
    {
      if((b->flags&BATCH_FOLLOW)&&!now){ load(shift); now=1; }
      how=2; back=.004f;
    } else
    {
      if(now){ load(0); now=0; }
      how=gfx_seen(b->c,b->r,&far);
      if(!how||far-b->r>gfx_far||(far>150&&b->r<far*.004f))continue;
      if(b->flags&BATCH_DECAL){ if(far-b->r>160)continue; back=1.004f; }
    }
    for(k=0;k<(int)b->vcount;k++)
    {
      pvr_vertex_t *r=room+k;
      float x=v[k].p[0],y=v[k].p[1],z=v[k].p[2];
      __builtin_prefetch(v+k+2);
      mat_trans_single3_nomod(x,y,z,r->x,r->y,r->z);
      r->u=v[k].uv[0]; r->v=v[k].uv[1]; r->argb=v[k].color;
    }
    to_ta(m->head+i);
    if(back!=1)
    {
      if(how==2&&(b->flags&BATCH_DECAL))back=1;
      else if(b->flags&BATCH_SKY)
      { // far behind everything, but the near side still has to be cut off
        int all=1;
        for(k=0;k<(int)b->vcount;k++)if(!seen(room+k)){ all=0; break; }
        if(all){ for(k=0;k<(int)b->vcount;k++)room[k].z*=back; how=1; }
      } else for(k=0;k<(int)b->vcount;k++)room[k].z*=back;
    }
    draw(m->index+b->ifirst,b->icount,how==2);
  }
}

void gfx_part(const Model *m,int first,int count,const float *place,int skin,const float *sun,float shine)
{
  int i,k;
  // the sun and the eye as the model sees them
  float sx=sun[0]*place[0]+sun[1]*place[1]+sun[2]*place[2],sy=sun[0]*place[4]+sun[1]*place[5]+sun[2]*place[6];
  float sz=sun[0]*place[8]+sun[1]*place[9]+sun[2]*place[10];
  load(place);
  for(i=first;i<first+count;i++)
  {
    const Batch *b=m->batch+i;
    const CarVertex *v=m->cv+b->vfirst;
    int glow=list_now==LIST_CLEAR&&b->list==LIST_SOLID&&(b->flags&BATCH_SHINY)&&shine>0,how;
    float mid[3],r,g,bl,a;
    if(b->list!=list_now&&!glow)continue;
    for(k=0;k<3;k++)mid[k]=place[k]*b->c[0]+place[4+k]*b->c[1]+place[8+k]*b->c[2]+place[12+k];
    how=gfx_seen(mid,b->r,0);
    if(!how)continue;
    r=b->color>>16&255; g=b->color>>8&255; bl=b->color&255; a=b->color>>24;
    if(glow)
    {
      float lx=view_left[0]*place[0]+view_left[1]*place[1]+view_left[2]*place[2],ly=view_left[0]*place[4]+view_left[1]*place[5]+view_left[2]*place[6];
      float lz=view_left[0]*place[8]+view_left[1]*place[9]+view_left[2]*place[10];
      float ux=view_up[0]*place[0]+view_up[1]*place[1]+view_up[2]*place[2],uy=view_up[0]*place[4]+view_up[1]*place[5]+view_up[2]*place[6];
      float uz=view_up[0]*place[8]+view_up[1]*place[9]+view_up[2]*place[10];
      int s=(int)(shine*255); uint32_t color=0xFF000000|s<<16|s<<8|s;
      for(k=0;k<(int)b->vcount;k++)
      {
        pvr_vertex_t *o=room+k;
        const float *n=v[k].n;
        mat_trans_single3_nomod(v[k].p[0],v[k].p[1],v[k].p[2],o->x,o->y,o->z);
        o->z*=1.0005f;
        o->u=.5f-.48f*(n[0]*lx+n[1]*ly+n[2]*lz);
        o->v=.5f-.48f*(n[0]*ux+n[1]*uy+n[2]*uz);
        o->argb=color;
      }
      to_ta(m->glow);
    } else
    {
      for(k=0;k<(int)b->vcount;k++)
      {
        pvr_vertex_t *o=room+k;
        float l=v[k].n[0]*sx+v[k].n[1]*sy+v[k].n[2]*sz;
        __builtin_prefetch(v+k+2);
        mat_trans_single3_nomod(v[k].p[0],v[k].p[1],v[k].p[2],o->x,o->y,o->z);
        l=l>0?.5f+.6f*l:.5f+.12f*l;
        if(l>1)l=1;
        o->u=v[k].uv[0]; o->v=v[k].uv[1];
        o->argb=(uint32_t)(int)a<<24|(int)(r*l)<<16|(int)(g*l)<<8|(int)(bl*l);
      }
      if(skin&&(int16_t)b->tex==m->pic.skin_tex&&m->pic.skin[skin])
      {
        pvr_poly_hdr_t h=m->head[i];
        header(&h,&m->pic,b->tex,b->list,b->flags,m->pic.skin[skin]);
        to_ta(&h);
      } else to_ta(m->head+i);
    }
    draw(m->index+b->ifirst,b->icount,how==2);
  }
}

// ------------------------------------------------------ single pictures
static void surface(const Pictures *p,int tex,int flags)
{ // the same one again needs no new header
  static pvr_poly_hdr_t h;
  header(&h,p,tex,LIST_CLEAR,flags,0);
  to_ta(&h);
}
void gfx_quad(const Pictures *p,int tex,const Corner *c,float nearer)
{
  static const uint16_t row[]={ 0,1,2,3|STRIP_END };
  int i,all=1;
  load(0);
  for(i=0;i<4;i++)
  {
    mat_trans_single3_nomod(c[i].p[0],c[i].p[1],c[i].p[2],room[i].x,room[i].y,room[i].z);
    room[i].u=c[i].u; room[i].v=c[i].v; room[i].argb=c[i].color;
    if(!seen(room+i))all=0;
  }
  if(all)for(i=0;i<4;i++)room[i].z*=nearer;
  surface(p,tex,BATCH_TWOSIDED);
  draw(row,4,!all);
}

static void corner(float x,float y,float z,float u,float v,uint32_t color,int last)
{
  pvr_vertex_t o __attribute__((aligned(32)));
  o.flags=last?PVR_CMD_VERTEX_EOL:PVR_CMD_VERTEX;
  o.x=x; o.y=y; o.z=z; o.u=u; o.v=v; o.argb=color; o.oargb=0;
  to_ta(&o);
}
void gfx_flat(const Pictures *p,int tex,float x,float y,float w,float h,float turn,uint32_t color,float z)
{ // x, y: middle
  float c=turn?cosf(turn):1,s=turn?sinf(turn):0; int i;
  surface(p,tex,BATCH_TWOSIDED|BATCH_SKY);
  for(i=0;i<4;i++)
  {
    float a=(i&2?.5f:-.5f)*w,b=(i&1?-.5f:.5f)*h;
    corner(x+a*c+b*s,y-a*s+b*c,z,i&2?1:0,i&1?0:1,color,i==3);
  }
}
void gfx_box(float x,float y,float w,float h,uint32_t color,float z)
{
  gfx_flat(0,-1,x+w*.5f,y+h*.5f,w,h,0,color,z);
}
void gfx_lines(const float *xy,int count,int closed,float wide,uint32_t color,float z)
{
  int i;
  surface(0,-1,BATCH_TWOSIDED|BATCH_SKY);
  for(i=0;i<count-!closed;i++)
  {
    const float *a=xy+2*i,*b=xy+2*((i+1)%count);
    float dx=b[0]-a[0],dy=b[1]-a[1],s=sqrtf(dx*dx+dy*dy);
    if(s<.01f)continue;
    s=wide*.5f/s; dx*=s; dy*=s;
    corner(a[0]-dy,a[1]+dx,z,0,0,color,0);
    corner(a[0]+dy,a[1]-dx,z,0,0,color,0);
    corner(b[0]-dy,b[1]+dx,z,0,0,color,0);
    corner(b[0]+dy,b[1]-dx,z,0,0,color,1);
  }
}

// -------------------------------------------------------------- letters
static const Pictures *font_pic; static const Letter *letters; static int font_tex=-1;
void gfx_font(const Pictures *p)
{
  font_pic=p;
  letters=pack_part(p->pack,TAG('F','O','N','T'),0);
  font_tex=picture(p,"font");
}
// ae, oe, ue and ss of the text are Latin-1
static int plain(int c,int *dots)
{
  *dots=1;
  switch(c)
  {
    case 0xE4: return 'a'; case 0xF6: return 'o'; case 0xFC: return 'u';
    case 0xC4: return 'A'; case 0xD6: return 'O'; case 0xDC: return 'U';
  }
  *dots=0;
  return c<32||c>126?'?':c;
}
float gfx_width(const char *s,float size)
{
  float w=0; int d;
  for(;*s;s++)w+=letters[plain((unsigned char)*s,&d)-32].w;
  return w*size/49;
}
void gfx_text(const char *s,float x,float y,float size,uint32_t color,int align)
{
  float k=size/49; int shade;
  if(align>=0)x-=gfx_width(s,size)*(align?1:.5f);
  for(shade=1;shade>=0;shade--)
  {
    float a=x+shade*size*.05f,b=y+shade*size*.05f,z=shade?60:61;
    uint32_t c=shade?(color>>25)<<24:color;
    const char *t;
    surface(font_pic,font_tex,BATCH_TWOSIDED|BATCH_SKY);
    for(t=s;*t;t++)
    {
      int dots,n=plain((unsigned char)*t,&dots); const Letter *l=letters+n-32;
      float w=l->w*k,h=l->h*k;
      if(n!=' ')
      {
        corner(a,b+h,z,l->u0,l->v1,c,0); corner(a,b,z,l->u0,l->v0,c,0);
        corner(a+w,b+h,z,l->u1,l->v1,c,0); corner(a+w,b,z,l->u1,l->v0,c,1);
      }
      if(dots)
      { // two points on top
        const Letter *p=letters+'.'-32;
        float pw=p->w*k,up=n>='a'?.62f:.8f; int i;
        for(i=0;i<2;i++)
        {
          float px=a+w*.5f+(i?.02f:-1.02f)*pw*.9f,py=b-h*up;
          corner(px,py+h,z,p->u0,p->v1,c,0); corner(px,py,z,p->u0,p->v0,c,0);
          corner(px+pw,py+h,z,p->u1,p->v1,c,0); corner(px+pw,py,z,p->u1,p->v0,c,1);
        }
      }
      a+=w;
    }
  }
}
