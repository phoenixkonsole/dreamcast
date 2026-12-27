/* The race engine of TORCS (raceengine.cpp, raceinit.cpp: (C) 2002-2014 Eric Espie, Bernhard Wymann, GPL v2 or later)
   without windows, menus and libraries loaded while running. Changes (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "race.h"
#include "human.h"
#include "../engine/track/trackinc.h"

extern void SimConfig(tCarElt *carElt, RmInfo *);
extern void SimReConfig(tCarElt *carElt);
extern void SimUpdate(tSituation *, double deltaTime, int telemetry);
extern void SimInit(int nbcars, tTrack *track, tdble fuelFactor, tdble damageFactor);
extern void SimShutdown(void);
extern "C" int bt(tModInfo *modInfo);

tRmInfo tc;
static tSituation situation;
static tModInfo bots[MAX_MOD_ITF];
static tRobotItf robots[MOST_CARS];
static tCarElt cars[MOST_CARS];
static tCarElt *order[MOST_CARS];
static tReCarInfo infos[MOST_CARS];
static tRmCarRules rules[MOST_CARS];
char race_msg[64], race_big[48];
static double msg_until, big_until;
double sim_step = RCM_MAX_DT_SIMU;
static double owed;

/* ------------------------------------------------------------- messages */
static void say(const char *text, double life) { snprintf(race_msg, sizeof race_msg, "%s", text); msg_until = situation.currentTime + life; }
static void shout(const char *text, double life) { snprintf(race_big, sizeof race_big, "%s", text); big_until = situation.currentTime + life; }

/* --------------------------------------------------------------- pits */
static void pit_time(tCarElt *car)
{
	tReCarInfo *info = &infos[car->index];
	const tRmRaceRules *r = &tc.raceRules;
	if (car->_pitStopType == RM_PIT_REPAIR) {
		info->totalPitTime = r->pitstopBaseTime + fabsf(car->_pitFuel) / r->refuelFuelFlow + fabsf((float)car->_pitRepair) * r->damageRepairFactor + car->_penaltyTime;
		RtInitCarPitSetup(car->_carHandle, &car->pitcmd.setup, situation._raceType != RM_TYPE_RACE);
		SimReConfig(car);
		for (int i = 0; i < 4; i++) {
			car->_tyreCondition(i) = 1.01f;
			car->_tyreT_in(i) = car->_tyreT_mid(i) = car->_tyreT_out(i) = 50.0f;
		}
	} else {
		info->totalPitTime = car->_penaltyTime;
	}
	car->_scheduledEventTime = situation.currentTime + info->totalPitTime;
	car->_penaltyTime = 0;
}

static void pits(tCarElt *car)
{
	tReCarInfo *info = &infos[car->index];
	tSituation *s = &situation;
	char text[80];
	static const float color[] = { 0, 0, 1, 1 };
	if (!car->_pit) return;
	if (car->ctrl.raceCmd & RM_CMD_PIT_ASKED) {
		strcpy(car->ctrl.msg[2], car->_pit->pitCarIndex == TR_PIT_STATE_FREE ? "Can Pit" : "Pit Occupied");
		memcpy(car->ctrl.msgColor, color, sizeof color);
	}
	if (car->_state & RM_CAR_STATE_PIT) {
		car->ctrl.raceCmd &= ~RM_CMD_PIT_ASKED;
		if (car->_scheduledEventTime < s->currentTime) {
			car->_state &= ~RM_CAR_STATE_PIT;
			car->_pit->pitCarIndex = TR_PIT_STATE_FREE;
			snprintf(text, sizeof text, "%s pit stop %.1fs", car->_name, (double)info->totalPitTime);
			say(text, 5);
		} else {
			snprintf(car->ctrl.msg[2], 32, "in pits %.1fs", s->currentTime - info->startPitTime);
		}
		return;
	}
	if (!(car->ctrl.raceCmd & RM_CMD_PIT_ASKED) || car->_pit->pitCarIndex != TR_PIT_STATE_FREE || (s->_maxDammage && car->_dammage > s->_maxDammage)) return;
	tTrackSeg *seg = car->_trkPos.seg;
	float at = seg->lgfromstart + car->_trkPos.toStart * (seg->type == TR_STR ? 1 : seg->radius);
	if (!(at > car->_pit->lmin && at < car->_pit->lmax)) return;
	const int right = tc.track->pits.side == TR_RGT, side = right ? TR_SIDE_RGT : TR_SIDE_LFT;
	float border = right ? car->_trkPos.toRight : car->_trkPos.toLeft;
	tTrackSeg *beside = seg->side[side];
	float w = RtTrackGetWidth(beside, car->_trkPos.toStart);
	if (beside->side[side]) w += RtTrackGetWidth(beside->side[side], car->_trkPos.toStart);
	if (border + w >= tc.track->pits.width - car->_dimension_y / 2 || fabsf(car->_speed_x) >= 1 || fabsf(car->_speed_y) >= 1) return;
	car->_state |= RM_CAR_STATE_PIT;
	car->_nbPitStops++;
	for (int i = 0; i < car->_pit->freeCarIndex; i++) if (car->_pit->car[i] == car) { car->_pit->pitCarIndex = i; break; }
	info->startPitTime = s->currentTime;
	snprintf(text, sizeof text, "%s in pits", car->_name);
	say(text, 5);
	car->robot->rbPitCmd(car->robot->index, car, s);        /* a player gets fuel and repairs without a menu */
	pit_time(car);
}

