/* Atoll Nord: the mission on the memory card. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_CARD_H
#define ATOLL_CARD_H
int  card_look(void);                                    /* level of the mission that is on a card, -1: none; takes a moment */
int  card_there(void);                                   /* what card_look has found last */
int  card_read(void);                                    /* goes on from there; the mission has to be loaded; 0: done */
void card_write(int level);                              /* returns at once */
int  card_state(void);                                   /* 1: writes, 2: just done, -1: did not work, 0: nothing to tell */
void card_wait(void);
#endif
