/*
===============================================================================

	Dreamcast port: the sound chip and the file with the sounds, called by
	engine/neo/sound/snd_dc.cpp from the engine's thread.

	A thread of its own reads from the disc: first the next piece of the long
	sounds that are playing, then what is wanted for sound memory. So music
	and speech go on while a part of the map is loaded.

===============================================================================
*/
#include "sys/platform.h"

#include "sound/snd_dc.h"

#ifndef DC_HOST_ANALYSIS

#include <kos.h>
#include <dc/spu.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>

#include "dc_discio.h"
#include "dc_reverb.h"

namespace {

const int SECTOR = 2048;
// A long sound plays round and round in a buffer of two halves, one of them
// is filled while the other one sounds. 22.05 kHz: 1.3 s for each.
const int HALF = 7 * SECTOR;
const int HALF_SAMPLES = HALF * 2;
const int ADPCM = 2, ADPCM_STREAM = 3;	// the latter keeps the decoder's state at the loop
const int FIRST_CHANNEL = 2;

enum state_t { IDLE, STARTING, PLAYING };

struct stream_t {
	volatile state_t	state;
	volatile int		serial;		// changes with every start and stop
	sndPart_t			parts[2];
	int					part, offset;	// what comes next
	int					rate, volume, pan;
	int					fill;		// the half to fill next
	uint32_t			buffer;
};

struct load_t {
	uint32_t			address;
	unsigned			sector;
	int					bytes;
	volatile bool		*loading;
};

const int MAX_LOADS = 32;

unsigned		fileLba;
int				count;
uint32_t		indexBase;
stream_t		streams[SND_STREAMS];
load_t			loads[MAX_LOADS];
volatile int	loadHead, loadTail;		// engine: head, thread: tail
mutex_t			lock = MUTEX_INITIALIZER;
semaphore_t		wake = SEM_INITIALIZER( 0 );
kthread_t		*thread;
volatile bool	quit;
unsigned char	*buffer;				// HALF and two sectors more

void Command( int channel, uint32_t what, uint32_t base, int type, int samples, bool loop, int rate, int volume, int pan ) {
	AICA_CMDSTR_CHANNEL( tmp, cmd, chan );
	memset( tmp, 0, sizeof( tmp ) );
	cmd->cmd = AICA_CMD_CHAN;
	cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
	cmd->cmd_id = channel;
	chan->cmd = what;
	chan->base = base;
	chan->type = type;
	chan->length = samples;
	chan->loop = loop;
	chan->loopend = samples;
	chan->freq = rate;
	chan->vol = volume;
	chan->pan = pan;
	snd_sh4_to_aica( tmp, cmd->size );
}

// the next half of a stream into buffer
void NextHalf( stream_t &s ) {
	int done = 0;
	while ( done < HALF ) {
		const sndPart_t &p = s.parts[s.part];
		if ( s.offset >= p.bytes ) {
			if ( !s.parts[1].bytes ) {
				// the smallest steps up and down: silence
				memset( buffer + done, 0x08, HALF - done );
				return;
			}
			s.part = 1;
			s.offset = 0;
			continue;
		}
		const int from = p.skip + s.offset;
		const int inSector = from % SECTOR;
		int bytes = p.bytes - s.offset;
		if ( bytes > HALF - done ) {
			bytes = HALF - done;
		}
		unsigned char *to = buffer + ( ( done + 31 ) & ~31 );
		const int sectors = ( inSector + bytes + SECTOR - 1 ) / SECTOR;
		if ( !DC_ReadSectors( to, fileLba + p.sector + from / SECTOR, sectors ) ) {
			memset( to, 0x08, sectors * SECTOR );
		}
		if ( to + inSector != buffer + done ) {
			memmove( buffer + done, to + inSector, bytes );
		}
		done += bytes;
		s.offset += bytes;
	}
}

// true if there was something to do
bool Serve( int num ) {
	stream_t &shared = streams[num];
	const int channel = FIRST_CHANNEL + SND_VOICES + num;
	mutex_lock( &lock );
	stream_t s = shared;
	mutex_unlock( &lock );
	if ( s.state == IDLE ) {
		return false;
	}
	if ( s.state == PLAYING && snd_get_pos( channel ) / HALF_SAMPLES == s.fill ) {
		return false;
	}
	NextHalf( s );
	mutex_lock( &lock );
	if ( shared.serial == s.serial ) {
		spu_memload_sq( shared.buffer + s.fill * HALF, buffer, HALF );
		shared.part = s.part;
		shared.offset = s.offset;
		shared.fill = 1 - s.fill;
		if ( s.state == STARTING ) {
			Command( channel, AICA_CH_CMD_START, shared.buffer, ADPCM_STREAM, 2 * HALF_SAMPLES, true,
						shared.rate, shared.volume, shared.pan );
			shared.state = PLAYING;
		}
	}
	mutex_unlock( &lock );
	return true;
}

void LoadOne() {
	const load_t &l = loads[loadTail % MAX_LOADS];
	for ( int done = 0; done < l.bytes; done += HALF ) {
		const int bytes = l.bytes - done < HALF ? l.bytes - done : HALF;
		const int sectors = ( bytes + SECTOR - 1 ) / SECTOR;
		if ( !DC_ReadSectors( buffer, fileLba + l.sector + done / SECTOR, sectors ) ) {
			memset( buffer, 0x08, bytes );
		}
		spu_memload_sq( l.address + done, buffer, ( bytes + 31 ) & ~31 );
		for ( int i = 0; i < SND_STREAMS; i++ ) {
			while ( Serve( i ) && !quit ) {
			}
		}
	}
	*l.loading = false;
	loadTail = loadTail + 1;
}

void *Run( void * ) {
	while ( !quit ) {
		for ( int i = 0; i < SND_STREAMS; i++ ) {
			while ( Serve( i ) && !quit ) {
			}
		}
		if ( loadHead != loadTail ) {
			LoadOne();
		} else {
			sem_wait_timed( &wake, 50 );
		}
	}
	return NULL;
}

// ---- the echo, see dc_reverb.cpp

const uint32_t AICA_REGS = 0xa0700000;
const int SEND = 13;			// to the processor at -6 dB: several loud voices fit
reverbProgram_t	reverb;

void OpenReverb( void ) {
	const int bytes = REVERB_WORDS * 2;
	const uint32_t memory = ( snd_mem_malloc( bytes + SECTOR ) + SECTOR - 1 ) & ~( SECTOR - 1 );
	if ( memory < SECTOR ) {
		return;
	}
	// silence as the processor writes it, 0 would be loud
	for ( int i = 0; i < SECTOR / 2; i++ ) {
		( (unsigned short *)buffer )[i] = 0x6000;
	}
	for ( int at = 0; at < bytes; at += SECTOR ) {
		spu_memload_sq( memory + at, buffer, SECTOR );
	}
	DC_ReverbProgram( reverb );
	g2_write_32( AICA_REGS + 0x2804, 1 << 13 | memory >> 11 );		// 16k words
	for ( int i = 0; i < REVERB_STEPS; i++ ) {
		g2_write_32( AICA_REGS + 0x3000 + i * 4, reverb.coef[i] );
	}
	for ( int i = 0; i < REVERB_MADRS; i++ ) {
		g2_write_32( AICA_REGS + 0x3200 + i * 4, reverb.madrs[i] );
	}
	for ( int i = 0; i < REVERB_STEPS * 4; i++ ) {
		g2_write_32( AICA_REGS + 0x3400 + i * 4, reverb.mpro[i >> 2][i & 3] );
	}
	g2_write_32( AICA_REGS + 0x2000, 15 << 8 | 0x1f );				// left
	g2_write_32( AICA_REGS + 0x2004, 15 << 8 | 0x0f );				// right
}

// KallistiOS leaves this register alone
void SendToReverb( int voice, bool echo ) {
	static bool sends[SND_VOICES + SND_STREAMS];
	if ( sends[voice] != echo ) {
		sends[voice] = echo;
		g2_write_32( AICA_REGS + ( FIRST_CHANNEL + voice ) * 0x80 + 0x20, echo ? SEND << 4 : 0 );
	}
}

}	// namespace

