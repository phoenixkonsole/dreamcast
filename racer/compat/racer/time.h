// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <racer/types.h>

class RTime
{
  rfloat span;
  int spanMS,simTime;
 public:
  RTime() : span(.005f),spanMS(5),simTime(0) {}
  rfloat GetSpan(){ return span; }
  int GetSpanMS(){ return spanMS; }
  int GetSimTime(){ return simTime; }
  void SetSpan(int ms){ spanMS=ms; span=ms/1000.0f; }
  void AddSimTime(int ms){ simTime+=ms; }
};
