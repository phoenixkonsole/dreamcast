/* The window of the program for PCs, q_win.c. GPL-2.0-or-later. */
#ifndef Q_WIN_H
#define Q_WIN_H
void Win_Folder( void );            /* where the program is, there is its data */
void Win_Open( void );
void Win_Size( int *w, int *h );
void Win_Show( void );
void *Win_GL( const char *name );
void Win_Input( int ms );
int Win_Sound( void );
void Win_Lock( int on );
void Win_Fatal( const char *text );
void Chip_Mix( short *out, int count );
#endif
