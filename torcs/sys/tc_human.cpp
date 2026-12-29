/* The players: drivers/human of TORCS 1.3.7 with controllers instead of keyboard and joystick.
   Copyright (C) 2000 Eric Espie, 2005-2013 Bernhard Wymann; changes (c) 2026 Pascal Papara. GPL v2 or later.
   ABS, traction control, clutch and gears are the code of the original. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <tgf.h>
#include <track.h>
#include <car.h>
#include <raceman.h>
#include <robottools.h>
#include <robot.h>
#include "tc_race.h"

enum { DRWD, DFWD, D4WD };
static struct Ctx {
    int stops, lastStopLap, reverse, manual, drivetrain, up, down;
    tdble clutchtime, accel, brake, steer;
} ctx[TC_MAXHUMAN];
static tTrack *curTrack;

static void initTrack(int index, tTrack *track, void *carHandle, void **carParmHandle, tSituation *s) {
    char buf[32];
    (void)carHandle;
    curTrack = track;
    snprintf(buf, sizeof buf, "human%d.xml", index);
    *carParmHandle = GfParmReadFile(buf, GFPARM_RMODE_CREAT);
    /* enough for the race, as the original reckons without stops */
    tdble fuel = 0.0008f * track->length * (s->_totLaps + 1) + 20.0f;
    GfParmSetNum(*carParmHandle, SECT_CAR, PRM_FUEL, (char *)NULL, fuel);
}

static void newrace(int index, tCarElt *car, tSituation *) {
    Ctx *c = &ctx[index - 1];
    memset(c, 0, sizeof *c);
    c->lastStopLap = -1;
    const char *t = GfParmGetStr(car->_carHandle, SECT_DRIVETRAIN, PRM_TYPE, VAL_TRANS_RWD);
    c->drivetrain = !strcmp(t, VAL_TRANS_FWD) ? DFWD : !strcmp(t, VAL_TRANS_4WD) ? D4WD : DRWD;
}

static tdble autoClutch(Ctx *c, int gear, int newgear, tCarElt *car) {
    if (newgear != 0 && newgear < car->_gearNb) {
        if (newgear != gear) c->clutchtime = 0.332f - ((tdble)newgear / 65.0f);
        if (c->clutchtime > 0.0f) c->clutchtime -= RCM_MAX_DT_ROBOTS;
        return 2.0f * c->clutchtime;
    }
    return 0.0f;
}

static void abs_(Ctx *, tCarElt *car, tdble skidAng) {
    if (fabsf(car->_speed_x) <= 10.0f) return;
    if (car->_speed_x > 5 && fabsf(skidAng) > 0.2f) car->_brakeCmd = MIN(car->_brakeCmd, 0.10f + 0.70f * cosf(skidAng));
    if (fabsf(car->_steerCmd) > 0.1f) {
        tdble decel = ((fabsf(car->_steerCmd) - 0.1f) * (1.0f + fabsf(car->_steerCmd)) * 0.6f);
        car->_brakeCmd = MIN(car->_brakeCmd, MAX(0.35f, 1.0f - decel));
    }
    const tdble abs_slip = 2.5f, abs_range = 5.0f;
    tdble slip = 0;
    for (int i = 0; i < 4; i++) slip += car->_wheelSpinVel(i) * car->_wheelRadius(i);
    slip = car->_speed_x - slip / 4.0f;
    if (slip > abs_slip) car->_brakeCmd = car->_brakeCmd - MIN(car->_brakeCmd * 0.8f, (slip - abs_slip) / abs_range);
}

static void asr_(Ctx *c, tCarElt *car, tdble skidAng) {
    tdble angle = RtTrackSideTgAngleL(&(car->_trkPos)) - car->_yaw, maxaccel = 0;
    NORM_PI_PI(angle);
    if (car->_trkPos.seg->type == TR_STR) maxaccel = MIN(car->_accelCmd, 0.2f);
    else if (car->_trkPos.seg->type == TR_LFT && angle < 0.0f) maxaccel = MIN(car->_accelCmd, MIN(0.6f, -angle));
    else if (car->_trkPos.seg->type == TR_RGT && angle > 0.0f) maxaccel = MIN(car->_accelCmd, MIN(0.6f, angle));
    tdble origaccel = car->_accelCmd;
    if (car->_speed_x > 5 && fabsf(skidAng) > 0.2f) {
        car->_accelCmd = MIN(car->_accelCmd, 0.15f + 0.70f * cosf(skidAng));
        car->_accelCmd = MAX(car->_accelCmd, maxaccel);
    }
    if (fabsf(car->_steerCmd) > 0.1f) {
        tdble decel = ((fabsf(car->_steerCmd) - 0.1f) * (1.0f + fabsf(car->_steerCmd)) * 0.8f);
        car->_accelCmd = MIN(car->_accelCmd, MAX(0.35f, 1.0f - decel));
    }
    tdble front = (car->_wheelSpinVel(FRNT_RGT) + car->_wheelSpinVel(FRNT_LFT)) * car->_wheelRadius(FRNT_LFT) / 2.0f,
          rear = (car->_wheelSpinVel(REAR_RGT) + car->_wheelSpinVel(REAR_LFT)) * car->_wheelRadius(REAR_LFT) / 2.0f;
    tdble drivespeed = c->drivetrain == D4WD ? (front + rear) / 2 : c->drivetrain == DFWD ? front : rear;
    tdble slip = drivespeed - fabsf(car->_speed_x);
    if (slip > 2.0f) car->_accelCmd = MIN(car->_accelCmd, origaccel - MIN(origaccel - 0.1f, ((slip - 2.0f) / 10.0f)));
}

