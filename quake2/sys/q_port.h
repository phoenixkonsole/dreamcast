/* Comes before every file of the engine (Makefile). GPL-2.0-or-later. */
#ifndef Q_PORT_H
#define Q_PORT_H
#ifdef __linux__
#include <features.h>           /* the program has to start with older libraries, too */
#undef __GLIBC_USE_C2X_STRTOL
#define __GLIBC_USE_C2X_STRTOL 0
#undef __GLIBC_USE_C23_STRTOL
#define __GLIBC_USE_C23_STRTOL 0
#ifdef __x86_64__
__asm__( ".symver fmod, fmod@GLIBC_2.2.5" );
#endif
#endif
#include <stdio.h>
#ifdef _WIN32
#define memalign( to, n ) malloc( n )
#endif
/* saved games and settings go to the memory card: q_save.c */
FILE *Q_fopen( const char *name, const char *mode );
int Q_remove( const char *name );
#define fopen Q_fopen
#define remove Q_remove
#ifdef _WIN32
int Q_fclose( FILE *f );        /* its library has no files that are functions */
#define fclose Q_fclose
#endif
void *Q_ZReal( unsigned size );
#endif
