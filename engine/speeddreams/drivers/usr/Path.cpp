/***************************************************************************

    file        : Path.cpp
    created     : 9 Apr 2006
    copyright   : (C) 2006 Tim Foden, 2017 W.D. Beelitz, 2019 D.Schellhammer

 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "Path.h"
#include "Utils.h"

#include <iostream>
#include <portability.h>

Path::Path(MyTrack* track, const std::string& datadir, const double clothfactor, const double vmaxk, const double vmaxkfactor, const PathType pathtype) :
    mTrack(track),
    mPathType(pathtype),
    mClothFactor(clothfactor),
    mVMaxK(vmaxk),
    mVMaxKFactor(vmaxkfactor),
    mNSEG(track->nrOfSegs())
{
    // File with path margins
    std::string marginsfile = datadir + track->name() + "_margins.dat";
    mMargins.read(marginsfile);

    // Dreamcast: most drivers have the same setup, and to find the line takes seconds
    static struct
    {
        std::weak_ptr<std::vector<PathSeg>> path;
        const MyTrackSeg* track;
        double factors[3];
    } made[3];
    auto& same = made[mPathType];
    const bool common = mMargins.isDefault();

    if (common && (mPath = same.path.lock()) && same.track == &mTrack->seg(0) && (int)mPath->size() == mNSEG &&
        same.factors[0] == mClothFactor && same.factors[1] == mVMaxK && same.factors[2] == mVMaxKFactor)
    {
        return;
    }

    mPath = std::make_shared<std::vector<PathSeg>>();

    if (common)
    {
        same.path = mPath;
        same.track = &mTrack->seg(0);
        same.factors[0] = mClothFactor;
        same.factors[1] = mVMaxK;
        same.factors[2] = mVMaxKFactor;
    }

    initPath();
    generatePath();
    calcCurvaturesXY();
    calcCurvaturesZ();
    calcSeglen();
    calcPathDistFromStart();
    calcDirection();
    calcYawAndAngleToTrack();
    calcPitchAngle();
    calcRollAngle();
    reverseToMidSign();

    if (pathtype == PATH_O)
    {
        for (int i = 0; i < mNSEG; i++)
        {
            //      std::cout << (*mPath)[i].pt.x << " " << (*mPath)[i].pt.y << std::endl;
            //      std::cout << (*mPath)[i].fromStart << " " << 1000*(*mPath)[i].k << " " << (*mPath)[i].yaw << std::endl;
        }
    }
}

void Path::initPath()
{
    mPath->clear();
    mPath->reserve(mNSEG);   // Dreamcast: no memory to waste

    for (int i = 0; i < mNSEG; i++)
    {
        PathSeg seg;
        seg.trackSeg = &(mTrack->seg(i));
        seg.fromStart = seg.trackSeg->fromStart;
        seg.k = 0.0;
        seg.kz = 0.0;
        seg.toMid = 0.0;
        seg.pt = calcPt(seg);
        mPath->push_back(seg);
    }
}

/* Dreamcast version, (c) 2026 Pascal Papara: the same method as before, but each point knows only what the search needs, curvatures are
   used again by the next point, and the way to the wanted curvature is computed instead of measured with a step of 0.1 mm, which
   single precision cannot do. */
struct PathPoint
{
    float x, y;             // the point on the path
    float mx, my, nx, ny;   // middle of the track, normal
    float most, least, t;   // limits of the offset, offset
};

static inline float curvature3(const PathPoint& a, const PathPoint& b, const PathPoint& c)
{
    const float px = a.x - b.x, py = a.y - b.y, qx = b.x - c.x, qy = b.y - c.y, sx = c.x - a.x, sy = c.y - a.y;
    return 2 * (px * qy - py * qx) * (1 / sqrtf((px * px + py * py) * (qx * qx + qy * qy) * (sx * sx + sy * sy)));
}

