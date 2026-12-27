// Runs the cars of Racer 0.5: sets up what its RManager and RScene did and hands over numbers.
// The physics itself are the original sources (see ../tools/fetch.py).
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <racer/racer.h>
#include <qlib/debug.h>
#include <d3/global.h>
#include <stdarg.h>
#include "sim.h"
#include "world.h"

RManager *__rmgr;
DGlobal dglobal;

static const int LINES=24;

struct Slot
{
  RCar *car;
  const Pack *pack;
  SimInput in;
  SimCar out;
  RModel *model;
  float up_rpm,down_rpm,lock;
  int shift_wait,lift,contact,knock,calm;
  RCarPos safe;                 // where the car stood well last
};
static Slot slot[SIM_CARS];
static int cars,cur,fx_time;
static const Pack *loading;             // the car that is being read
static RTimeLine *lines[LINES];
static int line_count;
static char root[64];

SkidMark sim_marks[SKID_MARKS];
int sim_mark_count;
Puff sim_puffs[PUFFS];
static int next_puff;

// ------------------------------------------- what the original sources ask for
static void say(const char *kind,const char *fmt,va_list a)
{
#ifndef SIM_QUIET
  fputs(kind,stdout); vprintf(fmt,a); putchar('\n');
#else
  (void)kind; (void)fmt; (void)a;
#endif
}
void qdbg(const char *,...){}
void qmsg(const char *,...){}
void qlog(int,const char *,...){}
void qwarn(const char *fmt,...){ va_list a; va_start(a,fmt); say("racer: ",fmt,a); va_end(a); }
void qerr(const char *fmt,...){ va_list a; va_start(a,fmt); say("racer: ",fmt,a); va_end(a); }

void *qcalloc(int n){ return calloc(1,n); }
void *qalloc(int n){ return calloc(1,n); }
void qfree(void *p){ free(p); }
string qstrdup(cstring s){ return s?strdup(s):0; }

cstring QExpandFilename(cstring name)
{ // the file system of the console knows no ".."
  static char buf[256];
  snprintf(buf,sizeof buf,"%s",name);
  char *up;
  while((up=strstr(buf,"/../")))
  {
    char *s=up;
    while(s>buf&&s[-1]!='/')s--;
    memmove(s,up+4,strlen(up+4)+1);
  }
  return buf;
}
bool QFileExists(cstring name)
{
  FILE *f=fopen(QExpandFilename(name),"rb");
  if(f)fclose(f);
  return f!=0;
}
cstring RFindFile(cstring name,cstring dir,cstring)
{
  static char buf[256];
  snprintf(buf,sizeof buf,"%s/%s",dir,name);
  return buf;
}
void RGfxVector(DVector3 *,float,float,float,float){}

RModel::RModel(RCar *_car) : geode(0),car(_car) {}
RModel::~RModel(){ delete geode; }

static const CarPart *part_named(const Pack *p,cstring file)
{
  int i,n; const CarPart *c=(const CarPart *)pack_part(p,TAG('P','A','R','T'),&n);
  for(i=0;i<n;i++)if(!strcasecmp(c[i].file,file))return c+i;
  return 0;
}
bool RModel::Load(QInfo *info,cstring path,cstring tag)
{
  char key[128],file[128];
  snprintf(key,sizeof key,"%s.%s.file",path,tag?tag:"model");
  info->GetString(key,file);
  const CarPart *c=file[0]?part_named(loading,file):0;
  if(!c)return true;
  geode=new DGeode;
  geode->box.min=DVector3(c->box[0]);
  geode->box.max=DVector3(c->box[1]);
  return true;
}

// ------------------------------------------------------- smoke and skid marks
struct Strip { DVector3 last,mid; bool used,begun; };
static Strip strips[SIM_CARS*SIM_WHEELS+4];

