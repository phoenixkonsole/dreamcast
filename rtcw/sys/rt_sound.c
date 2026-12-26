/* Sound: every sound has a channel of the sound chip, nothing is mixed by the main processor.
 * The samples (ADPCM, made by tools/convert.py) stay in the memory of the chip. This replaces
 * snd_dma.c, snd_mem.c and snd_mix.c of the engine. GPL-3.0-or-later.
 *
 * A channel plays at most 65504 samples. Longer sounds, and the music, go round and round in a small
 * ring in the memory of the chip, that RT_SoundFeed() fills; it runs in a thread of its own. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
#include "rt_local.h"
#include "rt_chip.h"

#define SOUNDS 640
#define HASH 128
#define VOICES 48               /* channels 2 to 49 of the chip, the music has 0 and 1 */
#define SIMPLE 65504
#define RINGS 6
#define RING 8192               /* bytes: 0.74 seconds with 22 kHz, 1.5 with 11 */
#define BLOCK 4096              /* music: bytes for one side */
#define TUNE ( 6 * BLOCK )      /* bytes for each side: 2.2 seconds */
#define NEAR 0.064f             /* full volume up to this part of the range */
#ifndef SOUND_RANGE_DEFAULT
#define SOUND_RANGE_DEFAULT 1250
#endif

typedef struct snd_s {
	char name[MAX_QPATH];
	struct snd_s *next;             /* same hash */
	struct snd_s *after;            /* next one in the memory of the chip */
	int at, size;                   /* where, 0 = not there */
	int data;                       /* start of the samples, from at */
	int samples, rate, mouth;
	int used;                       /* time it was played */
	short level;                    /* number of the level that wants it */
	byte missing, late;
	byte stamp;                     /* loops: the last picture it was heard in */
	float left, right;
} snd_t;
typedef struct {
	snd_t *sound;                   /* NULL = free */
	int start, end;                 /* time; end is for sounds that are played once */
	int entity, channel, flags;
	qboolean loop, fixed, full;
	vec3_t origin;
	int volume, pan;                /* what the chip knows */
	int ring;                       /* -1 = plays straight from its place */
	int written, last;              /* ring: bytes that were written; last position in the ring */
	unsigned heard;                 /* ring: bytes that were played */
} voice_t;
typedef struct {
	vec3_t origin;
	snd_t *sound;
	float range;
	short volume;
	byte active, once;
} loop_t;

unsigned char s_entityTalkAmplitude[MAX_CLIENTS];      /* belongs to the interface of the engine */
static snd_t sounds[SOUNDS], *hash[HASH], *first;
static int count, level, base, memory;
static voice_t voices[VOICES];
static loop_t loops[MAX_GENTITIES];
static byte ringUsed[RINGS];
static int ringBase, tuneBase;
static qboolean started, muted;
static byte picture;
static int listener;
static vec3_t ear, axis[3];
static byte part[BLOCK * 2] __attribute__( ( aligned( 32 ) ) );         /* the game loads with this */
static byte carry[RING / 4 + 32] __attribute__( ( aligned( 32 ) ) );         /* the thread fills rings with this */
int rt_soundLoads, rt_soundLate, rt_soundDropped;       /* for the log */

/* ---- volume */
typedef struct { float from, to; int start, time; } fade_t;
static fade_t all = { 1, 1 }, tuneFade = { 1, 1 };
static float Fade_Now( const fade_t *f ) {
	int t = RT_ChipTime() - f->start;
	return t >= f->time ? f->to : f->from + ( f->to - f->from ) * t / f->time;
}
static void Fade_To( fade_t *f, float to, int time ) {
	f->from = Fade_Now( f );
	f->to = to;
	f->start = RT_ChipTime();
	f->time = time > 0 ? time : 0;
}
/* The chip knows one volume (255 = as it is) and by how many steps of 3 dB one side is quieter. */
static void Level( float left, float right, int *volume, int *pan ) {
	float loud = left > right ? left : right, quiet = left > right ? right : left;
	float whole = s_muted->integer ? 0 : 255 * loud * s_volume->value * Fade_Now( &all );
	int steps = 0;
	while ( steps < 15 && quiet < loud * 0.841f ) {     /* 1.5 dB: half a step */
		quiet *= 1.4125f;
		steps++;
	}
	*volume = whole > 255 ? 255 : whole < 0 ? 0 : whole;
	*pan = left > right ? 127 - steps * 8 : 128 + steps * 8;
}
static void Place( const vec3_t origin, float loud, float range, float *left, float *right ) {
	vec3_t to;
	float distance, side;
	VectorSubtract( origin, ear, to );
	distance = VectorNormalize( to ) - range * NEAR;
	loud *= distance <= 0 ? 1 : 1 - distance / range;
	if ( loud <= 0 ) {
		*left = *right = 0;
		return;
	}
	side = DotProduct( to, axis[1] );           /* 1 = left; behind a wall of the head is not silence */
	*left = loud * ( side >= 0 ? 1 : 1 + side * 0.85f );
	*right = loud * ( side <= 0 ? 1 : 1 - side * 0.85f );
}

