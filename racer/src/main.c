// Racer for the Dreamcast: menu, race, cameras and what is on the screen.
// The cars are those of Racer 0.5 by Ruud van Gaal, see sim.cpp.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <kos.h>
#include <dc/maple/controller.h>
#include <dc/maple/purupuru.h>
#include <dc/flashrom.h>
#include <dc/vmu_pkg.h>
#include <math.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "driver.h"
#include "gfx.h"
#include "sound.h"
#include "replay.h"
#include "net.h"
#include "line.h"
#include <stddef.h>
#ifdef RACER_TEST_HOST
#include <arpa/inet.h>
#include <sys/socket.h>
#endif

#define PI 3.14159265f
#define TRACKS 32
#define CARS 32
#ifndef RACER_TEST_MODE
#define RACER_TEST_MODE 0
#endif
#ifndef RACER_TEST_CONSOLES
#define RACER_TEST_CONSOLES 2
#endif
#ifndef RACER_TEST_RACES
#define RACER_TEST_RACES 1
#endif
#ifndef RACER_TEST_IP
#define RACER_TEST_IP 0,0,0,0
#endif
#define SEEN 4                          // cars in a race
#define DISC "/cd"

typedef struct { char dir[4],name[48]; int race; } Entry;
static Entry tracks[TRACKS],cars[CARS];
static int track_count,car_count,german;
static Pack *common; static Pictures art;

// what the player chose; kept on the memory card
typedef struct
{
  uint32_t id;
  int track,car[2],mode,laps,rivals,level,gears,camera[2],wide;
  struct { char name[24]; int lap,race; } best[TRACKS];
  uint8_t host[4];                      // newer than the rest
} Saved;
static Saved saved={ 0x31435253 };
enum { MODE_RACE,MODE_TIME,MODE_TWO,MODE_NET,MODES };
static uint32_t disc_id;                // what is on the disc

static const char *say(const char *en,const char *de){ return german?de:en; }

static Pack *load(const char *name)
{
  file_t f=fs_open(name,O_RDONLY); Pack *p; size_t n;
  if(f<0)return 0;
  n=fs_total(f);
  p=memalign(32,n+32);
  if(p&&fs_read(f,p,n)!=(ssize_t)n){ free(p); p=0; }
  fs_close(f);
  if(p&&p->id!=PACK_ID){ free(p); p=0; }
  return p;
}

// --------------------------------------------------------- memory card
static void card_path(char *path)
{
  maple_device_t *d=maple_enum_type(0,MAPLE_FUNC_MEMCARD);
  path[0]=0;
  if(d)sprintf(path,"/vmu/%c%d/RACER_DC",'a'+d->port,d->unit);
}
static void card_load(void)
{
  char path[32]; file_t f; uint8_t *data; vmu_pkg_t pkg; int n;
  card_path(path);
  if(!path[0]||(f=fs_open(path,O_RDONLY))<0)return;
  n=fs_total(f); data=malloc(n);
  if(data&&fs_read(f,data,n)==n&&!vmu_pkg_parse(data,n,&pkg)&&(pkg.data_len==sizeof saved||pkg.data_len==(int)offsetof(Saved,host))&&((Saved *)pkg.data)->id==saved.id)
    memcpy(&saved,pkg.data,pkg.data_len);
  free(data); fs_close(f);
}
static void card_save(void)
{
  static uint8_t icon[512]; static uint16_t colors[16]={ 0xF000,0xFFC0,0xFFFF };
  char path[32]; file_t f; uint8_t *data; int n,i; vmu_pkg_t pkg;
  card_path(path);
  if(!path[0])return;
  for(i=0;i<1024;i++)
  { // an R of a checkered flag
    int x=i&31,y=i>>5,c=((x>>2)+(y>>2))&1?2:0;
    if(x>7&&x<24&&y>5&&y<26)c=(x<12||(y<10&&x<21)||(y>13&&y<18&&x<21)||(x>19&&y>7&&y<16)||(y>17&&x-y>-7+3&&x-y<1+3-3))?1:0;
    icon[i/2]|=i&1?c:c<<4;
  }
  memset(&pkg,0,sizeof pkg);
  strcpy(pkg.desc_short,"RACER"); strcpy(pkg.desc_long,"Racer for Dreamcast"); strcpy(pkg.app_id,"RACER_DC");
  pkg.icon_cnt=1; pkg.icon_data=icon; memcpy(pkg.icon_pal,colors,sizeof colors);
  pkg.data=(uint8_t *)&saved; pkg.data_len=sizeof saved;
  if(vmu_pkg_build(&pkg,&data,&n)<0)return;
  fs_unlink(path);
  if((f=fs_open(path,O_WRONLY))>=0){ fs_write(f,data,n); fs_close(f); }
  free(data);
}
static int *best_of(const char *name)
{ // two times of this track: lap and race
  int i;
  for(i=0;i<TRACKS;i++)
  {
    if(!saved.best[i].name[0])snprintf(saved.best[i].name,24,"%.23s",name);
    if(!strncmp(saved.best[i].name,name,23))return &saved.best[i].lap;
  }
  return &saved.best[TRACKS-1].lap;
}

// ------------------------------------------------------------ controller
typedef struct { float x,gas,brake; uint32_t held,hit; int there; maple_device_t *shake; } Pad;
static Pad pads[2];                 // the first two controllers, whatever they are plugged into
static int pads_most,pads_gone;     // so many there were, so long one of them has been missing
#define PAD_BACK (1u<<30)           // down on the cross alone: neither the stick nor a corner of the cross while steering
#define PAD_DOWN (1u<<31)
static void read_pads(void)
{
  int i,n=0;
  for(i=0;i<2;i++){ pads[i].there=0; pads[i].hit=0; }
  for(i=0;i<4&&n<2;i++)
  {
    maple_device_t *d=maple_enum_dev(i,0); cont_state_t *s; Pad *p; uint32_t b; float x; int k;
    if(!d||!(d->info.functions&MAPLE_FUNC_CONTROLLER)||!(s=(cont_state_t *)maple_dev_status(d)))continue;
    p=pads+n++;
    b=s->buttons;
    if(s->joyy<-70)b|=CONT_DPAD_UP;
    if(s->joyy>70)b|=CONT_DPAD_DOWN;
    if(s->joyx<-70)b|=CONT_DPAD_LEFT;
    if(s->joyx>70)b|=CONT_DPAD_RIGHT;
    if(s->buttons&CONT_DPAD_DOWN)b|=PAD_DOWN;
    p->hit=b&~p->held; p->held=b; p->there=1;
    if((p->hit&PAD_DOWN)&&!(s->buttons&(CONT_DPAD_LEFT|CONT_DPAD_RIGHT)))p->hit|=PAD_BACK;
    x=s->joyx/127.0f;
    x=fabsf(x)<.08f?0:(x-(x>0?.08f:-.08f))/.92f;
    if(s->buttons&CONT_DPAD_LEFT)x=-1;
    if(s->buttons&CONT_DPAD_RIGHT)x=1;
    p->x=x;
    p->gas=s->rtrig/255.0f; p->brake=s->ltrig/255.0f;
    p->shake=0;
    for(k=1;k<=5;k++){ maple_device_t *u=maple_enum_dev(i,k); if(u&&(u->info.functions&MAPLE_FUNC_PURUPURU))p->shake=u; }
  }
  if(n>=pads_most){ pads_most=n; pads_gone=0; } else pads_gone++;
  for(;n<2;n++)memset(pads+n,0,sizeof pads[n]);                       // pulled out: nothing stays pressed
}
static int pad_lost(void)
{ // once, when a controller has been pulled out
  if(pads_gone<20)return 0;
  pads_most=pads[0].there+pads[1].there; pads_gone=0;
  return 1;
}
static void shake(Pad *p,int strong)
{
  if(p->shake)purupuru_rumble_raw(p->shake,strong?0x011A7010:0x05206010);
}
static int menu_hit(uint32_t b){ return (pads[0].hit|pads[1].hit)&b; }

// ------------------------------------------------------------- pictures
static const float dark[3]={ .02f,.03f,.05f };
static const Window whole={ 0,0,640,480 };
static View no_view={ { 0,0,0 },{ -1,0,0 },{ 0,1,0 },{ 0,0,1 },60 };
#define WHITE 0xFFFFFFFF
#define GOLD 0xFFFFC820
#define GREY 0xFFA8B4C8

static void only_flat(void)
{ // a frame without a world
  gfx_begin(dark,0,0);
  gfx_list(0); gfx_list(1); gfx_list(2);
  gfx_view(&whole,&no_view);
}
static void loading(const char *what)
{
  int i;
  for(i=0;i<2;i++)
  {
    only_flat();
    gfx_flat(&art,picture(&art,"loading.tga"),320,240,640,640,0,WHITE,10);
    gfx_box(0,0,640,48,0xB0000000,11); gfx_text(what,320,11,26,WHITE,0);
    gfx_end();
  }
}
static void time_text(char *s,int ms)
{
  if(ms<=0)strcpy(s,"-:--.---");
  else sprintf(s,"%d:%02d.%03d",ms/60000,ms/1000%60,ms%1000);
}

// ---------------------------------------------------------------- race
typedef struct
{
  int person;                           // which controller, -1 the computer or another console
  int far;                              // another console drives it
  int kind,skin,lap_before,done,finish; // kind: which model
  float steer; int scratches,starts,shifts,hits,reverse;
  float behind[3],look[3]; int fresh;   // camera
  int braking;
  Driver *d;
} Racer;
static Racer racers[SEEN]; static Driver drivers[SEEN];
static int racer_count,people,order[SEEN],me,seats;     // people: at this console; me: the first car of them; seats: people in all
static Model world,models[2]; static Pack *world_pack,*car_packs[2]; static int kinds;
static const TrackInfo *info;
static float sun[3];
static int race_time,go_at,laps,mode,finished,watching,hush,plain;  // watching: camera of the replay; hush: no sounds; plain: nothing on the glass
static float map_box[4]; static float map_line[2*256]; static int map_points;

static int part_count(const Model *m){ int n; pack_part(m->pic.pack,TAG('P','A','R','T'),&n); return n; }
static const CarPart *part_of(const Model *m,int n){ return (const CarPart *)pack_part(m->pic.pack,TAG('P','A','R','T'),0)+n; }

static void turn(float *m,const float *a,const float *b)
{ // m = a after b, both columns
  int i,k;
  for(i=0;i<4;i++)for(k=0;k<3;k++)m[i*4+k]=a[k]*b[i*4]+a[4+k]*b[i*4+1]+a[8+k]*b[i*4+2]+(i==3?a[12+k]:0);
  m[3]=m[7]=m[11]=0; m[15]=1;
}

