// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <qlib/info.h>
#include <racer/types.h>
class RCar;

class RCamera
{
 public:
  enum { INCAR=0x40,NOCAR=0x80 };
  int flags;
  RCamera(RCar *) : flags(0) {}
  void SetIndex(int){}
  void Load(QInfo *){}
};
