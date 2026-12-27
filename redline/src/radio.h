/* Redline Atlas: who says what and when. Knows nothing of the console. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_RADIO_H
#define RA_RADIO_H
enum { L_LAP2, L_FINAL = 6, L_BEST, L_RECORD, L_FIRST, L_SECOND, L_THIRD, L_FOURTH, L_FIFTH, L_LAST, L_WINNER, L_WANTED, L_TOPCOP, L_PLACE1, L_LASTPLACE = L_PLACE1 + 5, L_LEAD,
    L_BACK1, L_FARBACK = L_BACK1 + 10, L_COOKING, L_EASY, L_MEDIUM = L_EASY + 2, L_HARD = L_MEDIUM + 2, L_HAIRPIN = L_HARD + 2, L_SCURVE, L_SLOW, L_HALT, L_WARNING, L_LASTWARNING, L_ARREST,
    L_UNIT, L_CRASHED, L_LOSTHIM, L_SEEN, L_HELP, L_CUSTODY, L_ASKBLOCK, L_BLOCKREADY, L_BLOCKFAILED, L_DISABLED, L_OVER, L_GOAHEAD = L_OVER + 4, L_UNDERSTOOD, L_BLOCKALLOWED, NLINE };
/* the order is that of LINES in tools/rdata/voices.py; EASY, MEDIUM, HARD: left, then right */
extern int codriver;                                     /* 0: is silent */
void radio_reset(void);
void radio_frame(float dt);                              /* after game_drive */
int  radio_take(void);                                   /* what is to be said now; -1: nothing */
int  bend_at(int seg, int *len);                         /* L_EASY..L_HAIRPIN if a bend begins at this node, in the direction of the race; else -1 */
#endif
