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
bool DC_DeclareReferences( void ) { return false; }
void DC_ScanReferences( void ) {}
void DC_EndReferences( void ) {}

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
static unsigned char *	scanPages;		// a bit for every 64 bytes with an object
static uintptr_t		scanBase, scanEnd;

// see DC_DeclareReferences
enum scanMode_t { SCAN_ALL, SCAN_DECLARE, SCAN_NOTED };
static scanMode_t		scanMode;
static const int		MAX_NOTED = 64 * 1024;
static unsigned short *	noted;			// words since the last place, 0: 65535 more
static uintptr_t		lastNoted;
static int				numNoted;
static bool				noting;

static void Note( uintptr_t at ) {
	uintptr_t words = ( at - lastNoted ) >> 2;		// upwards, also from one range to the next
	for ( ; words > 0xffff && numNoted < MAX_NOTED; words -= 0xffff ) {
		noted[numNoted++] = 0;
	}
	if ( numNoted < MAX_NOTED ) {
		noted[numNoted++] = words;
	}
	lastNoted = at;
}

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
	const uintptr_t skipFrom = noting ? (uintptr_t)noted : (uintptr_t)scanObjects;
	const uintptr_t skipTo = noting ? (uintptr_t)( noted + MAX_NOTED ) : (uintptr_t)( scanObjects + scanNum );
	const uintptr_t base = scanBase, span = scanEnd - scanBase;
	const unsigned char *pages = scanPages;
	for ( const uintptr_t *p = (const uintptr_t *)( ( from + 3 ) & ~(uintptr_t)3 ); (uintptr_t)( p + 1 ) <= to; p++ ) {
		const uintptr_t v = *p - base;
		if ( v < span && ( pages[v >> 9] >> ( ( v >> 6 ) & 7 ) & 1 ) ) {
			if ( (uintptr_t)p < skipFrom || (uintptr_t)p >= skipTo ) {
				if ( !noting ) {
					Mark( (uintptr_t)p, *p );
				} else {
					Note( (uintptr_t)p );
				}
			}
		}
	}
}

static void AddPages( const dcHeapObject_t *objects, int num ) {
	for ( int i = 0; i < num; i++ ) {
		for ( uintptr_t k = ( objects[i].start - scanBase ) >> 6; k <= ( objects[i].start + objects[i].size - 1 - scanBase ) >> 6; k++ ) {
			scanPages[k >> 3] |= 1 << ( k & 7 );
		}
	}
}

static void ScanMemory( uintptr_t stack ) {
#ifndef DC_HOST_ANALYSIS
	// everything behind the code: constants, .data, .bss and then the heap,
	// with the stacks of the other threads
	ScanRange( (uintptr_t)&_etext, (uintptr_t)sbrk( 0 ) );
	ScanRange( stack, _arch_mem_top );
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
			ranges[numRanges].from = strstr( line, "[stack]" ) ? stack : from;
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
}

static void ForgetStarts( dcHeapObject_t *objects, int num ) {
	for ( int i = 0; i < num; i++ ) {
		objects[i].start = 0;	// not for the next search to find
	}
}

static void AllFound( dcHeapObject_t *objects, int num ) {
	for ( int i = 0; i < num; i++ ) {
		objects[i].found = true;
	}
}

/*
================
DC_DeclareReferences, DC_ScanReferences, DC_EndReferences
================
*/
bool DC_DeclareReferences( void ) {
#ifndef DC_HOST_ANALYSIS
	scanBase = (uintptr_t)&_etext & ~(uintptr_t)511;
	scanEnd = (uintptr_t)sbrk( 0 );
	scanPages = (unsigned char *)calloc( ( ( scanEnd - scanBase ) >> 9 ) + 1, 1 );
	noted = scanPages ? (unsigned short *)malloc( MAX_NOTED * sizeof( noted[0] ) ) : NULL;
	// without room every search looks for itself
	if ( noted ) {
		scanMode = SCAN_DECLARE;
	} else {
		free( scanPages );
		scanPages = NULL;
	}
#endif
	return scanMode == SCAN_DECLARE;
}

#ifdef __GNUC__
__attribute__((noinline))
#endif
void DC_ScanReferences( void ) {
	if ( scanMode != SCAN_DECLARE ) {
		return;
	}
	jmp_buf regs;
	setjmp( regs );
	numNoted = 0;
	lastNoted = 0;
	noting = true;
	ScanMemory( (uintptr_t)&regs );
	noting = false;
	free( scanPages );
	scanPages = NULL;
	scanMode = SCAN_NOTED;
#ifdef DC_SCANCHECK
	printf( "[SCAN] %d places\n", numNoted );
#endif
	if ( numNoted == MAX_NOTED ) {
		DC_EndReferences();
	}
}

void DC_EndReferences( void ) {
	scanMode = SCAN_ALL;
	free( noted );
	noted = NULL;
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
	if ( scanMode == SCAN_DECLARE ) {
		AddPages( objects, num );
		AllFound( objects, num );
		ForgetStarts( objects, num );
		return;
	}
	jmp_buf regs;
	setjmp( regs );				// the registers count too, now on the stack

	std::sort( objects, objects + num, Before );	// in place, qsort can leave a copy in the heap
	scanObjects = objects;
	scanNum = num;
	scanOwn = own;
	if ( scanMode == SCAN_NOTED ) {
		uintptr_t at = 0;
		for ( int i = 0; i < numNoted; i++ ) {
			at += ( noted[i] ? noted[i] : 0xffff ) * 4;
			if ( noted[i] && ( at < (uintptr_t)objects || at >= (uintptr_t)( objects + num ) ) ) {
				Mark( at, *(const uintptr_t *)at );
			}
		}
#ifdef DC_SCANCHECK
		for ( int i = 0; i < num; i++ ) {
			objects[i].index |= objects[i].found << 30;
			objects[i].found = false;
		}
		scanMode = SCAN_ALL;
#else
		ForgetStarts( objects, num );
		return;
#endif
	}
	scanBase = objects[0].start & ~(uintptr_t)511;
	scanEnd = objects[num - 1].start + objects[num - 1].size;
	scanPages = (unsigned char *)calloc( ( ( scanEnd - scanBase ) >> 9 ) + 1, 1 );
	if ( !scanPages ) {
		AllFound( objects, num );
		return;
	}
	AddPages( objects, num );
	ScanMemory( (uintptr_t)&regs );
	free( scanPages );
	scanPages = NULL;
#ifdef DC_SCANCHECK
	if ( noted ) {
		int only[2] = { 0, 0 };
		for ( int i = 0; i < num; i++ ) {
			const bool f = objects[i].index >> 30 & 1;
			objects[i].index &= ~( 1 << 30 );
			if ( f != objects[i].found ) {
				only[f]++;
			}
		}
		printf( "[SCAN] %d objects, %d places, %d found only by looking at all, %d only by the places\n", num, numNoted, only[0], only[1] );
		scanMode = SCAN_NOTED;
	}
#endif
	ForgetStarts( objects, num );
}

#endif

#endif
