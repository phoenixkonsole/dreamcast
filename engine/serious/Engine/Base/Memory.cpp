/* Copyright (c) 2002-2012 Croteam Ltd. 
This program is free software; you can redistribute it and/or modify
it under the terms of version 2 of the GNU General Public License as published by
the Free Software Foundation


This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program; if not, write to the Free Software Foundation, Inc.,
51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA. */

#include "Engine/StdH.h"

#include <Engine/Base/Memory.h>
#include <Engine/Base/Translation.h>

#include <Engine/Base/ErrorReporting.h>

/* rcg10282005  "new.h" is deprecated in newer C++ standards... --ryan. */
#ifdef _MSC_VER
#include <new.h>
#else
#include <new>
#endif

FLOAT _bCheckAllAllocations = FALSE;

#ifdef PLATFORM_WIN32
/*
 * Declarations for setting up the 'new_handler'.
 */
_CRTIMP int __cdecl _query_new_mode( void );
_CRTIMP int __cdecl _set_new_mode( int );        

#ifndef _PNH_DEFINED
typedef int (__cdecl * _PNH)( size_t );
#define _PNH_DEFINED
#endif

/*_CRTIMP _PNH __cdecl _query_new_handler( void );
_CRTIMP _PNH __cdecl _set_new_handler( _PNH );*/

#ifndef NDEBUG
// include this for debug version of operator new
#pragma comment (lib, "msvcrtd.lib")
#endif

// include user32 library (because of message box)
#pragma comment (lib, "user32.lib")
#endif


// if not enough memory
#ifdef _MSC_VER
int NewHandler(size_t size)
{
  // terminate program
  FatalError(TRANS("Not enough memory (%d bytes needed)!"), size);
  return 0;
}
#else
void NewHandler(void)
{
#ifdef SAM_PORT
  extern void Sam_Trace(void);
  Sam_Trace();
#endif
  // terminate program
  FatalError(TRANS("Not enough memory!"));
}
#endif

/* Static class used for initializing memory handlers. */
static class CMemHandlerInit {
public:
  // constructor
  CMemHandlerInit(void);
} MemHandlerInit;

CMemHandlerInit::CMemHandlerInit(void)
{
  // set our not-enough-memory handler
  _set_new_handler(NewHandler);
  // make malloc use that handler
  #ifdef _MSC_VER
  _set_new_mode(1);
  #endif
}

#undef AllocMemory

#ifdef SAM_PORT
#include <malloc.h>
enum { ARENA_SHIFT = 15, ARENA_BLOCK = 1<<ARENA_SHIFT,
       // The rest is for the header of the next piece of the heap. Not more: a small
       // piece of somebody else would fit in and look like a part of this block.
       ARENA_ROOM = ARENA_BLOCK-8 };
struct ArenaBlock { INDEX ctParts;  size_t ulUsed; };
static UBYTE _aubArena[1<<(32-ARENA_SHIFT-3)];  // a bit for each block of the address space
static ArenaBlock *_pabArena = NULL;
static INDEX _iUseArena = 0;

CUseArena::CUseArena(void)  { _iUseArena++; }
CUseArena::~CUseArena(void) { _iUseArena--; }

static inline ArenaBlock *ArenaOf( const void *pv)
{
  const size_t ul = size_t(pv)>>ARENA_SHIFT;
  return (_aubArena[ul>>3]>>(ul&7))&1 ? (ArenaBlock*)(ul<<ARENA_SHIFT) : NULL;
}

void *ArenaAlloc( size_t size)
{
  size = (size+3)&~3;
  if( _pabArena==NULL || _pabArena->ulUsed+size>ARENA_ROOM) {
    ArenaBlock *pab = (ArenaBlock*)memalign( ARENA_BLOCK, ARENA_ROOM);
    if( pab==NULL) return malloc( size);
    pab->ctParts = 0;
    pab->ulUsed = sizeof(ArenaBlock);
    const size_t ul = size_t(pab)>>ARENA_SHIFT;
    _aubArena[ul>>3] |= 1<<(ul&7);
    ArenaBlock *pabOld = _pabArena;
    _pabArena = pab;
    if( pabOld!=NULL && pabOld->ctParts==0) { pabOld->ctParts = 1;  FreeMemory( pabOld+1); }
  }
  void *pv = (UBYTE*)_pabArena+_pabArena->ulUsed;
  _pabArena->ulUsed += size;
  _pabArena->ctParts++;
  return pv;
}

// TRUE if it was from there
static BOOL ArenaFree( void *pv)
{
  ArenaBlock *pab = ArenaOf(pv);
  if( pab==NULL) return FALSE;
  if( --pab->ctParts==0) {
    pab->ulUsed = sizeof(ArenaBlock);
    if( pab!=_pabArena) {
      const size_t ul = size_t(pab)>>ARENA_SHIFT;
      _aubArena[ul>>3] &= ~(1<<(ul&7));
      free( pab);
    }
  }
  return TRUE;
}

// set by the program: gives something back, or FALSE
BOOL (*samMakeRoom)(void) = NULL;

