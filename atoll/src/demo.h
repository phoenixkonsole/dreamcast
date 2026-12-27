/* Atoll Nord: the demo mode, a mission out of the player's own copy of the game: world, people, rules. Nothing of the console in here.
   (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_DEMO_H
#define ATOLL_DEMO_H
#include "game.h"
#include "sound_names.h"
enum { C_POINT, C_PROP, C_STILL, C_BREAK, C_BLAST, C_LOOSE, C_MAN, C_AREA, C_NEAR, C_CAR, C_BOAT, C_EFFECT, C_GOAL, C_PICKUP, C_ANCHOR, C_SPAWN, C_HELP, C_USE, C_SCOUT, C_DOOR, C_ANIMAL, C_WRECK, NCLASS };
typedef struct { uint8_t kind, on; int16_t model; float m[12]; int32_t up; uint32_t first; uint16_t nval, group; } Thing;
typedef struct { float x, y, z, r; } Ball;
typedef struct { int16_t model; uint16_t picture; float wide, high, trunk; uint32_t colour, flags; } PlantKind; typedef struct { uint16_t x, z; int16_t y; uint8_t kind, size, turn, gone; } DemoPlant;
typedef struct { float scale, mid[3], half[3], radius; uint16_t nv, ng, nfar, ns, nlow, x; } Mesh; typedef struct { int16_t p[3], uv[2]; int8_t n[3]; uint8_t a; int16_t x; } MeshVertex; typedef struct { uint16_t picture, how; uint32_t colour; uint16_t first, many; } MeshGroup;
enum { G_LEAVES = 1, G_BOTH = 2, G_SOFT = 4, G_UNSEEN = 8 };
/* figures, see tools/atoll/bodies.py */
typedef struct { char name[16]; uint16_t first, many, circle, x; float rate, way; } Move; typedef struct { int16_t q[4], p[3], x; } BonePose; typedef struct { uint16_t nv, ng, nmid, nfar, ns, x; float high; } BodyHead; typedef struct { int16_t p[3], uv[2]; int8_t n[3]; uint8_t w, b[2]; } __attribute__((packed)) BodyVertex;
enum { MV_IDLE, MV_WALK, MV_AIM, MV_AWALK, MV_ABACK, MV_ALEFT, MV_ARIGHT, MV_RUN, MV_CROUCH, MV_CWALK, MV_PRONE, MV_RELOAD, MV_THROW, MV_FLINCH, MV_SIGNAL, MV_DRINK, MV_SIT, MV_SWIM, MV_FEAR, MV_BACK, MV_FRONT, NMOVE };
#define NMAN 128
enum { A_OFF, A_IDLE, A_ORDER, A_SUSPECT, A_FIGHT, A_SEARCH, A_FOLLOW, A_RIDE, A_DEAD };
typedef struct {
    float x, y, z, yaw, hp, aware, tx, tz, seenx, seenz, t, cool, think, step, stuck, flinch, vx, vz, speed, want, sight, reach, sense, lookx, lookz, looktime, vy;
    float homex, homez, homeyaw, lost, react, phase_t, peace, cx, cz, seen_by; uint8_t role, phase, threat, tag, found, side, tries, dying;       /* what he is about in a fight, see fight() */
    float anim_t, old_t, blend; uint8_t anim, old, once; uint8_t state, stance, friend_, gun, sees, burst, mounted, nades, ignore, hold, quiet, wounded; int16_t thing, group, figure, foe, cover, order, orderport, car, leader, way, wayat; uint16_t path[20]; uint8_t npath, ipath; float gx, gz;
} Man;
#define NBIT 320
enum { B_FIRE, B_SMOKE, B_SPARK, B_DUST, B_SPLASH, B_TRACE, B_FLASH, B_CHIP, B_BLOOD, B_BLAST, B_LIGHT, B_STONE };
typedef struct { float x, y, z, vx, vy, vz, t, len, size, grow; uint32_t colour; uint8_t kind; } Bit;
typedef struct { float x, y, z, vx, vy, vz, t; uint8_t live, mine, flat; } Nade;                                          /* flat: from the launcher, goes off where it hits */
#define NNADE 12
typedef struct { float vx, vy, vz, wx, wy, wz, rest; int16_t thing; } Loose;
#define NLOOSE 40
enum { SUIT_ARMOUR, SUIT_STRENGTH, SUIT_SPEED, SUIT_CLOAK };
typedef struct { int16_t thing; uint8_t move; float t; } Actor;      /* figures that only films move, and the dead of the scenery */
#define NACTOR 40
typedef struct {
    Thing *things; int nthing; float *values; Ball *balls; uint8_t *shown;       /* bit 0: there, 1: moved from where it was, 2: broken */
    const PlantKind *kinds; int nkind; const uint32_t *cells; DemoPlant *plants; int nplant; const uint8_t *models; const uint32_t *model_at; int nmodel;
    const uint8_t *figures; const Move *moves; int nmove, nbone, nfigure; const BonePose *poses; const uint32_t *figure_at; const float *weapon_rest; const struct Soil { uint16_t picture, kind; float per; } *soils; int nsoil; const uint8_t *surface, *feel; int nland;      /* soils, kind 0: of the land; others: SPARKLE in tools/atoll/demo.py. surface: 4 bits for each corner of the land */
    int nman, german; const uint32_t *texts; const char *chars; int ntext;
    float energy, tired, swim, spread, zoom, alarm, clock, clock_speed, fade, fade_to, fade_rate, shake, talk_t, over, save[4], progress; int suit, nades, spare[4], have[4], car, seat, use, talk, talk_line, dead_bodies, goal, checkpoint, film, wrecked, killed, cloaked, prone; float note_t; int note; float film_t, eye[3], look[3], up[3], fov, said_t, safe, progress_t; int film_eye, said, say, fade_white;      /* said: text, say: voice to begin with, -1: silence */
    Actor actors[NACTOR]; int nactor; int prop_hits;
    int ammo_shot;
    /* what he has to do with the weapons: how they shoot, what is fitted (1: silencer, 2: sight, 4: light, 8: launcher, 16: scope, 32: sniper scope, 64: laser); which movement of the hands and how much of it is over */
    int mode[4], part[4], rounds, night, hand; float hand_t, tail;
    int shells, glass, stage, hud_off; float launch_t, steady;            /* grenades for the launcher; binoculars before the eyes; which step of magnification */
    /* the picture: what the mission asks for, and what has happened to the eye */
    float blur, radial, dof, dof_at, grain, alien, rain, wet, breath, frost, bright, dark, tint[3], jam, jam_t, daze; int jammer; uint16_t mates[8], marks[8];
    /* music: theme, mood asked for, 1: it follows the fighting; a piece to play once; what to do with the running one (1: fade, 2: let it come to its end, 3: stop) */
    int theme, mood, follows, tune, tune_end; float theme_t, mood_t, mvol, mvol_to, mvol_rate;
} Demo;
typedef struct { float x, y, z, loud; uint16_t kind, mine; } Heard;          /* what is to be heard since the last picture: H_SCAR .., those of the mission from H_KINDS on */
#define NHEARD 32
extern Heard heard[NHEARD]; extern int nheard;
/* the hands, see tools/atoll/hands.py */
typedef struct { int32_t mesh[2]; uint32_t corners[2], spots[2]; int32_t fit[6]; uint32_t pictures, places, at[2]; struct { uint16_t first, many; float len; } moves[HM_MOVES]; } Gun;
extern const Gun *guns; extern const uint8_t *hands;
typedef struct { void *at; uint32_t bytes; const void *was; } Part;          /* of what a saved game is made: only what is not as it was */
int   demo_parts(Part *p);                               /* -> how many, NPART at most; the first call after demo_start */
#define NPART 40
uint32_t demo_key(void);                                 /* the same only for the same mission and program */
void  demo_loaded(void);                                 /* after the parts have been filled */
int   demo_hands(const void *file, uint32_t size);       /* after models and mission */
void  demo_sway(float *yaw, float *pitch); float demo_jammed(void);          /* 0 .. 1: how much disturbs the radar */
float demo_magnifies(void);                              /* what is before the eye now, 1: nothing */
int   demo_fits(int tool);                               /* parts that fit to it */
extern Demo d; extern Man men[NMAN]; extern Bit bits[NBIT]; extern Nade nades[NNADE]; extern Loose loose[NLOOSE];
enum { E_KNIFE = 1 << 22, E_FOE = 4096, E_BANG = 8192, E_NOTE = 16384, E_SPLASH = 32768, E_BREAK = 65536, E_PICK = 1 << 17, E_CLOAK = 1 << 18, E_ENGINE = 1 << 19, E_SUIT = 1 << 20, E_CLINK = 1 << 21 };
typedef struct { Pad p; int use, suit, nade, aim, melee, skip, mode, fit, night, glass, zoom; } DemoPad;
int   demo_models(const void *file, uint32_t size);      /* 0: usable; they all stay in use */
int   demo_figures(const void *file, uint32_t size);
int   demo_use(void *file, uint32_t size);
void  demo_free(void);
void  demo_start(int level);
void  demo_again(void);                                  /* from the last place that was saved */
void  demo_frame(const DemoPad *p, float dt);
const char *demo_text(int n);                            /* in the language of d.german */
const Mesh *demo_mesh(int k);
int   demo_goals(int *out, int most);                    /* those that are to be done: numbers of things */
int   demo_goal_text(int thing);
float demo_floor(float x, float y, float z, float up, int *thing);          /* what one stands on */
float demo_ray(const float *o, const float *v, float len, int *thing, float *normal);         /* metres to what is in the way, len if nothing is; thing -1: the land */
int   demo_can_walk(float x, float z);
int   demo_path(float x, float z, float tx, float tz, uint16_t *out, int most);
void  demo_boom(float x, float y, float z, float r, float harm, int by);
#endif
