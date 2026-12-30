/* The sounds of the game. What the engine calls an active sound gets a channel of the chip. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "fixer.h"
#include "3dc.h"
#include "platform.h"
#include "inline.h"
#include "psndplat.h"
#include "gamedef.h"
#include "avpview.h"
#include "ffstdio.h"
#include "dynamics.h"
#include "dynblock.h"
#include "stratdef.h"
#include "a_chip.h"
#include "a_sys.h"

SOUNDSAMPLEDATA GameSounds[SID_MAXIMUM];
ACTIVESOUNDSAMPLE ActiveSounds[SOUND_MAXACTIVE];
SOUNDSAMPLEDATA BlankGameSound = { 0, 0, 0, 0, 0, NULL, 0, 0, NULL, 0 };
ACTIVESOUNDSAMPLE BlankActiveSound = { SID_NOSOUND, ASP_Minimum, 0, 0, NULL, 0, 0, 0, 0, 0, { { 0, 0, 0 }, 0, 0 }, 0, 0, { 0, 0, 0 }, { 0, 0, 0 }, NULL, NULL, NULL };

typedef struct { int at, frames, rate; } sample_t;
static struct { sample_t *s; int channel, start, length, rate, volume, pan, loop; } voice[SOUND_MAXACTIVE];
static int owner[AC_CHANNELS];      /* active sound + 1 */
static int on, global = VOLUME_MAX, bytes, missing;
int a_soundMemory( void ) { return bytes; }

/* ---- reading */
static int step( int s, int c )
{
	static const int t[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };
	s = s * t[c & 7] >> 8;
	return s < 127 ? 127 : s > 24576 ? 24576 : s;
}
static unsigned char *encode( const unsigned char *p, int frames, int bits, int channels )
{
	unsigned char *o = calloc( 1, ( frames + 1 ) / 2 + 32 );
	int i, last = 0, s = 127, v, d, c;
	if ( !o )
		return NULL;
	for ( i = 0; i < frames; i++, p += channels * bits / 8 )
	{
		v = bits == 8 ? ( p[0] - 128 ) << 8 : (int16_t)( p[0] | p[1] << 8 );
		d = v - last;
		c = d < 0 ? 8 : 0;
		d = ( d < 0 ? -d : d ) * 4 / s;
		c |= d > 7 ? 7 : d;
		d = ( ( c & 7 ) * 2 + 1 ) * s / 8;
		last += c & 8 ? -d : d;
		last = last > 32767 ? 32767 : last < -32768 ? -32768 : last;
		s = step( s, c );
		o[i >> 1] |= c << ( i & 1 ) * 4;
	}
	return o;
}
static unsigned u32( const unsigned char *p ) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
static int loadWave( int n, const char *name, const unsigned char *w, int size )
{
	const unsigned char *fmt = NULL, *data = NULL, *p = w + 12;
	unsigned char *made = NULL;
	int length = 0, tag, channels, bits, rate, frames, len;
	sample_t *s;
	if ( size < 44 || memcmp( w, "RIFF", 4 ) )
		return 0;
	while ( p + 8 <= w + size )
	{
		len = u32( p + 4 );
		if ( len < 0 || len > w + size - p - 8 )
			len = w + size - p - 8;
		if ( !memcmp( p, "fmt ", 4 ) )
			fmt = p + 8;
		if ( !memcmp( p, "data", 4 ) )
			data = p + 8, length = len;
		p += 8 + len + ( len & 1 );
	}
	if ( !fmt || !data )
		return 0;
	tag = fmt[0] | fmt[1] << 8;
	channels = fmt[2];
	rate = u32( fmt + 4 );
	bits = fmt[14];
	if ( tag == 0x20 )
		frames = length * 2;
	else if ( tag == 1 && ( bits == 8 || bits == 16 ) && channels )
	{
		frames = length / ( channels * bits / 8 );
		if ( frames > 65500 )
			frames = 65500;
		if ( !( made = encode( data, frames, bits, channels ) ) )
			return 0;
		data = made;
	}
	else
		return 0;
	if ( frames > 65500 )
		frames = 65500;     /* the counter of the chip has 16 bits */
	PlatEndGameSound( n );
	s = calloc( 1, sizeof( *s ) );
	s->frames = frames;
	s->rate = rate;
	s->at = AC_Put( data, ( frames + 1 ) / 2 );
	free( made );
	if ( !s->at )
	{
		if ( !missing++ )
			printf( "[AVP] sound memory full after %d KB\n", bytes / 1024 );
		free( s );
		return 0;
	}
	bytes += ( frames + 1 ) / 2;
	GameSounds[n].buffer = s;
	GameSounds[n].dsFrequency = rate;
	GameSounds[n].length = (int)( ( (long long)frames << 16 ) / ( rate ? rate : 1 ) );
	GameSounds[n].flags = SAMPLE_IN_HW;
	GameSounds[n].pitch = PITCH_DEFAULTPLAT;
	if ( ( GameSounds[n].wavName = AllocateMem( strlen( name ) + 1 ) ) )
		strcpy( GameSounds[n].wavName, name );
	return 1;
}
int LoadWavFile( int n, char *name )
{
	FILE *f = OpenGameFile( name, FILEMODE_READONLY, FILETYPE_PERM );
	unsigned char *p;
	int size, ok = 0;
	if ( !f )
		return 0;
	fseek( f, 0, SEEK_END );
	size = ftell( f );
	rewind( f );
	if ( ( p = malloc( size ) ) )
		ok = fread( p, 1, size, f ) == (size_t)size && loadWave( n, name, p, size );
	free( p );
	fclose( f );
	return ok;
}
unsigned char *ExtractWavFile( int n, unsigned char *p )
{
	char *name = (char *)p;
	p += strlen( name ) + 1;
	if ( memcmp( p, "RIFF", 4 ) )
		return NULL;
	loadWave( n, name, p, u32( p + 4 ) + 8 );
	return p + 8 + u32( p + 4 );
}
int LoadWavFromFastFile( int n, char *name )
{
	FFILE *f = ffopen( name, "rb" );
	unsigned char *p;
	int size, ok = 0;
	if ( !f )
		return 0;
	ffseek( f, 0, SEEK_END );
	size = fftell( f );
	ffseek( f, 0, SEEK_SET );
	if ( ( p = malloc( size ) ) )
	{
		ffread( p, size, 1, f );
		ok = loadWave( n, name, p, size );
	}
	free( p );
	ffclose( f );
	return ok;
}

