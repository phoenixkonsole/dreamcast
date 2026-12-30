/* Gestures: where arms and legs point while somebody strikes, gives, waves or falls. They lie over the movements of the figure,
   so every figure can do them whose limbs convert/scene.py has found. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <string.h>
#include <strings.h>
#include "act.h"
#define PI 3.14159265f
enum { UL, FL, TL, CL, UR, FR, TR, CR };                /* upper arm, forearm, thigh, calf; left and right. Directions: left, forward, up */
static float ramp(float a, float b, float x) { x = (x - a) / (b - a); x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
static void to(Pose *p, int limb, float x, float y, float z, float k) {        /* k: how far from the posture so far to this one */
    if (k <= 0) return; float *t = p->to[limb], *w = &p->pull[limb], n = *w + (1 - *w) * k; t[0] = (t[0] * *w * (1 - k) + x * k); t[1] = (t[1] * *w * (1 - k) + y * k); t[2] = (t[2] * *w * (1 - k) + z * k); *w = n;
    float l = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]); if (l > 1e-3f) for (int i = 0; i < 3; i++) t[i] /= l;
}
static void arms(Pose *p, const float (*v)[3], float k) { static const int limb[4] = { UL, FL, UR, FR }; for (int i = 0; i < 4; i++) to(p, limb[i], v[i][0], v[i][1], v[i][2], k); }
void act_pose(Pose *p, const char *act, float t, float ready, float clock, int number) {
    static const float guard[4][3] = { { .25f, .55f, -.80f }, { -.25f, .72f, .65f }, { -.22f, .35f, -.90f }, { .22f, .60f, .76f } }, shut[4][3] = { { .10f, .78f, -.45f }, { -.40f, .30f, .86f }, { -.10f, .78f, -.45f }, { .40f, .34f, .84f } }, up[4][3] = { { .20f, .55f, .80f }, { -.05f, .45f, .90f }, { -.20f, .55f, .80f }, { .05f, .45f, .90f } }, hold[4][3] = { { .10f, .90f, -.10f }, { -.15f, .95f, .10f }, { -.10f, .90f, -.10f }, { .15f, .95f, .10f } };
    memset(p, 0, sizeof *p); t = t < 0 ? 0 : t > 1 ? 1 : t; float hit = ramp(.12f, .45f, t) * (1 - ramp(.58f, 1, t)), calm = ramp(0, .25f, t) * (1 - ramp(.75f, 1, t));
#define IS(n) !strcasecmp(act, n)
    if (IS("Down")) { p->fall = ramp(0, 1, t) * 1.48f; return; }
    if (ready > 0) { arms(p, guard, ready); to(p, TL, .10f, .28f, -.95f, ready); to(p, CL, .05f, -.12f, -1, ready); to(p, TR, -.16f, -.12f, -.97f, ready); to(p, CR, -.05f, -.32f, -.95f, ready); p->lean = .10f * ready; }
    if (IS("Punch")) { int l = number & 1; to(p, l ? UL : UR, l ? -.05f : .05f, 1, .02f, hit); to(p, l ? FL : FR, l ? -.12f : .12f, 1, .06f, hit); p->spin = (l ? -.30f : .30f) * hit; p->lean += .12f * hit; }
    else if (IS("Kick") || IS("Whirl")) { int w = IS("Whirl"); float lift = ramp(.05f, .35f, t) * (1 - ramp(.62f, 1, t)); to(p, TR, -.05f, .95f, w ? .22f : .06f, lift); to(p, CR, 0, .95f - .9f * (1 - hit), w ? .30f : .16f - (1 - hit), lift); to(p, UL, .75f, .2f, -.5f, lift * .7f); p->lean -= (w ? .42f : .30f) * lift; if (w) p->spin = -2 * PI * ramp(0, .8f, t); }
    else if (IS("Throw")) { float grab = ramp(0, .3f, t) * (1 - ramp(.8f, 1, t)), swing = ramp(.35f, .7f, t); arms(p, hold, grab); p->spin = 1.1f * swing * (1 - ramp(.75f, 1, t)); p->lean += .5f * swing * (1 - ramp(.75f, 1, t)); }
    else if (IS("Hit")) { p->lean -= .42f * (1 - ramp(.2f, 1, t)); p->nod = -.35f * (1 - ramp(.2f, 1, t)); }
    else if (IS("Block")) { arms(p, shut, 1); p->lean += .10f; }
    else if (IS("Give")) { to(p, UR, .02f, .70f, -.70f, calm); to(p, FR, .10f, .97f, .12f, calm); p->nod = .12f * calm; }
    else if (IS("Take")) { float back = ramp(.45f, .75f, t); to(p, UR, .02f, .70f - .4f * back, -.70f - .2f * back, calm); to(p, FR, .10f + .5f * back, .97f - .4f * back, .10f + .3f * back, calm); }
    else if (IS("Wave")) { to(p, UR, -.80f, .25f, .30f, calm); to(p, FR, -.10f + .38f * sinf(clock * 11), .15f, .95f, calm); }
    else if (IS("Reach")) arms(p, up, hit);
    else if (IS("Search")) { p->lean = .48f * t; p->nod = .22f * t; to(p, UR, .05f, .72f, -.70f, t); to(p, FR, .15f, .90f, -.35f + .12f * sinf(clock * 3), t); }
    else if (IS("Speak")) { float a = .5f + .5f * sinf(clock * 2.1f + number), k = t * (.45f + .4f * a); to(p, UR, -.18f, .22f, -.95f, k); to(p, FR, -.05f + .2f * sinf(clock * 1.7f), .90f, .10f + .35f * a, k); p->nod = .05f * sinf(clock * 3.3f); }
}
