// Two to four consoles in one race. What comes in is not trusted: sizes, numbers and senders are checked.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <arpa/inet.h>
#include <fcntl.h>
#include <math.h>
#include <stddef.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "net.h"
#include "replay.h"

#define ID 0x314E4352                   // RCN1; another number for every change of what is sent
#define SILENCE 8000                    // ms until someone is lost
#define LOADING 60000                   // the same while the discs are read
enum { HELLO,OFFER,GUEST,STATE,BYE };
enum { AT_LOBBY,AT_LOAD,AT_READY };     // where a guest is

typedef struct { uint32_t id; uint8_t type,round; uint16_t session; uint32_t sent,echo; uint16_t held,seq; } Head;
typedef struct
{
  Head h; uint32_t disc;
  uint8_t stage,you,players,rivals,laps,level,track,car[2],choice[NET_CARS],away;
} Offer;
typedef struct { Head h; uint32_t disc; uint8_t at,choice,slow,none; } Guest;
typedef struct
{
  int32_t time; float p[3];
  int16_t q[4],vel[3],rot[3];           // cm/s, 1/1000 rad/s
  int16_t rpm,steer;
  int32_t value;                        // one of last_lap, best_lap and finish in turn
  int8_t lap; uint8_t car,gear,skid,wheels,flags,which,none;
} State;
typedef struct { Head h; int32_t clock; uint8_t count,none[3]; State s[NET_CARS]; } States;

typedef struct
{
  struct sockaddr_in at; int used,heard,sent,choice,where,slow,car,seen,seen_at,delay,delay_at; uint16_t seq,last;
} Peer;
static Peer peer[NET_CARS];             // a guest has only the host, in 0
typedef struct { State s; int values[3],have,own,trail; } Known;
static Known known[NET_CARS];

Net net;
void (*net_wire)(const void *,int,const void *,int);
static int sock=-1,max_track,max_car,slow,where,said,clock_of,clock_at,clock_known;
static uint32_t disc; static uint16_t session; static uint8_t round_no;
static struct sockaddr_in extra; static int has_extra;

static void out(const void *data,int size,const struct sockaddr_in *to)
{
  if(net_wire)net_wire(data,size,to,sizeof *to);
  else sendto(sock,data,size,0,(const struct sockaddr *)to,sizeof *to);
}
int net_socket(void){ return sock; }
static void head(Head *h,int type,Peer *p)
{
  int now=net_now();
  h->id=ID; h->type=type; h->round=round_no; h->session=session; h->sent=now; h->echo=0; h->held=0; h->seq=0;
  if(!p)return;
  h->seq=++p->seq;
  if(p->seen){ int held=now-p->seen_at; h->echo=p->seen; h->held=held>65535?65535:held; }
}
static int same(const struct sockaddr_in *a,const struct sockaddr_in *b)
{ return a->sin_addr.s_addr==b->sin_addr.s_addr&&a->sin_port==b->sin_port; }