static void draw_part(const Racer *r,int part,int level,const float *place,float shine)
{
  const Model *m=models+r->kind; int n=part_count(m); const CarPart *p;
  if(part<0)return;
  while(level>0&&(part+level>=n||!strchr(part_of(m,part+level)->file,'#')))level--;
  p=part_of(m,part+level);
  gfx_part(m,p->first,p->count,place,r->skin,sun,shine);
}

typedef struct { int body,steer,wheel[4],brakes,inside; float wheel_place[3],tilt,eye[3],eye_down,fov,shadow[2]; int shadow_tex; } Parts;
static Parts parts[SIM_CARS];

static int has_word(const char *s,const char *w)
{
  for(;*s;s++)if(!strncasecmp(s,w,strlen(w)))return 1;
  return 0;
}
static void find_parts(int n,const Model *m)
{
  Parts *p=parts+n; int i; char key[40],s[8];
  const CarInfo *c=pack_part(m->pic.pack,TAG('I','N','F','O'),0);
  memset(p,0,sizeof *p);
  p->body=sim_part(n,"body");
  p->inside=sim_part(n,"body.model_incar");
  if(p->inside<0)p->inside=p->body;
  p->steer=sim_part(n,"steer");
  p->brakes=sim_part(n,"body.model_braking_l");
  for(i=0;i<4;i++){ sprintf(key,"wheel%d",i); p->wheel[i]=sim_part(n,key); }
  p->wheel_place[0]=sim_number(n,"steer.x"); p->wheel_place[1]=sim_number(n,"steer.y"); p->wheel_place[2]=sim_number(n,"steer.z");
  p->tilt=sim_number(n,"steer.xa")*PI/180;
  p->eye[0]=p->wheel_place[0]; p->eye[1]=p->wheel_place[1]+.22f; p->eye[2]=p->wheel_place[2]-.46f; p->eye_down=.1f; p->fov=65;
  for(i=0;i<20;i++)
  { // the camera of the driver: first the one that says so, then by its name
    int k=i%10,yes; char name[32]="";
    sprintf(key,"camera%d.model",k);
    yes=sim_text(n,key,s,sizeof s)&&s[0]=='1';
    if(i>=10)
    {
      sprintf(key,"camera%d.name",k); sim_text(n,key,name,sizeof name);
      yes=has_word(name,"driver")||has_word(name,"inside")||has_word(name,"cockpit");
    }
    if(yes)
    {
      static const char *part[]={ "camera%d.offset.x","camera%d.offset.y","camera%d.offset.z","camera%d.angle.x","camera%d.fov" };
      float v[5]; int q;
      for(q=0;q<5;q++){ sprintf(key,part[q],k); v[q]=sim_number(n,key); }
      // version 0.5 counted down from the car, later ones up; nobody sits below its middle
      p->eye[0]=v[0]; p->eye[1]=fabsf(v[1]); p->eye[2]=v[2]; p->eye_down=v[3]*PI/180;
      if(v[4]>20)p->fov=v[4];
      break;
    }
  }
  p->shadow[0]=c->shadow[0]; p->shadow[1]=c->shadow[1]; p->shadow_tex=c->shadow_tex;
}

static void draw_car(int n,int inside,int list)
{
  const SimCar *c=sim_car(n); const Racer *r=racers+n; const Parts *p=parts+n;
  float m[16],far,shine; int level,i,seen;
  seen=gfx_seen(c->m+12,3,&far);
  if(!seen)return;
  // with two pictures in one frame there is less time for each car
  level=people>1&&!inside?far<16?1:2:far<9?0:far<34?1:2;
  shine=people<2&&level<2?.4f:0;
  draw_part(r,inside?p->inside:p->body,level,c->m,inside?0:shine);
  if(p->brakes>=0&&r->braking)draw_part(r,p->brakes,0,c->m,0);
  if(p->steer>=0&&far<9)
  {
    float a=cosf(p->tilt),b=sinf(p->tilt),s=sinf(-c->steer),k=cosf(-c->steer);
    float l[16]={ k,s*a,s*b,0, -s,k*a,k*b,0, 0,-b,a,0, p->wheel_place[0],p->wheel_place[1],p->wheel_place[2],1 };
    turn(m,c->m,l); draw_part(r,p->steer,0,m,0);
  }
  if(inside||list==LIST_CLEAR)return;
  for(i=0;i<4;i++)
  {
    float s=sinf(c->turn[i]),k=cosf(c->turn[i]),a=cosf(c->spin[i]),b=sinf(c->spin[i]);
    float l[16]={ k,0,-s,0, s*b,a,k*b,0, s*a,-b,k*a,0, c->wheel[i][0],c->wheel[i][1],c->wheel[i][2],1 };
    turn(m,c->m,l); draw_part(r,p->wheel[i],level,m,0);
  }
}

static void draw_shadow(int n)
{
  const SimCar *c=sim_car(n); const Parts *p=parts+n; Corner q[4]; int i,k; float far,g;
  if(!gfx_seen(c->m+12,3,&far)||far>150)return;
  if((c->touches&15)==0)return;
  for(i=0;i<4;i++)
  {
    float x=(i&2?-.5f:.5f)*p->shadow[0],z=(i&1?-.5f:.5f)*p->shadow[1];
    for(k=0;k<3;k++)q[i].p[k]=c->m[12+k]+c->m[k]*x+c->m[8+k]*z;
    // the ground below the nearest wheel, carried on along the car
    g=c->ground[i&1?(i&2?3:2):(i&2?1:0)];
    if(g>c->m[13]+1||g<c->m[13]-3)return;
    g+=c->m[9]*(z-c->wheel[i&1?2:0][2]);
    q[i].p[1]=g+.015f;
    q[i].u=i&2?1:0; q[i].v=i&1?1:0; q[i].color=0xD0FFFFFF;
  }
  gfx_quad(&models[racers[n].kind].pic,p->shadow_tex,q,1.003f);
}

static void draw_marks(const float *eye)
{
  int i=sim_mark_count>SKID_MARKS?sim_mark_count-SKID_MARKS:0,drawn=0;
  for(i=sim_mark_count-1;i>=0&&i>sim_mark_count-SKID_MARKS&&drawn<160;i--)
  {
    const SkidMark *s=sim_marks+i%SKID_MARKS; Corner q[4]; float dx=s->b[0]-s->a[0],dz=s->b[2]-s->a[2],d; int k;
    float ex=s->a[0]-eye[0],ez=s->a[2]-eye[2];
    if(ex*ex+ez*ez>70*70||!gfx_seen(s->a,1,0))continue;
    d=.08f/(sqrtf(dx*dx+dz*dz)+1e-4f); dx*=d; dz*=d;
    for(k=0;k<4;k++)
    {
      const float *p=k&2?s->b:s->a; float f=k&1?1:-1;
      q[k].p[0]=p[0]+dz*f; q[k].p[1]=p[1]+.01f; q[k].p[2]=p[2]-dx*f; q[k].u=q[k].v=0; q[k].color=0x78080808;
    }
    gfx_quad(0,-1,q,1.0025f); drawn++;
  }
}
static void draw_smoke(const View *v)
{
  static int tex=-2; int i,k;
  if(tex==-2)tex=picture(&art,"smoke1.tga");
  for(i=0;i<PUFFS;i++)
  {
    const Puff *p=sim_puffs+i; Corner q[4]; float t,s; int a;
    if(p->age>=p->life||!gfx_seen(p->p,1.5f,&t)||t<.8f)continue;
    t=p->age/p->life; s=.35f+t*1.3f; a=(int)((1-t)*(p->kind?150:190));
    for(k=0;k<4;k++)
    {
      int j; float x=k&2?s:-s,y=k&1?s:-s;
      for(j=0;j<3;j++)q[k].p[j]=p->p[j]-v->left[j]*x+v->up[j]*y;
      q[k].p[1]+=s*.5f;
      q[k].u=k&2?1:0; q[k].v=k&1?0:1; q[k].color=(uint32_t)a<<24|(p->kind?0x9A8866:0xF0F0F0);
    }
    gfx_quad(&art,tex,q,1);
  }
}

// ------------------------------------------------------------- cameras
static void norm(float *v){ float s=1/sqrtf(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]+1e-12f); v[0]*=s; v[1]*=s; v[2]*=s; }
static void cross(float *o,const float *a,const float *b)
{ o[0]=a[1]*b[2]-a[2]*b[1]; o[1]=a[2]*b[0]-a[0]*b[2]; o[2]=a[0]*b[1]-a[1]*b[0]; }
static void look(View *v,const float *eye,const float *at)
{
  static const float up[3]={ 0,1,0 }; int i;
  for(i=0;i<3;i++){ v->eye[i]=eye[i]; v->ahead[i]=at[i]-eye[i]; }
  norm(v->ahead); cross(v->left,up,v->ahead); norm(v->left); cross(v->up,v->ahead,v->left);
}

enum { CAM_NEAR,CAM_FAR,CAM_INSIDE,CAM_BUMPER,CAMS,CAM_TV=CAMS };
static int camera(int n,int which,View *v,float dt)
{ // returns 1 if the car is seen from the inside
  const SimCar *c=sim_car(n); Racer *r=racers+n; const Parts *p=parts+n; int i;
  if(which==CAM_TV)
  {
    static int now[SEEN]; int count,best=-1; float low=1e12f,d,at[3];
    const TrackCam *t=pack_part(world_pack,TAG('T','C','A','M'),&count);
    for(i=0;i<count;i++)
    {
      float x=t[i].pos[0]-c->m[12],y=t[i].pos[1]-c->m[13],z=t[i].pos[2]-c->m[14];
      d=x*x+y*y+z*z;
      if(i==now[n])d*=.6f;
      if(d<low){ low=d; best=i; }
    }
    if(best>=0&&low<200*200)
    {
      now[n]=best;
      for(i=0;i<3;i++)at[i]=c->m[12+i];
      look(v,t[best].pos,at);
      d=sqrtf(low); v->fov=d<8?62:480/d; if(v->fov<9)v->fov=9; if(v->fov>62)v->fov=62;
      return 0;
    }
    which=CAM_FAR;
  }
  if(which==CAM_INSIDE||which==CAM_BUMPER)
  {
    float e[3]={ p->eye[0],p->eye[1],p->eye[2] },down=p->eye_down,a[3];
    if(which==CAM_BUMPER){ e[0]=0; e[1]=.12f; e[2]=1.75f; down=.03f; }
    for(i=0;i<3;i++)
    {
      v->eye[i]=c->m[12+i]+c->m[i]*e[0]+c->m[4+i]*e[1]+c->m[8+i]*e[2];
      a[i]=c->m[8+i]*cosf(down)-c->m[4+i]*sinf(down);
      v->ahead[i]=a[i]; v->left[i]=c->m[i];
    }
    cross(v->up,v->ahead,v->left);
    v->fov=p->fov;
    return which==CAM_INSIDE?1:2;
  }
  {
    float back=which==CAM_FAR?6.4f:4.7f,high=which==CAM_FAR?1.9f:1.25f,want[3],eye[3],at[3],h,k=1-expf(-7*dt),q;
    for(i=0;i<3;i++)want[i]=c->m[8+i];
    if(fabsf(c->speed)>3)for(i=0;i<3;i++)want[i]+=c->vel[i]*(c->speed>0?.6f:-.6f)/(fabsf(c->speed)+1);
    want[1]*=.6f; norm(want);
    if(r->fresh){ memcpy(r->behind,want,sizeof want); r->fresh=0; }
    for(i=0;i<3;i++)r->behind[i]+=(want[i]-r->behind[i])*k;
    norm(r->behind);
    q=back+fabsf(c->speed)*.012f;
    for(i=0;i<3;i++){ eye[i]=c->m[12+i]-r->behind[i]*q; at[i]=c->m[12+i]+r->behind[i]*3; }
    eye[1]+=high; at[1]+=.55f;
    h=sim_height(eye[0],eye[1]+1,eye[2],0)+.45f;
    if(eye[1]<h&&h<eye[1]+3)eye[1]=h;
    look(v,eye,at);
    v->fov=54+fabsf(c->speed)*.16f;
  }
  return 0;
}

