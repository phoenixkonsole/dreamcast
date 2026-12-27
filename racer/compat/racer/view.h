// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <qlib/info.h>
class RCar;

struct RView { void Paint3D(){} };
class RViews
{
 public:
  RViews(RCar *){}
  void Load(QInfo *){}
  RView *GetView(int){ return 0; }
};
