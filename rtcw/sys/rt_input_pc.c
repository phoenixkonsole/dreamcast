/* PC: no input, the test script speaks to the console. Sound goes to the file RT_SOUND (raw, mono, 11025 Hz, 16 bit). GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
#include "rt_local.h"
void IN_Init( void *w ) { RT_PadInit(); }
void IN_Frame( void ) { RT_Steps(); RT_Pad( 0, 50 ); }
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
static short ring[8192];
static int played;
static FILE *soundFile;
qboolean SNDDMA_Init( void ) {
	const char *name = getenv( "RT_SOUND" );
	if ( !name || ( !soundFile && !( soundFile = fopen( name, "wb" ) ) ) ) {
		return qfalse;
	}
	dma.channels = 1;
	dma.samples = dma.fullsamples = 8192;
	dma.submission_chunk = 1;
	dma.samplebits = 16;
	dma.speed = 11025;
	dma.buffer = (byte *)ring;
	return qtrue;
}
int SNDDMA_GetDMAPos( void ) {              /* once per picture */
	int i;
	for ( i = 0; i < 512; i++, played++ ) {
		fwrite( &ring[played & 8191], 2, 1, soundFile );
		ring[played & 8191] = 0;
	}
	return played & 8191;
}
int RT_StackFree( void ) { return 0; }
static byte memory[1800 * 1024];            /* what the sound chip of the Dreamcast has */
int RT_SoundMemory( void ) { return sizeof( memory ); }
void RT_SoundPut( int at, const void *data, int size ) { memcpy( memory + at, data, size ); }
void RT_SoundGet( int at, void *data, int size ) { memcpy( data, memory + at, size ); }
void SNDDMA_Shutdown( void ) { }
void SNDDMA_BeginPainting( void ) { }
void SNDDMA_Submit( void ) { }
