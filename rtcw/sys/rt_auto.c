/* An autopilot for tests and films: walks along a list of places, turns to the enemies it can see and
 * fires. It presses the buttons of the controller (rt_pad.c), only the view is turned directly. Started
 * by the step "auto X Y X Y ..." of a test script, see RT_Steps(); a normal game never uses it.
 * GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "rt_local.h"

#define PLACES 32
#define EYES 520            /* how far it looks for enemies */
extern int rt_padTest;
void SV_Trace( trace_t *results, const vec3_t start, vec3_t mins, vec3_t maxs, const vec3_t end, int passEntityNum, int contentmask, int capsule );
static float place[PLACES][2];
static int places, now, on, stuck, burst;
static int target, targetTime, leave, leaveTime;     /* one it cannot kill is left alone for a while */
static vec3_t last, seen;     /* where it was, where the enemy was */
static int seenTime;

void RT_AutoStart( const char *text ) {
	char *end;
	places = now = stuck = seenTime = 0;
	while ( places < PLACES ) {
		place[places][0] = strtod( text, &end );
		if ( end == text ) {
			break;
		}
		place[places++][1] = strtod( end, &end );
		text = end;
	}
	on = places > 0;
	rt_padTest = 0;
}
static float turn( float from, float to, float most ) {     /* fast at first, then slower */
	float d = AngleSubtract( to, from ), step = d * 0.25f;
	return from + ( step > most ? most : step < -most ? -most : step );
}
static qboolean sees( const vec3_t eye, const vec3_t at, int who ) {
	trace_t t;
	SV_Trace( &t, eye, vec3_origin, vec3_origin, at, cl.snap.ps.clientNum, MASK_SHOT, qfalse );    /* doors count */
	return t.fraction == 1 || t.entityNum == who;
}
void RT_Auto( int ms ) {
	const playerState_t *ps = &cl.snap.ps;
	vec3_t eye, goal, dir, angles, view;
	float best = EYES, d, walk;
	int i, pad = 0, found = -1;
	if ( !on ) {
		return;
	}
	if ( clc.state != CA_ACTIVE || Key_GetCatcher() || cl.cameraMode || ms <= 0 ) {
		rt_padTest = 0;
		return;
	}
	VectorCopy( ps->origin, eye );
	eye[2] += ps->viewheight;
	for ( i = 0; i < 3; i++ ) {
		view[i] = cl.viewangles[i] + SHORT2ANGLE( ps->delta_angles[i] );
	}
	for ( i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *e = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];
		vec3_t at;
		if ( e->eType != ET_PLAYER || ( e->eFlags & EF_DEAD ) || e->number == ps->clientNum || !e->aiChar ) {
			continue;
		}
		if ( e->number == leave && leaveTime > 0 ) {
			continue;
		}
		VectorCopy( e->pos.trBase, at );
		at[2] += 18;
		if ( ( d = Distance( eye, at ) ) < best && sees( eye, at, e->number ) ) {
			best = d;
			VectorCopy( at, goal );
			found = e->number;
		}
	}
	leaveTime -= ms;
	targetTime = found == target ? targetTime + ms : 0;
	target = found;
	if ( found >= 0 && targetTime > 7000 ) {
		leave = found;
		leaveTime = 6000;
	}
	seenTime -= ms;
	if ( found >= 0 ) {
		VectorCopy( goal, seen );
		seenTime = 1200;
	}
	VectorCopy( view, angles );
	angles[PITCH] = 0;
	if ( now < places ) {       /* where to walk, whatever it looks at */
		VectorSet( dir, place[now][0] - eye[0], place[now][1] - eye[1], 0 );
		d = VectorLength( dir );
		vectoangles( dir, angles );
		angles[PITCH] = 0;
		walk = AngleSubtract( angles[YAW], view[YAW] );
		if ( best > 160 && ( seenTime > 0 || fabs( walk ) < 35 ) ) {
			pad |= fabs( walk ) < 67 ? PAD_UP : fabs( walk ) > 113 ? PAD_DOWN : 0;
			pad |= fabs( walk ) < 23 || fabs( walk ) > 157 ? 0 : walk > 0 ? PAD_LEFT : PAD_RIGHT;
			stuck = Distance( last, ps->origin ) < ms * 0.04f ? stuck + ms : 0;
			if ( stuck > 600 ) {
				pad |= ( stuck / 400 ) & 1 ? PAD_X : PAD_A;     /* a door or a step */
			}
		}
		if ( d < 40 || stuck > 6000 ) {
			now++;
			stuck = 0;
		}
	}
	if ( seenTime > 0 ) {
		VectorSubtract( seen, eye, dir );
		vectoangles( dir, angles );
		if ( found >= 0 && fabs( AngleSubtract( angles[YAW], view[YAW] ) ) < 6 && fabs( AngleSubtract( angles[PITCH], view[PITCH] ) ) < 8 ) {
			burst = ( burst + ms ) % 1100;
			pad |= burst < 750 ? PAD_R : 0;
		}
	}
	VectorCopy( ps->origin, last );
	d = ms * ( seenTime > 0 ? 0.22f : 0.14f );
	view[YAW] = turn( view[YAW], angles[YAW], d );
	view[PITCH] = turn( view[PITCH], angles[PITCH], d );
	for ( i = 0; i < 2; i++ ) {
		cl.viewangles[i] = AngleNormalize180( view[i] - SHORT2ANGLE( ps->delta_angles[i] ) );
	}
	rt_padTest = pad;
}