static void drive(int index, tCarElt *car, tSituation *s) {
    const int idx = index - 1;
    Ctx *c = &ctx[idx];
    TcPad *p = &tc_pads[idx];
    memset(&(car->ctrl), 0, sizeof(tCarCtrl));
    if (car->_laps != c->lastStopLap) car->_raceCmd = RM_CMD_PIT_ASKED;

    /* less lock the faster it goes, and not from one side to the other in one step */
    tdble want = p->steer / (1.0f + 0.022f * car->pub.speed), most = 3.2f * s->deltaTime;
    if (fabsf(want) < fabsf(c->steer)) most *= 1.8f;
    c->steer += want - c->steer > most ? most : want - c->steer < -most ? -most : want - c->steer;
    car->_steerCmd = c->steer;
    /* gradual, as the original does for buttons */
    const tdble inc = 0.2f;
    c->accel = p->gas > c->accel + inc ? c->accel + inc : p->gas;
    c->brake = p->brake > c->brake + inc ? c->brake + inc : p->brake;
    car->_accelCmd = c->accel;
    car->_brakeCmd = c->brake;
    if (c->reverse) { tdble b = car->_brakeCmd; car->_brakeCmd = car->_accelCmd; car->_accelCmd = b; }

    tdble skidAng = atan2f(car->_speed_Y, car->_speed_X) - car->_yaw;
    NORM_PI_PI(skidAng);
    if (!tc_setup.noaids[idx]) { abs_(c, car, skidAng); asr_(c, car, skidAng); }
    if (p->limit && curTrack->pits.speedLimit != 0) {
        tdble dv = curTrack->pits.speedLimit - car->_speed_x;
        if (dv > 0) car->_accelCmd = MIN(car->_accelCmd, fabsf(dv / 6.0f));
        else { car->_brakeCmd = MAX(car->_brakeCmd, fabsf(dv / 5.0f)); car->_accelCmd = 0; }
    }

    int gear = car->_gear + car->_gearOffset;
    car->_gearCmd = car->_gear;
    if (tc_setup.manual[idx]) {
        if (p->up && car->_gear < car->_gearNb - 1 - car->_gearOffset) car->_gearCmd++;
        if (p->down && car->_gear > -1) car->_gearCmd--;
    } else {
        if (!c->reverse) {
            tdble omega = car->_enginerpmRedLine * car->_wheelRadius(2) * 0.95f, shift = 10000.0f;
            if (car->_gearRatio[gear] != 0) shift = omega / car->_gearRatio[gear];
            if (car->pub.speed > shift) car->_gearCmd++;
            else if (car->_gearCmd > 1 && car->pub.speed < (omega / car->_gearRatio[gear - 1] - 4.0f)) car->_gearCmd--;
            if (car->_gearCmd <= 0) car->_gearCmd++;
            if (car->_brakeCmd > car->_accelCmd && car->_speed_x < 1.0f && s->currentTime > 0) { c->reverse = 1; car->_gearCmd = -1; }
        } else if (car->_brakeCmd > car->_accelCmd && car->_speed_x > -1.0f && car->_speed_x < 1.0f) { c->reverse = 0; car->_gearCmd = 1; }
        else car->_gearCmd = -1;
    }
    p->up = p->down = 0;
    car->_clutchCmd = autoClutch(c, car->_gear, car->_gearCmd, car);
}

static int pitcmd(int index, tCarElt *car, tSituation *) {
    Ctx *c = &ctx[index - 1];
    c->stops++;
    tdble room = car->_tank - car->_fuel, need = 0.00065f * (curTrack->length * car->_remainingLaps + car->_trkPos.seg->lgfromstart) - car->_fuel;
    car->_pitFuel = MAX(MIN(room, need), 0);
    car->_pitRepair = (int)car->_dammage;
    c->lastStopLap = car->_laps;
    return ROB_PIT_IM;
}

static void shutdown(int) {}

static int init(int index, void *pt) {
    tRobotItf *itf = (tRobotItf *)pt;
    itf->rbNewTrack = initTrack;
    itf->rbNewRace = newrace;
    itf->rbDrive = drive;
    itf->rbShutdown = shutdown;
    itf->rbPitCmd = pitcmd;
    itf->index = index;
    return 0;
}

extern "C" int human(tModInfo *m) {
    memset(m, 0, 10 * sizeof(tModInfo));
    for (int i = 0; i < TC_MAXHUMAN; i++, m++) {
        m->name = strdup(tc_setup.name[i]);
        m->desc = strdup("");
        m->fctInit = init;
        m->gfId = ROB_IDENT;
        m->index = i + 1;
    }
    return 0;
}