// ---------------------------------------------------- what is on the glass
static float angle_of(const Gauge *g,const SimCar *c)
{
  float t=((g->what==GAUGE_RPM?c->rpm:fabsf(c->speed))-g->from)/(g->to-g->from);
  t=t<0?0:t>1?1:t;
  return (g->angle_from+t*(g->angle_to-g->angle_from))*PI/180;
}
static void needle(const Pictures *p,const Gauge *g,float a,float x,float y,float k)
{
  float s,c;
  s=sinf(a); c=cosf(a);
  // turned round the pivot; up on the glass is less y
  gfx_flat(p,g->tex,x+(-g->px*c+g->py*s)*k,y+(g->px*s+g->py*c)*k,g->w*k*1.3f,g->h*k,a,WHITE,40);
}
static void dashboard(int n)
{ // dials and needles in the car, as the original drew them
  const Model *m=models+racers[n].kind; const SimCar *c=sim_car(n); int count,i,k,j;
  const Gauge *g=pack_part(m->pic.pack,TAG('G','A','U','G'),&count);
  for(i=0;i<count;i++,g++)
  {
    float a=g->what?-angle_of(g,c):0,s=sinf(a),o=cosf(a),ts=sinf(g->tilt),tc=cosf(g->tilt); Corner q[4];
    if(!g->inside)continue;
    for(k=0;k<4;k++)
    {
      float x=(k&2?-.5f:.5f)*g->w-g->px,y=(k&1?.5f:-.5f)*g->h-g->py,l[3],u;
      u=g->px+x*o-y*s; y=g->py+x*s+y*o; x=u;
      l[0]=g->x+x; l[1]=g->y+y*tc; l[2]=g->z+y*ts;
      for(j=0;j<3;j++)q[k].p[j]=c->m[12+j]+c->m[j]*l[0]+c->m[4+j]*l[1]+c->m[8+j]*l[2];
      q[k].u=k&2?1:0; q[k].v=k&1?0:1; q[k].color=WHITE;
    }
    gfx_quad(&m->pic,g->tex,q,1.002f+.001f*i);
  }
}
static void gauges(int n,const Window *w,float k,int inside)
{
  const Model *m=models+racers[n].kind; const SimCar *c=sim_car(n); int count,i; char s[16];
  const Gauge *g=pack_part(m->pic.pack,TAG('G','A','U','G'),&count);
  float rx=0,ry=0;
  for(i=0;inside&&i<count;i++)
    if(g[i].inside)
    { // it is in the dashboard; does the driver see it?
      const Parts *p=parts+n; float far=g[i].z-p->eye[2],down=p->eye[1]-g[i].y;
      if(far>.1f&&atan2f(down,far)-p->eye_down<p->fov*.36f*PI/180)count=0;
    }
  for(i=0;i<count;i++)
  {
    float x,y; int side,q;
    if(g[i].y>300||g[i].inside)continue;                // the name plate
    x=g[i].x+(g[i].what?g[i].px:0); y=g[i].y+(g[i].what?g[i].py:0);
    // all of them sit in the corners on the right and left, a needle where its dial is
    side=g[i].x<400;
    for(q=0;q<count;q++)
      if(g[q].what==GAUGE_STILL&&!g[q].inside&&fabsf(g[q].x-g[i].x)<g[q].w*.5f&&fabsf(g[q].y-g[i].y)<g[q].h*.5f)side=g[q].x<400;
    x=side?w->x+x*k:w->x+w->w-(800-x)*k; y=w->y+w->h-y*k;
    if(g[i].what==GAUGE_STILL)gfx_flat(&m->pic,g[i].tex,x,y,g[i].w*k,g[i].h*k,0,0xE8FFFFFF,30);
    else needle(&m->pic,g+i,angle_of(g+i,c),x,y,k);
    if(g[i].what==GAUGE_RPM){ rx=x; ry=y; }
  }
  if(!rx)
  {
    rx=w->x+60; ry=w->y+w->h-60;
    sprintf(s,"%d km/h",(int)(fabsf(c->speed)*3.6f)); gfx_text(s,w->x+w->w-20,ry,30*k+6,WHITE,1);
  }
  sprintf(s,"%c",c->gear==0?'N':c->gear==1?'R':'0'+c->gear-1);
  gfx_text(s,rx,ry+18*k,40*k,c->rpm>5800?0xFFFF5030:GOLD,0);
}

static void rank(void)
{ // who is ahead
  int i,k;
  for(i=0;i<racer_count;i++)order[i]=i;
  for(i=1;i<racer_count;i++)for(k=i;k>0;k--)
  {
    Racer *a=racers+order[k-1],*b=racers+order[k]; int swap;
    if(a->done&&b->done)swap=b->finish<a->finish; else if(a->done||b->done)swap=b->done; else swap=b->d->total>a->d->total;
    if(swap){ int t=order[k]; order[k]=order[k-1]; order[k-1]=t; }
  }
}
static int place_of(int n){ int i; for(i=0;i<racer_count;i++)if(order[i]==n)return i+1; return 1; }

static void map(float x,float y,float size)
{
  float line[2*256],k; int i;
  if(!map_points)return;
  k=size/((map_box[2]-map_box[0])>(map_box[3]-map_box[1])?map_box[2]-map_box[0]:map_box[3]-map_box[1]);
  // left is +x, so the picture is turned round
  for(i=0;i<map_points;i++){ line[2*i]=x+size-(map_line[2*i]-map_box[0])*k; line[2*i+1]=y+size-(map_line[2*i+1]-map_box[1])*k; }
  gfx_lines(line,map_points,info->closed,5,0x90000000,32);
  gfx_lines(line,map_points,info->closed,2.4f,0xD0FFFFFF,33);
  for(i=racer_count-1;i>=0;i--)
  {
    static const uint32_t c[]={ 0xFFFFD000,0xFFFF3020,0xFF4080FF,0xFF30D040,0xFFFFFFFF };
    const float *m=sim_car(i)->m;
    float px=x+size-(m[12]-map_box[0])*k,py=y+size-(m[14]-map_box[1])*k,r=racers[i].person>=0?8:6;
    gfx_box(px-r/2-1,py-r/2-1,r+2,r+2,0xFF000000,34+.1f*(SEEN-i));
    gfx_box(px-r/2,py-r/2,r,r,c[racers[i].skin],35+.1f*(SEEN-i));
  }
}

static void glass(int n,const Window *w,int cam)
{
  const SimCar *c=sim_car(n); const Racer *r=racers+n; char s[48],t[16]; float k=people>1?.62f:.8f,x=w->x+w->w-14,y=w->y+(people>1?4:12);
  int now=c->lap>=0?sim_time()-c->lap_start:0,*best=best_of(info->name);
  gauges(n,w,k,cam==CAM_INSIDE);
  if(info->closed)
  {
    if(mode!=MODE_TIME)
    {
      static const char *en[]={ "st","nd","rd","th" };
      sprintf(s,"%d%s",place_of(n),german?".":en[place_of(n)-1]); gfx_text(s,w->x+14,y,people>1?34:46,GOLD,-1);
      sprintf(s,"%s %d/%d",say("Lap","Runde"),c->lap<0?1:c->lap+1>laps?laps:c->lap+1,laps); gfx_text(s,w->x+14,y+(people>1?34:46),22,WHITE,-1);
    } else { sprintf(s,"%s %d",say("Lap","Runde"),c->lap<0?1:c->lap+1); gfx_text(s,w->x+14,y,26,WHITE,-1); }
    time_text(t,r->done&&mode!=MODE_TIME?c->last_lap:now>0?now:-1); gfx_text(now>0?t:"0:00.000",x,y,28,WHITE,1);
    y+=28;
    time_text(t,c->last_lap); sprintf(s,"%s %s",say("Last","Letzte"),t); gfx_text(s,x,y,17,GREY,1); y+=18;
    time_text(t,c->best_lap); sprintf(s,"%s %s",say("Best","Beste"),t); gfx_text(s,x,y,17,GREY,1); y+=18;
    if(people<2){ time_text(t,best[0]); sprintf(s,"%s %s",say("Record","Rekord"),t); gfx_text(s,x,y,17,GREY,1); }
  } else { sprintf(s,"%d km/h",(int)(fabsf(c->speed)*3.6f)); gfx_text(s,x,y,28,WHITE,1); }
  if(r->d->wrong>900&&!r->done)gfx_text(say("WRONG WAY","FALSCHE RICHTUNG"),w->x+w->w/2,w->y+w->h*.3f,34,0xFFFF4030,0);
  if(c->stalled&&race_time>go_at)gfx_text(say("Starting the engine...","Motor startet..."),w->x+w->w/2,w->y+w->h*.4f,22,WHITE,0);
  else if(saved.gears&&c->gear==0&&race_time>go_at+1200&&fabsf(c->speed)<2)gfx_text(say("A: first gear","A: erster Gang"),w->x+w->w/2,w->y+w->h*.4f,22,WHITE,0);
  if(race_time<go_at)
  {
    sprintf(s,"%d",(go_at-race_time)/1000+1);
    if(go_at-race_time<3000)gfx_text(s,w->x+w->w/2,w->y+w->h*.25f,people>1?70:100,GOLD,0);
  } else if(race_time<go_at+1200)gfx_text(say("GO!","LOS!"),w->x+w->w/2,w->y+w->h*.25f,people>1?70:100,0xFF60FF60,0);
  if(r->done&&mode!=MODE_TIME)
  {
    sprintf(s,"%s %d",say("Finished: place","Im Ziel: Platz"),place_of(n));
    gfx_text(s,w->x+w->w/2,w->y+w->h*.2f,people>1?28:40,GOLD,0);
  }
}