void sim_mark(const float *a,const float *b)
{
  SkidMark *m=sim_marks+sim_mark_count++%SKID_MARKS;
  for(int i=0;i<3;i++){ m->a[i]=a[i]; m->b[i]=b[i]; }
  m->shade=.6f;
}
int RSkidMarkManager::StartStrip()
{
  for(unsigned i=0;i<sizeof strips/sizeof *strips;i++)
    if(!strips[i].used){ strips[i].used=true; strips[i].begun=false; return i; }
  return 0;
}
int RSkidMarkManager::AddPoint(int n,DVector3 *v)
{
  Strip *s=strips+n;
  if(!s->begun){ s->begun=true; s->last=*v; return n; }
  float d=s->last.SquaredDistanceTo(v);
  if(d<.16f)return n;
  if(d<25)
  {
    sim_mark(&s->last.x,&v->x);
  }
  s->last=*v;
  return n;
}
void RSkidMarkManager::EndStrip(int n){ strips[n].used=false; }

void sim_puff(const float *p,const float *v,int kind)
{
  Puff *f=sim_puffs+next_puff++%PUFFS;
  for(int i=0;i<3;i++){ f->p[i]=p[i]; f->v[i]=v[i]*.15f; }
  f->v[1]=.6f; f->age=0; f->life=kind?1.2f:1.6f; f->kind=kind;
}
void DParticleGroup::Spawn(DVector3 *pos,DVector3 *vel,int){ sim_puff(&pos->x,&vel->x,0); }

// ---------------------------------------------------------------- laps
void RScene::TimeLineCrossed(RCar *car)
{ // as RScene did it: the lines have to be crossed one after another, the first one is start and finish
  int n=car->GetIndex(),now=RMGR->time->GetSimTime();
  SimCar *c=&slot[n].out;
  if(!line_count)return;
  if(!curTimeLine[n])
  {
    if(c->lap>=0)
    {
      c->last_lap=now-c->lap_start;
      if(c->lap<32)c->laps[c->lap]=c->last_lap;
      if(!c->best_lap||c->last_lap<c->best_lap)c->best_lap=c->last_lap;
    }
    c->lap++;
    c->lap_start=now;
  }
  curTimeLine[n]=(curTimeLine[n]+1)%line_count;
  c->line=curTimeLine[n];
}

// ---------------------------------------------------------------- set up
int sim_open(const Pack *track,const char *dir)
{
  static RManager m;
  static RScene scene;
  static RControls controls;
  static RControl control[RControls::T_COUNT];
  static RAudio audio;
  static RProfile profile;
  static RReplay replay;
  static RNetwork network;
  static RSkidMarkManager marks;
  static DParticleGroup smoke;
  char path[128];
  int i;

  sim_close();
  snprintf(root,sizeof root,"%s",dir);
  memset(&m,0,sizeof m);
  __rmgr=&m;
  snprintf(path,sizeof path,"%s/racer.ini",dir);
  m.infoMain=new QInfo(path);
  snprintf(path,sizeof path,"%s/debug.ini",dir);
  m.infoDebug=new QInfo(path);
  m.time=new RTime;
  m.scene=&scene; m.controls=&controls; m.audio=&audio; m.profile=&profile;
  m.replay=&replay; m.network=&network; m.smm=&marks; m.pgSmoke=&smoke;
  for(i=0;i<RControls::T_COUNT;i++){ control[i].value=0; controls.control[i]=&control[i]; }
  scene.env=new REnvironment;

  QInfo *d=m.infoDebug;
  m.lowSpeed=m.infoMain->GetFloat("car.low_speed",2);
  m.dampSRreversal=m.infoMain->GetFloat("car.damp_sr_reversal",.2);
  m.timePerNetworkUpdate=1<<28;
  m.maxForce=d->GetFloat("car.max_force",30000);
  m.maxTorque=d->GetFloat("car.max_torque",30000);
  m.frictionCircleMethod=d->GetInt("car.friction_circle_method",3);
  if(d->GetInt("car.use_susp_as_load"))m.devFlags|=RManager::USE_SUSP_AS_LOAD;
  if(d->GetInt("car.apply_friction_circle",1))m.devFlags|=RManager::APPLY_FRICTION_CIRCLE;
  if(d->GetInt("car.wheel_lock_adjust",1))m.devFlags|=RManager::WHEEL_LOCK_ADJUST;
  m.flags=RManager::ASSIST_AUTOCLUTCH;
  m.time->SetSpan(d->GetInt("timing.integration_time",5));

  m.odeWorld=dWorldCreate();
  m.odeSpace=dSimpleSpaceCreate();
  m.odeJointGroup=dJointGroupCreate(100000);

  m.track=m.trackVRML=new RTrack;
  world_open(track);
  const Line *l=(const Line *)pack_part(track,TAG('T','I','M','E'),&line_count);
  if(line_count>LINES)line_count=LINES;
  for(i=0;i<line_count;i++)
  {
    DVector3 a(l[i].from),b(l[i].to);
    lines[i]=new RTimeLine(&a,&b);
  }
  if(!line_count){ DVector3 a(1e6f,0,1e6f),b(1e6f+1,0,1e6f); lines[0]=new RTimeLine(&a,&b); }
  m.track->timeLine=lines;
  l=(const Line *)pack_part(track,TAG('G','R','I','D'),&m.track->gridPosCount);
  if(m.track->gridPosCount>8)m.track->gridPosCount=8;
  for(i=0;i<m.track->gridPosCount;i++)
  {
    m.track->gridPos[i].from=DVector3(l[i].from);
    m.track->gridPos[i].to=DVector3(l[i].to);
  }
  return 1;
}

