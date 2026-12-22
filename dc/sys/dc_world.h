#ifndef DC_WORLD_H
#define DC_WORLD_H

// Before the geometry of static models moves to video memory.
void DC_WorldInit();
// A map runs and there is something to draw.
bool DC_WorldActive();
// Draws one frame of the running map. The PVR must be initialized.
void DC_WorldFrame();
// Frees all video memory of the world. No frame may be in flight.
void DC_WorldRelease();

#endif
