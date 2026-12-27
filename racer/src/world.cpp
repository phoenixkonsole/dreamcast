// The ground: finds the triangle below a wheel and the ones near a car.
// The road follows smooth curves through the lines of spline.ini, as in the original.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <racer/racer.h>
#include "sim.h"
#include "world.h"

static const float *hver;
static const HitTri *htri;
static const HitGrid *grid;
static const uint16_t *hlist;
static const Line *road;
static int roads,surfaces;
static RSurfaceType types[32];

void world_open(const Pack *p)
{
  int n;
  hver=(const float *)pack_part(p,TAG('H','V','E','R'),0);
  htri=(const HitTri *)pack_part(p,TAG('H','T','R','I'),0);
  grid=(const HitGrid *)pack_part(p,TAG('H','G','R','I'),0);
  hlist=(const uint16_t *)pack_part(p,TAG('H','L','I','S'),0);
  road=(const Line *)pack_part(p,TAG('S','P','L','I'),&roads);
  const Surface *s=(const Surface *)pack_part(p,TAG('S','U','R','F'),&n);
  surfaces=n<32?n:32;
  for(n=0;n<surfaces;n++)
  {
    types[n].baseType=s[n].type; types[n].subType=0;
    types[n].frictionFactor=s[n].grip;
    types[n].rollingResistanceFactor=s[n].roll;
  }
}

static inline void corners(int ref,const float *v[3])
{
  if(ref&HIT_SPLINE)
  {
    int t=ref&~HIT_SPLINE; const Line *l=road+t/2;
    if(t&1){ v[0]=l[1].to; v[1]=l[1].from; v[2]=l[0].to; }
    else   { v[0]=l[0].from; v[1]=l[0].to; v[2]=l[1].from; }
  } else
  {
    const HitTri *h=htri+ref;
    v[0]=hver+3*h->v[0]; v[1]=hver+3*h->v[1]; v[2]=hver+3*h->v[2];
  }
}

// Where the ray meets the triangle; from both sides
static bool meet(const DVector3 *o,const DVector3 *d,const float *v[3],float *t,float *u,float *w)
{
  float ax=v[1][0]-v[0][0],ay=v[1][1]-v[0][1],az=v[1][2]-v[0][2];
  float bx=v[2][0]-v[0][0],by=v[2][1]-v[0][1],bz=v[2][2]-v[0][2];
  float px=d->y*bz-d->z*by,py=d->z*bx-d->x*bz,pz=d->x*by-d->y*bx;
  float det=ax*px+ay*py+az*pz;
  if(det>-1e-5f&&det<1e-5f)return false;
  det=1.0f/det;
  float sx=o->x-v[0][0],sy=o->y-v[0][1],sz=o->z-v[0][2];
  float uu=(sx*px+sy*py+sz*pz)*det;
  if(uu<0||uu>1)return false;
  float qx=sy*az-sz*ay,qy=sz*ax-sx*az,qz=sx*ay-sy*ax;
  float ww=(d->x*qx+d->y*qy+d->z*qz)*det;
  if(ww<0||uu+ww>1)return false;
  *t=(bx*qx+by*qy+bz*qz)*det; *u=uu; *w=ww;
  return true;
}

// Curve through the edges of the road between line i and i+1
static void smooth(int i,float t,float u,float *out)
{
  const Line *b=road+i,*c=road+(i+1<roads?i+1:i),*a=road+(i>0?i-1:0),*d=road+(i+2<roads?i+2:roads-1);
  float t2=t*t,t3=t2*t;
  float h0=2*t3-3*t2+1,h1=t3-2*t2+t,h2=t3-t2,h3=3*t2-2*t3;
  // weights of the four lines, the slopes are half of what lies around a line
  float wa=-.5f*h1,wb=h0-.5f*h2,wc=h3+.5f*h1,wd=.5f*h2;
  for(int k=0;k<3;k++)
  {
    float l=wa*a->from[k]+wb*b->from[k]+wc*c->from[k]+wd*d->from[k];
    float r=wa*a->to[k]+wb*b->to[k]+wc*c->to[k]+wd*d->to[k];
    out[k]=l+u*(r-l);
  }
}

