// The race once more. A race of any length fits: when the memory is full, every other picture goes.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "replay.h"

#define STEP 50                         // ms between two pictures at first
#define BRAKING 1
#define STALLED 2
#define GEAR 4

typedef struct
{
  float p[3];
  int16_t q[4],vel[3];                  // how it lies; cm/s
  int16_t high[4],ground[4],spin[4];    // of the wheels: mm, mm from the car, 1/50 rad/s
  int16_t turn[2],steer,rpm;            // 1/10000 and 1/1000 rad
  uint8_t flags,skid,wheels,plays;      // wheels: bits 0..3 leave a mark, 4..7 raise dust; plays: how often a sound began
} Rec;

static char *room;
static int cars,size,most,count,step,now,next,last;
static float place[SIM_CARS][SIM_WHEELS][3],mark[SIM_CARS][SIM_WHEELS][3];
static uint8_t marking[SIM_CARS];
static int effect;

static int *time_of(int n){ return (int *)(room+n*size); }
static Rec *rec(int n,int car){ return (Rec *)(room+n*size+4)+car; }

int replay_open(int _cars,int bytes)
{
  replay_close();
  cars=_cars; size=4+cars*(int)sizeof(Rec);
  if(cars<1||bytes<100*size||!(room=malloc(bytes)))return 0;
  most=bytes/size; step=STEP; count=now=next=last=0;
  memset(marking,0,sizeof marking);
  return 1;
}
void replay_close(void){ free(room); room=0; count=0; }
int replay_length(void){ return count?*time_of(count-1):0; }

static int16_t small(float v){ return v>32767?32767:v<-32767?-32767:(int16_t)lrintf(v); }

static void lie(const float *m,int16_t *out)
{ // the columns of m as a quaternion
  float q[4],t=m[0]+m[5]+m[10],s; int i;
  if(t>0){ s=sqrtf(t+1)*2; q[3]=.25f*s; q[0]=(m[6]-m[9])/s; q[1]=(m[8]-m[2])/s; q[2]=(m[1]-m[4])/s; }
  else if(m[0]>m[5]&&m[0]>m[10]){ s=sqrtf(1+m[0]-m[5]-m[10])*2; q[3]=(m[6]-m[9])/s; q[0]=.25f*s; q[1]=(m[4]+m[1])/s; q[2]=(m[8]+m[2])/s; }
  else if(m[5]>m[10]){ s=sqrtf(1+m[5]-m[0]-m[10])*2; q[3]=(m[8]-m[2])/s; q[0]=(m[4]+m[1])/s; q[1]=.25f*s; q[2]=(m[9]+m[6])/s; }
  else { s=sqrtf(1+m[10]-m[0]-m[5])*2; q[3]=(m[1]-m[4])/s; q[0]=(m[8]+m[2])/s; q[1]=(m[9]+m[6])/s; q[2]=.25f*s; }
  for(i=0;i<4;i++)out[i]=small(q[i]*32767);
}
static void stand(const float *q,float *m)
{
  float x=q[0],y=q[1],z=q[2],w=q[3],s=2/(x*x+y*y+z*z+w*w+1e-20f);
  m[0]=1-s*(y*y+z*z); m[1]=s*(x*y+z*w); m[2]=s*(x*z-y*w);
  m[4]=s*(x*y-z*w); m[5]=1-s*(x*x+z*z); m[6]=s*(y*z+x*w);
  m[8]=s*(x*z+y*w); m[9]=s*(y*z-x*w); m[10]=1-s*(x*x+y*y);
  m[3]=m[7]=m[11]=0; m[15]=1;
}

void replay_add(int ms,const int *braking)
{
  int i,k;
  if(!room)return;
  now+=ms;
  if(count&&now<next)return;
  if(count==most)
  {
    for(i=1;2*i<count;i++)memcpy(time_of(i),time_of(2*i),size);
    count=i; step*=2;
    if(now<*time_of(count-1)+step){ next=*time_of(count-1)+step; return; }
  }
  next=count?next+step:now+step;
  if(next<=now)next=now+step;
  *time_of(count)=now;
  for(i=0;i<cars;i++)
  {
    const SimCar *c=sim_car(i); Rec *r=rec(count,i);
    lie(c->m,r->q);
    for(k=0;k<3;k++){ r->p[k]=c->m[12+k]; r->vel[k]=small(c->vel[k]*100); }
    for(k=0;k<4;k++)
    {
      if(!count){ place[i][k][0]=c->wheel[k][0]; place[i][k][2]=c->wheel[k][2]; }
      r->high[k]=small(c->wheel[k][1]*1000);
      r->ground[k]=small((c->ground[k]-c->m[13])*1000);
      r->spin[k]=small(c->turns[k]*50);
    }
    for(k=0;k<2;k++)r->turn[k]=small(c->turn[k]*10000);
    r->steer=small(c->steer*1000);
    r->rpm=small(c->rpm);
    r->flags=(braking[i]?BRAKING:0)|(c->stalled?STALLED:0)|c->gear*GEAR;
    r->skid=(uint8_t)(c->skid>1?255:c->skid*255);
    r->wheels=c->marks|c->dust<<4;
    r->plays=(c->shifts&15)|(c->scratches&3)<<4|(c->starts&3)<<6;
  }
  count++;
}

