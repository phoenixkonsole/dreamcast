// Drives a car on the PC and says where it is: drive <folder of the disc> [seconds]
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/sim.h"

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
int main(int argc,char **argv)
{
  const char *dir=argv[1];
  int t,end=argc>2?atoi(argv[2])*1000:15000;
  Pack *track=load(dir,"T00/DATA.PAK"),*car=load(dir,"data/cars/C00/DATA.PAK");
  sim_open(track,dir);
  if(sim_add("C00",car)){ puts("no car"); return 1; }
  sim_place(0,0);
  printf("parts: body %d steer %d wheel %d %d brakes %d\n",sim_part(0,"body"),sim_part(0,"steer"),sim_part(0,"wheel0"),sim_part(0,"wheel1"),sim_part(0,"body.model_braking_l"));
  for(t=0;t<end;t+=20)
  {
    SimInput in; const SimCar *c=sim_car(0);
    memset(&in,0,sizeof in);
    in.automatic=1;
    in.throttle=t>1000&&t<end-5000?1000:0;
    in.brakes=t>=end-4000?700:0;
    in.starter=c->stalled;
    if(t>1000&&c->gear<2)in.up=c->gear?2:2;
    if(!(t%500))
      printf("%5d  %8.2f %6.2f %8.2f  %6.2f m/s  %5.0f rpm gear %d%s touch %x up %.2f ground %.2f wheel %.2f skid %.2f\n",t,c->m[12],c->m[13],c->m[14],c->speed,c->rpm,c->gear,
        c->stalled?" off":"",c->touches,c->m[5],c->ground[0],c->wheel[0][1],c->skid);
    sim_input(0,&in);
    sim_run(20);
  }
  return 0;
}
