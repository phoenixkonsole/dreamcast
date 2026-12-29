/* The race of Speed Dreams behind the interface that the TORCS port uses (torcs/sys/tc_race.h): both games are of one family, and so
   they share picture, sound and menus. (c) 2026 Pascal Papara, GPL v3 */
#include <cstdlib>
#include <cstring>
#include "race.h"
#include "sdfile.h"
#include "tc_race.h"

TcPad tc_pads[TC_MAXHUMAN];
TcSetup tc_setup;
char tc_msg[64], tc_bigmsg[64];
double tc_step = RCM_MAX_DT_SIMU;
int tc_steps;
static double left;

tCarElt *tc_human_car(int k) { return ReInfo && k >= 0 && k < 4 ? race_player(k) : NULL; }
void tc_os_init(void) {}
FILE *tc_open(const char *path) { return sd_fopen(path, "r"); }

void (*tc_loaded)(float);
static void loaded(int k, int n) { if (tc_loaded) tc_loaded(.1f + .9f * k / n); }

int tc_race_start(void) {
    const TcSetup &t = tc_setup;
    static char path[128];
    RaceSetup s = {};
    snprintf(path, sizeof path, "tracks/%s/%s/%s.xml", t.category, t.track, t.track);
    s.track = path;
    s.laps = t.laps;
    s.type = t.type;
    static const float level[4] = { 18, 10, 4, 0 };         /* 30 crawls, 0 is as fast as the car goes */
    static const float harm[4] = { 0, .4f, .7f, 1 };
    const int k = t.skill < 0 ? 0 : t.skill > 3 ? 3 : t.skill;
    s.skill = level[k];
    s.damage = harm[k];
    s.fuel = 1;
    /* robots start in front: the players have something to overtake, and see each other */
    for (int k = 0; k < t.rivals + t.humans && s.ncars < RACE_CARS; k++) {
        auto &g = s.grid[s.ncars++];
        const int who = t.ngrid ? t.grid[k] : k, i = who - t.rivals;
        g.player = i < 0 ? -1 : i;
        if (i < 0) { g.driver = t.rival[who].index; continue; }
        g.car = t.car[i];
        s.autogear[i] = !t.manual[i];
        s.helps[i] = !t.noaids[i];
    }
    s.players = t.humans;
    tc_msg[0] = tc_bigmsg[0] = 0;
    left = 0;
    if (!race_init(s, loaded)) { printf("SD the race cannot start\n"); race_end(); return -1; }
    for (int i = 0; i < t.humans; i++) if (tCarElt *c = race_player(i)) if (t.name[i][0]) strlcpy(c->_name, t.name[i], sizeof c->_name);
    return 0;
}

void tc_race_step(float dt) {
    if (!ReInfo) return;
    left += dt;
    if (left > .25) left = .25;                             /* rather slower than a jump */
    for (int i = 0; i < 4; i++) {
        RacePad &p = race_pad[i];
        TcPad &q = tc_pads[i];
        p.steer = q.steer; p.gas = q.gas; p.brake = q.brake;
        const tCarElt *c = race_player(i);
        const float limit = ReInfo->track->pits.speedLimit;
        if (q.limit && c && limit > 0) {                    /* keeps to the speed allowed in the pits */
            const float dv = limit - c->_speed_x;
            if (dv > 0) p.gas = MIN(p.gas, dv / 6);
            else { p.gas = 0; p.brake = MAX(p.brake, -dv / 5); }
        }
        if (q.up) p.up = true;                              /* stays until a driver has seen it, below */
        if (q.down) p.down = true;
        q.up = q.down = 0;
    }
    race_dt = tc_step;
    while (left >= tc_step && ReInfo->s->_raceState != RM_RACE_ENDED) {
        left -= tc_step;
        tc_steps++;
        const double was = ReInfo->_reLastRobTime;
        race_step();
        if (ReInfo->_reLastRobTime != was) for (int i = 0; i < 4; i++) race_pad[i].up = race_pad[i].down = false;
    }
    const tSituation *s = ReInfo->s;
    const bool on = race_msg.text[0] && s->currentTime < race_msg.until;
    strlcpy(tc_msg, on && !race_msg.big ? race_msg.text : "", sizeof tc_msg);
    if (s->currentTime < 0) strlcpy(tc_bigmsg, s->currentTime < -1 ? "Ready" : "Set", sizeof tc_bigmsg);
    else if (s->currentTime < 1) strlcpy(tc_bigmsg, "Go", sizeof tc_bigmsg);
    else strlcpy(tc_bigmsg, on && race_msg.big ? race_msg.text : "", sizeof tc_bigmsg);
}

void tc_race_end(void) { race_end(); }
