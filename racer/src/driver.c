// The computer as a driver, and who is ahead of whom. Racer 0.5 had none yet.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <math.h>
#include <string.h>
#include "driver.h"

static const PathNode *path;
static int nodes,ring;
static float length;

void driver_open(const Pack *track)
{
  const TrackInfo *t=(const TrackInfo *)pack_part(track,TAG('I','N','F','O'),0);
  path=(const PathNode *)pack_part(track,TAG('P','A','T','H'),&nodes);
  ring=t->closed;
  length=0;
  if(nodes>1)
  {
    const PathNode *a=path+nodes-1;
    length=a->at;
    if(ring)length+=sqrtf((a->p[0]-path[0].p[0])*(a->p[0]-path[0].p[0])+(a->p[2]-path[0].p[2])*(a->p[2]-path[0].p[2]));
  }
}
int driver_has_path(void){ return nodes>8; }
float driver_length(void){ return length; }

static int after(int n){ return n+1<nodes?n+1:ring?0:nodes-1; }

// Place on the ideal line some metres ahead of a node
static void spot(int n,float into,float ahead,float *p,float *left,float *bend,float *speed)
{
  float size,f;
  int k,i,turns=0;
  ahead+=into;
  for(;;)
  {
    k=after(n);
    size=k>n?path[k].at-path[n].at:length-path[n].at;
    if(ahead<=size||k==n||++turns>nodes)break;
    ahead-=size; n=k;
  }
  f=size>.01f?ahead/size:0;
  if(f>1)f=1;
  if(f<0)f=0;
  for(i=0;i<3;i++)p[i]=path[n].p[i]+f*(path[k].p[i]-path[n].p[i]);
  if(left)
  {
    float dx=path[k].p[0]-path[n].p[0],dz=path[k].p[2]-path[n].p[2],d=sqrtf(dx*dx+dz*dz)+1e-6f;
    left[0]=dz/d; left[1]=-dx/d;        // y is up, so this is left of the way
  }
  if(bend)*bend=path[n].bend+f*(path[k].bend-path[n].bend);
  if(speed)*speed=path[n].speed+f*(path[k].speed-path[n].speed);
}

// how far the car is between node n and the next one
static float between(int n,const float *m,float *side)
{
  int k=after(n);
  float dx=path[k].p[0]-path[n].p[0],dz=path[k].p[2]-path[n].p[2],d=sqrtf(dx*dx+dz*dz)+1e-6f;
  float x=m[12]-path[n].p[0],z=m[14]-path[n].p[2];
  *side=(x*dz-z*dx)/d;
  return (x*dx+z*dz)/d;
}

static void find(Driver *d,const SimCar *c)
{
  int i,best=0; float low=1e12f;
  for(i=0;i<nodes;i++)
  {
    float x=c->m[12]-path[i].p[0],y=c->m[13]-path[i].p[1],z=c->m[14]-path[i].p[2],e=x*x+4*y*y+z*z;
    if(e<low){ low=e; best=i; }
  }
  d->node=best;
}

void driver_reset(Driver *d,int car,float skill)
{
  memset(d,0,sizeof *d);
  d->skill=skill;
  if(!driver_has_path())return;
  find(d,sim_car(car));
  driver_watch(d,car,0);
  d->ahead=d->at; d->total=0;
}

void driver_watch(Driver *d,int car,int ms)
{
  const SimCar *c=sim_car(car);
  float t,dx,dz,far;
  int i;
  if(!driver_has_path())return;
  for(i=0;i<8;i++)
  {
    int k=after(d->node);
    float size=k>d->node?path[k].at-path[d->node].at:length-path[d->node].at;
    t=between(d->node,c->m,&d->side);
    if(t>size&&k!=d->node)d->node=k;
    else if(t<0&&(d->node>0||ring))d->node=d->node>0?d->node-1:nodes-1;
    else break;
  }
  far=d->side<0?-d->side:d->side;
  if(far>40||i==8){ find(d,c); t=between(d->node,c->m,&d->side); }
  if(t<0)t=0;
  d->at=path[d->node].at+t;
  t=d->at-d->ahead;
  if(ring){ if(t>length*.5f)t-=length; if(t<-length*.5f)t+=length; }
  d->total+=t;
  d->ahead=d->at;
  dx=path[after(d->node)].p[0]-path[d->node].p[0]; dz=path[after(d->node)].p[2]-path[d->node].p[2];
  if((c->vel[0]*dx+c->vel[2]*dz)<0&&c->vel[0]*c->vel[0]+c->vel[2]*c->vel[2]>9)d->wrong+=ms;
  else d->wrong=0;
}

void driver_rescue(Driver *d,int car)
{
  float a[3],b[3];
  int surface;
  spot(d->node,0,2,a,0,0,0);
  spot(d->node,0,-2+4,b,0,0,0);
  { // nose 4 m further along the line than the tail
    int k=after(d->node);
    float dx=path[k].p[0]-path[d->node].p[0],dz=path[k].p[2]-path[d->node].p[2],s=sqrtf(dx*dx+dz*dz)+1e-6f;
    b[0]=a[0]-4*dx/s; b[2]=a[2]-4*dz/s; b[1]=a[1];
  }
  a[1]=sim_height(a[0],a[1]+1,a[2],&surface); b[1]=sim_height(b[0],b[1]+1,b[2],&surface);
  sim_put(car,a,b);
  d->stuck=d->back=d->wrong=d->off=0;
}