// ------------------------------------------------------------- driving
static void person(int n,Pad *p,int ms,SimInput *in)
{
  Racer *r=racers+n; const SimCar *c=sim_car(n);
  float v=fabsf(c->speed),want,most,step;
  memset(in,0,sizeof *in);
  in->automatic=!saved.gears;
  in->starter=c->stalled;
  // at speed the wheels need only turn a little; full lock would just make them slide
  most=1/(1+v*.055f); if(v<6)most=1;
  want=p->x*(.35f+.65f*fabsf(p->x))*most;
  // against a slide the driver may turn as far as they like
  {
    float s=c->vel[0]*c->m[0]+c->vel[2]*c->m[2];
    if(v>7&&fabsf(s)>v*.12f&&s*want<0)want*=1.8f;
  }
  step=ms*(v>10?.0045f:.006f);
  if(want>r->steer+step)r->steer+=step; else if(want<r->steer-step)r->steer-=step; else r->steer=want;
  if(r->steer>1)r->steer=1;
  if(r->steer<-1)r->steer=-1;
  in->steer=(int)(r->steer*1000);
  in->throttle=(int)(p->gas*1000); in->brakes=(int)(p->brake*1000);
  if(p->held&CONT_B)in->handbrake=1000;
  if(saved.gears)
  {
    if(p->hit&CONT_A)in->up=1;
    if(p->hit&CONT_X)in->down=1;
  } else
  {
    if(p->held&CONT_A)in->throttle=1000;
    if(p->held&CONT_X)in->brakes=1000;
    // the brake becomes reverse once the car stands
    if(r->reverse>0)
    {
      int t=in->throttle; in->throttle=in->brakes; in->brakes=t;
      in->automatic=0;
      if(c->gear!=1&&race_time%240<ms)in->down=1;
      if(c->gear!=1)in->throttle=0;
      if(in->brakes>100&&c->speed>-1){ r->reverse=0; }
    } else
    {
      if(c->gear<2&&race_time%240<ms)in->up=1;
      if(in->brakes>300&&in->throttle<100&&c->speed<.7f&&race_time>go_at)r->reverse=1;
    }
  }
  if(race_time<go_at){ in->up=in->down=0; in->brakes=1000; r->reverse=0; }
  if(c->hits!=r->hits)shake(p,1);
}

static void world_sounds(const View *v,int own)
{
  int i;
  for(i=0;i<SEEN;i++)
  {
    const SimCar *c; float dx,dy,dz,d,near_by; int pan=128,volume; Racer *r=racers+i;
    if(i>=racer_count){ sound_engine(i,0,0,0,128); sound_skid(i,0,0,128); continue; }
    c=sim_car(i);
    dx=c->m[12]-v->eye[0]; dy=c->m[13]-v->eye[1]; dz=c->m[14]-v->eye[2]; d=sqrtf(dx*dx+dy*dy+dz*dz);
    near_by=i==own?1:5/(5+d);
    if(i!=own)pan=128-(int)(110*(dx*v->left[0]+dy*v->left[1]+dz*v->left[2])/(d+3));
    volume=(int)(near_by*(c->stalled?0:95+c->rpm*.013f)*(i==own?.75f:.9f));
    sound_engine(i,r->kind,c->rpm,volume,pan);
    volume=(int)(near_by*(c->skid>1?1:c->skid)*130);
    if(fabsf(c->speed)<2)volume=0;
    sound_skid(i,r->kind,volume,pan);
    if(i==own||people>1)
    {
      if(c->shifts!=r->shifts)sound_once(SOUND_SHIFT,(int)(150*near_by),pan);
      if(c->scratches!=r->scratches)sound_once(SOUND_MISS,(int)(70*near_by),pan);
      if(c->starts!=r->starts)sound_once(SOUND_START,(int)(150*near_by),pan);
    }
    r->shifts=c->shifts; r->scratches=c->scratches; r->starts=c->starts; r->hits=c->hits;
  }
}

static void race_close(void)
{
  int i;
  replay_close();
  sound_free();
  sim_close();
  model_close(&world); free(world_pack); world_pack=0;
  for(i=0;i<2;i++){ model_close(models+i); free(car_packs[i]); car_packs[i]=0; }
}

static int race_open(void)
{
  static const float skill[]={ .72f,.82f,.9f,.97f };
  char path[64]; int i,k,n; const PathNode *way; const Entry *t=tracks+saved.track;
  loading(t->name);
  mode=saved.mode; laps=saved.laps; people=mode==MODE_TWO?2:1; seats=people; me=0;
  if(net.stage){ mode=MODE_RACE; seats=net.players; me=net.me; }
  snprintf(path,sizeof path,DISC "/%s/DATA.PAK",t->dir);
  if(!(world_pack=load(path)))return 0;
  info=pack_part(world_pack,TAG('I','N','F','O'),0);
  snprintf(path,sizeof path,DISC "/%s/DATA.TEX",t->dir);
  model_open(&world,world_pack,path,0);
  kinds=(people>1||net.stage)&&saved.car[1]!=saved.car[0]?2:1;
  if(!sim_open(world_pack,DISC))return 0;
  driver_open(world_pack);
  for(i=0;i<kinds;i++)
  {
    const Entry *c=cars+saved.car[i];
    snprintf(path,sizeof path,DISC "/data/cars/%s/DATA.PAK",c->dir);
    if(!(car_packs[i]=load(path)))return 0;
    snprintf(path,sizeof path,DISC "/data/cars/%s/DATA.TEX",c->dir);
    model_open(models+i,car_packs[i],path,1);
  }
  racer_count=seats+(mode==MODE_TIME||!driver_has_path()||!t->race?0:saved.rivals);
  if(racer_count>SEEN)racer_count=SEEN;
  if(!t->race&&mode!=MODE_TWO)mode=MODE_TIME;
  memset(racers,0,sizeof racers);
  for(i=0;i<racer_count;i++)
  {
    Racer *r=racers+i;
    r->d=drivers+i;
    r->person=i>=me&&i<me+people?i-me:-1; r->kind=i<kinds?i:0;
    if(net.stage){ r->kind=i<seats&&kinds>1?net.choice[i]:0; r->far=i<seats?i!=me:!net.host; }
     r->skin=i; r->fresh=1;
    sim_add(cars[saved.car[r->kind]].dir,car_packs[r->kind]);
    // the people start behind the computer
    sim_place(i,racer_count-1-i);
    driver_reset(r->d,i,skill[saved.level]-.02f*(i-seats));
    find_parts(i,models+r->kind);
  }
  for(i=0;i<racer_count;i++)
  { // the way so far is counted from the player on
    float d=drivers[i].at-drivers[0].at,l=driver_length();
    if(info->closed){ if(d>l*.5f)d-=l; if(d<-l*.5f)d+=l; }
    drivers[i].total=d;
  }
  rank();
  for(i=0;i<kinds;i++)
  { // the biggest picture of the body is the paint
    int big=-1; const CarPart *p; const Model *m=models+i;
    int one=0;
    while(one<racer_count-1&&racers[one].kind!=i)one++;         // a car of this kind
    n=sim_part(one,"body");
    if(n<0||racers[one].kind!=i)continue;
    p=part_of(m,n);
    for(k=p->first;k<p->first+p->count;k++)
      if((int16_t)m->batch[k].tex>=0&&m->batch[k].list==LIST_SOLID&&(big<0||m->batch[k].icount>m->batch[big].icount))big=k;
    if(big>=0&&racer_count>1)model_skins(models+i,m->pic.names[m->batch[big].tex]);
    snprintf(path,sizeof path,DISC "/data/cars/%s",cars[saved.car[i]].dir);
    sound_car(i,path,sim_number(one,"engine.sample_rpm"));
  }
  // light as in tools/racerdata/convert.py
  {
    float s=sqrtf(info->sun[0]*info->sun[0]+info->sun[2]*info->sun[2]);
    sun[0]=s>0?info->sun[0]/s*.7f:0; sun[1]=.72f; sun[2]=s>0?info->sun[2]/s*.7f:0;
  }
  way=pack_part(world_pack,TAG('P','A','T','H'),&n);
  map_points=0; map_box[0]=map_box[1]=1e9f; map_box[2]=map_box[3]=-1e9f;
  for(k=n/200+1,i=0;i<n&&map_points<256;i+=k)
  {
    float x=way[i].p[0],z=way[i].p[2];
    map_line[2*map_points]=x; map_line[2*map_points+1]=z; map_points++;
    if(x<map_box[0])map_box[0]=x;
    if(x>map_box[2])map_box[2]=x;
    if(z<map_box[1])map_box[1]=z;
    if(z>map_box[3])map_box[3]=z;
  }
  gfx_far=people>1?450:900;
  race_time=0; go_at=4000; finished=0;
  for(i=3<<20;i>=1<<18;i/=2)            // a race of 10 minutes needs 3 MB, longer ones are written down less often
  {
    void *rest=malloc(1<<20);           // the rest of the race needs some memory too
    int yes=rest&&replay_open(racer_count,i);
    free(rest);
    if(yes)break;
  }
  printf("racer: %s, %d cars, %u KB for pictures free\n",t->name,racer_count,(unsigned)pvr_mem_available()/1024);
  return 1;
}

static void race_frame(int ms,int tv,int only)          // only: this car on the whole screen, or -1
{
  static const Window windows[3]={ { 0,0,640,480 },{ 0,0,640,224 },{ 0,256,640,224 } };
  View v[2]; int inside[2],i,k,list,n=only<0?people:1,at[2]={ only<0?me:only,1 };
  float fog[3];
  for(i=0;i<n;i++)inside[i]=camera(at[i],only>=0?watching:tv?CAM_TV:saved.camera[i],v+i,ms/1000.0f);
  for(i=0;i<3;i++)fog[i]=info->fog[i];
  gfx_begin(info->sky,fog,info->fog_density);
  for(list=0;list<3;list++)
  {
    gfx_list(list);
    for(i=0;i<n;i++)
    {
      const Window *w=windows+(n>1?1+i:0);
      gfx_view(w,v+i);
      gfx_track(&world);
      if(list==LIST_CLEAR)
      {
        draw_marks(v[i].eye);
        for(k=0;k<racer_count;k++)if(k!=at[i]||inside[i]!=2)draw_shadow(k);
      }
      for(k=0;k<racer_count;k++)if(k!=at[i]||inside[i]!=2)draw_car(k,k==at[i]&&inside[i]==1,list);
      if(list==LIST_CLEAR&&inside[i]==1)dashboard(at[i]);
      if(list==LIST_CLEAR){ draw_smoke(v+i); if(!tv&&only<0&&!plain)glass(at[i],w,saved.camera[i]); }
    }
    if(list==LIST_CLEAR)
    {
      gfx_view(&whole,v);
      if(n>1)gfx_box(0,224,640,32,0xFF101418,31);
      if(info->closed&&!tv&&only<0&&!plain)map(n>1?300:640-112,n>1?206:104,n>1?60:96);
    }
  }
  if(!hush)world_sounds(v,only>=0?(watching==CAM_TV?-1:only):tv||n>1?-1:me);
}

