/* Crazy Taxi 3's demo on a Dreamcast with the files of tools/convert.py. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include <kos.h>
#include <stdint.h>

/* world.c */
extern float pos[3], yaw, speed, turn, slide, hop_; extern int bumps, dashing, drifting, flying;     /* slide: how far the car moves beside the way it looks */
void  world_load(void);
void  world_start(const float *at);                     /* place and direction */
float ground(float x, float z, float top, float *n);
void  before_walls(float *a, const float *b);
void  rebound(float *p, float r, float *v);
void  drive(float dt, float steer, float gas, float brake, int back);
void  dash(void);
void  drift(float side);
void  shift(void);                                      /* gear from R to D */
void  hop(void);
void  shove(float x, float z, float lost);               /* somebody hit the taxi; lost: units a second */
void  stand(matrix_t m);
void  placed(matrix_t m, const float *at, float a);      /* z of the model looks along a */

/* where the time goes, for tests */
#ifdef TOUR
extern int spent[8]; void spend(int n);
#define CLOCK(n) spend(n)
#else
#define CLOCK(n) (void)0
#endif

/* draw.c */
typedef struct { uint32_t place; uint16_t w, h, flags, zero; } PicRec;
typedef struct { float x, y, z, r; uint32_t first, count; } MeshRec;
typedef struct { float x, y, z, r, scale; uint32_t corner, batch; uint16_t corners, batches; } BlockRec;
typedef struct { uint16_t pic; uint8_t kind, alpha; uint32_t first; uint16_t count; int8_t dir[3], limit; uint16_t large; } BatchRec;
typedef struct { int16_t x, y, z, u, v; uint16_t base; uint32_t c; } Corner;
typedef struct { uint8_t around[3], lamp[3], glow[3], front, way, strong; } Lit;      /* see tools/ctdata/convert.py */
typedef struct { float x, y, z, r; uint32_t corner; uint16_t corners, low, large; } Bound;
typedef struct {
    uint32_t pics, meshes, blocks, batches, corners, indices, bytes;
    const MeshRec *mesh; const BlockRec *block; const BatchRec *batch; const Corner *corner; const uint16_t *index;
    const Lit *lit; const uint16_t *which;
    Bound *bound; pvr_poly_hdr_t *head; pvr_ptr_t memory; void *file;
} Bank;
typedef struct { uint32_t place; uint16_t w, h, uw, uh, form, zero; } SpriteRec;
typedef struct { uint32_t count; SpriteRec *rec; pvr_poly_hdr_t *head; pvr_ptr_t memory; } Pack;

extern int corners, lost, shown; extern float range;
void  stop(const char *what, const char *name) __attribute__((noreturn));
void *load(const char *name, uint32_t *size);
void  draw_init(void);
void  bank_load(Bank *b, const char *name, int fog);
void  lamps_colour(Bank *b, const float to[6]);            /* light from everywhere, light of the lamps */
void  bank_free(Bank *b);
void  pack_load(Pack *p, const char *name);
void  pack_free(Pack *p);
void  look(const float *from, const float *to, float zoom);
/* what is to be drawn, in the next frame() */
void  add_city(const Bank *b);
void  add_part(const Bank *b, int mesh);
void  add_model(const Bank *b, int mesh, matrix_t where, float light);
void  add_lamps(void);                                  /* the light of the taxi on the road */
void  add_sky(const Bank *b, int mesh);
void  add_tinted(const Bank *b, int mesh, matrix_t where, float light, uint32_t tint);
void  bright(void);                                     /* the last model shines the same everywhere */
void  add_patch(float p[4][3], uint32_t c);
void  add_smoke(const float *p, float size, uint32_t c);
void  add_before(const Bank *b, int mesh, float x, float y, float far, float size, float a, uint32_t tint);
int   project(const float *p, float *x, float *y);          /* where it is on the screen; 0: behind the eye */
float eye_to(const float *p);
void  slot_make(Pack *p);
void  slot_set(Pack *p, const void *picture);
void  add_screen(const Bank *b, int mesh, float x, float y, float size, float roll, float yaw, float pitch, uint32_t tint);   /* size: pixels of one unit */
void  sprite(const Pack *p, int n, float x, float y, float w, float h, uint32_t c);
void  piece(const Pack *p, int n, const float *xy, float u0, float v0, float u1, float v1, uint32_t c);          /* xy: left top, right top, left bottom, right bottom; u, v in pixels */
void  box(float x, float y, float w, float h, uint32_t c);
void  under(void);                                      /* the pictures so far lie behind the models */
void  forget(void);                                     /* what was to be drawn */
void  frame(uint32_t back);