static void *Malloc( size_t size)
{
  void *pv = malloc( size);
  while( pv==NULL && samMakeRoom!=NULL && samMakeRoom()) pv = malloc( size);
  return pv;
}

static void *NewMemory( size_t size)
{
  if( _iUseArena>0 && size<=2048) return ArenaAlloc( size);
  void *pv = Malloc( size>0 ? size : 1);
  if( pv==NULL) FatalError( TRANS("Not enough memory (%d bytes needed)!"), INDEX(size));
  return pv;
}
void *operator new( size_t size)   { return NewMemory( size); }
void *operator new[]( size_t size) { return NewMemory( size); }
void operator delete( void *pv) throw()   { if( pv!=NULL && !ArenaFree( pv)) free( pv); }
void operator delete[]( void *pv) throw() { if( pv!=NULL && !ArenaFree( pv)) free( pv); }
#endif


void *AllocMemory( SLONG memsize )
{
  void *pmem;
  ASSERTMSG(memsize>0, "AllocMemory: Block size is less or equal zero.");
  if (_bCheckAllAllocations) {
    _CrtCheckMemory();
  }
#ifdef SAM_PORT
  if (_iUseArena>0 && memsize<=2048) return ArenaAlloc( memsize);
  pmem = Malloc( memsize);
#else
  pmem = malloc( memsize);
#endif
  // memory handler asures no null results here?!
  if (pmem==NULL) {
    _CrtCheckMemory();
    FatalError(TRANS("Not enough memory (%d bytes needed)!"), memsize);
  }
  return pmem;
}

#ifdef _MSC_VER
#ifndef NDEBUG
void *_debug_AllocMemory( SLONG memsize, int iType, const char *strFile, int iLine)
{
  void *pmem;
  ASSERTMSG(memsize>0, "AllocMemory: Block size is less or equal zero.");

  if (_bCheckAllAllocations) {
    _CrtCheckMemory();
  }
  pmem = _malloc_dbg( memsize, iType, strFile, iLine);
  // memory handler asures no null results here?!
  if (pmem==NULL) {
    _CrtCheckMemory();
    FatalError(TRANS("Not enough memory (%d bytes needed)!"), memsize);
  }
  return pmem;
}
#endif
#endif

void *AllocMemoryAligned( SLONG memsize, SLONG slAlignPow2)
{
  ASSERT(slAlignPow2 >= (sizeof (void*) * 2));
  size_t ulMem = (size_t)AllocMemory(memsize+slAlignPow2*2);
  size_t ulMemAligned = ((ulMem+slAlignPow2-1) & ~(slAlignPow2-1)) + slAlignPow2;
  ((size_t *)ulMemAligned)[-1] = ulMem;
  return (void*)ulMemAligned;
}
void FreeMemoryAligned( void *memory)
{
  FreeMemory((void*) ( ( (size_t*)memory )[-1] ) );
}

// All empty strings are this one: a level has thousands, and the smallest block
// of the heap is 16 bytes.
static char _strEmpty[4] = "";

void FreeMemory( void *memory )
{
  if (memory==_strEmpty) return;
  if (ArenaFree( memory)) return;
  ASSERTMSG(memory!=NULL, "FreeMemory: NULL pointer input.");
  free( (char *)memory);
}

void ResizeMemory( void **ppv, SLONG slSize )
{
  if (_bCheckAllAllocations) {
    _CrtCheckMemory();
  }
  if (*ppv==_strEmpty) {
    *ppv = AllocMemory(slSize>0 ? slSize : 1);
    *(char*)*ppv = 0;
    return;
  }
  ArenaBlock *pab = ArenaOf( *ppv);
  if (pab!=NULL) {
    void *pvNew = AllocMemory( slSize);
    const SLONG slRest = size_t(pab)+ARENA_ROOM-size_t(*ppv);
    memcpy( pvNew, *ppv, slSize<slRest ? slSize : slRest);
    ArenaFree( *ppv);
    *ppv = pvNew;
    return;
  }
  void *pv = realloc(*ppv, slSize);
  // memory handler asures no null results here?!
  if (pv==NULL) {
    _CrtCheckMemory();
    FatalError(TRANS("Not enough memory (%d bytes needed)!"), slSize);
  }
  *ppv = pv;
}

void GrowMemory( void **ppv, SLONG newSize )
{
  ResizeMemory(ppv, newSize);
}

void ShrinkMemory( void **ppv, SLONG newSize )
{
  ResizeMemory(ppv, newSize);
}


/*
 * Allocate a copy of a string. - fatal error if not enough memory.
 */
char *StringDuplicate(const char *strOriginal) {
  // get the size
  SLONG slSize = strlen(strOriginal)+1;
  if (slSize==1) return _strEmpty;
  // allocate that much memory
  char *strCopy = (char *)AllocMemory(slSize);
  // copy it there
  memcpy(strCopy, strOriginal, slSize);
  // result is the pointer to the copied string
  return strCopy;
}



// return position where we encounter zero byte or iBytes
INDEX FindZero( UBYTE *pubMemory, INDEX iBytes)
{
  for( INDEX i=0; i<iBytes; i++) if( pubMemory[i]==0) return i;
  return iBytes;
}
