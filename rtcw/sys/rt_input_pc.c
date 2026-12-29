/* PC: no input, the test script speaks to the console. Sound goes to the file RT_SOUND (raw, stereo, 22050 Hz, 16 bit). GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "rt_local.h"
#include "rt_chip.h"
static void listen( int ms );
void IN_Init( void *w ) { RT_PadInit(); }
void RT_FastTick( void );
void IN_Frame( void ) { RT_FastTick(); RT_Steps(); RT_Pad( 0, getenv( "RT_FAST" ) ? cls.frametime : 50 ); listen( 50 ); }
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
int rt_discFor;
int RT_StackFree( void ) { return 0; }

/* ---- an imitation of the sound chip */
static byte memory[1850 * 1024];
static struct { int on, at, samples, how, rate, value, step, loopValue, loopStep; float pos, left, right; short now; } ch[64];
static FILE *soundFile;
qboolean RT_ChipInit( int *base, int *size ) {
	const char *name = getenv( "RT_SOUND" );
	if ( !name || ( !soundFile && !( soundFile = fopen( name, "wb" ) ) ) ) {
		return qfalse;
	}
	*base = 0;
	*size = sizeof( memory );
	return qtrue;
}
void RT_ChipShutdown( void ) { }
static int heard;           /* the sound goes with the pictures, not with the clock */
int RT_ChipTime( void ) { return heard; }
void RT_ChipLock( void ) { }
void RT_ChipUnlock( void ) { }
static void check( int at, int size ) {
	if ( at < 0 || size < 0 || at + size > (int)sizeof( memory ) || ( at | size ) & 3 ) {
		Com_Error( ERR_FATAL, "sound chip: wrong place %d, %d bytes", at, size );
	}
}
void RT_ChipPut( int at, const void *data, int size ) { check( at, size ); memcpy( memory + at, data, size ); }
void RT_ChipGet( int at, void *data, int size ) { check( at, size ); memcpy( data, memory + at, size ); }
int RT_ChipPos( int c ) { return ch[c].pos; }
void RT_ChipStop( int c ) { ch[c].on = 0; }
void RT_ChipSet( int c, int volume, int pan ) {
	float v = volume / 255.0f, quiet = pan < 128 ? ( 127 - pan ) >> 3 : ( pan - 128 ) >> 3;
	quiet = quiet >= 15 ? 0 : v * pow( 0.7079, quiet );
	ch[c].left = pan <= 128 ? v : quiet;
	ch[c].right = pan >= 128 ? v : quiet;
}
static void decode( int c ) {
	static const int steps[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };
	int n = memory[ch[c].at + (int)ch[c].pos / 2] >> ( (int)ch[c].pos & 1 ) * 4 & 15;
	int d = ch[c].step * ( 2 * ( n & 7 ) + 1 ) >> 3;
	d = d > 32767 ? 32767 : d;
	d = ch[c].value + ( n & 8 ? -d : d );
	ch[c].now = ch[c].value = d < -32768 ? -32768 : d > 32767 ? 32767 : d;
	n = ch[c].step * steps[n & 7] >> 8;
	ch[c].step = n < 127 ? 127 : n > 24576 ? 24576 : n;
}
void RT_ChipPlay( int c, int at, int samples, int how, int rate, int volume, int pan ) {
	check( at, 0 );
	check( at + ( samples / 2 & ~3 ), 0 );
	if ( samples > 65535 ) { Com_Error( ERR_FATAL, "sound chip: %d samples", samples ); }
	memset( &ch[c], 0, sizeof( ch[c] ) );
	ch[c].on = 1; ch[c].at = at; ch[c].samples = samples; ch[c].how = how; ch[c].rate = rate; ch[c].step = 127;
	RT_ChipSet( c, volume, pan );
	decode( c );
}
void RT_ChipPair( int left, int right, int samples, int rate, int volume ) {
	RT_ChipPlay( 0, left, samples, CHIP_RING, rate, volume, right ? 0 : 128 );
	if ( right ) { RT_ChipPlay( 1, right, samples, CHIP_RING, rate, volume, 255 ); }
}
/* no thread: read when the game waits for it, or after the next picture */
qboolean unzReadAt( void *archive, uint64_t at, void *data, unsigned size );
int RT_DiscRead( void *archive, int at, void *data, int size ) { return unzReadAt( archive, at, data, size ); }
void RT_ReadSoon( void ) { }
void RT_ReadWait( void ) { R_MovesRead(); RT_SoundRead(); }
static void listen( int ms ) {
	int i, c, n, start = heard;
	for ( i = 0; soundFile && i < 22050 * ms / 1000; i++ ) {
		float left = 0, right = 0;
		short out[2];
		heard = start + i * 1000 / 22050;
		if ( i % 800 == 0 ) { RT_SoundFeed(); }
		for ( c = 0; c < 64; c++ ) {
			if ( !ch[c].on ) { continue; }
			left += ch[c].now * ch[c].left;
			right += ch[c].now * ch[c].right;
			n = ch[c].pos;
			ch[c].pos += ch[c].rate / 22050.0f;
			if ( (int)ch[c].pos == n ) { continue; }
			if ( ch[c].pos >= ch[c].samples ) {
				if ( ch[c].how == CHIP_ONCE ) { ch[c].on = 0; continue; }
				ch[c].pos -= ch[c].samples;
				if ( ch[c].how == CHIP_LOOP ) { ch[c].value = 0; ch[c].step = 127; }
			}
			decode( c );
		}
		out[0] = left < -32768 ? -32768 : left > 32767 ? 32767 : left;
		out[1] = right < -32768 ? -32768 : right > 32767 ? 32767 : right;
		fwrite( out, 4, 1, soundFile );
	}
	heard = start + ms;
	RT_ReadWait();
}
