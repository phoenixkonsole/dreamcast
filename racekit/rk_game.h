/* What a game gives to rk_app.c: its rules and how its cars drive. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RK_GAME_H
#define RK_GAME_H
#include "rk_draw.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *en, *de; } Words;
typedef struct { Words name; int n; Words choice[8]; int start; } Option;
typedef struct { const char *title, *savefile, *appid, *desc; uint32_t colour; Words sub, story; const Option *option; int noption; int rivals; } GameInfo;      /* rivals: others drive as well, so there are places */
extern const GameInfo game_info;
/* CATALOG.BIN, RKG1: how many tracks, cars, cups, songs; then the entries */
typedef struct { char name[32], text[2][96]; float length, par[2]; uint32_t flags; char more[36]; } TrackEntry;    /* files Tnn.TRK, .TEX, .PIC, .GH0, .GH1; par: seconds of one lap, the other way round; flags 1: also the other way round */
typedef struct { char name[32], text[2][64]; float mass, power, top, accel; uint32_t flags; char more[44]; } CarEntry;    /* Cnn.CAR, .PHY */
typedef struct { char name[2][32]; uint32_t n; uint8_t track[12]; } CupEntry;
typedef struct { char name[60]; uint32_t flags; } SongEntry;
typedef struct { char magic[4]; uint32_t ntrack, ncar, ncup, nsong, pad[3]; } Catalog;
typedef struct { float steer, gas, brake, hand, boost, flip; int up, down; } Drive;         /* steer: right is more than 0 */
enum { EV_CHECK = 1, EV_WRONG = 2, EV_LAP = 4, EV_BEST = 8, EV_FINISH = 16, EV_HIT = 32, EV_GO = 64, EV_COUNT = 128, EV_BACK = 256 };
typedef struct {
    int track, car, reverse, laps, option[8];            /* what was chosen */
    float count, time, laptime, last, best, ahead; int lap, check, checks, wrong, finished, place, cars, events;    /* count: seconds up to the start; ahead: before (-) or behind the best way there was, 1e9: unknown */
    float gate[4]; float percent; int points;             /* points: of a cup, when it is finished */
} Race;
extern Race race;
int  game_init(void);                                     /* reads what is common to all tracks */
int  game_load(const uint8_t *track, const char *carfile);        /* race says which; the track is in the drawer already. 0: fine */
void game_start(void);                                    /* everybody to the start */
void game_step(float dt, const Drive *d);
void game_pilot(Drive *d);                               /* how a good driver would do it: for tests and shows */
void game_show(float part);                               /* the car stands at this part of the way: for pictures */
void game_back(void);                                     /* the player asks for help */
int  game_cars(Shown *out, int most);                     /* the first is the player */
void game_bar(char *out, int size);                       /* one line of its own for the screen; may be empty */
int  game_model(int slot, char *file, int size);          /* which other models and colours it needs: gives the colour, or -1 */
void *rk_load(const char *name, size_t *size, int must);  /* from the disc; for free() */
#ifdef __cplusplus
}
#endif
#endif
