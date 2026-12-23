/*
Doom 3 Dreamcast port - entry point of the host analysis build

	make -C dc analysis		build/analysis/doom3-analysis

The same engine sources with the same Dreamcast settings, compiled as a
32-bit Linux program (4-byte pointers as on the SH-4). It is not a test
target - tests run in Flycast - but a way to look inside memory use with
valgrind/massif, which KallistiOS cannot offer:

	valgrind --tool=massif build/analysis/doom3-analysis \
		+set fs_basepath /path/with/demo +set fs_game demo +map game/demo_mars_city1 +quit

The PowerVR front end (dc_menu, dc_gui, dc_area) is not part of it.
*/

#include <stdio.h>
#include <stdlib.h>

extern int DC_EngineMain( int argc, char **argv );

extern void DC_SegmentTest( void );	// game/Segments_dc.cpp
extern void DC_ViewLog( int seconds );	// game/Player.cpp

void DC_MenuFrame() {
	if ( getenv( "DC_SEGTEST" ) ) {
		DC_SegmentTest();
	}
	static const char *seconds = getenv( "DC_VIEWLOG" );
	if ( seconds ) {
		DC_ViewLog( atoi( seconds ) );
	}
}

void DC_BenchBegin() {
}

void DC_BenchEnd() {
}

// DC_MOVEGEOMETRY=1: drop the geometry of static models after the map load,
// as the renderer on the Dreamcast does (it moves it to video memory)
struct srfTriangles_s;
extern void *( *dc_videoStore )( const srfTriangles_s *tri );
extern void ( *dc_videoFree )( void *video );

static void *StoreNothing( const srfTriangles_s * ) {
	return malloc( 4 );
}

// swap memory for the scripts, outside of the heap like on the Dreamcast
#include <string.h>
#include "../../engine/neo/game/script/PagedStatements.h"
extern const dcSwap_t *dc_scriptSwap;
static char swapMem[1 << 20];
static bool SwapOpen( int bytes ) { return bytes <= (int)sizeof( swapMem ); }
static void SwapWrite( int offset, const void *from, int bytes ) { memcpy( swapMem + offset, from, bytes ); }
static void SwapRead( void *to, int offset, int bytes ) { memcpy( to, swapMem + offset, bytes ); }
static const dcSwap_t hostSwap = { SwapOpen, SwapWrite, SwapRead };

int main( int argc, char **argv ) {
	dc_scriptSwap = &hostSwap;
	if ( getenv( "DC_MOVEGEOMETRY" ) ) {
		dc_videoStore = StoreNothing;
		dc_videoFree = free;
	}
	return DC_EngineMain( argc, argv );
}
