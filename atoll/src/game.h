/* Atoll Nord: the rules, without anything of the console. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_GAME_H
#define ATOLL_GAME_H
#include <stdint.h>
#define PI 3.14159265f
#define NMOB 48
#define NMAST 8
#define NBOLT 64
#define NPUFF 48
#define NTOOL 6
#define NPROP 40
typedef struct {                                         /* ATL1, see tools/atoll/world.py */
    char magic[4]; uint32_t n; float cell, scale, sea; uint32_t nmast, nmob; char name[24]; float low, sx, sz;
} IslandHead;
typedef struct { float x, z; uint32_t kind, mast; } PlaceRec;
typedef struct { IslandHead h; const float *masts; const PlaceRec *mobs; const uint16_t *height; int row; float inv, size; } Island;
enum { CRAB, KITE };
enum { M_IDLE, M_FIGHT, M_DEAD };
typedef struct { float x, y, z, yaw, hx, hz, tx, tz, hp, t, cool, charge, stun, walk, flash; uint8_t kind, mast, state, sees; } Mob;
typedef struct { float x, y, z, vx, vy, vz, t, fall, harm; uint8_t live, mine; } Bolt;
typedef struct { char name[20]; float rate, damage, speed, spread, reload, fall; uint32_t clip, shots, automatic; int32_t model; } Tool;      /* TOL1, see tools/atoll/tools_.py */
typedef struct { float x, y, z, yaw, r; int model; } Prop;
typedef struct { float x, y, z, t, len, size; uint32_t colour; } Puff;
typedef struct { float x, y, z, done; int free; } Mast;
typedef struct { float movex, movez, turn, look; int fire, run, jump, crouch, load, pulse, next; } Pad;     /* turn, look: radians in this frame; the last four: just pressed */
enum { E_SHOT = 1, E_BOLT = 2, E_HIT = 4, E_BOOM = 8, E_STEP = 16, E_HURT = 32, E_LOAD = 64, E_ALERT = 128, E_PULSE = 256, E_DONE = 512, E_EMPTY = 1024, E_TOOL = 2048 };
enum { G_PLAY, G_LOST, G_WON };
typedef struct {
    float x, y, z, vx, vy, vz, yaw, pitch, eye, hp, breath, cool, load, bob, kick, hurt, hurtdir, pulse_t, t, over, wait; int clip[NTOOL], tool, held, pulses, ground, low, state, freed, kills, tired; uint32_t events;
} Game;
extern Game g; extern Island land; extern Mob mobs[NMOB]; extern Mast masts[NMAST]; extern Bolt bolts[NBOLT]; extern Puff puffs[NPUFF]; extern Tool tools[NTOOL]; extern int ntool; extern Prop props[NPROP]; extern int nprop;
int   tools_use(const void *file, uint32_t size);
void  props_place(const float *radius, int n);         /* n models to choose from, after island_use */
void  wake_machines(int mast);                           /* -1: all */
int   island_use(const void *file, uint32_t size);       /* 0: usable; the file stays in use */
void  game_start(int level);                             /* 0 easy .. 2 hard */
void  game_frame(const Pad *p, float dt);
float ground(float x, float z);
float slope(float x, float z);
int   clear_line(float x, float y, float z, float X, float Y, float Z);
enum { P_NONE, P_PALM, P_BUSH, P_ROCK };
#define PATCH 9.0f                                       /* every square of this size has a plant or none */
typedef struct { float x, y, z, size, yaw; int kind; } Plant;
int   plant_at(int ix, int iz, Plant *p);
static inline float clampf(float a, float l, float h) { return a < l ? l : a > h ? h : a; }
#endif