/* ---- voices */
static void Voice_Stop( voice_t *v ) {
	if ( v->sound ) {
		RT_ChipStop( 2 + ( v - voices ) );
		if ( v->ring >= 0 ) {
			ringUsed[v->ring] = 0;
		}
		v->sound = NULL;
	}
}
/* Copies the next bytes of a long sound into its ring. Behind the end there is silence. */
static void Ring_Fill( voice_t *v, int bytes ) {
	static byte again[RING / 4] __attribute__( ( aligned( 32 ) ) );
	const snd_t *s = v->sound;
	int size = ( s->samples + 1 ) / 2, ring = ringBase + v->ring * RING, from, to, n, have, skip;
	for ( ; bytes > 0; bytes -= n, v->written += n ) {
		from = v->loop ? v->written % size : v->written;
		to = v->written % RING;
		n = RING - to < bytes ? RING - to : bytes;
		if ( n > RING / 4 ) { n = RING / 4; }
		have = size - from < n ? size - from : n;
		if ( have > 0 ) {           /* the chip gives 4 bytes at a time */
			skip = from & 3;
			RT_ChipGet( s->at + s->data + from - skip, carry, ( have + skip + 3 ) & ~3 );
			memmove( carry, carry + skip, have );
		} else {
			have = 0;
		}
		if ( have < n && v->loop ) {
			RT_ChipGet( s->at + s->data, again, ( n - have + 3 ) & ~3 );
			memcpy( carry + have, again, n - have );
		} else if ( have < n ) {
			memset( carry + have, 0x80, n - have );
		}
		RT_ChipPut( ring + to, carry, n );
	}
}
static qboolean Voice_Start( voice_t *v, snd_t *s, float left, float right ) {
	int ch = 2 + ( v - voices ), now = RT_ChipTime();
	Level( left, right, &v->volume, &v->pan );
	v->ring = -1;
	if ( s->samples > SIMPLE ) {
		int i;
		for ( i = 0; i < RINGS && ringUsed[i]; i++ ) { }
		if ( i == RINGS ) {
			rt_soundDropped++;
			return qfalse;
		}
		v->ring = i;
		ringUsed[i] = 1;
		v->written = v->last = v->heard = 0;
	}
	v->sound = s;
	v->start = now;
	v->end = now + (int)( s->samples * 1000.0f / s->rate ) + 40;
	s->used = now;
	if ( v->ring >= 0 ) {
		Ring_Fill( v, RING );
		RT_ChipPlay( ch, ringBase + v->ring * RING, RING * 2, CHIP_RING, s->rate, v->volume, v->pan );
	} else {
		RT_ChipPlay( ch, s->at + s->data, s->samples, v->loop ? CHIP_LOOP : CHIP_ONCE, s->rate, v->volume, v->pan );
	}
	return qtrue;
}
static void Voice_Volume( voice_t *v, float left, float right ) {
	int volume, pan;
	Level( left, right, &volume, &pan );
	if ( volume != v->volume || pan != v->pan ) {
		v->volume = volume;
		v->pan = pan;
		RT_ChipSet( 2 + ( v - voices ), volume, pan );
	}
}

