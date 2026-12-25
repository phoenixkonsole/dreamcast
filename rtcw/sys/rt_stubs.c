/* Parts of the engine that this port leaves out. GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
#undef VM_CallInterpreted
qboolean S_AL_Init( soundInterface_t *si ) { return qfalse; }
int VM_CallInterpreted( void *vm, int *args ) { return 0; }
