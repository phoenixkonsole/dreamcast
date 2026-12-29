/* saved games, packed in memory and on the memory card (rt_save.c) */
#include <stdio.h>
#define RT_SETTINGS "settings.svg"               // what the menus change (rt_pad.c), not a saved game
void RT_SaveInit( void );
void RT_SaveIdle( void );                       // once per picture
const char *RT_SaveMessage( void );             // for the player, or NULL
int RT_SaveOpen( const char *path, const char *mode, FILE **out );
int RT_SaveRename( const char *from, const char *to );
int RT_SaveRemove( const char *path );
int RT_SaveList( const char *dir, const char *ext, const char **names, int max );
void *RT_Pack( const void *data, int size, int *packedSize );
int RT_Unpack( const void *packed, int packedSize, void *data, int size );
