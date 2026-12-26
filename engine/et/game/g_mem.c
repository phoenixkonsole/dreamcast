/*
===========================================================================

Wolfenstein: Enemy Territory GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company. 

This file is part of the Wolfenstein: Enemy Territory GPL Source Code (Wolf ET Source Code).  

Wolf ET Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Wolf ET Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Wolf ET Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the Wolf: ET Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Wolf ET Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

//
// g_mem.c
//


#include "g_local.h"

// Ridah, increased this (fixes Dan's crash)

#ifdef ET_PORT    // 16 MB console
#define POOLSIZE ( 160 * 1024 )
#else
#define POOLSIZE    ( 4 * 1024 * 1024 )
#endif

static char memoryPool[POOLSIZE];
static int allocPoint;

void *G_Alloc( int size ) {
	char    *p;

	if ( g_debugAlloc.integer ) {
		G_Printf( "G_Alloc of %i bytes (%i left)\n", size, POOLSIZE - allocPoint - ( ( size + 31 ) & ~31 ) );
	}

	if ( allocPoint + size > POOLSIZE ) {
		G_Error( "G_Alloc: failed on allocation of %u bytes\n", size );
		return NULL;
	}

	p = &memoryPool[allocPoint];

#ifdef ET_PORT
	allocPoint += ( size + 7 ) & ~7;
#else
	allocPoint += ( size + 31 ) & ~31;
#endif

	return p;
}

#ifdef ET_PORT
/* Words of scripts and entities: the same one many times. It lies in the pool only once, nobody writes to it. */
typedef struct word_s { struct word_s *next; char text[4]; } word_t;
static word_t *words[256];
char *G_KeepString( const char *s ) {
	unsigned hash = 0;
	const char *c;
	word_t *w;
	for ( c = s; *c; c++ ) {
		hash = hash * 31 + *c;
	}
	for ( w = words[hash & 255]; w; w = w->next ) {
		if ( !strcmp( w->text, s ) ) {
			return w->text;
		}
	}
	w = G_Alloc( sizeof( w->next ) + strlen( s ) + 1 );
	strcpy( w->text, s );
	w->next = words[hash & 255];
	words[hash & 255] = w;
	return w->text;
}
#endif

void G_InitMemory( void ) {
	allocPoint = 0;
#ifdef ET_PORT
	memset( words, 0, sizeof( words ) );
#endif
}

void Svcmd_GameMem_f( void ) {
	G_Printf( "Game memory status: %i out of %i bytes allocated\n", allocPoint, POOLSIZE );
}