void driver_think(Driver *d,int car,int cars,Driver *all,int ms,SimInput *in)
{
  const SimCar *c=sim_car(car);
  float p[3],left[2],bend,want,x,z,ax,az,v=c->speed,room,look,steer,now,part;
  int i;
  memset(in,0,sizeof *in);
  in->automatic=1;
  in->starter=c->stalled;
  if(!driver_has_path())return;
  if(c->gear<2){ if(!d->back)in->up=1; }

  // someone in the way: go past on the side with more room
  d->aim*=1-ms*.0006f;
  for(i=0;i<cars;i++)
  {
    float gap,closing;
    if(i==car)continue;
    gap=all[i].at-d->at;
    if(ring){ if(gap>length*.5f)gap-=length; if(gap<-length*.5f)gap+=length; }
    closing=v-sim_car(i)->speed;
    if(gap>0&&gap<8+closing*1.6f&&gap<45)
    {
      float apart=d->side-all[i].side;
      if(apart<2.3f&&apart>-2.3f)
      {
        const PathNode *n=path+d->node;
        float l=n->left-all[i].side,r=n->right+all[i].side;
        float to=(apart>.3f&&l>2.8f)||(l>r&&!(apart<-.3f&&r>2.8f))?all[i].side+2.7f:all[i].side-2.7f;
        d->aim+=(to-d->aim)*(ms*.004f<1?ms*.004f:1);
      }
    } else if(gap<=0&&gap>-5)
    { // next to us: leave room
      float apart=d->side-all[i].side;
      if(apart>0&&apart<2.4f)d->aim+=ms*.0015f;
      if(apart<=0&&apart>-2.4f)d->aim-=ms*.0015f;
    }
  }
  room=path[d->node].left-1.2f;
  if(d->aim>room)d->aim=room;
  room=path[d->node].right-1.2f;
  if(d->aim<-room)d->aim=-room;

  part=d->at-path[d->node].at;
  look=4.5f+(v>0?v:0)*.42f+(v>30?(v-30)*.9f:0);  // calmer when it is fast
  spot(d->node,part,look,p,left,&bend,0);
  x=p[0]+left[0]*d->aim-c->m[12]; z=p[2]+left[1]*d->aim-c->m[14];
  // in the eyes of the driver
  ax=x*c->m[0]+z*c->m[2]; az=x*c->m[8]+z*c->m[10];
  {
    float dist=ax*ax+az*az,angle=dist>.1f?atanf(2*2.13f*ax/dist):0;
    float lock=sim_lock(car);
    if(az<0)angle=ax>0?.6f:-.6f;
    // the tail comes round: steer against it
    {
      float s=c->vel[0]*c->m[0]+c->vel[2]*c->m[2];
      float drift=atanf(s/(v>5?v:5));
      if(v>5&&fabsf(drift)>.04f)angle+=.7f*(drift-(drift>0?.04f:-.04f));
    }
    steer=-angle/lock*1000;
  }
  in->steer=steer>1000?1000:steer<-1000?-1000:(int)steer;

  spot(d->node,part,1+v*.12f,p,0,0,&now);
  want=now*d->skill;
  if(d->side-d->aim>3||d->side-d->aim<-3)want*=.8f;
  if(d->side>path[d->node].left+.5f||-d->side>path[d->node].right+.5f)want=want>14?14:want;
  if(v<want-.5f)
  {
    in->throttle=(want-v)*350>1000?1000:(int)((want-v)*350);
    // not so much that the wheels spin
    if(c->slip>.12f)in->throttle=(int)(in->throttle*(c->slip>.4f?.25f:1-(c->slip-.12f)*2.6f));
  } else if(v>want+.4f)
  {
    float b=(v-want)*260;
    in->brakes=b>850?850:(int)b;
    // locked wheels do not steer
    if(v>4&&c->lock<-.12f)in->brakes=(int)(in->brakes*(c->lock<-.3f?.1f:.1f+(c->lock+.3f)*5));
  } else in->throttle=250;

  if(d->side>path[d->node].left+9||-d->side>path[d->node].right+9)
  { // lost in the fields
    if((d->off+=ms)>6000)driver_rescue(d,car);
  } else d->off=0;

  // against a wall or on the wrong side of it
  if(d->back>0)
  {
    d->back-=ms;
    in->throttle=600; in->brakes=0; in->steer=-in->steer;
    if(c->gear!=1)in->down=1;
    in->automatic=0;
    if(c->gear!=1)in->throttle=0;
    if(d->back<=0){ d->stuck=2200; }
    return;
  }
  if(v<1.5f)d->stuck+=ms; else if(d->stuck>0&&v>4)d->stuck=0;
  if(d->stuck>6000||c->m[5]<.3f)
  {
    if(c->m[5]>=.3f||(d->stuck+=ms)>3000)driver_rescue(d,car);
  } else if(d->stuck>2000&&d->stuck<2000+ms*2&&d->total>5)d->back=1500;
}
