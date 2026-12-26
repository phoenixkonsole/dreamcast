/* An autopilot for tests and films: walks along a list of places, turns to the enemies it can see and
 * fires. It presses the buttons of the controller (rt_pad.c), only the view is turned directly. Started
 * by the step "auto X Y X Y ..." of a test script, see RT_Steps(); a normal game never uses it.
 *
 * "tour" plays from level to level: the rest of the script has lines "map NAME" and below them the
 * places of that map: "go X Y Z", "to X Y Z" for straight on and exactly there, "jump X Y Z" to run
 * there and jump, "use X Y Z" for something to press. "god" as the first line of a map: enemies cannot
 * kill it. The ways between the places come from the data of the level that the enemies walk by.
 * What happened is printed as [TOUR]. The demo: rtcw/tools/tour.txt
 * GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "../../engine/rtcw/game/g_public.h"
#include "rt_local.h"
#include "../../engine/rtcw/botlib/aasfile.h"

#define PLACES 32
#define EYES 520            /* how far it looks for enemies */
extern int rt_padTest;
sharedEntity_t *SV_GentityNum( int num );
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
static void watch( void ) {      /* who comes and dies */
	static signed char was[64];
	int i;
	for ( i = 1; i < 64; i++ ) {
		const sharedEntity_t *e = SV_GentityNum( i );
		int is = !e->r.linked || e->s.eType != ET_PLAYER ? 0 : e->s.eFlags & EF_DEAD ? 2 : 1;
		if ( is != was[i] ) {
			printf( "[TOUR]   %d kind %d %s at %.0f %.0f %.0f\n", i, e->s.aiChar, is == 0 ? "gone" : is == 1 ? "there" : "dead", e->r.currentOrigin[0], e->r.currentOrigin[1], e->r.currentOrigin[2] );
		}
		was[i] = is;
	}
}
static qboolean sees( const vec3_t eye, const vec3_t at, int who ) {
	trace_t t;
	SV_Trace( &t, eye, vec3_origin, vec3_origin, at, cl.snap.ps.clientNum, MASK_SHOT, qfalse );    /* doors count */
	return t.fraction == 1 || t.entityNum == who;
}

/* ---- the tour */
void AAS_SetCurrentWorld( int index );
int AAS_PointAreaNum( vec3_t point );
int AAS_AreaReachability( int areanum );
int AAS_AreaRouteToGoalArea( int areanum, vec3_t origin, int goalareanum, int travelflags, int *traveltime, int *reachnum );
void AAS_ReachabilityFromNum( int num, aas_reachability_t *reach );
#define WAYS ( 0x2 | 0x4 | 0x8 | 0x10 | 0x20 | 0x80 | 0x100 | 0x200 | 0x400 | 0x800 | 0x80000 | 0x100000 | 0x200000 )    /* TFL_: what a player can do */
#define JUMPDOWN 0x80        /* only if there is no other way */
static const char *tour, *line;             /* all of it, the next place of this map */
static char map[MAX_QPATH];
static vec3_t aim, item;
static int use, straight, jump, jumping, crouch, lost, lostYaw, haveAim, area, aimTime, stillTime, pressed, itemTime, lastHealth, mapTime, waited;

void RT_TourStart( const char *text ) { tour = text; map[0] = 0; }

