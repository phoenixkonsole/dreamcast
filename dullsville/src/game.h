/* Dullsville Drift - an original open city racing game for the Dreamcast.
   Everything in game.c and city.c is plain C without KallistiOS, so the
   tests can run it on a PC. Units: metres, seconds, radians.
   x points east, y up, z north; yaw 0 looks along +z. */
#ifndef DD_GAME_H
#define DD_GAME_H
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
enum { D_DOWNTOWN, D_OLDTOWN, D_HARBOUR, D_PARK, D_PLAZA, D_CANAL, D_GARAGE, D_INDUSTRY, D_FOREST, D_AIRPORT, D_MOUNTAIN };
enum { B_GLASS, B_OFFICE, B_BRICK, B_PLASTER, B_SHED, B_CONTAINER };
typedef struct { float x0, z0, x1, z1, y0, y1; uint8_t kind, air; uint32_t tint; } Box;     /* air: one can drive below */
typedef struct { float x, z, y, size; uint8_t kind; } Tree;     /* 0 tree, 1 pine, 2 palm */
typedef struct { float x, z, y; uint8_t broken; } Lamp;
#define MAXBOX 20
#define MAXTREE 40
typedef struct { float x, z, w, l, h; uint8_t alongx; } Ramp;       /* rises and falls along its length */
typedef struct {
    uint8_t district, nbox, ntree, nramp;
    Box box[MAXBOX]; Tree tree[MAXTREE]; Lamp lamp[8]; Ramp ramp[4];
} Cell;
typedef struct { float x, y, z; uint8_t taken; } Crate;
#define NCRATE 40
extern Cell city[GRID][GRID];
extern float hmap[GRID + 1][GRID + 1];
extern Crate crates[NCRATE];
void city_init(void);
float street_y(float x, float z);               /* the plain city, without anything on or above it */
float ground(float x, float z);                 /* the highest surface */
float groundy(float x, float z, float y);       /* the surface under something at height y */
int street(int ax, int az, int bx, int bz);     /* is there one between these neighbours? */

/* the canal: a band across the row of blocks CANAL */
#define CANAL 5
#define CANAL0 (CANAL * CELL + 68)
#define CANAL1 (CANAL * CELL + 92)
#define LEAF 11.0f                              /* half a drawbridge */
#define ISDRAW(i) ((i) == 2 || (i) == 5 || (i) == 8)
float bridge_angle(int i);
/* the beach: south of the ring road, up to the harbour */
#define BEACHX (7 * CELL - 14)
#define BEACHZ -60.0f
/* the mountain: blocks 0..1 x 7..8, a tunnel along x = 160 below, a winding road above */
#define MX0 14.0f
#define MZ0 (7 * CELL + 14)
#define MSIZE 292.0f
#define MFLOOR 5.0f
#define TUNX CELL
#define TUN0 (MZ0 + 36)
#define TUN1 (MZ0 + 252)
#define TUNH 6.5f
#define MN 40
extern float mbreak[MN], mheight[MN][MN];       /* positions of the grid lines; heights [x][z] */
#define MCOR 17                                 /* the grid cell of the tunnel */
#define NPATH 280
extern float mpath[NPATH][3];
float mountain(float x, float z);
float mountain_z(int b);                        /* the grid lines across */
/* parking garages: 96 x 64 m, ramps in the outer strips, a jump on the roof */
#define GLEN 96.0f
#define GWID 64.0f
#define GSTRIP 10.0f
#define GR0 30.0f
#define GR1 66.0f
#define GLEV 4
#define GH 3.8f
#define GX(i) ((i) * CELL + 32)
#define GZ(j) ((j) * CELL + 48)
int garage_deck(int level, int parity);         /* is there a floor where the ramps of this side are? */
/* the airport: blocks 7..9 x 8..9 */
#define RUNZ 1500.0f
#define RUNW 40.0f
void plane_pos(float p[3]);                     /* touch and go, for ever */
extern Tree palms[24];
/* things to drive around, or not */
enum { O_CONE, O_WARN, O_SIGN, O_BARRIER, O_BIN, O_BENCH, O_HYDRANT, O_PALLET, O_PARASOL, O_PARKED, NOBJ };
typedef struct { float x, y, z, yaw, vx, vy, vz, tilt, roll, a, b, t; uint32_t color; uint8_t kind, model, hit; } Prop;
#define NPROP 6500
extern Prop props[NPROP];
extern int nprop;
extern short propcell[GRID * GRID + 1];          /* sorted by block: the first one of every block */
static inline int pcell(float v) { int i = (int)(v / CELL); return v < 0 ? 0 : i < GRID ? i : GRID - 1; }
/* workshops: a bay open to the south */
#define NSHOP 4
extern float shops[NSHOP][3];
#define SHOPW 7.0f
#define SHOPL 15.0f
extern float chimneys[8][3];