static void name_of(int n,char *s)
{
  if(n<seats)sprintf(s,"%s %d",say("Player","Spieler"),n+1); else sprintf(s,"Computer %d",n-seats+1);
}

// ------------------------------------------------------------ once more
static void replay(void)
{
  int length=replay_length(),shown=0,stopped=0,slow=0,braking[SIM_CARS],i,kept[SEEN]; float at=0; uint64_t before=timer_ms_gettime64(); char s[64],t[16];
#ifdef RACER_TEST
  int shot=0;
#endif
  if(length<500)return;
  for(i=0;i<racer_count;i++){ kept[i]=racers[i].braking; racers[i].fresh=1; }
  watching=CAM_TV;
  replay_jump(); replay_show(0,0,braking);
  for(;;)
  {
    uint64_t now=timer_ms_gettime64(); int ms=(int)(now-before),fast,p; const Pad *a=pads; float step;
    static const char *en[]={ "Trackside","Near","Far","Driver","Bumper" };
    before=now;
    if(ms>66)ms=66;
    if(ms<1)ms=1;
    read_pads();
    if(net.stage){ net_poll(); if(net.stage==NET_LOST)break; }
    if(menu_hit(CONT_START|CONT_B))break;
    if(menu_hit(CONT_A))stopped=!stopped;
    if(menu_hit(CONT_X)){ slow=!slow; stopped=0; }
    if(menu_hit(CONT_Y)){ watching=watching==CAM_TV?0:watching+1==CAMS?CAM_TV:watching+1; racers[shown].fresh=1; }
    if(menu_hit(CONT_DPAD_UP|CONT_DPAD_DOWN)){ shown=(shown+(menu_hit(CONT_DPAD_UP)?1:racer_count-1))%racer_count; racers[shown].fresh=1; }
    fast=a->gas>.2f||a->x>.5f?1:a->brake>.2f||a->x<-.5f?-1:0;
    step=fast?fast*ms*(a->gas>.8f||a->brake>.8f?16:5):stopped?0:slow?ms*.25f:ms;
#ifdef RACER_TEST
    { // looks at it by itself
      static const int when[]={ 3000,6500,9000,11500,14000 }; static int run;
      run+=ms;
      if(shot<5&&run>when[shot])
      {
        printf("[SHOT] replay%d, %.1f of %.1f s\n",shot,at/1000,length/1000.0);
        watching=shot==0?CAM_TV:shot==1?CAM_NEAR:shot==2?CAM_INSIDE:CAM_FAR; shown=shot==1?1%racer_count:0; racers[shown].fresh=1; slow=shot==2; shot++;
      }
      if(shot==5)break;
    }
#endif
    at+=step;
    if(at>=length){ at=length; if(!fast)stopped=1; }
    if(at<0)at=0;
    if(fast)replay_jump();
    if(stopped&&!fast&&at>=length&&menu_hit(CONT_A)){ at=0; stopped=0; replay_jump(); racers[shown].fresh=1; }
    replay_show((int)at,(int)step,braking);
    for(i=0;i<racer_count;i++)racers[i].braking=braking[i];
    hush=stopped||fast||slow;
    if(hush)sound_quiet();
    race_frame(ms,0,shown);
    // the bar below
    gfx_box(0,436,640,44,0xA0000000,31);
    gfx_box(150,452,340,8,0xFF405060,32); gfx_box(150,452,340*at/length,8,GOLD,33);
    p=racers[shown].person;
    name_of(shown,s);
    gfx_text(s,14,444,20,p>=0?GOLD:WHITE,-1);
    time_text(t,at<1?1:(int)at); t[strlen(t)-2]=0; gfx_text(t,626,444,20,WHITE,1);
    gfx_text(say("REPLAY","WIEDERHOLUNG"),14,12,26,stopped||slow||fast?GREY:GOLD,-1);
    {
      static const char *de[]={ "Strecke","Nah","Weit","Fahrer","Stoßstange" }; int c=watching==CAM_TV?0:watching+1;
      gfx_text(german?de[c]:en[c],626,14,20,GREY,1);
    }
    if(stopped)gfx_text(say("A play  X slow  L/R wind  Y camera  up/down car  B back","A Start  X Zeitlupe  L/R spulen  Y Kamera  hoch/runter Auto  B zurück"),320,408,16,WHITE,0);
    gfx_end();
  }
  sound_quiet(); hush=0;
  replay_jump(); sim_refresh();
  for(i=0;i<racer_count;i++){ racers[i].braking=kept[i]; racers[i].fresh=1; racers[i].shifts=sim_car(i)->shifts; racers[i].scratches=sim_car(i)->scratches; racers[i].starts=sim_car(i)->starts; }
}

enum { PLAY,PAUSE,RESULT };
static SimInput inputs[SEEN];
static const char *net_message;
#ifdef RACER_TEST
static int test_races;
#endif
int net_now(void){ return (int)timer_ms_gettime64(); }
static void with_others(int ms)
{ // takes what the others say about their cars and tells them about ours
  int i;
  for(i=0;i<racer_count;i++)
  {
    Racer *r=racers+i; NetCar n;
    if(r->far)
    {
      net_after(i,ms,&n);
      r->braking=n.flags&1;
      if((n.flags&2)&&!r->done&&race_time>go_at){ r->done=1; r->finish=n.finish; }
    } else
    {
      memset(&n,0,sizeof n);
      n.flags=(r->braking?1:0)|(r->done?2:0); n.finish=r->finish;
      net_tell(i,race_time,inputs+i,&n);
    }
  }
  net_send(race_time);
}
static void panel(const char *title,float h)
{
  gfx_box(130,90,380,h,0xC0081020,50); gfx_box(130,90,380,44,0xE0184080,51);
  gfx_text(title,320,98,28,WHITE,0);
}
static void controls(void)
{ // which button does what; the column for the chosen gears is lit
  static const char *const row[][4]={ // English, German, automatic, by hand
    { "Accelerate","Gas","R / A","R" },{ "Brake","Bremse","L / X","L" },{ "Reverse","Rückwärts","L / X","X" },{ "Gear up / down","Gang hoch / runter","-","A / X" },
    { "Handbrake","Handbremse","B","B" },{ "Camera","Kamera","Y","Y" } };
  int i,n=sizeof row/sizeof *row; float y=138;
  gfx_box(40,50,560,376,0xE0081020,50); gfx_box(40,50,560,44,0xF0184080,51);
  gfx_text(say("Controls","Steuerung"),320,58,28,WHITE,0);
  gfx_box(saved.gears?450:310,100,130,34+n*30,0xFF205090,52);
  gfx_text(say("Automatic","Automatik"),375,106,20,saved.gears?GREY:GOLD,0); gfx_text(say("Manual","Von Hand"),515,106,20,saved.gears?GOLD:GREY,0);
  for(i=0;i<n;i++,y+=30)
  {
    gfx_text(row[i][german],60,y,22,WHITE,-1);
    gfx_text(row[i][2],375,y,22,saved.gears?GREY:GOLD,0); gfx_text(row[i][3],515,y,22,saved.gears?GOLD:GREY,0);
  }
  y+=4;
  gfx_text(say("Steer","Lenken"),60,y,22,WHITE,-1); gfx_text(say("stick or left / right","Stick oder links / rechts"),580,y,20,GOLD,1);
  gfx_text(say("Back to the track","Zurück auf die Strecke"),60,y+28,22,WHITE,-1); gfx_text(say("directional pad down","Steuerkreuz runter"),580,y+28,20,GOLD,1);
  gfx_text("Pause",60,y+56,22,WHITE,-1); gfx_text("Start",580,y+56,20,GOLD,1);
}
static int everyone(void)
{ // are all people through?
  int i;
  for(i=0;i<seats;i++)if(!racers[i].done&&!(net.stage&&net.gone[i]))return 0;
  return 1;
}
static void result(void)
{
  int i; char s[64],t[16];
  panel(say("Result","Ergebnis"),110+racer_count*32);
  for(i=0;i<racer_count;i++)
  {
    Racer *r=racers+order[i]; const SimCar *c=sim_car(order[i]); uint32_t color=r->person>=0?GOLD:WHITE;
    sprintf(s,"%d. ",i+1); name_of(order[i],s+strlen(s));
    gfx_text(s,150,148+i*32,22,color,-1);
    if(r->done)time_text(t,r->finish);
    else strcpy(t,say("on track","unterwegs"));
    gfx_text(t,400,148+i*32,22,color,1);
    time_text(t,c->best_lap); gfx_text(t,496,150+i*32,18,GREY,1);
  }
  gfx_text(net.stage&&!everyone()?say("The others are still driving. Start: leave","Die anderen fahren noch. Start: verlassen"):replay_length()?say("A: continue   Y: replay","A: weiter   Y: Wiederholung"):say("A: continue","A: weiter"),320,160+racer_count*32,20,WHITE,0);
}

#ifdef RACER_TEST
static void test_pad(int n,Pad *p,int ms)
{ // plays with the controller in place of a person
  SimInput in; float v=fabsf(sim_car(n)->speed),most=v<6?1:1/(1+v*.055f),x;
  driver_think(racers[n].d,n,racer_count,drivers,ms,&in);
  x=in.steer/1000.0f/most;
  x=x>1?1:x<-1?-1:x;
  for(p->x=x;fabsf(p->x*(.35f+.65f*fabsf(p->x)))<fabsf(x)&&fabsf(p->x)<1;)p->x*=1.05f;
  p->gas=in.throttle/1000.0f; p->brake=in.brakes/1000.0f;
  if(mode==MODE_TIME)
  { // forwards, brake, backwards and forwards again
    int t=race_time-go_at;
    p->gas=t<6000||t>16000; p->brake=t>=6000&&t<13000;
    if(t>7000&&t<16000)p->x=0;
  }
}
#endif

