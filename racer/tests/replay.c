/* Records a race on the PC and compares the replay with what happened: replay <folder of the disc>
   (c) 2026 Pascal Papara. MIT licence, see ../LICENSE. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "../src/driver.h"
#include "../src/replay.h"

#define CARS 3
#define FRAMES 3000
#define MS 15

static Pack *load(const char *dir,const char *name)
{
  char path[256]; long n; void *p; FILE *f;
  snprintf(path,sizeof path,"%s/%s",dir,name);
  if(!(f=fopen(path,"rb"))){ perror(path); exit(1); }
  fseek(f,0,SEEK_END); n=ftell(f); rewind(f);
  p=malloc(n);
  if(fread(p,1,n,f)!=(size_t)n)exit(1);
  fclose(f);
  return (Pack *)p;
}
static SimCar was[FRAMES][CARS]; static int brakes[FRAMES][CARS];

static int run(const Pack *track,const Pack *car,const char *dir,int bytes,float most_far,float most_turn)
{
  static Driver d[SIM_CARS]; SimInput in; int t,i,k,bad=0; float far=0,turned=0,rpm=0,wheel=0; SimCar end[CARS]; int marks,length;
  sim_open(track,dir); driver_open(track);
  for(i=0;i<CARS;i++){ sim_add("C00",car); sim_place(i,i); driver_reset(d+i,i,.9f-.05f*i); }
  if(!replay_open(CARS,bytes)){ puts("no replay"); return 1; }
  for(t=0;t<FRAMES;t++)
  {
    for(i=0;i<CARS;i++)
    {
      driver_watch(d+i,i,MS); driver_think(d+i,i,CARS,d,MS,&in);
      brakes[t][i]=in.brakes>150;
      if(i==1&&t%500==250)in.brakes=1000,in.handbrake=1000;     // leaves marks
      if(i==2&&t==2000)driver_rescue(d+i,i);                    // and one jumps
      sim_input(i,&in);
    }
    sim_run(MS);
    replay_add(MS,brakes[t]);
    for(i=0;i<CARS;i++)was[t][i]=*sim_car(i);
  }
  memcpy(end,was[FRAMES-1],sizeof end);
  length=replay_length();
  replay_jump();
  for(t=4;t<FRAMES-20;t++)
  {
    int b[CARS];
    replay_show((t+1)*MS,MS,b);
    for(i=0;i<CARS;i++)
    {
      const SimCar *c=sim_car(i),*w=was[t]+i; float e=0,dot=0;
      if(i==2&&abs(t-2000)<30)continue;
      for(k=0;k<3;k++){ e+=(c->m[12+k]-w->m[12+k])*(c->m[12+k]-w->m[12+k]); dot+=c->m[8+k]*w->m[8+k]; }
      e=sqrtf(e); dot=acosf(dot>1?1:dot);
      if(e>far)far=e;
      if(dot>turned)turned=dot;
      if(fabsf(c->rpm-w->rpm)>rpm)rpm=fabsf(c->rpm-w->rpm);
      for(k=0;k<4;k++)if(fabsf(c->wheel[k][1]-w->wheel[k][1])>wheel)wheel=fabsf(c->wheel[k][1]-w->wheel[k][1]);
      if(!(c->gear>=0&&c->gear<10))bad++;
    }
  }
  marks=sim_mark_count;
  sim_refresh();
  for(i=0;i<CARS;i++)for(k=0;k<16;k++)if(sim_car(i)->m[k]!=end[i].m[k])bad++;
  printf("replay of %.1f s in %d KB: off by %.3f m, %.2f degrees, wheels %.3f m, %.0f rpm; %d marks%s\n",length/1000.0,bytes>>10,far,turned*57.3,wheel,rpm,marks,bad?", BROKEN":"");
  replay_close(); sim_close();
  return bad||far>most_far||turned*57.3f>most_turn||!marks||length<(FRAMES-1)*MS-1000;
}
int main(int argc,char **argv)
{
  Pack *track=load(argv[1],"T00/DATA.PAK"),*car=load(argv[1],"data/cars/C00/DATA.PAK");
  (void)argc;
  return run(track,car,argv[1],1<<20,.1f,1.5f)|run(track,car,argv[1],60000,.7f,8);     // the second one has to leave pictures out
}