int net_open(int host,const NetRace *race,uint32_t _disc,int tracks,int cars,int _slow)
{
  struct sockaddr_in a; int yes=1;
  net_close();
  memset(&net,0,sizeof net); memset(peer,0,sizeof peer); memset(known,0,sizeof known);
  disc=_disc; max_track=tracks; max_car=cars; slow=_slow; has_extra=0; where=AT_LOBBY; said=net_now()-1000; clock_known=0;
  if((sock=socket(AF_INET,SOCK_DGRAM,0))<0)return 0;
#ifdef SO_BROADCAST
  setsockopt(sock,SOL_SOCKET,SO_BROADCAST,&yes,sizeof yes);
#endif
  (void)yes;
  if(host)
  {
    memset(&a,0,sizeof a);
    a.sin_family=AF_INET; a.sin_port=htons(NET_PORT); a.sin_addr.s_addr=htonl(INADDR_ANY);
    if(bind(sock,(struct sockaddr *)&a,sizeof a)<0){ close(sock); sock=-1; return 0; }
    session=(uint16_t)(net_now()*31+disc)|1; round_no=0;
    net.host=1; net.players=1; net.race=*race; net.stage=NET_LOBBY;
  } else { session=0; round_no=0; net.stage=NET_SEARCH; }
  fcntl(sock,F_SETFL,O_NONBLOCK);
  return 1;
}
void net_close(void)
{
  int i,k; Head h;
  if(sock<0)return;
  for(k=0;k<3;k++)for(i=0;i<NET_CARS;i++)if(peer[i].used){ head(&h,BYE,peer+i); out(&h,sizeof h,&peer[i].at); }
  close(sock); sock=-1; net.stage=NET_OFF;
}
void net_look(const uint8_t *ip)
{
  has_extra=ip&&ip[0];
  if(!has_extra)return;
  memset(&extra,0,sizeof extra);
  extra.sin_family=AF_INET; extra.sin_port=htons(NET_PORT); memcpy(&extra.sin_addr.s_addr,ip,4);
}
void net_join(int n)
{
  Peer *p=peer; NetHost *h=net.hosts+n;
  if(net.stage!=NET_SEARCH||n<0||n>=net.host_count||h->other||h->busy)return;
  memset(p,0,sizeof *p);
  p->used=1; p->heard=net_now(); p->at.sin_family=AF_INET; p->at.sin_port=h->port; memcpy(&p->at.sin_addr.s_addr,h->ip,4);
  net.stage=NET_LOBBY; net.players=0; net.me=1; net.race=h->race; where=AT_LOBBY; session=0; said=0;
}
void net_choose(int which){ net.choice[net.me]=which&1; said=0; }
void net_offer(const NetRace *race){ if(net.host&&net.stage==NET_LOBBY){ net.race=*race; said=0; } }

static void count_people(void)
{ // the numbers are given out again as long as nobody is racing
  int i;
  net.players=1; net.away[0]=0;
  for(i=0;i<NET_CARS;i++)
  {
    Peer *p=peer+i;
    if(!p->used)continue;
    p->car=net.players++; net.choice[p->car]=p->choice; net.away[p->car]=p->where!=AT_LOBBY;
  }
}
static void send_offer(Peer *p,const struct sockaddr_in *to)
{
  Offer o; int i;
  memset(&o,0,sizeof o);
  head(&o.h,OFFER,p);
  o.disc=disc; o.stage=net.stage; o.you=p?p->car:255; o.players=net.players;
  o.rivals=net.race.rivals; o.laps=net.race.laps; o.level=net.race.level; o.track=net.race.track;
  o.car[0]=net.race.car[0]; o.car[1]=net.race.car[1];
  for(i=0;i<NET_CARS;i++){ o.choice[i]=net.choice[i]; if(net.away[i])o.away|=1<<i; }
  out(&o,sizeof o,to);
}
static void send_guest(void)
{
  Guest g;
  memset(&g,0,sizeof g);
  head(&g.h,GUEST,peer); g.disc=disc; g.at=where; g.choice=net.choice[net.me]; g.slow=slow;
  out(&g,sizeof g,&peer->at);
}
static int all_there(void)
{
  int i;
  for(i=0;i<NET_CARS;i++)if(peer[i].used&&peer[i].where!=AT_READY)return 0;
  return 1;
}
int net_start(void)
{
  int i;
  if(!net.host||net.stage!=NET_LOBBY||net.players<2)return 0;
  count_people();
  for(i=0;i<NET_CARS;i++)if(net.away[i])return 0;
  round_no++; net.stage=NET_LOAD; where=AT_LOAD; said=0;
  memset(known,0,sizeof known); memset(net.gone,0,sizeof net.gone);
  net_poll();
  return 1;
}
void net_loaded(void){ where=AT_READY; said=0; }
void net_lobby(void)
{
  where=AT_LOBBY; said=0; clock_known=0;
  if(net.host&&net.stage!=NET_OFF){ net.stage=NET_LOBBY; count_people(); }
}

