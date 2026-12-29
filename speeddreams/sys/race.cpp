/* Loads track and cars, puts them on the grid, runs drivers and physics, counts laps.
   Follows raceinit.cpp, racemain.cpp and racesituation.cpp of Speed Dreams 2.3.0, (c) 2002-2023 Eric Espie, Jean-Philippe Meuret, Simon Wood
   and others, GPL v2 or later. Dreamcast version (c) 2026 Pascal Papara, GPL v3 */
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <portability.h>
#include <robot.h>
#include <robottools.h>
#include <teammanager.h>
#include "standardgame.h"
#include "sim.h"
#include "trackinc.h"
#include "race.h"
#include "player.h"
#include "sdfile.h"

extern "C" int moduleWelcome(const tModWelcomeIn *in, tModWelcomeOut *out);
extern "C" int moduleInitialize(tModInfo *info);
extern void gfParamInit(void);
extern void TrackShutdown(void);
void SimUpdate(tSituation *s, float dt);   /* double is float in there, see compat/single.h */
static const float simdt = (float)RCM_MAX_DT_SIMU;
double race_dt = RCM_MAX_DT_SIMU;

tRmInfo *ReInfo;
RacePad race_pad[4];
RaceMsg race_msg;
int race_startlight;
static RaceSetup setup;
static tModInfo *mods;
static int nmods;
static bool simulating;
static tCarElt *players[4];

RePhysics &RePhysicsEngine() { static RePhysics p; return p; }
ReUserItf &ReUI() { static ReUserItf u; return u; }
ReSituation &ReSituation::self() { static ReSituation s; return s; }
void RePhysics::reconfigureCar(tCarElt *car) { SimReConfig(car); }
void ReSavePracticeLap(tCarElt *) {}
void ReSituation::setRaceMessage(const std::string &msg, double life, bool big) {
    strlcpy(race_msg.text, msg.c_str(), sizeof race_msg.text);
    race_msg.big = big;
    race_msg.until = ReInfo->s->currentTime + life;
}
tCarElt *race_player(int n) { return players[n]; }

static const char *const modname = "usr_sc";

static void load_drivers() {
    if (mods) return;
    tModWelcomeIn in = {};
    tModWelcomeOut out = {};
    in.name = modname;
    moduleWelcome(&in, &out);
    nmods = out.maxNbItf;
    mods = (tModInfo *)calloc(nmods + 1, sizeof(tModInfo));
    moduleInitialize(mods);
}

