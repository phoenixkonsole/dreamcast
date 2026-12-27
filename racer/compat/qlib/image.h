// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <qlib/types.h>
class QImage
{ // the shadow is drawn by the port
 public:
  QImage(cstring){}
  bool IsRead(){ return FALSE; }
};
