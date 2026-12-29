/* PC: with Q_WINDOW (make pc) a window, else no input, the test script speaks to the console. Sound goes to the file RT_SOUND (raw, stereo,
 * 22050 Hz, 16 bit). Follows rtcw/sys/rt_input_pc.c. GPL-3.0-or-later. */
#undef fopen           /* the real one, see q_port.h */
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include "../../engine/quake2/client/client.h"
#include "q_local.h"
#include "s_chip.h"

int RT_HeapUsed( void );
void Q_Memory( const char *what ) { printf( "[Q2] %s: %d KB of heap used\n", what, RT_HeapUsed() / 1024 ); }
#ifdef Q_WINDOW
#include "q_win.h"
void Q_Init( void ) { }         /* the window comes with the picture: a server has none */
void Q_Fatal( const char *text ) { Win_Fatal( text ); exit( 1 ); }
#else
void Q_Init( void ) { }
void Q_Fatal( const char *text ) { exit( 1 ); }
#endif
static void listen( int ms );
void Q_Input( int ms )
{
	int i;
	for ( i = 1; i < 4; i++ )
		Q_PadOther( i, q_padOther[i].buttons, q_padOther[i].x, q_padOther[i].y, ms );
#ifdef Q_WINDOW
	Win_Input( ms );
#else
	Q_Pad( 0, ms );
#endif
	listen( ms );
}
void RT_FrameLog( int frames ) { }
int main( int argc, char **argv )
{
	static char commands[4096];
	int i;
#ifdef Q_WINDOW
	Win_Folder();
#endif
	for ( i = 1; i < argc; i++ )
	{
		strcat( commands, argv[i] );
		strcat( commands, " " );
	}
	Q_Loop( commands );
	return 0;
}

/* ---- an imitation of the sound chip */
static byte memory[1850 * 1024];
static struct { int on, at, samples, how, rate, value, step; float pos, left, right; short now; } ch[64];
static FILE *soundFile;
qboolean RT_ChipInit( int *base, int *size )
{
	const char *name = getenv( "RT_SOUND" );
#ifdef Q_WINDOW
	if ( !name && !Win_Sound() )
		return false;
	if ( name )
#endif
	if ( !name || ( !soundFile && !( soundFile = fopen( name, "wb" ) ) ) )
		return false;
	*base = 0;
	*size = sizeof( memory );
	return true;
}
static int heard;           /* the sound goes with the pictures, not with the clock */
int RT_ChipTime( void ) { return heard; }
#ifdef Q_WINDOW
void RT_ChipLock( void ) { Win_Lock( 1 ); }
void RT_ChipUnlock( void ) { Win_Lock( 0 ); }
#else
void RT_ChipLock( void ) { }
void RT_ChipUnlock( void ) { }
#endif
static void check( int at, int size )
{
	if ( at < 0 || size < 0 || at + size > (int)sizeof( memory ) || ( at | size ) & 3 )
		Sys_Error( "sound chip: wrong place %d, %d bytes", at, size );
}
void RT_ChipPut( int at, const void *data, int size ) { check( at, size ); memcpy( memory + at, data, size ); }
void RT_ChipGet( int at, void *data, int size ) { check( at, size ); memcpy( data, memory + at, size ); }
int RT_ChipPos( int c ) { return ch[c].pos; }
void RT_ChipStop( int c ) { ch[c].on = 0; }
void RT_ChipSet( int c, int volume, int pan )
{
	float v = volume / 255.0f, quiet = pan < 128 ? ( 127 - pan ) >> 3 : ( pan - 128 ) >> 3;
	quiet = quiet >= 15 ? 0 : v * pow( 0.7079, quiet );
	ch[c].left = pan <= 128 ? v : quiet;
	ch[c].right = pan >= 128 ? v : quiet;
}
static void decode( int c )
{
	static const int steps[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };
	int n = memory[ch[c].at + (int)ch[c].pos / 2] >> ( (int)ch[c].pos & 1 ) * 4 & 15;
	int d = ch[c].step * ( 2 * ( n & 7 ) + 1 ) >> 3;
	d = d > 32767 ? 32767 : d;
	d = ch[c].value + ( n & 8 ? -d : d );
	ch[c].now = ch[c].value = d < -32768 ? -32768 : d > 32767 ? 32767 : d;
	n = ch[c].step * steps[n & 7] >> 8;
	ch[c].step = n < 127 ? 127 : n > 24576 ? 24576 : n;
}
void RT_ChipPlay( int c, int at, int samples, int how, int rate, int volume, int pan )
{
	check( at, 0 );
	check( at + ( samples / 2 & ~3 ), 0 );
	if ( samples > 65535 )
		Sys_Error( "sound chip: %d samples", samples );
	memset( &ch[c], 0, sizeof( ch[c] ) );
	ch[c].on = 1; ch[c].at = at; ch[c].samples = samples; ch[c].how = how; ch[c].rate = rate; ch[c].step = 127;
	RT_ChipSet( c, volume, pan );
	decode( c );
}
/* no thread: read when the game waits for it, or after the next picture */
void RT_ReadSoon( void ) { }
void RT_ReadWait( void ) { Snd_Read(); }
/* stereo, 22050 Hz */
void Chip_Mix( short *out, int count )
{
	static int samples;
	int i, c, n;
	for ( i = 0; i < count; i++, out += 2 )
	{
		float left = 0, right = 0;
		if ( samples % 800 == 0 )
			RT_SoundFeed();
		if ( ++samples % 441 == 0 )
			heard += 20;
		for ( c = 0; c < 64; c++ )
		{
			if ( !ch[c].on )
				continue;
			left += ch[c].now * ch[c].left;
			right += ch[c].now * ch[c].right;
			n = ch[c].pos;
			ch[c].pos += ch[c].rate / 22050.0f;
			if ( (int)ch[c].pos == n )
				continue;
			if ( ch[c].pos >= ch[c].samples )
			{
				if ( ch[c].how == CHIP_ONCE )
				{
					ch[c].on = 0;
					continue;
				}
				ch[c].pos -= ch[c].samples;
				if ( ch[c].how == CHIP_LOOP )
				{
					ch[c].value = 0;
					ch[c].step = 127;
				}
			}
			decode( c );
		}
		out[0] = left < -32768 ? -32768 : left > 32767 ? 32767 : left;
		out[1] = right < -32768 ? -32768 : right > 32767 ? 32767 : right;
	}
}
static void listen( int ms )
{
	static short out[2 * 4410];
	static int rest;
	int n = ( rest += 22050 * ms ) / 1000;
	rest %= 1000;
	if ( soundFile )
	{
		Chip_Mix( out, n > 4410 ? 4410 : n );
		fwrite( out, 4, n > 4410 ? 4410 : n, soundFile );
	}
	RT_ReadWait();
}
