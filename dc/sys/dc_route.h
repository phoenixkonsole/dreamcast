#pragma once
#include <cmath>
#include <initializer_list>

// Collision hulls for the two synthetic calibration scenes only.
// Bounds include a 12-unit clearance around the camera.
namespace route {
inline bool clear(bool bay, float x, float y) {
    if (x < -116 || x > (bay ? 496 : 620)) return false;
    if (!bay) {
        if (fabsf(y) > 176) return false;
        for (int rib=64; rib<640; rib+=128)
            if (x>rib-12 && x<rib+32 && fabsf(y)>144) return false;
        return true;
    }
    if (fabsf(y)>308) return false;
    for (int column : {104,168,296,360})
        for (int row : {-248,-180,116,184})
            if (x>column-12 && x<column+74 && y>row-12 && y<row+74)
                return false;
    return true;
}

inline void move(bool bay, float &x, float &y, float dx, float dy) {
    // Separate axes allow sliding. Subdivide long steps to prevent tunnelling.
    int steps = 1 + int((fabsf(dx)+fabsf(dy))/6);
    dx /= steps;
    dy /= steps;
    while (steps--) {
        if (clear(bay,x+dx,y)) x+=dx;
        if (clear(bay,x,y+dy)) y+=dy;
    }
}

enum Action { Stay, EnterBay, EnterHall, Collect, Finish };
inline Action action(bool bay, bool cargo, float x, float y, bool use) {
    if (fabsf(y)>64) return Stay;
    if (bay) {
        if (x<=-85) return EnterHall;
        if (!cargo && x>=185 && x<=305 && use) return Collect;
    } else {
        if (x>=595) return EnterBay;
        if (cargo && x<=28) return Finish;
    }
    return Stay;
}
}
