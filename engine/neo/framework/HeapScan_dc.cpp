/*
===========================================================================

Doom 3 GPL Source Code

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

===========================================================================
*/


#include "sys/platform.h"
#include "framework/HeapScan_dc.h"

#ifdef ID_DREAMCAST_PORT

#ifdef DC_WASM

// the converter tool never changes a map segment; nothing gets freed
void DC_FindReferences( dcHeapObject_t *objects, int num, bool (*)( uintptr_t, const dcHeapObject_t & ) ) {
	for ( int i = 0; i < num; i++ ) {
		objects[i].found = true;
	}
}

#else

#include <algorithm>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifndef DC_HOST_ANALYSIS
#include <arch/arch.h>
#else
#include <sys/syscall.h>
#endif

static dcHeapObject_t *	scanObjects;
static int				scanNum;
static bool				(*scanOwn)( uintptr_t at, const dcHeapObject_t &object );
static unsigned char *	scanPages;		// a bit for every 1 KB with an object
static uintptr_t		scanBase, scanEnd;

static bool Before( const dcHeapObject_t &a, const dcHeapObject_t &b ) {
	return a.start < b.start;
}

static void Mark( uintptr_t at, uintptr_t v ) {
	int lo = 0, hi = scanNum;
	while ( lo < hi ) {
		const int mid = ( lo + hi ) >> 1;
		if ( scanObjects[mid].start <= v ) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	if ( lo == 0 ) {
		return;
	}
	dcHeapObject_t &o = scanObjects[lo - 1];
	// from within itself does not count
	if ( v < o.start + o.size && !o.found && at - o.start >= o.size && !scanOwn( at, o ) ) {
		o.found = true;
	}
}

#if !defined( DC_HOST_ANALYSIS ) && defined( __GNUC__ )
__attribute__((optimize("O3")))		// 12 MB, the rest of the engine is built for size
#endif
#ifdef DC_HOST_ANALYSIS
__attribute__((no_sanitize_address))
#endif
static void ScanRange( uintptr_t from, uintptr_t to ) {
	const uintptr_t skipFrom = (uintptr_t)scanObjects, skipTo = (uintptr_t)( scanObjects + scanNum );
	const uintptr_t base = scanBase, span = scanEnd - scanBase;
	const unsigned char *pages = scanPages;
	for ( const uintptr_t *p = (const uintptr_t *)( ( from + 3 ) & ~(uintptr_t)3 ); (uintptr_t)( p + 1 ) <= to; p++ ) {
		const uintptr_t v = *p - base;
		if ( v < span && ( pages[v >> 13] >> ( ( v >> 10 ) & 7 ) & 1 ) ) {
			if ( (uintptr_t)p < skipFrom || (uintptr_t)p >= skipTo ) {
				Mark( (uintptr_t)p, *p );
			}
		}
	}
}

/*
================
DC_FindReferences
================
*/
#ifdef __GNUC__
__attribute__((noinline))
#endif
void DC_FindReferences( dcHeapObject_t *objects, int num, bool (*own)( uintptr_t at, const dcHeapObject_t &object ) ) {
	if ( num <= 0 ) {
		return;
	}
	jmp_buf regs;
	setjmp( regs );				// the registers count too, now on the stack

	std::sort( objects, objects + num, Before );	// in place, qsort can leave a copy in the heap
	scanObjects = objects;
	scanNum = num;
	scanOwn = own;
	scanBase = objects[0].start & ~(uintptr_t)8191;
	scanEnd = objects[num - 1].start + objects[num - 1].size;
	const size_t numBytes = ( ( scanEnd - scanBase ) >> 13 ) + 1;
	scanPages = (unsigned char *)calloc( numBytes, 1 );
	if ( !scanPages ) {
		for ( int i = 0; i < num; i++ ) {
			objects[i].found = true;
		}
		return;
	}
	for ( int i = 0; i < num; i++ ) {
		for ( uintptr_t k = ( objects[i].start - scanBase ) >> 10; k <= ( objects[i].start + objects[i].size - 1 - scanBase ) >> 10; k++ ) {
			scanPages[k >> 3] |= 1 << ( k & 7 );
		}
	}

#ifndef DC_HOST_ANALYSIS
	// everything behind the code: constants, .data, .bss and then the heap,
	// with the stacks of the other threads
	ScanRange( (uintptr_t)&_etext, (uintptr_t)sbrk( 0 ) );
	ScanRange( (uintptr_t)&regs, _arch_mem_top );
#else
	FILE *f = fopen( "/proc/self/maps", "r" );
	static struct { uintptr_t from, to; } ranges[1024];
	int numRanges = 0;
	char line[512];
	while ( f && numRanges < 1024 && fgets( line, sizeof( line ), f ) ) {
		unsigned long from, to;
		char prot[8];
		if ( sscanf( line, "%lx-%lx %7s", &from, &to, prot ) == 3 && prot[0] == 'r' && prot[1] == 'w'
			&& to - from < 0x8000000 ) {	// not the shadow memory of the address sanitizer
			ranges[numRanges].from = strstr( line, "[stack]" ) ? (uintptr_t)&regs : from;
			ranges[numRanges++].to = to;
		}
	}
	for ( int i = 0; i < numRanges; i++ ) {
		// the sanitizer's threads can unmap something in between
		static int probe[2] = { -1, -1 };
		if ( probe[0] < 0 && pipe( probe ) != 0 ) {
			break;
		}
		for ( uintptr_t page = ranges[i].from; page < ranges[i].to; page = ( page | 4095 ) + 1 ) {
			char c;
			if ( syscall( SYS_write, probe[1], page, 1 ) == 1 && read( probe[0], &c, 1 ) == 1 ) {
				ScanRange( page, std::min( ranges[i].to, ( uintptr_t )( ( page | 4095 ) + 1 ) ) );
			}
		}
	}
	if ( f ) {
		fclose( f );
	}
#endif
	free( scanPages );
	scanPages = NULL;
	for ( int i = 0; i < num; i++ ) {
		objects[i].start = 0;	// not for the next search to find
	}
}

#endif

#endif
