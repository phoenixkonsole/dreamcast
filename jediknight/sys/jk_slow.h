/* Memory for what is seldom needed: on the Dreamcast it is the video memory, slow to read and only
 * by words. Places and sizes are multiples of 4. Something new in a slot throws out the old. */
enum { JK_SLOW_PIECES, JK_SLOW_SHADERS, JK_SLOW_GRID, JK_SLOW_VIS, JK_SLOW_SLOTS };
void *JK_SlowAlloc( int slot, int size );       /* NULL: none left */
void JK_SlowWrite( void *to, const void *from, int size );
void JK_SlowRead( void *to, const void *from, int size );
