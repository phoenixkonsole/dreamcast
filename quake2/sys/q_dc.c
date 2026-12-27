/* Start, controller, keyboard, mouse and sound on the Dreamcast. Follows rtcw/sys/rt_dc.c. GPL-3.0-or-later. */
#undef fopen           /* the real one, see q_port.h */
#include <malloc.h>
#include <kos.h>
#include <kos/dbglog.h>
#include <dc/biosfont.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include <unistd.h>
#undef EV_NONE          /* newlib and the game both have one */
#include "../../engine/quake2/client/client.h"
#include "q_local.h"
#include "s_chip.h"

KOS_INIT_FLAGS( INIT_DEFAULT );

/* The levels are loaded with large tables on the stack: KallistiOS has 64 KB. */
#define STACK ( 224 * 1024 )
static uint32_t *stackEnd;
int RT_HeapUsed( void );

#ifdef Q_WATCH
/* make WATCH=500: where the game is, every so many ms, for rtcw/tools/where.py */
static void *watch( void *t )
{
	extern char _etext;
	kthread_t *game = t;
	for ( ;; )
	{
		uint32_t *sp, v;
		int i, n = 0;
		thd_sleep( Q_WATCH );
		printf( "[AT] %08lx %08lx", (unsigned long)game->context.pc, (unsigned long)game->context.pr );
		sp = (uint32_t *)game->context.r[15];
		for ( i = 0; i < 2000 && n < 14 && (uint32_t)( sp + i ) < _arch_mem_top; i++ )
		{
			v = sp[i];
			if ( v > 0x8c010000 && v < (uint32_t)&_etext && !( v & 1 ) )
			{
				printf( " %08lx", (unsigned long)v );
				n++;
			}
		}
		printf( "\n" );
	}
	return NULL;
}
#endif
static void *game( void *a )
{
	static char commands[1024];
	uint32_t *p = (uint32_t *)__builtin_frame_address( 0 ) - 64;
	FILE *f = fopen( Q_BASE "/q2.cmd", "r" );
	stackEnd = (uint32_t *)thd_get_current()->stack;
	for ( ; p >= stackEnd; p-- )
		*p = 0x57ac57ac;
	if ( f )
	{
		fread( commands, 1, sizeof( commands ) - 1, f );
		fclose( f );
	}
	Q_Loop( commands );
	return NULL;
}
int main( int argc, char **argv )
{
	kthread_attr_t attr = { .stack_size = STACK, .prio = PRIO_DEFAULT, .label = "game" };
	kthread_t *t = thd_create_ex( &attr, game, NULL );
	thd_join( t, NULL );
	return 0;
}
void Q_Init( void )
{
#ifdef Q_WATCH
	thd_create( 1, watch, thd_get_current() );
#endif
	printf( "[Q2] %u MB of memory\n", (unsigned)( HW_MEMSIZE >> 20 ) );
}
/* what malloc() can still get: never used, and given back */
static int heapLeft( void ) { return (int)( _arch_mem_top - 65536 - (uint32_t)sbrk( 0 ) ) + mallinfo().fordblks; }
void Q_Memory( const char *what )
{
	int n = 0;
	while ( stackEnd[n] == 0x57ac57ac )
		n++;
	printf( "[Q2] %s: %d KB used, %d KB left, stack %d KB left, video %d KB left; disc %d reads, %d jumps, %d KB, %d ms\n", what,
		RT_HeapUsed() / 1024, heapLeft() / 1024, n / 256, (int)pvr_mem_available() / 1024, fs_reads, fs_jumps, fs_kb, fs_ms );
}
void Q_Fatal( const char *text )
{
	char line[41];
	int y = 60;
	vid_set_mode( DM_640x480, PM_RGB565 );
	vid_clear( 40, 0, 0 );
	for ( ; *text && y < 440; y += 26 )
	{
		int n = strlen( text ) > 40 ? 40 : strlen( text );
		memcpy( line, text, n );
		line[n] = 0;
		bfont_draw_str( vram_s + y * 640 + 80, 640, 0, line );
		text += n;
	}
	thd_sleep( 8000 );
	arch_exit();
	for ( ;; ) { }
}
void Snd_Log( void );
void RT_FrameLog( int frames )
{
	static uint64_t before;
	uint64_t now = timer_ms_gettime64();
	if ( before )
		printf( "[Q2] %d pictures in %d ms: %d per second\n", frames, (int)( now - before ), (int)( frames * 1000 / ( now - before + 1 ) ) );
	before = now;
}

