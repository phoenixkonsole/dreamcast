/* Music and long speech, read from the disc while they play. GPL-2.0-or-later. */
#ifndef JK_STREAM_H
#define JK_STREAM_H
#include <stdint.h>

enum { JK_STREAMS = 3, JK_SPEECH = 2 };        /* two for the music, so that one can fade into the other */
enum { STREAM_FREE, STREAM_PLAYS, STREAM_OVER };

void JKS_Start( int stream, const char *file, uint32_t offset, float seconds, bool loop, int volume, bool stereo );
void JKS_Stop( int stream );
void JKS_Volume( int stream, int volume );
int JKS_State( int stream );
float JKS_Time( int stream );                   /* seconds since the start of the piece */
float JKS_Length( int stream );                 /* 0: not known yet */
int JKS_Loudness( int stream );                 /* for the lips: -1 to 4, 0: nothing plays */

/* ---- the sound chip */
bool JKS_Init( const char *bank );
uint32_t JKS_Room( int bytes );                 /* 0: no room */
void JKS_Free( uint32_t at );
/* read a part of the bank into the memory of the chip some time later */
bool JKS_Load( uint32_t offset, uint32_t at, int bytes, volatile bool *done );
int JKS_Byte( uint32_t at );
void JKS_Channel( int channel, uint32_t at, int samples, int rate, bool loop, int volume, int pan );
void JKS_Mix( int channel, int volume, int pan );
void JKS_Quiet( int channel );
int JKS_Now( void );
#endif
