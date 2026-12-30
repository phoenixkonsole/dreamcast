/* Help with aiming for a player with a stick. Near an enemy that can be seen the view turns slower, and
 * while the player looks, walks or fires it goes a little towards the enemy: less than the stick does,
 * so it never holds on to one. Cvar rt_aimhelp, in the menu "Controls". GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/game/g_public.h"
#include "rt_local.h"

#define FAR 1600
#define SLOWER 0.55f            /* of the speed of the stick, on an enemy */
#define PULL 0.022f             /* degrees in a ms at most; the stick does up to 0.1 */
sharedEntity_t *SV_GentityNum( int num );
void SV_Trace( trace_t *results, const vec3_t start, vec3_t mins, vec3_t maxs, const vec3_t end, int passEntityNum, int contentmask, int capsule );

static float limit( float v, float most ) { return v > most ? most : v < -most ? -most : v; }

/* Returns the factor for the stick. busy: whether the player does anything */
float RT_AimHelp( int busy, int ms ) {
	static cvar_t *help;
	const playerState_t *ps = &cl.snap.ps;
	vec3_t eye, at;
	float best = 1, yaw = 0, pitch = 0, wide = 0;
	int i, found = -1;
	trace_t t;
	if ( !help ) { help = Cvar_Get( "rt_aimhelp", "1", CVAR_ARCHIVE ); }
	if ( !help->integer || !busy || clc.state != CA_ACTIVE || Key_GetCatcher() || cl.cameraMode || ps->stats[STAT_HEALTH] <= 0
		 || cl.cgameSensitivity < 0.9f ) {                  /* slower already: binoculars, telescopic sight */
		return 1;
	}
	VectorCopy( ps->origin, eye );
	eye[2] += ps->viewheight;
	for ( i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *e = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];
		vec3_t dir, angles;
		float d, y, p, size, off;
		if ( e->eType != ET_PLAYER || ( e->eFlags & EF_DEAD ) || e->number == ps->clientNum || !e->aiChar || e->teamNum == ps->teamNum || e->teamNum == 7 ) {        /* 7: AITEAM_NEUTRAL */
			continue;
		}
		VectorSubtract( e->pos.trBase, eye, dir );
		dir[2] += 18;                                       /* the chest */
		d = VectorLength( dir );
		if ( d < 24 || d > FAR ) { continue; }
		vectoangles( dir, angles );
		y = AngleSubtract( angles[YAW], cl.viewangles[YAW] + SHORT2ANGLE( ps->delta_angles[YAW] ) );
		p = AngleSubtract( angles[PITCH], cl.viewangles[PITCH] + SHORT2ANGLE( ps->delta_angles[PITCH] ) );
		size = 18 * 57.3f / d;                              /* half of the width, in degrees */
		off = size * 1.5f + 3;
		off = ( Q_fabs( y ) + Q_fabs( p ) * 0.5f ) / off;       /* 1: the edge of where it helps */
		if ( off < best ) {
			best = off;
			yaw = y;
			pitch = p;
			wide = size;
			found = e->number;
			VectorAdd( eye, dir, at );
		}
	}
	if ( found < 0 ) {
		return 1;
	}
	SV_Trace( &t, eye, vec3_origin, vec3_origin, at, ps->clientNum, MASK_SHOT, qfalse );
	if ( t.fraction < 1 && t.entityNum != found ) {
		return 1;
	}
	if ( Q_fabs( yaw ) > wide * 0.3f ) { cl.viewangles[YAW] += limit( yaw * 0.004f * ms, PULL * ms ); }
	if ( Q_fabs( pitch ) > wide * 0.5f ) { cl.viewangles[PITCH] += limit( pitch * 0.003f * ms, PULL * 0.6f * ms ); }
#ifdef RT_CHECK
	{
		static int wait;
		if ( Q_fabs( yaw ) > wide * 1.5f + 3.01f ) { printf( "[AIM] WRONG: %.1f to the side, %.1f of 1, half of its width %.1f\n", yaw, best, wide ); }
		if ( ( wait += ms ) > 300 ) { wait = 0; printf( "[AIM] %.2f enemy %d team %d, me %d: %.1f to the side, %.1f up and down, half of its width %.1f\n", best, found, SV_GentityNum( found )->s.teamNum, ps->teamNum, yaw, pitch, wide ); }
	}
#endif
	return best < 0.7f ? SLOWER : SLOWER + ( 1 - SLOWER ) * ( best - 0.7f ) / 0.3f;
}