static inline float distance2(const PathPoint& a, const PathPoint& b)
{
    const float x = a.x - b.x, y = a.y - b.y;
    return sqrtf(x * x + y * y);
}

static inline void adjustPoint(float kp, float lenp, float kn, float lenn, PathPoint& l, const PathPoint& pp, const PathPoint& pn, float vmaxk, float factor)
{
    float kappa = (kp * lenn + kn * lenp) / (lenp + lenn);

    if (kp * kn >= 0 && fabsf(kp) < vmaxk && fabsf(kn) < vmaxk)
    {
        kappa *= factor;
    }

    // where the normal crosses the line between the neighbours, and from there to the curvature
    const float dx = pn.x - pp.x, dy = pn.y - pp.y;
    const float inv = 1 / (dx * l.ny - dy * l.nx);
    float t = ((l.mx - pp.x) * dy - (l.my - pp.y) * dx) * inv;
    const float x = l.mx + l.nx * t, y = l.my + l.ny * t;
    const float ax = x - pp.x, ay = y - pp.y, bx = pn.x - x, by = pn.y - y;
    t -= kappa * .5f * inv * sqrtf((ax * ax + ay * ay) * (bx * bx + by * by) * (dx * dx + dy * dy));
    t = t < l.least ? l.least : t > l.most ? l.most : t;
    l.t = t;
    l.x = l.mx + l.nx * t;
    l.y = l.my + l.ny * t;
}

static void optimisePoints(PathPoint* p, const int nseg, const int step, const float clothoid, const float vmaxk, const float vmaxkfactor)
{
    PathPoint *l1 = &p[nseg - 2 * step], *l2 = &p[nseg - step], *l3 = &p[0], *l4 = &p[step], *l5 = &p[2 * step], *l6;
    int i = 3 * step;
    const int n = (nseg + step - 1) / step;
    float c1 = curvature3(p[nseg - 3 * step], *l1, *l2), c2 = curvature3(*l1, *l2, *l3), c4 = curvature3(*l3, *l4, *l5);

    for (int count = 0; count < n; count++)
    {
        l6 = &p[i];
        i += step;

        if (i >= nseg)
        {
            i -= nseg;
        }

        __builtin_prefetch(&p[i]);
        const float k1 = c1, k5 = curvature3(*l4, *l5, *l6);
        float k2 = c2, k4 = c4;

        if (k2 * k4 > 0)
        {
            if (k1 * k2 > 0 && k4 * k5 > 0)
            {
                if ((fabsf(k1) < fabsf(k2) && fabsf(k2) * 1.02f < fabsf(k4)) || (fabsf(k1) > fabsf(k2) * 1.02f && fabsf(k2) > fabsf(k4)))
                {
                    k2 *= clothoid;
                }
            }
        }
        else if (k2 * k4 < 0)
        {
            if (k1 * k2 > 0 && k4 * k5 > 0)
            {
                if (fabsf(k2) < fabsf(k4) && fabsf(k2) < fabsf(k5))
                {
                    k2 = k2 * .25f + k4 * .75f;
                }
                else if (fabsf(k4) < fabsf(k2) && fabsf(k4) < fabsf(k1))
                {
                    k4 = k4 * .25f + k2 * .75f;
                }
            }
        }

        adjustPoint(k2, distance2(*l3, *l2), k4, distance2(*l4, *l3), *l3, *l2, *l4, vmaxk, vmaxkfactor);
        c1 = curvature3(*l1, *l2, *l3);
        c2 = curvature3(*l2, *l3, *l4);
        c4 = k5;
        l1 = l2;
        l2 = l3;
        l3 = l4;
        l4 = l5;
        l5 = l6;
    }
}