/* ---- input */
static const struct { uint32_t button; int pad; } buttons[] = {
	{ CONT_A, PAD_A }, { CONT_B, PAD_B }, { CONT_X, PAD_X }, { CONT_Y, PAD_Y }, { CONT_START, PAD_START },
	{ CONT_DPAD_UP, PAD_UP }, { CONT_DPAD_DOWN, PAD_DOWN }, { CONT_DPAD_LEFT, PAD_LEFT }, { CONT_DPAD_RIGHT, PAD_RIGHT },
};
static float curve( int v )
{
	float f = v / 127.0f, a = f < 0 ? -f : f;
	if ( a < 0.12f )
		return 0;
	a = ( a - 0.12f ) / 0.88f;
	a = a > 1 ? 1 : a * ( 0.3f + 0.7f * a );
	return f < 0 ? -a : a;
}
/* keys of the keyboard (USB numbers) that are not letters */
static int keyOf( int k )
{
	static const unsigned char more[] = { K_ENTER, K_ESCAPE, K_BACKSPACE, K_TAB, K_SPACE, '-', '=', '[', ']', '\\', 0, ';', '\'', '`', ',', '.', '/' };
	if ( k >= KBD_KEY_A && k <= KBD_KEY_Z )
		return 'a' + k - KBD_KEY_A;
	if ( k >= KBD_KEY_1 && k < KBD_KEY_0 )
		return '1' + k - KBD_KEY_1;
	if ( k == KBD_KEY_0 )
		return '0';
	if ( k >= KBD_KEY_ENTER && k < KBD_KEY_ENTER + (int)sizeof( more ) )
		return more[k - KBD_KEY_ENTER];
	if ( k >= KBD_KEY_F1 && k <= KBD_KEY_F12 )
		return K_F1 + k - KBD_KEY_F1;
	switch ( k )
	{
	case KBD_KEY_RIGHT: return K_RIGHTARROW;
	case KBD_KEY_LEFT: return K_LEFTARROW;
	case KBD_KEY_DOWN: return K_DOWNARROW;
	case KBD_KEY_UP: return K_UPARROW;
	}
	return 0;
}
static void keyboard( void )
{
	static byte was[256], bits;
	maple_device_t *dev = maple_enum_type( 0, MAPLE_FUNC_KEYBOARD );
	kbd_state_t *s = dev ? (kbd_state_t *)maple_dev_status( dev ) : NULL;
	int i, k, now = Sys_Milliseconds();
	static const int mod[8] = { K_CTRL, K_SHIFT, K_ALT, 0, K_CTRL, K_SHIFT, K_ALT, 0 };
	if ( !s )
		return;
	for ( i = 4; i < 0x60; i++ )
	{
		int down = s->key_states[i].is_down;
		if ( down != was[i] && ( k = keyOf( i ) ) )
			Key_Event( k, down, now );
		was[i] = down;
	}
	for ( i = 0; i < 8; i++ )
		if ( ( ( s->last_modifiers.raw ^ bits ) >> i & 1 ) && mod[i] )
			Key_Event( mod[i], s->last_modifiers.raw >> i & 1, now );
	bits = s->last_modifiers.raw;
}
static int controller( int n, float *x, float *y )
{
	maple_device_t *dev = maple_enum_type( n, MAPLE_FUNC_CONTROLLER );
	cont_state_t *c = dev ? (cont_state_t *)maple_dev_status( dev ) : NULL;
	int i, pad = 0;
	*x = *y = 0;
	if ( !c )
		return 0;
	for ( i = 0; i < (int)( sizeof( buttons ) / sizeof( buttons[0] ) ); i++ )
		pad |= c->buttons & buttons[i].button ? buttons[i].pad : 0;
	*x = curve( c->joyx );
	*y = curve( c->joyy );
	return pad | ( c->ltrig > 60 ? PAD_L : 0 ) | ( c->rtrig > 60 ? PAD_R : 0 );
}
void Q_Input( int ms )
{
	maple_device_t *dev;
	float x, y;
	int i, pad;
	for ( i = 1; i < 4; i++ )
	{
		pad = controller( i, &x, &y );
		Q_PadOther( i, pad | q_padOther[i].buttons, x + q_padOther[i].x, y + q_padOther[i].y, ms );
	}
	pad = controller( 0, &x, &y );
	if ( cls.key_dest == key_menu )
		pad |= ( y < -0.5f ? PAD_UP : y > 0.5f ? PAD_DOWN : 0 ) | ( x < -0.5f ? PAD_LEFT : x > 0.5f ? PAD_RIGHT : 0 );
	Q_PadStick( x, y );
	Q_Pad( pad, ms );
	if ( ( dev = maple_enum_type( 0, MAPLE_FUNC_MOUSE ) ) )
	{
		static uint32_t was;
		mouse_state_t *m = (mouse_state_t *)maple_dev_status( dev );
		if ( m )
		{
			Q_Mouse( m->dx, m->dy );
			if ( ( m->buttons ^ was ) & MOUSE_LEFTBUTTON )
				Key_Event( K_MOUSE1, ( m->buttons & MOUSE_LEFTBUTTON ) != 0, Sys_Milliseconds() );
			if ( ( m->buttons ^ was ) & MOUSE_RIGHTBUTTON )
				Key_Event( K_MOUSE2, ( m->buttons & MOUSE_RIGHTBUTTON ) != 0, Sys_Milliseconds() );
			was = m->buttons;
		}
	}
	keyboard();
}

