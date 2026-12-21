#pragma once
#include "dc_visibility.h"
#include <cmath>
#ifdef __sh__
#include <dc/matrix.h>
#endif

namespace dc {
struct Camera {
    float c,s,cp,sp;
    Camera(float yaw,float pitch) : c(cosf(yaw)),s(sinf(yaw)),cp(cosf(pitch)),sp(sinf(pitch)) {}

    // KOS matrices are column-major. Keep translation separate for lighting.
    void load() const {
#ifdef __sh__
        matrix_t m={{s,-c*sp,c*cp,0},{-c,-s*sp,s*cp,0},
                    {0,cp,sp,0},{0,0,0,1}};
        mat_load(&m);
#endif
    }
    visibility::Point rotate(float x,float y,float z,bool reference=false) const {
#ifdef __sh__
        if (!reference) {
            visibility::Point out;
            mat_trans_single3_nodiv_nomod(x,y,z,out.x,out.y,out.z);
            return out;
        }
#else
        (void)reference;
#endif
        float depth=x*c+y*s;
        return {x*s-y*c,z*cp-depth*sp,depth*cp+z*sp};
    }
};
}
