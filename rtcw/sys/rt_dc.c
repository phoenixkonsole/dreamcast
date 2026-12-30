/* Start, controller, keyboard, mouse and sound on the Dreamcast. GPL-3.0-or-later. */
#include <malloc.h>
#include <kos.h>
#include <kos/dbglog.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include <unistd.h>
#undef EV_NONE          /* newlib and the game both have one */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/zlib-1.2.11/ioapi.h"
#include "rt_local.h"
#include "rt_chip.h"

#ifdef RT_ROMDISK
extern uint8 romdisk[];
KOS_INIT_ROMDISK( romdisk );
#endif
KOS_INIT_FLAGS( INIT_DEFAULT );

#ifdef RT_WATCH
/* make WATCH=1: where the game is, every so many ms, for tools/where.py */
static void *watch( void *t ) {
	extern char _etext;
	kthread_t *game = t;
#if RT_WATCH < 20      /* only the places, many of them, printed together: tools/where.py -p */
	static uint32_t at[1024];
	int n = 0;
	for ( ;; ) {
		thd_sleep( RT_WATCH );
		at[n++] = game->context.pc;
		if ( n == 1024 ) {
			for ( n = 0; n < 1024; n++ ) {
				printf( n % 16 ? " %08lx" : "\n[PC] %08lx", (unsigned long)at[n] );
			}
			printf( "\n" );
			n = 0;
		}
	}
#endif
	for ( ;; ) {
		uint32_t *sp = (uint32_t *)game->context.r[15], v;
		int i, n = 0;
		thd_sleep( RT_WATCH );
		printf( "[AT] %08lx %08lx", (unsigned long)game->context.pc, (unsigned long)game->context.pr );
		sp = (uint32_t *)game->context.r[15];
		for ( i = 0; i < 2000 && n < 14 && (uint32_t)( sp + i ) < _arch_mem_top; i++ ) {
			v = sp[i];
			if ( v > 0x8c010000 && v < (uint32_t)&_etext && !( v & 1 ) ) { printf( " %08lx", (unsigned long)v ); n++; }
		}
		printf( "\n" );
	}
	return NULL;
}
#endif
void RT_Init( void ) {
#ifdef RT_WATCH
	thd_create( 1, watch, thd_get_current() );
#endif
	printf( "[RT] %u MB of memory\n", (unsigned)( HW_MEMSIZE >> 20 ) );
}
/* The levels are loaded with large tables on the stack: KallistiOS has 64 KB. */
#define STACK ( 224 * 1024 )
static uint32_t *stackEnd;
static void *game( void *a ) {
	int RT_Game( int argc, char **argv );
	uint32_t *p = (uint32_t *)__builtin_frame_address( 0 ) - 64;
	stackEnd = (uint32_t *)thd_get_current()->stack;
	for ( ; p >= stackEnd; p-- ) {
		*p = 0x57ac57ac;
	}
	RT_Game( 0, NULL );
	return NULL;
}
int main( int argc, char **argv ) {
#ifdef RT_CHECK	/* CHECK=1: memory as a console has it after another program, an emulator starts with zeros */
	{
		uint32_t *p = (uint32_t *)( ( (uint32_t)sbrk( 0 ) + 31 ) & ~31 ), *end = (uint32_t *)( _arch_mem_top - 65536 ), v = 0x9e3779b9;
		for ( ; p < end; p++ ) { *p = v = v * 1664525 + 1013904223; }
		for ( p = (uint32_t *)0xa5000000; p < (uint32_t *)0xa5800000; p++ ) { *p = v = v * 1664525 + 1013904223; }
		spu_memset( 0x10000, 0xa7b6c5d4, 0x1f0000 );
		printf( "[RT] memory filled\n" );
	}
#endif
	kthread_attr_t attr = { .stack_size = STACK, .prio = PRIO_DEFAULT, .label = "game" };
	kthread_t *t = thd_create_ex( &attr, game, NULL );
	thd_join( t, NULL );
	return 0;
}
/* how much of the stack was never used */
int RT_StackFree( void ) {
	int n = 0;
	while ( stackEnd[n] == 0x57ac57ac ) {
		n++;
	}
	return n * 4;
}
/* What is left for levels: all but 64 KB of stack, the sounds (1 MB) and what the engine
 * allocates outside of the hunk. */
