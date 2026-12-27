/* Drives a race on the PC as fast as it goes and prints what happened. Run inside the data folder.
   (c) 2026 Pascal Papara, GPL v3 */
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <chrono>
#include <malloc.h>
#include <robottools.h>
#include "race.h"
#include "tc_race.h"

extern tTrack *TrackBuildv1(const char *);
extern void gfParamInit(void);

/* what the catalogue of the disc has to know of a track: length, width, pits, 64 places along its middle */
static int map_of(const char *xml) {
    gfParamInit();
    tTrack *t = TrackBuildv1(xml);
    if (!t || !t->seg) return 1;
    printf("MAP %s %.1f %.1f %d", t->internalname, t->length, t->width, t->pits.type == TR_PIT_NONE ? 0 : t->pits.nMaxPits);
    tTrackSeg *s = t->seg->next;
    for (int i = 0; i < 64; i++) {
        float at = t->length * i / 64, x, y;
        while (s->lgfromstart + s->length < at) s = s->next;
        tTrkLocPos p = {};
        p.seg = s;
        p.toStart = (at - s->lgfromstart) / (s->type == TR_STR ? 1 : s->radius);
        p.toRight = s->width / 2;
        RtTrackLocal2Global(&p, &x, &y, TR_TORIGHT);
        printf(" %.0f %.0f", x, y);
    }
    puts("");
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "-map")) return map_of(argv[2]);
    int laps = argc > 1 ? atoi(argv[1]) : 1, cars = argc > 2 ? atoi(argv[2]) : 4, seconds = argc > 3 ? atoi(argv[3]) : 400;
    bool player = argc > 4 && atoi(argv[4]);
    static char xml[128] = "tracks/circuit/espie/espie.xml";
    if (argc == 7) snprintf(xml, sizeof xml, "tracks/%s/%s/%s.xml", argv[6], argv[5], argv[5]);
    if (argc == 6) {     /* through the interface of the TORCS port, twice, with a wrong track between: race LAPS CARS SECONDS PLAYERS TRACK */
        for (int turn = 0; turn < 5; turn++) {
            tc_setup = {};
            strcpy(tc_setup.category, "circuit");
            strcpy(tc_setup.track, turn == 3 ? "nowhere" : argv[5]);
            tc_setup.humans = atoi(argv[4]); tc_setup.rivals = cars; tc_setup.laps = laps; tc_setup.type = RM_TYPE_RACE; tc_setup.skill = 3;
            for (int i = 0; i < tc_setup.humans; i++) { strcpy(tc_setup.car[i], "sc-lynx-220"); snprintf(tc_setup.name[i], 32, "Human %d", i); }
            for (int i = 0; i < cars; i++) { strcpy(tc_setup.rival[i].module, "usr_sc"); tc_setup.rival[i].index = i * 2 + 1; }
            int r = tc_race_start();
            printf("start %d, %zu KB\n", r, mallinfo2().uordblks / 1024);
            if (r) continue;
            for (int f = 0; f < seconds * 60 && ReInfo->s->_raceState != RM_RACE_ENDED; f++) {
                for (int i = 0; i < tc_setup.humans; i++) { tc_pads[i].gas = .6f; if (f % 200 == 7) tc_pads[i].up = 1; }
                tc_race_step(1 / 60.f);
                if (f % 60 == 0 && f < 400) printf("%5.2f '%s' '%s'\n", ReInfo->s->currentTime, tc_msg, tc_bigmsg);
            }
            for (int i = 0; i < ReInfo->s->_ncars; i++) printf("%d %s lap %d %.0f m gear %d\n", i + 1, ReInfo->s->cars[i]->_name, ReInfo->s->cars[i]->_laps, ReInfo->s->cars[i]->_distRaced, ReInfo->s->cars[i]->_gear);
            tc_race_end();
        }
        return 0;
    }
    RaceSetup s = {};
    s.track = xml;
    s.laps = laps;
    s.type = RM_TYPE_RACE;
    s.skill = 5;
    s.ncars = cars;
    s.damage = s.fuel = 1;
    for (int i = 0; i < cars; i++) { s.grid[i].player = -1; s.grid[i].driver = i + 1; }
    if (player) { s.players = 1; s.grid[0].player = 0; s.grid[0].car = "sc-cavallo-360"; s.autogear[0] = s.helps[0] = true; }
    if (getenv("SD_STEP")) race_dt = atof(getenv("SD_STEP"));
    size_t before = mallinfo2().uordblks;
    auto now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    double t0 = now();
    if (!race_init(s)) { fprintf(stderr, "race_init failed\n"); return 1; }
    printf("track %s %.0f m, %d segments, %d pits; load %.2f s, %zu KB\n", ReInfo->track->name, ReInfo->track->length, ReInfo->track->nseg,
           ReInfo->track->pits.nMaxPits, now() - t0, (mallinfo2().uordblks - before) / 1024);
    t0 = now();
    tSituation *st = ReInfo->s;
    int n = 0;
    double said = -5;
    for (; n < seconds / race_dt && st->_raceState != RM_RACE_ENDED; n++) {
        if (player) {
            tCarElt *c = race_player(0);
            tTrackSeg *g = c->_trkPos.seg;
            /* a simple driver through the pad: middle of the road, braking before bends */
            float look = 10 + c->_speed_x * .7f, vmax = 90;
            tTrackSeg *q = g;
            for (float d = -c->_distFromStartLine + g->lgfromstart + g->length; d < 180; q = q->next, d += q->length)
                if (q->type != TR_STR) vmax = MIN(vmax, sqrtf(q->radius * 9 + 2 * 6 * MAX(d - q->length, 0.f)));
            tTrkLocPos p = {};
            q = g;
            float l = look + c->_distFromStartLine - g->lgfromstart;
            while (l > q->length) { l -= q->length; q = q->next; }
            p.seg = q; p.toStart = q->type == TR_STR ? l : l / q->radius; p.toRight = q->width / 2; p.toMiddle = 0;
            tdble x, y;
            extern void RtTrackLocal2Global(tTrkLocPos *, tdble *, tdble *, int);
            RtTrackLocal2Global(&p, &x, &y, TR_TORIGHT);
            float a = atan2f(y - c->_pos_Y, x - c->_pos_X) - c->_yaw;
            FLOAT_NORM_PI_PI(a);
            race_pad[0].steer = MAX(-1.f, MIN(1.f, a * 4));
            race_pad[0].gas = c->_speed_x < vmax ? 1 : 0;
            race_pad[0].brake = c->_speed_x > vmax + 2 ? 1 : 0;
        }
        race_step();
        if (race_msg.text[0] && race_msg.until > said) { said = race_msg.until; printf("%7.2f  %s\n", st->currentTime, race_msg.text); }
        for (int i = 0; i < st->_ncars; i++)
            if (!std::isfinite(st->cars[i]->_pos_X) || !std::isfinite(st->cars[i]->_speed_x)) { printf("car %d is lost at %.2f\n", i, st->currentTime); return 2; }
    }
    double t = now() - t0;
    printf("%.1f s driven in %.2f s (%.1f us per step and car)\n", st->currentTime, t, t * 1e6 / n / st->_ncars);
    for (int i = 0; i < st->_ncars; i++) {
        tCarElt *c = st->cars[i];
        printf("%2d %-18s %-18s laps %d best %7.3f last %7.3f top %3.0f km/h damage %d state %x dist %.0f\n", i + 1, c->_name, c->_carName, c->_laps - 1,
               c->_bestLapTime, c->_lastLapTime, c->_topSpeed * 3.6f, c->_dammage, c->_state, c->_distRaced);
    }
    race_end();
    printf("left after the end: %zu KB\n", (mallinfo2().uordblks - before) / 1024);
}
