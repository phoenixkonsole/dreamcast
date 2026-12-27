/* Measures loading, memory and the time of a step on the console. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <malloc.h>
#include <cstring>
#include "race.h"
#include "tc_race.h"
#include "dc_files.h"
#ifndef BENCH_CARS
#define BENCH_CARS 4
#endif
#ifndef BENCH_TRACK
#define BENCH_TRACK "espie"
#endif
static void mem(const char *w) { struct mallinfo m = mallinfo(); printf("SD %s: used %d KB, taken %d KB\n", w, m.uordblks / 1024, m.arena / 1024); }
int main() {
    printf("SD bench\n");
    if (files_init()) { printf("SD no texts\nSD bench end\n"); return 1; }
    mem("start");
    for (int cars = 4; cars <= BENCH_CARS; cars += 2) {
        tc_setup = {};
        strcpy(tc_setup.category, "circuit");
        strcpy(tc_setup.track, BENCH_TRACK);
        tc_setup.humans = 1; tc_setup.rivals = cars - 1; tc_setup.laps = 2; tc_setup.type = RM_TYPE_RACE; tc_setup.skill = 3;
        strcpy(tc_setup.car[0], "sc-lynx-220");
        for (int i = 0; i < cars - 1; i++) tc_setup.rival[i].index = i * 2 + 1;
        uint64_t t = timer_us_gettime64();
        int r = tc_race_start();
        printf("SD start %d, %d cars, %d ms\n", r, cars, (int)((timer_us_gettime64() - t) / 1000));
        if (r) break;
        mem("loaded");
        for (int s = 0; s < 24; s += 4) {
            t = timer_us_gettime64();
            int n = tc_steps;
            for (int f = 0; f < 240; f++) { tc_pads[0].gas = s < 12; tc_pads[0].brake = s >= 12; tc_race_step(1 / 60.f); }
            int us = timer_us_gettime64() - t;
            printf("SD %2d s: %d %% of the time, %d us a step;", s + 4, us / 40000, us / (tc_steps - n));
            for (int i = 0; i < cars; i++) printf(" %d", (int)(ReInfo->s->cars[i]->_speed_x * 3.6f));
            printf("\n");
        }
        tc_race_end();
        mem("ended");
    }
    printf("SD bench end\n");
    return 0;
}
