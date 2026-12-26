/* The sound chip: rt_dc.c has the real one, rt_input_pc.c an imitation. Addresses are in its own
 * memory. Volume 0 to 255, pan 0 (left) to 255 (right). GPL-3.0-or-later. */
#include "../../engine/rtcw/qcommon/q_shared.h"
enum { CHIP_ONCE, CHIP_LOOP, CHIP_RING };       /* a ring does not start the decoder again */
qboolean RT_ChipInit( int *base, int *size );
void RT_ChipShutdown( void );
void RT_ChipPut( int at, const void *data, int size );
void RT_ChipGet( int at, void *data, int size );
void RT_ChipPlay( int ch, int at, int samples, int how, int rate, int volume, int pan );
void RT_ChipPair( int left, int right, int samples, int rate, int volume );     /* channels 0 and 1, rings; right 0 = one side */
void RT_ChipSet( int ch, int volume, int pan );
void RT_ChipStop( int ch );
int  RT_ChipPos( int ch );                      /* sample that plays now */
int  RT_ChipTime( void );                      /* milliseconds */
void RT_ChipLock( void );
void RT_ChipUnlock( void );
void RT_SoundFeed( void );                      /* call it every 40 ms */
/* the disc, in whole sectors; from a thread other than that of the game, too */
int  RT_DiscRead( void *archive, int at, void *data, int size );
void RT_SoundRead( void );                     /* call both after RT_ReadSoon() */
void R_MovesRead( void );
void RT_ReadSoon( void );
void RT_ReadWait( void );                      /* gives it time */
