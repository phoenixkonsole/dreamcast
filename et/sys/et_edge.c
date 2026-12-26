/* The Makefile puts one of these before and one after each module in the linked program. Between
 * them are the variables of the module. RT_LoadModule() uses that. GPL-3.0-or-later. */
#define JOIN2( a, b ) a##b
#define JOIN( a, b ) JOIN2( a, b )
int JOIN( RT_EDGE, _data )[8] __attribute__( ( aligned( 32 ), section( ".data" ) ) ) = { 1, 2, 3, 4, 5, 6, 7, 8 };
int JOIN( RT_EDGE, _bss )[8] __attribute__( ( aligned( 32 ), section( ".bss" ) ) );
