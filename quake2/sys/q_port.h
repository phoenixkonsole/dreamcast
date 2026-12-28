/* Comes before every file of the engine (Makefile). GPL-2.0-or-later. */
#ifndef Q_PORT_H
#define Q_PORT_H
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