static int areaAt( const vec3_t at ) {
	static const signed char near[][2] = { { 0, 0 }, { 16, 0 }, { -16, 0 }, { 0, 16 }, { 0, -16 }, { 32, 0 }, { -32, 0 }, { 0, 32 }, { 0, -32 } };
	int i, z, n;
	for ( i = 0; i < 9; i++ ) {
		for ( z = 1; z > -96; z -= 16 ) {
			vec3_t p;
			VectorSet( p, at[0] + near[i][0], at[1] + near[i][1], at[2] + z );
			if ( ( n = AAS_PointAreaNum( p ) ) > 0 && AAS_AreaReachability( n ) ) {
				return n;
			}
		}
	}
	return 0;
}
static void nextAim( void ) {
	char word[8];
	haveAim = 0;
	while ( line && *line ) {
		const char *l = line, *e = strchr( line, '\n' );
		if ( !strncmp( l, "map ", 4 ) ) {
			break;
		}
		line = e ? e + 1 : NULL;
		if ( sscanf( l, "%7s %f %f %f", word, &aim[0], &aim[1], &aim[2] ) == 4 ) {
			use = word[0] == 'u';
			jump = word[0] == 'j';
			straight = word[0] == 't' || jump;
			haveAim = 1;
			aimTime = stillTime = pressed = 0;
			return;
		}
	}
	printf( "[TOUR] %s: no more places\n", map );
}
static qboolean clear( const playerState_t *ps, const vec3_t to ) {     /* straight there, without a hole on the way */
	static vec3_t mins = { -14, -14, -6 }, maxs = { 14, 14, 40 };
	trace_t t;
	vec3_t p, down;
	int i, n = Distance( ps->origin, to ) / 32 + 1;
	SV_Trace( &t, ps->origin, mins, maxs, to, ps->clientNum, MASK_PLAYERSOLID, qfalse );
	if ( t.fraction < 1 ) {
		return qfalse;
	}
	for ( i = 1; i <= n; i++ ) {
		VectorSubtract( to, ps->origin, p );
		VectorMA( ps->origin, (float)i / n, p, p );
		VectorCopy( p, down );
		down[2] -= 60;
		SV_Trace( &t, p, vec3_origin, vec3_origin, down, ps->clientNum, MASK_PLAYERSOLID, qfalse );
		if ( t.fraction == 1 ) {
			return qfalse;
		}
	}
	return qtrue;
}
/* where to walk now; returns buttons to press */
static int tourWay( const playerState_t *ps, int ms, vec3_t to ) {
	int goalArea, now, i, time, reach, pad = 0;
	vec3_t from;
	AAS_SetCurrentWorld( 0 );
	if ( ( now = areaAt( ps->origin ) ) ) {
		area = now;
	}
	goalArea = areaAt( aim );
	VectorCopy( aim, to );
	VectorCopy( ps->origin, from );
	for ( i = 0, now = area; i < 8 && now != goalArea; i++ ) {
		aas_reachability_t r;
		if ( !AAS_AreaRouteToGoalArea( now, from, goalArea, WAYS & ~JUMPDOWN, &time, &reach ) &&
			 !AAS_AreaRouteToGoalArea( now, from, goalArea, WAYS, &time, &reach ) ) {
			if ( !i && ( aimTime / 5000 ) != ( aimTime - ms ) / 5000 ) {
				printf( "[TOUR] no way from %d to %d\n", now, goalArea );
			}
			break;
		}
		AAS_ReachabilityFromNum( reach, &r );
		if ( !i ) {
			vec3_t d;
			VectorSubtract( r.start, ps->origin, d );
			d[2] = 0;
			VectorCopy( VectorLength( d ) > 20 && r.traveltype != TRAVEL_LADDER ? r.start : r.end, to );
			if ( VectorLength( d ) < 40 && ( r.traveltype == TRAVEL_JUMP || r.traveltype == TRAVEL_BARRIERJUMP ) ) {
				pad |= PAD_X;
			}
			if ( r.traveltype == TRAVEL_CROUCH ) {
				pad |= PAD_Y;
			}
			if ( r.traveltype != TRAVEL_WALK ) {
				break;
			}
		} else if ( r.traveltype != TRAVEL_WALK ) {
			if ( clear( ps, r.start ) ) {
				VectorCopy( r.start, to );
			}
			break;
		}
		if ( clear( ps, r.end ) ) {
			VectorCopy( r.end, to );
		} else if ( i ) {
			break;
		}
		VectorCopy( r.end, from );
		now = r.areanum;
	}
	if ( now == goalArea && clear( ps, aim ) ) {
		VectorCopy( aim, to );
	}
	return pad;
}
static byte tried[MAX_GENTITIES];       /* tenths of a second */
/* things on the floor; one that it cannot take is left alone */
static qboolean tourItem( const playerState_t *ps, int ms ) {
	float best = 220, d;
	int i, found = -1;
	for ( i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *e = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];
		vec3_t at;
		if ( e->eType != ET_ITEM || ( e->eFlags & EF_NODRAW ) || tried[e->number] > 35 ||
			 fabs( e->pos.trBase[2] - ps->origin[2] ) > 40 || ( d = Distance( e->pos.trBase, ps->origin ) ) > best ) {
			continue;
		}
		VectorCopy( e->pos.trBase, at );
		at[2] = ps->origin[2];
		if ( clear( ps, at ) ) {
			best = d;
			found = e->number;
			VectorCopy( at, item );
		}
	}
	itemTime += ms;
	if ( itemTime > 100 ) {
		itemTime = 0;
		tried[MAX( found, 0 )]++;
	}
	return found >= 0;
}
static const char *mapName( void ) {
	static char name[MAX_QPATH];
	COM_StripExtension( COM_SkipPath( cl.mapname ), name, sizeof( name ) );
	return name;
}
static void tourMap( void ) {
	const char *l = tour;
	memset( tried, 0, sizeof( tried ) );
	Q_strncpyz( map, mapName(), sizeof( map ) );
	printf( "[TOUR] %d s: map %s\n", cls.realtime / 1000, map );
	line = NULL;
	mapTime = cls.realtime;
	for ( ; l && *l; l = strchr( l, '\n' ), l = l ? l + 1 : NULL ) {
		int n = strlen( map );
		if ( !strncmp( l, "map ", 4 ) && !Q_strncmp( l + 4, map, n ) && l[4 + n] <= ' ' ) {
			line = strchr( l, '\n' );
			line = line ? line + 1 : NULL;
			break;
		}
	}
	if ( line && !strncmp( line, "god", 3 ) ) {
		Cbuf_AddText( "god\n" );
		line = strchr( line, '\n' ) + 1;
	}
	nextAim();
}
void RT_Auto( int ms ) {
	const playerState_t *ps = &cl.snap.ps;
	vec3_t eye, goal, dir, angles, view;
	float best = EYES, d, walk;
	int i, pad = 0, found = -1;
	if ( ( !on && !tour ) || ms <= 0 ) {
		return;
	}
	if ( clc.state != CA_ACTIVE || Key_GetCatcher() || cl.cameraMode ) {
		if ( tour && waited / 20000 != ( waited + ms ) / 20000 ) {
			printf( "[TOUR] waiting: state %d, catcher %d, camera %d\n", clc.state, Key_GetCatcher(), cl.cameraMode );
		}
		waited += ms;       /* a text to read: press a button now and then */
		rt_padTest = tour && !cl.cameraMode && waited % 3000 > 2800 ? ( waited % 6000 > 3000 ? PAD_START : PAD_A ) : 0;
		return;
	}
	if ( tour && Q_stricmp( map, mapName() ) ) {
		tourMap();
		lastHealth = 100;
	}
	if ( tour && ps->stats[STAT_HEALTH] <= 0 ) {
		if ( lastHealth > 0 ) {
			printf( "[TOUR] %s: dead at %.0f %.0f %.0f\n", map, ps->origin[0], ps->origin[1], ps->origin[2] );
		}
		lastHealth = 0;
		rt_padTest = waited++ & 32 ? PAD_A : 0;
		return;
	}
	if ( tour ) {
		watch();
	}
	if ( tour && lastHealth <= 0 ) {        /* from the beginning of the map */
		tourMap();
	}
	lastHealth = ps->stats[STAT_HEALTH];
	waited = 0;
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
	if ( haveAim ) {
		vec3_t to, d3;
		float left;
		int more = 0;
		aimTime += ms;
		if ( straight && best > 160 ) {
			seenTime = 0;       /* no time for enemies */
		}
		if ( lost <= 0 && stillTime > 300 && aimTime % 12000 < ms && aimTime > 6000 ) {      /* another way out */
			lost = 1500;
			lostYaw = rand() % 360;
		}
		lost -= ms;
		if ( lost > 0 && !straight ) {
			VectorSet( to, eye[0] + 99 * cos( DEG2RAD( lostYaw ) ), eye[1] + 99 * sin( DEG2RAD( lostYaw ) ), eye[2] );
		} else if ( straight ) {
			VectorCopy( aim, to );
		} else if ( tourItem( ps, ms ) ) {
			VectorCopy( item, to );
		} else {
			more = tourWay( ps, ms, to );
		}
		VectorSubtract( aim, ps->origin, d3 );
		left = fabs( d3[2] ) < 80 ? sqrt( d3[0] * d3[0] + d3[1] * d3[1] ) : 9999;
		if ( use && left < 70 ) {
			VectorSubtract( aim, eye, dir );
			vectoangles( dir, angles );
			if ( fabs( AngleSubtract( angles[YAW], view[YAW] ) ) < 5 && fabs( AngleSubtract( angles[PITCH], view[PITCH] ) ) < 5 ) {
				pressed += ms;
				pad |= ( pressed / 300 ) & 1 ? PAD_A : 0;
			}
			seenTime = 0;
		} else {
			VectorSubtract( to, eye, dir );
			dir[2] = 0;
			vectoangles( dir, angles );
			angles[PITCH] = 0;
			walk = AngleSubtract( angles[YAW], view[YAW] );
			if ( best > 130 && ( seenTime > 0 || fabs( walk ) < 35 ) ) {
				/* in small steps where it is narrow */
				if ( fabs( walk ) > 12 && !( jump && left < 45 ) && ( straight || seenTime <= 0 ) && ( straight || sqrt( dir[0] * dir[0] + dir[1] * dir[1] ) < 60 ) ) {
					walk = 180;
				} else {
					pad |= more | ( fabs( walk ) < 67 ? PAD_UP : fabs( walk ) > 113 ? PAD_DOWN : 0 );
				}
				pad |= fabs( walk ) < 23 || fabs( walk ) > 157 ? 0 : walk > 0 ? PAD_LEFT : PAD_RIGHT;
			}
			stillTime = Distance( last, ps->origin ) < ms * 0.04f && best > 130 ? stillTime + ms : stillTime > ms * 2 ? stillTime - ms * 2 : 0;
			crouch = stillTime > 300 && aimTime % 8000 > 5000 ? 1500 : crouch > 0 ? crouch - ms : 0;    /* a low place */
			pad |= crouch > 0 ? PAD_Y : 0;
			if ( stillTime > 500 ) {        /* a door, a step, a corner */
				int k = aimTime / 250 % 6;
				pad |= k == 0 || k == 2 ? PAD_A : k == 4 ? PAD_X : k == 3 ? PAD_LEFT | PAD_R : k == 5 ? PAD_RIGHT | PAD_R : k == 1 && straight ? PAD_X : 0;
			}
		}
		if ( aimTime / 15000 != ( aimTime - ms ) / 15000 ) {
			printf( "[TOUR] %d s: at %.0f %.0f %.0f, to %.0f %.0f, still %d, enemy %d at %.0f, weapon %d with %d + %d, health %d\n", ( cls.realtime - mapTime ) / 1000,
					ps->origin[0], ps->origin[1], ps->origin[2], to[0], to[1], stillTime, found, best, ps->weapon,
					ps->ammoclip[ps->weapon], ps->ammo[ps->weapon], ps->stats[STAT_HEALTH] );
			for ( i = 1; i < 64; i++ ) {
				const sharedEntity_t *e = SV_GentityNum( i );
				if ( e->r.linked && e->s.eType == ET_PLAYER ) {
					printf( "[TOUR]   %d: kind %d at %.0f %.0f %.0f%s\n", i, e->s.aiChar, e->r.currentOrigin[0], e->r.currentOrigin[1], e->r.currentOrigin[2],
							e->s.eFlags & EF_DEAD ? " dead" : "" );
				}
			}
		}
		if ( left < ( jump ? 24 : straight ? 12 : 36 ) && !use || pressed > 1500 || aimTime > 90000 ) {
			printf( "[TOUR] %d s: %s %.0f %.0f %.0f after %d s, health %d%s\n", ( cls.realtime - mapTime ) / 1000, use ? "use" : "go",
					aim[0], aim[1], aim[2], aimTime / 1000, ps->stats[STAT_HEALTH], aimTime > 90000 ? va( " NOT REACHED, at %.0f %.0f %.0f",
					ps->origin[0], ps->origin[1], ps->origin[2] ) : "" );
			jumping = jump ? 250 : 0;
			nextAim();
		}
	} else if ( now < places ) {       /* where to walk, whatever it looks at */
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
	pad |= jumping > 0 ? PAD_X : 0;
	jumping -= ms;
	VectorCopy( ps->origin, last );
	d = ms * ( seenTime > 0 ? 0.22f : 0.14f );
	view[YAW] = turn( view[YAW], angles[YAW], d );
	view[PITCH] = turn( view[PITCH], angles[PITCH], d );
	for ( i = 0; i < 2; i++ ) {
		cl.viewangles[i] = AngleNormalize180( view[i] - SHORT2ANGLE( ps->delta_angles[i] ) );
	}
	rt_padTest = pad;
}