void replay_trail(int i,int at)
{ // marks and smoke of a car that is only shown
  int k,j;
  const SimCar *c=sim_car(i); float v[3];
  for(j=0;j<3;j++)v[j]=c->vel[j];
  for(k=0;k<4;k++)
  {
    float p[3],d=0;
    for(j=0;j<3;j++)p[j]=c->m[12+j]+c->m[j]*c->wheel[k][0]+c->m[8+j]*c->wheel[k][2];
    p[1]=c->ground[k];
    if(c->marks&1<<k)
    {
      if(marking[i]&1<<k)
      {
        for(j=0;j<3;j++)d+=(p[j]-mark[i][k][j])*(p[j]-mark[i][k][j]);
        if(d<.16f)continue;
        if(d<100)sim_mark(mark[i][k],p);
      }
      memcpy(mark[i][k],p,sizeof p);
      marking[i]|=1<<k;
      if(c->turns[k]>1)sim_puff(p,v,0);
    } else marking[i]&=~(1<<k);
    if(k>1&&(c->dust&1<<k)&&fabsf(c->speed)>6&&!((at/50+i+k)&1))sim_puff(p,v,1);
  }
}

void replay_jump(void)
{
  sim_mark_count=0; memset(sim_puffs,0,sizeof *sim_puffs*PUFFS); memset(marking,0,sizeof marking); effect=0;
}

void replay_show(int at,int passed,int *braking)
{
  int i,k,a,b; float f,span;
  if(!count)return;
  if(at<0)at=0;
  if(at>replay_length())at=replay_length();
  if(last>=count)last=0;
  while(last>0&&*time_of(last)>at)last--;
  while(last+1<count&&*time_of(last+1)<=at)last++;
  a=last; b=a+1<count?a+1:a;
  span=(*time_of(b)-*time_of(a))/1000.0f;
  f=span>0?(at-*time_of(a))/1000.0f/span:0;
  for(i=0;i<cars;i++)
  {
    const Rec *r=rec(a,i),*s=rec(b,i); SimCar *c=sim_edit(i); float q[4],dot=0,far=0,h0,h1,h2,h3,g=f,v;
    for(k=0;k<3;k++){ float d=s->p[k]-r->p[k]-(r->vel[k]+s->vel[k])*.005f*span; far+=d*d; }
    if(far>9+16*span*span){ g=0; s=r; }         // it was put back on the track in between
    h1=g*g*g; h2=g*g; h0=2*h1-3*h2+1; h3=h1-h2; h1=h1-2*h2+g;
    for(k=0;k<3;k++)
    {
      c->m[12+k]=h0*r->p[k]+(1-h0)*s->p[k]+(h1*r->vel[k]+h3*s->vel[k])*.01f*(s==r?0:span);
      c->vel[k]=(r->vel[k]+g*(s->vel[k]-r->vel[k]))*.01f;
    }
    for(k=0;k<4;k++)dot+=(float)r->q[k]*s->q[k];
    for(k=0;k<4;k++)q[k]=(r->q[k]*(1-g)+(dot<0?-s->q[k]:s->q[k])*g)/32767;
    stand(q,c->m);
    for(k=0;k<4;k++)
    {
      c->wheel[k][0]=place[i][k][0]; c->wheel[k][2]=place[i][k][2];
      c->wheel[k][1]=(r->high[k]+g*(s->high[k]-r->high[k]))*.001f;
      c->ground[k]=c->m[13]+(r->ground[k]+g*(s->ground[k]-r->ground[k]))*.001f;
      c->turns[k]=(r->spin[k]+g*(s->spin[k]-r->spin[k]))*.02f;
      c->spin[k]=fmodf(c->spin[k]+c->turns[k]*passed*.001f,2*(float)M_PI);
      c->turn[k]=k<2?(r->turn[k]+g*(s->turn[k]-r->turn[k]))*.0001f:0;
    }
    c->steer=(r->steer+g*(s->steer-r->steer))*.001f;
    c->rpm=r->rpm+g*(s->rpm-r->rpm);
    for(v=0,k=0;k<3;k++)v+=c->vel[k]*c->m[8+k];
    c->speed=v;
    c->skid=r->skid/255.0f;
    c->gear=r->flags/GEAR; c->stalled=(r->flags&STALLED)!=0; braking[i]=r->flags&BRAKING;
    c->marks=r->wheels&15; c->dust=r->wheels>>4; c->touches=15;
    c->shifts=r->plays&15; c->scratches=r->plays>>4&3; c->starts=r->plays>>6;
  }
  if(!passed)return;
  if(passed<0)passed=-passed;
  sim_age(passed);
  if((effect+=passed)>=STEP){ effect=0; for(i=0;i<cars;i++)replay_trail(i,at); }
}