/* ---- the memory of the chip */
static void Sound_Forget( snd_t *s ) {
	snd_t **p;
	int i;
	for ( i = 0; i < VOICES; i++ ) {
		if ( voices[i].sound == s ) {
			Voice_Stop( &voices[i] );
		}
	}
	for ( p = &first; *p; p = &( *p )->after ) {
		if ( *p == s ) {
			*p = s->after;
			break;
		}
	}
	s->size = 0;
}
static qboolean Sound_Busy( const snd_t *s ) {
	int i;
	for ( i = 0; i < VOICES; i++ ) {
		if ( voices[i].sound == s ) {
			return qtrue;
		}
	}
	return qfalse;
}
/* Finds a place. If there is none: throws out neighbours, those that nobody has heard for the longest
 * time. While a level is loaded (loading) only sounds of other levels have to go. */
static qboolean Sound_Place( snd_t *s, int size, qboolean loading ) {
	snd_t *before, *bestBefore = NULL, *n;
	int bestAge = 0x7fffffff, bestAt = -1;
	for ( before = NULL; ; before = before ? before->after : first ) {
		int at = before ? before->at + before->size : base, age = 0;
		for ( n = before ? before->after : first; ( n ? n->at : base + memory ) - at < size; n = n->after ) {
			int a;
			if ( !n || Sound_Busy( n ) || ( loading && n->level == level ) ) {
				age = 0x7fffffff;
				break;
			}
			a = n->level == level ? n->used + 1 : 0;
			if ( a > age ) {
				age = a;
			}
		}
		if ( age < bestAge ) {
			bestAge = age;
			bestAt = at;
			bestBefore = before;
			if ( !age && n && n == ( before ? before->after : first ) ) {
				break;          /* free anyway */
			}
		}
		if ( before ? !before->after : !first ) {
			break;
		}
	}
	if ( bestAt < 0 ) {
		return qfalse;
	}
	while ( ( n = bestBefore ? bestBefore->after : first ) && n->at < bestAt + size ) {
		Sound_Forget( n );
	}
	s->at = bestAt;
	s->size = size;
	s->after = n;
	*( bestBefore ? &bestBefore->after : &first ) = s;
	return qtrue;
}
typedef struct { char id[4]; unsigned short rate; byte channels, late; int samples, mouth, zero[4]; } head_t;
static fileHandle_t Sound_Open( const char *name, head_t *h ) {
	char file[MAX_QPATH];
	fileHandle_t f;
	Q_strncpyz( file, name, sizeof( file ) );
	COM_DefaultExtension( file, sizeof( file ), ".wav" );
	if ( FS_FOpenFileRead( file, &f, qtrue ) <= 0 || !f ) {
		return 0;
	}
	if ( FS_Read( h, sizeof( *h ), f ) != sizeof( *h ) || memcmp( h->id, "RTSD", 4 ) ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: %s is not from this converter\n", file );
		FS_FCloseFile( f );
		return 0;
	}
	return f;
}
static qboolean Sound_Load( snd_t *s, qboolean loading ) {
	head_t h;
	fileHandle_t f;
	int size, at, n;
	if ( s->size ) {
		return qtrue;
	}
	if ( s->missing || ( loading && s->late ) || !( f = Sound_Open( s->name, &h ) ) ) {
		s->missing |= !s->late;
		return qfalse;
	}
	s->rate = h.rate;
	s->samples = h.samples;
	s->mouth = h.mouth;
	s->late = h.late;
	s->data = ( h.mouth + 31 ) & ~31;
	size = s->data + ( ( ( h.samples + 1 ) / 2 + 31 ) & ~31 );
	if ( loading && s->late ) {
		FS_FCloseFile( f );
		return qtrue;
	}
	RT_ChipLock();
	n = Sound_Place( s, size, loading );
	RT_ChipUnlock();
	if ( n ) {
		for ( at = 0; at < size; at += n ) {
			n = size - at < (int)sizeof( part ) ? size - at : sizeof( part );
			FS_Read( part, n, f );
			RT_ChipPut( s->at + at, part, n );
		}
		if ( !loading ) {
			rt_soundLoads++;
		}
	}
	FS_FCloseFile( f );
	return s->size != 0;
}

