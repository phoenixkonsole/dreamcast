/* The simulation on the PC, for tests: pc DATA CATEGORY TRACK SECONDS HUMANS RIVALS. (c) 2026 Pascal Papara, GPL v2 or later like TORCS */
#include <malloc.h>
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
/* length, width, pits, and 64 places along the middle; for the catalogue */
static int map_of(const char *cat, const char *name) {
    char path[128]; tTrackItf itf; tModList *m = NULL;
    root = getenv("TORCS_TEXTS"); if (!root) return 2;
    tc_os_init(); GfModLoad(0, "modules/track.so", &m); m->modInfo->fctInit(m->modInfo->index, &itf);
    snprintf(path, sizeof path, "tracks/%s/%s/%s.xml", cat, name, name);
    tTrack *t = itf.trkBuild(path); if (!t) return 1;
    printf("MAP %.1f %.1f %d", t->length, t->width, t->pits.type == TR_PIT_NONE ? 0 : t->pits.nMaxPits);
    tTrackSeg *s = t->seg->next;
    for (int i = 0; i < 64; i++) {
        float at = t->length * i / 64; while (s->lgfromstart + s->length < at) s = s->next;
        tTrkLocPos p; memset(&p, 0, sizeof p); p.seg = s; p.toStart = (at - s->lgfromstart) / (s->type == TR_STR ? 1 : s->radius); p.toRight = s->width / 2;
        float x, y; RtTrackLocal2Global(&p, &x, &y, TR_TORIGHT); printf(" %.1f %.1f", x, y);
    }
    puts("");
    return 0;
}
int main(int n, char **a) {
    if (n == 4 && !strcmp(a[1], "-map")) return map_of(a[2], a[3]);
    if (n < 7) return 2;
    root = a[1];
    strcpy(tc_setup.category, a[2]); strcpy(tc_setup.track, a[3]);
    tc_setup.humans = atoi(a[5]); tc_setup.rivals = atoi(a[6]); tc_setup.laps = 5; tc_setup.type = RM_TYPE_RACE;
    if (n > 7) tc_step = atof(a[7]);
    static const char *const rob[] = { "bt", "olethros", "berniw", "inferno" };
    for (int i = 0; i < 4; i++) { snprintf(tc_setup.car[i], 32, "car%d-trb1", i + 1); snprintf(tc_setup.name[i], 32, "Player %d", i + 1); }
    for (int i = 0; i < tc_setup.rivals; i++) { strcpy(tc_setup.rival[i].module, getenv("TORCS_ROBOT") ? getenv("TORCS_ROBOT") : rob[i % 4]); tc_setup.rival[i].index = 3 + i; }
    tc_os_init();
    for (int race = n > 8 ? atoi(a[8]) : 1; race--; ) {              /* one after the other: what stays behind? */
    double t = now();
    int r = tc_race_start();
    printf("start %d in %.2f s, %zu KB\n", r, now() - t, (mallinfo2().uordblks + mallinfo2().hblkhd) / 1024);
    if (getenv("TORCS_LINE")) {                             /* the middle of the road every 20 m, for tools/views.py */
        const tTrackSeg *g = ReInfo->track->seg->next;
        for (float at = 0; at < ReInfo->track->length; at += 20) {
            while (g->lgfromstart + g->length < at) g = g->next;
            tTrkLocPos q; memset(&q, 0, sizeof q);
            q.seg = (tTrackSeg *)g; q.toStart = (at - g->lgfromstart) / (g->type == TR_STR ? 1 : g->radius); q.toRight = g->width / 2;
            float x, y; RtTrackLocal2Global(&q, &x, &y, TR_TORIGHT);
            printf("LINE %.2f %.2f %.2f %.4f\n", x, y, RtTrackHeightL(&q), RtTrackSideTgAngleL(&q));
        }
        return 0;
    }
    if (r) return 1;
    tSituation *s = ReInfo->s; int secs = atoi(a[4]);
    t = now();
    for (int f = 0; f < secs * 60 && s->_raceState != RM_RACE_ENDED; f++) {
        for (int k = 0; k < tc_setup.humans; k++) tc_auto(k);
        tc_race_step(1 / 60.0f);
        if (f % 600 == 599) { printf("%4d s", (f + 1) / 60); for (int i = 0; i < s->_ncars; i++) printf("  %s %.0f m %.0f km/h l%d d%d%s", s->cars[i]->_name, s->cars[i]->_distRaced, s->cars[i]->_speed_x * 3.6, s->cars[i]->_laps, s->cars[i]->_dammage, s->cars[i]->_state & RM_CAR_STATE_NO_SIMU ? " out" : ""); puts(""); }
        if (tc_bigmsg[0] && f % 60 == 0) printf("  > %s\n", tc_bigmsg);
    }
    printf("%.2f s for %d steps\n", now() - t, tc_steps);
    for (int i = 0; i < s->_ncars; i++) printf("%d %s best %.2f\n", i + 1, s->cars[i]->_name, s->cars[i]->_bestLapTime);
    tc_race_end();
    }
    return 0;
}