static void lost(Peer *p)
{
  if(!p->used)return;
  p->used=0;
  if(!net.host){ net.stage=NET_LOST; return; }
  if(net.stage==NET_LOBBY)count_people();
  else { net.gone[p->car]=1; known[p->car].have=0; }
}
static void heard(Peer *p,const Head *h)
{
  int now=net_now();
  p->heard=now;
  p->seen=h->sent; p->seen_at=now;
  if(h->echo)
  { // the shortest way of the last seconds is the true one
    int d=now-(int)h->echo-h->held;
    if(d<0)d=0;
    if(!p->delay_at||d<p->delay||now-p->delay_at>5000){ p->delay=d; p->delay_at=now?now:1; }
    net.delay=p->delay;
  }
}
static int good(const State *s)
{
  int k;
  for(k=0;k<3;k++)if(!(fabsf(s->p[k])<1e5f))return 0;
  return s->car<NET_CARS&&s->gear<12&&s->which<3;
}
static void take_states(Peer *p,const States *s,int size)
{
  int i;
  if(s->count>NET_CARS||size<(int)(offsetof(States,s)+s->count*sizeof(State)))return;
  if(!net.host)
  {
    if(where!=AT_READY)return;
    net.stage=NET_RACE;
    if(!clock_known||(int16_t)(s->h.seq-p->last)>0)
    {
      int t=s->clock+p->delay/2,mine=clock_of+net_now()-clock_at;
      // a packet that took longer than others says too little: believe the later times
      if(!clock_known||t>mine||t<mine-300)clock_of=t; else clock_of=mine-(mine-t)/16;
      clock_at=net_now(); clock_known=1; p->last=s->h.seq;
    }
  }
  for(i=0;i<s->count;i++)
  {
    const State *n=s->s+i; Known *k;
    if(!good(n))continue;
    k=known+n->car;
    if(k->own||(net.host&&n->car!=p->car))continue;
    if(k->have&&n->time-k->s.time<=0&&n->time-k->s.time>-3000)continue;         // overtaken by a newer one
    k->s=*n; k->values[n->which]=n->value; k->have=1;
  }
}
static void take(const uint8_t *data,int size,const struct sockaddr_in *from)
{
  union { Head h; Offer o; Guest g; States s; } u; Peer *p=0; int i;
  if(size<(int)sizeof(Head)||size>(int)sizeof u)return;
  memset(&u,0,sizeof u); memcpy(&u,data,size);
  if(u.h.id!=ID)return;
  for(i=0;i<NET_CARS;i++)if(peer[i].used&&same(&peer[i].at,from))p=peer+i;
  if(net.host)
  {
    if(u.h.type==HELLO){ if(!p)send_offer(0,from); return; }
    if(u.h.type==GUEST&&size>=(int)sizeof(Guest))
    {
      if(u.g.disc!=disc)return;
      if(!p)
      {
        if(net.stage!=NET_LOBBY||net.players>=NET_CARS||u.g.at!=AT_LOBBY)return;
        for(i=0;i<NET_CARS&&peer[i].used;i++);
        if(i==NET_CARS)return;
        p=peer+i; memset(p,0,sizeof *p); p->used=1; p->at=*from;
        said=0;
      } else if(u.h.session!=session&&u.h.session)return;
      heard(p,&u.h);
      if(p->choice!=(u.g.choice&1)||p->where!=u.g.at)said=0;
      p->choice=u.g.choice&1; p->slow=u.g.slow!=0;
      // what a guest says about the race before does not count for this one
      if(u.h.round==round_no||net.stage==NET_LOBBY)p->where=u.g.at;
      if(net.stage==NET_LOBBY)count_people();
      return;
    }
    if(!p||u.h.session!=session)return;
    if(u.h.type==BYE){ lost(p); said=0; return; }
    if(u.h.type==STATE&&u.h.round==round_no&&net.stage==NET_RACE){ heard(p,&u.h); take_states(p,&u.s,size); }
    return;
  }
  if(u.h.type==OFFER&&size>=(int)sizeof(Offer))
  {
    const Offer *o=&u.o; NetRace r; int fits;
    r.track=o->track; r.laps=o->laps; r.rivals=o->rivals; r.level=o->level; r.car[0]=o->car[0]; r.car[1]=o->car[1];
    fits=o->disc==disc&&r.track<max_track&&r.car[0]<max_car&&r.car[1]<max_car&&r.laps>=1&&r.laps<=20&&r.rivals<NET_CARS&&r.level<4&&
      o->players>=1&&o->players<=NET_CARS;
    if(net.stage==NET_SEARCH)
    {
      NetHost *h=0;
      for(i=0;i<net.host_count;i++)if(!memcmp(net.hosts[i].ip,&from->sin_addr.s_addr,4)&&net.hosts[i].port==from->sin_port)h=net.hosts+i;
      if(!h){ if(net.host_count==NET_HOSTS)return; h=net.hosts+net.host_count++; }
      memcpy(h->ip,&from->sin_addr.s_addr,4); h->port=from->sin_port; h->players=o->players; h->heard=net_now();
      h->busy=o->stage!=NET_LOBBY||o->players>=NET_CARS; h->other=!fits;
      if(fits)h->race=r;
      return;
    }
    if(!p||!fits||o->you>=NET_CARS||!o->you||net.stage==NET_LOST)return;
    if(session&&u.h.session!=session)return;
    session=u.h.session;
    heard(p,&u.h);
    if(net.stage==NET_LOBBY)
    {
      int mine=net.choice[net.me];
      if(where!=AT_LOBBY)return;
      net.me=o->you; net.players=o->players; net.race=r;
      for(i=0;i<NET_CARS;i++){ net.choice[i]=o->choice[i]&1; net.away[i]=o->away>>i&1; }
      if(o->stage==NET_LOAD&&u.h.round!=round_no)
      {
        round_no=u.h.round; net.stage=NET_LOAD; where=AT_LOAD; clock_known=0;
        memset(known,0,sizeof known); memset(net.gone,0,sizeof net.gone);
        send_guest();
      } else net.choice[net.me]=mine;
    } else if(where==AT_LOBBY&&o->stage==NET_LOBBY)net.stage=NET_LOBBY;
    else if(o->stage==NET_LOBBY&&net.stage==NET_RACE)net.stage=NET_LOBBY;       // the host has ended the race
    return;
  }
  if(!p||(session&&u.h.session!=session))return;
  if(u.h.type==BYE){ lost(p); return; }
  if(u.h.type==STATE&&u.h.round==round_no){ heard(p,&u.h); take_states(p,&u.s,size); }
}

