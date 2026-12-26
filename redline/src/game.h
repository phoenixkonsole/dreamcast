/* Redline Atlas: rules and driving. Knows nothing of the console. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_GAME_H
#define RA_GAME_H
#include <math.h>
#include <stdint.h>
#include "data.h"
#define PI 3.14159265f
#define NRACER 6
#define NCIVIL 6
#define NCOP 4
#define NPATROL 3                                        /* so many of them the console drives */
#define NHUMAN 4
#define CIVIL NRACER                                    /* cars[]: racers, then other traffic, then police */
#define COP (NRACER + NCIVIL)
#define NCAR (NRACER + NCIVIL + NCOP)
#define NOFFENDER 4
#define TICK (1 / 120.0f)
#define GHOSTRATE 0.1f
#define MAXGHOST 6000
enum { M_RACE, M_KNOCKOUT, M_TRIAL, M_GETAWAY, M_PATROL, NMODE };
enum { R_RACER, R_CIVIL, R_COP };
enum { C_WAIT, C_CHASE, C_BLOCK, C_LEAVE, C_WRECK };     /* what a patrol car is doing */
enum { S_TITLE, S_TRACK, S_CAR, S_SETUP, S_LOAD, S_GRID, S_DRIVE, S_FINISH, S_PAUSE };
enum { D_DAY, D_DUSK, D_NIGHT, NTIME };
enum { E_BEEP = 1, E_GO = 2, E_LAP = 4, E_CRASH = 8, E_MENU = 16, E_OUT = 32, E_COP = 64, E_COIN = 128, E_THUD = 256, E_THREE = 512, E_FLAT = 1024, E_BOOM = 2048 };

typedef struct { float steer, gas, brake; int hand, look, start, a, b, y, up, down, left, right, lay, call; } Input;
typedef struct { float mass, top, accel, grip, len, wid; const Phys *p; } Spec;   /* p: how it drives, stretched to top and accel; NULL: an ordinary car */
typedef struct {
    float x, y, z, yaw, vx, vy, vz, vf, vl, turn;       /* vf, vl: speed ahead and sideways */
    float ax, steer, gas, brake, pitch, roll, spin, rpm, lat, along, skid;
    int seg, ground, gear, rough, hand;
    int model, skin, lap, out, done, place, ai; float finish, laptime, best, line, skill, stuck, shift, bump;
    float progress, before;                              /* metres since the start line */
    int on, role, way, cop, target, tickets;             /* on: is there; way: with (1) or against (-1) the row of the nodes */
    float ps, pg, pb;                                    /* what the console last decided for this car */
    float lane, cruise, hit, hold, health, siren, near, warm, flat, safe; int human;   /* human: 1 + its place in g.who, 0: the console drives; safe: cannot be stopped again yet; flat: seconds on bad tyres; hit: stunned; hold: stopped by the police; near: a close pass was counted */
    Spec s;
} Car;
typedef struct { int car, role, view, look, crash, arrests; float camyaw, message, far; char text[40]; } Human;     /* one player of several; far: seconds a patrol was far from everybody */
typedef struct { int16_t x, y, z, yaw; } Ghost;         /* 1/8 m, 1/10000 turn */
typedef struct {
    int state, mode, laps, time, reverse, dir, ncar, track, car, skin, cursor;
    uint32_t events; float t, count, camyaw, message; char text[40]; int view, look, newbest, attract;
    int rain, traffic, police, wanted, busted, stopped; float heat, bust, lost, calm, score, left, level; int combo;   /* left: seconds on patrol */
    Ghost ghost[MAXGHOST], rec[MAXGHOST]; int nghost, nrec; float ghosttime; int ghosttrack, ghostrev;
    int party, cops, quota, arrests; Human who[NHUMAN];  /* party: so many players before one screen, 0: one alone; cops: of them are the police; quota: arrests they win with */
} Game;
#define NSPIKES 3
typedef struct { int on; float x, y, z, dx, dz, half, lat, along, age, fall, vy; uint32_t hit, sees; } Spikes;      /* across the road; fall: still so high above it; dx, dz: along it; bits: who has been over it, who goes round it */
#define NBARRELS 3
#define BLAST 10.0f                                      /* metres */
enum { B_NONE, B_FALLS, B_ROLLS, B_BURNS };
typedef struct { int on, seg; float x, y, z, vx, vy, vz, yaw, spin, lat, along, floor, age; uint32_t sees; } Barrel;     /* floor: the road under it; age: since it was dropped, or since it blew up */
enum { H_AWAY, H_HERE, H_LEAVES };
typedef struct { int on, target, lit, calls, strips; float x, y, z, vx, vy, vz, yaw, pitch, roll, spin, left, rest, lx, ly, lz, t, drop, before; int load; } Heli;   /* l: where its light falls; calls, strips: what a patrol may still ask for; drop: seconds until it drops something; load: what, 1 spikes, 2 a barrel; before: how far it flies ahead */
extern Game g; extern Car cars[NCAR]; extern Heli heli; extern Spikes spikes[NSPIKES]; extern Barrel barrels[NBARRELS];
extern const TrackHead *trk; extern const NodeRec *node; extern int nnode; extern float tracklen;

int track_check(const void *file, uint32_t size);       /* 0: this can be driven */
void track_use(const void *file);
void game_start(const Spec *spec, const int *model, const int *skins, int n);
int  party_car(int h);                                   /* the place in cars[] of player h by the roles in g.who */
int  watched(int h);                                     /* the car player h looks at */
void game_drive(const Input *in, float dt);             /* in: one for each player; S_GRID, S_DRIVE, S_FINISH */
float ground_at(float x, float z, int *seg, float *lat, float *along, int *rough, float *limit);
void drive(Car *c, float steer, float gas, float brake, int hand, float dt);
void ahead_of(int seg, float *fx, float *fz);
float par_time(const Spec *s);                          /* a good lap with this car */
int ghost_at(float t, float *x, float *y, float *z, float *yaw);
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
/* game.c for world.c */
extern float dirx[], dirz[], start_of[], fast[];        /* direction of every piece of road, metres from the start, speed it allows */
static inline int wrapn(int i) { return i < 0 ? i + nnode : i >= nnode ? i - nnode : i; }
int  node_from(int seg, int way, float dist);           /* the node this far along the road */
float gap_to(const Car *a, const Car *b);               /* metres along the race from a to b, the short way round */
void put_on_road(Car *c, int seg, float lat, int way);
void pilot(const Car *c, int way, float want, float may, int avoid, float *steer, float *gas, float *brake);
void follow(Car *c, int way, float want, float may, int avoid, float dt);
void lean(Car *c, float dt);
void say(const char *s, float t);                        /* to all */
void tell(const Car *c, const char *s, float t);         /* only to who drives this car */
void put_text(Human *h, const char *s, float t);
int  offender(int i);                                    /* somebody the players on duty are after */
int  chance(int n);
/* world.c: other traffic and the police */
void world_start(void);
void world_tick(float dt);
void world_hit(Car *a, Car *b, float speed);            /* two cars met */
void busted(Car *c);
void order_spikes(const Car *p); void order_heli(const Car *p);      /* by a player on patrol */
#endif
