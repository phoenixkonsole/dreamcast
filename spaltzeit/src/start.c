// Die Startmakros von KallistiOS sind für C gedacht.
#include <kos.h>
extern uint8_t romdisk[];
KOS_INIT_FLAGS(INIT_DEFAULT);
KOS_INIT_ROMDISK(romdisk);
