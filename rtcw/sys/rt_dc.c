/* Start, controller, keyboard, mouse and sound on the Dreamcast. GPL-3.0-or-later. */
#include <kos.h>
#include <kos/dbglog.h>
#undef EV_NONE          /* newlib and the game both have one */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/client/snd_local.h"
#include "rt_local.h"

#ifdef RT_ROMDISK
extern uint8 romdisk[];
KOS_INIT_ROMDISK( romdisk );
#endif
KOS_INIT_FLAGS( INIT_DEFAULT );

void RT_Init( void ) {
	printf( "[RT] %u MB of memory\n", (unsigned)( HW_MEMSIZE >> 20 ) );
}
void RT_Fatal( void ) {
	thd_sleep( 3000 );
	arch_exit();
	for ( ;; ) { }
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
static int16_t chunk[4096] __attribute__( ( aligned( 32 ) ) );

static void *more( snd_stream_hnd_t h, int want, int *got ) {
	int n = want / 2, i;
	if ( n > 4096 ) { n = 4096; }
	for ( i = 0; i < n; i++ ) { chunk[i] = ring[( played + i ) & ( RING - 1 )]; }
	played += n;
	*got = n * 2;
	return chunk;
}
qboolean SNDDMA_Init( void ) {
	if ( stream == SND_STREAM_INVALID ) {
		snd_stream_init();
		stream = snd_stream_alloc( more, 8192 );
		if ( stream == SND_STREAM_INVALID ) {
			return qfalse;
		}
		snd_stream_start( stream, 11025, 0 );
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
int SNDDMA_GetDMAPos( void ) { return played & ( RING - 1 ); }
void SNDDMA_Shutdown( void ) { memset( ring, 0, sizeof( ring ) ); }
void SNDDMA_BeginPainting( void ) { }
void SNDDMA_Submit( void ) { if ( stream != SND_STREAM_INVALID ) { snd_stream_poll( stream ); } }

mode_t umask( mode_t m ) { return m; }        /* files.c asks for it, KallistiOS has none */