#ifndef RT_OUTSIDE_KB
#define RT_OUTSIDE_KB 1900
#endif
int RT_HunkSize( void ) {
	int left = (int)( _arch_mem_top - 65536 - (uint32_t)sbrk( 0 ) );
	int size = ( left - RT_OUTSIDE_KB * 1024 ) & ~4095;
	printf( "[RT] %d KB free, %d KB of them for levels\n", left / 1024, size / 1024 );
	return size;
}
/* what malloc() can still get: never used, and given back */
int RT_HeapLeft( void ) {
	return (int)( _arch_mem_top - 65536 - (uint32_t)sbrk( 0 ) ) + mallinfo().fordblks;
}
void RT_Fatal( void ) {
	thd_sleep( 3000 );
	arch_exit();
	for ( ;; ) { }
}

/* ---- the archive. Always whole, aligned pieces: KallistiOS hangs in a DMA read of less than
 * 32 bytes, and sectors one by one are slow. All open files of an archive share the file and
 * the pieces, so opening it again for a stream of music costs no access to the disc. */
#define PIECE 16384
#define PIECES 4
static struct { char name[64]; file_t f; uint32_t size; } archive[2];
static struct { int archive; uint32_t at, used; } piece[PIECES];
static uint8_t pieceData[PIECES][PIECE] __attribute__( ( aligned( 32 ) ) );
typedef struct { int archive; uint32_t at; int bad; } archiveFile_t;

/* All reading goes through here: the thread that reads music and sounds uses the disc, too.
 * DISC=1 (make) makes an emulator as slow as a real drive: 150 ms to another place, 1 MB a second. */
