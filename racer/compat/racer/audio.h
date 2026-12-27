// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <qlib/types.h>

// A sound the car makes. The sound code of the port looks at these numbers.
struct RSample
{
  int plays;
  RSample() : plays(0) {}
  void Play(){ plays++; }
  void Loop(bool){}
  void Set3DAttributes(float *,float *){}
};
class RAudioProducer
{
  RSample smp;
 public:
  int speedSample,speedCurrent,vol;
  RAudioProducer() : speedSample(0),speedCurrent(0),vol(0) {}
  RSample *GetSample(){ return &smp; }
  void SetSampleSpeed(int n){ speedSample=n; }
  void SetCurrentSpeed(int n){ speedCurrent=n; }
  void SetVolume(int n){ vol=n; }
  bool LoadSample(cstring){ return true; }
};
struct RAudio
{
  void AddProducer(RAudioProducer *){}
  void RemoveProducer(RAudioProducer *){}
};
