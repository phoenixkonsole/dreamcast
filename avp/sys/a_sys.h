/* What the Dreamcast (a_dc.c) and the test program for the PC (a_host.c) give to the rest of avp/sys. */
#ifndef A_SYS_H
#define A_SYS_H
#ifdef __cplusplus
extern "C" {
#endif
enum { PAD_A = 1, PAD_B = 2, PAD_X = 4, PAD_Y = 8, PAD_START = 16, PAD_UP = 32, PAD_DOWN = 64,
	PAD_LEFT = 128, PAD_RIGHT = 256, PAD_L = 512, PAD_R = 1024 };

extern const char *a_base;                      /* folder of the game data, with a / at the end */
void A_SysInit( void );
int A_Milliseconds( void );
int A_Pad( float *x, float *y );                /* PAD_*, the stick from -1 to 1, right and down */
int A_Steps( const char *steps, int frame, float *x, float *y );    /* for tests */
void A_Frame( void );                           /* after every picture */
void A_Memory( const char *what );
void A_Fatal( const char *text );
void A_Main( void );
void A_MovieFrame( void );
#ifdef __cplusplus
}
#endif
#endif