void sim_close(void)
{
  int i;
  if(!__rmgr)return;
  for(i=0;i<cars;i++)delete slot[i].car;
  cars=0;
  for(i=0;i<LINES;i++){ delete lines[i]; lines[i]=0; }
  dJointGroupDestroy(RMGR->odeJointGroup);
  dSpaceDestroy(RMGR->odeSpace);
  dWorldDestroy(RMGR->odeWorld);
  delete RMGR->track; delete RMGR->scene->env; delete RMGR->time;
  delete RMGR->infoMain; delete RMGR->infoDebug;
  sim_mark_count=next_puff=fx_time=0;
  memset(strips,0,sizeof strips); memset(sim_puffs,0,sizeof sim_puffs);
  __rmgr=0;
}

int sim_places(void){ return RMGR->track->gridPosCount; }

int sim_add(const char *name,const Pack *pack)
{
  if(cars==SIM_CARS)return -1;
  Slot *s=slot+cars;
  memset(s,0,sizeof *s);
  loading=s->pack=pack;
  setenv("RACER",root,1);
  s->car=new RCar(name);
  s->up_rpm=s->car->GetInfo()->GetFloat("engine.shifting.shift_up_rpm",5500);
  s->down_rpm=s->car->GetInfo()->GetFloat("engine.shifting.shift_down_rpm",2000);
  // half of what car.ini says, see RCar::SetInput
  s->lock=s->car->GetInfo()->GetFloat("wheel0.lock",40)*(PI/180)*.5f;
  if(s->lock<.1f)s->lock=.1f;
  s->car->SetIndex(cars);
  s->car->GetGearBox()->SetGear(0);
  RMGR->scene->curTimeLine[cars]=0;
  return cars++;
}

static void fill(Slot *s);

struct Shift : RGearBox
{
  static void stop(RGearBox *g){ g->*(&Shift::autoShiftStart)=0; }
};