static mutex_t discLock = MUTEX_INITIALIZER;
static int discJumps, discKB;
static int discRead( int a, uint32_t at, void *buf, int want ) {
	static uint32_t end;
	static int last = -1;
	int got = 0, n;
	mutex_lock( &discLock );
	n = last != a || end != at;
	discJumps += n;
	discKB += want / 1024;
#ifdef RT_DISC
	thd_sleep( ( n ? 150 : 1 ) + want / 1024 );
#endif
	if ( fs_seek( archive[a].f, at, SEEK_SET ) == at ) {
		while ( got < want && ( n = fs_read( archive[a].f, (byte *)buf + got, want - got ) ) > 0 ) {
			got += n;
		}
	}
	last = a;
	end = at + got;
	mutex_unlock( &discLock );
	return got;
}
int rt_discFor;         /* for the log: 1 movements, 2 music, 3 sounds, 0 the rest */
static struct { int count, ms, longest; } disc[4];
static uint8_t *archivePiece( int a, uint32_t at ) {
	static uint32_t clock;
	int i, old = 0, got, want = PIECE;
	for ( i = 0; i < PIECES; i++ ) {
		if ( piece[i].used && piece[i].archive == a && piece[i].at == at ) {
			piece[i].used = ++clock;
			return pieceData[i];
		}
		if ( piece[i].used < piece[old].used ) {
			old = i;
		}
	}
	uint32_t started = timer_ms_gettime64();
	piece[old].used = 0;
	if ( want > archive[a].size - at ) {
		want = ( archive[a].size - at + 2047 ) & ~2047;
	}
	got = discRead( a, at, pieceData[old], want );
	if ( got < want && at + got < archive[a].size ) {
		printf( "[RT] %s: read error at %lu\n", archive[a].name, (unsigned long)at );
		return NULL;
	}
	started = timer_ms_gettime64() - started;
	disc[rt_discFor].count++;
	disc[rt_discFor].ms += started;
	if ( (int)started > disc[rt_discFor].longest ) { disc[rt_discFor].longest = started; }
	piece[old].archive = a;
	piece[old].at = at;
	piece[old].used = ++clock;
	return pieceData[old];
}
void RT_DiscLog( void ) {
	static const char *what[4] = { "the rest", "movements", "music", "sounds" };
	int i;
	printf( "[RT] waited for the disc:" );
	for ( i = 0; i < 4; i++ ) {
		if ( disc[i].count ) { printf( " %s %d times %d ms, longest %d;", what[i], disc[i].count, disc[i].ms, disc[i].longest ); }
	}
	printf( " all %d jumps, %d KB\n", discJumps, discKB );
	discJumps = discKB = 0;
	memset( disc, 0, sizeof( disc ) );
}
static voidpf archiveOpen( voidpf o, const void *name, int mode ) {
	archiveFile_t *h;
	int i;
	for ( i = 0; i < 2 && strcmp( archive[i].name, name ); i++ ) { }
	if ( i == 2 ) {
		for ( i = 0; i < 2 && archive[i].name[0]; i++ ) { }
		if ( i == 2 || strlen( name ) >= sizeof( archive[i].name ) || ( archive[i].f = fs_open( name, O_RDONLY ) ) == FILEHND_INVALID ) {
			return NULL;
		}
		strcpy( archive[i].name, name );
		archive[i].size = fs_total( archive[i].f );
		if ( archive[i].size & 2047 ) {
			printf( "[RT] %s does not end with a sector: use convert.py\n", archive[i].name );
		}
	}
	h = calloc( 1, sizeof( *h ) );
	if ( h ) { h->archive = i; }
	return h;
}
static uLong archiveRead( voidpf o, voidpf stream, void *buf, uLong size ) {
	archiveFile_t *h = stream;
	uLong done = 0;
	while ( done < size && h->at < archive[h->archive].size ) {
		uint32_t in = h->at & ( PIECE - 1 ), n = PIECE - in;
		uint8_t *p = archivePiece( h->archive, h->at - in );
		if ( !p ) { h->bad = 1; break; }
		if ( n > size - done ) { n = size - done; }
		if ( n > archive[h->archive].size - h->at ) { n = archive[h->archive].size - h->at; }
		memcpy( (byte *)buf + done, p + in, n );
		done += n;
		h->at += n;
	}
	return done;
}
static uLong archiveWrite( voidpf o, voidpf stream, const void *buf, uLong size ) { return 0; }
static ZPOS64_T archiveTell( voidpf o, voidpf stream ) { return ( (archiveFile_t *)stream )->at; }
static long archiveSeek( voidpf o, voidpf stream, ZPOS64_T offset, int origin ) {
	archiveFile_t *h = stream;
	h->at = (uint32_t)offset + ( origin == ZLIB_FILEFUNC_SEEK_CUR ? h->at : origin == ZLIB_FILEFUNC_SEEK_END ? archive[h->archive].size : 0 );
	return 0;
}
static int archiveClose( voidpf o, voidpf stream ) { free( stream ); return 0; }
static int archiveError( voidpf o, voidpf stream ) { return ( (archiveFile_t *)stream )->bad; }
void RT_ArchiveFuncs( zlib_filefunc64_def *def ) {
	def->zopen64_file = archiveOpen;
	def->zread_file = archiveRead;
	def->zwrite_file = archiveWrite;
	def->ztell64_file = archiveTell;
	def->zseek64_file = archiveSeek;
	def->zclose_file = archiveClose;
	def->zerror_file = archiveError;
	def->opaque = NULL;
}

/* ---- input. What the buttons do is in rt_pad.c. */
static void key( int k, int down ) { Com_QueueEvent( 0, SE_KEY, k, down, 0, NULL ); }

