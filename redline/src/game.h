/* Redline Atlas: rules and driving. Knows nothing of the console. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_GAME_H
#define RA_GAME_H
#include <math.h>
#include <stdint.h>
#include "data.h"
#define PI 3.14159265f
#define NCAR 6
#define TICK (1 / 120.0f)
#define GHOSTRATE 0.1f
#define MAXGHOST 6000
enum { M_RACE, M_KNOCKOUT, M_TRIAL, NMODE };
enum { S_TITLE, S_TRACK, S_CAR, S_SETUP, S_LOAD, S_GRID, S_DRIVE, S_FINISH, S_PAUSE };
enum { D_DAY, D_DUSK, D_NIGHT, NTIME };
enum { E_BEEP = 1, E_GO = 2, E_LAP = 4, E_CRASH = 8, E_MENU = 16, E_OUT = 32 };

typedef struct { float steer, gas, brake; int hand, look, start, a, b, y, up, down, left, right; } Input;
typedef struct { float mass, top, accel, grip, len, wid; } Spec;
typedef struct {
    float x, y, z, yaw, vx, vy, vz, vf, vl, turn;       /* vf, vl: speed ahead and sideways */
    float steer, gas, brake, pitch, roll, spin, rpm, lat, along, skid;
    int seg, ground, gear, rough, hand;
    int model, skin, lap, out, done, place, ai; float finish, laptime, best, line, skill, stuck, shift, bump;
    float progress, before;                              /* metres since the start line */
    Spec s;
} Car;
typedef struct { int16_t x, y, z, yaw; } Ghost;         /* 1/8 m, 1/10000 turn */
typedef struct {
    int state, mode, laps, time, reverse, dir, ncar, track, car, skin, cursor;
    uint32_t events; float t, count, camyaw, message; char text[40]; int view, look, newbest, attract;
    Ghost ghost[MAXGHOST], rec[MAXGHOST]; int nghost, nrec; float ghosttime; int ghosttrack, ghostrev;
} Game;
extern Game g; extern Car cars[NCAR];
extern const TrackHead *trk; extern const NodeRec *node; extern int nnode; extern float tracklen;

int track_check(const void *file, uint32_t size);       /* 0: this can be driven */
void track_use(const void *file);
void game_start(const Spec *spec, const int *model, const int *skins, int n);
void game_drive(const Input *in, float dt);             /* S_GRID, S_DRIVE, S_FINISH */
float ground_at(float x, float z, int *seg, float *lat, float *along, int *rough, float *limit);
void drive(Car *c, float steer, float gas, float brake, int hand, float dt);
void ahead_of(int seg, float *fx, float *fz);
int ghost_at(float t, float *x, float *y, float *z, float *yaw);
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
#endif
