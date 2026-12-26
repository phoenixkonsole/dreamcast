/* Parts of the engine that this port leaves out. GPL-2.0-or-later. */
#include "client/client.h"
#include "client/snd_public.h"
#include "client/snd_ambient.h"

/* ---- films (RoQ): the decoder and its buffers are left out */
void CIN_CloseAllVideos( void ) { }
e_status CIN_StopCinematic( int h ) { return FMV_EOF; }
e_status CIN_RunCinematic( int h ) { return FMV_EOF; }
int CIN_PlayCinematic( const char *a, int x, int y, int w, int h, int bits, const char *audio ) { return -1; }
void CIN_SetExtents( int h, int x, int y, int w, int he ) { }
void CIN_SetLooping( int h, qboolean l ) { }
void CIN_DrawCinematic( int h ) { }
void CIN_UploadCinematic( int h ) { }
void SCR_DrawCinematic( void ) { }
void SCR_RunCinematic( void ) { }
void SCR_StopCinematic( qboolean f ) { }
void CL_PlayCinematic_f( void ) { }
void CL_PlayInGameCinematic_f( void ) { }
qboolean CL_IsRunningInGameCinematic( void ) { return qfalse; }
qboolean CL_CheckPendingCinematic( void ) { return qfalse; }
qboolean CL_InGameCinematicOnStandBy( void ) { return qfalse; }
void CL_CompleteCinematic( char *args, int n ) { }
uint8_t ConvertUTF32ToExpectedCharset( uint32_t c ) { return c < 256 ? c : '.'; }
cvar_t *in_joystick;
