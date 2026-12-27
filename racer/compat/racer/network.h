// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

class RCar;

struct RMessage { void OutCarState(RCar *,int){} };
class RNetwork
{
  RMessage msg;
 public:
  enum { MAX_CLIENT=1 };
  RMessage *GetGlobalMessage(){ return &msg; }
};
