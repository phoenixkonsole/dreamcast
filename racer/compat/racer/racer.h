// Stands in for the header of the same name in Racer 0.5: the port draws, plays
// and reads its data in its own way, so only what the car physics touches is here.
#pragma once

#define RR_GFX_OGL
#define RR_ODE
#define dSINGLE

#define RR_RAD_DEG_FACTOR 57.29578f
#define RR_RAD2DEG        57.29578f
#ifndef PI
#define PI 3.14159265358979f
#endif
#define RR_EPSILON_VELOCITY 0.001f

#include <GL/gl.h>
#include <GL/glu.h>
#include <qlib/info.h>
#include <qlib/archive.h>
#include <d3/d3.h>
#include <racer/types.h>
#include <racer/rigid.h>
#include <racer/ai.h>
#include <racer/model.h>
#include <racer/timeline.h>
#include <racer/track.h>
#include <racer/manager.h>
#include <racer/car.h>
#include <racer/body.h>
#include <racer/steer.h>
#include <racer/susp.h>
#include <racer/engine.h>
#include <racer/env.h>
#include <racer/ai.h>

cstring RFindFile(cstring fname,cstring dir,cstring fallbackDir=0);
void RGfxVector(DVector3 *v,float scale,float r,float g,float b);
