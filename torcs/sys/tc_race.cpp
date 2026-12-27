/* Sets up and runs one race with the race engine of TORCS. (c) 2026 Pascal Papara, GPL v2 or later like TORCS */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <tgf.h>
#include <robottools.h>
#include "tc_race.h"

TcPad tc_pads[TC_MAXHUMAN];
TcSetup tc_setup;
void (*tc_loaded)(float);
char tc_msg[64], tc_bigmsg[64];
double tc_step = RCM_MAX_DT_SIMU;
int tc_steps;
static tModList *modules;

void ReSetRaceMsg(const char *msg) { snprintf(tc_msg, sizeof tc_msg, "%s", msg ? msg : ""); }
void ReSetRaceBigMsg(const char *msg) { snprintf(tc_bigmsg, sizeof tc_bigmsg, "%s", msg ? msg : ""); }

/* the crew does everything that is needed */
void RmPitMenuStart(tCarElt *, tRmInfo *, void *userdata, void (*callback)(void *)) { callback(userdata); }

tCarElt *tc_human_car(int k) {
    for (int i = 0; ReInfo && i < ReInfo->s->_ncars; i++) {
        tCarElt *c = &ReInfo->carList[i];
        if (c->_driverType == RM_DRV_HUMAN && c->_driverIndex == k + 1) return c;
    }
    return NULL;
}

static int load_module(const char *name, void *itf) {
    char path[64];
    snprintf(path, sizeof path, "modules/%s.so", name);
    if (GfModLoad(0, path, &modules)) return -1;
    return modules->modInfo->fctInit(modules->modInfo->index, itf);
}

int tc_race_start(void) {
    char path[128];
    const TcSetup *t = &tc_setup;
    ReInfo = (tRmInfo *)calloc(1, sizeof(tRmInfo));
    ReInfo->s = (tSituation *)calloc(1, sizeof(tSituation));
    static tModList *robots;
    robots = NULL;
    ReInfo->modList = &robots;
    ReInfo->_displayMode = RM_DISP_MODE_NORMAL;
    ReInfo->_reTimeMult = 1;
    tc_msg[0] = tc_bigmsg[0] = 0;
    if (load_module("track", &ReInfo->_reTrackItf) || load_module("simuv2", &ReInfo->_reSimItf)) return -1;

    void *p = ReInfo->params = GfParmReadFile("race.xml", GFPARM_RMODE_CREAT);
    ReInfo->_reRaceName = "Race";
    int n = 0;
    /* robots start in front: the players have something to overtake, and see each other */
    for (int i = 0; i < t->rivals; i++) {
        snprintf(path, sizeof path, "%s/%d", RM_SECT_DRIVERS_RACING, ++n);
        GfParmSetStr(p, path, RM_ATTR_MODULE, t->rival[i].module);
        GfParmSetNum(p, path, RM_ATTR_IDX, NULL, t->rival[i].index);
    }
    for (int i = 0; i < t->humans; i++) {
        snprintf(path, sizeof path, "%s/%d", RM_SECT_DRIVERS_RACING, ++n);
        GfParmSetStr(p, path, RM_ATTR_MODULE, "human");
        GfParmSetNum(p, path, RM_ATTR_IDX, NULL, i + 1);
    }
    tSituation *s = ReInfo->s;
    s->_ncars = n;
    s->_totLaps = t->laps;
    s->_raceType = t->type;
    s->_maxDammage = 10000;
    s->currentTime = -2.0;
    s->deltaTime = RCM_MAX_DT_SIMU;
    s->_raceState = RM_RACE_STARTING;
    ReInfo->raceRules.refuelFuelFlow = 8;
    ReInfo->raceRules.damageRepairFactor = 0.007f;
    ReInfo->raceRules.pitstopBaseTime = 2;
    ReInfo->raceRules.fuelFactor = 1;
    ReInfo->raceRules.damageFactor = t->skill < 3 ? 0.5f : 1;
    ReInfo->raceRules.enabled = RmRaceRules::WALL_HIT_TIME_INVALIDATE | RmRaceRules::CORNER_CUTTING_TIME_INVALIDATE;

    snprintf(path, sizeof path, "tracks/%s/%s/%s.xml", t->category, t->track, t->track);
    ReInfo->track = ReInfo->_reTrackItf.trkBuild(path);
    if (!ReInfo->track) return -2;
    if (tc_loaded) tc_loaded(.1f);
    if (ReInitCars()) return -3;
    if (ReInfo->s->_ncars != n) printf("TC only %d of %d cars\n", ReInfo->s->_ncars, n);
    ReInfo->_reCarInfo = (tReCarInfo *)calloc(s->_ncars, sizeof(tReCarInfo));
    for (int i = 0; i < s->_ncars; i++) {
        if (tc_loaded) tc_loaded(.6f + .4f * i / s->_ncars);
        ReInfo->_reCarInfo[i].prevTrkPos = s->cars[i]->_trkPos;
        s->cars[i]->robot->rbNewRace(s->cars[i]->robot->index, s->cars[i], s);
    }
    ReInfo->_reSimItf.update(s, RCM_MAX_DT_SIMU, -1);   /* as racemain.cpp does */
    for (int i = 0; i < s->_ncars; i++) s->cars[i]->ctrl.brakeCmd = 1.0;
    for (int i = 0; i * RCM_MAX_DT_SIMU < 1.0; i++) ReInfo->_reSimItf.update(s, RCM_MAX_DT_SIMU, -1);
    s->_raceState = RM_RACE_PRESTART;
    ReInfo->_reCurTime = 0;
    ReInfo->_reLastTime = 0;
    ReInfo->_reRunning = 1;
    return 0;
}

void tc_race_step(float dt) {
    static double left;
    left += dt;
    if (left > 0.25) left = 0.25;                       /* rather slower than a jump */
    while (left >= tc_step) {
        left -= tc_step;
        tc_steps++;
        ReOneStep(tc_step);
    }
}

void tc_race_end(void) {
    if (!ReInfo) return;
    ReInfo->_reSimItf.shutdown();
    ReRaceCleanDrivers();
    ReInfo->_reTrackItf.trkShutdown();
    GfModUnloadList(&modules);
    GfParmReleaseHandle(ReInfo->params);
    free(ReInfo->_reCarInfo);
    free(ReInfo->carList);
    free(ReInfo->rules);
    free(ReInfo->s);
    free(ReInfo);
    ReInfo = NULL;
}
void ReStop(void);