static int waiting(void)
{ // until every console has read its disc
  int began=timer_ms_gettime64();
  net_loaded();
  for(;;)
  {
    read_pads(); net_poll();
    if(net.stage==NET_RACE)return 1;
    if(net.stage!=NET_LOAD||menu_hit(CONT_B)||net_now()-began>70000)return 0;
    only_flat();
    gfx_flat(&art,picture(&art,"loading.tga"),320,240,640,640,0,WHITE,10);
    gfx_box(0,0,640,48,0xB0000000,11); gfx_text(say("Waiting for the others","Warte auf die anderen"),320,11,26,WHITE,0);
    gfx_end();
  }
}
static void race(void)
{
  int state=PLAY,choice=0,keys=0,left=0,since=0,asking=0; uint64_t before=timer_ms_gettime64(); int frames=0; uint64_t count_from=before,busy=0;
#ifdef RACER_TEST
  int shot=0;
#endif
  int mode_was_net=net.stage!=0;
  net_message=0;
  if(!race_open()||(net.stage&&!waiting())){ race_close(); if(net.stage)net_close(); return; }
  before=timer_ms_gettime64();
  for(;;)
  {
    uint64_t now=timer_ms_gettime64(),t0; int ms=(int)(now-before),i;
    before=now;
    if(ms>66)ms=66;
    if(ms<1)ms=1;
    read_pads();
    if(net.stage)
    {
      net_poll();
      if(net.stage==NET_LOST)break;
      if(net.stage!=NET_RACE&&state!=RESULT){ state=RESULT; since=0; asking=0; }       // the host has ended it
      for(i=0;i<seats;i++)if(net.host&&net.gone[i])racers[i].far=0;                    // the computer drives on
      if(asking)
      { // the race does not wait
        if(menu_hit(CONT_DPAD_UP|CONT_DPAD_DOWN))choice=!choice;
        if(menu_hit(CONT_A)&&choice)break;
        if(menu_hit(CONT_START|CONT_A|CONT_B))asking=0;
        memset(&pads[0].x,0,offsetof(Pad,held)-offsetof(Pad,x)); pads[0].hit=0;
      } else if(state==PLAY&&menu_hit(CONT_START)){ asking=1; choice=0; }
    }
    if(state==PLAY)
    {
      int run=(ms+left)/5*5; left=ms+left-run;
      if(net.stage)run=net_pace(run,&race_time);
      else if(menu_hit(CONT_START)||pad_lost()){ state=PAUSE; choice=0; keys=0; sound_quiet(); }
      for(i=0;i<racer_count;i++)
      {
        SimInput in; Racer *r=racers+i;
        driver_watch(r->d,i,run);
        if(r->far){ net_follow(i,race_time,run,inputs+i); sim_input(i,inputs+i); continue; }
        if(r->person<0||(r->done&&mode!=MODE_TIME))
        {
          driver_think(r->d,i,racer_count,drivers,run,&in);
          if(race_time<go_at){ in.throttle=in.up=in.down=0; in.brakes=1000; }
          if(r->done)in.throttle/=2;
        } else
        {
#ifdef RACER_TEST
          test_pad(i,pads+r->person,run);
#endif
          person(i,pads+r->person,run,&in);
          if(pads[r->person].hit&CONT_Y)
          { saved.camera[r->person]=(saved.camera[r->person]+1)%CAMS; r->fresh=1; }
          if((pads[r->person].hit&PAD_BACK)&&driver_has_path()&&race_time>go_at)
          { driver_rescue(r->d,i); r->fresh=1; r->reverse=0; }
        }
        r->braking=in.brakes>150&&(race_time>go_at)&&sim_car(i)->gear!=1;
        sim_input(i,&in); inputs[i]=in;
      }
      t0=timer_us_gettime64();
      sim_run(run);
      busy+=timer_us_gettime64()-t0;
      race_time+=run;
      if(net.stage)with_others(run);
      { int b[SEEN]; for(i=0;i<racer_count;i++)b[i]=racers[i].braking; replay_add(run,b); }
      for(i=0;i<racer_count;i++)
      {
        const SimCar *c=sim_car(i); Racer *r=racers+i; int *best=best_of(info->name);
        if(c->lap!=r->lap_before)
        {
          if(r->person>=0&&c->last_lap>0&&(!best[0]||c->last_lap<best[0]))best[0]=c->last_lap;
          r->lap_before=c->lap;
          if(!r->far&&!r->done&&c->lap>=laps&&mode!=MODE_TIME){ r->done=1; r->finish=race_time-go_at; }
        }
      }
      rank();
      if(mode!=MODE_TIME)
      {
        int all=1;
        for(i=0;i<racer_count;i++)if(racers[i].person>=0&&!racers[i].done)all=0;
        if(all&&!finished)finished=race_time;
        if(finished&&race_time>finished+4000)state=RESULT;
      }
    } else if(state==PAUSE)
    {
      if(keys){ if(menu_hit(CONT_A|CONT_B|CONT_START))keys=0; }
      else if(menu_hit(CONT_START|CONT_B))state=PLAY;
      else if(menu_hit(CONT_DPAD_UP))choice=(choice+4)%5;
      else if(menu_hit(CONT_DPAD_DOWN))choice=(choice+1)%5;
      else if(menu_hit(CONT_A))
      {
        if(choice==0)state=PLAY;
        if(choice==1){ replay(); before=timer_ms_gettime64(); }
        if(choice==2){ race_close(); if(!race_open()){ race_close(); return; } state=PLAY; left=0; }
        if(choice==3)keys=1;
        if(choice==4)break;
      }
      if(state==PLAY)before=timer_ms_gettime64();
    } else
    { // the cars go on behind the result
      int run=(ms+left)/5*5; left=ms+left-run;
      if(net.stage)run=net_pace(run,&race_time);
      since+=ms;
      for(i=0;i<racer_count;i++)
      {
        SimInput in; Racer *r=racers+i;
        driver_watch(r->d,i,run);
        if(r->far)net_follow(i,race_time,run,&in);
        else driver_think(r->d,i,racer_count,drivers,run,&in);
        sim_input(i,&in); inputs[i]=in;
      }
      sim_run(run); race_time+=run;
      if(net.stage)with_others(run);
      for(i=0;i<racer_count;i++)if(!racers[i].far&&!racers[i].done&&sim_car(i)->lap>=laps){ racers[i].done=1; racers[i].finish=race_time-go_at; }
      rank();
      if(since>800&&(menu_hit(CONT_START)||(menu_hit(CONT_A)&&(!net.stage||net.stage!=NET_RACE||everyone()))))break;
      if(since>800&&menu_hit(CONT_Y)&&(!net.stage||everyone())){ replay(); before=timer_ms_gettime64(); }
    }
    plain=state==PAUSE;
    race_frame(ms,state==RESULT&&people<2,-1);
    if(state==PAUSE)
    {
      const char *s[5]={ say("Continue","Weiter"),say("Replay","Wiederholung"),say("Restart","Neu starten"),say("Controls","Steuerung"),say("Menu","Zum Menü") };
      sound_quiet();
      if(keys)controls();
      else
      {
        panel(say("Pause","Pause"),270);
        gfx_box(150,147+choice*40,340,36,0xFF205090,52);
        for(i=0;i<5;i++)gfx_text(s[i],320,150+i*40,26,i==choice?GOLD:WHITE,0);
      }
    }
    if(state==RESULT)result();
    if(asking)
    {
      panel(say("Leave the race?","Rennen verlassen?"),150);
      gfx_box(150,147+choice*40,340,36,0xFF205090,52);
      gfx_text(say("Continue","Weiter"),320,150,26,choice?WHITE:GOLD,0); gfx_text(say("Leave","Verlassen"),320,190,26,choice?GOLD:WHITE,0);
    }
    gfx_end();
    frames++;
    if(now-count_from>=2000)
    {
      printf("racer: %.1f fps, %d corners, physics %d us per frame, t %d ms, at %.0f %.0f %.1f m/s gear %d\n",frames*1000.0/(int)(now-count_from),gfx_triangles,(int)(busy/frames),race_time,
        (double)sim_car(0)->m[12],(double)sim_car(0)->m[14],(double)sim_car(0)->speed,sim_car(0)->gear);
      frames=0; busy=0; count_from=now;
    }
#ifdef RACER_TEST
    {
      static const int at[]={ 2500,7000,12000,17000,24000,30000,80000,103000 };
      if(shot==6&&state==RESULT){ shot=7; since=0; }
      if(shot==7&&since>1500){ printf("[SHOT] result\n"); shot=8; }
      if(shot==8&&since>2500){ replay(); printf("[QUIT]\n"); break; }
      if(shot==6&&race_time>at[5]+1000)for(i=0;i<racer_count;i++)if(!racers[i].done&&i!=2){ racers[i].done=1; racers[i].finish=race_time-go_at+i*2310; }
      if(shot<6&&race_time>at[shot]){ saved.camera[0]=shot==2?CAM_INSIDE:shot==3?CAM_FAR:shot==4?CAM_BUMPER:CAM_NEAR; printf("[SHOT] race%d\n",shot++); }
      else if(race_time>RACER_TEST*1000){ if(++test_races>=RACER_TEST_RACES)printf("[QUIT]\n"); break; }
    }
#endif
  }
  sound_quiet();
  race_close();
  if(net.stage==NET_LOST||asking)net_close(); else if(net.stage)net_lobby();
  if(!net.stage)net_message=asking?0:mode_was_net?say("The connection is lost","Die Verbindung ist weg"):0;
  card_save();
}

// ---------------------------------------------------------------- menu
static void read_index(void)
{
  file_t f=fs_open(DISC "/INDEX.TXT",O_RDONLY); char *s,*line; int n;
  if(f<0)return;
  n=fs_total(f); s=calloc(1,n+1);
  fs_read(f,s,n); fs_close(f);
  for(disc_id=5381,line=s;*line;line++)disc_id=disc_id*33+(uint8_t)*line;
  for(line=strtok(s,"\r\n");line;line=strtok(0,"\r\n"))
  {
    Entry *e;
    if(strlen(line)<7)continue;
    if(line[0]=='T'&&track_count<TRACKS)e=tracks+track_count++;
    else if(line[0]=='C'&&car_count<CARS)e=cars+car_count++;
    else continue;
    memcpy(e->dir,line,3); e->dir[3]=0; e->race=line[4]=='1';
    strncpy(e->name,line+6,47);
  }
  free(s);
}

enum { M_START,M_MODE,M_TRACK,M_CAR,M_CAR2,M_LAPS,M_RIVALS,M_LEVEL,M_GEARS,M_KEYS,M_ITEMS };
static int shown(int i)
{
  const Entry *t=tracks+saved.track;
  if(i==M_CAR2)return saved.mode>=MODE_TWO&&car_count>1;
  if(i==M_LAPS)return saved.mode!=MODE_TIME&&t->race;
  if(i==M_RIVALS)return saved.mode!=MODE_TIME&&t->race;
  if(i==M_LEVEL)return saved.mode!=MODE_TIME&&t->race&&saved.rivals>0;
  return 1;
}
static int wrap(int v,int d,int n){ return n<1?0:(v+d+n)%n; }

