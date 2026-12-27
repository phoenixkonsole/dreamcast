// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#include <racer/types.h>
#include <d3/aabbtree.h>
class RTimeLine;

struct RSurfaceType
{
  enum { ROAD,GRASS,GRAVEL,STONE,WATER,KERB,ICE,SNOW,MUD,SAND };
  char baseType,subType;
  rfloat frictionFactor,rollingResistanceFactor;
};

struct RSurfaceInfo
{
  DAABBNode *startNode;
  rfloat x,y,z;
  rfloat surfaceDistance;
  DMaterial *material;
  RSurfaceType *surfaceType;    // 0 on the road
  int lastTri;                  // The triangle that was hit last
  RSurfaceInfo() : startNode(0),x(0),y(0),z(0),surfaceDistance(0),
    material(0),surfaceType(0),lastTri(-1) {}
};

class RTrack
{
  DAABBTree tree;
 public:
  RTimeLine **timeLine;
  RCarPos gridPos[8];
  int gridPosCount;
  void GetSurfaceInfo(DVector3 *pos,DVector3 *dir,RSurfaceInfo *si);
  DAABBTree *GetTrackTree(){ return &tree; }
  int GetGridPosCount(){ return gridPosCount; }
  RCarPos *GetGridPos(int n){ return &gridPos[n]; }
  int GetPitPosCount(){ return 0; }
  RCarPos *GetPitPos(int){ return 0; }
};