static bool load_car(int i) {
    const auto &g = setup.grid[i];
    tCarElt *elt = &ReInfo->carList[i];
    tTrack *track = ReInfo->track;
    char buf[256], path[128];
    GF_TAILQ_INIT(&elt->_penaltyList);
    elt->index = i;
    elt->robot = (tRobotItf *)calloc(1, sizeof(tRobotItf));
    elt->_moduleIndex = i;
    if (g.player < 0) {
        tModInfo *m = nullptr;
        for (int k = 0; k < nmods; k++) if (mods[k].index == g.driver) m = &mods[k];
        if (!m) return false;
        m->fctInit(m->index, elt->robot);
        elt->_driverType = RM_DRV_ROBOT;
        elt->_driverIndex = g.driver;
        elt->_skillLevel = PRO;
        strlcpy(elt->_modName, modname, sizeof elt->_modName);
        snprintf(buf, sizeof buf, "drivers/%s/%s.xml", modname, modname);
        void *r = GfParmReadFile(buf, GFPARM_RMODE_STD);
        snprintf(path, sizeof path, "%s/%s/%d", ROB_SECT_ROBOTS, ROB_LIST_INDEX, g.driver);
        strlcpy(elt->_name, GfParmGetStr(r, path, ROB_ATTR_NAME, "none"), sizeof elt->_name);
        strlcpy(elt->_sname, GfParmGetStr(r, path, ROB_ATTR_SNAME, "none"), sizeof elt->_sname);
        strlcpy(elt->_cname, GfParmGetStr(r, path, ROB_ATTR_CODE, "---"), 4);
        strlcpy(elt->_teamname, GfParmGetStr(r, path, ROB_ATTR_TEAM, "none"), sizeof elt->_teamname);
        strlcpy(elt->_carName, g.car && *g.car ? g.car : GfParmGetStr(r, path, ROB_ATTR_CAR, ""), sizeof elt->_carName);
        elt->_raceNumber = (int)GfParmGetNum(r, path, ROB_ATTR_RACENUM, NULL, 0);
        GfParmReleaseHandle(r);
    } else {
        player_robot(g.player, elt->robot, setup.autogear[g.player], setup.helps[g.player]);
        players[g.player] = elt;
        elt->_driverType = RM_DRV_HUMAN;
        elt->_driverIndex = g.player + 1;
        elt->_skillLevel = setup.helps[g.player] ? ROOKIE : SEMI_PRO;
        strlcpy(elt->_modName, "human", sizeof elt->_modName);
        snprintf(elt->_name, sizeof elt->_name, "Player %d", g.player + 1);
        snprintf(elt->_sname, sizeof elt->_sname, "Player %d", g.player + 1);
        snprintf(elt->_cname, 4, "PL%d", g.player + 1);
        snprintf(elt->_teamname, sizeof elt->_teamname, "player-%d", g.player + 1);
        strlcpy(elt->_carName, g.car, sizeof elt->_carName);
        elt->_raceNumber = g.player + 1;
    }
    elt->_startRank = i;
    elt->_pos = i + 1;
    elt->_remainingLaps = ReInfo->s->_totLaps;

    /* rules of the category first, then the car, then what the driver has set up */
    snprintf(buf, sizeof buf, "cars/models/%s/%s.xml", elt->_carName, elt->_carName);
    void *car = GfParmReadFile(buf, GFPARM_RMODE_STD);
    if (!car) return false;
    strlcpy(elt->_category, GfParmGetStr(car, SECT_CAR, PRM_CATEGORY, ""), sizeof elt->_category);
    snprintf(buf, sizeof buf, "cars/categories/%s.xml", elt->_category);
    void *cat = GfParmReadFile(buf, GFPARM_RMODE_STD);
    if (!cat || GfParmCheckHandle(cat, car)) return false;
    const int mode = GFPARM_MMODE_SRC | GFPARM_MMODE_DST | GFPARM_MMODE_RELSRC | GFPARM_MMODE_RELDST;
    car = GfParmMergeHandles(cat, car, mode);
    void *own = nullptr;
    elt->robot->rbNewTrack(elt->robot->index, track, car, &own, ReInfo->s);
    if (own && own != car) {
        if (GfParmCheckHandle(car, own)) return false;
        car = GfParmMergeHandles(car, own, mode);
    }
    elt->_carHandle = car;
    elt->_paramsHandle = car;

    elt->_nbSectors = track->numberOfSectors;
    elt->_curSplitTime = (double *)malloc(sizeof(double) * elt->_nbSectors);
    elt->_bestSplitTime = (double *)malloc(sizeof(double) * elt->_nbSectors);
    for (int k = 0; k < elt->_nbSectors; k++) elt->_curSplitTime[k] = elt->_bestSplitTime[k] = -1;
    elt->_trackPositionCount = (int)(track->length + 1);
    elt->_currLapTimeAtTrackPosition = (float *)calloc(elt->_trackPositionCount, sizeof(float));
    elt->_bestLapTimeAtTrackPosition = (float *)calloc(elt->_trackPositionCount, sizeof(float));
    return true;
}

static void starting_grid() {
    tTrack *t = ReInfo->track;
    void *h = t->params;
    tTrackSeg *seg = t->seg->next;
    while (seg->type == TR_STR) seg = seg->next;
    const char *pole = GfParmGetStr(h, RM_SECT_STARTINGGRID, RM_ATTR_POLE, seg->type == TR_LFT ? "left" : "right");
    bool left = !strcmp(pole, "left");
    float a = left ? t->width : 0, b = left ? -t->width : t->width;
    int rows = (int)GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_ROWS, NULL, 2);
    float d1 = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_TOSTART, NULL, 10);
    float d2 = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_COLDIST, NULL, 10);
    float d3 = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_COLOFFSET, NULL, 5);
    float hi = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_INITHEIGHT, NULL, .3f);
    if (rows < 1) rows = 1;
    for (int i = 0; i < ReInfo->s->_ncars; i++) {
        tCarElt *car = &ReInfo->carList[i];
        car->_speed_x = 0;
        float pos = t->length - (d1 + (i / rows) * d2 + (i % rows) * d3);
        for (seg = t->seg; pos < seg->lgfromstart; ) seg = seg->prev;
        float ts = pos - seg->lgfromstart;
        car->_trkPos.seg = seg;
        car->_trkPos.toRight = a + b * ((i % rows) + 1) / (rows + 1);
        car->_trkPos.toStart = seg->type == TR_STR ? ts : ts / seg->radius;
        RtTrackLocal2Global(&car->_trkPos, &car->_pos_X, &car->_pos_Y, TR_TORIGHT);
        car->_yaw = seg->angle[TR_ZS] + (seg->type == TR_STR ? 0 : seg->type == TR_RGT ? -car->_trkPos.toStart : car->_trkPos.toStart);
        car->_pos_Z = RtTrackHeightL(&car->_trkPos) + hi;
        FLOAT_NORM0_2PI(car->_yaw);
        SimConfig(car);
    }
}

