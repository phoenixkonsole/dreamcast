/* reads lines "steer gas brake back what" (what: 1 dash, 2 drift, 4 gear to D), one a step, writes speed and turn of every step */
#include <stdio.h>
#include "../game/car.h"
int main(void) {
    Car c = {0}; Pedals p; int what; float yaw = 0;
    while (scanf("%f %f %f %d %d", &p.steer, &p.gas, &p.brake, &p.back, &what) == 5) {
        if (what & 1) car_dash(&c);
        if (what & 2) car_drift(&c, p.steer);
        if (what & 4) car_shift(&c);
        yaw -= car_step(&c, &p, 1); printf("%f %f %f\n", c.v, yaw, c.slide);
    }
    return 0;
}