/* ---- names */
static sfxHandle_t S_RT_Register( const char *name, qboolean compressed ) {
	unsigned h = 0;
	const char *p;
	snd_t *s;
	if ( !started || !name[0] || name[0] == '*' || strlen( name ) >= MAX_QPATH ) {
		return 0;
	}
	for ( p = name; *p; p++ ) {
		h = h * 31 + ( *p == '\\' ? '/' : tolower( *p ) );
	}
	for ( s = hash[h % HASH]; s; s = s->next ) {
		if ( !Q_stricmp( s->name, name ) ) {
			break;
		}
	}
	if ( !s ) {
		if ( count == SOUNDS ) {
			Com_Printf( S_COLOR_YELLOW "WARNING: too many sounds\n" );
			return 0;
		}
		s = &sounds[count++];
		Q_strncpyz( s->name, name, sizeof( s->name ) );
		s->next = hash[h % HASH];
		hash[h % HASH] = s;
	}
	if ( s->level != level ) {
		s->level = level;
		s->used = 0;
	}
	Sound_Load( s, qtrue );
	return s->missing ? 0 : s - sounds;
}
static void S_RT_BeginRegistration( void ) {
	muted = qfalse;
	level++;
	if ( !count ) {
		count = 1;              /* 0 is no sound */
		sounds[0].missing = 1;
	}
}

/* ---- start a sound */
static void S_RT_StartSoundEx( vec3_t origin, int entity, int channel, sfxHandle_t handle, int flags ) {
	snd_t *s;
	voice_t *v = NULL;
	int i, playing = 0, now = RT_ChipTime();
	float left = 1, right = 1;
	if ( !started || muted || handle < 0 || handle >= count || ( !origin && ( entity < 0 || entity >= MAX_GENTITIES ) ) ) {
		return;
	}
	s = &sounds[handle];
	if ( !handle && channel != CHAN_WEAPON ) {      /* none for a weapon ends that of the weapon */
		return;
	}
	for ( i = 0; i < VOICES; i++ ) {
		if ( voices[i].sound == s && !voices[i].loop && voices[i].entity == entity ) {
			if ( now - voices[i].start < 50 ) {
				return;
			}
			playing++;
		}
	}
	if ( playing > ( entity == listener ? 8 : 4 ) ) {
		return;
	}
	RT_ChipLock();
	for ( i = 0; i < VOICES; i++ ) {                /* what has to stop for it: rules of the original */
		voice_t *o = &voices[i];
		if ( o->sound && !o->loop && o->entity == entity && o->channel == channel ) {
			if ( ( flags & SND_CUTOFF_ALL ) || ( !( o->flags & SND_NOCUT ) &&
				 ( ( entity < MAX_CLIENTS && channel != CHAN_AUTO && channel != CHAN_WEAPON ) || ( o->flags & SND_OKTOCUT ) ||
				   ( ( flags & SND_CUTOFF ) && ( o->flags & SND_REQUESTCUT ) ) || ( o->sound == s && channel != CHAN_AUTO ) ) ) ) {
				Voice_Stop( o );
			}
		}
	}
	RT_ChipUnlock();
	if ( !handle ) {
		return;
	}
	if ( !Sound_Load( s, qfalse ) ) {
		return;
	}
	for ( i = 0; i < VOICES && voices[i].sound; i++ ) { }
	RT_ChipLock();
	if ( i < VOICES ) {
		v = &voices[i];
	} else {                                        /* the oldest of the others, never the own weapon */
		for ( i = 0; i < VOICES; i++ ) {
			if ( !voices[i].loop && voices[i].entity != listener && voices[i].channel != CHAN_ANNOUNCER && ( !v || voices[i].start < v->start ) ) {
				v = &voices[i];
			}
		}
		rt_soundDropped++;
		if ( !v ) {
			RT_ChipUnlock();
			return;
		}
		Voice_Stop( v );
	}
	v->loop = qfalse;
	v->entity = entity;
	v->channel = channel;
	v->flags = flags;
	v->fixed = origin != NULL;
	if ( origin ) {
		VectorCopy( origin, v->origin );
	}
	v->full = entity == listener && ( !origin || DistanceSquared( origin, ear ) <= THIRD_PERSON_THRESHOLD_SQ );
	if ( !v->full ) {
		Place( v->fixed ? v->origin : loops[entity].origin, 1, SOUND_RANGE_DEFAULT, &left, &right );
	}
	Voice_Start( v, s, left * 0.5f, right * 0.5f );
	RT_ChipUnlock();
}
static void S_RT_StartSound( vec3_t origin, int entity, int channel, sfxHandle_t handle ) {
	S_RT_StartSoundEx( origin, entity, channel, handle, 0 );
}
static void S_RT_StartLocalSound( sfxHandle_t handle, int channel ) {
	S_RT_StartSoundEx( NULL, listener, channel, handle, 0 );
}