void SndHw_Reverb( float seconds, float damping, float level ) {
	reverbProgram_t &p = reverb;
	unsigned short before[REVERB_STEPS];
	memcpy( before, p.coef, sizeof( before ) );
	DC_ReverbCoefs( p, seconds, damping, level < 0.5f ? level * 2.0f : 1.0f );
	for ( int i = 0; i < REVERB_STEPS; i++ ) {
		if ( p.coef[i] != before[i] ) {
			g2_write_32( AICA_REGS + 0x3000 + i * 4, p.coef[i] );
		}
	}
}

int SndHw_Open( const char *file ) {
	unsigned size;
	if ( !DC_FileSectors( file, &fileLba, &size ) || snd_init() < 0 ) {
		return 0;
	}
	buffer = (unsigned char *)memalign( 32, HALF + 3 * SECTOR );
	unsigned *head = (unsigned *)buffer;
	if ( !buffer || !DC_ReadSectors( buffer, fileLba, 1 ) || head[0] != 0x31424344 ) {	// "DCB1"
		return 0;
	}
	count = head[1];
	const int bytes = ( 8 + count * 16 + SECTOR - 1 ) & ~( SECTOR - 1 );
	indexBase = snd_mem_malloc( bytes );
	for ( int i = 0; i < SND_STREAMS; i++ ) {
		streams[i].buffer = snd_mem_malloc( 2 * HALF );
	}
	if ( !indexBase || !streams[SND_STREAMS - 1].buffer ) {
		return 0;
	}
	for ( int at = 0; at < bytes; at += SECTOR ) {
		if ( !DC_ReadSectors( buffer, fileLba + at / SECTOR, 1 ) ) {
			return 0;
		}
		spu_memload_sq( indexBase + at, buffer, SECTOR );
	}
	OpenReverb();
	kthread_attr_t attr = {};
	attr.stack_size = 8 * 1024;
	attr.prio = PRIO_DEFAULT - 1;		// short work, but in time
	attr.label = "sound";
	thread = thd_create_ex( &attr, Run, NULL );
	return thread ? count : 0;
}

