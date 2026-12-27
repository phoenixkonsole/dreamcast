// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <d3/geode.h>
class QInfo;
class RCar;

class RModel
{
  DGeode *geode;
  RCar *car;
 public:
  RModel(RCar *car);
  ~RModel();
  DGeode *GetGeode(){ return geode; }
  bool IsLoaded(){ return geode!=0; }
  bool Load(QInfo *info,cstring path,cstring modelTag=0);
  void Paint(){}
};
