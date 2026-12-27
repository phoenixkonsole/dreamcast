// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <d3/bbox.h>
#include <d3/material.h>

// Only the size of a model matters to the physics; the converter writes it down
class DGeode
{
 public:
  DBox box;
  void GetBoundingBox(DBox *b){ b->min=box.min; b->max=box.max; }
};
