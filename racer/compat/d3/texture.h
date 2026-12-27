// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <d3/types.h>
#include <qlib/image.h>

class DTexture
{
 public:
  enum { MODULATE=0 };
  void Select(){}
};
class QImage;
class DBitMapTexture : public DTexture
{
 public:
  DBitMapTexture(QImage *){}
};
