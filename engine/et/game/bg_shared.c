/* Dreamcast port: what the game loads and the client only looks up, once for both of them. Part of the main program.
GPL-3.0-or-later, like the engine. */
#include "q_shared.h"
#include "bg_public.h"
int rtNumSplinePaths;
splinePath_t rtSplinePaths[MAX_SPLINE_PATHS];
int rtNumPathCorners;
pathCorner_t rtPathCorners[MAX_PATH_CORNERS];
char rtBigText[65536];          // to read a file of text
tracemap_t rtTracemap;
