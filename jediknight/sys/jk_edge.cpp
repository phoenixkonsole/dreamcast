/* The Makefile puts one of these before and one after the game in the linked program. Between
 * them are the variables of the game. JK_LoadGame() uses that. GPL-2.0-or-later. */
#define JOIN2( a, b ) a##b
#define JOIN( a, b ) JOIN2( a, b )
extern "C" {
int JOIN( JK_EDGE, _data )[8] __attribute__( ( aligned( 32 ), section( ".data" ) ) ) = { 1, 2, 3, 4, 5, 6, 7, 8 };
int JOIN( JK_EDGE, _bss )[8] __attribute__( ( aligned( 32 ), section( ".bss" ) ) );
}
