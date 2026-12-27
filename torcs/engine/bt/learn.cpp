/***************************************************************************

    file                 : learn.cpp
    created              : Wed Aug 28 16:36:00 CET 2004
    copyright            : (C) 2004 by Bernhard Wymann
    email                : berniw@bluewin.ch
    version              : $Id: learn.cpp,v 1.3 2006/03/06 22:43:50 berniw Exp $

 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/


#include "learn.h"
#include <portability.h>

#define MAGIC1		0x34be1f01
// Change MAGIC2 if the learning file format changes.
#define MAGIC2		0x45aa9fbe
#define STRINGID	"TORCS"

SegLearn::SegLearn(tTrack* t, tSituation *s, int driverindex)
{
	int i;
	radius = new float[t->nseg];
	updateid = new int[t->nseg];
	nseg = t->nseg;

	if (!readKarma(t, s, radius, updateid, driverindex)) {

		tTrackSeg *seg = t->seg;

		// Switch seg to seg 0 for sure.
		while (seg->id != 0) {
			seg = seg->prev;
		}

		for (i = 0; i < t->nseg; i++) {
			radius[i] = 0.0f;
			updateid[i] = i;
			// Search the last turn in case of a straight.
			if (seg->type == TR_STR) {
				tTrackSeg *cs = seg;
				while (cs->type == TR_STR) {
					cs = cs->prev;
				}
				updateid[seg->id] = cs->id;
			}
			seg = seg->next;
		}
	}

	check = false;
	rmin = t->width/2.0f;
	prevtype = lastturn = TR_STR;
}


SegLearn::~SegLearn()
{
	writeKarma();
	delete [] radius;
	delete [] updateid;
}


void SegLearn::update(tSituation *s, tTrack *t, tCarElt *car, int alone, float offset, float outside, float *r)
{
	// Still on the same segment, alone, offset near 0, check.
	tTrackSeg *seg = car->_trkPos.seg;

	if (seg->type == lastturn || seg->type == TR_STR) {
		if (fabs(offset) < 0.2f &&
			check == true &&
			alone > 0
		) {
			// + to left, - to right
			float tomiddle = car->_trkPos.toMiddle;
			float dr = 0.0f;
			if (lastturn == TR_RGT) {
				dr = outside - tomiddle;
			} else if (lastturn == TR_LFT) {
				dr = outside + tomiddle;
			}
			if (dr < rmin) {
				rmin = dr;
			}
		} else {
			check = false;
		}
	}

	if (seg->type != prevtype) {
		prevtype = seg->type;
		if (seg->type != TR_STR) {
			if (check == true) {
				tTrackSeg *cs = seg->prev;
				// Skip straights.
				while (cs->type == TR_STR) {
					cs = cs->prev;
				}

				while (cs->type == lastturn) {
					if (radius[updateid[cs->id]] + rmin < 0.0f) {
						rmin = MAX(cs->radius - r[cs->id], rmin);
					}
					radius[updateid[cs->id]] += rmin;
					radius[updateid[cs->id]] = MIN(radius[updateid[cs->id]], 1000.0f);
					cs = cs->prev;
				}
			}
			check = true;
			rmin = MIN(seg->width/2.0f, seg->radius/10.0f);
			lastturn = seg->type;
		}
	}
}


void SegLearn::writeKarma() {}	/* Dreamcast port: what is learned lasts for the race */


bool SegLearn::readKarma(tTrack* track, tSituation *s, float *radius, int *uid, int driverindex)
{
	return false;
}
