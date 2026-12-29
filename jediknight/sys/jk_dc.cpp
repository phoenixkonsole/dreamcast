/* Start, disc and controllers on the Dreamcast. GPL-2.0-or-later. */
#include <malloc.h>
#include <kos.h>
#include <kos/dbglog.h>
#include <unistd.h>
#undef EV_NONE          /* both have one */
#undef CT_NONE
#include "client/client.h"
#include "minizip/ioapi.h"
#include "jk_local.h"

KOS_INIT_FLAGS( INIT_DEFAULT );

#ifdef JK_WATCH
/* EXTRA=-DJK_WATCH=5: where the game is, every so many ms, printed together: rtcw/tools/where.py -p */
static void *watch( void *t ) {
	kthread_t *game = (kthread_t *)t;
	static uint32_t at[1024];
	int n = 0;
	for ( ;; ) {
		thd_sleep( JK_WATCH );
		at[n++] = game->context.pc;
		if ( n == 1024 ) {
			for ( n = 0; n < 1024; n++ ) {
				printf( n % 16 ? " %08lx" : "\n[PC] %08lx", (unsigned long)at[n] );
			}
			printf( "\n" );
			n = 0;
		}
	}
	return NULL;
}
#endif
void JK_Init( void ) {
#ifdef JK_WATCH
	thd_create( 1, watch, thd_get_current() );
#endif
	printf( "[JK] %u MB of memory\n", (unsigned)( HW_MEMSIZE >> 20 ) );
}
/* The engine has large tables on the stack: KallistiOS has 64 KB. */
#define STACK ( 160 * 1024 )
static uint32_t *stackEnd;
static void *game( void *a ) {
	int JK_Game( int argc, char **argv );
	uint32_t *p = (uint32_t *)__builtin_frame_address( 0 ) - 64;
	stackEnd = (uint32_t *)thd_get_current()->stack;
	for ( ; p >= stackEnd; p-- ) {
		*p = 0x57ac57ac;
	}
	JK_Game( 0, NULL );
	return NULL;
}
int main( int argc, char **argv ) {
	kthread_attr_t attr;
	memset( &attr, 0, sizeof( attr ) );
	attr.stack_size = STACK;
	attr.prio = PRIO_DEFAULT;
	attr.label = "game";
	thd_join( thd_create_ex( &attr, game, NULL ), NULL );
	return 0;
}
/* how much of the stack was never used */
int JK_StackFree( void ) {
	int n = 0;
	while ( stackEnd[n] == 0x57ac57ac ) {
		n++;
	}
	return n * 4;
}
/* what malloc() can still get: never used, and given back */
int JK_HeapAbove( void );       /* jk_small.cpp: small pieces are apart */
int JK_HeapLeft( void ) { return JK_HeapAbove() + mallinfo().fordblks; }
int JK_HeapUsed( void ) { return mallinfo().uordblks; }
void JK_Fatal( void ) {
	int n = JK_HeapLeft();
	JK_Memory( "end" );
	while ( n > 0 && !malloc( n ) ) { n -= 16384; }
	printf( "[JK] of that %d KB in one piece\n", n / 1024 );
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
	if ( want > (int)( archive[a].size - at ) ) {
		want = ( archive[a].size - at + 2047 ) & ~2047;
	}
	if ( fs_seek( archive[a].f, at, SEEK_SET ) != (off_t)at ) {
		return NULL;
	}
	while ( got < want && ( n = fs_read( archive[a].f, pieceData[old] + got, want - got ) ) > 0 ) {
		got += n;
	}
	if ( got < want && at + got < archive[a].size ) {
		printf( "[JK] %s: read error at %lu\n", archive[a].name, (unsigned long)at );
		return NULL;
	}
	piece[old].archive = a;
	piece[old].at = at;
	piece[old].used = ++clock;
	return pieceData[old];
}
static voidpf archiveOpen( voidpf o, const void *path, int mode ) {
	const char *name = (const char *)path;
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
			printf( "[JK] %s does not end with a sector: use convert.py\n", archive[i].name );
		}
	}
	h = (archiveFile_t *)calloc( 1, sizeof( *h ) );
	if ( h ) { h->archive = i; }
	return h;
}
static uLong archiveRead( voidpf o, voidpf stream, void *buf, uLong size ) {
	archiveFile_t *h = (archiveFile_t *)stream;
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
	archiveFile_t *h = (archiveFile_t *)stream;
	h->at = (uint32_t)offset + ( origin == ZLIB_FILEFUNC_SEEK_CUR ? h->at : origin == ZLIB_FILEFUNC_SEEK_END ? archive[h->archive].size : 0 );
	return 0;
}
static int archiveClose( voidpf o, voidpf stream ) { free( stream ); return 0; }
static int archiveError( voidpf o, voidpf stream ) { return ( (archiveFile_t *)stream )->bad; }
extern "C" void JK_ArchiveFuncs( zlib_filefunc64_def *def ) {
	def->zopen64_file = archiveOpen;
	def->zread_file = archiveRead;
	def->zwrite_file = archiveWrite;
	def->ztell64_file = archiveTell;
	def->zseek64_file = archiveSeek;
	def->zclose_file = archiveClose;
	def->zerror_file = archiveError;
	def->opaque = NULL;
}

