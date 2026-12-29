// Die Startmakros von KallistiOS sind für C gedacht.
#include <kos.h>
KOS_INIT_FLAGS(INIT_DEFAULT);
#ifdef ROMDISK                          // nur die Testprogramme, das Spiel liest von der Disc
extern uint8_t romdisk[];
KOS_INIT_ROMDISK(romdisk);
#endif
