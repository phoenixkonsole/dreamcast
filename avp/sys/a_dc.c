/* Start, controller and sound on the Dreamcast. (c) 2026 Pascal Papara, see ../LICENSE */
#include <kos.h>
#include <dc/biosfont.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "a_sys.h"
#include "a_chip.h"
#include "a_save.h"

KOS_INIT_FLAGS( INIT_DEFAULT );

#define STACK ( 160 * 1024 )
const char *a_base = A_BASE "/";
static uint32_t *stackEnd;
static char *steps;         /* buttons for tests, see a_host.c */
static int frame;
static void readNote( void );

#ifdef A_WATCH
/* make EXTRA=-DA_WATCH=23: where the game is, every so many ms; written at the end of a test */
#define SEEN 6000
static uint32_t seen[SEEN][7];
static int seenCount;
static void *watch( void *t )
{
	extern char _etext;
	kthread_t *game = t;
	for ( ; seenCount < SEEN; seenCount++ )
	{
		uint32_t *sp, v, *o = seen[seenCount];
		int i, n = 2;
		thd_sleep( A_WATCH );
		o[0] = game->context.pc;
		o[1] = game->context.pr;
		sp = (uint32_t *)game->context.r[15];
		for ( i = 0; i < 400 && n < 7 && (uint32_t)( sp + i ) < _arch_mem_top; i++ )
		{
			v = sp[i];
			if ( v > 0x8c010000 && v < (uint32_t)&_etext && !( v & 1 ) )
				o[n++] = v;
		}
	}
	return NULL;
}
static void watched( void )
{
	int i, k;
	for ( i = 0; i < seenCount; i++ )
	{
		printf( "[AT]" );
		for ( k = 0; k < 7; k++ )
			printf( " %08lx", (unsigned long)seen[i][k] );
		printf( "\n" );
	}
}
#endif

static char *text( const char *name )
{
	FILE *f = fopen( name, "r" );
	char *p;
	int n;
	if ( !f )
		return NULL;
	fseek( f, 0, SEEK_END );
	n = ftell( f );
	rewind( f );
	p = calloc( 1, n + 1 );
	fread( p, 1, n, f );
	fclose( f );
	return p;
}
static void *game( void *a )
{
	uint32_t *p = (uint32_t *)__builtin_frame_address( 0 ) - 64;
	stackEnd = (uint32_t *)thd_get_current()->stack;
	for ( ; p >= stackEnd; p-- )
		*p = 0x57ac57ac;
	A_Main();
	return NULL;
}
int main( int argc, char **argv )
{
	kthread_attr_t attr = { .stack_size = STACK, .prio = PRIO_DEFAULT, .label = "game" };
	thd_join( thd_create_ex( &attr, game, NULL ), NULL );
	return 0;
}
#ifdef A_FILM
static const char *film;
const char *A_FilmPlan( void ) { return film; }
#endif
void A_SysInit( void )
{
#ifdef A_WATCH
	thd_create( 1, watch, thd_get_current() );
#endif
	steps = text( "/cd/avp.steps" );
#ifdef A_FILM
	film = text( "/cd/avp.plan" );
#endif
	A_SaveInit();
	readNote();
}
int A_Milliseconds( void ) { return (int)timer_ms_gettime64(); }

/* what malloc() can still get */
static int left( void ) { return (int)( _arch_mem_top - 65536 - (uint32_t)sbrk( 0 ) ) + mallinfo().fordblks; }
void A_Memory( const char *what )
{
	int n = 0;
	while ( stackEnd[n] == 0x57ac57ac )
		n++;
	printf( "[AVP] %s: %d KB in use, %d KB left, stack %d KB left, video memory %d KB left, picture %d, %d ms\n", what, mallinfo().uordblks / 1024,
		left() / 1024, n / 256, (int)pvr_mem_available() / 1024, frame, A_Milliseconds() );
}
void A_Fatal( const char *t )
{
	char line[41];
	int y = 60;
	printf( "[AVP] FATAL %s\n", t );
	vid_set_mode( DM_640x480, PM_RGB565 );
	vid_clear( 40, 0, 0 );
	for ( ; *t && y < 440; y += 26 )
	{
		int n = strlen( t ) > 40 ? 40 : strlen( t );
		memcpy( line, t, n );
		line[n] = 0;
		bfont_draw_str( vram_s + y * 640 + 80, 640, 0, line );
		t += n;
	}
	thd_sleep( 8000 );
	arch_exit();
	for ( ;; ) { }
}
/* newlib would stop without a word */
void A_NoMemory( int size )
{
	char t[80];
	snprintf( t, sizeof( t ), "Not enough memory for %d bytes", size );
	A_Fatal( t );
}

void A_Frame( void )
{
	static int before, longest, sum;
	int now = A_Milliseconds(), ms = now - before;
	before = now;
	frame++;
	longest = ms > longest ? ms : longest;
#ifdef A_WATCH
	{ static int from; if ( ms > 60 && frame > 500 ) printf( "[SLOW] %d %d %d %d\n", frame, ms, from, seenCount ); from = seenCount; }
#endif
	sum += ms;
	if ( frame % 100 == 0 )
	{
		printf( "[AVP] picture %d: %d ms on average, %d the longest, %d KB left\n", frame, sum / 100, longest, left() / 1024 );
		longest = sum = 0;
	}
	A_SaveFrame();
	if ( steps )        /* =N: the test takes a picture, !N: it ends */
	{
		char *p;
		for ( p = steps; p && *p; p = strchr( p, ' ' ) ? strchr( p, ' ' ) + 1 : NULL )
			if ( ( *p == '=' || *p == '!' ) && atoi( p + 1 ) == frame )
			{
#ifdef A_WATCH
				if ( *p == '!' )
					watched();
#endif
				printf( *p == '=' ? "[SHOT] %05d\n" : "[QUIT] %d\n", frame );
				thd_sleep( 400 );
				before = A_Milliseconds();
			}
	}
}

