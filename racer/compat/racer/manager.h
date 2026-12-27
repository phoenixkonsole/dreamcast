// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <ode/ode.h>
#include <racer/audio.h>
#include <racer/camera.h>
#include <racer/env.h>
#include <racer/network.h>
#include <racer/time.h>
#include <racer/track.h>
#include <qlib/info.h>

struct RProfile
{
  enum { PROF_CD_CARTRACK,PROF_PHYSICS };
  int GetPart(){ return 0; }
  void SwitchTo(int){}
  void AddCount(int){}
};
struct RControl { int value; };
struct RControls
{
  enum { T_CLUTCH,T_HANDBRAKE,T_SHIFTUP,T_SHIFTDOWN,T_STARTER,T_COUNT };
  RControl *control[T_COUNT];
};
struct RReplay
{
  void RecSetCar(int){}
  void RecCar(RCar *){}
  void RecSkidStart(int){}
  void RecSkidPoint(int,DVector3 *){}
  void RecSkidStop(int){}
  void RecSmoke(DVector3 *,DVector3 *,float){}
};
struct RSkidMarkManager
{
  int StartStrip();
  int AddPoint(int strip,DVector3 *v);
  void EndStrip(int strip);
};
struct DParticleGroup
{
  void Spawn(DVector3 *pos,DVector3 *vel,int life);
};
struct RScene
{
  enum { CAM_MODE_CAR };
  enum { MAX_CAR=8 };
  REnvironment *env;
  int curTimeLine[MAX_CAR];
  RCamera *GetCamCar(){ return 0; }
  int GetCamMode(){ return 1; }
  void TimeLineCrossed(RCar *car);
};

class RManager
{
 public:
  enum Flags { ASSIST_AUTOCLUTCH=0x40,ASSIST_AUTOSHIFT=0x80 };
  enum DevFlags
  {
    NO_SUSPENSION=0x1,NO_GRAVITY_BODY=2,SHOW_TIRE_FORCES=4,
    APPLY_FRICTION_CIRCLE=8,WHEEL_LOCK_ADJUST=0x40,USE_SLIP2FC=0x80,
    SHOW_CAR_BBOX=0x2000,USE_SUSP_AS_LOAD=0x10000,NO_LATERAL_FORCES=0x20000,
    NO_AABB_TREE=0x40000
  };
  enum FrictionCircleMethod { FC_GENTA,FC_VECTOR,FC_VOID,FC_SLIPVECTOR };

  RScene *scene;
  RControls *controls;
  RAudio *audio;
  RTime *time;
  RProfile *profile;
  RReplay *replay;
  RNetwork *network;
  RTrack *track,*trackVRML;
  RSkidMarkManager *smm;
  DParticleGroup *pgSmoke;
  dWorldID odeWorld;
  dSpaceID odeSpace;
  dJointGroupID odeJointGroup;
  QInfo *infoDebug,*infoMain;
  int flags,devFlags,frictionCircleMethod,timePerNetworkUpdate;
  rfloat lowSpeed,dampSRreversal,maxForce,maxTorque;

  QInfo *GetMainInfo(){ return infoMain; }
  RTrack *GetTrack(){ return track; }
  RTrack *GetTrackVRML(){ return trackVRML; }
  bool IsEnabled(int mask){ return (flags&mask)!=0; }
  bool IsDevEnabled(int mask){ return (devFlags&mask)!=0; }
};
extern RManager *__rmgr;
#define RMGR (__rmgr)
#define RR_TIMESTEP (RMGR->time->GetSpan())
