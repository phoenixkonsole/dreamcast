/* How the taxi drives; every number is measured in the running demo with fixed rows of keys, see README.md. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include "car.h"
typedef struct { float x, y; } Knot;
/* what a step adds to the speed, over the speed */
static const Knot usual[] = { {0, .0460f}, {1.25f, .0400f}, {2.25f, .0370f}, {3.3f, .0335f}, {3.75f, .0225f}, {4.25f, .0205f}, {4.75f, .0142f}, {6.25f, .0142f}, {6.75f, .0095f}, {7.75f, .0065f}, {8.47f, 0}, {9.5f, -.0200f} };
static const Knot dashed[] = { {0, .2f}, {3.3f, .2f}, {4.5f, .12f}, {5.5f, .085f}, {6.5f, .073f}, {8, .065f}, {8.7f, .01f}, {9.2f, -.01f} };
static const Knot backward[] = { {0, .022f}, {.9f, .024f}, {1.4f, .031f}, {2.4f, .034f}, {2.7f, .008f}, {2.78f, 0}, {4, -.03f} };
static const Knot braked[] = { {0, .0565f}, {1.75f, .0540f}, {3, .0580f}, {4.25f, .0630f}, {5.25f, .0720f}, {5.75f, .0830f}, {7, .0880f} };
/* how far a step turns with the wheel full to one side */
static const Knot turned[] = { {0, 0}, {.4f, .012f}, {1, .021f}, {2, .0265f}, {3, .027f}, {4, .0265f}, {5, .0245f}, {5.5f, .023f}, {6, .0215f}, {7, .02f}, {8, .0205f}, {8.7f, .025f} };
#define AT(knots, x) at(knots, sizeof knots / sizeof *knots, x)
static float at(const Knot *k, int n, float x) {
    if (x <= k->x) return k->y;
    for (; n > 1; n--, k++) if (x < k[1].x) return k->y + (k[1].y - k->y) * (x - k->x) / (k[1].x - k->x);
    return k->y;
}

void car_dash(Car *c) { if (!c->air) { c->dash = 84; c->donut = 0; if (c->on < .1f) c->on = .1f; } }
void car_drift(Car *c, float side) { if (!c->air) { c->drift = 36; c->side = side > 0 ? 1 : -1; } }

/* from R to D while the gas is down */
void car_shift(Car *c) { if (!c->air && c->v > 2) c->kick = 45; }

static float toward(float v, float to, float by) { return v < to ? fminf(to, v + by) : fmaxf(to, v - by); }

float car_step(Car *c, const Pedals *in, float h) {
    float fast = fabsf(c->v), gas = in->gas, t;
    if (gas > .05f) c->on = fminf(1, c->on + h * (fast < .6f && c->dash <= 0 ? .031f : .08f)); else c->on = 0;
    if (c->dash > 0) { c->dash -= h; if (gas < .2f || in->back || in->brake > .2f) c->dash = 0; }
    if (c->drift > 0) { c->drift -= h; if (fast < 1 || in->steer * c->side < -.3f) c->drift = 0; }
    if (c->kick > 0) { c->kick -= h; if (gas < .5f || in->back || in->brake > .2f) c->kick = 0; }
    /* full gas and full wheel from standing: the tyres never hold and it turns on the spot, until one lets the wheel go */
    if (gas > .8f && fast < .06f && fabsf(in->steer) > .8f && !in->back) c->donut = in->steer > 0 ? 1 : -1;
    if (gas < .5f || in->steer * c->donut < .5f || in->brake > .3f) c->donut = 0;
    if (!c->air) {
        float push = c->on * sqrtf(c->on);
        if (c->rub > 0) { c->rub -= h; if (fast < 5) push *= .2f; }          /* along a wall and shortly after it hardly gets faster */
        if (in->back) c->v -= h * (c->v > 0 ? .15f * gas : gas * push * AT(backward, fast));
        else if (c->donut) c->v = toward(c->v, .28f, h * .02f);
        else if (c->v < 0) c->v = toward(c->v, 0, h * gas * .06f);
        else if (c->dash > 0) c->v += h * push * AT(dashed, fast);
        else if (gas > .05f) c->v += h * push * (gas * (fmaxf(AT(usual, fast), c->kick > 0 && fast < 9 ? .022f : -1) - fabsf(c->turn) * .005f) - (1 - gas) * .009f);
        if (gas < .2f || in->brake > .2f || in->back) c->spare = 0;
        else if (c->spare > 0) { float back = c->spare * fminf(1, .13f * h); c->v += back; c->spare -= back; }
        if (gas <= .05f) c->v = toward(c->v, 0, h * (.0062f + .00035f * fast));      /* the same uphill and downhill, as everything here */
        if (in->brake > .05f) c->v = toward(c->v, 0, h * in->brake * AT(braked, fast));
    }
    c->turn += (in->steer - c->turn) * fminf(1, h * .19f);
    if (c->air) return 0;                               /* in the air it keeps looking where it looked */
    t = AT(turned, fast) * c->turn;
    if (c->v < 0) t = -t * .9f;
    if (c->donut) t = .0262f * c->turn;
    if (in->brake > .3f) t *= .6f;
    if (c->drift > 0) t *= 1.38f;
    /* the way follows the look; a drift at high speed and a turn on the spot let it hang behind */
    float hang = c->donut ? 17 : c->drift > 0 ? 2 + fast * .55f : 1.1f;
    c->slide += h * t;
    c->slide *= 1 - fminf(1, h / (hang + 1));
    return h * t;
}