/* ---------------------------------------------------- rules, penalties */
static void penalty_add(tCarElt *car, int what, const char *name)
{
	char text[80];
	snprintf(text, sizeof text, "%s %s penalty", car->_name, name);
	say(text, 5);
	tCarPenalty *p = (tCarPenalty *)calloc(1, sizeof *p);
	p->penalty = what;
	p->lapToClear = car->_laps + 5;
	GF_TAILQ_INSERT_TAIL(&car->_penaltyList, p, link);
}

static void race_rules(tCarElt *car)
{
	tTrack *track = tc.track;
	tRmCarRules *r = &rules[car->index];
	tReCarInfo *info = &infos[car->index];
	tTrackSeg *seg = RtTrackGetSeg(&car->_trkPos), *before = RtTrackGetSeg(&info->prevTrkPos);
	const int racing = situation._raceType == RM_TYPE_RACE;
	char text[80];
	if (car->_curLapTime > 84.5 + track->length / 10 && car->_driverType != RM_DRV_HUMAN) {
		car->_state |= RM_CAR_STATE_ELIMINATED;         /* it hangs */
		return;
	}
	if (!(car->_state & RM_CAR_STATE_FINISH)) {
		if (car->_commitBestLapTime && (car->priv.simcollision & SEM_COLLISION_XYSCENE)) {
			car->_commitBestLapTime = false;
			if (!racing) say("Hit wall, lap time invalidated", 4);
		}
		tTrackSeg *main = car->_trkPos.seg;
		const tTrackPitInfo *p = &track->pits;
		if (main->type != TR_STR) {
			int pit = 0;
			if (p->type == TR_PIT_ON_TRACK_SIDE) {
				int a = p->pitEntry->id, b = p->pitExit->id;
				pit = a < b ? main->id >= a && main->id <= b : main->id >= a || main->id <= b;
			}
			float over = 0, radius = 1, limit = car->_dimension_y * 0.7f;
			if (main->type == TR_LFT && !(pit && p->side == TR_LFT)) { over = car->_trkPos.toLeft; radius = main->radiusl; }
			else if (main->type == TR_RGT && !(pit && p->side == TR_RGT)) { over = car->_trkPos.toRight; radius = main->radiusr; }
			if (over < -limit) {
				if (!racing && car->_commitBestLapTime) say("Cut corner, lap time invalidated", 4);
				car->_commitBestLapTime = false;
				radius -= limit;
				if (racing && radius > 1) car->_penaltyTime += car->pub.speed * (float)sim_step * (-over - limit) / radius;
			}
		}
	}
	if (car->_skillLevel < 3) return;                       /* only for the pros */

	tCarPenalty *pen = GF_TAILQ_FIRST(&car->_penaltyList);
	if (pen) {
		if (car->_laps > pen->lapToClear) { car->_state |= RM_CAR_STATE_ELIMINATED; return; }
		strcpy(car->ctrl.msg[3], pen->penalty == RM_PENALTY_DRIVETHROUGH ? "Drive Through Penalty" : pen->penalty == RM_PENALTY_STOPANDGO ? "Stop And Go Penalty" : "");
	}
	if (before->raceInfo & TR_PITSTART) {
		if ((seg->raceInfo & TR_PIT) && pen) r->ruleState |= pen->penalty == RM_PENALTY_DRIVETHROUGH ? RM_PNST_DRIVETHROUGH : RM_PNST_STOPANDGO;
	} else if (before->raceInfo & TR_PIT) {
		if (seg->raceInfo & TR_PIT) {
			if (car->_state & RM_CAR_STATE_PIT) {
				if (r->ruleState & RM_PNST_DRIVETHROUGH) r->ruleState &= ~RM_PNST_DRIVETHROUGH;
				else if (r->ruleState & RM_PNST_STOPANDGO) r->ruleState |= RM_PNST_STOPANDGO_OK;
			} else if ((r->ruleState & RM_PNST_STOPANDGO_OK) && car->_pitStopType != RM_PIT_STOPANDGO) r->ruleState &= ~(RM_PNST_STOPANDGO | RM_PNST_STOPANDGO_OK);
		} else if (seg->raceInfo & TR_PITEND) {
			if ((r->ruleState & (RM_PNST_DRIVETHROUGH | RM_PNST_STOPANDGO_OK)) && pen) {
				snprintf(text, sizeof text, "%s penalty cleared", car->_name);
				say(text, 5);
				GF_TAILQ_REMOVE(&car->_penaltyList, pen, link);
				free(pen);
			}
			r->ruleState = 0;
		} else if (!(r->ruleState & RM_PNST_STNGO)) { penalty_add(car, RM_PENALTY_STOPANDGO, "stop & go"); r->ruleState = RM_PNST_STNGO; }
	} else if (seg->raceInfo & TR_PITEND) r->ruleState = 0;
	else if ((seg->raceInfo & TR_PIT) && !(r->ruleState & RM_PNST_STNGO)) { penalty_add(car, RM_PENALTY_STOPANDGO, "stop & go"); r->ruleState = RM_PNST_STNGO; }
	if ((seg->raceInfo & TR_SPEEDLIMIT) && !(r->ruleState & (RM_PNST_SPD | RM_PNST_STNGO)) && car->_speed_x > track->pits.speedLimit) {
		penalty_add(car, RM_PENALTY_DRIVETHROUGH, "drive through");
		r->ruleState |= RM_PNST_SPD;
	}
}