static bool hit(int ref,const DVector3 *o,const DVector3 *d,RSurfaceInfo *si,float *best)
{
  const float *v[3]; float t,u,w;
  if(!(ref&HIT_SPLINE)&&!(htri[ref].flags&HIT_WHEEL))return false;
  corners(ref,v);
  if(!meet(o,d,v,&t,&u,&w)||t<0||t>=*best)return false;
  if(ref&HIT_SPLINE)
  {
    if(t>2)return false;
    int n=ref&~HIT_SPLINE; float p[3];
    if(n&1){ w=1-w; u=1-u; }
    smooth(n/2,w,u,p);
    si->x=p[0]; si->y=p[1]; si->z=p[2];
    si->surfaceType=0;
  } else
  {
    int s=htri[ref].surface;
    si->x=o->x+t*d->x; si->y=o->y+t*d->y; si->z=o->z+t*d->z;
    si->surfaceType=s<surfaces?&types[s]:0;
  }
  *best=t;
  si->lastTri=ref;
  return true;
}

static int cell(float x,float z)
{
  int i=(int)floorf((x-grid->x)/grid->cell),k=(int)floorf((z-grid->z)/grid->cell);
  if(i<0||k<0||i>=grid->nx||k>=grid->nz)return -1;
  return k*grid->nx+i;
}

void RTrack::GetSurfaceInfo(DVector3 *o,DVector3 *d,RSurfaceInfo *si)
{
  float best=1e9f;
  // most of the time it is the road triangle of the last step
  if(si->lastTri>=0&&(si->lastTri&HIT_SPLINE)&&hit(si->lastTri,o,d,si,&best))return;
  si->lastTri=-1;
  // the ray looks down, so the cell at the height of the wheel will do
  int c=cell(o->x+.5f*d->x,o->z+.5f*d->z);
  if(c>=0)
  {
    uint32_t i,e=grid->start[c+1]; bool on=false;
    for(i=grid->start[c];i<e;i++)               // the road comes first in each cell
    {
      if(!(hlist[i]&HIT_SPLINE)&&on)break;
      if(hit(hlist[i],o,d,si,&best)&&(hlist[i]&HIT_SPLINE))on=true;
    }
  }
  if(si->lastTri<0)
  { // nothing there
    si->x=o->x+d->x*100; si->y=o->y+d->y*100; si->z=o->z+d->z*100;
    si->surfaceType=0;
  }
}

void DAABBTree::Query(DAABB *b,ABtreeCallback cb)
{
  int x0=(int)floorf((b->min.x-grid->x)/grid->cell),x1=(int)floorf((b->max.x-grid->x)/grid->cell);
  int z0=(int)floorf((b->min.z-grid->z)/grid->cell),z1=(int)floorf((b->max.z-grid->z)/grid->cell);
  if(x0<0)x0=0;
  if(z0<0)z0=0;
  if(x1>=grid->nx)x1=grid->nx-1;
  if(z1>=grid->nz)z1=grid->nz-1;
  for(int z=z0;z<=z1;z++)for(int x=x0;x<=x1;x++)
  {
    int c=z*grid->nx+x;
    for(uint32_t i=grid->start[c];i<grid->start[c+1];i++)
    {
      const float *v[3]; int k;
      if(!(hlist[i]&HIT_SPLINE)&&!(htri[hlist[i]].flags&HIT_BODY))continue;
      corners(hlist[i],v);
      for(k=0;k<3;k++)
      {
        float lo=(&b->min.x)[k],hi=(&b->max.x)[k];
        if((v[0][k]<lo&&v[1][k]<lo&&v[2][k]<lo)||(v[0][k]>hi&&v[1][k]>hi&&v[2][k]>hi))break;
      }
      if(k<3)continue;
      DAABBPolyInfo p;
      for(k=0;k<3;k++)p.v[k]=(float *)v[k];
      if(!cb(&p))return;
    }
  }
}

float sim_height(float x,float y,float z,int *surface)
{
  DVector3 o(x,y+1,z),d(0,-1,0);
  RSurfaceInfo si;
  RMGR->track->GetSurfaceInfo(&o,&d,&si);
  if(surface)*surface=si.lastTri<0?-1:si.surfaceType?si.surfaceType->baseType:0;
  return si.lastTri<0?y:si.y;
}
