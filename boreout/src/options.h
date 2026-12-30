/* Boreout DC: the pages behind Options, Special and the pause of a race. GPL v3 */
#ifndef BD_OPTIONS_H
#define BD_OPTIONS_H
#include "mission.h"
enum { O_OPTIONS, O_SPECIAL, O_PAUSE, O_CONTROLS, O_AUDIO, O_DISPLAY, O_CARD, O_PLAYER, O_CREDITS };
enum { O_STAY, O_BACK, O_VOICES };                       /* what the program has to do after a step */
enum { SET_MONO = 1, SET_STILL = 2, SET_PADB = 4, SET_WIDE = 8, SET_MANUAL = 16 };     /* bits of Save.set; all of them 0: as a new card has it */
void options_open(int page);
int  options_page(void);
int  options_step(int move, int side, int ok, int back);
void options_draw(void);
/* what main.c gives */
extern Save save; extern int dirty;
void settings_use(void);                                 /* puts what is in save into force */
int  card_store(void); int card_fetch(void);             /* 0: done or under way */
int  songs(void); void song(int n);
#endif