static int atOnce;
/* ---- controller */
static float curve( int v )
{
	float f = v / 127.0f, a = f < 0 ? -f : f;
	if ( a < 0.12f )
		return 0;
	a = ( a - 0.12f ) / 0.88f;
	a = a > 1 ? 1 : a * ( 0.3f + 0.7f * a );
	return f < 0 ? -a : a;
}
int A_Pad( float *x, float *y )
{
	static const struct { uint32_t button; int pad; } buttons[] = {
		{ CONT_A, PAD_A }, { CONT_B, PAD_B }, { CONT_X, PAD_X }, { CONT_Y, PAD_Y }, { CONT_START, PAD_START },
		{ CONT_DPAD_UP, PAD_UP }, { CONT_DPAD_DOWN, PAD_DOWN }, { CONT_DPAD_LEFT, PAD_LEFT }, { CONT_DPAD_RIGHT, PAD_RIGHT } };
	maple_device_t *dev = maple_enum_type( 0, MAPLE_FUNC_CONTROLLER );
	cont_state_t *c = dev ? (cont_state_t *)maple_dev_status( dev ) : NULL;
	unsigned i;
	int pad = 0;
	*x = *y = 0;
	if ( c )
	{
		for ( i = 0; i < sizeof( buttons ) / sizeof( buttons[0] ); i++ )
			pad |= c->buttons & buttons[i].button ? buttons[i].pad : 0;
		*x = curve( c->joyx );
		*y = curve( c->joyy );
		pad |= ( c->ltrig > 60 ? PAD_L : 0 ) | ( c->rtrig > 60 ? PAD_R : 0 );
	}
	if ( atOnce && frame > 2 )      /* the first line of the menu is this demo */
	{
		pad |= frame < 6 ? PAD_A : 0;
		atOnce = frame < 6;
	}
	return pad | A_Steps( steps, frame, x, y );
}

/* ---- the sound chip */
int AC_Init( void )
{
	static int on;
	if ( !on )
	{
		snd_init();
		printf( "[AVP] sound memory %u KB\n", (unsigned)snd_mem_available() / 1024 );
		on = 1;
	}
	return 1;
}
int AC_Put( const void *data, int size )
{
	uint32_t at = snd_mem_malloc( ( size + 31 ) & ~31 );
	if ( at )
		spu_memload( at, (void *)data, ( size + 3 ) & ~3 );
	else
		printf( "[AVP] sound memory full: %d bytes, %u left\n", size, (unsigned)snd_mem_available() );
	return at;
}
void AC_Free( int at ) { if ( at ) snd_mem_free( at ); }
static void order( int ch, int what, int at, int samples, int loop, int rate, int volume, int pan )
{
	AICA_CMDSTR_CHANNEL( tmp, cmd, chan );
	memset( tmp, 0, sizeof( tmp ) );
	cmd->cmd = AICA_CMD_CHAN;
	cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
	cmd->cmd_id = ch;
	chan->cmd = what;
	chan->base = at;
	chan->type = AICA_SM_ADPCM;
	chan->length = chan->loopend = samples;
	chan->loop = loop;
	chan->freq = rate;
	chan->vol = volume;
	chan->pan = pan;
	snd_sh4_to_aica( tmp, cmd->size );
}
void AC_Play( int ch, int at, int samples, int loop, int rate, int volume, int pan )
{
	order( ch, AICA_CH_CMD_START, at, samples > 65534 ? 65534 : samples, loop, rate, volume, pan );
}
void AC_Set( int ch, int rate, int volume, int pan )
{
	order( ch, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN | AICA_CH_UPDATE_SET_FREQ, 0, 0, 0, rate, volume, pan );
}
void AC_Stop( int ch ) { order( ch, AICA_CH_CMD_STOP, 0, 0, 0, 0, 0, 0 ); }

/* ---- the other demos are programs of their own. A note for them stays in memory that IP.BIN used and
 * nobody uses now: start at once, and how difficult. */
extern int A_Difficulty, A_DifficultyGiven;
#define NOTE ( (volatile uint32_t *)0x8c00f000 )
#define NOTE_SAYS 0x41765021
static void readNote( void )
{
	if ( NOTE[0] == NOTE_SAYS && NOTE[1] < 3 )
	{
		A_Difficulty = NOTE[1];
		A_DifficultyGiven = 1;
		atOnce = 1;
	}
	NOTE[0] = 0;
}
int A_OtherGame( int species, int start )
{
	static const char *const programs[] = { "/cd/MARINE.BIN", "/cd/PREDATOR.BIN", "/cd/ALIEN.BIN" };        /* as in I_PLAYER_TYPE */
	file_t f = fs_open( programs[species], O_RDONLY );
	void *p;
	int n;
	if ( f == FILEHND_INVALID )
		return 0;
	n = fs_total( f );
	if ( start )
	{
		p = memalign( 32, n );
		if ( p && fs_read( f, p, n ) == n )
		{
			fs_close( f );
			snd_shutdown();
			NOTE[0] = NOTE_SAYS;
			NOTE[1] = A_Difficulty;
			dcache_flush_range( (uint32_t)NOTE, 32 );
			arch_exec( p, n );
		}
		A_Fatal( "The other demo cannot be read" );
	}
	fs_close( f );
	return 1;
}