static void pits() {
    tTrackPitInfo *p = &ReInfo->track->pits;
    if (p->type != TR_PIT_ON_TRACK_SIDE && p->type != TR_PIT_NO_BUILDING) return;
    p->driversPitsNb = ReInfo->s->_ncars;
    p->carsPerPit = 1;
    for (int i = 0; i < p->nMaxPits; i++) {
        tTrackOwnPit *o = &p->driversPits[i];
        o->freeCarIndex = 0;
        o->pitCarIndex = TR_PIT_STATE_FREE;
        for (int j = 0; j < TR_PIT_MAXCARPERPIT; j++) o->car[j] = NULL;
        if (i >= ReInfo->s->_ncars) continue;
        tCarElt *car = &ReInfo->carList[i];
        float mid = o->pos.seg->lgfromstart + o->pos.toStart, half = (p->len - car->_dimension_x) / 2;
        o->lmin = fmodf(mid - half + ReInfo->track->length, ReInfo->track->length);
        o->lmax = fmodf(mid + half, ReInfo->track->length);
        o->car[0] = car;
        o->freeCarIndex = 1;
        car->_pit = o;
    }
}

bool race_init(const RaceSetup &s, void (*progress)(int, int)) {
    static bool once;
    if (!once) { gfParamInit(); once = true; }
    setup = s;
    memset(players, 0, sizeof players);
    memset(race_pad, 0, sizeof race_pad);
    race_msg.text[0] = 0;
    char skill[256];
    snprintf(skill, sizeof skill, "<?xml version=\"1.0\"?><params name=\"Skill\" type=\"template\"><section name=\"skill\">"
             "<attnum name=\"level\" min=\"0\" max=\"30\" val=\"%.1f\"/></section></params>", s.skill);
    sdfile_set("config/raceman/extra/skill.xml", skill);
    load_drivers();
    ReInfo = (tRmInfo *)calloc(1, sizeof(tRmInfo));
    ReInfo->s = (tSituation *)calloc(1, sizeof(tSituation));
    FILE *there = sd_fopen(s.track, "r");
    if (!there) return false;
    fclose(there);
    ReInfo->track = TrackBuildv1(s.track);
    if (!ReInfo->track) return false;
    ReInfo->track->local.timeofdayindex = 7;
    tSituation *st = ReInfo->s;
    st->_totLaps = s.laps;
    st->_totTime = -1;
    st->_maxDammage = 10000;
    st->_raceType = s.type;
    st->_features = RM_FEATURE_WETTRACK;
    st->nbPlayers = s.players;
    st->deltaTime = RCM_MAX_DT_SIMU;
    ReInfo->raceRules.fuelFactor = s.fuel;
    ReInfo->raceRules.damageFactor = s.damage;
    ReInfo->raceRules.refuelFuelFlow = 8;
    ReInfo->raceRules.damageRepairFactor = .007f;
    ReInfo->raceRules.pitstopBaseTime = 2;
    ReInfo->raceRules.allTiresChangeTime = 5;
    ReInfo->carList = (tCarElt *)calloc(s.ncars, sizeof(tCarElt));
    ReInfo->rules = (tRmCarRules *)calloc(s.ncars, sizeof(tRmCarRules));
    ReInfo->_reCarInfo = (tReCarInfo *)calloc(s.ncars, sizeof(tReCarInfo));
    ReInfo->_displayMode = RM_DISP_MODE_NORMAL;
    st->cars = (tCarElt **)calloc(s.ncars, sizeof(tCarElt *));
    st->_ncars = s.ncars;
    for (int i = 0; i < s.ncars; i++) st->cars[i] = &ReInfo->carList[i];
    for (int i = 0; i < s.ncars; i++) {
        if (progress) progress(i, s.ncars * 2);
        if (!load_car(i)) return false;
    }
    SimInit(s.ncars, ReInfo->track);
    simulating = true;
    starting_grid();
    pits();
    for (int i = 0; i < s.ncars; i++) {
        if (progress) progress(s.ncars + i, s.ncars * 2);
        st->cars[i]->robot->rbNewRace(st->cars[i]->robot->index, st->cars[i], st);
    }
    RtTeamManagerStart();
    SimUpdate(st, simdt);
    for (int i = 0; i < s.ncars; i++) {
        ReInfo->_reCarInfo[i].prevTrkPos = st->cars[i]->_trkPos;
        memset(&st->cars[i]->ctrl, 0, sizeof(tCarCtrl));
        st->cars[i]->ctrl.brakeCmd = 1;
        st->cars[i]->_commitBestLapTime = true;
    }
    for (int j = 0; j < (int)(1.0 / RCM_MAX_DT_SIMU); j++) SimUpdate(st, simdt);
    ReInfo->_reTimeMult = 1;
    ReInfo->_reLastRobTime = -1;
    st->currentTime = -2;
    st->_raceState = RM_RACE_STARTING;
    return true;
}