/* ---- loops: the game says in every picture which there are */
static void S_RT_StopLoopingSound( int entity ) { loops[entity].active = loops[entity].once = 0; }
static void S_RT_ClearLoopingSounds( qboolean killall ) {
	int i;
	for ( i = 0; i < MAX_GENTITIES; i++ ) {
		if ( killall || loops[i].once ) {
			S_RT_StopLoopingSound( i );
		}
	}
}
static void Loop( int entity, const vec3_t origin, int range, sfxHandle_t handle, int volume, qboolean once ) {
	loop_t *l;
	if ( !started || muted || handle <= 0 || handle >= count || entity < 0 || entity >= MAX_GENTITIES ) {
		return;
	}
	l = &loops[entity];
	VectorCopy( origin, l->origin );
	l->range = range ? range : SOUND_RANGE_DEFAULT;
	l->sound = &sounds[handle];
	l->volume = volume > 255 ? 255 : volume;
	l->active = 1;
	l->once = once;
}
static void S_RT_AddLoopingSound( int entity, const vec3_t origin, const vec3_t velocity, const int range, sfxHandle_t handle, int volume ) {
	if ( clc.state == CA_ACTIVE && volume ) {
		Loop( entity, origin, range, handle, volume, qtrue );
	}
}
static void S_RT_AddRealLoopingSound( int entity, const vec3_t origin, const vec3_t velocity, const int range, sfxHandle_t handle ) {
	Loop( entity, origin, range, handle, loops[entity].volume, qfalse );
}
static void S_RT_UpdateEntityPosition( int entity, const vec3_t origin ) {
	if ( entity >= 0 && entity < MAX_GENTITIES ) {
		VectorCopy( origin, loops[entity].origin );
	}
}

/* ---- once per picture: volumes for the new place of the player */
static void S_RT_Respatialize( int entity, const vec3_t head, vec3_t view[3], int inwater ) {
	int i, now = RT_ChipTime();
	float left, right;
	if ( !started || muted ) {
		return;
	}
	listener = entity;
	VectorCopy( head, ear );
	AxisCopy( view, axis );
	if ( !++picture ) {
		picture = 1;
	}
	for ( i = 0; i < MAX_GENTITIES; i++ ) {         /* the same loop from several places is played once */
		loop_t *l = &loops[i];
		if ( !l->active ) {
			continue;
		}
		Place( l->origin, l->volume * ( 90.0f / 127 / 256 ), l->range, &left, &right );
		if ( left + right <= 0 ) {
			continue;
		}
		if ( l->sound->stamp != picture ) {
			l->sound->stamp = picture;
			l->sound->left = l->sound->right = 0;
		}
		l->sound->left += left;
		l->sound->right += right;
	}
	RT_ChipLock();
	for ( i = 0; i < VOICES; i++ ) {
		voice_t *v = &voices[i];
		if ( !v->sound ) {
			continue;
		}
		if ( v->loop ) {
			if ( v->sound->stamp == picture ) {
				Voice_Volume( v, v->sound->left * 0.5f, v->sound->right * 0.5f );
				v->sound->stamp = 0;            /* done */
				v->sound->used = v->end = now;
			} else if ( now - v->end > 400 ) {
				Voice_Stop( v );
			} else {
				Voice_Volume( v, 0, 0 );
			}
		} else if ( !v->full ) {
			Place( v->fixed ? v->origin : loops[v->entity].origin, 1, SOUND_RANGE_DEFAULT, &left, &right );
			Voice_Volume( v, left * 0.5f, right * 0.5f );
		} else {
			Voice_Volume( v, 0.5f, 0.5f );
		}
	}
	RT_ChipUnlock();
	for ( i = 0; i < MAX_GENTITIES; i++ ) {         /* loops that are heard for the first time */
		snd_t *s = loops[i].sound;
		if ( loops[i].active && s->stamp == picture ) {
			int n;
			s->stamp = 0;
			for ( n = 0; n < VOICES && voices[n].sound; n++ ) { }
			if ( n == VOICES || !Sound_Load( s, qfalse ) ) {
				continue;
			}
			RT_ChipLock();
			voices[n].loop = qtrue;
			voices[n].entity = -1;
			if ( Voice_Start( &voices[n], s, s->left * 0.5f, s->right * 0.5f ) ) {
				voices[n].end = now;
			}
			RT_ChipUnlock();
		}
	}
}

