/* Comes before every file of the engine (Makefile). GPL-2.0-or-later. */
#ifndef Q_PORT_H
#define Q_PORT_H
#include <stdio.h>
/* saved games and settings go to the memory card: q_save.c */
FILE *Q_fopen( const char *name, const char *mode );
int Q_remove( const char *name );
#ifndef Q_REAL_FILES
#define fopen Q_fopen
#define remove Q_remove
#endif
void *Q_ZReal( unsigned size );
#endif
