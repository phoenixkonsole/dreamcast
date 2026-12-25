/* Kupferkueste - an original open city racing game for the Dreamcast.
   Everything in game.c and city.c is plain C without KallistiOS, so the
   tests can run it on a PC. Units: metres, seconds, radians.
   x points east, y up, z north; yaw 0 looks along +z. */
#ifndef KK_GAME_H
#define KK_GAME_H
#include <math.h>
#include <stdint.h>

#define GRID 10                 /* blocks per side */
#define CELL 160.0f             /* distance between two crossings */
#define ROADW 28.0f
#define HROAD 14.0f
#define WORLD (GRID * CELL)
#define EDGE 15.5f              /* the quay wall is this far outside the ring road's axis */
#define DT (1.0f / 60.0f)
#define PI 3.14159265f

#include "lang.h"

/* ---------------------------------------------------------------- city */
enum { D_DOWNTOWN, D_OLDTOWN, D_HARBOUR, D_PARK, D_PLAZA };
enum { B_GLASS, B_OFFICE, B_BRICK, B_PLASTER, B_SHED, B_CONTAINER };
typedef struct { float x0, z0, x1, z1, y0, y1; uint8_t kind; uint32_t tint; } Box;
typedef struct { float x, z, y, size; } Tree;
typedef struct { float x, z, y; uint8_t broken; } Lamp;
typedef struct { float x, z, w, l, h; uint8_t alongx; } Ramp;       /* rises and falls along its length */
typedef struct {
    uint8_t district, nbox, ntree, nramp;
    Box box[14]; Tree tree[16]; Lamp lamp[8]; Ramp ramp[2];
} Cell;
typedef struct { float x, y, z; uint8_t taken; } Crate;
#define NCRATE 40
extern Cell city[GRID][GRID];
extern float hmap[GRID + 1][GRID + 1];
extern Crate crates[NCRATE];
void city_init(void);
float ground(float x, float z);

/* ---------------------------------------------------------------- cars */
enum { M_COUPE, M_MUSCLE, M_WEDGE, M_HATCH, M_VAN, M_TRUCK, NMODEL };
enum { K_NONE, K_PLAYER, K_RIVAL, K_TRAFFIC };
typedef struct {
    float x, y, z, vx, vy, vz;
    float yaw, pitch, roll, yawrate;
    float vf, vl;                       /* speed forwards and sideways */
    float steer, gas, brake;            /* input */
    uint8_t hand, boostkey;
    uint8_t kind, model, ground, boosting;
    uint32_t color;
    float drift, boost, damage, wheel, air;
    float wreck;                        /* > 0: seconds left as a wreck */
    float safe;                         /* seconds without crashes after a reset */
    float rammed;                       /* seconds since the player's hit still count */
    float spin[3];
    /* driving along the streets */
    int ax, az, bx, bz;                 /* from crossing a to crossing b */
    float lane, cruise, stuck, nearmiss;
    int path;                           /* index into the route */
    int cp;                             /* next checkpoint */
    float finish;                       /* time, 0 = still racing */
} Car;
#define NRIVAL 5
#define NTRAFFIC 26
#define NCAR (1 + NRIVAL + NTRAFFIC)

/* ------------------------------------------------------------- effects */
enum { P_NONE, P_SMOKE, P_SPARK, P_FLAME, P_SHARD };
typedef struct { float x, y, z, vx, vy, vz, life, max, size; uint32_t color; uint8_t kind; } Part;
#define NPART 160

/* ---------------------------------------------------------------- game */
enum { S_TITLE, S_PLAY, S_PAUSE, S_RESULT };
enum { G_FREE, G_SPRINT, G_HUNT, G_TIME, NMODE };
enum { E_CRASH = 1, E_HIT = 2, E_BOOST = 4, E_PICK = 8, E_BEEP = 16, E_GO = 32, E_CHECK = 64, E_WHOOSH = 128,
       E_WIN = 256, E_LOSE = 512, E_MENU = 1024, E_WRECK = 2048, E_LAND = 4096 };
#define NROUTE 40
typedef struct { float steer, gas, brake; int boost, hand, back, start, a, b, up, down, y; } Input;   /* start..y: pressed now */
typedef struct {
    int state, mode, menu, lang;
    float t, count, clock, limit;       /* count: countdown; clock: time in the event; limit: time left */
    int rx[NROUTE], rz[NROUTE], nroute; /* crossings of the route */
    int cpx[NROUTE], cpz[NROUTE], cppath[NROUTE], ncp;
    int hunted, goal, place, won, score, ncrate;
    float best[NMODE];
    char msg[48]; float msgt;
    char sub[64]; float subt;
    uint32_t events;
    float slow;                         /* time scale */
    float cam[3], look[3], camyaw, fov, shake, orbit;
    int lookback;
    int near_event;                     /* event at this crossing, 0 = none */
    int oncoming;
    int autopilot;                      /* the AI drives the player: title screen and tests */
} Game;
extern Game g;
extern Car cars[NCAR];
extern Part parts[NPART];
extern const int event_at[6][3];        /* crossing x, z, mode */

void game_init(void);
void game_frame(const Input *in, float dt);     /* real time */
void game_start(int mode);
int green(int alongx);                  /* traffic light */
uint32_t rnd(void);
float frnd(void);

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
#endif
