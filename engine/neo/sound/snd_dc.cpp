/*
===========================================================================

Doom 3 GPL Source Code

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/math/Math.h"
#include "framework/Common.h"
#include "framework/CmdSystem.h"
#include "framework/DeclManager.h"
#include "framework/FileSystem.h"
#include "framework/Session.h"

#include "sound/snd_local.h"
#include "sound/snd_dc.h"


bool CheckOpenALDeviceAndRecoverIfNeeded() {
	return true;
}

/*
===============================================================================

	idSoundSample, idSoundCache

===============================================================================
*/

int idSoundSample::LengthIn44kHzSamples() const {
	return rate == 22050 ? objectSize * 2 : rate ? (int)( (long long)objectSize * PRIMARYFREQ / rate ) : 0;
}

int idSoundSample::CurveBytes( void ) const {
	const int bytes = ( LengthIn44kHzSamples() + 1023 ) / 1024;
	return Long() ? ( bytes + 2047 ) & ~2047 : ( bytes + 31 ) & ~31;
}

// a long sound only keeps its curve
int idSoundSample::MemoryBytes( void ) const {
	return CurveBytes() + ( Long() ? 0 : ( objectSize + 1 ) / 2 );
}

static unsigned int NameHash( const char *name ) {
	unsigned int hash = 0x811c9dc5u;
	const char *dot = strrchr( name, '.' );
	if ( dot && strpbrk( dot, "/\\" ) ) {
		dot = NULL;
	}
	for ( ; *name && name != dot; name++ ) {
		hash = ( hash ^ (byte)( *name == '\\' ? '/' : idStr::ToLower( *name ) ) ) * 0x01000193u;
	}
	return hash;
}

idSoundCache::idSoundCache( int count ) {
	numEntries = count;
	aheadKey = 0;
	aheadNext = NULL;
	memset( table, 0, sizeof( table ) );
}

