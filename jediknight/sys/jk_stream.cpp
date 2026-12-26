/* Sound chip, and music and long speech from the disc. After sam/sys/sam_music.cpp and the sound of
   the other ports here. On a PC nothing is heard, but everything takes the same time. GPL-2.0-or-later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jk_stream.h"

enum { SIDE = 2048, BLOCK = 2 * SIDE, FIRST_VOICE = 2 * JK_STREAMS };

struct Header {
	char id[4];
	int rate, blocks;
};

#ifndef __DREAMCAST__
#include <time.h>

static struct Stream {
	int state, start;
	Header head;
	bool loop;
} streams[JK_STREAMS];
static FILE *bank;

int JKS_Now( void ) {
	struct timespec t;
	clock_gettime( CLOCK_MONOTONIC, &t );
	return int( t.tv_sec * 1000 + t.tv_nsec / 1000000 );
}
void JKS_Start( int n, const char *file, uint32_t offset, float seconds, bool loop, int volume, bool stereo ) {
	Stream &s = streams[n];
	FILE *f = fopen( file, "rb" );
	s.state = STREAM_OVER;
	if ( !f ) return;
	if ( !fseek( f, offset, SEEK_SET ) && fread( &s.head, sizeof( s.head ), 1, f ) == 1 && !memcmp( s.head.id, "SADS", 4 ) ) {
		s.state = STREAM_PLAYS;
		s.start = JKS_Now() - int( seconds * 1000 );
		s.loop = loop;
	}
	fclose( f );
	if ( getenv( "JK_SOUNDLOG" ) ) printf( "[JK] stream %d: %s+%u from %.1f s, volume %d\n", n, file, offset, seconds, volume );
}
void JKS_Stop( int n ) { streams[n].state = STREAM_FREE; }
void JKS_Volume( int n, int volume ) { }
int JKS_State( int n ) {
	if ( streams[n].state == STREAM_PLAYS && !streams[n].loop && JKS_Time( n ) > JKS_Length( n ) ) streams[n].state = STREAM_OVER;
	return streams[n].state;
}
float JKS_Time( int n ) { return ( JKS_Now() - streams[n].start ) * 0.001f; }
float JKS_Length( int n ) { return streams[n].head.rate ? streams[n].head.blocks * 2.f * SIDE / streams[n].head.rate : 0; }
int JKS_Loudness( int n ) { return streams[n].state == STREAM_PLAYS ? 2 : 0; }

static uint32_t room = 1600 * 1024, places[4096];
bool JKS_Init( const char *file ) { return ( bank = fopen( file, "rb" ) ) != NULL; }
uint32_t JKS_Room( int bytes ) {
	if ( uint32_t( bytes ) > room ) return 0;
	for ( int i = 1; i < 4096; i++ ) {
		if ( !places[i] ) {
			places[i] = bytes;
			room -= bytes;
			return i;
		}
	}
	return 0;
}
void JKS_Free( uint32_t at ) { room += places[at]; places[at] = 0; }
bool JKS_Load( uint32_t offset, uint32_t at, int bytes, volatile bool *done ) { *done = true; return true; }
int JKS_Byte( uint32_t at ) { return 2; }
void JKS_Channel( int channel, uint32_t at, int samples, int rate, bool loop, int volume, int pan ) { }
void JKS_Mix( int channel, int volume, int pan ) { }
void JKS_Quiet( int channel ) { }

#else
#include <kos.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include <dc/spu.h>

/* One ring for each side in the memory of the sound chip, filled half by half: 28 KB a side are nearly
   two seconds of music, so the disc has most of a second for each. */
enum { RING = 14 * SIDE, HALF = RING / 2, HALF_BLOCKS = HALF / SIDE };

static struct Stream {
	/* the order of the game, taken over by the thread */
	struct Order {
		char path[80];
		uint32_t offset;
		float seconds;
		bool loop, stereo;
	} next, now;
	volatile int order;                 /* 1: start, 2: stop */
	volatile int state, volume;
	/* the thread's own */
	Header head;
	file_t file;
	uint32_t at;
	int block, half, silent, sentVolume;
	int first[2];
	volatile uint32_t start;            /* the time at which the piece would have begun */
} streams[JK_STREAMS];

enum { LOADS = 32 };
static struct Load {
	uint32_t offset, at;
	int bytes;
	volatile bool *done;
} loads[LOADS];
static volatile int loadFirst, loadCount;
static file_t bank = FILEHND_INVALID;
static mutex_t lock = MUTEX_INITIALIZER;
static semaphore_t wake = SEM_INITIALIZER( 0 );
static uint8_t piece[HALF_BLOCKS * BLOCK] __attribute__( ( aligned( 32 ) ) );

int JKS_Now( void ) { return int( timer_ms_gettime64() ); }