void net_poll(void)
{
  uint8_t data[512]; struct sockaddr_in from; socklen_t n; int size,i,now,most=64;
  if(sock<0)return;
  while(most-->0)
  {
    n=sizeof from;
    size=recvfrom(sock,data,sizeof data,0,(struct sockaddr *)&from,&n);
    if(size<0)break;
    take(data,size,&from);
  }
  now=net_now();
  for(i=0;i<NET_CARS;i++)
    if(peer[i].used&&now-peer[i].heard>(net.stage==NET_LOAD||(net.host&&net.stage==NET_LOBBY&&peer[i].where!=AT_LOBBY)?LOADING:SILENCE))lost(peer+i);
  if(net.stage==NET_SEARCH)
  {
    for(i=0;i<net.host_count;i++)if(now-net.hosts[i].heard>4000){ net.hosts[i]=net.hosts[--net.host_count]; i--; }
    if(now-said>=700)
    {
      Head h; struct sockaddr_in a;
      said=now; head(&h,HELLO,0);
      memset(&a,0,sizeof a);
      a.sin_family=AF_INET; a.sin_port=htons(NET_PORT); a.sin_addr.s_addr=htonl(INADDR_BROADCAST);
      out(&h,sizeof h,&a);
      if(has_extra)out(&h,sizeof h,&extra);
    }
    return;
  }
  if(net.host&&net.stage==NET_LOAD&&where==AT_READY&&all_there())net.stage=NET_RACE;
  if(now-said>=300||!said)
  {
    said=now?now:1;
    if(net.host){ for(i=0;i<NET_CARS;i++)if(peer[i].used)send_offer(peer+i,&peer[i].at); }
    else if(net.stage!=NET_LOST&&peer->used)send_guest();
  }
}

