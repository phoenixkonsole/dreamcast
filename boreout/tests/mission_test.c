/* Every mission on discs of all sizes: a place on the disc, a goal that can be met and missed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/mission.h"
int main(void) {
    for (int roads = 1; roads < 20; roads++) for (int n = 1; n < 12; n++) for (int i = 0; i < NMISSION; i++) { Mission m; mission_get(i, roads, n, &m); assert(m.road >= 0 && m.road < roads && m.car >= 0 && m.car < n && m.laps > 0 && m.text[0] && m.want >= 0); }
    lap_len = 3000; Tally t = { 0 }; cars[0].finish = 100; cars[0].best = 1; cars[0].place = 1; t.close = 99;
    for (int i = 0; i < NMISSION; i++) { Mission m; mission_get(i, 5, 5, &m); mission_par(&m, &m); assert(mission_won(&m, &t)); if (m.goal == G_TIME) assert(m.want > 60 && m.want < 200); Tally bad = { 9, 0 }; Car keep = cars[0]; cars[0].place = 4; cars[0].best = 999; assert(!mission_won(&m, &bad)); cars[0] = keep; cars[0].finish = 0; assert(!mission_won(&m, &t)); cars[0] = keep; }
    Save s; memset(&s, 0xff, sizeof s); save_fit(&s, 12, 10); assert(!s.done && !s.best[3] && mission_open(&s, 2) && !mission_open(&s, 3)); s.done = 3; s.best[1] = 70; save_fit(&s, 12, 10); assert(s.done == 3 && s.best[1] == 70 && mission_open(&s, 4) && !mission_open(&s, 5)); save_fit(&s, 1, 1); assert(!s.done && !s.best[1]);
    puts("missions: sound"); return 0;
}