/* ---------------------------------------------------------------- laps */
static const char *place(int n)
{
	static const char *const s[] = { "th", "st", "nd", "rd" };
	return s[n % 10 < 4 && (n < 11 || n > 13) ? n % 10 : 0];
}

static void lap_done(tCarElt *car)
{
	tSituation *s = &situation;
	tReCarInfo *info = &infos[car->index];
	char text[80];
	car->_laps++;
	car->_remainingLaps--;
	if (car->_laps > 1) {
		car->_lastLapTime = s->currentTime - info->sTime;
		car->_curTime += car->_lastLapTime;
		if (car->_bestLapTime != 0) car->_deltaBestLapTime = car->_lastLapTime - car->_bestLapTime;
		if ((car->_lastLapTime < car->_bestLapTime || car->_bestLapTime == 0) && car->_commitBestLapTime) car->_bestLapTime = car->_lastLapTime;
		car->_commitBestLapTime = true;
		if (car->_pos != 1) {
			car->_timeBehindLeader = car->_curTime - s->cars[0]->_curTime;
			car->_lapsBehindLeader = s->cars[0]->_laps - car->_laps;
			car->_timeBehindPrev = car->_curTime - s->cars[car->_pos - 2]->_curTime;
			s->cars[car->_pos - 2]->_timeBeforeNext = car->_timeBehindPrev;
		} else {
			car->_timeBehindLeader = 0;
			car->_lapsBehindLeader = 0;
			car->_timeBehindPrev = 0;
		}
		info->sTime = s->currentTime;
	}
	info->topSpd = info->botSpd = car->_currentMinSpeedForLap = car->_speed_x;
	if (car->_remainingLaps < 0 || s->_raceState == RM_RACE_FINISHING) {
		car->_state |= RM_CAR_STATE_FINISH;
		s->_raceState = RM_RACE_FINISHING;
		if (s->_raceType == RM_TYPE_RACE) {
			if (car->_pos == 1) { snprintf(text, sizeof text, "Winner %s", car->_name); shout(text, 10); }
			else { snprintf(text, sizeof text, "%s finished %d%s", car->_name, car->_pos, place(car->_pos)); say(text, 5); }
		}
	}
}

