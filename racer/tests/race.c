/* Lets the computer race on the PC: race <folder of the disc> [seconds] [cars]
   (c) 2026 Pascal Papara. MIT licence, see ../LICENSE. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "../src/driver.h"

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
  int t,i,k,end=argc>2?atoi(argv[2])*1000:150000,cars=argc>3?atoi(argv[3]):4,rescues=0;
  Pack *track=load(argv[1],"T00/DATA.PAK"),*car=load(argv[1],"data/cars/C00/DATA.PAK");
  static Driver d[SIM_CARS]; SimInput in; float far[SIM_CARS]={0},off[SIM_CARS]={0};
  sim_open(track,argv[1]); driver_open(track);
  for(i=0;i<cars;i++){ sim_add("C00",car); sim_place(i,i); driver_reset(d+i,i,(getenv("SKILL")?atof(getenv("SKILL")):.95)-.03f*i); }
  for(t=0;t<end;t+=20)
  {
    for(i=0;i<cars;i++)
    {
      driver_watch(d+i,i,20);
      driver_think(d+i,i,cars,d,20,&in);
      if(t<2000)in.throttle=in.up=0;
      sim_input(i,&in);
      if(d[i].stuck>5990||d[i].off>5990)
      {
        const SimCar *c=sim_car(i);
        printf("%6.1fs #%d rescued at %.0f %.0f %.0f, %.0f m\n",t/1000.0,i,c->m[12],c->m[13],c->m[14],d[i].at); rescues++;
      }
      if(fabsf(d[i].side)>far[i])far[i]=fabsf(d[i].side);
      if(sim_car(i)->touches!=15)off[i]+=.02f;
    }
    sim_run(20);
    if(!(t%5000)||(argc>4&&t>atoi(argv[4])*1000&&!(t%200)))
      for(i=0;i<cars;i++)
      {
        const SimCar *c=sim_car(i);
        printf("%s%6.1fs #%d %5.0fm side %5.1f aim %4.1f %5.1fm/s g%d %4.0f stuck %d hits %d lap %d line %d best %.2f touch %x slip %.2f at %.0f %.0f %.0f up %.2f\n",i?"        ":"",i?0:t/1000.0,i,d[i].total,d[i].side,d[i].aim,c->speed,c->gear,c->rpm,d[i].stuck,c->hits,c->lap,c->line,c->best_lap/1000.0,c->touches,c->slip,c->m[12],c->m[13],c->m[14],c->m[5]);
      }
  }
  for(i=0;i<cars;i++)
  {
    const SimCar *c=sim_car(i);
    printf("#%d laps",i);
    for(k=0;k<c->lap&&k<32;k++)printf(" %.2f",c->laps[k]/1000.0);
    printf("  furthest from the line %.1f m, wheels in the air %.1f s, hits %d\n",far[i],off[i],c->hits);
  }
  printf("rescues %d\n",rescues);
  return 0;
}
