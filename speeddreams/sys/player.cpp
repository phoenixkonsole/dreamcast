/* The player as a driver. Brake and traction help, clutch, gear change and reverse are those of the human driver of Speed Dreams
   (rthumandriver.cpp, (c) 2000-2021 Eric Espie, Joe Thompson and others, GPL v2 or later); the pad part is new.
   (c) 2026 Pascal Papara, GPL v3 */
#include <cstring>
#include <cmath>
#include "race.h"
#include "player.h"

static struct Player {
    tTrack *track;
    float shift[MAX_GEARS], clutch, maxclutch, steer, pgas, pbrake;
    int train;
    bool autogear, helps, reverse, up, down;
} pl[4];
enum { RWD, FWD, AWD };

static void new_track(int n, tTrack *track, void *car, void **own, tSituation *s) {
    pl[n].track = track;
    /* enough fuel for the race, as the original counts it, and 6 l: below 5 the display warns */
    *own = GfParmReadBuf((char *)"<?xml version=\"1.0\"?><params name=\"player\" type=\"template\"></params>");
    float lap = track->length * .0008f * GfParmGetNum(car, SECT_ENGINE, PRM_FUELCONS, NULL, 1);
    GfParmSetNum(*own, SECT_CAR, PRM_FUEL, NULL, MIN(lap * (s->_totLaps + 1) + 6, GfParmGetNum(car, SECT_CAR, PRM_TANK, NULL, 100)));
}

static void new_race(int n, tCarElt *car, tSituation *) {
    Player &p = pl[n];
    for (int i = 0; i < MAX_GEARS; i++) {
        p.shift[i] = 10000;
        if (car->_gearRatio[i]) p.shift[i] = car->_enginerpmRedLine * car->_wheelRadius(2) * .85f / car->_gearRatio[i];
    }
    p.clutch = p.steer = p.pgas = p.pbrake = 0;
    p.reverse = p.up = p.down = false;
    p.maxclutch = GfParmGetNum(car->_carHandle, SECT_GEARBOX, PRM_SHIFTTIME, NULL, .2f) * (p.helps ? 2 : 1.2f);
    const char *t = GfParmGetStr(car->_carHandle, SECT_DRIVETRAIN, PRM_TYPE, VAL_TRANS_RWD);
    p.train = !strcmp(t, VAL_TRANS_FWD) ? FWD : !strcmp(t, VAL_TRANS_4WD) ? AWD : RWD;
}

static void helps(Player &p, tCarElt *car) {
    if (fabsf(car->_speed_x) > 10 && car->_brakeCmd > 0) {
        float b1 = car->_brakeCmd, b3 = car->_brakeCmd, slip = 0, a = atan2f(car->_speed_Y, car->_speed_X) - car->_yaw;
        FLOAT_NORM_PI_PI(a);
        if (car->_speed_x > 5 && fabsf(a) > .2f) b1 = MIN(b1, .1f + .7f * cosf(a));
        for (int i = 0; i < 4; i++) slip = MAX(slip, car->_speed_x - car->_wheelSpinVel(i) * car->_wheelRadius(i));
        if (slip > 1) b3 = MAX(MIN(.35f, car->_brakeCmd), car->_brakeCmd - MIN(car->_brakeCmd * .8f, (slip - 1) / 9));
        car->_brakeCmd = MIN(b1, b3);
    }
    float v = 0, gas = car->_accelCmd;
    float f = (car->_wheelSpinVel(FRNT_RGT) + car->_wheelSpinVel(FRNT_LFT)) * car->_wheelRadius(FRNT_LFT);
    float r = (car->_wheelSpinVel(REAR_RGT) + car->_wheelSpinVel(REAR_LFT)) * car->_wheelRadius(REAR_LFT);
    if (p.train == AWD) v = (f + r) / 4;
    else if (p.train == FWD) v = f / 2;
    else if (car->_wheelSeg(REAR_RGT) && car->_wheelSeg(REAR_LFT)) {
        float mu = MIN(car->_wheelSeg(REAR_RGT)->surface->kFriction, car->_wheelSeg(REAR_LFT)->surface->kFriction) - .2f;
        if (mu < 1) mu *= MAX(.6f, mu);
        bool wrong = fabsf(car->_yaw_rate) > fabsf(car->_steerCmd * MAX(4.f, car->_speed_x / 12) * mu) || (car->_yaw_rate < 0 && car->_steerCmd > 0) ||
                     (car->_yaw_rate > 0 && car->_steerCmd < 0);
        float sf = (wrong ? 8 : 15) * mu, sl = MAX(4.f, 80 - fabsf(car->_speed_x)) / sf;
        v = (r - 20 * mu * car->_wheelRadius(REAR_LFT) + (wrong ? fabsf(car->_yaw_rate - car->_steerCmd) * fabsf(car->_yaw_rate) * (8 / mu) : 0) +
             MAX(0.f, -car->_wheelSlipAccel(REAR_RGT) - mu) + MAX(0.f, -car->_wheelSlipAccel(REAR_LFT) - mu) +
             fabsf(car->_wheelSlipSide(REAR_RGT) * sl) + fabsf(car->_wheelSlipSide(REAR_LFT) * sl)) / 2;
    }
    float slip = v - fabsf(car->_speed_x);
    if (slip > 2.5f) car->_accelCmd = MIN(gas, gas - MIN(gas - .2f, (slip - 2.5f) / 20));
}

