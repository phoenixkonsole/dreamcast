/* PC: no input, the test script speaks to the console. GPL-2.0-or-later. */
#include "client/client.h"
#include "sys/sys_local.h"
#include "jk_local.h"
void JK_Init( void ) { }
void JK_Fatal( void ) { exit( 1 ); }
int JK_StackFree( void ) { return 0; }
int JK_HeapLeft( void ) { return 1 << 30; }
void IN_Init( void *w ) { JK_PadInit(); }
void IN_Frame( void ) { JK_Steps(); JK_Pad( 50 ); }
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
void *JK_SlowAlloc( int slot, int size ) { return NULL; }
void JK_SlowWrite( void *to, const void *from, int size ) { memcpy( to, from, size ); }
void JK_SlowRead( void *to, const void *from, int size ) { memcpy( to, from, size ); }
