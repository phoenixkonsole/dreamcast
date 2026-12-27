/* Which cars touch each other or a wall: turned boxes seen from above, and their heights.
   In place of the library SOLID, whose double arithmetic is too slow for the SH4.
   (c) 2026 Pascal Papara, GPL v3 */
#pragma once
typedef void *DtObjectRef;
/* places as the cars see them, the normal in the world, from the second to the first */
typedef struct { float point1[3], point2[3], normal[3]; } DtCollData;
typedef void (*tBoxResponse)(void *client, DtObjectRef first, DtObjectRef second, const DtCollData *data);
void boxNoWalls(void);
void boxWall(float x0, float y0, float x1, float y1, float z0, float z1);
void boxTest(tSituation *s, tCar *cars, tBoxResponse cars_touch, tBoxResponse wall_touch);
