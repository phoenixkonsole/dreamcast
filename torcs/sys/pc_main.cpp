/* The simulation on the PC, for tests: pc DATA CATEGORY TRACK SECONDS HUMANS RIVALS. (c) 2026 Pascal Papara, GPL v2 or later like TORCS */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <tgf.h>
#include <robottools.h>
#include "tc_race.h"
static const char *root;
FILE *tc_open_file(const char *path) {
    char b[512];
    snprintf(b, sizeof b, "%s/%s", root, path);
    return fopen(b, "r");
}
static double now(void) { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
/* a simple driver at the controller */
static void play(int k) {
    tCarElt *c = tc_human_car(k); if (!c) return;
    TcPad *p = &tc_pads[k];
    tTrackSeg *seg = c->_trkPos.seg;
    float a = RtTrackSideTgAngleL(&c->_trkPos) - c->_yaw; NORM_PI_PI(a);
    p->steer = fmaxf(-1, fminf(1, (a - c->_trkPos.toMiddle / seg->width) * 1.5f));
    float r = 1000, d = -c->_trkPos.toStart * (seg->type == TR_STR ? 1 : seg->radius);
    for (tTrackSeg *s = seg; d < 130; s = s->next) { if (s->type != TR_STR && s->radius + d * 1.6f < r) r = s->radius + fmaxf(d, 0) * 1.6f; d += s->length; }
    float v = sqrtf(r * 11);
    p->gas = c->_speed_x < v ? 1 : 0; p->brake = c->_speed_x > v + 3 ? .7f : 0;
}
int main(int n, char **a) {
    if (n < 7) return 2;
    root = a[1];
    strcpy(tc_setup.category, a[2]); strcpy(tc_setup.track, a[3]);
    tc_setup.humans = atoi(a[5]); tc_setup.rivals = atoi(a[6]); tc_setup.laps = 5; tc_setup.type = RM_TYPE_RACE;
    if (n > 7) tc_step = atof(a[7]);
    static const char *const rob[] = { "bt", "olethros", "berniw", "inferno" };
    for (int i = 0; i < 4; i++) { snprintf(tc_setup.car[i], 32, "car%d-trb1", i + 1); snprintf(tc_setup.name[i], 32, "Player %d", i + 1); }
    for (int i = 0; i < tc_setup.rivals; i++) { strcpy(tc_setup.rival[i].module, rob[i % 4]); tc_setup.rival[i].index = 3 + i; }
    tc_os_init();
    double t = now();
    int r = tc_race_start();
    printf("start %d in %.2f s\n", r, now() - t);
    if (r) return 1;
    tSituation *s = ReInfo->s; int secs = atoi(a[4]);
    t = now();
    for (int f = 0; f < secs * 60 && s->_raceState != RM_RACE_ENDED; f++) {
        for (int k = 0; k < tc_setup.humans; k++) play(k);
        tc_race_step(1 / 60.0f);
        if (f % 600 == 599) { printf("%4d s", (f + 1) / 60); for (int i = 0; i < s->_ncars; i++) printf("  %s %.0f m %.0f km/h l%d d%d%s", s->cars[i]->_name, s->cars[i]->_distRaced, s->cars[i]->_speed_x * 3.6, s->cars[i]->_laps, s->cars[i]->_dammage, s->cars[i]->_state & RM_CAR_STATE_NO_SIMU ? " out" : ""); puts(""); }
        if (tc_bigmsg[0] && f % 60 == 0) printf("  > %s\n", tc_bigmsg);
    }
    printf("%.2f s for %d steps\n", now() - t, tc_steps);
    for (int i = 0; i < s->_ncars; i++) printf("%d %s best %.2f\n", i + 1, s->cars[i]->_name, s->cars[i]->_bestLapTime);
    tc_race_end();
    return 0;
}
