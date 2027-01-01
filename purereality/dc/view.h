/* The files of convert/scene.py, and how they come on the screen. (c) 2026 Pascal Papara, GPL v3 */
#ifndef VIEW_H
#define VIEW_H
#include <stddef.h>
#include <stdint.h>
enum { UNLIT = 1, MASKED = 2, ALPHA = 4, ADD = 8, GUESSED = 16, BOTH = 32, SHINY = 64 };
enum { PEOPLE_MOST = 64 };                            /* seen at once */
enum { BLOCKED = -32768, LOW = -32767 };                /* in the ground: nobody walks here; one can look over it */
typedef struct { uint32_t form, squeezed, size, bytes; const uint8_t *data; uint32_t fine, more, day; } Texture;     /* fine: how large the version is that stays on the disc, 0: none, more: where in the file. day: 1 or 2, then fine is how many there are, one for every one and a half hours from half past six; those of 1 and 2 take turns */
typedef struct { int16_t texture; uint16_t flags; uint32_t colour; } Material;
typedef struct { uint32_t n; const uint16_t *w; } Part;
typedef struct { uint32_t n, nparts; const float (*pos)[3], (*uv)[2]; const int8_t (*nrm)[4]; Part *part; float middle[3], reach; } Mesh;
typedef struct Close { Mesh mesh; uint32_t nuse; const uint32_t *use; const uint8_t *baked; const uint16_t *sun; void *file, *spread; uint32_t bytes; } Close;      /* the finest version of a thing, read from the disc when somebody is near */
typedef struct { uint32_t mesh[3]; float far, seen; const float (*m)[4]; uint32_t nuse[3]; const uint32_t *use[3]; float middle[3], reach; uint8_t lists, mirrored, model; int of; const uint8_t *baked[3]; const uint16_t *sun[3]; uint32_t more, nmore; struct Close *close; } Placed;     /* model: only there to be copied, of: whose copy it is. seen -2: goes on where the one before ends */
typedef struct { uint32_t frames; float fps; uint16_t nt, nm; const int16_t *turns, *moves, (*turn)[4], (*turn0)[4]; const float (*move)[3], (*move0)[3]; } Move;     /* turns, moves: which column belongs to a bone, or -1 - which place among those that stay the same */
typedef struct { Mesh mesh; const uint32_t *use; const uint8_t (*bone)[4], (*weight)[4]; } Skin;
typedef struct { int32_t bone; float next[3]; } Limb;  /* left upper arm, forearm, thigh, calf, the same right, back, head; bone -1: has none */
/* a posture: where the limbs point, seen from the figure (left, forward, up), and how much of it counts; the back leans, all of it spins or falls over backwards (radians) */
typedef struct { float to[8][3], pull[8], lean, nod, spin, fall; } Pose;
typedef struct { float at[3]; uint32_t colour; float reach; } Lamp;
typedef struct { Skin skin[3]; uint32_t nbones, nmoves; const int16_t *parent; const float (*back)[3][4], (*size)[3]; Move *move; uint8_t need[3][255]; const Limb *limb; float front, crown[3]; } Figure;     /* skins: from very near, near, far */
typedef struct { uint32_t rate, size; const uint8_t *data; } Sound;
/* grass and the like: a picture that stands at many places. Any first part of the places of a square is spread evenly */
typedef struct { int16_t x, y; float low, range; uint32_t first, n; } Square;
typedef struct { uint8_t x, y; uint16_t z; uint8_t wide, high, turn, shade; } Tuft;     /* turn: 32 are once around */
typedef struct { uint32_t material, nsquares, ntufts; float wide, high, sink, seen, x0, y0, cell, spare; const Square *square; const Tuft *tuft; } Meadow;
typedef struct {
    uint32_t ntextures, nmaterials, nmeshes, nplaced, nfigures, nsounds, nlamps, wide, high, nmeadows; Texture *texture; const Material *material; Mesh *mesh; Placed *placed; Figure *figure; Sound *sound; const Lamp *lamp; Meadow *meadow;
    int baked, moves; float light[3], light_colour[3], start[3][4], x0, y0, cell, haze[3];     /* where the haze begins, where nothing else is left, and how far anything is drawn */
    const int16_t *ground;
} Scene;
extern int scene_spare;                                /* room for so many things more than the file has, set before opening it */
size_t scene_core(const uint8_t *head, size_t size);     /* head: 148 bytes. So much of the file has to be in memory. Behind it, textures and sounds only have an address, for stage_fetch */
extern int (*stage_more)(uint32_t at, uint32_t bytes, void *to);       /* reads more of a texture while the game goes on, in a thread of its own. 0: it did not work, NULL: there is only what is there from the beginning */
void stage_close(void);                                 /* before another program begins */
extern const uint8_t *(*stage_fetch)(const uint8_t *data, uint32_t bytes);      /* gets a texture, NULL: they are in memory */
int scene_close_up(const Scene *s, Close *c, const uint8_t *file, size_t size);      /* reads what stands at Placed.more. 1: good */
const char *scene_open(Scene *s, const uint8_t *file, size_t size);     /* NULL: good. The file has to stay, at a multiple of 4 */
int   scene_ground(const Scene *s, float x, float y);                   /* height, or BLOCKED or LOW */
/* skin: 0 to 2; the last one moves in a simple way too. pose: may be NULL. walk: 0 stands, 1 walks, between is mixed; time and way: seconds in the two movements */
typedef struct { int move; float time, weight; } Mix;    /* several movements at once; the weights together are 1 */
/* the same with any movements. place: from the figure into the world */
void figure_mix(const Figure *f, int skin, const Mix *mix, int n, const float (*place)[4], const float (*along)[3], float (*pos)[3], float (*nrm)[3]);     /* along: which way the limbs lie in the world, or NULL */
void figure_held(const Figure *f, const Mix *mix, int n, int bone, const float (*place)[4], const float (*along)[3], float (*out)[4]);     /* where a bone is in the world */
void figure_limbs(const Figure *f, const Mix *mix, int n, const float (*place)[4], float (*at)[3]);     /* 13 joints */
void figure_bone(const Figure *f, const Mix *mix, int n, int bone, float (*out)[4]);     /* where a bone is, seen from the figure */
void figure_bones(const Figure *f, const Mix *mix, int n, int most, float (*at)[3]);
void figure_pose(const Figure *f, int skin, float time, float way, float walk, const Pose *pose, const float *at, float turn, float (*pos)[3], float (*nrm)[3]);

