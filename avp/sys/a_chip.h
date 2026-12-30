/* The sound chip: a_dc.c on the Dreamcast, a_host.c only counts. Samples are 4 bit ADPCM of Yamaha. */
#ifndef A_CHIP_H
#define A_CHIP_H
int AC_Init( void );
int AC_Put( const void *data, int size );       /* address in the memory of the chip, 0: full */
void AC_Free( int at );
void AC_Play( int ch, int at, int samples, int loop, int rate, int volume, int pan );   /* 0..255, pan 128 is the middle */
void AC_Set( int ch, int rate, int volume, int pan );
void AC_Stop( int ch );
#define AC_CHANNELS 60          /* the last four are for films */
#endif
