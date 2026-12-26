/*
===============================================================================

	Dreamcast port: the echo of a room, see dc_reverb.h.

	The processor does the 128 steps for every sample. A step computes
	X * Y + B, the result is there for the next step. It may also start one
	access to the delay memory (odd steps only), what was read can be taken
	over two steps later. Addresses count down by one with every sample, so
	what is written to n is found at n + delay later.

===============================================================================
*/
#include <math.h>
#include <string.h>

#include "dc_reverb.h"

namespace {

const int COMB[REVERB_COMBS] = { 1116, 1277, 1422, 1557, 1188, 1356, 1491, 1617 };	// first four: left
const int PASS[4] = { 556, 225, 441, 341 };
const int BEFORE = 600;							// the first echo comes after 14 ms

// where things are in the program
const int FIRST_COMB = 8;						// 4 steps each
const int FIRST_SUM = FIRST_COMB + 4 * REVERB_COMBS;
const int SIDE = 12;							// 4 for the sum, 2 * 4 for the passes

// MADRS: write and read address of each delay
const int M_BEFORE = 0, M_COMB = 2, M_PASS = M_COMB + 2 * REVERB_COMBS;
// inputs, filled from memory
const int IN_COMB = 0, IN_BEFORE = REVERB_COMBS, IN_PASS = IN_BEFORE + 1, IN_MIXER = 0x20;
const int T_COMB = 0, T_PASS = 32;

enum source_t { TEMP, INPUT };
enum add_t { ZERO, ADD_TEMP, ADD_LAST };

struct builder_t {
	reverbProgram_t &p;

	void Calc( int step, source_t x, int index, add_t b ) {
		unsigned short *w = p.mpro[step];
		w[0] |= ( x == TEMP ? index : 0 ) << 9;
		w[1] |= ( x == INPUT ) << 15 | 1 << 13 | ( x == INPUT ? index : 0 ) << 7;	// Y: the coefficient of the step
		w[2] |= b == ZERO ? 2 : b == ADD_LAST ? 1 : 0;
	}
	void ToTemp( int step, int index ) {		// result of the step before
		p.mpro[step][0] |= 1 << 8 | index << 1;
	}
	void Write( int step, int address ) {		// the same into the delay memory
		p.mpro[step][2] |= 1 << 14;
		p.mpro[step][3] |= address << 9;
	}
	void Read( int step, int address, int input ) {
		p.mpro[step][2] |= 1 << 13;
		p.mpro[step][3] |= address << 9;
		// Steps that compute with an input take it from the same field: the
		// number is only of interest there, IWA is a field of its own
		p.mpro[step + 2][1] |= 1 << 6 | input << 1;
	}
	void Out( int step, int output ) {
		p.mpro[step][2] |= 1 << 12 | output << 8;
	}
};

unsigned short Fixed( float f ) {
	int i = (int)floorf( f * 4096.0f + 0.5f );
	i = i > 4095 ? 4095 : i < -4096 ? -4096 : i;
	return (unsigned short)( i << 3 );
}

}	// namespace

void DC_ReverbProgram( reverbProgram_t &p ) {
	memset( &p, 0, sizeof( p ) );
	builder_t b = { p };
	int address = 0;

	p.madrs[M_BEFORE] = address;
	p.madrs[M_BEFORE + 1] = address + BEFORE;
	address += BEFORE + 1;
	for ( int i = 0; i < REVERB_COMBS; i++ ) {
		p.madrs[M_COMB + i * 2] = address;
		p.madrs[M_COMB + i * 2 + 1] = address + COMB[i];
		address += COMB[i] + 1;
	}
	for ( int i = 0; i < 4; i++ ) {
		p.madrs[M_PASS + i * 2] = address;
		p.madrs[M_PASS + i * 2 + 1] = address + PASS[i];
		address += PASS[i] + 1;
	}

	b.Calc( 0, INPUT, IN_MIXER, ZERO );
	b.Write( 1, M_BEFORE );
	b.Read( 3, M_BEFORE + 1, IN_BEFORE );
	b.Read( 5, M_COMB + 1, IN_COMB );
	for ( int i = 0; i < REVERB_COMBS; i++ ) {
		// y = damping * y before + feedback * delayed + new
		const int s = FIRST_COMB + i * 4;
		b.Calc( s, TEMP, T_COMB + i * 2 + 1, ZERO );
		b.Calc( s + 1, INPUT, IN_COMB + i, ADD_LAST );
		b.ToTemp( s + 2, T_COMB + i * 2 );
		b.Calc( s + 2, INPUT, IN_BEFORE, ADD_LAST );
		b.Write( s + 3, M_COMB + i * 2 );
		if ( i + 1 < REVERB_COMBS ) {
			b.Read( s + 1, M_COMB + i * 2 + 3, IN_COMB + i + 1 );
		}
	}
	for ( int side = 0; side < 2; side++ ) {
		int s = FIRST_SUM + side * SIDE;
		for ( int i = 0; i < 4; i++ ) {
			b.Calc( s + i, INPUT, IN_COMB + side * 4 + i, i ? ADD_LAST : ZERO );
		}
		for ( int k = 0; k < 2; k++ ) {
			// v = x + 0.5 * delayed, out = delayed - 0.5 * v
			const int n = side * 2 + k, m = M_PASS + n * 2;
			b.Read( s + 1 + k * 2, m + 1, IN_PASS + n );
			const int a = s + 4 + k * 4;
			b.Calc( a, INPUT, IN_PASS + n, ADD_LAST );
			b.ToTemp( a + 1, T_PASS + n );
			b.Write( a + 1, m );
			b.Calc( a + 2, TEMP, T_PASS + n, ZERO );
			b.Calc( a + 3, INPUT, IN_PASS + n, ADD_LAST );
			p.coef[a] = Fixed( 0.5f );
			p.coef[a + 2] = Fixed( -0.5f );
			p.coef[a + 3] = Fixed( 1.0f );
		}
		b.Out( s + SIDE, side );
	}
	DC_ReverbCoefs( p, 1.0f, 0.4f, 0.0f );
}

void DC_ReverbCoefs( reverbProgram_t &p, float seconds, float damping, float level ) {
	float sum = 0.0f;
	for ( int i = 0; i < REVERB_COMBS; i++ ) {
		const float g = powf( 10.0f, -3.0f * COMB[i] / ( seconds * 44100.0f ) );
		const int s = FIRST_COMB + i * 4;
		p.coef[s] = Fixed( damping );
		p.coef[s + 1] = Fixed( g * ( 1.0f - damping ) );
		p.coef[s + 2] = Fixed( 0.25f );
		sum += 1.0f / ( 1.0f - g * g );
	}
	// about as loud for a long echo as for a short one: the level goes in
	// front, so that the delays do not overflow
	p.coef[0] = Fixed( level * 4.0f / sqrtf( sum ) );
	for ( int i = 0; i < 4; i++ ) {
		p.coef[FIRST_SUM + i] = p.coef[FIRST_SUM + SIDE + i] = Fixed( 0.99f );
	}
}