static void smoothPoints(PathPoint* p, const int nseg, const int step, const float vmaxk, const float vmaxkfactor)
{
    PathPoint *l0, *l1 = &p[nseg - step], *l2 = &p[0], *l3 = &p[step];
    int j = 2 * step;

    for (int i = 0; i < nseg; i += step)
    {
        l0 = l1;
        l1 = l2;
        l2 = l3;
        l3 = &p[j];
        j = (j + step) % nseg;
        const float k1 = curvature3(*l0, *l1, *l2), k2 = curvature3(*l1, *l2, *l3);

        for (int k = 1; k < step; k++)
        {
            PathPoint& l = p[(i + k) % nseg];
            adjustPoint(k1, distance2(l, *l1), k2, distance2(l, *l2), l, *l1, *l2, vmaxk, vmaxkfactor);
        }
    }
}

void Path::generatePath()
{
    std::vector<PathPoint> points(mNSEG);

    for (int i = 0; i < mNSEG; i++)
    {
        PathPoint& p = points[i];
        const MyTrackSeg& s = mTrack->seg(i);
        const PathMarginsSect marg = mMargins.margins(s.fromStart);
        p.mx = p.x = s.midPnt.x;
        p.my = p.y = s.midPnt.y;
        p.nx = s.normLR.x;
        p.ny = s.normLR.y;
        p.least = -(mPathType == PATH_R ? -1.0 : mTrack->width() / 2.0 - marg.left);
        p.most = mPathType == PATH_L ? -1.0 : mTrack->width() / 2.0 - marg.right;
        p.t = 0;
    }

    // Number of iterations in the inner loop
    const int iter = 25;

    // Nr of outer loops per step
    const int loops = (150 + iter - 1) / iter;

    // Find largest step width usable
    int step = 1;

    while (step * 8 < mNSEG)
    {
        step *= 2;
    }

    for (; step > 0; step >>= 1)
    {
        for (int i = 0; i < loops; i++)
        {
            for (int j = 0; j < iter; j++)
            {
                optimisePoints(&points[0], mNSEG, step, mClothFactor, mVMaxK, mVMaxKFactor);
            }

            // Now smooth the values between steps
            if (step > 1)
            {
                smoothPoints(&points[0], mNSEG, step, mVMaxK, mVMaxKFactor);
            }
        }
    }

    // Final optimization, we need only one step and no loop
    for (int j = 0; j < iter; j++)
    {
        optimisePoints(&points[0], mNSEG, 1, mClothFactor, mVMaxK, mVMaxKFactor);
    }

    for (int i = 0; i < mNSEG; i++)
    {
        (*mPath)[i].toMid = points[i].t;
        (*mPath)[i].pt = calcPt((*mPath)[i]);
    }
}

double Path::pathLength() const
{
    return seg(mNSEG - 1).pathDistFromStart + seg(mNSEG - 1).segLen;
}

const PathSeg& Path::seg(int idx) const
{
    return (*mPath)[(idx + mNSEG) % mNSEG];
}

int Path::segIdx(double fromstart) const
{
    return ((int)floor(fromstart / segLenMid()) + mNSEG) % mNSEG;
}

void Path::calcCurvaturesXY()
{
    for (int i = 0; i < mNSEG; i++)
    {
        (*mPath)[i].k = Utils::calcCurvatureXY(seg(i - 2).pt, seg(i - 1).pt, seg(i).pt, seg(i + 1).pt, seg(i + 2).pt);
    }
}

void Path::calcCurvaturesZ()
{
    for (int count = 0; count < mNSEG; count++)
    {
        int i = (count) % mNSEG;
        int ip = (i - 1 + mNSEG) % mNSEG;
        int in = (i + 1) % mNSEG;
        (*mPath)[i].kz = Utils::CalcCurvatureZ((*mPath)[ip].pt, (*mPath)[i].pt, (*mPath)[in].pt);
    }

    // Filter
    for (int count = 0; count < mNSEG; count++)
    {
        int i = (count) % mNSEG;
        int ip = (i - 1 + mNSEG) % mNSEG;
        int in = (i + 1) % mNSEG;
        (*mPath)[ip].kz = ((*mPath)[i].kz + (*mPath)[in].kz) / 2.0;
    }
}