static void settle(Slot *s,RCarPos *pos)
{ // the heights in special.ini are those of the line that was drawn, not of the ground
  RCarPos p=*pos;
  p.from.y=sim_height(p.from.x,p.from.y+2,p.from.z,0);
  p.to.y=sim_height(p.to.x,p.to.y+2,p.to.z,0);
  s->car->Warp(&p);
  // Warp forgets what turns between the engine and the wheels: the clutch would slip from then on
  s->car->GetGearBox()->SetRotationVel(0);
  s->car->GetGearBox()->SetRotationAcc(0);
  for(int i=0;i<s->car->GetDifferentials();i++)
  {
    s->car->GetDifferential(i)->SetRotationVel(0);
    s->car->GetDifferential(i)->SetRotationAcc(0);
  }
  Shift::stop(s->car->GetGearBox());
  s->car->GetGearBox()->SetGear(0);
  s->safe=*pos;
  s->car->GetBody()->PostIntegrate();
  s->shift_wait=s->lift=0;
}
void sim_put(int n,const float from[3],const float to[3])
{
  RCarPos p;
  p.from=DVector3(from); p.to=DVector3(to);
  settle(slot+n,&p);
  fill(slot+n);
}
void sim_place(int n,int where)
{
  Slot *s=slot+n;
  RTrack *t=RMGR->track;
  if(!t->gridPosCount)return;
  settle(s,t->GetGridPos(where%t->gridPosCount));
  RMGR->scene->curTimeLine[n]=0;
  memset(&s->out,0,sizeof s->out);
  s->out.lap=-1;
  fill(s);
}
void sim_input(int n,const SimInput *in){ slot[n].in=*in; }
int sim_time(void){ return RMGR->time->GetSimTime(); }
const SimCar *sim_car(int n){ return &slot[n].out; }
SimCar *sim_edit(int n){ return &slot[n].out; }
void sim_refresh(void){ for(int i=0;i<cars;i++)fill(slot+i); }

void sim_motion(int n,float *p,float *q,float *v,float *w)
{
  dBodyID b=slot[n].car->GetBody()->GetODEBody();
  int i;
  for(i=0;i<3;i++){ p[i]=dBodyGetPosition(b)[i]; v[i]=dBodyGetLinearVel(b)[i]; w[i]=dBodyGetAngularVel(b)[i]; }
  for(i=0;i<4;i++)q[i]=dBodyGetQuaternion(b)[i];
}
void sim_follow(int n,const float *p,const float *q,const float *v,const float *w,float age,int ms)
{ // softly to where the car should be by now
  dBodyID b=slot[n].car->GetBody()->GetODEBody();
  const dReal *at=dBodyGetPosition(b),*is=dBodyGetQuaternion(b);
  float to[3],go[3],t[4],k=1-expf(-ms/110.0f),far=0,dot=0,len=0,a=w[1]*age,s=sinf(a*.5f),c=cosf(a*.5f);
  int i;
  // along the bend it drives
  to[0]=p[0]+(v[0]*c+v[2]*s)*age; to[1]=p[1]+v[1]*age; to[2]=p[2]+(v[2]*c-v[0]*s)*age;
  s=sinf(a); c=cosf(a);
  go[0]=v[0]*c+v[2]*s; go[1]=v[1]; go[2]=v[2]*c-v[0]*s;
  a=age*.5f;
  t[0]=q[0]-a*(w[0]*q[1]+w[1]*q[2]+w[2]*q[3]);
  t[1]=q[1]+a*(w[0]*q[0]+w[1]*q[3]-w[2]*q[2]);
  t[2]=q[2]+a*(w[1]*q[0]+w[2]*q[1]-w[0]*q[3]);
  t[3]=q[3]+a*(w[2]*q[0]+w[0]*q[2]-w[1]*q[1]);
  for(i=0;i<4;i++)len+=t[i]*t[i];
  if(!(len>.25f&&len<4))return;
  len=1/sqrtf(len);
  for(i=0;i<4;i++){ t[i]*=len; dot+=t[i]*is[i]; }
  for(i=0;i<3;i++)far+=(to[i]-at[i])*(to[i]-at[i]);
  if(far>25||fabsf(dot)<.9f)k=1;
  dBodySetPosition(b,at[0]+(to[0]-at[0])*k,at[1]+(to[1]-at[1])*k,at[2]+(to[2]-at[2])*k);
  dQuaternion r;
  for(len=0,i=0;i<4;i++){ r[i]=is[i]*(1-k)+(dot<0?-t[i]:t[i])*k; len+=r[i]*r[i]; }
  for(len=1/sqrtf(len),i=0;i<4;i++)r[i]*=len;
  dBodySetQuaternion(b,r);
  dBodySetLinearVel(b,go[0],go[1],go[2]);
  dBodySetAngularVel(b,w[0],w[1],w[2]);
  slot[n].car->GetBody()->PostIntegrate();
}

