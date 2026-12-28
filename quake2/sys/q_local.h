/* What the parts of the system layer share. GPL-2.0-or-later. */
#ifndef Q_LOCAL_H
#define Q_LOCAL_H
#ifdef __DREAMCAST__
#define Q_BASE "/cd"
#else
#define Q_BASE "."
#endif
/* q_files.c */
qboolean Q_DiscRead( unsigned sector, void *to, int size );
int Q_FileAt( const char *name, int *size );
void R_DropWorld( void );           /* r_main.c: the level goes, the next one needs its place */
extern int fs_reads, fs_jumps, fs_kb, fs_ms;
/* q_save.c */
void Q_SaveInit( void );
void Q_SaveIdle( void );
/* q_pad.c */
enum { PAD_A = 1, PAD_B = 2, PAD_X = 4, PAD_Y = 8, PAD_START = 16, PAD_UP = 32, PAD_DOWN = 64, PAD_LEFT = 128, PAD_RIGHT = 256,
	PAD_L = 512, PAD_R = 1024 };
void Q_PadInit( void );
void Q_Pad( int buttons, int ms );
void Q_PadLook( float x, float y );     /* -1 to 1, for the test script */
void Q_PadStick( float x, float y );
void Q_Mouse( int x, int y );
void Q_PadOther( int player, int buttons, float x, float y, int ms );      /* 1 to 3: players 2 to 4 */
extern int q_padTest;
extern struct pad_s { int buttons; float x, y; } q_padOther[4];     /* the test script */
/* q_dc.c or q_pc.c */
void Q_Init( void );
void Q_Input( int ms );
void Q_Fatal( const char *text ) __attribute__( ( noreturn ) );
void Q_Memory( const char *what );
/* q_auto.c */
void Q_Steps( void );
void Q_Loop( char *commands );
#endif