typedef struct { int figure; float at[3], turn, walk, time, way; Pose pose; int posed; const float (*place)[4]; Mix mix[4]; int nmix; const float (*along)[3]; } Person;      /* turn: radians, 0 looks along x. With nmix the last three count instead */
typedef struct { float at[3], along[3], turn, wide, high, uv[4]; uint32_t colour; int16_t material; uint8_t lies; } Spark;     /* half its size; turn: radians; lies: its long side goes along */
typedef struct { float at[3], to[3], reach, wide, strong; uint32_t colour; } Beam;     /* a torch: half of its angle in degrees; wide 0: lightning, it is bright everywhere */
typedef struct { float at[4][3], n[3], mid[3], reach; uint32_t colour; int16_t material; uint8_t dark; } Mark;     /* a picture on a wall or a floor; material -1: none */
extern int stage_vertices, stage_cost[4];
const char *stage_init(Scene *s, const uint8_t *font);  /* graphics chip, textures, room for the points */
void stage_hour(float hour);                          /* light, sky and fog of the time of day. Not for every picture */
void stage_relight(void);                              /* all brightnesses anew */
void stage_look(const float *from, const float *at);
void stage_wideness(float degrees);                    /* how much is to be seen from left to right on a wide screen, as the Unreal Engine counts */
typedef struct { float at[3], turn, low[3], high[3]; uint32_t colour; } Box;                   /* turn: radians */
typedef struct { float at[3], wide, pool, ground; uint32_t colour; } Glow;                 /* a lamp at night. wide: cm. pool: how far it lights up the ground at this height, or 0 */
void stage_glows(const Glow *g, int n);
void stage_boxes(const Box *b, int n);                 /* for the pictures from now on; they have to stay */
typedef struct { float at[3], turn, half[2]; } Shade;     /* the shadow below a car */
void stage_shades(const Shade *q, int n);              /* the same */
void stage_beams(const Beam *b, int n);                /* the same */
void stage_sparks(const Spark *q, int n, const Mark *m, int many);      /* the same */
void stage_draw(Person *p, int n, void (*over)(void));  /* over: draws what lies above the picture, with the three below */
int  stage_wide(const char *s, int n);
void stage_text(float x, float y, uint32_t c, const char *s, int n);
void stage_slim(float k);        /* how wide letters are, 1: as they are drawn */
void stage_letters(float x, float y, float size, uint32_t c, const char *s, int n);      /* size: how high a line is; stage_text: 26 */
void stage_picture(float x0, float y0, float x1, float y1, uint32_t c, int material);     /* a material that is see-through */
int  stage_where(const float *p, float *o);         /* a point of the world on the picture, o[2]: how large 1 is there. 0: too near or behind */
void stage_big(float x, float y, float size, uint32_t c, char q);        /* one letter around x, y */
void stage_disc(float x, float y, float r, uint32_t c);
void stage_box(float x0, float y0, float x1, float y1, uint32_t c);
extern uint32_t stage_keep;                             /* before stage_init: so much graphics memory stays free for somebody else */
#endif
