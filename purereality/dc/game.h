/* A level of a game with the game's own Blueprints, as convert/game.py packs it. (c) 2026 Pascal Papara, GPL v3 */
#ifndef GAME_H
#define GAME_H
#define MAXACTOR 1024
#include "pr.h"
#include "view.h"
enum { B_A, B_B, B_X, B_Y, B_START, B_L, B_R, B_UP, B_DOWN, B_LEFT, B_RIGHT };
typedef struct { uint32_t buttons; float axis[6]; } Pad;         /* left stick right and forward, right stick, both triggers */
typedef struct {
    float eye[3], at[3], up[3], fov;                      /* where the camera is, what it looks at, how wide (degrees) */
    Person *person; int npeople, paused, moving, nactors; char next[40]; float hour; int relit;       /* next: the level the game wants to go to, or ?quit */
    const Spark *spark; int nsparks; const Mark *mark; int nmarks; const Beam *beam; int nbeams;
    void (*sound)(int number, float loud); void (*music)(const char *file, float loud, int again);      /* from the disc; "": quiet */
} Game;
extern Game game;
int  game_keep(char *to, int most);                     /* what the game instance knows, as text for the next level */
void game_recall(const char *text);                     /* before game_open */
const char *game_open(const uint8_t *file, uint32_t size, Scene *s);    /* NULL: good. The file has to stay. Before stage_init, as things that move are added to the scene */
void game_put(const float *at);                         /* the player somewhere else, for tests */
void game_call(const char *who, const char *what);       /* an event of the actor whose name begins like this, for tests */
void game_step(float dt, const Pad *pad);
#endif
