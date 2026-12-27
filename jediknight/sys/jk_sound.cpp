/* The sound of the engine: which voice plays what, how loud and where. The sounds are in sound.bnk
   (tools/jkdata/sounds.py), as many of them as there is room for in the 2 MB of the sound chip.
   Replaces code/client/snd_dma.cpp. GPL-2.0-or-later. */
#include "client/client.h"
#include "client/snd_local.h"
#include "client/snd_music.h"
#include "jk_local.h"
#include "jk_stream.h"

typedef struct {
	uint32_t hash, offset, samples;
	uint16_t rate, stream;
} fileSound_t;
typedef struct {
	uint32_t at;                    /* 0: not in the sound chip */
	int used;                       /* time */
	volatile bool ready;
	uint8_t wanted;
} state_t;
typedef struct {
	int sound;                      /* 0: free, else handle */
	int start, end;                 /* time */
	int entity, volume, pan, waits;
	short channel, master;
	bool fixed, loops, wanted, plays;
	vec3_t at;
} voice_t;

enum { VOICES = 40 };
int s_entityWavVol[MAX_GENTITIES];
qboolean s_soundMuted, s_soundStarted, gbInsideLoadSound;
cvar_t *s_initsound, *s_debugdynamic;          /* the second for snd_music.cpp */
static cvar_t *s_volume, *s_volumeVoice, *s_musicVolume;
static fileSound_t *files;
static state_t *states;
static int count, now;
static voice_t voices[VOICES];
static short places[MAX_GENTITIES][3];
static char bankName[] = JK_BASEPATH "/demo/sound.bnk";

static struct {
	vec3_t at, right;
	int entity;
} ears[JK_PADS];
static int listeners = 1;

static uint32_t Hash( const char *name ) {
	const char *end = strrchr( name, '.' );
	if ( !end || strchr( end, '/' ) || strchr( end, '\\' ) ) end = name + strlen( name );
	uint32_t h = 0x811c9dc5;
	for ( ; name < end; name++ ) h = ( h ^ (uint8_t)( *name == '\\' ? '/' : tolower( *name ) ) ) * 0x01000193;
	return h;
}

static int Find( const char *name ) {
	uint32_t hash = Hash( name );
	int low = 0, high = count;
	while ( low < high ) {
		int middle = ( low + high ) / 2;
		if ( files[middle].hash < hash ) low = middle + 1; else high = middle;
	}
	return low < count && files[low].hash == hash ? low + 1 : 0;
}

static int Lips( const fileSound_t &f ) { return ( f.samples * 20 / f.rate + 1 + 31 ) & ~31; }

static void Clear( voice_t &v ) {
	if ( !v.sound ) return;
	if ( files[v.sound - 1].stream ) JKS_Stop( JK_SPEECH );
	else if ( v.plays ) JKS_Quiet( &v - voices );
	v.sound = 0;
	v.plays = false;
}

/* Gets the sound into the sound chip some time later. With `force` others may have to go. */
static void Fetch( int h, bool force ) {
	state_t &s = states[h - 1];
	const fileSound_t &f = files[h - 1];
	if ( s.at || f.stream ) return;
	int bytes = Lips( f ) + f.samples / 2;
	while ( !( s.at = JKS_Room( bytes ) ) ) {
		int oldest = -1;
		if ( !force ) return;
		for ( int i = 0; i < count; i++ ) {
			bool busy = !states[i].at || !states[i].ready;
			for ( int k = 0; k < VOICES && !busy; k++ ) busy = voices[k].sound == i + 1;
			if ( !busy && ( oldest < 0 || states[i].used < states[oldest].used ) ) oldest = i;
		}
		if ( oldest < 0 ) return;
		JKS_Free( states[oldest].at );
		states[oldest].at = 0;
		states[oldest].ready = false;
	}
	s.ready = false;
	if ( !JKS_Load( f.offset, s.at, bytes, &s.ready ) ) {
		JKS_Free( s.at );
		s.at = 0;
	}
}

