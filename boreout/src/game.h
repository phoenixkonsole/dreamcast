/* Boreout DC: road, driving and rules. Knows nothing of the console. GPL v3 */
#ifndef BD_GAME_H
#define BD_GAME_H
#include <math.h>
#include "data.h"
#define PI 3.14159265f
#define NRACER 4
#define NCIVIL 12
#define NCAR (NRACER + NCIVIL)
#define NDENT 5
#define NCHECK 3                 /* checkpoints a lap, the line is one of them */
#define TICK (1 / 60.0f)
#define CRASH_TIME 4.1f          /* how long the player watches */
enum { S_GRID, S_DRIVE, S_FINISH, S_OVER };
enum { E_GO = 1, E_LAP = 2, E_CRASH = 4, E_NEAR = 8, E_BOOST = 16, E_FINISH = 32, E_HIT = 64, E_SCRAPE = 128, E_CHECK = 256, E_PILE = 512, E_BACK = 1024, E_FULL = 2048, E_OVER = 4096, E_WALL = 8192, E_BUMP = 16384 };
typedef struct { float steer, gas, brake; int boost, human, skip, manual, shift; } Input;     /* shift: a gear up or down, for one step */
typedef struct {
    float x, y, z, pedal, yaw, vf, vl, vy, turn, steer, pitch, roll, rpm, boost, crash, lane, cruise, progress, finish, laptime, best;
    float lean, dive, slip, hold, sore, age;             /* body roll, body pitch, angle of a drift, how long the wheel is at its stop, no crash for so long, age of a crash */
    float body[3][3], vel[3], spin[3];                   /* a wreck: right, up, forward; speed; turning */
    float shoved;                                        /* a rival that was pushed: so long it slides and does not steer */
    float still, spot[2]; int freed, tries;                                         /* how long it has been pushing without getting anywhere */
    float last[3];                                       /* where it stood clear of the walls, and its direction there */
    float dent[NDENT][4]; int ndent;                     /* where the body is pushed in: place in its own metres, depth */
    int node, gear, lap, seen, place, done, air, civil, way, burning, ready, drift, brakes; uint32_t near, against;
    const CarNum *n;
} Car;
typedef struct { int state, laps, timed, next, pile, money, lastmoney; uint32_t events; float t, count, clock, score, against, drifted, chain, sector, given; float spark[3]; } Game;
#define IN_SIGHT 460.0f                                 /* cars are drawn up to here; nobody of the traffic comes or goes nearer than this where the camera looks */
extern float watch[4]; extern int watched;               /* where the camera is and which way it looks, from above */
extern Game g; extern Car cars[NCAR]; extern const TrackHead *track; extern const NodeRec *node; extern int nnode; extern float lap_len;
int  track_use(const void *file, uint32_t size);        /* 0: it is sound */
int  ground(float x, float y, float z, int seg, float *h, float *nrm);   /* highest floor not above y + 1.2 */
void race_start(const CarNum *const *num, int racers, int civils, int laps, int timed);
void race_tick(const Input *player);
void autopilot(const Car *c, Input *in);
float bend(int i, float metres);                        /* how much the road turns within them, to the right is positive */
int  ahead(int i, float metres);                        /* the node so far down the road, or up */
int   place_of(int i);                                /* the place on the road whose list says what is seen from there: the number without its top bit, which says roofed */
int  roofed(int i);                                      /* something is above the road there */
void car_axes(const Car *c, float m[3][3]);             /* right, up, forward */
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
#endif