static void Send( int id, uint32_t what, uint32_t at, int samples, int rate, bool loop, int type, int volume, int pan ) {
	AICA_CMDSTR_CHANNEL( raw, cmd, chan );
	memset( raw, 0, sizeof( raw ) );
	cmd->cmd = AICA_CMD_CHAN;
	cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
	cmd->cmd_id = id;
	chan->cmd = what;
	chan->base = at;
	chan->type = type;
	chan->length = chan->loopend = samples;
	chan->loop = loop;
	chan->freq = rate;
	chan->vol = volume;
	chan->pan = pan;
	snd_sh4_to_aica( raw, cmd->size );
}

/* where the driver on the sound chip keeps its channels (aica_cmd_iface.h of KallistiOS) */
static int Position( int channel ) {
	return g2_read_32( SPU_RAM_UNCACHED_BASE + 0x020000 + channel * sizeof( aica_channel_t ) + offsetof( aica_channel_t, pos ) ) & 0xffff;
}

static void Fill( Stream &s ) {
	int got = 0;
	s.first[s.half] = s.block;
	while ( got < HALF_BLOCKS ) {
		if ( s.block >= s.head.blocks ) {
			if ( !s.now.loop ) break;
			s.block = 0;
		}
		int part = s.head.blocks - s.block;
		if ( part > HALF_BLOCKS - got ) part = HALF_BLOCKS - got;
		fs_seek( s.file, s.now.offset + SIDE + s.block * BLOCK, SEEK_SET );
		if ( fs_read( s.file, piece + got * BLOCK, part * BLOCK ) != part * BLOCK ) memset( piece + got * BLOCK, 0x80, part * BLOCK );
		s.block += part;
		got += part;
	}
	if ( got < HALF_BLOCKS ) memset( piece + got * BLOCK, 0x80, ( HALF_BLOCKS - got ) * BLOCK );
	if ( !got ) ++s.silent;
	for ( int i = 0; i < HALF_BLOCKS; ++i ) {
		for ( int side = 0; side < 2; ++side ) {
			spu_memload_sq( s.at + side * RING + s.half * HALF + i * SIDE, piece + i * BLOCK + side * SIDE, SIDE );
		}
	}
	s.half ^= 1;
}

static void Quiet( Stream &s ) {
	int n = &s - streams;
	for ( int i = 0; i < 2; ++i ) Send( n * 2 + i, AICA_CH_CMD_STOP, 0, 0, 0, false, AICA_SM_ADPCM_LS, 0, 0 );
	if ( s.file != FILEHND_INVALID ) fs_close( s.file );
	s.file = FILEHND_INVALID;
}

static void Play( Stream &s ) {
	int n = &s - streams;
	s.file = fs_open( s.now.path, O_RDONLY );
	fs_seek( s.file, s.now.offset, SEEK_SET );
	if ( s.file == FILEHND_INVALID || fs_read( s.file, piece, SIDE ) != SIDE || memcmp( piece, "SADS", 4 ) ) {
		printf( "[JK] no music %s\n", s.now.path );
		Quiet( s );
		s.state = STREAM_OVER;
		return;
	}
	memcpy( &s.head, piece, sizeof( s.head ) );
	spu_memload_sq( s.at + RING * 2, piece, SIDE );
	s.block = int( s.now.seconds * s.head.rate / ( SIDE * 2 ) ) % s.head.blocks;
	s.start = JKS_Now() - uint32_t( s.block ) * SIDE * 2 * 125 / ( s.head.rate / 8 );
	s.half = s.silent = 0;
	Fill( s );
	Fill( s );
	int volume = s.sentVolume = s.volume;
	snd_sh4_to_aica_stop();
	for ( int i = 0; i < 2; ++i ) {
		Send( n * 2 + i, AICA_CH_CMD_START | AICA_CH_START_DELAY, s.at + i * RING, RING * 2, s.head.rate, true, AICA_SM_ADPCM_LS, volume,
			!s.now.stereo ? 128 : i ? 255 : 0 );
	}
	/* the number is a set of channels here */
	Send( 3u << ( n * 2 ), AICA_CH_CMD_START | AICA_CH_START_SYNC, s.at, 0, s.head.rate, true, AICA_SM_ADPCM_LS, volume, 0 );
	snd_sh4_to_aica_start();
	s.state = STREAM_PLAYS;
}

