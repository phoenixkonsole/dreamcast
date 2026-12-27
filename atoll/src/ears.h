/* Atoll Nord: what is heard in the demo mode: the sounds of the game around the player, its music. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_EARS_H
#define ATOLL_EARS_H
int  ears_begin(void);                                   /* 1: the sounds of the mission are there; our own are gone then */
void ears_end(void);
void ears_frame(float dt, int talking);
void ears_quiet(int on);                                 /* paused */
#endif