/* ---------------------------------------------------------------- cars */
enum { M_COUPE, M_MUSCLE, M_WEDGE, M_HATCH, M_VAN, M_TRUCK, M_OFFICE, M_FIRE, M_TANKER, NMODEL };
enum { K_NONE, K_PLAYER, K_RIVAL, K_TRAFFIC, K_POLICE };
typedef struct {
    float x, y, z, vx, vy, vz;
    float yaw, pitch, roll, yawrate;
    float vf, vl;                       /* speed forwards and sideways */
    float steer, gas, brake;            /* input */
    uint8_t hand, boostkey;
    uint8_t kind, model, ground, boosting;
    uint32_t color, stripe, neon;       /* stripe, neon 0: none */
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
    int place, hunted, lost;            /* in the race; takedowns; own wrecks */
    uint8_t by, loop, gear, blown;      /* who rammed it; 1 + the stunt whose loop it is in; drag race */
    float la, rpm, heat, kick;          /* angle in the loop; revs 0..1; engine; seconds of a good gear change */
    float chain, grace, pts; int mult;  /* drifting for points */
} Car;
extern const float half[NMODEL];                  /* metres from the middle to the outer circles that collide */
#define NRIVAL 5
#define NPOLICE 4
#define NTRAFFIC 38
#define FIRSTP (1 + NRIVAL)
#define FIRSTT (FIRSTP + NPOLICE)
#define NCAR (FIRSTT + NTRAFFIC)

/* ------------------------------------------------------------- effects */
enum { P_NONE, P_SMOKE, P_SPARK, P_FLAME, P_SHARD };
typedef struct { float x, y, z, vx, vy, vz, life, max, size; uint32_t color; uint8_t kind; } Part;
#define NPART 220

/* ---------------------------------------------------------------- game */
enum { S_TITLE, S_PLAY, S_PAUSE, S_RESULT, S_PAINT, S_INTRO, S_MAP, S_LOBBY, S_KEYS };
enum { G_FREE, G_SPRINT, G_HUNT, G_TIME, G_HILL, G_DRIFT, G_DRAG, G_STUNT, NMODE };      /* hunt: takedown */
enum { E_CRASH = 1, E_HIT = 2, E_BOOST = 4, E_PICK = 8, E_BEEP = 16, E_GO = 32, E_CHECK = 64, E_WHOOSH = 128,
       E_WIN = 256, E_LOSE = 512, E_MENU = 1024, E_WRECK = 2048, E_LAND = 4096, E_SPLASH = 8192, E_PED = 16384, E_TOASTY = 32768, E_POP = 65536,
       E_GLASS = 1 << 17, E_HORN = 1 << 18, E_DING = 1 << 19, E_TUNE = 1 << 20, E_SHIFT = 1 << 21,
       E_STOMP = 1 << 22, E_ROAR = 1 << 23, E_GROAN = 1 << 24, E_ZAP = 1 << 25, E_YAWN = 1 << 26 };
