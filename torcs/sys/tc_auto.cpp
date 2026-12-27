/* A simple driver at a controller, for tests and for players who only watch. (c) 2026 Pascal Papara, GPL v2 or later like TORCS */
#include <math.h>
#include <string.h>
#include <tgf.h>
#include <robottools.h>
#include "tc_race.h"
void tc_auto(int k) {
    tCarElt *c = tc_human_car(k); if (!c) return;
    TcPad *p = &tc_pads[k];
    tTrackSeg *seg = c->_trkPos.seg;
    float a = RtTrackSideTgAngleL(&c->_trkPos) - c->_yaw; NORM_PI_PI(a);
    p->steer = fmaxf(-1, fminf(1, (a - c->_trkPos.toMiddle / seg->width) * 1.5f));
    float r = 1000, d = -c->_trkPos.toStart * (seg->type == TR_STR ? 1 : seg->radius);
    for (tTrackSeg *s = seg; d < 130; s = s->next) { if (s->type != TR_STR && s->radius + d * 1.6f < r) r = s->radius + fmaxf(d, 0) * 1.6f; d += s->length; }
    float v = sqrtf(r * 11);
    p->gas = c->_speed_x < v ? 1 : 0; p->brake = c->_speed_x > v + 3 ? .7f : 0;
    /* stands against something: back, and turn away from it */
    static double moved[TC_MAXHUMAN];
    const double t = ReInfo->s->currentTime;
    if (t < 1 || t < moved[k] - 9 || c->_speed_x > 2) moved[k] = t;
    if (t > moved[k] + 1.5) { p->gas = 0; p->brake = 1; p->steer = -p->steer; if (t > moved[k] + 3.5) moved[k] = t; }
}
