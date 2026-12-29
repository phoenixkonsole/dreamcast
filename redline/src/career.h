/* The Road Book: twenty-four events in six chapters, a garage and what it costs. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_CAREER_H
#define RA_CAREER_H
#include "game.h"
#define NCHAPTER 6
#define PERCHAPTER 4
#define NEVENT (NCHAPTER * PERCHAPTER)
#define NOWN 16
enum { U_ENGINE, U_TYRES, U_GEARS, NUP };
typedef struct { uint32_t id; uint8_t up[NUP], skin; } Owned;           /* id: from the name, a disc may have other cars */
typedef struct { uint32_t money; uint8_t medal[NEVENT]; Owned own[NOWN]; uint8_t nown, sel, event, pad; } Career;    /* medal: 3 gold, 2 silver, 1 bronze */
typedef struct { char title[24]; int track, mode, laps, time, reverse, traffic, police, prize, rain; float level; } Event;
uint32_t text_id(const char *s, uint32_t start);
Event career_event(int n, int ntrack);
int  career_points(const Career *c);                    /* of all medals */
int  career_need(int chapter);                          /* points that open it */
int  car_price(const CarEntry *e);
int  upgrade_price(const CarEntry *e, int level);       /* of the next level, 0: there is none */
Spec career_spec(const CarEntry *e, const Owned *o);
int  career_owns(const Career *c, uint32_t id);         /* place in the garage or -1 */
int  career_buy(Career *c, const CarEntry *e);
int  career_medal(const Event *e, const Spec *s);       /* what the race just driven was worth */
int  career_pay(Career *c, int event, const Event *e, int medal);       /* returns the money */
const char *career_goal(const Event *e, const Spec *s, char *b, int size);
#endif