/* ---- music */
static struct {
	fileHandle_t file;
	char name[MAX_QPATH], loop[MAX_QPATH], queue[MAX_QPATH];
	qboolean hasQueue;
	int rate, sides, blocks, block;         /* blocks of the file, the next one */
	volatile int written;                   /* blocks that are in the ring since the start */
	volatile unsigned heard;                /* bytes */
	volatile int last, playing;
	int volume, start;
} tune;
static void Tune_Silence( void ) {
	RT_ChipLock();
	if ( tune.playing ) {
		RT_ChipStop( 0 );
		RT_ChipStop( 1 );
	}
	tune.playing = tune.written = tune.heard = tune.last = 0;
	RT_ChipUnlock();
}
static qboolean Tune_Open( const char *name ) {
	head_t h;
	if ( tune.file ) {
		FS_FCloseFile( tune.file );
	}
	Cvar_Set( "s_currentMusic", "" );
	if ( !( tune.file = Sound_Open( name, &h ) ) ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: couldn't open music file %s\n", name );
		return qfalse;
	}
	Q_strncpyz( tune.name, name, sizeof( tune.name ) );
	Cvar_Set( "s_currentMusic", tune.loop );            /* saved games keep the music */
	tune.rate = h.rate;
	tune.sides = h.channels;
	tune.blocks = ( ( h.samples + 1 ) / 2 + BLOCK - 1 ) / BLOCK;
	tune.block = 0;
	return qtrue;
}
static void S_RT_StopBackgroundTrack( void ) {
	if ( tune.file ) {
		FS_FCloseFile( tune.file );
		tune.file = 0;
	}
	tune.hasQueue = qfalse;
	Tune_Silence();
}
static void Tune_Start( const char *intro, const char *loop, int fade ) {
	S_RT_StopBackgroundTrack();
	if ( !intro[0] ) {
		return;
	}
	tuneFade.to = fade > 0 ? 0 : 1;
	tuneFade.time = 0;
	if ( fade > 0 ) {
		Fade_To( &tuneFade, 1, fade );
	}
	Q_strncpyz( tune.loop, loop, sizeof( tune.loop ) );
	Tune_Open( intro );
}
/* fade: milliseconds to get loud; -2: only when the music that plays now has become silent */
void RT_StartMusic( const char *intro, const char *loop, int fade ) {
	if ( !started ) {
		return;
	}
	intro = intro ? intro : "";
	loop = loop && loop[0] ? loop : intro;
	if ( fade == -2 && tune.file ) {
		Q_strncpyz( tune.queue, intro, sizeof( tune.queue ) );
		tune.hasQueue = qtrue;
	} else {
		Tune_Start( intro, loop, fade == -2 ? 0 : fade );
	}
}
static void S_RT_StartBackgroundTrack( const char *intro, const char *loop ) { RT_StartMusic( intro, loop, 0 ); }
static void S_RT_FadeStreamingSound( float to, int time, int which ) {
	if ( !which ) {
		Fade_To( &tuneFade, to, time );
	}
}
/* Reads ahead, one block for each side per picture (or more, if it is urgent). */
static void Tune_Update( void ) {
	float now = Fade_Now( &tuneFade );
	int volume, i;
	if ( !tune.file ) {
		return;
	}
	if ( tune.hasQueue && now <= 0 && tuneFade.to <= 0 ) {
		char next[MAX_QPATH];
		Q_strncpyz( next, tune.queue, sizeof( next ) );
		Tune_Start( next, next, 0 );
		if ( !tune.file ) {
			return;
		}
		now = 1;
	}
	volume = s_muted->integer ? 0 : 255 * now * s_musicVolume->value * s_volume->value * Fade_Now( &all );
	volume = volume > 255 ? 255 : volume < 0 ? 0 : volume;      /* the slider in the menu goes below 0 */
	if ( tune.playing && volume != tune.volume ) {
		RT_ChipLock();
		RT_ChipSet( 0, volume, tune.sides == 2 ? 0 : 128 );
		if ( tune.sides == 2 ) {
			RT_ChipSet( 1, volume, 255 );
		}
		RT_ChipUnlock();
	}
	tune.volume = volume;
	for ( i = 0; tune.written - (int)( tune.heard / BLOCK ) < TUNE / BLOCK - 1; i++ ) {
		int side, ahead = tune.written - tune.heard / BLOCK;
		if ( i && ahead >= 3 ) {
			break;
		}
		if ( tune.block == tune.blocks ) {      /* what waits, or the same again */
			if ( tune.hasQueue && tune.queue[0] ) {
				Q_strncpyz( tune.loop, tune.queue, sizeof( tune.loop ) );
			}
			tune.hasQueue = qfalse;
			if ( !Tune_Open( tune.loop ) ) {
				return;
			}
		}
		FS_Read( part, BLOCK * tune.sides, tune.file );
		tune.block++;
		for ( side = 0; side < tune.sides; side++ ) {
			RT_ChipPut( tuneBase + side * TUNE + tune.written % ( TUNE / BLOCK ) * BLOCK, part + side * BLOCK, BLOCK );
		}
		tune.written++;
		if ( !tune.playing && tune.written == 3 ) {
			RT_ChipLock();
			RT_ChipPair( tuneBase, tune.sides == 2 ? tuneBase + TUNE : 0, TUNE * 2, tune.rate, volume );
			tune.start = RT_ChipTime();
			tune.playing = 1;
			RT_ChipUnlock();
		}
	}
}