void SndHw_Shutdown( void ) {
	quit = true;
	sem_signal( &wake );
	thd_join( thread, NULL );
}

void SndHw_Index( int num, unsigned int entry[4] ) {
	spu_memread( entry, indexBase + 8 + num * 16, 16 );
}

// What is left of sound memory after the scripts' pages is divided here:
// KallistiOS cannot tell how much is free (snd_mem_available counts used
// blocks), reports every failure and keeps its list on the heap.
struct piece_t {
	unsigned short		start, size;		// units of 32 bytes
	bool				used;
};
static const int	MAX_PIECES = 512;
static piece_t		pieces[MAX_PIECES];		// in the order of the addresses
static int			numPieces;
static uint32_t		arena;

static void OpenArena( void ) {
	for ( int bytes = snd_mem_available() & ~31; !arena && bytes >= 64 * 1024; bytes -= 8 * 1024 ) {
		// the only blocks in use are ours and the scripts', all taken once
		arena = snd_mem_malloc( bytes );
		pieces[0].size = bytes / 32;
	}
	numPieces = arena != 0;
}

unsigned int SndHw_Alloc( int bytes ) {
	const int size = ( bytes + 31 ) / 32;
	int best = -1;
	if ( !arena ) {
		OpenArena();
	}
	for ( int i = 0; i < numPieces; i++ ) {
		if ( !pieces[i].used && pieces[i].size >= size && ( best < 0 || pieces[i].size < pieces[best].size ) ) {
			best = i;
		}
	}
	if ( best < 0 || numPieces == MAX_PIECES ) {
		return 0;
	}
	piece_t &p = pieces[best];
	if ( p.size > size ) {
		memmove( &p + 1, &p, ( numPieces - best ) * sizeof( p ) );
		numPieces++;
		pieces[best + 1].start += size;
		pieces[best + 1].size -= size;
		p.size = size;
	}
	p.used = true;
	return arena + p.start * 32;
}

void SndHw_Free( unsigned int address ) {
	int i = 0;
	while ( i < numPieces && arena + pieces[i].start * 32 != address ) {
		i++;
	}
	if ( i == numPieces ) {
		return;
	}
	pieces[i].used = false;
	if ( i > 0 && !pieces[i - 1].used ) {
		i--;
	}
	while ( i + 1 < numPieces && !pieces[i].used && !pieces[i + 1].used ) {
		pieces[i].size += pieces[i + 1].size;
		numPieces--;
		memmove( &pieces[i + 1], &pieces[i + 2], ( numPieces - i - 1 ) * sizeof( pieces[0] ) );
	}
}

int SndHw_Available( void ) {
	int most = 0;
	if ( !arena ) {
		OpenArena();
	}
	for ( int i = 0; i < numPieces; i++ ) {
		if ( !pieces[i].used && pieces[i].size > most ) {
			most = pieces[i].size;
		}
	}
	return most * 32;
}

int SndHw_Byte( unsigned int address ) {
	return g2_read_32( SPU_RAM_UNCACHED_BASE + ( address & ~3 ) ) >> ( address & 3 ) * 8 & 255;
}

bool SndHw_Load( unsigned int address, unsigned int sector, int bytes, volatile bool *loading ) {
	if ( loadHead - loadTail >= MAX_LOADS ) {
		return false;
	}
	const load_t l = { address, sector, bytes, loading };
	loads[loadHead % MAX_LOADS] = l;
	loadHead = loadHead + 1;
	sem_signal( &wake );
	return true;
}