/* ---- the controllers: the first one found is player 1, in whatever port it is */
static const struct { uint32_t button; int pad; } buttons[] = {
	{ CONT_A, PAD_A }, { CONT_B, PAD_B }, { CONT_X, PAD_X }, { CONT_Y, PAD_Y }, { CONT_START, PAD_START },
	{ CONT_C, PAD_L }, { CONT_Z, PAD_R },       /* arcade sticks have no triggers */
	{ CONT_DPAD_UP, PAD_UP }, { CONT_DPAD_DOWN, PAD_DOWN }, { CONT_DPAD_LEFT, PAD_LEFT }, { CONT_DPAD_RIGHT, PAD_RIGHT },
};
void IN_Init( void *w ) { JK_PadInit(); }
void IN_Shutdown( void ) { }
void IN_Restart( void ) { }
static cont_state_t *controller( int port ) {
	maple_device_t *dev = maple_enum_dev( port, 0 );
	return dev && ( dev->info.functions & MAPLE_FUNC_CONTROLLER ) ? (cont_state_t *)maple_dev_status( dev ) : NULL;
}
/* the port of a player. It stays the same while a controller is pulled out, until another one is there for it */
static int portOf( int n ) {
	static signed char ports[JK_PADS] = { -1, -1 };
	static_assert( JK_PADS == 2, "a -1 for each" );
	int p, i;
	if ( ports[n] < 0 || !controller( ports[n] ) ) {
		for ( p = 0; p < MAPLE_PORT_COUNT; p++ ) {
			for ( i = 0; i < JK_PADS && ( i == n || ports[i] != p ); i++ ) { }
			if ( i == JK_PADS && controller( p ) ) {
				ports[n] = p;
				break;
			}
		}
	}
	return ports[n];
}
void IN_Frame( void ) {
	static uint64_t before;
	uint64_t now = timer_ms_gettime64();
	int ms = before ? (int)( now - before ) : 0, n, i;
	before = now;
	JK_Steps();
	for ( n = 0; n < JK_PADS; n++ ) {
		const int port = portOf( n );
		cont_state_t *c = port < 0 ? NULL : controller( port );
		jkPad_t *p = &jk_pads[n];
		memset( p, 0, sizeof( *p ) );
		if ( !c ) {
			continue;
		}
		p->present = 1;
		for ( i = 0; i < (int)( sizeof( buttons ) / sizeof( buttons[0] ) ); i++ ) {
			p->buttons |= c->buttons & buttons[i].button ? buttons[i].pad : 0;
		}
		p->buttons |= ( c->ltrig > 60 ? PAD_L : 0 ) | ( c->rtrig > 60 ? PAD_R : 0 );
		p->x = c->joyx;
		p->y = c->joyy;
	}
	JK_Pad( ms > 100 ? 100 : ms );
}

extern "C" mode_t umask( mode_t m ) { return m; }        /* files.cpp asks for it, KallistiOS has none */