/* The sound chip adds all voices up and cuts off what is too loud: in a large fight all effects become quieter */
enum { ROOM = 380 };
static float room = 1;
/* as S_SpatializeOrigin(), for the one of the players who hears it best */
static void Mix( const voice_t &v, int &volume, int &pan ) {
	bool voice = v.channel == CHAN_VOICE || v.channel == CHAN_VOICE_ATTEN || v.channel == CHAN_VOICE_GLOBAL;
	float best = 0, side = 0;
	for ( int i = 0; i < listeners; i++ ) {
		vec3_t d;
		float loud = 1, where = 0;
		if ( v.fixed || v.entity != ears[i].entity ) {
			if ( v.fixed ) VectorSubtract( v.at, ears[i].at, d );
			else for ( int k = 0; k < 3; k++ ) d[k] = places[v.entity][k] - ears[i].at[k];
			float far = VectorNormalize( d ), less = 0.0008f;
			if ( v.channel == CHAN_VOICE ) far -= 256 * 3;
			else if ( v.channel == CHAN_LESS_ATTEN ) far -= 256 * 5;
			else if ( v.channel == CHAN_VOICE_ATTEN ) { far -= 256 * 1.35f; less = 0.004f; }
			else if ( v.channel == CHAN_VOICE_GLOBAL || v.channel == CHAN_ANNOUNCER ) far = 0;
			else far -= 256;
			if ( far > 0 ) loud = 1 - far * less;
			where = DotProduct( d, ears[i].right );
		}
		if ( loud > best ) { best = loud; side = where; }
	}
	volume = (int)( best * v.master * ( voice ? s_volumeVoice->value : s_volume->value * room ) );
	volume = Com_Clampi( 0, 255, volume );
	pan = v.channel == CHAN_VOICE_GLOBAL || listeners > 1 ? 128 : 128 + (int)( 110 * side );
}

static void Start( int h, int entity, int channel, const vec3_t at, int master, bool loops ) {
	if ( !s_soundStarted || s_soundMuted || h < 1 || h > count || entity < 0 || entity >= MAX_GENTITIES ) return;
	const fileSound_t &f = files[h - 1];
	bool voice = channel == CHAN_VOICE || channel == CHAN_VOICE_ATTEN || channel == CHAN_VOICE_GLOBAL;
	voice_t w = {};
	w.sound = h;
	w.entity = entity;
	w.channel = channel;
	w.master = master;
	w.loops = loops;
	w.wanted = true;
	if ( ( w.fixed = at != NULL ) ) VectorCopy( at, w.at );
	Mix( w, w.volume, w.pan );
	int best = -1, quietest = 1000;
	for ( int i = 0; i < VOICES; i++ ) {
		voice_t &v = voices[i];
		if ( v.sound && !loops && !v.loops && v.entity == entity && channel != CHAN_AUTO && channel != CHAN_LESS_ATTEN && channel != CHAN_AMBIENT ) {
			bool other = v.channel == CHAN_VOICE || v.channel == CHAN_VOICE_ATTEN || v.channel == CHAN_VOICE_GLOBAL;
			if ( v.channel == channel || ( voice && other ) ) Clear( v );
		}
		if ( v.sound && f.stream && files[v.sound - 1].stream ) Clear( v );
		if ( !v.sound ) {
			if ( quietest >= 0 ) { best = i; quietest = -1; }
		} else if ( v.volume < quietest ) { best = i; quietest = v.volume; }
	}
	if ( getenv( "JK_SOUNDLOG" ) && !loops ) printf( "[JK] sound %d of %d, channel %d, volume %d, pan %d\n", h, entity, channel, w.volume, w.pan );
	/* scripts wait for the end of what is said, so that is played even where nobody hears it */
	if ( ( w.volume < 2 && !voice ) || quietest > w.volume ) return;
	Clear( voices[best] );
	voice_t &v = voices[best];
	v = w;
	v.start = v.waits = now;
	v.end = now + (int)( f.samples * 1000.f / f.rate ) + 20;
	states[h - 1].used = now;
	if ( f.stream ) {
		JKS_Start( JK_SPEECH, bankName, f.offset, 0, false, v.volume, false );
		v.plays = true;
	} else {
		Fetch( h, true );
	}
	if ( voice ) s_entityWavVol[entity] = -1;
}

