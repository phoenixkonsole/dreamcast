/* Parts of the engine that this port leaves out. GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
dma_t dma;          /* asked by the video recorder, that nobody can start */
#undef VM_CallInterpreted
qboolean S_AL_Init( soundInterface_t *si ) { return qfalse; }
void S_CodecInit( void ) { }
void S_CodecShutdown( void ) { }
int VM_CallInterpreted( void *vm, int *args ) { return 0; }