static const struct { uint32_t button; int pad; } buttons[] = {
	{ CONT_A, PAD_A }, { CONT_B, PAD_B }, { CONT_X, PAD_X }, { CONT_Y, PAD_Y }, { CONT_START, PAD_START },
	{ CONT_DPAD_UP, PAD_UP }, { CONT_DPAD_DOWN, PAD_DOWN }, { CONT_DPAD_LEFT, PAD_LEFT }, { CONT_DPAD_RIGHT, PAD_RIGHT },
};

static float curve( int v ) {
	float f = v / 128.0f, a = f < 0 ? -f : f;
	return a < 0.12f ? 0 : f * a;
}
void IN_Init( void *w ) { RT_PadInit(); }
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
void IN_Frame( void ) {
	static uint64_t before;
	uint64_t now = timer_ms_gettime64();
	int ms = before ? (int)( now - before ) : 0, menu = Key_GetCatcher() != 0, i, pad = 0;
	maple_device_t *dev = maple_enum_type( 0, MAPLE_FUNC_CONTROLLER );
	cont_state_t *c = dev ? (cont_state_t *)maple_dev_status( dev ) : NULL;
	before = now;
	RT_Steps();
	if ( ms > 100 ) {
		ms = 100;
	}
	if ( c ) {
		for ( i = 0; i < (int)( sizeof( buttons ) / sizeof( buttons[0] ) ); i++ ) {
			pad |= c->buttons & buttons[i].button ? buttons[i].pad : 0;
		}
		pad |= ( c->ltrig > 60 ? PAD_L : 0 ) | ( c->rtrig > 60 ? PAD_R : 0 );
		{
			static float rx, ry, held;
			float speed = menu ? 0.4f : 0.9f, across = curve( c->joyx ), down = curve( c->joyy ), help;
			int x, y;
			/* at the edge it turns faster after a moment: to look behind without losing the slow part */
			held = !menu && Q_fabs( across ) > 0.75f ? held + ms : 0;
#ifdef RT_CHECK	/* with the autopilot, too: its enemies show in the log what this does */
			extern int rt_padTest;
			help = RT_AimHelp( rt_padTest || pad || across || down, ms );
#else
			help = RT_AimHelp( pad || across || down, ms );
#endif
			rx += across * ms * speed * help * ( held < 200 ? 1 : held > 600 ? 1.8f : 1 + ( held - 200 ) * 0.002f );
			ry += RT_PadStick( down, menu ) * ms * speed * ( menu ? 1 : 0.6f * help );
			x = (int)rx;
			y = (int)ry;
			rx -= x;
			ry -= y;
			if ( x || y ) { Com_QueueEvent( 0, SE_MOUSE, x, y, 0, NULL ); }
		}
	}
	RT_Pad( pad, ms );
	if ( ( dev = maple_enum_type( 0, MAPLE_FUNC_MOUSE ) ) ) {
		static uint32_t was;
		mouse_state_t *m = (mouse_state_t *)maple_dev_status( dev );
		if ( m ) {
			if ( m->dx || m->dy ) { Com_QueueEvent( 0, SE_MOUSE, m->dx, m->dy, 0, NULL ); }
			if ( ( m->buttons ^ was ) & MOUSE_LEFTBUTTON ) { key( K_MOUSE1, ( m->buttons & MOUSE_LEFTBUTTON ) != 0 ); }
			if ( ( m->buttons ^ was ) & MOUSE_RIGHTBUTTON ) { key( K_MOUSE2, ( m->buttons & MOUSE_RIGHTBUTTON ) != 0 ); }
			was = m->buttons;
		}
	}
}