void S_Init( void ) {
	struct { char mark[4]; int count; } head;
	s_initsound = Cvar_Get( "s_initsound", "1", 0 );
	s_debugdynamic = Cvar_Get( "s_debugdynamic", "0", 0 );
	s_volume = Cvar_Get( "s_volume", "0.7", CVAR_ARCHIVE );
	s_volumeVoice = Cvar_Get( "s_volumeVoice", "0.9", CVAR_ARCHIVE );
	s_musicVolume = Cvar_Get( "s_musicvolume", "0.4", CVAR_ARCHIVE );
	if ( s_soundStarted || !s_initsound->integer ) return;
	FILE *f = fopen( bankName, "rb" );
	if ( f && fread( &head, sizeof( head ), 1, f ) == 1 && !memcmp( head.mark, "JKSB", 4 ) ) {
		files = (fileSound_t *)malloc( head.count * sizeof( *files ) );
		states = (state_t *)calloc( head.count, sizeof( *states ) );
		if ( files && states && fread( files, sizeof( *files ), head.count, f ) == (size_t)head.count && JKS_Init( bankName ) ) {
			count = head.count;
			s_soundStarted = qtrue;
		}
	}
	if ( f ) fclose( f );
	printf( "[JK] %d sounds\n", count );
}
void S_Shutdown( void ) { S_StopAllSounds(); }

sfxHandle_t S_RegisterSound( const char *name ) {
	if ( !name || !name[0] ) return 0;
	int h = Find( name );
	if ( !h ) {
		if ( getenv( "JK_SOUNDLOG" ) ) printf( "[JK] no sound %s\n", name );
		return 0;
	}
	/* those of the fights have to be there at once, the others come when they are needed */
	if ( !Q_stricmpn( name, "sound/weapons", 13 ) || !Q_stricmpn( name, "sound/player", 12 ) || !Q_stricmpn( name, "sound/effects", 13 ) ) states[h - 1].wanted = 1;
	return h;
}
void S_BeginRegistration( void ) { s_soundMuted = qfalse; }
void S_DisableSounds( void ) { S_StopAllSounds(); }
void S_ReloadAllUsedSounds( void ) { }
qboolean SND_RegisterAudio_LevelLoadEnd( qboolean all ) { return qfalse; }
int SND_FreeOldestSound( void ) { return 0; }

void S_StartSound( const vec3_t origin, int ent, soundChannel_t chan, sfxHandle_t h ) { Start( h, ent, chan, origin, 255, false ); }
void S_StartAmbientSound( const vec3_t origin, int ent, unsigned char volume, sfxHandle_t h ) { Start( h, ent, CHAN_AMBIENT, origin, volume, false ); }
void S_StartLocalSound( sfxHandle_t h, int chan ) { Start( h, ears[0].entity, chan, NULL, 255, false ); }
void S_StartLocalLoopingSound( sfxHandle_t h ) { S_AddLoopingSound( ears[0].entity, ears[0].at, vec3_origin, h, CHAN_AUTO ); }