/* ---- the thread: every 40 ms. The place of a channel is that of the sound before for a moment. */
#define FRESH 30
static int Played( int ch, volatile int *last, int ring ) {
	int at = RT_ChipPos( ch ) / 2, n = at - *last;
	if ( n < 0 ) {
		n += ring;
	}
	*last = at;
	return n;
}
void RT_SoundFeed( void ) {
	int i;
	if ( !started ) {
		return;
	}
	RT_ChipLock();
	if ( tune.playing && RT_ChipTime() - tune.start > FRESH ) {
		tune.heard += Played( 0, &tune.last, TUNE );
		if ( (int)( tune.written * BLOCK - tune.heard ) < BLOCK / 4 ) {     /* the game is busy: silence, not the same again */
			RT_ChipStop( 0 );
			RT_ChipStop( 1 );
			tune.playing = tune.written = tune.heard = tune.last = 0;
			rt_soundLate++;
		}
	}
	for ( i = 0; i < VOICES; i++ ) {
		voice_t *v = &voices[i];
		if ( v->sound && !v->loop && RT_ChipTime() - v->end > 0 ) {
			Voice_Stop( v );
		} else if ( v->sound && v->ring >= 0 && RT_ChipTime() - v->start > FRESH ) {
			int room;
			v->heard += Played( 2 + i, &v->last, RING );
			room = v->heard + RING - v->written - 64;
			if ( room >= RING / 4 ) {
				Ring_Fill( v, room & ~31 );
			}
		}
	}
	RT_ChipUnlock();
}

