/* Films (RoQ): the demo has none, so the decoder and its 3 MB of buffers are
 * left out. GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
void CIN_CloseAllVideos( void ) { }
e_status CIN_StopCinematic( int h ) { return FMV_EOF; }
e_status CIN_RunCinematic( int h ) { return FMV_EOF; }
int CIN_PlayCinematic( const char *a, int x, int y, int w, int h, int bits ) { return -1; }
void CIN_SetExtents( int h, int x, int y, int w, int he ) { }
void CIN_SetLooping( int h, qboolean l ) { }
void CIN_DrawCinematic( int h ) { }
void CIN_UploadCinematic( int h ) { }
void SCR_DrawCinematic( void ) { }
void SCR_RunCinematic( void ) { }
void SCR_StopCinematic( void ) { }
void CL_PlayCinematic_f( void ) { Com_Printf( "no films\n" ); }
