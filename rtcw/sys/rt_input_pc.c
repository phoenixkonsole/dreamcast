/* PC: no input, the test script speaks to the console. Sound is off. GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
#include "rt_local.h"
void IN_Init( void *w ) { }
void IN_Frame( void ) { RT_Steps(); }
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
qboolean SNDDMA_Init( void ) { return qfalse; }
int SNDDMA_GetDMAPos( void ) { return 0; }
void SNDDMA_Shutdown( void ) { }
void SNDDMA_BeginPainting( void ) { }
void SNDDMA_Submit( void ) { }
