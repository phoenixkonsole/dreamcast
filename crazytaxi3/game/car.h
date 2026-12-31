/* How the taxi drives, in steps of 1/60 s, fitted to the state of the taxi in the running demo. (c) 2026 Pascal Papara, GPL v3
   Units a step: 8.47 are 183 km/h on the display. No KallistiOS in here, so that tests can build it on any computer. */
#pragma once
typedef struct { float v, turn, slide, on, stood; float dash, drift, kick, spare, rub; int side, air, donut; } Car;    /* on: how far the engine has come, slide: way beside where it looks, spare: speed that a hit took and the engine gives back, rub: steps since it slid along a wall */
typedef struct { float steer, gas, brake; int back; } Pedals;
void  car_dash(Car *c);
void  car_shift(Car *c);
void  car_drift(Car *c, float side);
float car_step(Car *c, const Pedals *in, float h);      /* h: how much of a step, up to 1; gives how far it turns */
#define HOP_UP 2.63f                                    /* 30 units high, 46 steps long */
#define GRAVITY .1146f
#define DASH_WINDOW (6 / 60.f)                          /* gear and gas at once: 1 step apart did it in the demo, 7 did not */
