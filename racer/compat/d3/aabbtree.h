// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <d3/aabb.h>
#include <d3/geode.h>

// The port keeps the track in a grid instead of a tree (world.cpp)
struct DAABBPolyInfo
{
  float *v[3];
};
typedef bool (*ABtreeCallback)(DAABBPolyInfo *plist);

class DAABBNode
{
 public:
  DAABBNode *FindEnclosingNode(DAABB *){ return this; }
};
class DAABBTree
{
  DAABBNode root;
 public:
  DAABBNode *GetRoot(){ return &root; }
  void Query(DAABB *ab,ABtreeCallback cb);
};