static void menu(void)
{
  int at=0,i,keys=0,back=picture(&art,"menu_bgr.tga");
  for(;;)
  {
    int d=0,y=122,alone; char v[64]; const char *name[M_ITEMS]; Entry *t; int *best,pic;
    read_pads();
    if(keys)
    {
      if(menu_hit(CONT_A|CONT_B|CONT_START))keys=0;
      only_flat();
      gfx_flat(&art,back,320,240,640,640,0,0xFFC0C0C0,5);
      controls();
      gfx_text(say("B: back","B: zurück"),320,444,18,WHITE,0);
      gfx_end();
      continue;
    }
    if(menu_hit(CONT_DPAD_UP))do at=(at+M_ITEMS-1)%M_ITEMS; while(!shown(at));
    if(menu_hit(CONT_DPAD_DOWN))do at=(at+1)%M_ITEMS; while(!shown(at));
    if(menu_hit(CONT_DPAD_LEFT))d=-1;
    if(menu_hit(CONT_DPAD_RIGHT)||(menu_hit(CONT_A)&&at!=M_START&&at!=M_KEYS))d=1;
    if(d)switch(at)
    {
      case M_MODE: saved.mode=wrap(saved.mode,d,MODES); if(saved.mode==MODE_RACE&&!saved.rivals)saved.rivals=3; break;
      case M_TRACK: saved.track=wrap(saved.track,d,track_count); break;
      case M_CAR: saved.car[0]=wrap(saved.car[0],d,car_count); break;
      case M_CAR2: saved.car[1]=wrap(saved.car[1],d,car_count); break;
      case M_LAPS: saved.laps+=d; if(saved.laps<1)saved.laps=20; if(saved.laps>20)saved.laps=1; break;
      case M_RIVALS: saved.rivals=wrap(saved.rivals,d,SEEN-(saved.mode>=MODE_TWO)); break;
      case M_LEVEL: saved.level=wrap(saved.level,d,4); break;
      case M_GEARS: saved.gears=!saved.gears; break;
    }
    alone=saved.mode==MODE_TWO&&!pads[1].there;                       // the second car would stand there for ever
    if(menu_hit(CONT_A)&&at==M_KEYS){ keys=1; continue; }
    if(menu_hit(CONT_START)||(menu_hit(CONT_A)&&at==M_START)){ if(!alone)return; }
#ifdef RACER_TEST
    { static int n; saved.mode=RACER_TEST_MODE; saved.laps=1; if(saved.mode==MODE_NET)saved.car[1]=car_count-1; if(++n==90)printf("[SHOT] menu\n"); if(n>150)return; }
#endif
    name[M_START]=say("Drive","Fahren"); name[M_MODE]=say("Mode","Modus"); name[M_TRACK]=say("Track","Strecke");
    name[M_CAR]=saved.mode>=MODE_TWO?say("Car 1","Auto 1"):say("Car","Auto"); name[M_CAR2]=say("Car 2","Auto 2");
    name[M_LAPS]=say("Laps","Runden"); name[M_RIVALS]=say("Opponents","Gegner"); name[M_LEVEL]=say("Skill","Stärke");
    name[M_GEARS]=say("Gears","Schaltung"); name[M_KEYS]=say("Controls","Steuerung");
    t=tracks+saved.track;
    only_flat();
    gfx_flat(&art,back,320,240,640,640,0,0xFFC0C0C0,5);
    gfx_box(0,0,640,96,0xC0000000,6);
    gfx_text("RACER",34,16,64,GOLD,-1);
    gfx_text("Dreamcast",290,48,24,GREY,-1);
    gfx_box(24,110,400,306,0xA0081020,6);
    for(i=0;i<M_ITEMS;i++)
    {
      if(!shown(i))continue;
      v[0]=0;
      switch(i)
      {
        case M_MODE: strcpy(v,saved.mode==MODE_RACE?say("Race","Rennen"):saved.mode==MODE_TIME?say("Time trial","Zeitfahren"):saved.mode==MODE_TWO?say("Two players","Zwei Spieler"):say("Network","Netzwerk")); break;
        case M_TRACK: snprintf(v,sizeof v,"%.22s",t->name); break;
        case M_CAR: snprintf(v,sizeof v,"%.22s",cars[saved.car[0]].name); break;
        case M_CAR2: snprintf(v,sizeof v,"%.22s",cars[saved.car[1]].name); break;
        case M_LAPS: sprintf(v,"%d",saved.laps); break;
        case M_RIVALS: sprintf(v,"%d",saved.rivals); break;
        case M_LEVEL: { static const char *en[]={ "Easy","Medium","Hard","Expert" },*de[]={ "Leicht","Mittel","Schwer","Profi" }; strcpy(v,german?de[saved.level]:en[saved.level]); } break;
        case M_GEARS: strcpy(v,saved.gears?say("Manual","Von Hand"):say("Automatic","Automatik")); break;
      }
      if(i==at)gfx_box(30,y-2,388,30,0xC0205090,7);
      gfx_text(name[i],44,y,24,i==at?GOLD:WHITE,-1);
      if(v[0])gfx_text(v,406,y+1,22,i==at?GOLD:GREY,1);
      y+=i==M_START?38:28;
    }
    pic=picture(&art,t->dir);
    if(pic>=0){ gfx_box(442,114,180,180,0xFF000000,7); gfx_flat(&art,pic,532,204,172,172,0,WHITE,8); }
    best=best_of(t->name);
    time_text(v,best[0]);
    gfx_text(say("Lap record","Rundenrekord"),532,306,20,GREY,0); gfx_text(v,532,328,28,WHITE,0);
    if(alone)gfx_text(say("Two players need a second controller","Zwei Spieler brauchen einen zweiten Controller"),320,420,20,0xFFFF6040,0);
    else gfx_text(say("up/down: choose   left/right: change   A: OK   Start: drive","hoch/runter: wählen   links/rechts: ändern   A: OK   Start: fahren"),320,422,17,WHITE,0);
    gfx_text("Dreamcast Port by Pascal Papara",320,444,18,GOLD,0);
    gfx_end();
  }
}