int sim_part(int n,const char *what)
{
  char key[64],file[128];
  int count;
  const char *tag=strchr(what,'.');
  if(tag)snprintf(key,sizeof key,"%s.file",what);
  else snprintf(key,sizeof key,"%s.model.file",what);
  slot[n].car->GetInfo()->GetString(key,file);
  const CarPart *c=file[0]?part_named(slot[n].pack,file):0;
  return c?(int)(c-(const CarPart *)pack_part(slot[n].pack,TAG('P','A','R','T'),&count)):-1;
}
float sim_number(int n,const char *path){ return slot[n].car->GetInfo()->GetFloat(path); }
int sim_text(int n,const char *path,char *out,int size)
{
  char buf[256];
  slot[n].car->GetInfo()->GetString(path,buf);
  snprintf(out,size,"%s",buf);
  return out[0]!=0;
}

// --------------------------------------------------------------- driving
static void controls_of(Slot *s)
{
  RControl **c=RMGR->controls->control;
  c[RControls::T_CLUTCH]->value=1000-s->in.clutch;
  c[RControls::T_HANDBRAKE]->value=s->in.handbrake;
  c[RControls::T_STARTER]->value=s->in.starter;
  c[RControls::T_SHIFTUP]->value=s->in.up;
  c[RControls::T_SHIFTDOWN]->value=s->in.down;
}

static void automatic(Slot *s)
{ // the original has the numbers for it in car.ini but no code
  RCar *c=s->car;
  RGearBox *g=c->GetGearBox();
  int gear=g->GetGear();
  // the speed of the wheels counts: the engine runs free while the clutch is open
  float rpm=g->GetRotationVel()*g->GetRatio()*60/(2*PI),speed=c->GetBody()->GetLinVelBC()->z;
  if(s->shift_wait>0)return;
  if(gear<2)return;
  float up=s->up_rpm,down=s->down_rpm;
  bool slip=c->GetWheel(2)->GetSlipRatio()>.3f&&speed<12;
  if(rpm>up+s->in.throttle*.6f&&gear<g->GetGears()&&!slip)
  { s->in.up=1; s->shift_wait=160; }
  else if(gear>2&&rpm<down+s->in.brakes*.8f+s->in.throttle*.6f)
  { s->in.down=1; s->shift_wait=140; }
}