/* people.c */
enum { M_DANCE, M_CHOSEN, M_STEER, M_SIT, M_WAVE, M_VAULT, M_IN_RIGHT, M_IN_LEFT, M_OUT_RIGHT, M_OUT_LEFT, M_RUN, M_WALK, M_WAIT, M_CALL, M_HAIL, M_HAIL2,
       M_JUMP, M_JUMP2, M_CHEER, M_CHEER2, M_CHEER3, M_CHEER4 };
enum { FREE, BOARDS, RIDES, LEAVES };
#define LOOKS 6
extern Bank people, angel;
#define MOST_GUESTS 4
typedef struct { int state, customer, goal, look[MOST_GUESTS], out[MOST_GUESTS], side; float t, limit, clock, quick, fare, way, at[3], from[3], heading; int done, rating;
                 int guests, stops, stop; uint8_t to[4]; } Ride;       /* clock: seconds left for the whole tour, quick: with so many it was speedy; way: in units; guests: how many got in; stop: which of the stops is next; out: who has left */
extern Ride ride; extern long earned; extern int served;                              /* earned: in cents; double must not be used, sine and cosine would fail beside it */
void  moves_load(void);
void  fares_load(void);
float lasts(int move);
int   ride_camera(float *from, float *to);
void  figure(const Bank *b, int first, int move, float t, matrix_t where, float light);
void  seated(matrix_t car, float x, float y, float z, matrix_t out);           /* for who sits in the car: looks ahead, moved in units of the figure */
void  people_start(void);
void  people_step(float dt, float game);              /* game: seconds left to work */
void  people_show(void);
int   ride_there(void);                                 /* on the ground of the goal */
void  ride_step(float dt, float game);
void  ride_show(matrix_t car);
const float *goal_at(int n);
const void *goal_picture(int n);
const char *goal_name(int n);
uint32_t goal_colour(int n);
void  end_of(int move, float *p);                       /* where the hips are at last */

/* traffic.c */
extern float near_shown; extern int near_count;         /* passed a car closely: how long that is told, how many in a row */
void  lanes_load(void);
void  traffic_load(void);
void  traffic_free(void);
void  traffic_start(void);
void  traffic_step(float dt);
void  traffic_show(void);
void  plane_show(float t);
void  lanes_ahead(float far, int again, float *to);
int   lanes_toward(const float *g, float *out);
int   traffic_beside(void);                             /* for tests: puts the taxi behind a car, beside its lane */

/* things.c */
extern int knocked;
void  things_load(void);
void  things_start(void);
void  things_step(float dt, float gas, float brake);
void  things_show(void);

/* sound.c */
enum { S_YES, S_BOARD, S_CRASH, S_CRASH2, S_CRASH3, S_TOUCH, S_WALL, S_SKID, S_HORN, S_HORN2, S_HORN3, S_SPLASH, S_SPLASH2, S_THUD, S_PAID, S_PAID2, S_COUNT, S_EARNED, S_EARNED2, S_NEXT, S_KNOCK, S_CALL = S_KNOCK + 13, S_HELLO, S_CHAT, S_CHAT2, S_GO, S_LETS, S_JOIN, S_NAG, S_GUEST, S_GUEST2, S_GUEST3, S_MOTOR, S_ALL = S_MOTOR + 6 };
extern Bank things;
enum { EFFECT = 96, NEWS = 140, SAYS = 179, SONG = 239, MOTOR = 120 };                   /* how loud, of 255, as measured at the demo: .375, .55, .7, .75 (the song is .8 in its file), .47 */
void  sound_init(void);
void  sound_poll(void);
void  sound_play(int n, int volume, int pan);
void  sound_at(int n, const float *at, int volume);
void  sound_later(int n, float wait);                  /* news, some time from now */
void  sound_say(int n);                                 /* one voice after the other */
void  sound_engine(int on, float dt, float gas, float speed);
void  sound_music(int n);                               /* -1: none, 0: menus, 1: work */