typedef struct { uint32_t e; float x, z; } Noise;       /* an event with a place */
#define NNOISE 12
/* the songs, in the order of tools/make_music.py */
enum { MU_TITLE, MU_FREE, MU_SPRINT, MU_HUNT, MU_TIME, MU_HILL, MU_CHASE, MU_COAST, MU_SHOP, MU_RESULT, MU_DRIFT, MU_DRAG, MU_STUNT, MU_WEIRD, NSONG };
extern const char *const songs[NSONG], *const stations[NSONG];
#define NROUTE 64
#define NPLAYER 4
/* races on the map. w, h: a circuit w blocks ahead, then h to the left (negative: right); otherwise a sprint of len blocks */
typedef struct { const char *name; uint8_t i, j, dir, mode, night, level; int8_t w, h; uint8_t laps, len; uint16_t seed; } Event;
#define NEVENT 28
#define MAXEVENT 32
extern const Event events[NEVENT];
/* ramps and loops, only during a stunt race; x, z: on the axis of the street, dx, dz: the direction */
enum { ST_KICK, ST_LOOP };
typedef struct { float x, z, y, dx, dz; uint8_t kind; } Stunt;
#define NSTUNT 14
extern const int driftgoal[3];                   /* bronze, silver, gold */
extern Stunt stunts[NSTUNT]; extern int nstunt;
#define KICKL 14.0f
#define KICKH 3.4f
#define LOOPR 10.0f
#define LOOPIN 8.5f                             /* metres right of the axis: way in and out */
#define LOOPOUT 1.5f
/* what every player has: messages and a camera. g has those of player g.who, views[] the others */
#define VIEWFIELDS \
    char msg[48]; float msgt; char sub[64]; float subt; \
    float cam[3], look[3], camyaw, fov, shake, orbit; int lookback; \
    int focus; float focust;            /* a car worth watching, and how long */
typedef struct { VIEWFIELDS } View;
extern View views[NPLAYER];
typedef struct { float steer, gas, brake; int boost, hand, back, start, a, b, up, down, left, right, y, x, radio, shift; } Input;   /* start..radio: pressed now; radio -1, 0, 1 */
typedef struct {
    int state, mode, menu, lang, area;
    float t, count, clock, limit;       /* count: countdown; clock: time in the event; limit: time left */
    int rx[NROUTE], rz[NROUTE], nroute; /* crossings of the route */
    float cpx[NROUTE], cpz[NROUTE]; int cppath[NROUTE], ncp;    /* the gates, in metres */
    int hunted, goal, place, won, score, ncrate;
    float best[MAXEVENT]; uint8_t medal[MAXEVENT];      /* of every race: time or points; 3 gold, 2 silver, 1 bronze */
    uint32_t events, placed;            /* placed: those of noise[] */
    Noise noise[NNOISE]; int nnoise;
    float slow;                         /* time scale */
    union { struct { VIEWFIELDS }; View view; };
    int who, nh;                        /* whose view; players on this console */
    float heat, calm, bust;             /* the Public Order Office: stars, seconds unseen, seconds caught */
    int paint, stripe, shop;            /* choice in the workshop; shop: has to leave first */
    float toast;                        /* seconds left of the picture in the corner */
    int nped;                           /* how many people were sent to the next life */
    int radio; float radiot;            /* 0 the song that fits, 1..NSONG a station, NSONG + 1 off; seconds the name stays */
    int seen;                           /* knows the beginning */
    int dirty;                          /* something to save */
    int near_event;                     /* 1 + race at this crossing, 0 = none */
    int ev, won3, from, guide;          /* race that runs or -1; its medal; where the map was opened; 1 + race the arrow points to */
    float tod;                          /* time of day 0..1, see night() */
    int neon, dragx;                    /* choice in the workshop; the drag race runs along x */
    float over;                         /* seconds since the first one arrived, more than one player */
    int join[NPLAYER], pad[NPLAYER], car[NPLAYER], coat[NPLAYER];     /* the lobby */
    int sock[NPLAYER];                  /* the controller of every player: somebody may stay out in between */
    int pedals, sens, keysfrom;         /* 0: R and L, 1: A and X; steering 0 normal, 1 gentle, 2 quick; where S_KEYS was opened */
    int oncoming;
    int autopilot;                      /* the AI drives the player: title screen and tests */
} Game;
extern Game g;
extern Car cars[NCAR];
extern Part parts[NPART];
/* people: they walk around the blocks, some cross the street */
enum { N_CLERK, N_WALKER, N_WOMAN, N_JOGGER, N_SKATER, N_GRANNY, NPK };
enum { PD_OFF, PD_WALK, PD_CROSS, PD_FLY, PD_HIT, PD_GHOST, PD_BEAM, PD_DROP, PD_ZOMBIE };      /* the last three: see weird.h */
typedef struct {
    float x, y, z, yaw, vx, vy, vz, a, b, sa, sb;       /* a, b: tumbling, sa, sb: its speed */
    float s, d, d0, speed, phase, t, fear, hop;         /* s along the side of the block, d from the axis of the street */
    uint8_t state, kind, ci, cj, side; int8_t dir; uint32_t color, color2;
} Ped;
#define NPED 64
#define NFOLK 40                /* so many on an ordinary day, the others only as zombies */
extern Ped peds[NPED];