static void *Thread( void * ) {
	for ( ;; ) {
		if ( !loadCount ) sem_wait_timed( &wake, 40 );
		for ( Stream &s : streams ) {
			int n = &s - streams;
			mutex_lock( &lock );
			int order = s.order;
			s.order = 0;
			if ( order == 1 ) s.now = s.next;
			mutex_unlock( &lock );
			if ( order ) {
				if ( s.file != FILEHND_INVALID ) Quiet( s );
				if ( order == 1 ) Play( s );
				else s.state = STREAM_FREE;
			}
			if ( s.state != STREAM_PLAYS ) continue;
			if ( s.volume != s.sentVolume ) {
				s.sentVolume = s.volume;
				for ( int i = 0; i < 2; ++i ) {
					Send( n * 2 + i, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL, 0, 0, 0, true, AICA_SM_ADPCM_LS, s.sentVolume, 0 );
				}
			}
			if ( Position( n * 2 ) / 2 / HALF == s.half ) continue;    /* still playing */
			if ( s.silent >= 2 ) {
				Quiet( s );
				s.state = STREAM_OVER;
			} else {
				Fill( s );
			}
		}
		if ( loadCount ) {
			Load &l = loads[loadFirst];
			int part = l.bytes < int( sizeof( piece ) ) ? l.bytes : int( sizeof( piece ) );
			fs_seek( bank, l.offset, SEEK_SET );
			fs_read( bank, piece, ( part + 2047 ) & ~2047 );
			spu_memload_sq( l.at, piece, ( part + 31 ) & ~31 );
			l.offset += part;
			l.at += part;
			l.bytes -= part;
			if ( l.bytes <= 0 ) {
				*l.done = true;
				mutex_lock( &lock );
				loadFirst = ( loadFirst + 1 ) % LOADS;
				loadCount = loadCount - 1;
				mutex_unlock( &lock );
			}
		}
	}
	return NULL;
}

bool JKS_Init( const char *file ) {
	if ( snd_init() < 0 ) return false;
	for ( Stream &s : streams ) {
		s.file = FILEHND_INVALID;
		s.at = snd_mem_malloc( RING * 2 + SIDE );      /* and how loud it is, from the header */
	}
	bank = fs_open( file, O_RDONLY );
	if ( bank == FILEHND_INVALID ) return false;
	kthread_attr_t attr;
	memset( &attr, 0, sizeof( attr ) );
	attr.create_detached = true;
	attr.stack_size = 16 * 1024;
	attr.prio = PRIO_DEFAULT - 1;
	attr.label = "sound";
	return thd_create_ex( &attr, Thread, NULL ) != NULL;
}

void JKS_Start( int n, const char *file, uint32_t offset, float seconds, bool loop, int volume, bool stereo ) {
	Stream &s = streams[n];
	mutex_lock( &lock );
	strncpy( s.next.path, file, sizeof( s.next.path ) - 1 );
	s.next.offset = offset;
	s.next.seconds = seconds;
	s.next.loop = loop;
	s.next.stereo = stereo;
	s.volume = volume;
	s.order = 1;
	mutex_unlock( &lock );
	sem_signal( &wake );
}
void JKS_Stop( int n ) {
	Stream &s = streams[n];
	mutex_lock( &lock );
	if ( s.state == STREAM_PLAYS || s.order ) s.order = 2;
	else s.state = STREAM_FREE;
	mutex_unlock( &lock );
	sem_signal( &wake );
}
void JKS_Volume( int n, int volume ) { streams[n].volume = volume; }
int JKS_State( int n ) {
	int order = streams[n].order;
	return order == 1 ? STREAM_PLAYS : order == 2 ? STREAM_FREE : streams[n].state;
}
float JKS_Time( int n ) { return streams[n].order ? streams[n].next.seconds : ( JKS_Now() - streams[n].start ) * 0.001f; }
float JKS_Length( int n ) {
	const Stream &s = streams[n];
	return s.order || !s.head.rate ? 0 : s.head.blocks * 2.f * SIDE / s.head.rate;
}
int JKS_Loudness( int n ) {
	if ( JKS_State( n ) != STREAM_PLAYS || streams[n].order ) return 0;
	int at = int( JKS_Time( n ) * 20 );
	return at < 0 || at >= SIDE - 12 ? 0 : JKS_Byte( streams[n].at + RING * 2 + 12 + at );
}

uint32_t JKS_Room( int bytes ) { return snd_mem_malloc( ( bytes + 31 ) & ~31 ); }
void JKS_Free( uint32_t at ) { snd_mem_free( at ); }
bool JKS_Load( uint32_t offset, uint32_t at, int bytes, volatile bool *done ) {
	if ( loadCount == LOADS ) return false;
	Load &l = loads[( loadFirst + loadCount ) % LOADS];
	l.offset = offset;
	l.at = at;
	l.bytes = bytes;
	l.done = done;
	mutex_lock( &lock );
	loadCount = loadCount + 1;
	mutex_unlock( &lock );
	sem_signal( &wake );
	return true;
}
int JKS_Byte( uint32_t at ) { return (int8_t)g2_read_8( SPU_RAM_UNCACHED_BASE + at ); }
void JKS_Channel( int channel, uint32_t at, int samples, int rate, bool loop, int volume, int pan ) {
	Send( FIRST_VOICE + channel, AICA_CH_CMD_START, at, samples, rate, loop, AICA_SM_ADPCM, volume, pan );
}
void JKS_Mix( int channel, int volume, int pan ) {
	Send( FIRST_VOICE + channel, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN, 0, 0, 0, false, AICA_SM_ADPCM, volume, pan );
}
void JKS_Quiet( int channel ) { Send( FIRST_VOICE + channel, AICA_CH_CMD_STOP, 0, 0, 0, false, AICA_SM_ADPCM, 0, 0 ); }
#endif
