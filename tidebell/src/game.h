/* TIDEBELL: a quiet adventure on a tidal island. (c) 2026 Pascal Papara, GPL v3 */
#ifndef TB_GAME_H
#define TB_GAME_H
#include <stdint.h>
#include <math.h>
#define PI 3.14159265f

/* ---------------------------------------------------------------- world */
enum { MAT_GROUND, MAT_PLASTER, MAT_WOOD, MAT_ROOF, MAT_STONE, MAT_LEAF, MAT_CLOTH, NMAT };
#define GRID 64                 /* cells of the ground along one side */
#define CELL 3.5f
#define HALF (GRID * CELL / 2)
#define MAXQUAD 13000
typedef struct { float p[3], u, v; uint8_t c[3], glow; int8_t n[3], pad; } WV;       /* glow: a window, lit in the evening */
typedef struct { WV v[4]; uint8_t mat, chunk; uint16_t pad; } Quad;
typedef struct { int first, n, mat; float mid[3], r; } Batch;
typedef struct { float x0, z0, x1, z1, top; } Box;
typedef struct { float x, z, r; } Post;                 /* round obstacles */
typedef struct { float x, y, z, s; } Spot;
extern Quad *quads; extern int nquad, nbatch, nbox, npost, ntuft, nlamp;
extern Batch batches[600]; extern Box boxes[40]; extern Post posts[160]; extern Spot tufts[420], lamps[24];
extern float land[GRID + 1][GRID + 1];
int   world_build(void);                                /* 0: no memory */
float ground(float x, float z);                         /* also the jetty */
float tide_at(float hour);                              /* height of the sea */
#define NNODE 18
enum { N_LAND, N_SOUTH, N_SQUARE, N_INN, N_SALT, N_EAST, N_ROPE, N_PANS, N_BAR, N_WRECK, N_WEST, N_JETTY, N_MEADOW, N_COVE, N_FOOT, N_TOWER, N_NORTH, N_BEND };
extern const float node[NNODE][2]; extern const uint8_t edges[][2]; extern const int nedge;
int   path_next(int from, int to);
int   node_near(float x, float z);
#define TOWER_X 4.0f
#define TOWER_Z 40.0f
#define TOWER_TOP 11.0f         /* the bell hangs here, above the foot of the tower */

/* -------------------------------------------------------------- the game */
enum { P_ILKA, P_ODA, P_BRAM, P_JORY, P_SENNA, P_TOVE, P_PIM, P_CORVIN, NPEOPLE };
enum { M_TITLE, M_WALK, M_TALK, M_STONES, M_DUEL, M_TUNE, M_BOOK, M_END };
enum { K_A = 1, K_B = 2, K_X = 4, K_Y = 8, K_START = 16, K_UP = 32, K_DOWN = 64, K_LEFT = 128, K_RIGHT = 256 };
typedef struct { float x, y, turn; uint32_t held, hit; } Pad;             /* y: up is positive; turn: the camera, -1 .. 1 */
enum { S_ARRIVE, S_BRAM, S_JORY, S_EBB, S_CORVIN, S_ROPE, S_RETURN, S_DONE, NSTAGE };
enum { D_READY, D_WIND, D_HIT, D_BACK, D_PARRY, D_STUN, D_HURT, D_DOWN };
typedef struct { float x, z, yaw, walk, speed; int at, to, shown; } Person;
typedef struct { float x, hp, max, t; int act, high, guard, landed; } Fighter;
typedef struct { uint8_t who; const char *text[2]; } Line;
enum { SND_STEP, SND_SAND, SND_WOOD, SND_CLICK, SND_TALK, SND_GLASS, SND_SPLASH, SND_SWISH, SND_HIT, SND_PARRY, SND_BELL, SND_GULL, SND_SEA, SND_HARP, SND_PAD, SND_BASS, SND_DRUM, NSND };
#define NGLASS 12
typedef struct {
    int mode, stage, lang, day, coat, practised;
    float hour, t, tide, camyaw, campitch, fade;
    Person p[NPEOPLE]; uint32_t glass;
    /* talk */
    const Line *line; int nline, at, after, ask, pick; float shown; int with;
    /* stones */
    struct { int state, hops, best, last; float t, power, x, y, vx, vy, flash; } st;
    /* duel */
    struct { Fighter f[2]; int over, level; float t, think, shake; } du;
    /* tuning */
    struct { int state, round, len, at, lit; float t; uint8_t seq[8]; } tu;
    int menu, page, has_save; const char *note[2]; float note_t;
    uint32_t sounds; float bellpitch; int want_save;
} Game;
typedef struct { uint32_t magic; int32_t stage, lang, day, coat, practised, glass; float hour, x, z; } Save;
extern Game g; extern const Spot glasses[NGLASS];
void game_init(void);
void game_new(void);
void game_step(const Pad *p, float dt);
void game_save(Save *s);
int  game_load(const Save *s);
int  can_walk(float x, float z);
int  talk_partner(void);                                /* who can be spoken to now, 0: nobody */
int  place_of(int who, float hour);
float bell_note(int i);
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float smooth(float a, float b, float v) { v = clampf((v - a) / (b - a), 0, 1); return v * v * (3 - 2 * v); }

/* ----------------------------------------------------------------- texts */
enum { T_NEW, T_CONTINUE, T_LANGUAGE, T_HELP, T_BY, T_TALK, T_YES, T_NO, T_DAY, T_BOOK, T_WAIT, T_BACK, T_EBB, T_RISING, T_FALLING, T_FLOOD, T_GLASS, T_POWER, T_HOP, T_HOPS, T_AGAIN,
       T_LISTEN, T_PLAY, T_ROUND, T_DUELHELP, T_WON, T_LOST, T_CARRIED, T_FOUND, T_CONTROLS1, T_CONTROLS2, T_CONTROLS3, T_CONTROLS4, T_CONTROLS5, T_END1, T_END2, T_END3, T_THANKS, T_TOTITLE, T_SUB, NTEXT };
extern const char *const texts[NTEXT][2]; extern const char *const names[NPEOPLE]; extern const char *const tasks[NSTAGE][2];
#define TR(i) (texts[i][g.lang])
#endif