static void drive(int n, tCarElt *car, tSituation *s) {
    Player &p = pl[n];
    const RacePad &in = race_pad[n];
    float dt = (float)s->deltaTime;
    memset(&car->ctrl, 0, offsetof(tCarCtrl, msg));
    /* the stick asks for an angle that gets smaller with the speed; the wheel follows it with the speed of two arms */
    float want = in.steer / (1 + .018f * fabsf(car->_speed_x)), step = dt * (fabsf(want) < fabsf(p.steer) ? 5.f : 2.8f);
    p.steer += MAX(-step, MIN(step, want - p.steer));
    car->_steerCmd = p.steer;
    float gas = in.gas, brake = in.brake;
    if (s->currentTime > 1) { gas = MIN(gas, p.pgas + .2f); brake = MIN(brake, p.pbrake + .2f); }
    p.pbrake = brake;
    if (p.clutch > 0) {
        p.clutch -= dt;
        if (car->_gear > 1 && car->_speed_xy > 10) {
            float rpm = 1.1f * car->_speed_xy * car->_gearRatio[car->_gear + car->_gearOffset] / car->_wheelRadius(2);
            gas = MAX(0.f, MIN(1.f, gas + (rpm - car->_enginerpm) * 4 / car->_enginerpmRedLine));
        }
    }
    p.pgas = gas;
    car->_accelCmd = p.reverse ? brake : gas;
    car->_brakeCmd = p.reverse ? gas : brake;
    car->_ebrakeCmd = in.handbrake;
    if (p.helps) helps(p, car);

    int gear = car->_gear + car->_gearOffset, cmd = car->_gear;
    bool up = in.up && !p.up, down = in.down && !p.down;
    p.up = in.up;
    p.down = in.down;
    if (!p.reverse) {
        if (p.autogear) {
            if (car->_speed_x > p.shift[gear]) cmd++;
            else if (cmd > 1 && car->_speed_x < p.shift[gear - 1] - 4) cmd--;
        } else cmd += up - (down && cmd > 1);
        if (cmd < 1) cmd = 1;
        if (cmd > car->_gearNb - 1 - car->_gearOffset) cmd = car->_gearNb - 1 - car->_gearOffset;
        if (in.brake > in.gas && car->_speed_xy < 1 && s->currentTime > 0) { p.reverse = true; cmd = -1; }
    } else if (in.gas > in.brake && car->_speed_x > -1) { p.reverse = false; cmd = 1; }
    else cmd = -1;
    if (cmd && cmd < car->_gearNb) {
        if (cmd != car->_gear) p.clutch = p.maxclutch;
        if (car->_gear == 1 && car->_speed_xy < 10 && p.clutch > 0) p.clutch = p.maxclutch / 2;
        car->_clutchCmd = MAX(0.f, p.clutch / p.maxclutch);
    }
    if (in.handbrake) car->_clutchCmd = 1;
    car->_gearCmd = cmd;
    car->_lightCmd = 0;
}

static int pit(int, tCarElt *, tSituation *) { return ROB_PIT_IM; }
static void end(int) {}

void player_robot(int n, tRobotItf *itf, bool autogear, bool helps) {
    pl[n].autogear = autogear;
    pl[n].helps = helps;
    itf->rbNewTrack = new_track;
    itf->rbNewRace = new_race;
    itf->rbDrive = drive;
    itf->rbPitCmd = pit;
    itf->rbShutdown = end;
    itf->index = n;
}
