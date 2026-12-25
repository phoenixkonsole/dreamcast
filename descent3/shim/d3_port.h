// Included before every engine file. Table sizes for a console with 16 MB:
// what level 1 of the demo needs, plus room for what appears during play.
#pragma once
#define LIMIT_DYNAMIC_LIGHTMAP_MEMORY 260000
#define LIMIT_MAX_BITMAPS 1500
#define LIMIT_MAX_CELLS_TO_RENDER 4096
#define LIMIT_MAX_CHANGED_OBJECTS 1 // network games
#define LIMIT_MAX_DYNAMIC_CELLS 400
#define LIMIT_MAX_DYNAMIC_FACES 800
#define LIMIT_MAX_DYNAMIC_LIGHTMAPS 200
#define LIMIT_MAX_GAMEFILES 350
#define LIMIT_MAX_LIGHTMAPS 400
#define LIMIT_MAX_LIGHTMAP_INFOS 17000
#define LIMIT_MAX_MEGACELLS 8
#define LIMIT_MAX_NETWORK_GAMES 2
#define LIMIT_MAX_OBJECTS 560
#define LIMIT_MAX_OBJECT_IDS 600
#define LIMIT_MAX_POLY_MODELS 300
#define LIMIT_MAX_POSTRENDERS 1000
#define LIMIT_MAX_PROC_ELEMENTS 1500
#define LIMIT_MAX_SCORCHES 150
#define LIMIT_MAX_ROOMS 200
#define LIMIT_MAX_ROOM_POINTS 9000
#define LIMIT_MAX_SHIPS 4
#define LIMIT_MAX_SOUNDS 320
#define LIMIT_MAX_SOUND_FILES 320
#define LIMIT_MAX_SOUND_OBJECTS 256
#define LIMIT_MAX_SPECIAL_FACES 16
#define LIMIT_MAX_STATE_ELEMENTS 4000
#define LIMIT_MAX_TEXTURES 900
#define LIMIT_MAX_TRACKLOCKS 8
#define LIMIT_MAX_VCLIPS 60
#define LIMIT_MAX_VERTS_PER_ROOM 2500
#define LIMIT_MAX_VIS_EFFECTS 400
#define LIMIT_MAX_WEAPONS 100
#define NO_SPECULAR_FACES 1 // no highlights on walls

#ifdef __DREAMCAST__
#include <cstdarg>
#include <cstdio>
// libstdc++ of the toolchain is configured without the C99 functions.
namespace std {
using ::snprintf;
using ::vsnprintf;
}
#endif
