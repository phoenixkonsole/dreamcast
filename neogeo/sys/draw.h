/* What drawing sprites and letters needs to know. (c) 2026 Pascal Papara. GPL v2 or later. */
#ifndef DRAW_H
#define DRAW_H
extern u8 zoom_rows[256][256];                      /* the table that is in a ROM of its own in the console */
extern u8 zoom_first[256][17];                      /* the first line of each of the 16 tiles, made smaller */
static inline int zoom_row(int v, int r) { return zoom_rows[v][r]; }
void draw_init(void);
const u8 *fix_tile(int n, int column, int row);     /* the 32 bytes of a letter, with the banks some cartridges have */
int fix_bank(int column, int row);
#endif