// ------------------------------------------------------------- network
static int menu_back;
static void screen(const char *title)
{
  only_flat();
  gfx_flat(&art,menu_back,320,240,640,640,0,0xFFC0C0C0,5);
  gfx_box(0,0,640,96,0xC0000000,6);
  gfx_text("RACER",34,16,64,GOLD,-1); gfx_text(title,290,48,24,GREY,-1);
  gfx_box(24,116,592,310,0xA0081020,6);
}
static void ip_text(char *s,const uint8_t *ip){ sprintf(s,"%d.%d.%d.%d",ip[0],ip[1],ip[2],ip[3]); }
static void message(const char *a,const char *b)
{
  for(;;)
  {
    read_pads();
    if(menu_hit(CONT_A|CONT_B|CONT_START))return;
    screen(say("Network","Netzwerk"));
    gfx_text(a,320,210,28,WHITE,0); if(b)gfx_text(b,320,254,20,GREY,0);
    gfx_text("A",320,390,24,GOLD,0);
    gfx_end();
#ifdef RACER_TEST
    printf("racer: %s\n",a); return;
#endif
  }
}
static int connect_line(void)
{
  int began=net_now(),s;
  line_open();
  while((s=line_state())==LINE_BUSY)
  {
    char t[8]; int n=(net_now()-began)/500%4;
    read_pads();
    memcpy(t,"...",4); t[n]=0;
    screen(say("Network","Netzwerk"));
    gfx_text(line_modem()?say("Dialling","Wähle"):say("Looking for the network","Suche das Netzwerk"),320,220,28,WHITE,0);
    gfx_text(t,320,256,28,WHITE,0);
    gfx_text(say("This can take a minute","Das kann eine Minute dauern"),320,330,20,GREY,0);
    gfx_end();
  }
  if(s==LINE_NOTHING)message(say("No adapter and no modem found","Kein Adapter und kein Modem gefunden"),say("A broadband adapter, LAN adapter or modem is needed","Nötig ist ein Breitband-, LAN-Adapter oder Modem"));
  if(s==LINE_FAILED)message(say("No connection","Keine Verbindung"),say("The modem reached nobody","Das Modem hat niemanden erreicht"));
  return s==LINE_UP;
}
static int ask_ip(void)
{ // twelve digits
  int d[12],at=0,i; uint8_t ip[4];
  for(i=0;i<12;i++)d[i]=saved.host[i/3]/(i%3==0?100:i%3==1?10:1)%10;
  for(;;)
  {
    int bad=0;
    read_pads();
#ifdef RACER_TEST_GERMAN
    { static int n; if(++n==60)printf("[SHOT] address\n"); if(n>120)return 1; }
#endif
    if(menu_hit(CONT_B))return 0;
    if(menu_hit(CONT_DPAD_LEFT))at=(at+11)%12;
    if(menu_hit(CONT_DPAD_RIGHT))at=(at+1)%12;
    if(menu_hit(CONT_DPAD_UP))d[at]=(d[at]+1)%10;
    if(menu_hit(CONT_DPAD_DOWN))d[at]=(d[at]+9)%10;
    for(i=0;i<4;i++){ int v=d[i*3]*100+d[i*3+1]*10+d[i*3+2]; if(v>255)bad=1; ip[i]=v; }
    if(!ip[0])bad=1;
    if(menu_hit(CONT_A|CONT_START)&&!bad){ memcpy(saved.host,ip,4); return 1; }
    screen(say("Address of the host","Adresse des Gastgebers"));
    for(i=0;i<12;i++)
    {
      char s[2]={ '0'+d[i],0 }; float x=110+i*32+i/3*18;
      if(i==at)gfx_box(x-15,204,30,48,0xC0205090,7);
      gfx_text(s,x,208,38,i==at?GOLD:WHITE,0);
      if(i%3==2&&i<11)gfx_text(".",x+25,208,38,WHITE,0);
    }
    gfx_text(bad?say("No such address   B: back","So eine Adresse gibt es nicht   B: zurück"):say("A: search   B: back","A: suchen   B: zurück"),320,330,22,bad?GREY:WHITE,0);
    gfx_text(say("The host sees the own address in the lobby.","Der Gastgeber sieht seine Adresse vor dem Rennen."),320,374,18,GREY,0);
    gfx_text(say("Over the internet: the public one, with UDP port 24305 open.","Übers Internet: die öffentliche, mit offenem UDP-Port 24305."),320,398,18,GREY,0);
    gfx_end();
  }
}
static void race_of(NetRace *r)
{
  r->track=saved.track; r->laps=saved.laps; r->rivals=saved.rivals; r->level=saved.level; r->car[0]=saved.car[0]; r->car[1]=saved.car[1];
}
static void lobby(void)
{ // until the race starts, again and again
  int note=0;
#ifdef RACER_TEST
  int shot=0,began=net_now();
#endif
  for(;;)
  {
    int i,ready=1,y; char s[96],t[32]; uint8_t ip[4]; NetRace *r=&net.race;
    read_pads(); net_poll();
    if(net.stage==NET_LOST||!net.stage){ net_close(); message(say("The connection is lost","Die Verbindung ist weg"),0); return; }
    for(i=0;i<net.players;i++)if(net.away[i]&&i!=net.me)ready=0;
    if(menu_hit(CONT_B)){ net_close(); return; }
    if(menu_hit(CONT_DPAD_LEFT|CONT_DPAD_RIGHT)&&r->car[0]!=r->car[1])net_choose(!net.choice[net.me]);
    if(net.host&&menu_hit(CONT_A|CONT_START))note=net_start()?0:net_now();
#ifdef RACER_TEST
    if(net.host&&net.players>=RACER_TEST_CONSOLES&&net_now()-began>4000&&ready)net_start();
    if(!net.host&&!shot)net_choose(1);
#ifdef RACER_TEST_HOST
    { // opens the way through the network of the emulator
      static int last; static const uint8_t ip[4]={ RACER_TEST_IP }; struct sockaddr_in to;
      if(net_now()-last>500)
      {
        last=net_now(); memset(&to,0,sizeof to); to.sin_family=AF_INET; to.sin_port=htons(NET_PORT); memcpy(&to.sin_addr.s_addr,ip,4);
        sendto(net_socket(),"knock",5,0,(struct sockaddr *)&to,sizeof to);
      }
    }
#endif
#ifdef RACER_TEST_GERMAN
    if(net_now()-began>5000){ printf("[QUIT]\n"); net_close(); return; }
    if(!shot&&net_now()-began>1500){ shot=1; printf("[SHOT] lobby\n"); }
#endif
    if(!shot&&net.players>1&&net_now()-began>2500){ shot=1; printf("[SHOT] lobby\n"); }
#endif
    if(net.stage==NET_LOAD)
    {
      saved.track=r->track; saved.laps=r->laps; saved.rivals=r->rivals; saved.level=r->level; saved.car[0]=r->car[0]; saved.car[1]=r->car[1];
      race();
#ifdef RACER_TEST
      if(test_races>=RACER_TEST_RACES){ net_close(); return; }
      began=net_now(); shot=0;
#endif
      if(!net.stage){ if(net_message)message(net_message,0); return; }
      continue;
    }
    screen(net.host?say("You are the host","Du bist Gastgeber"):say("Lobby","Vor dem Rennen"));
    snprintf(s,sizeof s,"%.30s",tracks[r->track].name); gfx_text(s,44,128,28,GOLD,-1);
    i=r->rivals; if(net.players+i>SEEN)i=SEEN-net.players;
    sprintf(s,r->laps==1?say("%d lap, %d computer cars","%d Runde, %d Computergegner"):say("%d laps, %d computer cars","%d Runden, %d Computergegner"),r->laps,i); gfx_text(s,44,162,20,WHITE,-1);
    i=picture(&art,tracks[r->track].dir);
    if(i>=0){ gfx_box(470,126,136,136,0xFF000000,7); gfx_flat(&art,i,538,194,130,130,0,WHITE,8); }
    if(!net.players)gfx_text(say("Joining...","Melde mich an..."),44,206,24,WHITE,-1);
    for(i=0,y=202;i<net.players;i++,y+=34)
    {
      if(i==net.me)gfx_box(34,y-3,426,32,0xC0205090,7);
      sprintf(s,"%s %d%s",say("Player","Spieler"),i+1,i?"":say(" (host)"," (Gastgeber)")); gfx_text(s,44,y,22,i==net.me?GOLD:WHITE,-1);
      snprintf(s,sizeof s,"%.18s",net.away[i]&&i!=net.me?say("still in the race","noch im Rennen"):cars[r->car[net.choice[i]]].name); gfx_text(s,452,y+1,20,GREY,1);
    }
    if(net.host)
    {
      line_ip(ip); ip_text(t,ip); sprintf(s,"%s %s",say("Your address:","Deine Adresse:"),t); gfx_text(s,44,352,20,WHITE,-1);
      gfx_text(net.players<2?say("Waiting for players","Warte auf Mitspieler"):!ready?say("Not everyone is back yet","Noch sind nicht alle zurück"):say("A: start the race","A: Rennen starten"),320,388,24,note&&net_now()-note<1500?0xFFFF6040:GOLD,0);
    } else
    {
      if(net.delay){ sprintf(s,"%s %d ms",say("Way there and back:","Hin und zurück:"),net.delay); gfx_text(s,44,352,20,WHITE,-1); }
      gfx_text(say("The host starts the race","Der Gastgeber startet das Rennen"),320,388,24,GOLD,0);
    }
    gfx_text(r->car[0]!=r->car[1]?say("left/right: car   B: leave","links/rechts: Auto   B: verlassen"):say("B: leave","B: verlassen"),320,444,18,WHITE,0);
    gfx_end();
  }
}
static void together(void)
{
  int at=0,wanted=0; NetRace r;
  menu_back=picture(&art,"menu_bgr.tga");
  if(!connect_line())return;
  race_of(&r);
  for(;;)
  {
    int i,n,y; char s[96],t[32];
    if(!net.stage&&!net_open(0,0,disc_id,track_count,car_count,line_modem())){ message(say("The network does not work","Das Netzwerk geht nicht"),0); break; }
    net_look(wanted?saved.host:0);
    read_pads(); net_poll();
    n=net.host_count+2;
    if(at>=n)at=n-1;
    if(menu_hit(CONT_B))break;
    if(menu_hit(CONT_DPAD_UP))at=(at+n-1)%n;
    if(menu_hit(CONT_DPAD_DOWN))at=(at+1)%n;
#ifdef RACER_TEST_GERMAN
    { static int n; if(++n==1){ ask_ip(); wanted=1; } if(n==60)printf("[SHOT] list\n"); if(n==120){ at=0; pads[0].hit=CONT_A; } if(n>120)break; }
#elif defined RACER_TEST
    { static int once; if(once)break;
#ifdef RACER_TEST_HOST
      once=1; at=0; pads[0].hit=CONT_A;
#else
      { static const uint8_t ip[4]={ RACER_TEST_IP }; memcpy(saved.host,ip,4); wanted=1; if(net.host_count&&!net.hosts[0].busy&&!net.hosts[0].other){ once=1; at=2; pads[0].hit=CONT_A; } }
#endif
    }
#endif
    if(menu_hit(CONT_A|CONT_START))
    {
      if(at==0)
      {
        if(!tracks[saved.track].race)message(say("This track is only for one car","Diese Strecke ist nur für ein Auto"),say("Choose another one in the menu","Wähle im Menü eine andere"));
        else if(!net_open(1,&r,disc_id,track_count,car_count,line_modem()))message(say("The network does not work","Das Netzwerk geht nicht"),0);
        else lobby();
      } else if(at==1){ if(ask_ip())wanted=1; }
      else
      {
        const NetHost *h=net.hosts+at-2;
        if(h->other)message(say("The host has another disc","Der Gastgeber hat eine andere Disc"),say("Both need the same cars and tracks","Beide brauchen dieselben Autos und Strecken"));
        else if(!h->busy){ net_join(at-2); lobby(); }
      }
      if(net.stage&&net.stage!=NET_SEARCH)net_close();
      continue;
    }
    screen(say("Network","Netzwerk"));
    for(i=0,y=134;i<n;i++,y+=i==2?48:36)
    {
      if(i==at)gfx_box(34,y-3,572,34,0xC0205090,7);
      if(i==0)gfx_text(say("Invite to a race","Zum Rennen einladen"),44,y,24,i==at?GOLD:WHITE,-1);
      else if(i==1)gfx_text(say("Enter an address","Adresse eingeben"),44,y,24,i==at?GOLD:WHITE,-1);
      else
      {
        const NetHost *h=net.hosts+i-2;
        snprintf(s,sizeof s,"%.20s",h->other?say("another disc","andere Disc"):tracks[h->race.track].name); gfx_text(s,44,y,22,i==at?GOLD:WHITE,-1);
        ip_text(t,h->ip); snprintf(s,sizeof s,"%s  %d/%d",h->busy&&h->players<NET_CARS?say("driving","fährt"):t,h->players,NET_CARS); gfx_text(s,596,y+1,20,GREY,1);
      }
    }
    if(!net.host_count)gfx_text(say("Looking for hosts...","Suche Gastgeber..."),44,232,22,GREY,-1);
    if(wanted){ ip_text(t,saved.host); sprintf(s,"%s %s",say("also at","auch bei"),t); gfx_text(s,596,232+net.host_count*36,18,GREY,1); }
    gfx_text(say("A: choose   B: back","A: wählen   B: zurück"),320,444,18,WHITE,0);
    gfx_end();
  }
  net_close(); line_close();
}

static void failed(const char *what)
{ // nothing to draw with, so the letters of the console
  for(;;)
  {
    bfont_draw_str(vram_s+640*200+40,640,1,what);
    thd_sleep(100);
  }
}

int main(int argc,char **argv)
{
  flashrom_syscfg_t cfg;
  (void)argc; (void)argv;
  vid_set_mode(vid_check_cable()==CT_VGA?DM_640x480_VGA:DM_640x480_NTSC_IL,PM_RGB565);
  if(!flashrom_get_syscfg(&cfg))german=cfg.language==FLASHROM_LANG_GERMAN;
#ifdef RACER_TEST_GERMAN
  german=1;
#endif
  common=load(DISC "/COMMON.PAK");
  read_index();
  if(!common||!track_count||!car_count)failed("Racer: no data on this disc");
  gfx_init();
  pictures_open(&art,common,DISC "/COMMON.TEX");
  gfx_font(&art);
  loading("...");
  sound_init(DISC);
  saved.laps=3; saved.rivals=3; saved.level=1;
  card_load();
  saved.track=wrap(saved.track,0,track_count); saved.car[0]=wrap(saved.car[0],0,car_count); saved.car[1]=wrap(saved.car[1],0,car_count);
  for(;;)
  {
    menu();
    if(saved.mode==MODE_NET)
    {
      Saved mine=saved;
      together();
      saved.track=mine.track; saved.laps=mine.laps; saved.rivals=mine.rivals; saved.level=mine.level; memcpy(saved.car,mine.car,sizeof mine.car);
      card_save();
    } else race();
#ifdef RACER_TEST
    break;
#endif
  }
  return 0;
}
