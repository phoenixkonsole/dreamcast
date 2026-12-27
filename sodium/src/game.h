/* Sodium Nights: rules and driving. Knows nothing of the console. (c) 2026 Pascal Papara, GPL v3 */
#ifndef SN_GAME_H
#define SN_GAME_H
#include <math.h>
#include <stdint.h>
#include "data.h"
#define PI 3.14159265f
#define NRACER 4
#define NCIVIL 6
#define NCAR (NRACER + NCIVIL)
#define NHUMAN 2
#define TICK (1 / 120.0f)
enum { M_CIRCUIT, M_KNOCKOUT, M_TRIAL, M_DRIFT, M_DRAG, NMODE };
enum { S_MENU, S_GRID, S_DRIVE, S_FINISH, S_PAUSE };
enum { E_BEEP = 1, E_GO = 2, E_LAP = 4, E_CRASH = 8, E_MENU = 16, E_OUT = 32, E_THUD = 64, E_STYLE = 128, E_SHIFT = 256, E_NITRO = 512, E_BLOWN = 1024, E_PERFECT = 2048, E_CASH = 4096, E_SCRAPE = 8192, E_KNOCK = 16384 };
enum { U_ENGINE, U_TURBO, U_GEARS, U_TYRES, U_BRAKES, U_WEIGHT, U_NITRO, NUPGRADE };       /* each 0..3 */
typedef struct { float steer, gas, brake; int hand, nitro, up_shift, down_shift, look, view, start, a, b, x, y, up, down, left, right; } Input;
typedef struct {                                         /* a car as its owner left it */
    uint8_t car, kit, hood, spoiler, roof, rim, vinyl, neon, window, manual, up[NUPGRADE], pad; uint32_t paint, stripe;
} Build;
typedef struct { const CarNum *n; float mass, accel, torque[9], grip, brake, drag, final, nitro, len, wid, top; } Spec;
typedef struct {
    float x, y, z, yaw, vx, vy, vz, vf, vl, turn, ax, steer, gas, brake, pitch, roll, spin, rpm, lat, along, skid, slip;
    int seg, ground, gear, hand, on, civil, human, out, done, place, lap, manual, missed;
    float finish, laptime, best, progress, before, line, skill, stuck, bump, scrape, shift, tank, burn, heat, launch, warm, lane, cruise, way, near;      /* tank: nitrous left 0..1; burn: it is on; near: seconds since the last close pass */
    float ps, pg, pb; int pn;                            /* what the console decided last */
    float drift, drifttime, style, combo, lastdrift, air, draft, clean, chain;   /* points of the slide that goes on, all points */
    Spec s; Build b;
} Car;
#define NPROP 1000
typedef struct { float at[3], half[3], x, y, z, vx, vy, vz, tilt, tiltv, yaw, yawv, dx, dz; uint16_t thing, seg; uint8_t hit, still; } Prop;      /* a sign: where it stood, half its size; how it lies: tilt round (dz, 0, -dx), then yaw */
extern Prop props[NPROP]; extern int nprop;
typedef struct {
    int state, mode, laps, reverse, dir, ncar, town, party, view, look, traffic, attract, blur; uint32_t events, said;
    float t, count, camyaw[NHUMAN], message[NHUMAN], distance, limit, level; char text[NHUMAN][48], what[NHUMAN][48]; float award[NHUMAN]; int points[NHUMAN];
    int order[NCAR];
} Game;                                                  /* distance: of a race from here to there; limit: seconds of a drift */
extern Game g; extern Car cars[NCAR];
extern const TownHead *town; extern const NodeRec *node; extern int nnode; extern float tracklen, dirx[], dirz[], start_of[], fast[];
int  town_check(const void *file, uint32_t size);
void town_use(const void *file);
Spec spec_of(const CarNum *n, const Build *b);
void game_start(const Build *build, const CarNum *const *num, int n, const CarNum *const *civil, int ncivil);
void game_drive(const Input *in, float dt);
float ground_at(float x, float z, int *seg, float *lat, float *along, float *limit);
void put_on_road(Car *c, int seg, float lat, int way);
int  node_from(int seg, int way, float dist);
float gap_to(const Car *a, const Car *b);
void autopilot(const Car *c, Input *in);
float par_time(const Spec *s);
float torque_at(const Spec *s, float rpm);
void say(int human, const char *s, float t);             /* human < 0: all */
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
static inline int wrapn(int i) { if (!town->closed) return i < 0 ? 0 : i >= nnode ? nnode - 1 : i; return i < 0 ? i + nnode : i >= nnode ? i - nnode : i; }
#endif