/* ---- the rest */
static void S_RT_Update( void ) {
	int i;
	if ( !started || muted ) {
		return;
	}
	for ( i = 0; i < MAX_CLIENTS; i++ ) {
		s_entityTalkAmplitude[i] = 0;
	}
	for ( i = 0; i < VOICES; i++ ) {                /* the mouths */
		voice_t *v = &voices[i];
		if ( v->sound && !v->loop && v->channel == CHAN_VOICE && v->entity >= 0 && v->entity < MAX_CLIENTS ) {
			int at = ( RT_ChipTime() - v->start ) * 30 / 1000;
			if ( at >= 0 && at < v->sound->mouth ) {
				byte four[4] __attribute__( ( aligned( 4 ) ) );
				RT_ChipGet( v->sound->at + ( at & ~3 ), four, 4 );
				s_entityTalkAmplitude[v->entity] = four[at & 3];
			}
		}
	}
	Tune_Update();
}
static void S_RT_ClearSoundBuffer( void ) {
	int i;
	if ( !started ) {
		return;
	}
	S_RT_ClearLoopingSounds( qtrue );
	RT_ChipLock();
	for ( i = 0; i < VOICES; i++ ) {
		Voice_Stop( &voices[i] );
	}
	RT_ChipUnlock();
}
static void S_RT_StopAllSounds( void ) {
	if ( started ) {
		S_RT_StopBackgroundTrack();
		S_RT_ClearSoundBuffer();
	}
}
static void S_RT_DisableSounds( void ) {
	S_RT_StopAllSounds();
	muted = qtrue;
}
static void S_RT_FadeAllSounds( float to, int time ) { Fade_To( &all, to, time ); }
static int S_RT_GetVoiceAmplitude( int entity ) {
	return entity >= 0 && entity < MAX_CLIENTS ? s_entityTalkAmplitude[entity] * 2 : 0;
}
static void S_RT_SoundList( void ) {
	const snd_t *s;
	int sum = 0, n = 0;
	for ( s = first; s; s = s->after, n++ ) {
		Com_Printf( "%7d %6d %5d Hz %s%s\n", s->at - base, s->size, s->rate, s->name, s->level == level ? "" : " (old)" );
		sum += s->size;
	}
	Com_Printf( "%d sounds of %d, %d KB of %d KB\n", n, count - 1, sum / 1024, memory / 1024 );
}
void RT_SoundLog( void ) {
	int i, n = 0, l = 0;
	for ( i = 0; i < VOICES; i++ ) {
		if ( voices[i].sound ) {
			n++;
			l += voices[i].loop;
		}
	}
	printf( "[RT] sound: %d voices, %d of them loops; music %d; %d read while playing, %d dropped, %d times no music in time\n",
			n, l, tune.playing, rt_soundLoads, rt_soundDropped, rt_soundLate );
	rt_soundLoads = rt_soundDropped = rt_soundLate = 0;
}
static void S_RT_Shutdown( void ) {
	S_RT_StopAllSounds();
	started = qfalse;
	count = 0;
	first = NULL;
	memset( hash, 0, sizeof( hash ) );
	memset( sounds, 0, sizeof( sounds ) );
	RT_ChipShutdown();
}
static void Nothing_Raw( int a, int b, int c, int d, int e, const byte *f, float g, int h ) { }
static void Nothing_Stream( const char *a, const char *b, int c, int d, int e ) { }
static void Nothing_Entity( int a ) { }
static void Nothing( void ) { }

qboolean S_Base_Init( soundInterface_t *si ) {
	if ( !RT_ChipInit( &base, &memory ) ) {
		return qfalse;
	}
	tuneBase = base;
	ringBase = base + 2 * TUNE;
	base = ringBase + RINGS * RING;
	memory -= 2 * TUNE + RINGS * RING;
	printf( "[RT] %d KB of the sound memory are for sounds\n", memory / 1024 );
	AxisClear( axis );
	started = muted = qtrue;
	si->Shutdown = S_RT_Shutdown;
	si->StartSound = S_RT_StartSound;
	si->StartSoundEx = S_RT_StartSoundEx;
	si->StartLocalSound = S_RT_StartLocalSound;
	si->StartBackgroundTrack = S_RT_StartBackgroundTrack;
	si->StopBackgroundTrack = S_RT_StopBackgroundTrack;
	si->FadeStreamingSound = S_RT_FadeStreamingSound;
	si->FadeAllSounds = S_RT_FadeAllSounds;
	si->StartStreamingSound = Nothing_Stream;
	si->StopEntStreamingSound = Nothing_Entity;
	si->GetVoiceAmplitude = S_RT_GetVoiceAmplitude;
	si->RawSamples = Nothing_Raw;
	si->StopAllSounds = S_RT_StopAllSounds;
	si->ClearLoopingSounds = S_RT_ClearLoopingSounds;
	si->AddLoopingSound = S_RT_AddLoopingSound;
	si->AddRealLoopingSound = S_RT_AddRealLoopingSound;
	si->StopLoopingSound = S_RT_StopLoopingSound;
	si->Respatialize = S_RT_Respatialize;
	si->UpdateEntityPosition = S_RT_UpdateEntityPosition;
	si->Update = S_RT_Update;
	si->DisableSounds = S_RT_DisableSounds;
	si->BeginRegistration = S_RT_BeginRegistration;
	si->RegisterSound = S_RT_Register;
	si->ClearSoundBuffer = S_RT_ClearSoundBuffer;
	si->SoundInfo = Nothing;
	si->SoundList = S_RT_SoundList;
	return qtrue;
}