static void Loop( int ent, const vec3_t origin, int volume, sfxHandle_t h, int chan ) {
	if ( h < 1 || h > count || files[h - 1].stream || !volume ) return;
	voice_t *same = NULL;
	for ( voice_t &v : voices ) {
		if ( v.sound != h || !v.loops ) continue;
		if ( v.entity == ent && !v.wanted ) { same = &v; break; }
		/* the same sound from several places at once is one voice, at the nearest one */
		if ( v.wanted ) {
			if ( DistanceSquared( origin, ears[0].at ) < DistanceSquared( v.at, ears[0].at ) ) { VectorCopy( origin, v.at ); v.master = volume; }
			return;
		}
		same = &v;
	}
	if ( !same ) { Start( h, ent, chan, origin, volume, true ); return; }
	same->wanted = true;
	same->entity = ent;
	same->master = volume;
	same->channel = chan;
	VectorCopy( origin, same->at );
}
void S_AddLoopingSound( int ent, const vec3_t origin, const vec3_t velocity, sfxHandle_t h, soundChannel_t chan ) { Loop( ent, origin, 255, h, chan ); }
void S_AddAmbientLoopingSound( const vec3_t origin, unsigned char volume, sfxHandle_t h ) { Loop( 0, origin, volume, h, CHAN_AMBIENT ); }
void S_ClearLoopingSounds( void ) { for ( voice_t &v : voices ) if ( v.loops ) v.wanted = false; }

float S_GetSampleLengthInMilliSeconds( sfxHandle_t h ) {
	if ( !s_soundStarted ) return 512 * 1000;
	return h < 1 || h > count ? 0 : files[h - 1].samples * 1000.f / files[h - 1].rate;
}
void S_StopSounds( void ) {
	for ( voice_t &v : voices ) Clear( v );
	memset( s_entityWavVol, 0, sizeof( s_entityWavVol ) );
}
void S_ClearSoundBuffer( void ) { }
void S_UpdateEntityPosition( int ent, const vec3_t origin ) {
	if ( ent < 0 || ent >= MAX_GENTITIES ) return;
	for ( int k = 0; k < 3; k++ ) places[ent][k] = (short)origin[k];
}

/* the other players of the split screen */
void JK_Ears( int player, int players, int ent, const vec3_t origin, vec3_t axis[3] ) {
	listeners = players;
	ears[player].entity = ent;
	VectorCopy( origin, ears[player].at );
	VectorScale( axis[1], -1, ears[player].right );
}
void S_Respatialize( int ent, const vec3_t origin, vec3_t axis[3], qboolean inwater ) { JK_Ears( 0, listeners, ent, origin, axis ); }

/* ---- music. That of most levels follows the fights: ext_data/dms.dat says which pieces belong together
   and where one can go over into the other, client/snd_music.cpp reads it. */
static char intro[MAX_QPATH], loop[MAX_QPATH];
static struct {
	char name[MAX_QPATH];
	float volume;
	bool loops;
} pieces[2];
static int piece;                   /* the one that plays, the other one fades out */
static bool dynamic;
static MusicState_e state = eBGRNDTRACK_SILENCE, after;
static float afterFrom;

static const char *MusicFile( const char *name ) {
	static char path[MAX_QPATH + 16];
	char base[MAX_QPATH];
	COM_StripExtension( name, base, sizeof( base ) );
	Com_sprintf( path, sizeof( path ), JK_BASEPATH "/demo/%s.sad", base );
	Q_strlwr( path );
	return path;
}

qboolean S_FileExists( const char *name ) {
	if ( Q_stricmpn( name, "music/", 6 ) ) return (qboolean)( Find( name ) != 0 );
	FILE *f = fopen( MusicFile( name ), "rb" );
	if ( f ) fclose( f );
	return (qboolean)( f != NULL );
}

static void Piece( const char *name, float from, bool loops, bool fade ) {
	piece ^= 1;
	Q_strncpyz( pieces[piece].name, name, sizeof( pieces[piece].name ) );
	pieces[piece].volume = fade ? 0 : 1;
	pieces[piece].loops = loops;
	JKS_Start( piece, MusicFile( name ), 0, from, loops, fade ? 0 : (int)( 255 * s_musicVolume->value ), true );
}

static void Enter( MusicState_e to, float from, bool fade ) {
	state = to;
	const char *name = to == eBGRNDTRACK_SILENCE ? NULL : Music_GetFileNameForState( to );
	if ( name ) {
		Piece( name, from, to == eBGRNDTRACK_EXPLORE || to == eBGRNDTRACK_ACTION || to == eBGRNDTRACK_BOSS, fade );
	} else {
		piece ^= 1;
		pieces[piece].name[0] = 0;
		JKS_Stop( piece );
	}
}

