/* The city of newyork/town.py, as far as it is there just now. Centimetres, x to the east, y to the south. (c) 2026 Pascal Papara, GPL v3 */
#ifndef TOWN_H
#define TOWN_H
#include <stdint.h>
typedef struct { uint32_t a, b; uint16_t first, wide; uint8_t n, way, lanes, speed; } Street;       /* a, b: crossings at its ends. wide: cm. way: 0 both, 1 from a to b, 2 back, 3 no cars; 4 a bridge, 8 below the ground, 16 and 32 three or more streets meet at a or b. Its points: units of 2 cm from the corner of the square */
const char *town_open(const uint8_t *index, const char *squares, const char *pictures);      /* NULL: good. index has to stay */
void  town_near(float x, float y, float dx, float dy);       /* with every picture: where one is and how fast */
int   town_waits(void);                                 /* so many squares are still on the way */
float town_ground(float x, float y, float z);           /* land or bridge that is not higher than z; -1e9: nothing known */
int   town_solid(float x, float y, float z);            /* in a house? */
int   town_squares(void);
int   town_streets(int square, const Street **q, const int16_t (**way)[3], float *x, float *y);      /* how many; their corner */
int   town_trees(int square, const int16_t (**t)[4], float *x, float *y);        /* x, y, height of the ground, thickness in inches */
extern int town_reads, town_us[8];       /* squares read; how long it took to look for houses, to leave out hidden ones, how many there were and are left, the ground, all of the drawing; points of the ground and of the towers far away */
#endif
