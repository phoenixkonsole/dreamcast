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

#ifndef __HEAPSCAN_DC_H__
#define __HEAPSCAN_DC_H__

/*
	Dreamcast port: finds out whether anybody still points to an object, by
	looking at every word of the variables, the heap and the stack. A number
	that happens to look like a pointer keeps an object, never the reverse.
	Used between two map segments for declarations and images, which the
	original keeps until the next map.
*/
struct dcHeapObject_t {
	uintptr_t			start;
	unsigned int		size;
	int					index;		// of the caller
	bool				found;
};

// sorts the objects by address; own() tells that the word at "at" is the
// table entry through which the caller itself knows the object. start is
// cleared afterwards.
void DC_FindReferences( dcHeapObject_t *objects, int num, bool (*own)( uintptr_t at, const dcHeapObject_t &object ) );

// Several searches in a row with one look at the memory (a quarter of a
// second): first every search is called once and only says what it looks for,
// all is found. DC_ScanReferences then notes the places of all pointers to
// that, and the searches that follow only read those places again. Nobody may
// store new pointers in between.
bool DC_DeclareReferences( void );		// false: not possible, search one by one
void DC_ScanReferences( void );
void DC_EndReferences( void );

#endif