extern qboolean Music_AllowedToTransition( float elapsed, MusicState_e state, MusicState_e *transition, float *entry );

static void Dynamic( void ) {
	int at = cl.gameState.stringOffsets[CS_DYNAMIC_MUSIC_STATE];
	const char *s = at ? cl.gameState.stringData + at : "";
	MusicState_e want = !Q_stricmpn( s, "silence", 7 ) ? eBGRNDTRACK_SILENCE : !Q_stricmpn( s, "action", 6 ) ? eBGRNDTRACK_ACTION :
		!Q_stricmpn( s, "boss", 4 ) ? eBGRNDTRACK_BOSS : !Q_stricmpn( s, "death", 5 ) ? eBGRNDTRACK_DEATH : eBGRNDTRACK_EXPLORE;
	float time = JKS_Time( piece ), length = JKS_Length( piece );
	if ( Music_StateIsTransition( state ) ) {
		if ( ( length > 0 && time > length - 1.f ) || JKS_State( piece ) == STREAM_OVER ) Enter( after, afterFrom, true );
		return;
	}
	if ( want == state || !Music_StateCanBeInterrupted( state, want ) ) return;
	if ( ( want == eBGRNDTRACK_BOSS || want == eBGRNDTRACK_DEATH ) && !Music_GetFileNameForState( want ) ) return;
	if ( want == eBGRNDTRACK_EXPLORE || want == eBGRNDTRACK_SILENCE ) {
		if ( state == eBGRNDTRACK_ACTION || state == eBGRNDTRACK_EXPLORE ) {
			MusicState_e through;
			float from = 0;
			if ( length > 0 && Music_AllowedToTransition( fmodf( time, length ), state, &through, &from ) ) {
				after = want;
				afterFrom = want == eBGRNDTRACK_EXPLORE ? from : 0;
				Enter( through, 0, true );
			}
			return;
		}
		Enter( want, 0, true );
	} else {
		bool quiet = state == eBGRNDTRACK_SILENCE;
		Enter( want, want == eBGRNDTRACK_ACTION && !quiet ? Music_GetRandomEntryTime( want ) : 0, quiet || want == eBGRNDTRACK_BOSS );
	}
}

void S_StopBackgroundTrack( void ) {
	JKS_Stop( 0 );
	JKS_Stop( 1 );
	pieces[0].name[0] = pieces[1].name[0] = 0;
	state = eBGRNDTRACK_SILENCE;
	dynamic = false;
}
void S_StartBackgroundTrack( const char *first, const char *then, qboolean cgameStart ) {
	if ( !s_soundStarted ) return;
	if ( !first ) first = "";
	if ( !then || !then[0] ) then = first;
	if ( first != intro ) Q_strncpyz( intro, first, sizeof( intro ) );
	if ( then != loop ) Q_strncpyz( loop, then, sizeof( loop ) );
	S_StopBackgroundTrack();
	if ( cgameStart ) return;                       /* comes again with the first picture */
	if ( strchr( intro, '/' ) && S_FileExists( intro ) ) {
		Piece( intro, 0, !Q_stricmp( intro, loop ) || !S_FileExists( loop ), false );
	} else if ( Music_DynamicDataAvailable( intro ) && Music_GetFileNameForState( eBGRNDTRACK_EXPLORE ) ) {
		dynamic = true;
		Enter( eBGRNDTRACK_EXPLORE, 0, true );
	}
}
void S_RestartMusic( void ) { if ( s_soundStarted ) S_StartBackgroundTrack( intro, loop, qfalse ); }
void S_StopAllSounds( void ) {
	S_StopBackgroundTrack();
	S_StopSounds();
}