static void manage(tCarElt *car)
{
	tSituation *s = &situation;
	tReCarInfo *info = &infos[car->index];
	if (car->_speed_x > car->_topSpeed) car->_topSpeed = car->_speed_x;
	if (car->_speed_x > info->topSpd) info->topSpd = car->_speed_x;
	if (car->_speed_x < info->botSpd) info->botSpd = car->_currentMinSpeedForLap = car->_speed_x;
	pits(car);
	tTrackSeg *seg = car->_trkPos.seg;
	if (info->prevTrkPos.seg != seg) {
		if ((info->prevTrkPos.seg->raceInfo & TR_LAST) && (seg->raceInfo & TR_START)) {
			if (info->lapFlag) info->lapFlag--;
			else if (!(car->_state & RM_CAR_STATE_FINISH)) lap_done(car);
			else {                                          /* one lap for the others after the first has finished */
				for (int i = 0; i < s->_ncars; i++) s->cars[i]->_state |= RM_CAR_STATE_FINISH;
				return;
			}
		}
		if ((info->prevTrkPos.seg->raceInfo & TR_START) && (seg->raceInfo & TR_LAST)) info->lapFlag++;
	}
	race_rules(car);
	info->prevTrkPos = car->_trkPos;
	car->_curLapTime = s->currentTime - info->sTime;
	car->_distFromStartLine = seg->lgfromstart + car->_trkPos.toStart * (seg->type == TR_STR ? 1 : seg->radius);
	car->_distRaced = (car->_laps - (info->lapFlag + 1)) * tc.track->length + car->_distFromStartLine;
}

static void sort_cars(void)
{
	tSituation *s = &situation;
	int all = (s->cars[0]->_state & RM_CAR_STATE_FINISH) != 0;
	for (int i = 1; i < s->_ncars; i++) for (int j = i; j > 0; j--) {
		if (s->cars[j]->_state & RM_CAR_STATE_FINISH) break;
		all = 0;
		if (s->cars[j]->_distRaced <= s->cars[j - 1]->_distRaced) break;
		tCarElt *c = s->cars[j];
		s->cars[j] = s->cars[j - 1];
		s->cars[j - 1] = c;
		s->cars[j]->_pos = j + 1;
		s->cars[j - 1]->_pos = j;
	}
	if (all) s->_raceState = RM_RACE_ENDED;
}

static void one_step(double dt)
{
	tSituation *s = &situation;
	int second = (int)floorf((float)s->currentTime);
	if (second == -2) shout("Ready", 1);
	else if (second == -1) shout("Set", 1);
	else if (second == 0) shout("Go", 1);
	s->currentTime += dt;
	if (s->currentTime < 0) s->_raceState = RM_RACE_PRESTART;
	else if (s->_raceState == RM_RACE_PRESTART) {
		s->_raceState = RM_RACE_RUNNING;
		s->currentTime = 0;
		tc._reLastTime = 0;
	}
	if (s->currentTime - tc._reLastTime >= RCM_MAX_DT_ROBOTS) {
		s->deltaTime = s->currentTime - tc._reLastTime;
		for (int i = 0; i < s->_ncars; i++) if (!(s->cars[i]->_state & RM_CAR_STATE_NO_SIMU)) {
			tRobotItf *r = s->cars[i]->robot;
			r->rbDrive(r->index, s->cars[i], s);
		}
		tc._reLastTime = s->currentTime;
	}
	SimUpdate(s, dt, -1);
	for (int i = 0; i < s->_ncars; i++) manage(s->cars[i]);
	sort_cars();
	if (s->currentTime > msg_until) race_msg[0] = 0;
	if (s->currentTime > big_until) race_big[0] = 0;
}

void race_run(double seconds)
{
	for (owed += seconds; owed >= sim_step && !race_over(); owed -= sim_step) one_step(sim_step);
}

