/* The game as a program for the PC, without a window, for tests:
 *   avp-marine.bin FOLDER
 * A_STEPS="from-to:buttons[,x,y] ..." presses buttons in the pictures from..to (A B X Y S U D L R l r, l and r are
 * the triggers), A_SHOT="10 20" writes these pictures to A_SHOTDIR, A_FRAMES ends it, A_MS is the time of a picture. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <time.h>
#include "a_sys.h"
const char *a_base = "./";
static int frame, ms = 33;
extern unsigned char a_picture[];
extern int a_triangles, a_blended;

void A_SysInit( void ) { if ( getenv( "A_MS" ) ) ms = atoi( getenv( "A_MS" ) ); }
int A_Milliseconds( void )
{
	static int extra;
	return frame * ms + ( extra++ / 1000 );     /* loops that wait come to an end */
}
int A_Pad( float *x, float *y )
{
	static const char names[] = "ABXYSUDLRlr";
	const char *p = getenv( "A_STEPS" );
	int pad = 0, a, b, n;
	*x = *y = 0;
	while ( p && *p )
	{
		if ( sscanf( p, "%d-%d:%n", &a, &b, &n ) >= 2 )
		{
			if ( frame >= a && frame <= b )
			{
				const char *q = p + n;
				for ( ; *q && *q != ' ' && *q != ','; q++ )
					if ( strchr( names, *q ) )
						pad |= 1 << ( strchr( names, *q ) - names );
				if ( *q == ',' )
					sscanf( q, ",%f,%f", x, y );
			}
		}
		p = strchr( p, ' ' );
		p = p ? p + 1 : NULL;
	}
	return pad;
}
void A_Frame( void )
{
	const char *p = getenv( "A_SHOT" ), *d = getenv( "A_SHOTDIR" );
	char name[256];
	frame++;
	for ( ; p && *p; p = strchr( p, ' ' ) ? strchr( p, ' ' ) + 1 : "" )
		if ( atoi( p ) == frame )
		{
			FILE *f;
			snprintf( name, sizeof( name ), "%s/%05d.ppm", d ? d : ".", frame );
			if ( ( f = fopen( name, "wb" ) ) )
			{
				fprintf( f, "P6 640 480 255\n" );
				fwrite( a_picture, 1, 640 * 480 * 3, f );
				fclose( f );
			}
			printf( "[AVP] picture %d: %d triangles, %d blended\n", frame, a_triangles, a_blended );
		}
	if ( getenv( "A_FRAMES" ) && frame >= atoi( getenv( "A_FRAMES" ) ) )
	{
		A_Memory( "end" );
		exit( 0 );
	}
}
void A_Memory( const char *what ) { printf( "[AVP] %s: %d KB in use, picture %d\n", what, (int)( mallinfo2().uordblks + mallinfo2().hblkhd ) / 1024, frame ); fflush( stdout ); }
void A_Fatal( const char *t ) { printf( "[AVP] FATAL %s\n", t ); fflush( stdout ); abort(); }
FILE *A_SaveOpen( const char *name, int write )
{
	const char *d = getenv( "A_SAVES" );
	char path[256], *p;
	if ( !d )
		return NULL;
	snprintf( path, sizeof( path ), "%s/%s", d, name );
	for ( p = path + strlen( d ) + 1; *p; p++ )
		if ( *p == '/' || *p == '\\' )
			*p = '_';
	return fopen( path, write ? "wb" : "rb" );
}
int main( int c, char **v )
{
	static char base[256];
	if ( c > 1 )
	{
		snprintf( base, sizeof( base ), "%s/", v[1] );
		a_base = base;
	}
	setvbuf( stdout, NULL, _IOLBF, 0 );
	A_Main();
	return 0;
}
#include "a_chip.h"
int AC_Init( void ) { return 1; }
int AC_Put( const void *d, int size ) { static int at = 32; int a = at; at += ( size + 31 ) & ~31; return a; }
void AC_Free( int at ) { }
void AC_Play( int ch, int at, int n, int loop, int rate, int v, int p )
{
	if ( getenv( "A_SOUNDS" ) )
		printf( "[SND] picture %d: channel %d, %d samples%s, %d Hz, volume %d, side %d\n", frame, ch, n, loop ? " again and again" : "", rate, v, p );
}
void AC_Set( int ch, int r, int v, int p ) { }
void AC_Stop( int ch ) { }
int A_OtherGame( int start ) { if ( start ) A_Fatal( "the other game" ); return 1; }