void race_step() {
    tSituation *s = ReInfo->s;
    const double dt = race_dt;
    race_startlight = s->currentTime < -1 ? 2 : s->currentTime < 0 ? 1 : 0;
    ReInfo->_reCurTime += dt;
    s->currentTime += dt;
    if (s->currentTime < 0) s->_raceState = RM_RACE_PRESTART;
    else if (s->_raceState == RM_RACE_PRESTART) {
        s->_raceState = RM_RACE_RUNNING;
        s->currentTime = 0;
        ReInfo->_reLastRobTime = 0;
    }
    s->accelTime = s->currentTime;
    if (s->currentTime - ReInfo->_reLastRobTime >= RCM_MAX_DT_ROBOTS - 1e-6) {
        s->deltaTime = s->currentTime - ReInfo->_reLastRobTime;
        for (int i = 0; i < s->_ncars; i++) {
            tRobotItf *r = s->cars[i]->robot;
            if (!(s->cars[i]->_state & RM_CAR_STATE_NO_SIMU)) r->rbDrive(r->index, s->cars[i], s);
            else if (!(s->cars[i]->_state & RM_CAR_STATE_ENDRACE_CALLED) && (s->cars[i]->_state & RM_CAR_STATE_OUT) == RM_CAR_STATE_OUT) {
                if (r->rbEndRace) r->rbEndRace(r->index, s->cars[i], s);
                s->cars[i]->_state |= RM_CAR_STATE_ENDRACE_CALLED;
            }
        }
        ReInfo->_reLastRobTime = s->currentTime;
    }
    SimUpdate(s, (float)dt);
    bool best = false;
    for (int i = 0; i < s->_ncars; i++) ReCarsManageCar(s->cars[i], best);
    ReCarsSortCars();
}

void race_end() {
    if (!ReInfo) return;
    for (int i = 0; i < ReInfo->s->_ncars; i++) {
        tCarElt *c = &ReInfo->carList[i];
        if (c->robot && c->robot->rbShutdown) c->robot->rbShutdown(c->robot->index);
        while (tCarPenalty *p = !c->robot ? NULL : GF_TAILQ_FIRST(&c->_penaltyList)) { GF_TAILQ_REMOVE(&c->_penaltyList, p, link); free(p); }
        free(c->robot);
        free(c->_curSplitTime);
        free(c->_bestSplitTime);
        free(c->_currLapTimeAtTrackPosition);
        free(c->_bestLapTimeAtTrackPosition);
    }
    RtTeamManagerRelease();
    if (simulating) SimShutdown();
    simulating = false;
    for (int i = 0; i < ReInfo->s->_ncars; i++) if (ReInfo->carList[i]._carHandle) GfParmReleaseHandle(ReInfo->carList[i]._carHandle);
    if (ReInfo->track) TrackShutdown();
    free(ReInfo->s->cars);
    free(ReInfo->s);
    free(ReInfo->carList);
    free(ReInfo->rules);
    free(ReInfo->_reCarInfo);
    free(ReInfo);
    ReInfo = NULL;
    memset(players, 0, sizeof players);
}