/* --------------------------------------------------------------- start */
static void starting_grid(void)
{
	tTrack *t = tc.track;
	void *h = t->params;
	tTrackSeg *seg = t->seg->next;
	while (seg->type == TR_STR) seg = seg->next;
	const char *pole = GfParmGetStr(h, RM_SECT_STARTINGGRID, RM_ATTR_POLE, seg->type == TR_LFT ? "left" : "right");
	float a = 0, b = t->width;
	if (!strcmp(pole, "left")) { a = t->width; b = -a; }
	int rows = (int)GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_ROWS, NULL, 2);
	if (rows < 1) rows = 1;
	float d1 = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_TOSTART, NULL, 25);
	float d2 = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_COLDIST, NULL, 20);
	float d3 = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_COLOFFSET, NULL, 10);
	float up = GfParmGetNum(h, RM_SECT_STARTINGGRID, RM_ATTR_INITHEIGHT, NULL, 0.2f);
	for (int i = 0; i < situation._ncars; i++) {
		tCarElt *car = &cars[i];
		car->_commitBestLapTime = true;
		float at = t->length - (d1 + (i / rows) * d2 + (i % rows) * d3);
		for (seg = t->seg; at < seg->lgfromstart; ) seg = seg->prev;
		float along = at - seg->lgfromstart;
		car->_trkPos.seg = seg;
		car->_trkPos.toRight = a + b * ((i % rows) + 1) / (rows + 1);
		car->_trkPos.toStart = seg->type == TR_STR ? along : along / seg->radius;
		RtTrackLocal2Global(&car->_trkPos, &car->_pos_X, &car->_pos_Y, TR_TORIGHT);
		car->_yaw = seg->angle[TR_ZS] + (seg->type == TR_LFT ? car->_trkPos.toStart : seg->type == TR_RGT ? -car->_trkPos.toStart : 0);
		car->_pos_Z = RtTrackHeightL(&car->_trkPos) + up;
		NORM0_2PI(car->_yaw);
		SimConfig(car, &tc);
	}
}

static void init_pits(void)
{
	tTrackPitInfo *p = &tc.track->pits;
	if (p->type != TR_PIT_ON_TRACK_SIDE) return;
	p->driversPitsNb = situation._ncars;
	p->carsPerPit = 1;
	for (int i = 0; i < p->nMaxPits; i++) {
		tTrackOwnPit *o = &p->driversPits[i];
		o->freeCarIndex = 0;
		o->pitCarIndex = TR_PIT_STATE_FREE;
		memset(o->car, 0, sizeof o->car);
	}
	for (int i = 0; i < situation._ncars && i < p->nMaxPits; i++) {
		tCarElt *car = &cars[i];
		tTrackOwnPit *o = &p->driversPits[i];
		float m = o->pos.seg->lgfromstart + o->pos.toStart, h = (p->len - car->_dimension_x) / 2;
		o->car[0] = car;
		o->freeCarIndex = 1;
		o->lmin = m - h;
		o->lmax = m + h;
		if (o->lmin > tc.track->length) o->lmin -= tc.track->length;
		if (o->lmax > tc.track->length) o->lmax -= tc.track->length;
		car->_pit = o;
	}
}

int race_track(const char *file)
{
	static int ready;
	if (!ready) { GfParmInit(); bt(bots); ready = 1; }
	race_no_track();
	tc.s = &situation;
	tc.track = TrackBuildv1((char *)file);
	if (!tc.track || !tc.track->seg) { tc.track = NULL; return -1; }
	return 0;
}

void race_no_track(void) { if (tc.track) TrackShutdown(); tc.track = NULL; }

static void *car_params(tCarElt *car, tRobotItf *r)
{
	char path[128];
	const int merge = GFPARM_MMODE_SRC | GFPARM_MMODE_DST | GFPARM_MMODE_RELSRC | GFPARM_MMODE_RELDST;
	snprintf(path, sizeof path, "cars/%s/%s.xml", car->_carName, car->_carName);
	void *h = GfParmReadFile(path, GFPARM_RMODE_STD);
	if (!h) return NULL;
	snprintf(car->_category, MAX_NAME_LEN, "%s", GfParmGetStr(h, SECT_CAR, PRM_CATEGORY, ""));
	snprintf(path, sizeof path, "categories/%s.xml", car->_category);
	void *c = GfParmReadFile(path, GFPARM_RMODE_STD), *own = NULL;
	if (c && !GfParmCheckHandle(c, h)) h = GfParmMergeHandles(c, h, merge);
	else if (c) GfParmReleaseHandle(c);
	r->rbNewTrack(r->index, tc.track, h, &own, &situation);
	if (own) {
		if (GfParmCheckHandle(h, own)) GfParmReleaseHandle(own);
		else h = GfParmMergeHandles(h, own, merge);
	}
	return h;
}

