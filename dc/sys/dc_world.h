#ifndef DC_WORLD_H
#define DC_WORLD_H

// Factor of all depth values (1 / distance) of the world. Emulators round
// them to steps that are too large for small numbers.
#define DC_WORLD_DEPTH 64.0f

// Bytes for the triangles of a frame, there are two of these buffers.
#define DC_VERTEX_MEMORY ( 712 * 1024 )

// Before the geometry of static models moves to video memory.
void DC_WorldInit();
// A map runs and there is something to draw.
bool DC_WorldActive();
// Draws one frame of the running map. The PVR must be initialized.
// overlay: draws opaque 2D shapes in front of the world, NULL: nothing
void DC_WorldFrame( void (*overlay)() );
void DC_SplitStatus();		// dc_menu.cpp: health and ammunition of both players
// Frees all video memory of the world. No frame may be in flight.
void DC_WorldRelease();
// Video memory for the CPU (through its cache), textures make room for it.
// NULL: not enough
void *DC_WorldAlloc( int size );
void DC_WorldFree( void *mem );
#ifdef DC_TDM
// Pictures of the menu, within the translucent list, each on top of the one
// before. The name is that of the image, color is argb.
void DC_PicturesBegin();
void DC_Picture( const char *image, float x, float y, float w, float h, float s1, float t1, float s2, float t2, unsigned color );
#endif

#endif