/* ---- the sound chip, see rt_chip.h. Its own processor runs the program of KallistiOS. */
static mutex_t chipLock = MUTEX_INITIALIZER;
static uint32_t chipMemory;
static kthread_t *feeder;
static void *feed( void *p ) {
	for ( ; ; ) {
		RT_SoundFeed();
		thd_sleep( 40 );
	}
	return NULL;
}
qboolean RT_ChipInit( int *base, int *size ) {
	if ( !chipMemory ) {
		snd_init();
		*size = ( snd_mem_available() - 64 ) & ~31;
		chipMemory = snd_mem_malloc( *size );
	}
	if ( !chipMemory ) {
		return qfalse;
	}
	*base = chipMemory;
	*size = snd_mem_available() ? *size : 0;
	if ( !feeder && ( feeder = thd_create( 1, feed, NULL ) ) ) {
		thd_set_prio( feeder, PRIO_DEFAULT - 1 );       /* before the game */
	}
	return feeder != NULL;
}
void RT_ChipShutdown( void ) { }
int RT_ChipTime( void ) { return Sys_Milliseconds(); }
void RT_ChipLock( void ) { mutex_lock( &chipLock ); }
void RT_ChipUnlock( void ) { mutex_unlock( &chipLock ); }
/* Not spu_memload_sq(): the picture may hold the store queues while the game waits for chipLock. */
void RT_ChipPut( int at, const void *data, int size ) { spu_memload( at, (void *)data, size ); }
void RT_ChipGet( int at, void *data, int size ) { spu_memread( data, at, size ); }
int RT_ChipPos( int ch ) { return snd_get_pos( ch ); }
static void order( int ch, int what, int at, int type, int loop, int samples, int rate, int volume, int pan ) {
	AICA_CMDSTR_CHANNEL( tmp, cmd, chan );
	memset( tmp, 0, sizeof( tmp ) );
	cmd->cmd = AICA_CMD_CHAN;
	cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
	cmd->cmd_id = ch;
	chan->cmd = what;
	chan->base = at;
	chan->type = type;
	chan->length = chan->loopend = samples;
	chan->loop = loop;
	chan->freq = rate;
	chan->vol = volume;
	chan->pan = pan;
	snd_sh4_to_aica( tmp, cmd->size );
}
void RT_ChipPlay( int ch, int at, int samples, int how, int rate, int volume, int pan ) {
	order( ch, AICA_CH_CMD_START, at, how == CHIP_RING ? AICA_SM_ADPCM_LS : AICA_SM_ADPCM, how != CHIP_ONCE, samples, rate, volume, pan );
}
void RT_ChipPair( int left, int right, int samples, int rate, int volume ) {
	snd_sh4_to_aica_stop();
	order( 0, AICA_CH_CMD_START | AICA_CH_START_DELAY, left, AICA_SM_ADPCM_LS, 1, samples, rate, volume, right ? 0 : 128 );
	if ( right ) {
		order( 1, AICA_CH_CMD_START | AICA_CH_START_DELAY, right, AICA_SM_ADPCM_LS, 1, samples, rate, volume, 255 );
	}
	order( right ? 3 : 1, AICA_CH_CMD_START | AICA_CH_START_SYNC, 0, 0, 0, 0, 0, 0, 0 );
	snd_sh4_to_aica_start();
}
void RT_ChipSet( int ch, int volume, int pan ) {
	order( ch, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN, 0, 0, 0, 0, 0, volume, pan );
}
void RT_ChipStop( int ch ) { order( ch, AICA_CH_CMD_STOP, 0, 0, 0, 0, 0, 0, 0 ); }

/* ---- music and sounds are read while the game goes on */
static semaphore_t readNow = SEM_INITIALIZER( 0 );
static kthread_t *reader;
static void *readSounds( void *p ) {
	for ( ; ; ) {
		sem_wait( &readNow );
		R_MovesRead();
		RT_SoundRead();
	}
	return NULL;
}
void RT_ReadSoon( void ) {
	if ( !reader ) { reader = thd_create( 1, readSounds, NULL ); }
	sem_signal( &readNow );
}
void RT_ReadWait( void ) { thd_sleep( 5 ); }
int RT_DiscRead( void *zip, int at, void *data, int size ) {
	voidpf unzStream( void *zip );
	return discRead( ( (archiveFile_t *)unzStream( zip ) )->archive, at, data, size );
}

mode_t umask( mode_t m ) { return m; }        /* files.c asks for it, KallistiOS has none */