int race_begin(const Entry *e, int n, int laps, int type, int skill)
{
	if (!tc.track || n < 1) return -1;
	if (n > MOST_CARS) n = MOST_CARS;
	memset(&situation, 0, sizeof situation);
	memset(cars, 0, sizeof cars);
	memset(infos, 0, sizeof infos);
	memset(rules, 0, sizeof rules);
	race_msg[0] = race_big[0] = 0;
	msg_until = big_until = owed = 0;
	tc.s = &situation;
	tc.carList = cars;
	tc.rules = rules;
	tc._reCarInfo = infos;
	tc._reLastTime = -2;
	tc.raceRules.enabled = RmRaceRules::CORNER_CUTTING_TIME_PENALTY | RmRaceRules::CORNER_CUTTING_TIME_INVALIDATE | RmRaceRules::WALL_HIT_TIME_INVALIDATE;
	tc.raceRules.fuelFactor = tc.raceRules.damageFactor = type == RM_TYPE_RACE ? 1 : 0;
	tc.raceRules.refuelFuelFlow = 8;
	tc.raceRules.damageRepairFactor = 0.007f;
	tc.raceRules.pitstopBaseTime = 2;
	situation._raceType = type;
	situation._totLaps = laps;
	situation._maxDammage = 10000;
	situation._raceState = RM_RACE_PRESTART;
	situation.currentTime = -2;
	situation._ncars = n;
	situation.cars = order;
	for (int i = 0; i < n; i++) {
		tCarElt *car = &cars[i];
		tRobotItf *r = &robots[i];
		order[i] = car;
		GF_TAILQ_INIT(&car->_penaltyList);
		car->index = i;
		car->robot = r;
		memset(r, 0, sizeof *r);
		snprintf(car->_carName, MAX_NAME_LEN, "%s", e[i].car);
		if (e[i].human) {
			human_robot(e[i].human, r);
			car->_driverType = RM_DRV_HUMAN;
			car->_driverIndex = e[i].human;
			car->_skillLevel = skill;
			snprintf(car->_name, MAX_NAME_LEN, "Player %d", e[i].human);
			strcpy(car->_modName, "human");
		} else {
			bots[e[i].bot].fctInit(e[i].bot, r);
			car->_driverType = RM_DRV_ROBOT;
			car->_driverIndex = e[i].bot;
			car->_skillLevel = 2;
			snprintf(car->_name, MAX_NAME_LEN, "%s", bots[e[i].bot].name);
			strcpy(car->_modName, "bt");
		}
		snprintf(car->_teamname, MAX_NAME_LEN, "%s", car->_name);
		car->_raceNumber = car->_startRank = i;
		car->_pos = i + 1;
		car->_remainingLaps = laps;
		car->_carHandle = car_params(car, r);
		if (!car->_carHandle) { printf("TC no data for the car %s\n", e[i].car); return -1; }
		RtInitCarPitSetup(car->_carHandle, &car->pitcmd.setup, false);
	}
	SimInit(n, tc.track, tc.raceRules.fuelFactor, tc.raceRules.damageFactor);
	starting_grid();
	init_pits();
	for (int i = 0; i < n; i++) {
		infos[i].prevTrkPos = cars[i]._trkPos;
		cars[i].robot->rbNewRace(cars[i].robot->index, &cars[i], &situation);
	}
	SimUpdate(&situation, sim_step, -1);
	return 0;
}

void race_end(void)
{
	for (int i = 0; i < situation._ncars; i++) {
		tCarElt *car = &cars[i];
		if (car->robot->rbShutdown) car->robot->rbShutdown(car->robot->index);
		GfParmReleaseHandle(car->_carHandle);
		tCarPenalty *p;
		while ((p = GF_TAILQ_FIRST(&car->_penaltyList))) { GF_TAILQ_REMOVE(&car->_penaltyList, p, link); free(p); }
	}
	SimShutdown();
	situation._ncars = 0;
}

tCarElt *race_car(int human)
{
	for (int i = 0; i < situation._ncars; i++) if (cars[i]._driverType == RM_DRV_HUMAN && cars[i]._driverIndex == human) return &cars[i];
	return situation._ncars ? &cars[0] : NULL;
}
