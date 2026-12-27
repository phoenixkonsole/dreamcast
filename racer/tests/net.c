/* Two to four consoles as processes of this PC in one race, with a bad network between them: net <folder of the disc>
   Compares where the cars are on each console with where they are at the same time on the console that drives them.
   (c) 2026 Pascal Papara. MIT licence, see ../LICENSE. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "../src/driver.h"
#include "../src/net.h"

#define FRAMES 6500
#define TICK 16
typedef struct { float p[3]; int clock,lap,done; } Seen;
typedef struct { pthread_barrier_t gate; int bad; Seen seen[4][FRAMES][4]; int delay[4]; } Shared;
static Shared *sh; static int now_ms=1000,lag,jitter,loss,who;
static struct { int at,size; char data[512]; struct sockaddr_in to; } queue[400];
static int raw;

int net_now(void){ return now_ms+who*7777; }            // the clocks of the consoles differ
static void wire(const void *data,int size,const void *to,int n)
{
  int i; struct sockaddr_in a;
  memcpy(&a,to,n);
  if(a.sin_addr.s_addr==htonl(INADDR_BROADCAST))return;
  if(rand()%100<loss)return;
  for(i=0;i<400&&queue[i].size;i++);
  if(i==400)return;
  memcpy(queue[i].data,data,size); queue[i].size=size; queue[i].to=a; queue[i].at=now_ms+lag+(jitter?rand()%jitter:0);
}
static void deliver(void)
{
  int i;
  for(i=0;i<400;i++)if(queue[i].size&&queue[i].at<=now_ms)
  { sendto(raw,queue[i].data,queue[i].size,0,(struct sockaddr *)&queue[i].to,sizeof queue[i].to); queue[i].size=0; }
}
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
static void frame(void){ deliver(); pthread_barrier_wait(&sh->gate); now_ms+=TICK; net_poll(); }
#define CHECK(x) do if(!(x)){ printf("console %d: %s\n",who,#x); sh->bad=1; exit(1); } while(0)

static void console(int consoles,const Pack *track,const Pack *car,const char *dir,int leaves)
{
  static Driver d[4]; NetRace race={ 0,3,1,1,{ 0,0 } }; int i,t,clock=0,cars,left=0; const uint8_t home[4]={ 127,0,0,1 };
  srand(who+5); net_wire=wire;
  CHECK(net_open(!who,&race,1234,1,1,0));
  raw=net_socket();
  if(who)net_look(home);
  for(t=0;t<400;t++)
  {
    frame();
    if(who&&net.stage==NET_SEARCH&&net.host_count&&t>20*who)net_join(0);
    if(!who&&t==300){ CHECK(net.players==consoles); CHECK(net_start()); }
    if(who&&net.stage==NET_LOAD)break;
  }
  CHECK(net.stage==NET_LOAD);
  if(!who)for(;t<400;t++)frame();
  else while(t<399){ frame(); t++; }
  cars=net.players+net.race.rivals; if(cars>4)cars=4;
  sim_open(track,dir); driver_open(track);
  for(i=0;i<cars;i++){ sim_add("C00",car); sim_place(i,i); driver_reset(d+i,i,.92f-.04f*i); }
  for(t=0;t<40*who;t++)frame();
  net_loaded();
  for(;t<200;t++)frame();
  if(!who){ CHECK(net.stage==NET_RACE); net_send(0); }
  for(t=0;t<60;t++){ frame(); if(who&&net.stage==NET_RACE)clock=net_pace(TICK/5*5,&clock)+clock; if(!who){ net_send(clock); clock+=TICK/5*5; } }
  for(t=0;t<FRAMES;t++)
  {
    int run=(TICK+left)/5*5; left=TICK+left-run;
    SimInput in[4]; NetCar n;
    frame();
    if(leaves==who&&who&&t==2000){ net_close(); }
    if(net.stage==NET_OFF){ for(t++;t<FRAMES;t++){ deliver(); pthread_barrier_wait(&sh->gate); now_ms+=TICK; } exit(0); }
    CHECK(net.stage==NET_RACE);
    run=net_pace(run,&clock);
    for(i=0;i<cars;i++)
    {
      int far=i<net.players?i!=net.me&&!(net.host&&net.gone[i]):!net.host;
      driver_watch(d+i,i,run);
      if(far)net_follow(i,clock,run,in+i);
      else driver_think(d+i,i,cars,d,run,in+i);
      if(clock<4000){ in[i].throttle=in[i].up=in[i].down=0; in[i].brakes=1000; }
      sim_input(i,in+i);
    }
    sim_run(run); clock+=run;
    for(i=0;i<cars;i++)
    {
      int far=i<net.players?i!=net.me&&!(net.host&&net.gone[i]):!net.host; Seen *s=&sh->seen[who][t][i];
      if(far)net_after(i,run,&n);
      else { memset(&n,0,sizeof n); if(sim_car(i)->lap>=2){ n.flags=2; n.finish=123456; } net_tell(i,clock,in+i,&n); }
      memcpy(s->p,sim_car(i)->m+12,12); s->clock=clock; s->lap=sim_car(i)->lap; s->done=n.flags&2;
    }
    net_send(clock);
  }
  sh->delay[who]=net.delay;
  net_close(); deliver();
  exit(0);
}
static int play(int consoles,int _lag,int _jitter,int _loss,int leaves,float most,const Pack *track,const Pack *car,const char *dir)
{
  pid_t child[4]; int i,k,t,cars,bad,off=0,laps=0,cut=leaves?1900:FRAMES; float far=0,sum=0; int count=0; pthread_barrierattr_t a; double all=0;
  lag=_lag; jitter=_jitter; loss=_loss;
  memset(sh,0,sizeof *sh);
  pthread_barrierattr_init(&a); pthread_barrierattr_setpshared(&a,PTHREAD_PROCESS_SHARED);
  pthread_barrier_init(&sh->gate,&a,consoles);
  for(i=0;i<consoles;i++)if(!(child[i]=fork())){ prctl(PR_SET_PDEATHSIG,SIGKILL); who=i; console(consoles,track,car,dir,leaves); }
  for(i=0;i<consoles;i++)
  {
    int status; pid_t p=wait(&status); (void)p;
    if(!WIFEXITED(status)||WEXITSTATUS(status)){ for(k=0;k<consoles;k++)kill(child[k],SIGKILL); puts("a console failed"); exit(1); }
  }
  bad=sh->bad; cars=consoles+1>4?4:consoles+1;
  for(i=0;i<consoles;i++)for(k=0;k<cars;k++)
  {
    int owner=k<consoles?k:0;
    if(owner==i)continue;
    for(t=200;t<cut;t++)
    { // the owner at the same time of the race
      const Seen *s=&sh->seen[i][t][k]; int u=t,j; float e=0;
      while(u>0&&sh->seen[owner][u][k].clock>s->clock)u--;
      while(u+1<FRAMES&&sh->seen[owner][u+1][k].clock<=s->clock)u++;
      if(u+1>=cut)continue;
      for(j=0;j<3;j++)
      {
        const Seen *x=&sh->seen[owner][u][k],*y=x+4; float f=(float)(s->clock-x->clock)/(y->clock-x->clock+1e-3f),z=x->p[j]+f*(y->p[j]-x->p[j]);
        e+=(z-s->p[j])*(z-s->p[j]);
      }
      e=sqrtf(e); if(e>far)far=e;
      sum+=e; count++;
    }
    all+=sum; sum=0;
    if(!leaves&&(sh->seen[i][FRAMES-1][k].lap!=sh->seen[owner][FRAMES-1][k].lap))bad++;
    if(sh->seen[i][FRAMES-1][k].lap>laps)laps=sh->seen[i][FRAMES-1][k].lap;
  }
  for(i=1;i<consoles;i++)
  {
    int e=sh->seen[i][cut-20][0].clock-sh->seen[0][cut-20][0].clock;
    if(abs(e)>abs(off))off=e;
  }
  printf("%d consoles, %d to %d ms one way, %d%% lost%s: cars off by %.2f m on average, %.2f m at most; clocks %d ms apart, measured %d ms, lap %d%s\n",
    consoles,lag,lag+jitter,loss,leaves?", one leaves":"",all/count,far,off,sh->delay[0],laps,bad?", BROKEN":"");
  return bad||all/count>most||abs(off)>60+jitter;
}
int main(int argc,char **argv)
{
  Pack *track=load(argv[1],"T00/DATA.PAK"),*car=load(argv[1],"data/cars/C00/DATA.PAK"); int bad=0;
  (void)argc;
  setvbuf(stdout,0,_IOLBF,0);
  sh=(Shared *)mmap(0,sizeof *sh,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
  alarm(60);
  bad|=play(2,1,2,0,0,.3f,track,car,argv[1]);
  bad|=play(3,40,30,10,0,.8f,track,car,argv[1]);
  bad|=play(4,15,10,3,2,.6f,track,car,argv[1]);
  return bad;
}