// ---------------------------------------------------------------- race
int net_pace(int run,int *clock)
{
  int want,off;
  if(net.host||!clock_known||run<1)return run;
  want=clock_of+net_now()-clock_at; off=want-(*clock+run);
  if(off>400||off<-400){ *clock+=off/5*5; return run; }
  if(off>8)run+=off>40?10:5; else if(off<-8&&run>=10)run-=5;
  return run;
}
int net_follow(int n,int clock,int ms,SimInput *in)
{
  const Known *k=known+n; const State *s=&k->s; float q[4],v[3],w[3],age; int i;
  memset(in,0,sizeof *in);
  in->clutch=1000;
  if(!k->have)return 0;
  in->steer=s->steer;
  age=(clock-s->time)/1000.0f;
  if(age>1.5f||age<-1.5f){ in->brakes=300; return 0; }   // it rolls out by itself
  age=age<0?0:age>.5f?.5f:age;
  for(i=0;i<4;i++)q[i]=s->q[i]/32767.0f;
  for(i=0;i<3;i++){ v[i]=s->vel[i]*.01f; w[i]=s->rot[i]*.001f; }
  sim_follow(n,s->p,q,v,w,age,ms);
  return 1;
}
void net_after(int n,int ms,NetCar *o)
{
  Known *k=known+n; const State *s=&k->s; SimCar *c=sim_edit(n);
  c->stalled=0;
  memset(o,0,sizeof *o);
  o->lap=-1;
  if(k->have)
  {
    c->rpm=s->rpm; c->gear=s->gear; c->skid=s->skid/255.0f; c->marks=s->wheels&15; c->dust=s->wheels>>4;
    o->flags=s->flags; o->lap=s->lap; o->last_lap=k->values[0]; o->best_lap=k->values[1]; o->finish=k->values[2];
    if(!(o->finish>0&&o->finish<100000000))o->flags&=~2;
    if((k->trail+=ms)>=50){ k->trail=0; replay_trail(n,s->time); }
  }
  c->lap=o->lap; c->last_lap=o->last_lap; c->best_lap=o->best_lap;
}
static int16_t small(float v){ return v>32767?32767:v<-32767?-32767:(int16_t)lrintf(v); }
void net_tell(int n,int clock,const SimInput *in,const NetCar *own)
{
  Known *k=known+n; State *s=&k->s; const SimCar *c=sim_car(n); float q[4],v[3],w[3]; int i;
  k->own=1; k->have=1;
  sim_motion(n,s->p,q,v,w);
  s->time=clock; s->car=n;
  for(i=0;i<4;i++)s->q[i]=small(q[i]*32767);
  for(i=0;i<3;i++){ s->vel[i]=small(v[i]*100); s->rot[i]=small(w[i]*1000); }
  s->rpm=small(c->rpm); s->steer=in->steer; s->gear=c->gear; s->skid=(uint8_t)(c->skid>1?255:c->skid*255);
  s->wheels=c->marks|c->dust<<4; s->flags=own->flags; s->lap=c->lap;
  k->values[0]=c->last_lap; k->values[1]=c->best_lap; k->values[2]=own->finish;
}
void net_send(int clock)
{
  int i,k,now=net_now(),guests=0;
  if(net.stage!=NET_RACE)return;
  for(i=0;i<NET_CARS;i++)guests+=peer[i].used;
  for(i=0;i<NET_CARS;i++)
  {
    Peer *p=peer+i; States s; int gap=slow?100*guests:p->slow?100:40;
    if(!p->used||now-p->sent<gap)continue;
    p->sent=now;
    memset(&s,0,sizeof s);
    head(&s.h,STATE,p); s.clock=clock;
    for(k=0;k<NET_CARS;k++)
    {
      const Known *n=known+k; State *t;
      if(!n->have||(net.host?k==p->car&&!n->own:!n->own))continue;
      t=s.s+s.count++; *t=n->s;
      t->car=k; t->which=(p->seq+k)%3; t->value=n->values[t->which];
    }
    out(&s,offsetof(States,s)+s.count*sizeof(State),&p->at);
  }
}