static void fill(Slot *s)
{
  SimCar *o=&s->out;
  RCar *c=s->car;
  RBody *b=c->GetBody();
  const float *r=b->GetRotPosM()->GetM();
  int i,k;
  for(i=0;i<3;i++)
  {
    for(k=0;k<3;k++)o->m[i*4+k]=r[k*3+i];
    o->m[i*4+3]=0;
    o->m[12+i]=(&b->GetPosition()->x)[i];
    o->vel[i]=(&b->GetVelocity()->x)[i];
  }
  o->m[15]=1;
  o->lock=0; o->marks=o->dust=0;
  for(i=0,o->touches=0;i<c->GetWheels()&&i<SIM_WHEELS;i++)
  {
    RWheel *w=c->GetWheel(i);
    RSurfaceInfo *si=w->GetSurfaceInfo();
    for(k=0;k<3;k++)o->wheel[i][k]=(&w->GetPosition()->x)[k];
    o->spin[i]=w->GetRotation();
    o->turn[i]=w->GetHeading();
    o->ground[i]=si->y;
    o->turns[i]=w->GetRotationV();
    if(fabsf(w->GetSlipRatio())>.2f&&w->IsOnSurface())o->marks|=1<<i;
    if(si->surfaceType&&si->surfaceType->rollingResistanceFactor>2)o->dust|=1<<i;
    o->surface[i]=si->surfaceType?si->surfaceType->baseType:0;
    if(w->IsOnSurface())o->touches|=1<<i;
    if(w->GetSlipRatio()<o->lock)o->lock=w->GetSlipRatio();
  }
  o->steer=c->GetSteer()->GetAngle();
  o->rpm=c->GetEngine()->GetRPM();
  o->speed=b->GetLinVelBC()->z;
  o->slip=c->GetWheels()>3?(c->GetWheel(2)->GetSlipRatio()+c->GetWheel(3)->GetSlipRatio())*.5f:0;
  o->stalled=c->GetEngine()->IsStalled();
  o->gear=c->GetGearBox()->GetGear();
  o->skid=c->GetRAPSkid()?c->GetRAPSkid()->vol/256.0f:0;
  o->shifts=c->GetRAPGear()->GetSample()->plays;
  o->scratches=c->GetRAPGearMiss()->GetSample()->plays;
  o->starts=c->GetRAPStarter()->GetSample()->plays;
}

void sim_age(int ms)
{
  int i,k;
  for(i=0;i<PUFFS;i++)
  {
    Puff *p=sim_puffs+i;
    if(p->age>=p->life)continue;
    p->age+=ms/1000.0f;
    for(k=0;k<3;k++)p->p[k]+=p->v[k]*ms/1000.0f;
  }
}
static void effects(int ms)
{
  int i,k;
  sim_age(ms);
  fx_time+=ms;
  if(fx_time<50)return;
  fx_time=0;
  for(i=0;i<cars;i++)
  {
    RCar *c=slot[i].car;
    c->ProcessFX();
    float v=fabsf(slot[i].out.speed);
    if(v>6)
      for(k=2;k<4;k++)
      {
        RSurfaceInfo *s=c->GetWheel(k)->GetSurfaceInfo();
        if(s->surfaceType&&s->surfaceType->rollingResistanceFactor>2&&(rand()&3)<(v>15?2:1))
          sim_puff(&s->x,&c->GetVelocity()->x,1);
      }
  }
}

static void bump(void)
{ // cars against each other: boxes as rows of three balls along the car
  static const float at[3]={ -.36f,0,.36f };
  for(int i=0;i<cars;i++)for(int k=i+1;k<cars;k++)
  {
    RBody *a=slot[i].car->GetBody(),*b=slot[k].car->GetBody();
    DVector3 *pa=a->GetPosition(),*pb=b->GetPosition();
    if(pa->SquaredDistanceTo(pb)>49)continue;
    for(int u=0;u<3;u++)for(int v=0;v<3;v++)
    {
      DVector3 la(0,0,at[u]*a->GetSize()->z),lb(0,0,at[v]*b->GetSize()->z),wa,wb;
      a->ConvertBodyToWorldPos(&la,&wa);
      b->ConvertBodyToWorldPos(&lb,&wb);
      float r=(a->GetSize()->x+b->GetSize()->x)*.5f,dx=wb.x-wa.x,dy=wb.y-wa.y,dz=wb.z-wa.z;
      float d2=dx*dx+dy*dy+dz*dz;
      if(d2>=r*r||d2<1e-4f)continue;
      float d=sqrtf(d2);
      dContact c;
      memset(&c,0,sizeof c);
      c.surface.mode=dContactBounce;
      c.surface.mu=60;
      c.surface.bounce=.2f;
      c.surface.bounce_vel=.1f;
      c.geom.normal[0]=-dx/d; c.geom.normal[1]=0; c.geom.normal[2]=-dz/d;
      float h=sqrtf(dx*dx+dz*dz)/d;
      if(h<.3f)continue;
      c.geom.normal[0]/=h; c.geom.normal[2]/=h;
      c.geom.pos[0]=(wa.x+wb.x)*.5f; c.geom.pos[1]=(wa.y+wb.y)*.5f; c.geom.pos[2]=(wa.z+wb.z)*.5f;
      c.geom.depth=r-d<.1f?r-d:.1f;
      dJointAttach(dJointCreateContact(RMGR->odeWorld,RMGR->odeJointGroup,&c),a->GetODEBody(),b->GetODEBody());
      slot[i].contact=slot[k].contact=20;
    }
  }
}

