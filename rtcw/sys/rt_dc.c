/* Start, controller, keyboard, mouse and sound on the Dreamcast. GPL-3.0-or-later. */
#include <malloc.h>
#include <kos.h>
#include <kos/dbglog.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>
#include <unistd.h>
#undef EV_NONE          /* newlib and the game both have one */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
#include "../../engine/rtcw/zlib-1.2.11/ioapi.h"
#include "rt_local.h"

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

static uint8_t *archivePiece( int a, uint32_t at ) {
	static uint32_t clock;
	int i, old = 0, got = 0, n, want = PIECE;
	for ( i = 0; i < PIECES; i++ ) {
		if ( piece[i].used && piece[i].archive == a && piece[i].at == at ) {
			piece[i].used = ++clock;
			return pieceData[i];
		}
		if ( piece[i].used < piece[old].used ) {
			old = i;
		}
	}
	piece[old].used = 0;
	if ( want > archive[a].size - at ) {
		want = ( archive[a].size - at + 2047 ) & ~2047;
	}
	if ( fs_seek( archive[a].f, at, SEEK_SET ) != at ) {
		return NULL;
	}
	while ( got < want && ( n = fs_read( archive[a].f, pieceData[old] + got, want - got ) ) > 0 ) {
		got += n;
	}
	if ( got < want && at + got < archive[a].size ) {
		printf( "[RT] %s: read error at %lu\n", archive[a].name, (unsigned long)at );
		return NULL;
	}
	piece[old].archive = a;
	piece[old].at = at;
	piece[old].used = ++clock;
	return pieceData[old];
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

/* ---- input. The menus have a pointer: the stick moves it, A clicks. */
static void key( int k, int down ) { Com_QueueEvent( 0, SE_KEY, k, down, 0, NULL ); }

static const struct { uint32_t button; int game, menu; } map[] = {
	{ CONT_A, K_JOY1, K_MOUSE1 },               /* use, click */
	{ CONT_B, K_JOY2, K_ESCAPE },               /* reload, back */
	{ CONT_X, K_JOY3, 0 },                      /* jump */
	{ CONT_Y, K_JOY4, 0 },                      /* crouch */
	{ CONT_START, K_ESCAPE, K_ESCAPE },
	{ CONT_DPAD_UP, K_UPARROW, K_UPARROW },     /* walk */
	{ CONT_DPAD_DOWN, K_DOWNARROW, K_DOWNARROW },
	{ CONT_DPAD_LEFT, K_LEFTARROW, K_LEFTARROW },
	{ CONT_DPAD_RIGHT, K_RIGHTARROW, K_RIGHTARROW },
};
static int held[sizeof( map ) / sizeof( map[0] )], shoot, aim;

static float curve( int v ) {
	float f = v / 128.0f, a = f < 0 ? -f : f;
	return a < 0.12f ? 0 : f * a;
}
void IN_Init( void *w ) {
	static const char *binds =
		"bind JOY1 +activate; bind JOY2 +reload; bind JOY3 +moveup; bind JOY4 +movedown;"
		"bind UPARROW +forward; bind DOWNARROW +back; bind LEFTARROW +moveleft; bind RIGHTARROW +moveright;"
		"bind MOUSE1 +attack; bind MOUSE2 weapnext; bind MWHEELUP weapprev; bind MWHEELDOWN weapnext\n";
	Cbuf_AddText( binds );
}
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
void IN_Frame( void ) {
	static uint64_t before;
	uint64_t now = timer_ms_gettime64();
	int ms = before ? (int)( now - before ) : 0, menu = Key_GetCatcher() != 0, i;
	maple_device_t *dev = maple_enum_type( 0, MAPLE_FUNC_CONTROLLER );
	cont_state_t *c = dev ? (cont_state_t *)maple_dev_status( dev ) : NULL;
	before = now;
	RT_Steps();
	if ( ms > 100 ) {
		ms = 100;
	}
	if ( c ) {
		int down;
		for ( i = 0; i < (int)( sizeof( map ) / sizeof( map[0] ) ); i++ ) {
			down = ( c->buttons & map[i].button ) != 0;
			if ( down && !held[i] ) {
				held[i] = menu ? map[i].menu : map[i].game;
				if ( held[i] ) { key( held[i], qtrue ); }
			} else if ( !down && held[i] ) {
				key( held[i], qfalse );
				held[i] = 0;
			}
		}
		down = c->rtrig > 60;
		if ( down != shoot ) { shoot = down; key( K_MOUSE1, down ); }
		down = c->ltrig > 60;
		if ( down != aim ) { aim = down; key( K_MOUSE2, down ); }
		{
			static float rx, ry;
			float speed = menu ? 0.4f : 0.9f;
			int x, y;
			rx += curve( c->joyx ) * ms * speed;
			ry += curve( c->joyy ) * ms * speed * ( menu ? 1 : 0.6f );
			x = (int)rx;
			y = (int)ry;
			rx -= x;
			ry -= y;
			if ( x || y ) { Com_QueueEvent( 0, SE_MOUSE, x, y, 0, NULL ); }
		}
	}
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

/* ---- sound: the mixer of the engine writes into a ring, a stream of the AICA empties it */
#define RING 8192       /* samples, mono 16 bit */
static int16_t ring[RING] __attribute__( ( aligned( 32 ) ) );
static snd_stream_hnd_t stream = SND_STREAM_INVALID;
static volatile uint32_t played;
static volatile int loudest;
static int16_t chunk[4096] __attribute__( ( aligned( 32 ) ) );

/* Feeds the sound chip. Not done by the game loop: that mixes only after the position moved. */
static void *feed( void *p ) {
	for ( ; ; ) {
		snd_stream_poll( stream );
		thd_sleep( 15 );
	}
	return NULL;
}
static void *more( snd_stream_hnd_t h, int want, int *got ) {
	int n = want / 2, i;
	if ( n > 4096 ) { n = 4096; }
	for ( i = 0; i < n; i++ ) {
		int16_t *from = &ring[( played + i ) & ( RING - 1 )];
		chunk[i] = *from;
		*from = 0;      /* silence, not a loop, when the game does not mix for a while (loading) */
		if ( chunk[i] > loudest ) { loudest = chunk[i]; }
	}
	played += n;
	*got = n * 2;
	return chunk;
}
/* the sounds stay in the memory of the sound chip */
static uint32_t soundBase;
int RT_SoundMemory( void ) {
	int size;
	snd_stream_init_ex( 1, 8192 );
	size = ( snd_mem_available() - 65536 ) & ~2047;     /* the rest is for the stream */
	soundBase = snd_mem_malloc( size );
	printf( "[RT] %d KB of the sound memory are for sounds\n", soundBase ? size / 1024 : 0 );
	return soundBase ? size : 0;
}
void RT_SoundPut( int at, const void *data, int size ) { spu_memload( soundBase + at, data, size ); }
void RT_SoundGet( int at, void *data, int size ) { spu_memread( data, soundBase + at, size ); }
qboolean SNDDMA_Init( void ) {
	if ( stream == SND_STREAM_INVALID ) {
		snd_stream_init_ex( 1, 8192 );
		stream = snd_stream_alloc( more, 4096 );
		if ( stream == SND_STREAM_INVALID ) {
			return qfalse;
		}
		snd_stream_start( stream, 11025, 0 );
		{
			kthread_t *t = thd_create( 1, feed, NULL );
			if ( !t ) {
				return qfalse;
			}
			thd_set_prio( t, PRIO_DEFAULT - 1 );    /* before the game */
		}
	}
	dma.channels = 1;
	dma.samples = RING;
	dma.fullsamples = RING;
	dma.submission_chunk = 1;
	dma.samplebits = 16;
	dma.isfloat = 0;
	dma.speed = 11025;
	dma.buffer = (byte *)ring;
	return qtrue;
}
/* for the log: what went to the sound chip since the last time */
void RT_SoundLog( void ) {
	printf( "[RT] sound: %lu samples played, loudest %d\n", (unsigned long)played, loudest );
	loudest = 0;
}
int SNDDMA_GetDMAPos( void ) { return played & ( RING - 1 ); }
void SNDDMA_Shutdown( void ) { memset( ring, 0, sizeof( ring ) ); }
void SNDDMA_BeginPainting( void ) { }
void SNDDMA_Submit( void ) { }

mode_t umask( mode_t m ) { return m; }        /* files.c asks for it, KallistiOS has none */