bool idSoundCache::FindEntry( unsigned int hash, unsigned int entry[4] ) const {
	int lo = 0, hi = numEntries;
	while ( lo < hi ) {
		const int mid = ( lo + hi ) / 2;
		SndHw_Index( mid, entry );
		if ( entry[0] == hash ) {
			return true;
		}
		if ( entry[0] < hash ) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return false;
}

bool idSoundCache::HasSound( const char *fname ) {
	unsigned int entry[4];
	return FindEntry( NameHash( fname ), entry );
}

idSoundSample *idSoundCache::FindSound( const idStr &fname, bool loadOnDemandOnly ) {
	const unsigned int hash = fname[0] == '#' ? strtoul( fname.c_str() + 1, NULL, 16 ) : NameHash( fname );
	idSoundSample *&first = table[hash & 255];
	for ( idSoundSample *s = first; s; s = s->next ) {
		if ( s->hash == hash ) {
			return s;
		}
	}
	idSoundSample *s = pool.Alloc();
	unsigned int entry[4];
	memset( s, 0, sizeof( *s ) );
	s->hash = hash;
	if ( FindEntry( hash, entry ) ) {
		s->sector = entry[1];
		s->objectSize = entry[2];
		s->rate = entry[3];
	} else {
		s->defaultSound = true;
		common->DPrintf( "no sound '%s'\n", fname.c_str() );
	}
	s->next = first;
	first = s;
	return s;
}

bool idSoundCache::Load( idSoundSample *sample, bool makeRoom ) {
	const int now = Sys_Milliseconds();
	const int bytes = sample->MemoryBytes();
	while ( ( sample->data = SndHw_Alloc( bytes ) ) == 0 ) {
		idSoundSample *oldest = NULL;
		if ( !makeRoom ) {
			return false;
		}
		for ( int i = 0; i < 256; i++ ) {
			for ( idSoundSample *s = table[i]; s; s = s->next ) {
				// what sounds or has just been wanted stays
				if ( s->data && !s->loading && now - s->lastUse > 500 && ( !oldest || s->lastUse - oldest->lastUse < 0 ) ) {
					oldest = s;
				}
			}
		}
		if ( !oldest ) {
			return false;
		}
		SndHw_Free( oldest->data );
		oldest->data = 0;
	}
	sample->loading = true;
	if ( !SndHw_Load( sample->data, sample->sector, bytes, &sample->loading ) ) {
		SndHw_Free( sample->data );
		sample->data = 0;
		sample->loading = false;
		return false;
	}
	return true;
}

bool idSoundCache::Use( idSoundSample *sample ) {
	if ( !sample->objectSize ) {
		return false;
	}
	if ( !sample->data && !Load( sample, true ) ) {
		return false;
	}
	sample->lastUse = Sys_Milliseconds();
	return !sample->loading;
}

void idSoundCache::LoadAhead( void ) {
	const int KEEP_FREE = 128 * 1024;	// so that a new sound does not have to throw out another
	if ( !SndHw_Idle() || SndHw_Available() < KEEP_FREE ) {
		return;
	}
	for ( int i = 0; i < 64; i++ ) {
		if ( !aheadNext ) {
			aheadKey = ( aheadKey + 1 ) & 255;
			aheadNext = table[aheadKey];
			continue;
		}
		idSoundSample *s = aheadNext;
		aheadNext = s->next;
		if ( s->objectSize && !s->data && !s->Long() ) {
			// unused so far: the first to go
			s->lastUse = Sys_Milliseconds() - 600000;
			Load( s, false );
			return;
		}
	}
}

void idSoundCache::Print( void ) const {
	int num = 0, loaded = 0, bytes = 0, missing = 0;
	for ( int i = 0; i < 256; i++ ) {
		for ( const idSoundSample *s = table[i]; s; s = s->next ) {
			num++;
			missing += s->defaultSound;
			if ( s->data ) {
				loaded++;
				bytes += s->MemoryBytes();
			}
		}
	}
	common->Printf( "[DC] sounds: %d of %d known, %d missing, %d in sound memory (%d KB), %d KB free in one piece\n",
					num, numEntries, missing, loaded, bytes >> 10, SndHw_Available() >> 10 );
}

/*
===============================================================================

	voices

===============================================================================
*/

struct audible_t {
	idSoundChannel *	chan;
	idSoundSample *		sample;			// NULL: stream
	bool				loop;
	const idSoundSample *next;			// of a stream, again and again, or NULL
	int					elapsed;		// samples at 44.1 kHz
	int					rate;
	short				volume;
	short				pan;
	short				rank;			// who gets a voice
};

struct voice_t {
	idSoundChannel *	chan;
	idSoundSample *		sample;
	int					start;			// trigger44kHzTime of what it plays
	int					rate;
	short				volume;
	short				pan;
};

static const int	MAX_AUDIBLE = 64;
static audible_t	audible[MAX_AUDIBLE];
static int			numAudible;
static voice_t		voices[SND_VOICES + SND_STREAMS];
static int			sndStats[4];		// started, streams started, silent because of too many, longest wait

static void StopVoice( int num ) {
	voice_t &v = voices[num];
	if ( v.chan ) {
		SndHw_Stop( num );
		if ( v.chan->voice == num ) {
			v.chan->voice = -1;
		}
		v.chan = NULL;
	}
}

static void StopVoices( void ) {
	for ( int i = 0; i < SND_VOICES + SND_STREAMS; i++ ) {
		StopVoice( i );
	}
}

void DC_AddVoice( idSoundChannel *chan, float volume, const float ears[2], float speed ) {
	idSoundSample *first = chan->leadinSample;
	const bool looping = ( chan->parms.soundShaderFlags & SSF_LOOPING ) != 0;
	idSoundSample *loop = looping ? chan->soundShader->entries[0] : NULL;
	const float loud = Max( ears[0], ears[1] );
	audible_t a;

	if ( loop && !loop->objectSize ) {
		loop = NULL;
	}
	a.chan = chan;
	a.elapsed = soundSystemLocal.GetCurrent44kHzTime() - chan->trigger44kHzTime;
	a.volume = Min( 255, idMath::FtoiFast( volume * loud * 255.0f ) );
	if ( a.volume <= 0 || !first->objectSize ) {
		return;
	}
	// the chip lowers one side in steps of 3 dB
	const float quiet = Min( ears[0], ears[1] ) / loud;
	const int steps = quiet < 0.006f ? 15 : idMath::FtoiFast( -20.0f / 3.0f * idMath::Log16( quiet ) * 0.4342945f + 0.5f );
	a.pan = !steps ? 0x80 : ears[0] > ears[1] ? 0x7f - steps * 8 : 0x80 + steps * 8;

	a.loop = false;
	a.next = loop;
	a.sample = first;
	if ( first->Long() || ( loop && loop->Long() ) ) {
		a.sample = NULL;
	} else if ( loop == first ) {
		a.loop = true;
	} else if ( loop && a.elapsed >= first->LengthIn44kHzSamples() ) {
		a.sample = loop;
		a.loop = true;
	}
	a.rate = idMath::FtoiFast( ( a.sample ? a.sample : first )->rate * speed );

	if ( numAudible < MAX_AUDIBLE ) {
		audible[numAudible++] = a;
		return;
	}
	int least = 0;
	for ( int i = 1; i < MAX_AUDIBLE; i++ ) {
		if ( audible[i].volume < audible[least].volume ) {
			least = i;
		}
	}
	if ( audible[least].volume < a.volume ) {
		audible[least] = a;
	}
	sndStats[2]++;
}

static int Louder( const void *a, const void *b ) {
	return ( (const audible_t *)b )->rank - ( (const audible_t *)a )->rank;
}

static sndPart_t PartOf( const idSoundSample *s ) {
	sndPart_t p = { s->sector, s->CurveBytes(), s->objectSize / 2 };
	return p;
}

// begins a sound that waited for the disc now, not in the middle
static void Begin( audible_t &a ) {
	idSoundChannel *chan = a.chan;
	if ( chan->waiting && chan->triggered ) {
		sndStats[3] = Max( sndStats[3], a.elapsed );
		chan->trigger44kHzTime += a.elapsed;
		a.elapsed = 0;
	}
	chan->waiting = chan->triggered = false;
}

static void PlayVoices( void ) {
	int count[2] = { 0, 0 };
	bool keep[SND_VOICES + SND_STREAMS];

	for ( int i = 0; i < numAudible; i++ ) {
		// what sounds already stays unless something is clearly louder: two
		// that are about as loud would take the voice from each other again
		// and again, a stream with a gap each time
		audible_t &a = audible[i];
		const int v = a.chan->voice;
		a.rank = v >= 0 && voices[v].chan == a.chan ? a.volume * 3 / 2 + 8 : a.volume;
	}
	qsort( audible, numAudible, sizeof( audible[0] ), Louder );
	memset( keep, 0, sizeof( keep ) );

	// the loudest ones, and which voices they have already
	int num = 0;
	for ( int i = 0; i < numAudible; i++ ) {
		audible_t &a = audible[i];
		const bool stream = !a.sample;
		if ( count[stream] >= ( stream ? SND_STREAMS : SND_VOICES ) ) {
			sndStats[2]++;
			continue;
		}
		count[stream]++;
		const int v = a.chan->voice;
		if ( v >= 0 && voices[v].chan == a.chan && voices[v].sample == a.sample && !a.chan->triggered
			&& voices[v].start == a.chan->trigger44kHzTime ) {
			keep[v] = true;
		} else if ( v >= SND_VOICES && voices[v].chan == a.chan && stream && a.chan->waiting && voices[v].start == a.chan->trigger44kHzTime ) {
			keep[v] = true;
		}
		audible[num++] = a;
	}
	for ( int i = 0; i < SND_VOICES + SND_STREAMS; i++ ) {
		if ( !keep[i] ) {
			StopVoice( i );
		}
	}
	for ( int i = 0; i < num; i++ ) {
		audible_t &a = audible[i];
		idSoundChannel *chan = a.chan;
		int v = chan->voice;
		if ( v >= 0 ) {
			voice_t &voice = voices[v];
			if ( a.sample ) {
				soundSystemLocal.soundCache->Use( a.sample );
			} else if ( chan->waiting && SndHw_Started( v ) ) {
				Begin( a );
				voice.start = chan->trigger44kHzTime;
			}
			if ( voice.volume != a.volume || voice.pan != a.pan || voice.rate != a.rate ) {
				voice.volume = a.volume;
				voice.pan = a.pan;
				voice.rate = a.rate;
				SndHw_Change( v, a.rate, a.volume, a.pan );
			}
			continue;
		}
		const int first = a.sample ? 0 : SND_VOICES, end = a.sample ? SND_VOICES : SND_VOICES + SND_STREAMS;
		for ( v = first; v < end && voices[v].chan; v++ ) {
		}
		if ( v == end ) {
			continue;
		}
		if ( a.sample ) {
			if ( !soundSystemLocal.soundCache->Use( a.sample ) ) {
				// a loop may begin whenever it is there
				chan->waiting = chan->triggered;
				continue;
			}
			Begin( a );
			int offset = 0;
			if ( !a.loop ) {
				// out of earshot or without a voice for a while
				offset = ( (int)( (long long)a.elapsed * a.sample->rate / PRIMARYFREQ ) / 2 ) & ~31;
				if ( offset * 2 >= a.sample->objectSize - 64 ) {
					continue;
				}
			}
			SndHw_Play( v, a.sample->data + a.sample->CurveBytes() + offset, a.sample->objectSize - offset * 2, a.loop,
						a.rate, a.volume, a.pan );
			sndStats[0]++;
		} else {
			const idSoundSample *firstSample = chan->leadinSample;
			sndPart_t parts[2] = { PartOf( firstSample ) };
			int offset = 0;
			if ( a.next ) {
				parts[1] = PartOf( a.next );
			} else {
				parts[1].bytes = 0;
			}
			if ( !chan->triggered ) {
				offset = ( (int)( (long long)a.elapsed * firstSample->rate / PRIMARYFREQ ) / 2 ) & ~2047;
				if ( offset >= parts[0].bytes ) {
					if ( !parts[1].bytes ) {
						continue;
					}
					offset = ( offset - parts[0].bytes ) % parts[1].bytes & ~2047;
					parts[0] = parts[1];
				}
			}
			chan->waiting = true;
			SndHw_Stream( v, parts, offset, a.rate, a.volume, a.pan );
			sndStats[1]++;
		}
		voices[v].chan = chan;
		voices[v].sample = a.sample;
		voices[v].start = chan->trigger44kHzTime;
		voices[v].volume = a.volume;
		voices[v].pan = a.pan;
		voices[v].rate = a.rate;
		chan->voice = v;
	}
}

int DC_Loudness( idSoundSample *sample, int offset44kHz ) {
	if ( !soundSystemLocal.soundCache->Use( sample ) ) {
		return 90;		// not here yet: neither dark nor glaring
	}
	return SndHw_Byte( sample->data + offset44kHz / 1024 );
}

/*
===============================================================================

	idSoundChannel

===============================================================================
*/

idSoundChannel::idSoundChannel( void ) {
	voice = -1;
	Clear();
}

idSoundChannel::~idSoundChannel( void ) {
	ALStop();
}

void idSoundChannel::Clear( void ) {
	ALStop();
	Stop();
	soundShader = NULL;
	lastVolume = 0.0f;
	triggerChannel = SCHANNEL_ANY;
	channelFade.Clear();
	diversity = 0.0f;
	leadinSample = NULL;
	trigger44kHzTime = 0;
	triggerGame44kHzTime = 0;
	stopped = false;
	memset( &parms, 0, sizeof( parms ) );
	triggered = false;
	paused = false;
	waiting = false;
	disallowSlow = false;
}

void idSoundChannel::Start( void ) {
	triggerState = true;
}

void idSoundChannel::Stop( void ) {
	triggerState = false;
	stopped = true;
}

void idSoundChannel::ALStop( void ) {
	if ( voice >= 0 && voices[voice].chan == this ) {
		StopVoice( voice );
	}
	voice = -1;
}

/*
===============================================================================

	idSoundSystemLocal

===============================================================================
*/

static void ListSounds_f( const idCmdArgs &args ) {
	if ( soundSystemLocal.soundCache ) {
		soundSystemLocal.soundCache->Print();
	}
	common->Printf( "[DC] voices: %d started, %d streams, %d frames without a voice, longest wait %d ms\n",
					sndStats[0], sndStats[1], sndStats[2], sndStats[3] * 10 / 441 );
}

static void TestSound_f( const idCmdArgs &args ) {
	if ( args.Argc() == 2 && soundSystemLocal.currentSoundWorld ) {
		soundSystemLocal.currentSoundWorld->PlayShaderDirectly( args.Argv( 1 ) );
	}
}

void idSoundSystemLocal::Init() {
	isInitialized = false;
	muted = false;
	shutdown = false;
	currentSoundWorld = NULL;
	soundCache = NULL;
	olddwCurrentWritePos = 0;
	buffers = 0;
	CurrentSoundTime = 0;
	nextWriteBlock = 0xffffffff;
	for ( int i = -600; i < 600; i++ ) {
		volumesDB[i + 600] = pow( 2.0f, i * 0.1f * ( 1.0f / 6.0f ) );
	}
	if ( !s_noSound.GetBool() ) {
		idFile *f = fileSystem->OpenFileRead( "dcsound.bnk" );
		if ( f ) {
			const idStr path = f->GetFullPath();
			fileSystem->CloseFile( f );
			const int count = SndHw_Open( path );
			if ( count > 0 ) {
				soundCache = new idSoundCache( count );
				isInitialized = true;
			}
		}
		common->Printf( "[DC] sound: %s\n", isInitialized ? "ready" : "no dcsound.bnk, silent" );
	}
	cmdSystem->AddCommand( "listSounds", ListSounds_f, CMD_FL_SOUND, "sounds in memory" );
	cmdSystem->AddCommand( "testSound", TestSound_f, CMD_FL_SOUND | CMD_FL_CHEAT, "tests a sound", idCmdSystem::ArgCompletion_SoundName );
}

void idSoundSystemLocal::Shutdown() {
	if ( isInitialized ) {
		isInitialized = false;
		StopVoices();
		SndHw_Shutdown();
		delete soundCache;
		soundCache = NULL;
	}
}

bool idSoundSystemLocal::InitHW() {
	return isInitialized;
}

bool idSoundSystemLocal::ShutdownHW() {
	StopVoices();
	return true;
}

int idSoundSystemLocal::AsyncMix( int soundTime, float *mixBuffer ) {
	return 0;
}

int idSoundSystemLocal::AsyncUpdate( int inTime ) {
	return AsyncUpdateWrite( inTime );
}

// once a frame from the main thread
int idSoundSystemLocal::AsyncUpdateWrite( int inTime ) {
	if ( !isInitialized ) {
		return 0;
	}
	CurrentSoundTime = (int)( (long long)inTime * 441 / 10 & 0x7ffffff8 );

	numAudible = 0;
	if ( !muted && currentSoundWorld && !currentSoundWorld->IsPaused() ) {
		currentSoundWorld->MixLoop( CurrentSoundTime, 2, NULL );
	}
	PlayVoices();
	soundCache->LoadAhead();
	return 0;
}

cinData_t idSoundSystemLocal::ImageForTime( const int milliseconds, const bool waveform ) {
	cinData_t ret;
	memset( &ret, 0, sizeof( ret ) );
	return ret;
}

int idSoundSystemLocal::GetSoundDecoderInfo( int index, soundDecoderInfo_t &decoderInfo ) {
	return -1;
}

void idSoundSystemLocal::BeginLevelLoad() {
}

void idSoundSystemLocal::EndLevelLoad( const char *mapstring ) {
	if ( isInitialized ) {
		soundCache->Print();
	}
}

void idSoundSystemLocal::PrintMemInfo( MemInfo_t *mi ) {
}

int idSoundSystemLocal::IsEFXAvailable( void ) {
	return -1;
}
