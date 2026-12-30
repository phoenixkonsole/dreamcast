/* Boreout DC: road, driving and rules. Knows nothing of the console. GPL v3 */
#ifndef BD_GAME_H
#define BD_GAME_H
#include <math.h>
#include "data.h"
#define PI 3.14159265f
#define NRACER 4
#define NCIVIL 8
#define NCAR (NRACER + NCIVIL)
#define TICK (1 / 60.0f)
enum { S_GRID, S_DRIVE, S_FINISH };
enum { E_GO = 1, E_LAP = 2, E_CRASH = 4, E_NEAR = 8, E_BOOST = 16, E_FINISH = 32, E_HIT = 64, E_SCRAPE = 128 };
typedef struct { float steer, gas, brake; int boost; } Input;
typedef struct {
    float x, y, z, pedal, yaw, vf, vl, vy, turn, steer, pitch, roll, rpm, boost, crash, lane, cruise, progress, finish, laptime, best;
    int node, gear, lap, place, done, air, civil, way, burning; uint32_t near;
    const CarNum *n;
} Car;
typedef struct { int state, laps; uint32_t events; float t, count; } Game;
extern Game g; extern Car cars[NCAR]; extern const TrackHead *track; extern const NodeRec *node; extern int nnode; extern float lap_len;
int  track_use(const void *file, uint32_t size);        /* 0: it is sound */
int  ground(float x, float y, float z, int seg, float *h, float *nrm);   /* highest floor not above y + 1.2 */
void race_start(const CarNum *const *num, int racers, int civils, int laps);
void race_tick(const Input *player);
void autopilot(const Car *c, Input *in);
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
#endif
