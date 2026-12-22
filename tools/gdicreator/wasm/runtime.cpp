/*
 * Doom 3 Dreamcast port - runtime parts WASI has no version of.
 *
 * WebAssembly is built without exceptions. The engine throws only on errors,
 * and its exception classes start with the message: print it and stop.
 *
 * Licensed under the GPL v3 like the engine it belongs to.
 */
#include <stdio.h>
#include <stdlib.h>

struct termios;

extern "C" {
void *__cxa_allocate_exception( size_t size ) { return malloc( size ); }
void __cxa_throw( void *object, void *, void ( * )( void * ) ) {
	printf( "ERROR: %.1000s\n", (const char *)object );
	fflush( stdout );
	exit( 1 );
}
int system( const char * ) { return -1; }
int tcsetattr( int, int, const struct termios * ) { return 0; }
FILE *tmpfile( void ) { return NULL; }
}