/* ---- the sound chip, see s_chip.h. Its own processor runs the program of KallistiOS. */
static mutex_t chipLock = MUTEX_INITIALIZER;
static uint32_t chipMemory;
static kthread_t *feeder;
static void *feed( void *p )
{
	for ( ; ; )
	{
		RT_SoundFeed();
		thd_sleep( 40 );
	}
	return NULL;
}
qboolean RT_ChipInit( int *base, int *size )
{
	if ( !chipMemory )
	{
		snd_init();
		*size = ( snd_mem_available() - 64 ) & ~31;
		chipMemory = snd_mem_malloc( *size );
	}
	if ( !chipMemory )
		return false;
	*base = chipMemory;
	if ( !feeder && ( feeder = thd_create( 1, feed, NULL ) ) )
		thd_set_prio( feeder, PRIO_DEFAULT - 1 );       /* before the game */
	return feeder != NULL;
}
int RT_ChipTime( void )     /* not Sys_Milliseconds(): that sets the clock of the game, and this comes from threads */
{
	return (int)timer_ms_gettime64();
}
void RT_ChipLock( void ) { mutex_lock( &chipLock ); }
void RT_ChipUnlock( void ) { mutex_unlock( &chipLock ); }
/* Not spu_memload_sq(): the picture may hold the store queues while the game waits for chipLock. */
void RT_ChipPut( int at, const void *data, int size ) { spu_memload( at, (void *)data, size ); }
void RT_ChipGet( int at, void *data, int size ) { spu_memread( data, at, size ); }
int RT_ChipPos( int ch ) { return snd_get_pos( ch ); }
static void order( int ch, int what, int at, int type, int loop, int samples, int rate, int volume, int pan )
{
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
void RT_ChipPlay( int ch, int at, int samples, int how, int rate, int volume, int pan )
{
	order( ch, AICA_CH_CMD_START, at, how == CHIP_RING ? AICA_SM_ADPCM_LS : AICA_SM_ADPCM, how != CHIP_ONCE, samples, rate, volume, pan );
}
void RT_ChipSet( int ch, int volume, int pan )
{
	order( ch, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN, 0, 0, 0, 0, 0, volume, pan );
}
void RT_ChipStop( int ch ) { order( ch, AICA_CH_CMD_STOP, 0, 0, 0, 0, 0, 0, 0 ); }

/* ---- sounds are read while the game goes on */
static semaphore_t readNow = SEM_INITIALIZER( 0 );
static kthread_t *reader;
static void *readSounds( void *p )
{
	for ( ; ; )
	{
		sem_wait( &readNow );
		Snd_Read();
	}
	return NULL;
}
void RT_ReadSoon( void )
{
	if ( !reader )
		reader = thd_create( 1, readSounds, NULL );
	sem_signal( &readNow );
}
void RT_ReadWait( void ) { thd_sleep( 5 ); }