static bool sane(RCar *c)
{ // numbers of some cars run away when they lie on their roof or the settings are odd
  DVector3 *p=c->GetBody()->GetPosition(),*v=c->GetBody()->GetVelocity();
  float f=fabsf(p->x)+fabsf(p->y)+fabsf(p->z),g=fabsf(v->x)+fabsf(v->y)+fabsf(v->z);
  if(!(f<1e5f&&g<400&&fabsf(c->GetEngine()->GetRPM())<1e5f))return false;
  for(int i=0;i<c->GetWheels();i++)
    if(!(fabsf(c->GetWheel(i)->GetRotationV())<3000))return false;
  return true;
}
static void watch(Slot *s,int ms)
{
  if(!sane(s->car))
  {
    RCarPos p=s->safe;
    settle(s,&p);
    fill(s);
    s->calm=0;
    return;
  }
  if(s->out.touches!=15||s->out.m[5]<.9f){ s->calm=0; return; }
  if((s->calm+=ms)<1000)return;
  s->calm=0;
  DVector3 *p=s->car->GetBody()->GetPosition();
  float z=s->car->GetBody()->GetSize()->z*.5f;
  s->safe.from=DVector3(p->x+s->out.m[8]*z,p->y+s->out.m[9]*z,p->z+s->out.m[10]*z);
  s->safe.to=DVector3(p->x-s->out.m[8]*z,p->y-s->out.m[9]*z,p->z-s->out.m[10]*z);
}

static void step(void)
{
  for(cur=0;cur<cars;cur++)
  {
    Slot *s=slot+cur;
    controls_of(s);
    if(s->in.automatic)automatic(s);
    if((s->in.up||s->in.down)&&!s->lift)s->lift=s->car->GetGearBox()->GetGear()>=2?70:0;
    if(s->shift_wait>0)s->shift_wait--;
    if(s->lift>0)s->lift--;
    // the foot comes off the pedal while the gear changes
    s->car->SetInput(-s->in.steer,s->lift?0:s->in.throttle,s->in.brakes);
    s->car->GetDriveLine()->SetInput(1000-s->in.clutch,s->in.handbrake);
    s->car->Animate();
  }
  bump();
  dWorldStep(RMGR->odeWorld,RR_TIMESTEP);
  dJointGroupEmpty(RMGR->odeJointGroup);
  for(cur=0;cur<cars;cur++)
  {
    slot[cur].car->PostIntegrate();
    if(!sane(slot[cur].car))watch(slot+cur,0);
  }
  RMGR->time->AddSimTime(RMGR->time->GetSpanMS());
}

void sim_run(int ms)
{
  int i,n=ms/RMGR->time->GetSpanMS();
  if(n<1)return;
  while(n-->0)step();
  for(i=0;i<cars;i++)
  {
    Slot *s=slot+i;
    controls_of(s);
    s->car->OnGfxFrame();
    s->in.up=s->in.down=0;
    fill(s);
    watch(s,ms);
    if(s->contact==20&&!s->knock){ s->out.hits++; s->knock=15; }
    if(s->contact>0)s->contact--;
    if(s->knock>0)s->knock--;
  }
  effects(ms);
}

float sim_lock(int n){ return slot[n].lock; }       // how far the front wheels turn, in radians
