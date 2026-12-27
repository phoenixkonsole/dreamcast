/* Atoll Nord: the logic of a mission for the demo mode. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_STORY_H
#define ATOLL_STORY_H
#include <stdint.h>
#include "story_names.h"
#define WHO_PLAYER 60000                                 /* number of the player where a thing is meant; things count from 1 there, 0 is nobody */
typedef struct { float v[3]; } Val;
typedef struct { uint16_t kind, nin; uint32_t first; int32_t thing; } StoryNode; typedef struct { uint16_t port, what; union { float v[3]; uint32_t text; } u; } StoryInput; typedef struct { uint16_t from, out, to, in; } StoryEdge;
int  story_use(const StoryNode *n, uint32_t nn, const StoryInput *in, uint32_t ni, const StoryEdge *e, uint32_t ne, const float *tokens, uint32_t nt);
void story_start(void);
void story_free(void);
void story_frame(float dt);
void story_event(int thing, int port, float value);      /* something happened to a thing: comes out of its nodes */
void story_kind(int kind, int thing, int port, float value);         /* the same for one kind of node; thing -1: all of them */
void story_out(int node, int port, float value);
int  story_node(int node, StoryNode *out);
extern int story_steps, story_lost;
/* what the mission wants from the world; src/demo.c does it */
float story_number(int node, int port, float other); const float *story_vector(int node, int port); int story_who(int node, int port);
void world_arrive(int node, int kind, int thing, int port, const float *v);
void world_place(int who, float *p, float *ahead);       /* where somebody is and looks */
int  story_parts(void *part);                            /* struct Part of demo.h */
uint32_t story_size(void);
#endif