bool SndHw_Idle( void ) {
	return loadHead == loadTail;
}

void SndHw_Play( int voice, unsigned int address, int samples, bool loop, int rate, int volume, int pan, bool echo ) {
	SendToReverb( voice, echo );
	Command( FIRST_CHANNEL + voice, AICA_CH_CMD_START, address, ADPCM, samples, loop, rate, volume, pan );
}

void SndHw_Stream( int voice, const sndPart_t parts[2], int offset, int rate, int volume, int pan, bool echo ) {
	stream_t &s = streams[voice - SND_VOICES];
	SendToReverb( voice, echo );
	mutex_lock( &lock );
	s.serial++;
	s.parts[0] = parts[0];
	s.parts[1] = parts[1];
	s.part = 0;
	s.offset = offset;
	s.rate = rate;
	s.volume = volume;
	s.pan = pan;
	s.fill = 0;
	s.state = STARTING;
	mutex_unlock( &lock );
	sem_signal( &wake );
}

bool SndHw_Started( int voice ) {
	return streams[voice - SND_VOICES].state == PLAYING;
}

void SndHw_Change( int voice, int rate, int volume, int pan ) {
	if ( voice >= SND_VOICES ) {
		stream_t &s = streams[voice - SND_VOICES];
		mutex_lock( &lock );
		s.rate = rate;
		s.volume = volume;
		s.pan = pan;
		const bool plays = s.state == PLAYING;
		mutex_unlock( &lock );
		if ( !plays ) {
			return;
		}
	}
	Command( FIRST_CHANNEL + voice, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN,
				0, 0, 0, false, rate, volume, pan );
}

void SndHw_Stop( int voice ) {
	if ( voice >= SND_VOICES ) {
		stream_t &s = streams[voice - SND_VOICES];
		mutex_lock( &lock );
		s.serial++;
		s.state = IDLE;
		mutex_unlock( &lock );
	}
	Command( FIRST_CHANNEL + voice, AICA_CH_CMD_STOP, 0, 0, 0, false, 0, 0, 0 );
}

#else

// host build: the same decisions with the same memory, but nothing sounds

#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

namespace {
FILE	*file;
int		available = 1200 * 1024;
int		count;
bool	started[SND_STREAMS];
}

int SndHw_Open( const char *name ) {
	unsigned head[2];
	file = fopen( name, "rb" );
	if ( !file || fread( head, 8, 1, file ) != 1 || head[0] != 0x31424344 ) {
		return 0;
	}
	return count = head[1];
}

void SndHw_Shutdown( void ) {
	fclose( file );
}

void SndHw_Index( int num, unsigned int entry[4] ) {
	fseek( file, 8 + num * 16, SEEK_SET );
	if ( num >= count || fread( entry, 16, 1, file ) != 1 ) {
		entry[0] = 0;
	}
}

unsigned int SndHw_Alloc( int bytes ) {
	if ( bytes > available ) {
		return 0;
	}
	int *p = (int *)mmap( NULL, bytes + 16, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0 );	// not in the heap statistics
	p[0] = bytes;
	available -= bytes;
	return (unsigned)(uintptr_t)( p + 4 );
}

void SndHw_Free( unsigned int address ) {
	int *p = (int *)(uintptr_t)address - 4;
	available += p[0];
	munmap( p, p[0] + 16 );
}

int SndHw_Available( void ) {
	return available;
}

int SndHw_Byte( unsigned int address ) {
	return *(unsigned char *)(uintptr_t)address;
}

bool SndHw_Load( unsigned int address, unsigned int sector, int bytes, volatile bool *loading ) {
	fseek( file, sector * 2048, SEEK_SET );
	*loading = fread( (void *)(uintptr_t)address, bytes, 1, file ) != 1;
	return true;
}

bool SndHw_Idle( void ) { return true; }
void SndHw_Play( int voice, unsigned int address, int samples, bool loop, int rate, int volume, int pan, bool echo ) {}
void SndHw_Reverb( float seconds, float damping, float level ) {}
void SndHw_Stream( int voice, const sndPart_t parts[2], int offset, int rate, int volume, int pan, bool echo ) { started[voice - SND_VOICES] = true; }
bool SndHw_Started( int voice ) { return started[voice - SND_VOICES]; }
void SndHw_Change( int voice, int rate, int volume, int pan ) {}
void SndHw_Stop( int voice ) {}

#endif
