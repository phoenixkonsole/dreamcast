/* Saved states: each part names what it is made of, once for all directions. (c) 2026 Pascal Papara, GPL v2 or later */
#pragma once
#include "types.h"
#include "../../saturn/sys/pack.h"
enum { STATE_LOOK, STATE_SAVE, STATE_LOAD };       /* LOOK: only counts and compares what belongs to it */
typedef struct State { int mode, bad; u32 shape, size; Flow f; } State;
void state(State *s, void *p, u32 n);
#define STATE(s, x) state(s, &(x), sizeof(x))
void vdp_state(State *s), fm_state(State *s), psg_state(State *s), pcm_state(State *s), cd_state(State *s), mars_state(State *s), md_state(State *s);
void cdbios_state(State *s);
/* between two pictures. Return the bytes, 0: did not fit or does not belong to this game */
u32 state_save(u8 *to, u32 room);
int state_load(const u8 *from, u32 n);
u32 state_game(u32 *size);                         /* what tells the games apart; the bytes before they are packed */
