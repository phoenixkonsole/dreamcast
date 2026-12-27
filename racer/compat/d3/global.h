// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <d3/texture.h>

struct DGlobal
{
  struct { int envMode; void Reset(){} } prefs;
};
extern DGlobal dglobal;
