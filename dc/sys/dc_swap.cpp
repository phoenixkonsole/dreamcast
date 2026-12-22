/*
===============================================================================

	Dreamcast port: sound memory as swap memory for the finished part of the
	scripts. The demo has 68,000 statements (540 KB), a map uses few of them.
	A page of 4 KB comes back in about 2 ms, without a seek of the disc.

===============================================================================
*/
#include <kos.h>
#include <dc/spu.h>
#include <dc/g2bus.h>
#include <dc/sound/sound.h>

#include "../../engine/neo/game/script/PagedStatements.h"

extern const dcSwap_t *dc_scriptSwap;		// script/Script_Program.cpp

namespace {

uint32_t	base;
int			size;

bool Open( int bytes ) {
	if ( base && size >= bytes ) {
		return true;
	}
	if ( base ) {
		snd_mem_free( base );
		base = 0;
	} else if ( snd_init() < 0 ) {
		return false;
	}
	base = snd_mem_malloc( bytes );
	size = base ? bytes : 0;
	return base != 0;
}

void Write( int offset, const void *from, int bytes ) {
	spu_memload( base + offset, from, bytes );
}

void Read( void *to, int offset, int bytes ) {
	spu_memread( to, base + offset, bytes );
}

const dcSwap_t swap = { Open, Write, Read };

}

void DC_SwapInit() {
	dc_scriptSwap = &swap;
}