/* ---- playing */
int PlatStartSoundSys( void )
{
	extern int WantSound;
	return on = WantSound && AC_Init();
}
static void silence( int a )
{
	if ( voice[a].channel )
	{
		AC_Stop( voice[a].channel - 1 );
		owner[voice[a].channel - 1] = 0;
	}
	voice[a].channel = 0;
}
void PlatEndSoundSys( void )
{
	int i;
	for ( i = 0; i < SOUND_MAXACTIVE; i++ )
		silence( i );
	on = 0;
}
static int pitched( int rate, int pitch ) { return pitch ? (int)( rate * powf( 2, pitch / 1536.0f ) ) : rate; }
static void place( int a, int *volume, int *pan )
{
	int v = ActiveSounds[a].volume;
	*pan = 128;
	if ( ActiveSounds[a].threedee && Global_VDB_Ptr )
	{
		const SOUND3DDATA *d = &ActiveSounds[a].threedeedata;
		float x = d->position.vx - Global_VDB_Ptr->VDB_World.vx, y = d->position.vy - Global_VDB_Ptr->VDB_World.vy,
			z = d->position.vz - Global_VDB_Ptr->VDB_World.vz, r = sqrtf( x * x + y * y + z * z ), side;
		const MATRIXCH *m = &Global_VDB_Ptr->VDB_Mat;
		if ( r >= d->outer_range )
			v = 0;
		else if ( r > d->inner_range )
			v = v * ( d->outer_range - r ) / ( d->outer_range - d->inner_range );
		if ( r > 1 )
		{
			/* the first line of the matrix points to the right */
			side = ( x * m->mat11 + y * m->mat21 + z * m->mat31 ) / ( r * 65536.0f );
			*pan = 128 + (int)( side * 100 );
		}
	}
	else
		v = v * 3 / 4;     /* VOLUME_PLAT2DSCALE of the original */
	v = v * global / VOLUME_MAX;
	/* the sounds are loud and the chip cuts off a sum that is too large, so not the full 255 */
	*volume = v < 0 ? 0 : v > 127 ? 178 : v * 7 / 5;
}
static int start( int a )
{
	int i, best = -1;
	sample_t *s = voice[a].s;
	int now = A_Milliseconds();
	silence( a );
	for ( i = 0; i < AC_CHANNELS && owner[i]; i++ ) { }
	if ( i == AC_CHANNELS )
	{
		for ( i = 0; i < AC_CHANNELS; i++ )
			if ( best < 0 || voice[owner[i] - 1].volume < voice[owner[best] - 1].volume )
				best = i;
		silence( owner[best] - 1 );
		i = best;
	}
	owner[i] = a + 1;
	voice[a].channel = i + 1;
	voice[a].loop = ActiveSounds[a].loop;
	voice[a].rate = pitched( s->rate, ActiveSounds[a].pitch );
	voice[a].start = now;
	voice[a].length = (int)( s->frames * 1000LL / ( voice[a].rate ? voice[a].rate : 1 ) );
	place( a, &voice[a].volume, &voice[a].pan );
#ifdef A_HEAR
	printf( "[HEAR] %d ms: sound %d volume %d of %d%s%s, %d frames\n", now, ActiveSounds[a].soundIndex, voice[a].volume, ActiveSounds[a].volume, ActiveSounds[a].threedee ? " 3d" : "", voice[a].loop ? " loop" : "", s->frames );
#endif
	AC_Play( i, s->at, s->frames, voice[a].loop, voice[a].rate, voice[a].volume, voice[a].pan );
	return 1;
}
int PlatPlaySound( int a )
{
	int n = ActiveSounds[a].soundIndex;
	if ( !on || n < 0 || n >= SID_MAXIMUM || !GameSounds[n].loaded || !GameSounds[n].buffer )
		return 0;
	voice[a].s = GameSounds[n].buffer;
	if ( ActiveSounds[a].paused )
	{
		silence( a );
		return 1;
	}
	return start( a );
}
void PlatStopSound( int a ) { silence( a ); }
int PlatChangeGlobalVolume( int v ) { global = v; return 1; }
static void update( int a )
{
	int v, p, r;
	if ( !voice[a].channel )
		return;
	place( a, &v, &p );
	r = pitched( voice[a].s->rate, ActiveSounds[a].pitch );
	if ( v != voice[a].volume || p != voice[a].pan || r != voice[a].rate )
		AC_Set( voice[a].channel - 1, r, v, p );
	voice[a].volume = v;
	voice[a].pan = p;
	voice[a].rate = r;
}
int PlatChangeSoundVolume( int a, int v ) { ActiveSounds[a].volume = v; update( a ); return 1; }
int PlatChangeSoundPitch( int a, int pitch )
{
	if ( pitch < PITCH_MIN || pitch >= PITCH_MAX )
		return 0;
	ActiveSounds[a].pitch = pitch;
	update( a );
	return 1;
}
int PlatSoundHasStopped( int a )
{
	if ( voice[a].channel && !voice[a].loop && A_Milliseconds() - voice[a].start > voice[a].length )
		silence( a );
	return !voice[a].channel;
}
int PlatDo3dSound( int a )
{
	VECTORCH d;
	int r;
	if ( !on || !Global_VDB_Ptr )
		return 0;
	if ( !ActiveSounds[a].threedee )
		return 1;
	d.vx = ActiveSounds[a].threedeedata.position.vx - Global_VDB_Ptr->VDB_World.vx;
	d.vy = ActiveSounds[a].threedeedata.position.vy - Global_VDB_Ptr->VDB_World.vy;
	d.vz = ActiveSounds[a].threedeedata.position.vz - Global_VDB_Ptr->VDB_World.vz;
	r = Magnitude( &d );
	if ( ActiveSounds[a].paused )
	{
		if ( r < ActiveSounds[a].threedeedata.outer_range && voice[a].s )
		{
			ActiveSounds[a].paused = 0;
			start( a );
		}
		return 1;
	}
	if ( r >= ActiveSounds[a].threedeedata.outer_range && ActiveSounds[a].loop )
	{
		ActiveSounds[a].paused = 1;
		silence( a );
		return 1;
	}
	update( a );
	return 1;
}
void PlatUpdatePlayer( void ) { }
void PlatSetEnviroment( unsigned int e, float r ) { }
unsigned int PlatMaxHWSounds( void ) { return 256; }
int PlatUse3DSoundHW( void ) { return 2; }
int PlatDontUse3DSoundHW( void ) { return 2; }
void PlatEndGameSound( SOUNDINDEX n )
{
	sample_t *s = GameSounds[n].buffer;
	int i;
	GameSounds[n].buffer = NULL;
	GameSounds[n].loaded = 0;
	GameSounds[n].dsFrequency = 0;
	if ( GameSounds[n].wavName )
		DeallocateMem( GameSounds[n].wavName );
	GameSounds[n].wavName = NULL;
	if ( !s )
		return;
	for ( i = 0; i < SOUND_MAXACTIVE; i++ )
		if ( voice[i].s == s )
		{
			silence( i );
			voice[i].s = NULL;
		}
	bytes -= ( s->frames + 1 ) / 2;
	AC_Free( s->at );
	free( s );
}
void InitialiseBaseFrequency( SOUNDINDEX n )
{
	/* the archive says how many semitones a sound is moved */
	sample_t *s = GameSounds[n].buffer;
	if ( s && GameSounds[n].pitch )
	{
		s->rate = pitched( s->rate, GameSounds[n].pitch * 128 );
		GameSounds[n].dsFrequency = s->rate;
		GameSounds[n].length = (int)( ( (long long)s->frames << 16 ) / ( s->rate ? s->rate : 1 ) );
	}
	GameSounds[n].pitch = PITCH_DEFAULTPLAT;
}
void UpdateSoundFrequencies( void ) { }

/* ---- music: neither demo has any; the disc may bring some later */
void CDDA_Start( void ) { }
void CDDA_End( void ) { }
void CDDA_Stop( void ) { }
void CDDA_Management( void ) { }
void PlatCDDAManagement( void ) { }
void CDDA_Play( int t ) { }
void CDDA_PlayLoop( int t ) { }
void CDDA_ChangeVolume( int v ) { }
int CDDA_GetCurrentVolumeSetting( void ) { return 127; }
int CDDA_CheckNumberOfTracks( void ) { return 0; }
int CDDA_IsOn( void ) { return 0; }
int CDDA_IsPlaying( void ) { return 0; }
void CDDA_SwitchOn( void ) { }
void CDDA_SwitchOff( void ) { }
void CheckCDVolume( void ) { }
int CDPlayerVolume;