void Path::calcSeglen()
{
    for (int i = 0; i < mNSEG; i++)
    {
        (*mPath)[i].segLen = (seg(i + 1).pt - seg(i).pt).len();
    }
}

void Path::calcPathDistFromStart()
{
    (*mPath)[0].pathDistFromStart = 0.0;

    for (int i = 1; i < mNSEG; i++)
    {
        (*mPath)[i].pathDistFromStart = seg(i - 1).pathDistFromStart + seg(i - 1).segLen;
    }
}

void Path::calcDirection()
{
    for (int i = 0; i < mNSEG; i++)
    {
        if ( i < (int)mPath->size() - 1 )
        {
            (*mPath)[i].direction = seg(i + 1).pt - seg(i).pt;
        }
        else
        {
            (*mPath)[i].direction = seg(1).pt - seg(i - 1).pt;
        }

        (*mPath)[i].direction.normalize();
    }
}

void Path::calcYawAndAngleToTrack()
{
    for (int i = 0; i < mNSEG; i++)
    {
        (*mPath)[i].yaw = Utils::calcYaw(seg(i - 1).pt, seg(i).pt, seg(i + 1).pt);
        (*mPath)[i].angleToTrack = Utils::normPiPi((*mPath)[i].yaw - mTrack->yaw(i));
    }
}

void Path::calcPitchAngle()
{
    for (int i = 0; i < mNSEG; i++)
    {
        (*mPath)[i].pitchAngle = asin((seg(i + 1).pt.z - seg(i).pt.z) / (*mPath)[i].segLen);
    }
}

void Path::calcRollAngle()
{
    for (int i = 0; i < mNSEG; i++)
    {
        (*mPath)[i].rollAngle = atan2(seg(i).trackSeg->normLR.z, 1) * copysign(1.0, (*mPath)[i].k);
    }
}

void Path::reverseToMidSign()
{
    for (int i = 0; i < mNSEG; i++)
    {
        (*mPath)[i].toMid = -(*mPath)[i].toMid;
    }
}

Vec3d Path::calcPt(const PathSeg& seg)
{
    return seg.trackSeg->midPnt + seg.trackSeg->normLR * seg.toMid;
}

double Path::curvature(double fromstart) const
{
    int idx = segIdx(fromstart);
    // Interpolate linear
    double poslen = fromstart - seg(idx).fromStart;

    return seg(idx).k + (seg(idx + 1).k - seg(idx).k) * poslen / segLenMid();
}

double Path::toMiddle(double fromstart) const
{
    int idx = segIdx(fromstart);
    // Interpolate linear
    double poslen = fromstart - seg(idx).fromStart;

    return seg(idx).toMid + (seg(idx + 1).toMid - seg(idx).toMid) * poslen / segLenMid();
}

double Path::curvZ(double fromstart) const
{
    return seg(segIdx(fromstart)).kz;
}

double Path::rollAngle(double fromstart) const
{
    return seg(segIdx(fromstart)).rollAngle;
}

double Path::yaw(double fromstart) const
{
    int idx = segIdx(fromstart);
    // Interpolate linear
    double poslen = fromstart - seg(idx).fromStart;

    return Utils::normPiPi(seg(idx).yaw + seg(idx).k * poslen / segLenMid());
}

double Path::pathDistFromStart(double fromstart) const
{
    int idx = segIdx(fromstart);
    // Interpolate linear
    double poslen = fromstart - seg(idx).fromStart;

    return seg(idx).pathDistFromStart + seg(idx).segLen * poslen / segLenMid();
}

double Path::distOnPath(double fromstart1, double fromstart2) const
{
    double dist = pathDistFromStart(fromstart2) - pathDistFromStart(fromstart1);

    if (dist > pathLength() / 2.0)
    {
        dist -= pathLength();
    }
    else if (dist < -pathLength() / 2.0)
    {
        dist += pathLength();
    }

    return dist;
}
