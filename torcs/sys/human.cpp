/* The player as a "robot" of TORCS, after its driver human (human.cpp: (C) 2000-2013 Eric Espie, Bernhard Wymann,
   GPL v2 or later): anti-lock brakes, traction control, gears. Changes (c) 2026 Pascal Papara, GPL v3 */
#include <string.h>
#include "race.h"
#include "human.h"

Pad pads[MOST_HUMANS];
Help helps[MOST_HUMANS];
enum { DRWD, DFWD, D4WD };
static struct { int drive, reverse, pit_lap, stops; float clutch, steer; } me[MOST_HUMANS];
static tTrack *track;

static void new_track(int index, tTrack *t, void *car, void **own, tSituation *s)
{
	char text[64];
	track = t;
	snprintf(text, sizeof text, "drivers/human/car.xml");
	void *h = GfParmReadFile(text, GFPARM_RMODE_STD | GFPARM_RMODE_CREAT | GFPARM_RMODE_PRIVATE);
	float tank = GfParmGetNum(car, SECT_CAR, PRM_TANK, NULL, 100), fuel = 0.0008f * t->length * (s->_totLaps + 1) + 20;
	if (h) GfParmSetNum(h, SECT_CAR, PRM_FUEL, NULL, fuel < tank ? fuel : tank);
	*own = h;
}

static void new_race(int index, tCarElt *car, tSituation *s)
{
	int i = index - 1;
	memset(&me[i], 0, sizeof me[i]);
	const char *t = GfParmGetStr(car->_carHandle, SECT_DRIVETRAIN, PRM_TYPE, VAL_TRANS_RWD);
	me[i].drive = !strcmp(t, VAL_TRANS_FWD) ? DFWD : !strcmp(t, VAL_TRANS_4WD) ? D4WD : DRWD;
}

static float skid_angle(const tCarElt *car)
{
	float a = atan2f(car->_speed_Y, car->_speed_X) - car->_yaw;
	NORM_PI_PI(a);
	return a;
}

static float anti_lock(const tCarElt *car, float brake)
{
	if (fabsf(car->_speed_x) <= 10) return brake;
	float a = skid_angle(car), st = fabsf(car->_steerCmd), slip = 0;
	if (car->_speed_x > 5 && fabsf(a) > 0.2f) brake = MIN(brake, 0.10f + 0.70f * cosf(a));
	if (st > 0.1f) brake = MIN(brake, MAX(0.35f, 1 - (st - 0.1f) * (1 + st) * 0.6f));
	for (int i = 0; i < 4; i++) slip += car->_wheelSpinVel(i) * car->_wheelRadius(i);
	slip = car->_speed_x - slip / 4;
	if (slip > 2.5f) brake -= MIN(brake * 0.8f, (slip - 2.5f) / 5);
	return brake;
}

static float traction(const tCarElt *car, int drive, float gas)
{
	float angle = RtTrackSideTgAngleL((tTrkLocPos *)&car->_trkPos) - car->_yaw, most = 0, was = gas, st = fabsf(car->_steerCmd), a = skid_angle(car);
	NORM_PI_PI(angle);
	int type = car->_trkPos.seg->type;
	if (type == TR_STR) most = MIN(gas, 0.2f);
	else if (type == TR_LFT && angle < 0) most = MIN(gas, MIN(0.6f, -angle));
	else if (type == TR_RGT && angle > 0) most = MIN(gas, MIN(0.6f, angle));
	if (car->_speed_x > 5 && fabsf(a) > 0.2f) { gas = MIN(gas, 0.15f + 0.70f * cosf(a)); gas = MAX(gas, most); }
	if (st > 0.1f) gas = MIN(gas, MAX(0.35f, 1 - (st - 0.1f) * (1 + st) * 0.8f));
	float f = (car->_wheelSpinVel(FRNT_RGT) + car->_wheelSpinVel(FRNT_LFT)) * car->_wheelRadius(FRNT_LFT), r = (car->_wheelSpinVel(REAR_RGT) + car->_wheelSpinVel(REAR_LFT)) * car->_wheelRadius(REAR_LFT);
	float slip = (drive == D4WD ? (f + r) / 4 : drive == DFWD ? f / 2 : r / 2) - fabsf(car->_speed_x);
	if (slip > 2) gas = MIN(gas, was - MIN(was - 0.1f, (slip - 2) / 10));
	return gas;
}