static void Music( float seconds ) {
	if ( dynamic ) Dynamic();
	else if ( pieces[piece].name[0] && !pieces[piece].loops && JKS_State( piece ) == STREAM_OVER ) Piece( loop, 0, true, false );
	for ( int i = 0; i < 2; i++ ) {
		if ( !pieces[i].name[0] ) continue;
		float to = i == piece ? 1 : 0;
		if ( pieces[i].volume < to ) pieces[i].volume = Q_min( to, pieces[i].volume + seconds );
		else if ( pieces[i].volume > to ) pieces[i].volume = Q_max( to, pieces[i].volume - seconds );
		if ( i != piece && pieces[i].volume <= 0 ) {
			JKS_Stop( i );
			pieces[i].name[0] = 0;
		} else {
			JKS_Volume( i, Com_Clampi( 0, 255, (int)( 255 * s_musicVolume->value * pieces[i].volume ) ) );
		}
	}
}

/* ---- once a picture */
void S_Update( void ) {
	static int next;
	if ( !s_soundStarted ) return;
	int time = JKS_Now(), passed = Com_Clampi( 0, 200, time - now );
	now = time;
	memset( s_entityWavVol, 0, sizeof( s_entityWavVol ) );
	float sum = 0;
	for ( const voice_t &v : voices ) {
		if ( v.sound && v.plays && v.channel != CHAN_VOICE && v.channel != CHAN_VOICE_ATTEN && v.channel != CHAN_VOICE_GLOBAL ) sum += v.volume;
	}
	sum /= room;
	room = sum * room > ROOM ? ROOM / sum : Q_min( sum > ROOM ? ROOM / sum : 1.f, room + passed * 0.0005f );
	for ( int i = 0; i < VOICES; i++ ) {
		voice_t &v = voices[i];
		if ( !v.sound ) continue;
		const fileSound_t &f = files[v.sound - 1];
		state_t &s = states[v.sound - 1];
		int volume, pan;
		if ( v.loops ? !v.wanted : v.plays && ( f.stream ? JKS_State( JK_SPEECH ) == STREAM_OVER : now - v.end > 0 ) ) {
			Clear( v );
			continue;
		}
		Mix( v, volume, pan );
		s.used = now;
		if ( !v.plays ) {
			if ( !s.at ) Fetch( v.sound, true );
			if ( s.at && s.ready ) {
				/* a shot that comes much too late is none */
				if ( !v.loops && now - v.waits > 700 && v.channel != CHAN_VOICE && v.channel != CHAN_VOICE_ATTEN && v.channel != CHAN_VOICE_GLOBAL ) {
					Clear( v );
					continue;
				}
				v.volume = volume;
				v.pan = pan;
				v.start = now;
				v.end = now + (int)( f.samples * 1000.f / f.rate ) + 20;
				v.plays = true;
				JKS_Channel( i, s.at + Lips( f ), f.samples, f.rate, v.loops, volume, pan );
			} else if ( now - v.waits > 4000 ) {
				Clear( v );
				continue;
			}
		} else if ( volume != v.volume || abs( pan - v.pan ) > 3 ) {
			v.volume = volume;
			v.pan = pan;
			if ( f.stream ) JKS_Volume( JK_SPEECH, volume );
			else JKS_Mix( i, volume, pan );
		}
		if ( v.channel == CHAN_VOICE || v.channel == CHAN_VOICE_ATTEN || v.channel == CHAN_VOICE_GLOBAL ) {
			int loud = -1;
			if ( v.plays ) loud = f.stream ? JKS_Loudness( JK_SPEECH ) : JKS_Byte( s.at + Q_min( ( now - v.start ) / 50, (int)( f.samples * 20 / f.rate ) ) );
			s_entityWavVol[v.entity] = loud ? loud : -1;
		}
	}
	Music( passed * 0.001f );
	/* one of those that will be needed */
	for ( int i = 0; i < 32 && count; i++ ) {
		next = ( next + 1 ) % count;
		if ( !states[next].wanted ) continue;
		states[next].wanted = 0;
		states[next].used = now;
		Fetch( next + 1, false );
		break;
	}
}