/* strange things, see weird.h */
enum { W_NONE, W_UFO, W_NEWT, W_SLOTH, W_ZOMBIE, NWEIRD };
#define NSAUCER 3
#define NCABINET 4
typedef struct { float x, y, z, vx, vy, vz, t, spin, tilt, beam; int on, falls, ped; } Saucer;
typedef struct { float x, y, z, yaw, s, phase, sink, hurt, spit, charge, jet, aim, jaw, foot[4][3]; int ax, az, bx, bz; } Newt;
typedef struct { float x, y, z, top, dx, dz, arm, t, lost; } Sloth;              /* dx, dz: away from the wall */
typedef struct { float x, y, z, vx, vy, vz, a, t, T, tx, ty, tz; int on; } Cabinet;
typedef struct {
    int kind, last, count, goal, taken; float t, left, wait, mood, grab;         /* mood 0..1: colours the light */
    Saucer s[NSAUCER]; Newt n; Sloth h; Cabinet c[NCABINET];
} Weird;
extern Weird weird;
void weird_start(int kind);
int weird_where(float *x, float *z);
/* what is heard: the engines of the others, the nearest ones; pan -1..1 */
#define NVOICE 5
typedef struct { int car, go; float rate, vol, pan, rev; } Voice;
extern Voice voices[NVOICE];
void engines(float dt);
float revs(const Car *c);
int hear(float x, float z, float half_at, float *vol, float *pan);

#define NPAINT 10
#define NSTRIPE 5
#define NNEON 8
extern const uint32_t paints[NPAINT], stripes[NSTRIPE], neons[NNEON];
typedef struct { uint32_t magic, sum; int32_t lang, model, paint, stripe, score, neon; float best[MAXEVENT]; uint8_t medal[MAXEVENT], crate[NCRATE]; } Save;
void game_save(Save *s);
int game_load(const Save *s);
void game_init(void);
void game_title(void);
int song_wanted(void);                  /* what should be heard now, -1: nothing */
void part(int kind, float x, float y, float z, float vx, float vy, float vz, float life, float size, uint32_t color);
void game_frame(const Input *in, float dt);     /* real time */
void game_start(int mode);                      /* somewhere near */
void event_start(int e);                        /* a race of the map */
void event_route(int e);                        /* only its way, for the map */
void use_view(int k);
float night(void);                              /* 0 day .. 1 night */
extern Input pads[NPLAYER];                     /* 1..3: the other controllers */
#define DAYLEN 200.0f                           /* seconds from morning to morning */
#define DUSK 0.36f
#define NIGHT 0.46f
#define DAWN 0.90f
static const float gears[7] = { 0, 15, 27, 41, 57, 75, 97 };                 /* metres per second at full revs */
#define SHIFT0 0.86f                            /* the green part */
#define SHIFT1 0.97f
int green(int alongx);                  /* traffic light */
uint32_t rnd(void);
float frnd(void);

/* -------------------------------------------------------------- intro.c */
enum { IN_HALL, IN_DESK, IN_ENOUGH, IN_LEAVE, IN_LIFT, IN_WRECK, IN_CARS, IN_PICK, IN_STEAL, IN_DRIVE, NSCENE };
enum { MP_STAND = 6, MP_BORED, MP_TYPE, MP_SIT, MP_RAGE, MP_SWING, MP_STRIKE, MP_ASLEEP, NMP };     /* 0..5: walking */
typedef struct {
    int scene, pick, menu, pose, hidden, alarm; /* menu: came from the title screen */
    float clock, t, x, z, yaw, phase, door, camx, carz, carv;
} Intro;
extern Intro intro;
#define LOTX 100.0f
#define lotcar_x(k) (LOTX - 5.1f + 3.4f * (k))  /* the four cars; -2: his own */
uint32_t lotcar_color(int k);
void intro_start(int scene, int menu);
void intro_frame(const Input *in, float dt);

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
#endif