static float auto_clutch(int i, int gear, int next, const tCarElt *car)
{
	if (next == 0 || next >= car->_gearNb) return 0;
	if (next != gear) me[i].clutch = 0.332f - next / 65.0f;
	if (me[i].clutch > 0) me[i].clutch -= (float)RCM_MAX_DT_ROBOTS;
	return MAX(0.0f, 2 * me[i].clutch);
}

static void drive(int index, tCarElt *car, tSituation *s)
{
	const int i = index - 1;
	Pad *p = &pads[i];
	const Help *h = &helps[i];
	memset(&car->ctrl, 0, sizeof car->ctrl);
	if (car->_laps != me[i].pit_lap) car->_raceCmd = RM_CMD_PIT_ASKED;
	/* the stick is short: it turns less far at speed, and the wheel follows with a limited pace */
	float want = -p->steer / (1 + 0.016f * MAX(0.0f, car->_speed_x)), step = (float)s->deltaTime * 4.5f;
	me[i].steer += MAX(-step, MIN(step, want - me[i].steer));
	car->_steerCmd = me[i].steer;
	float gas = p->gas, brake = p->brake;
	int gear = car->_gear, next = gear;
	if (!h->manual) {
		if (!me[i].reverse) {
			if (brake > gas && car->_speed_x < 1 && s->currentTime > 0.5) { me[i].reverse = 1; next = -1; }
		} else if (gas > brake && car->_speed_x > -1) { me[i].reverse = 0; next = 1; }
		else next = -1;
	} else me[i].reverse = 0;
	if (me[i].reverse) { float t = gas; gas = brake; brake = t; }
	if (!h->no_abs) brake = anti_lock(car, brake);
	if (!h->no_tcs) gas = traction(car, me[i].drive, gas);
	if (p->limiter && track->pits.speedLimit > 0) {
		float dv = track->pits.speedLimit - car->_speed_x;
		if (dv > 0) gas = MIN(gas, dv / 6); else { brake = MAX(brake, -dv / 5); gas = 0; }
	}
	car->_accelCmd = gas;
	car->_brakeCmd = brake;
	if (h->manual) {
		if (p->shift_up) next++;
		if (p->shift_down && next > -1) next--;
	} else if (!me[i].reverse) {
		int g = gear + car->_gearOffset;
		float omega = car->_enginerpmRedLine * car->_wheelRadius(2) * 0.95f;
		if (car->_gearRatio[g] != 0 && car->pub.speed > omega / car->_gearRatio[g]) next++;
		else if (next > 1 && car->pub.speed < omega / car->_gearRatio[g - 1] - 4) next--;
		if (next <= 0) next = 1;
	}
	p->shift_up = p->shift_down = 0;
	car->_gearCmd = next;
	car->_clutchCmd = auto_clutch(i, gear, next, car);
}

static int pit(int index, tCarElt *car, tSituation *s)
{
	const int i = index - 1;
	me[i].stops++;
	float room = car->_tank - car->_fuel, need = 0.00065f * (track->length * car->_remainingLaps + car->_trkPos.seg->lgfromstart) - car->_fuel;
	car->_pitFuel = MAX(MIN(room, need), 0.0f);
	car->_pitRepair = car->_dammage;
	car->_pitStopType = RM_PIT_REPAIR;
	me[i].pit_lap = car->_laps;
	return ROB_PIT_IM;
}

void human_robot(int player, tRobotItf *itf)
{
	itf->rbNewTrack = new_track;
	itf->rbNewRace = new_race;
	itf->rbDrive = drive;
	itf->rbPitCmd = pit;
	itf->index = player;
}
