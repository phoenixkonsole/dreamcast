/*
 * Split screen (see qcommon/split.h) and what is on the screen besides the world: a status display, a
 * menu for team, class and weapon and the list of players, all small enough for a quarter of a
 * television and controlled with a controller. The original limbo menu wants a mouse and many
 * pictures. GPL-3.0-or-later, like the engine.
 */
#include "cg_local.h"

cg_t cgViews[MAX_SPLIT];
cg_t *cgv = cgViews;
int cgView;
static int frameCount;
static int views = 1;                   /* players that have a playerState in cg.snap */
static struct { int row, team, cls, weapon, spawn, objective, scores, seen, kit, ready; } menus[MAX_SPLIT];

void CG_SplitView( int n ) {
	cgView = n;
	rtSplit.view = n;
	cgv = &cgViews[n];
}
int CG_SplitFrame( void ) { return ++frameCount; }

/* is this one of the players in front of the screen, and not the one of this view? */
qboolean CG_SplitOther( int number ) {
	return views > 1 && number < views && number != cg.snap->ps.clientNum;
}
/* has this player its own view, which plays its events at the time they are predicted? */
qboolean CG_SplitPredicts( int number ) {
	int n;
	if ( views < 2 || number >= views ) {
		return qfalse;
	}
	for ( n = 0; n < views; n++ ) {
		if ( cgViews[n].snap && cgViews[n].snap->ps.clientNum == number && !( cgViews[n].snap->ps.pm_flags & PMF_FOLLOW ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

void CG_SplitRect( int n, int *x, int *y, int *w, int *h ) {
	int W = cgs.glconfig.vidWidth, H = cgs.glconfig.vidHeight;
	*x = *y = 0;
	*w = W;
	*h = H;
	if ( views > 1 ) {
		*h = H / 2;
		if ( views == 2 ) {
			*y = n * *h;
		} else {
			*w = W / 2;
			*x = ( n & 1 ) * *w;
			*y = ( n >> 1 ) * *h;
		}
	}
}

/* ---- snapshots: player 1 .. 3 share everything of player 0 but the playerState */

/* what comes from the server for all players alike */
static void share( cg_t *to ) {
	const cg_t *from = &cgViews[0];
#define S( m ) memcpy( &to->m, &from->m, sizeof( to->m ) )
	S( intermissionStarted ); S( warmup ); S( numScores ); S( scores ); S( teamScores ); S( teamPlayers ); S( teamFirstBlood );
	S( teamWonRounds ); S( spawnPoints ); S( spawnCoordsUntransformed ); S( spawnCoords ); S( spawnTeams ); S( spawnTeams_old );
	S( spawnTeams_changeTime ); S( spawnPlayerCounts ); S( spawnCount ); S( ltChargeTime ); S( soldierChargeTime );
	S( engineerChargeTime ); S( medicChargeTime ); S( covertopsChargeTime ); S( fireTeams ); S( serverRespawning );
	S( numOIDtriggers2 ); S( xhairColor ); S( xhairColorAlt );
#undef S
}

static void newView( int n ) {
	cg_t *v = &cgViews[n];
	*v = cgViews[0];
	v->clientNum = n;
	v->refdef_current = &v->refdef;
	v->snap = v->nextSnap = NULL;
	v->validPPS = qfalse;
	v->weaponSelect = 0;
	v->centerPrintTime = v->fadeRate = v->damageTime = v->oidPrintTime = 0;
	v->zoomedBinoc = v->zoomedScope = v->zoomTime = v->zoomval = 0;
	v->renderingThirdPerson = qfalse;
	v->eventSequence = v->backupStateTop = v->backupStateTail = 0;
	v->showScores = v->scoreBoardShowing = qfalse;
	v->crosshairClientTime = v->cursorHintTime = 0;
	v->statsWindow = v->topshotsWindow = v->motdWindow = v->windowCurrent = NULL;
	memset( v->viewDamage, 0, sizeof( v->viewDamage ) );
	memset( &v->pmext, 0, sizeof( v->pmext ) );
	memset( &v->predictedPlayerEntity, 0, sizeof( v->predictedPlayerEntity ) );
	memset( v->predictableEvents, 0, sizeof( v->predictableEvents ) );
	memset( &menus[n], 0, sizeof( menus[n] ) );
}

/* the snapshot just read into view 0, also for the others. Players come and go here. */
void CG_SplitReadSnapshot( int number, snapshot_t *snap ) {
	int n, slot = snap - cgViews[0].activeSnapshots;
	for ( n = 1; n < rtSplit.players; n++ ) {
		snapshot_t *s = &cgViews[n].activeSnapshots[slot];
		playerState_t ps;
		if ( !SV_SplitPlayerState( n, number, &ps ) ) {
			break;
		}
		if ( n >= views ) {
			newView( n );
			views = n + 1;
		}
		*s = *snap;
		s->ps = ps;
	}
	views = n;
}
void CG_SplitInitialSnapshot( void ) {
	int n;
	for ( n = 1; n < views; n++ ) {
		CG_SplitView( n );
		cg.snap = &cg.activeSnapshots[cgViews[0].snap - cgViews[0].activeSnapshots];
		cg.time = cgViews[0].time;
		CG_Respawn( qfalse );
	}
	CG_SplitView( 0 );
}
void CG_SplitNextSnap( void ) {
	int n, slot = cgViews[0].nextSnap - cgViews[0].activeSnapshots;
	for ( n = 1; n < views; n++ ) {
		cg_t *v = &cgViews[n];
		v->nextSnap = &v->activeSnapshots[slot];
		v->nextFrameTeleport = !v->snap || ( ( v->nextSnap->ps.eFlags ^ v->snap->ps.eFlags ) & EF_TELEPORT_BIT )
							   || v->nextSnap->ps.clientNum != v->snap->ps.clientNum
							   || ( ( v->nextSnap->snapFlags ^ v->snap->snapFlags ) & SNAPFLAG_SERVERCOUNT );
	}
}
void CG_SplitTransition( void ) {
	int n;
	for ( n = 1; n < views; n++ ) {
		snapshot_t *old;
		qboolean first;
		CG_SplitView( n );
		share( &cg );
		cg.time = cgViews[0].time;
		old = cg.snap;
		first = !old;
		if ( !cg.nextSnap ) {
			continue;
		}
		cg.snap = cg.nextSnap;
		cg.nextSnap = NULL;
		cg.xp = cg.snap->ps.stats[STAT_XP];
		if ( first ) {
			CG_Respawn( qfalse );
			continue;
		}
		if ( ( cg.snap->ps.eFlags ^ old->ps.eFlags ) & EF_TELEPORT_BIT ) {
			cg.thisFrameTeleport = qtrue;
		}
		if ( ( cg.snap->ps.pm_flags & PMF_FOLLOW ) || cg_nopredict.integer ) {
			CG_TransitionPlayerState( &cg.snap->ps, &old->ps );
		}
	}
	CG_SplitView( 0 );
}
void CG_SplitMapRestart( void ) {
	int n;
	for ( n = 1; n < views; n++ ) {
		cg_t *v = &cgViews[n];
		share( v );
		memset( v->lastWeapSelInBank, 0, sizeof( v->lastWeapSelInBank ) );
		memset( &v->pmext, 0, sizeof( v->pmext ) );
		v->pmext.bAutoReload = cgViews[0].pmext.bAutoReload;
		v->centerPrintTime = v->cursorHintFade = 0;
		v->zoomedBinoc = v->zoomedScope = v->zoomTime = v->zoomval = 0;
		v->v_dmg_time = v->v_noFireTime = v->v_fireTime = 0;
		v->mapRestart = qtrue;
	}
}

/* the commands of the server for one player only */
void CG_SplitServerCommands( void ) {
	const char *s;
	while ( ( s = SV_SplitServerCommand( cgView ) ) != NULL ) {
		char name[32], *c;
		int n = 0;
		while ( s[n] && s[n] != ' ' && n < 31 ) {
			name[n] = s[n];
			n++;
		}
		name[n] = 0;
		if ( !strcmp( name, "cp" ) && ( s = strchr( s, '"' ) ) ) {
			char text[256];
			Q_strncpyz( text, s + 1, sizeof( text ) );
			if ( ( c = strchr( text, '"' ) ) ) {
				*c = 0;
			}
			CG_CenterPrint( CG_LocalizeServerCommand( text ), 0, 0 );
		} else if ( !strcmp( name, "reqforcespawn" ) ) {
			trap_SendClientCommand( "forcetapout" );
		}
	}
}

/* an obituary has been read by view 0: tell the others if they are part of it */
void CG_SplitObituary( int target, int attacker ) {
	int n;
	for ( n = 0; n < views; n++ ) {
		cg_t *old = cgv;
		if ( n == cgView || !cgViews[n].snap || target == attacker ) {
			continue;
		}
		if ( cgViews[n].snap->ps.clientNum == attacker || cgViews[n].snap->ps.clientNum == target ) {
			cgv = &cgViews[n];
			if ( cg.snap->ps.clientNum == attacker && target < MAX_CLIENTS ) {
				CG_CenterPrint( va( "You killed %s", cgs.clientinfo[target].name ), 0, 0 );
			} else if ( attacker < MAX_CLIENTS ) {
				CG_CenterPrint( va( "Killed by %s", cgs.clientinfo[attacker].name ), 0, 0 );
			}
			cgv = old;
		}
	}
}

int CG_SplitViews( void ) {
	int n = 1;
	while ( n < views && cgViews[n].snap ) {       // a new one has to wait for its second snapshot
		n++;
	}
	return n;
}

/* ---- drawing, in pixels of a 640x480 screen, relative to the view */
static int vx, vy, vw, vh;
#define SMALL ( views > 1 )
static void rect( float x, float y, float w, float h, const vec4_t c ) {
	trap_R_SetColor( c );
	trap_R_DrawStretchPic( ( vx + x ) * cgs.glconfig.vidWidth / 640, ( vy + y ) * cgs.glconfig.vidHeight / 480,
						   w * cgs.glconfig.vidWidth / 640, h * cgs.glconfig.vidHeight / 480, 0, 0, 0, 1, cgs.media.whiteShader );
}
static int length( const char *s ) {
	int n = 0;
	while ( *s ) {
		if ( Q_IsColorString( s ) ) {
			s += 2;
		} else {
			n++;
			s++;
		}
	}
	return n;
}
static void text( float x, float y, float size, const vec4_t c, const char *s, int max ) {
	int pass, n;
	float w = size * 0.8f;
	for ( pass = 0; pass < 2; pass++ ) {        /* first the shadow */
		const char *p = s;
		vec4_t color;
		float at = x + ( pass ? 0 : 1 );
		Vector4Set( color, 0, 0, 0, c[3] );
		trap_R_SetColor( pass ? c : color );
		for ( n = 0; *p && n < max; ) {
			int ch = *p & 255;
			if ( Q_IsColorString( p ) ) {
				if ( pass ) {
					if ( p[1] == COLOR_NULL ) {
						memcpy( color, c, sizeof( color ) );
					} else {
						memcpy( color, g_color_table[ColorIndex( p[1] )], sizeof( color ) );
					}
					color[3] = c[3];
					trap_R_SetColor( color );
				}
				p += 2;
				continue;
			}
			if ( ch != ' ' ) {
				trap_R_DrawStretchPic( ( vx + at ) * cgs.glconfig.vidWidth / 640, ( vy + y + ( pass ? 0 : 1 ) ) * cgs.glconfig.vidHeight / 480,
									   w * cgs.glconfig.vidWidth / 640, size * cgs.glconfig.vidHeight / 480,
									   ( ch & 15 ) / 16.0f, ( ch >> 4 ) / 16.0f, ( ( ch & 15 ) + 1 ) / 16.0f, ( ( ch >> 4 ) + 1 ) / 16.0f,
									   cgs.media.charsetShader );
			}
			at += w;
			p++;
			n++;
		}
	}
}
static void centered( float y, float size, const vec4_t c, const char *s ) {
	int n = length( s ), most = vw / ( size * 0.8f );
	text( ( vw - ( n < most ? n : most ) * size * 0.8f ) / 2, y, size, c, s, most );
}
/* the levels write * for a new line */
#define NEWLINE( c ) ( ( c ) == '\n' || ( c ) == '*' )
/* several lines, breaks at blanks; returns the height */
static float block( float y, float size, const vec4_t c, const char *s, qboolean middle, float left, float width ) {
	int most = width / ( size * 0.8f ), at = 0, lines = 0;
	char line[128];
	most = most > 100 ? 100 : most;
	while ( s[at] && lines < 8 ) {
		int n = 0, seen = 0, last = 0;
		while ( s[at + n] && !NEWLINE( s[at + n] ) && seen < most && n < 126 ) {
			if ( Q_IsColorString( s + at + n ) ) {
				n += 2;
				continue;
			}
			if ( s[at + n] == ' ' ) {
				last = n;
			}
			n++;
			seen++;
		}
		if ( s[at + n] && !NEWLINE( s[at + n] ) && s[at + n] != ' ' && last ) {
			n = last;
		}
		memcpy( line, s + at, n );
		line[n] = 0;
		at += n;
		while ( NEWLINE( s[at] ) || s[at] == ' ' ) {
			at++;
		}
		if ( middle ) {
			text( left + ( width - length( line ) * size * 0.8f ) / 2, y, size, c, line, 100 );
		} else {
			text( left, y, size, c, line, 100 );
		}
		y += size + 2;
		lines++;
	}
	return lines * ( size + 2 );
}
static void bar( float x, float y, float w, float h, float part, const vec4_t c ) {
	static const vec4_t back = { 0, 0, 0, 0.5f };
	part = part < 0 ? 0 : part > 1 ? 1 : part;
	rect( x, y, w, h, back );
	rect( x + 1, y + 1, ( w - 2 ) * part, h - 2, c );
}

static const vec4_t white = { 1, 1, 1, 1 }, grey = { 0.7f, 0.7f, 0.7f, 1 }, yellow = { 1, 0.9f, 0.3f, 1 }, red = { 1, 0.25f, 0.2f, 1 },
	green = { 0.4f, 1, 0.4f, 1 }, blue = { 0.45f, 0.65f, 1, 1 }, dark = { 0, 0, 0, 0.65f }, chosen = { 0.9f, 0.55f, 0.1f, 0.55f };

static const char *weaponName( int w ) {
	switch ( w ) {
	case WP_KNIFE: return "Knife";
	case WP_LUGER: case WP_SILENCER: return "Luger";
	case WP_COLT: case WP_SILENCED_COLT: return "Colt";
	case WP_AKIMBO_LUGER: case WP_AKIMBO_SILENCEDLUGER: return "Two Lugers";
	case WP_AKIMBO_COLT: case WP_AKIMBO_SILENCEDCOLT: return "Two Colts";
	case WP_MP40: return "MP 40";
	case WP_THOMPSON: return "Thompson";
	case WP_STEN: return "Sten";
	case WP_FG42: case WP_FG42SCOPE: return "FG 42";
	case WP_KAR98: case WP_K43: case WP_K43_SCOPE: return "K43 rifle";
	case WP_CARBINE: case WP_GARAND: case WP_GARAND_SCOPE: return "Garand";
	case WP_GPG40: case WP_M7: return "Rifle grenade";
	case WP_MOBILE_MG42: case WP_MOBILE_MG42_SET: return "MG 42";
	case WP_FLAMETHROWER: return "Flamethrower";
	case WP_PANZERFAUST: return "Panzerfaust";
	case WP_MORTAR: case WP_MORTAR_SET: return "Mortar";
	case WP_GRENADE_LAUNCHER: case WP_GRENADE_PINEAPPLE: return "Grenade";
	case WP_PLIERS: return "Pliers";
	case WP_DYNAMITE: return "Dynamite";
	case WP_LANDMINE: return "Landmine";
	case WP_MEDKIT: return "Medkits";
	case WP_MEDIC_SYRINGE: return "Syringe";
	case WP_MEDIC_ADRENALINE: return "Adrenaline";
	case WP_AMMO: return "Ammo packs";
	case WP_BINOCULARS: return "Binoculars";
	case WP_SMOKE_MARKER: return "Smoke marker";
	case WP_SMOKE_BOMB: return "Smoke";
	case WP_SATCHEL: return "Satchel charge";
	case WP_SATCHEL_DET: return "Detonator";
	}
	return "";
}
static const char *hint( int icon ) {
	switch ( icon ) {
	case HINT_DOOR: case HINT_DOOR_ROTATING: return "Open";
	case HINT_DOOR_LOCKED: case HINT_DOOR_ROTATING_LOCKED: return "Locked";
	case HINT_ACTIVATE: case HINT_BUTTON: return "Use";
	case HINT_MG42: return "Machine gun";
	case HINT_BREAKABLE_DYNAMITE: return "Needs dynamite";
	case HINT_BREAKABLE: return "Can be destroyed";
	case HINT_HEALTH: return "Health";
	case HINT_AMMO: return "Ammunition";
	case HINT_WEAPON: return "Weapon";
	case HINT_BUILD: case HINT_CONSTRUCTIBLE: return "Build with pliers";
	case HINT_DISARM: return "Disarm with pliers";
	case HINT_DYNAMITE: return "Plant dynamite";
	case HINT_REVIVE: return "Revive with syringe";
	case HINT_UNIFORM: return "Take uniform";
	case HINT_LANDMINE: return "Landmine";
	case HINT_TANK: return "Tank";
	case HINT_SATCHELCHARGE: return "Satchel charge";
	case HINT_LADDER: return "Ladder";
	}
	return NULL;
}

/* one blade of a cross */
static void crosshair( void ) {
	float gap = 4 + cg.snap->ps.aimSpreadScale / 255.0f * 14, l = SMALL ? 5 : 7;
	float x = vw / 2, y = vh / 2;
	const float *c = cg.crosshairClientTime == cg.time && cg.crosshairClientNum < MAX_CLIENTS
					 && cgs.clientinfo[cg.crosshairClientNum].infoValid
					 && cgs.clientinfo[cg.crosshairClientNum].team != cgs.clientinfo[cg.clientNum].team ? red : white;
	rect( x - gap - l, y - 1, l, 2, c );
	rect( x + gap, y - 1, l, 2, c );
	rect( x - 1, y - gap - l, 2, l, c );
	rect( x - 1, y + gap, 2, l, c );
}
/* what a scope or field glass shows: black around a circle, in the middle of any shape of view */
static void scope( void ) {
	static const vec4_t black = { 0, 0, 0, 1 };
	float s = vh, x = ( vw - s ) / 2;
	int i;
	rect( 0, 0, x, vh, black );
	rect( x + s, 0, vw - x - s, vh, black );
	for ( i = 0; i < 24; i++ ) {                /* the circle, in steps */
		float y0 = i * s / 24, m = ( i + 0.5f ) / 12 - 1, half = sqrt( 1 - m * m ) * s / 2;
		rect( x, y0, s / 2 - half, s / 24 + 1, black );
		rect( x + s / 2 + half, y0, s / 2 - half, s / 24 + 1, black );
	}
	rect( x, vh / 2, s, 1, black );
	rect( vw / 2, 0, 1, s, black );
}

static float chargePart( void ) {
	int team = cg.snap->ps.persistant[PERS_TEAM] - 1, time = 0;
	if ( team < 0 || team > 1 ) {
		return -1;
	}
	switch ( cg.snap->ps.stats[STAT_PLAYER_CLASS] ) {
	case PC_ENGINEER: time = cg.engineerChargeTime[team]; break;
	case PC_MEDIC: time = cg.medicChargeTime[team]; break;
	case PC_FIELDOPS: time = cg.ltChargeTime[team]; break;
	case PC_COVERTOPS: time = cg.covertopsChargeTime[team]; break;
	default: time = cg.soldierChargeTime[team]; break;
	}
	return time > 0 ? ( cg.time - cg.snap->ps.classWeaponTime ) / (float)time : -1;
}

static void crosshairName( void ) {
	trace_t t;
	vec3_t end;
	const clientInfo_t *who, *me = &cgs.clientinfo[cg.snap->ps.clientNum];
	VectorMA( cg.refdef.vieworg, 4096, cg.refdef.viewaxis[0], end );
	CG_Trace( &t, cg.refdef.vieworg, NULL, NULL, end, cg.snap->ps.clientNum, CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_ITEM );
	cg.identifyClientRequest = -1;
	if ( t.entityNum < MAX_CLIENTS ) {
		cg.crosshairClientNum = cg.identifyClientRequest = t.entityNum;
		cg.crosshairClientTime = cg.time;
	}
	if ( cg.crosshairClientTime + 500 < cg.time || cg.crosshairClientNum >= MAX_CLIENTS || !cg.crosshairClientTime ) {
		return;
	}
	who = &cgs.clientinfo[cg.crosshairClientNum];
	if ( who->infoValid && ( who->team == me->team || me->team == TEAM_SPECTATOR ) ) {
		int health = cg.crosshairClientNum == cg.snap->ps.identifyClient ? cg.snap->ps.identifyClientHealth : who->health;
		centered( vh / 2 + 24, SMALL ? 9 : 12, white, va( "%s", who->name ) );
		bar( vw / 2 - 25, vh / 2 + 36, 50, 5, health / 100.0f, green );
	}
}

static void status( void ) {
	const playerState_t *ps = &cg.snap->ps;
	int size = SMALL ? 14 : 20, left = SMALL ? 14 : 32, bottom = vh - ( SMALL ? 10 : 28 );
	int w = ps->weapon, clip, reserve;
	float part = ps->stats[STAT_MAX_HEALTH] > 0 ? ps->stats[STAT_HEALTH] / (float)ps->stats[STAT_MAX_HEALTH] : 0;
	const char *s;

	text( left, bottom - size, size, part < 0.3f ? red : part < 0.6f ? yellow : white, va( "+%i", ps->stats[STAT_HEALTH] ), 8 );
	bar( left, bottom - size - 8, 60, 5, cg.pmext.sprintTime / (float)SPRINTTIME, blue );
	part = chargePart();
	if ( part >= 0 ) {
		bar( left, bottom - size - 14, 60, 5, part, part >= 1 ? green : yellow );
	}
	text( left, bottom - size - 26, 9, grey, BG_ClassnameForNumber( ps->stats[STAT_PLAYER_CLASS] ), 12 );

	if ( ps->weapAnim >= 0 && w > WP_NONE && w < WP_NUM_WEAPONS ) {
		clip = ps->ammoclip[BG_FindClipForWeapon( w )];
		reserve = ps->ammo[BG_FindAmmoForWeapon( w )];
		if ( BG_IsAkimboWeapon( w ) ) {
			clip += ps->ammoclip[BG_FindClipForWeapon( BG_AkimboSidearm( w ) )];
		}
		s = "";
		switch ( w ) {
		case WP_KNIFE: case WP_PLIERS: case WP_BINOCULARS: case WP_MEDKIT: case WP_AMMO: case WP_SMOKE_MARKER: case WP_DYNAMITE:
		case WP_SATCHEL: case WP_SATCHEL_DET: case WP_LANDMINE: case WP_SMOKE_BOMB: case WP_MEDIC_ADRENALINE:
			break;
		case WP_GRENADE_LAUNCHER: case WP_GRENADE_PINEAPPLE: case WP_MEDIC_SYRINGE: case WP_FLAMETHROWER:
			s = va( "%i", clip );
			break;
		case WP_PANZERFAUST: case WP_GPG40: case WP_M7: case WP_MORTAR: case WP_MORTAR_SET:
			s = va( "%i", clip + reserve );
			break;
		default:
			s = va( "%i/%i", clip, reserve );
		}
		text( vw - left - length( s ) * size * 0.8f, bottom - size, size, clip ? white : red, s, 10 );
		s = weaponName( w );
		text( vw - left - length( s ) * 9 * 0.8f, bottom - size - 12, 9, grey, s, 16 );
		if ( ps->curWeapHeat ) {
			bar( vw - left - 60, bottom - size - 19, 60, 5, ps->curWeapHeat / 255.0f, red );
		}
	}
	if ( ps->powerups[PW_REDFLAG] || ps->powerups[PW_BLUEFLAG] ) {
		centered( vh - ( SMALL ? 40 : 70 ), SMALL ? 9 : 12, yellow, "You carry the objective" );
	}
	CG_CheckForCursorHints();
	if ( cg.cursorHintTime + 200 > cg.time && ( s = hint( cg.cursorHintIcon ) ) != NULL ) {
		centered( vh / 2 + 50, SMALL ? 9 : 12, yellow, s );
		if ( cg.cursorHintValue > 0 ) {
			bar( vw / 2 - 40, vh / 2 + 62, 80, 6, cg.cursorHintValue / 255.0f, yellow );
		}
	}
}

static void timeLeft( void ) {
	int msec = cgs.timelimit * 60000.0f - ( cg.time - cgs.levelStartTime ), team = cg.snap->ps.persistant[PERS_TEAM];
	const char *s = "";
	if ( cgs.gamestate != GS_PLAYING ) {
		s = cg.warmup > cg.time ? va( "^3Starts in %i", ( cg.warmup - cg.time ) / 1000 + 1 ) : "^3Warmup";
	} else if ( msec > 0 ) {
		s = va( "%i:%02i", msec / 60000, msec / 1000 % 60 );
	}
	if ( ( team == TEAM_AXIS || team == TEAM_ALLIES ) && cgs.gamestate == GS_PLAYING ) {
		s = va( "%s  ^3+%i", s, CG_CalculateReinfTime( qfalse ) );
	}
	centered( SMALL ? 8 : 22, SMALL ? 9 : 12, white, s );
}

static void damage( void ) {
	int i;
	for ( i = 0; i < MAX_VIEWDAMAGE; i++ ) {
		const viewDamage_t *d = &cg.viewDamage[i];
		if ( d->damageTime && cg.time - d->damageTime >= 0 && cg.time - d->damageTime < d->damageDuration ) {
			vec4_t c;
			float x = d->damageX, y = d->damageY, f = 1 - ( cg.time - d->damageTime ) / (float)d->damageDuration;
			Vector4Set( c, 0.8f, 0, 0, 0.5f * f );
			if ( fabs( x ) >= fabs( y ) ) {
				rect( x > 0 ? 0 : vw - 12, 0, 12, vh, c );      /* the side the bullet came from */
			}
			if ( fabs( y ) >= fabs( x ) ) {
				rect( 0, y > 0 ? 0 : vh - 10, vw, 10, c );
			}
		}
	}
}

/* ---- the list of players */
static void scoreboard( void ) {
	static const int teams[3] = { TEAM_AXIS, TEAM_ALLIES, TEAM_SPECTATOR };
	static const char *names[3] = { "Axis", "Allies", "Spectators" };
	int t, i, y = SMALL ? 24 : 60, size = SMALL ? 9 : 12, x = SMALL ? 16 : 100, w = vw - 2 * x;
	if ( cg.scoresRequestTime + 2000 < cg.time ) {
		cg.scoresRequestTime = cg.time;
		cgViews[0].scoresRequestTime = cg.time;
		if ( cgView == 0 ) {
			trap_SendClientCommand( "score" );
		}
	}
	rect( x - 8, y - 6, w + 16, vh - 2 * y + 12, dark );
	text( x + w - 14 * size * 0.8f, y, size, grey, "XP      Class", 20 );
	for ( t = 0; t < 3; t++ ) {
		text( x, y, size, t == 0 ? red : t == 1 ? blue : grey, names[t], 20 );
		y += size + 3;
		for ( i = 0; i < MAX_CLIENTS; i++ ) {
			const clientInfo_t *c = &cgs.clientinfo[i];
			if ( c->infoValid && c->team == teams[t] ) {
				text( x + 10, y, size, i == cg.clientNum ? yellow : white, c->name, 16 );
				if ( t < 2 ) {
					int xp = 0, k;
					for ( k = 0; k < cg.numScores; k++ ) {
						if ( cg.scores[k].client == i ) {
							xp = cg.scores[k].score;
						}
					}
					text( x + w - 14 * size * 0.8f, y, size, white, va( "%-5i %s", xp, BG_ClassnameForNumber( c->cls ) ), 16 );
				}
				y += size + 2;
			}
		}
		y += 4;
	}
}

/* ---- the menu */
enum { ROW_TEAM, ROW_CLASS, ROW_WEAPON, ROW_SPAWN, ROW_OBJECTIVE, ROW_PLAY, ROW_LEAVE, ROWS };

static int weaponOf( int team, int cls, int n, int *count ) {
	const bg_playerclass_t *info = BG_GetPlayerClassInfo( team, cls );
	int i;
	for ( i = 0; i < MAX_WEAPS_PER_CLASS && info->classWeapons[i]; i++ ) {
	}
	if ( count ) {
		*count = i;
	}
	return info->classWeapons[n < i ? n : 0];
}
static void openMenu( int n ) {
	const clientInfo_t *me = &cgs.clientinfo[cg.clientNum];
	menus[n].team = me->team == TEAM_AXIS || me->team == TEAM_ALLIES ? me->team : n & 1 ? TEAM_ALLIES : TEAM_AXIS;
	if ( me->team == TEAM_AXIS || me->team == TEAM_ALLIES ) {
		menus[n].cls = me->cls;
	}
	menus[n].row = me->team == menus[n].team ? ROW_PLAY : ROW_TEAM;
	rtSplit.menu[n] = 1;
}
static void play( int n ) {
	int team = menus[n].team;
	rtSplit.menu[n] = 0;
	if ( team == TEAM_SPECTATOR ) {
		trap_SendClientCommand( "team s 0 0 0" );
		return;
	}
	trap_SendClientCommand( va( "team %s %i %i %i", team == TEAM_AXIS ? "r" : "b", menus[n].cls,
								weaponOf( team, menus[n].cls, menus[n].weapon, NULL ), team == TEAM_AXIS ? WP_LUGER : WP_COLT ) );
	trap_SendClientCommand( va( "setspawnpt %i", menus[n].spawn ) );
}
static int objectives( const char ( **list )[256] ) {
	int n = 0;
	*list = menus[cgView].team == TEAM_AXIS ? cgViews[0].objDescription_Axis : cgViews[0].objDescription_Allied;
	while ( n < MAX_OBJECTIVES && ( *list )[n][0] ) {
		n++;
	}
	return n;
}
static int turn( int v, int step, int count ) { return count > 0 ? ( v + step + count ) % count : 0; }

/* "splitmenu up|down|left|right|ok|back|close|open|kit" for the player of this view */
void CG_SplitMenu_f( void ) {
	const char *what = CG_Argv( 1 );
	int n = cgView, step = 0, count;
	const char ( *list )[256];

	if ( !strcmp( what, "ready" ) ) {           /* the table at the end of a round has been read */
		menus[n].ready = 1;
		trap_SendClientCommand( "imready" );
	} else if ( !strcmp( what, "open" ) ) {
		openMenu( n );
	} else if ( !strcmp( what, "kit" ) ) {      /* straight to what the class gives away */
		static const int kit[NUM_PLAYER_CLASSES][3] = { { WP_GRENADE_LAUNCHER, WP_GRENADE_PINEAPPLE },
			{ WP_MEDIC_SYRINGE, WP_MEDKIT, WP_MEDIC_ADRENALINE }, { WP_PLIERS, WP_DYNAMITE, WP_LANDMINE },
			{ WP_AMMO, WP_SMOKE_MARKER, WP_BINOCULARS }, { WP_SATCHEL, WP_SMOKE_BOMB, WP_BINOCULARS } };
		int cls = cg.snap->ps.stats[STAT_PLAYER_CLASS], i;
		for ( i = 0; i < 3 && cls >= 0 && cls < NUM_PLAYER_CLASSES; i++ ) {
			int w = kit[cls][( menus[n].kit + i ) % 3];
			if ( w && w != cg.weaponSelect && COM_BitCheck( cg.predictedPlayerState.weapons, w ) ) {
				menus[n].kit = ( menus[n].kit + i + 1 ) % 3;
				CG_FinishWeaponChange( cg.weaponSelect, w );
				break;
			}
		}
	} else if ( !strcmp( what, "back" ) || !strcmp( what, "close" ) ) {
		rtSplit.menu[n] = 0;
	} else if ( !strcmp( what, "up" ) ) {
		menus[n].row = turn( menus[n].row, -1, ROWS );
	} else if ( !strcmp( what, "down" ) ) {
		menus[n].row = turn( menus[n].row, 1, ROWS );
	} else if ( !strcmp( what, "left" ) ) {
		step = -1;
	} else if ( !strcmp( what, "right" ) ) {
		step = 1;
	} else if ( !strcmp( what, "ok" ) ) {
		if ( menus[n].row == ROW_LEAVE ) {
			rtSplit.menu[n] = 0;
			if ( n ) {
				if ( n == views - 1 ) {
					CG_SplitView( 0 );
					trap_SendConsoleCommand( "splitleave\n" );
					CG_SplitView( n );
				} else {
					trap_SendClientCommand( "team s 0 0 0" );
				}
			} else {
				trap_UI_Popup( UIMENU_INGAME );
			}
		} else if ( menus[n].row <= ROW_PLAY ) {
			play( n );
		}
	}
	if ( step ) {
		switch ( menus[n].row ) {
		case ROW_TEAM:
			menus[n].team = TEAM_AXIS + turn( menus[n].team - TEAM_AXIS, step, 3 );
			menus[n].weapon = menus[n].objective = 0;
			break;
		case ROW_CLASS:
			menus[n].cls = turn( menus[n].cls, step, NUM_PLAYER_CLASSES );
			menus[n].weapon = 0;
			break;
		case ROW_WEAPON:
			if ( menus[n].team != TEAM_SPECTATOR ) {
				weaponOf( menus[n].team, menus[n].cls, 0, &count );
				menus[n].weapon = turn( menus[n].weapon, step, count );
			}
			break;
		case ROW_SPAWN:
			menus[n].spawn = turn( menus[n].spawn, step, cg.spawnCount > 0 ? cg.spawnCount : 1 );
			break;
		case ROW_OBJECTIVE:
			menus[n].objective = turn( menus[n].objective, step, objectives( &list ) );
			break;
		}
	}
}
void CG_SplitScores_f( void ) { menus[cgView].scores ^= 1; }

static void drawMenu( void ) {
	int n = cgView, i, size = SMALL ? 9 : 13, h = size + ( SMALL ? 5 : 9 ), x, y, w = SMALL ? 270 : 420, count;
	const char *label[ROWS] = { "Team", "Class", "Weapon", "Spawn at", "Objective", "Play", "" };
	const char *value[ROWS] = { "" };
	const char ( *list )[256];
	char spawn[64];
	qboolean playing = menus[n].team != TEAM_SPECTATOR;

	w = w > vw - 16 ? vw - 16 : w;
	x = ( vw - w ) / 2;
	y = SMALL ? 20 : 90;
	rect( x, y, w, h * ROWS + ( SMALL ? 48 : 90 ), dark );
	y += 5;
	value[ROW_TEAM] = menus[n].team == TEAM_AXIS ? "^1Axis" : menus[n].team == TEAM_ALLIES ? "^4Allies" : "Spectator";
	value[ROW_CLASS] = playing ? BG_ClassnameForNumber( menus[n].cls ) : "-";
	value[ROW_WEAPON] = playing ? weaponName( weaponOf( menus[n].team, menus[n].cls, menus[n].weapon, NULL ) ) : "-";
	Q_strncpyz( spawn, menus[n].spawn && menus[n].spawn < cg.spawnCount ? CG_TranslateString( cg.spawnPoints[menus[n].spawn] ) : "Automatic", sizeof( spawn ) );
	value[ROW_SPAWN] = playing ? spawn : "-";
	count = playing ? objectives( &list ) : 0;
	value[ROW_OBJECTIVE] = va( "%i of %i", count ? menus[n].objective + 1 : 0, count );
	value[ROW_PLAY] = value[ROW_LEAVE] = "";
	label[ROW_LEAVE] = n ? "Leave the game" : "Settings, controls, end";
	for ( i = 0; i < ROWS; i++ ) {
		if ( i == menus[n].row ) {
			rect( x + 4, y - 2, w - 8, h - 1, chosen );
		}
		text( x + 10, y, size, i < ROW_PLAY ? grey : white, label[i], 24 );
		text( x + w * 0.4f, y, size, white, i == menus[n].row && i < ROW_PLAY ? va( "< %s >", value[i] ) : value[i], w * 0.6f / ( size * 0.8f ) );
		y += h;
	}
	if ( count ) {
		block( y + 4, SMALL ? 7 : 10, grey, CG_TranslateString( list[menus[n].objective] ), qfalse, x + 10, w - 20 );
	}
}

static void messages( void ) {
	const playerState_t *ps = &cg.snap->ps;
	int size = SMALL ? 9 : 12, y = SMALL ? 24 : 60;
	const clientInfo_t *me = &cgs.clientinfo[cg.clientNum];
	if ( cg.centerPrintTime ) {
		float *c = CG_FadeColor( cg.centerPrintTime, 1000 * cg_centertime.value );
		if ( c ) {
			y += block( y, size, c, cg.centerPrint, qtrue, 10, vw - 20 );
		} else {
			cg.centerPrintTime = cg.centerPrintPriority = 0;
		}
	}
	if ( me->team == TEAM_SPECTATOR ) {
		centered( vh - ( SMALL ? 26 : 60 ), size, yellow, "START: choose a team" );
	} else if ( ps->pm_flags & PMF_LIMBO ) {
		centered( vh - ( SMALL ? 26 : 60 ), size, yellow, va( "Reinforcements in %i s", CG_CalculateReinfTime( qfalse ) ) );
	} else if ( ps->stats[STAT_HEALTH] <= 0 && !( ps->pm_flags & PMF_FOLLOW ) ) {
		centered( vh / 2, size, white, "Wounded: wait for a medic" );
		centered( vh / 2 + size + 4, size, white, va( "or X: reinforcements in %i s", CG_CalculateReinfTime( qfalse ) ) );
	}
	if ( ps->pm_flags & PMF_FOLLOW ) {
		centered( vh - ( SMALL ? 40 : 80 ), size, grey, va( "Following %s", cgs.clientinfo[ps->clientNum].name ) );
	}
}

/* everything flat of one view */
void CG_SplitDraw2D( void ) {
	const playerState_t *ps = &cg.snap->ps;
	int x, y, w, h, n = cgView;

	CG_SplitRect( n, &x, &y, &w, &h );
	vx = x * 640 / cgs.glconfig.vidWidth;
	vy = y * 480 / cgs.glconfig.vidHeight;
	vw = w * 640 / cgs.glconfig.vidWidth;
	vh = h * 480 / cgs.glconfig.vidHeight;

	if ( ps->pm_type == PM_INTERMISSION ) {
		const char *s = CG_ConfigString( CS_MULTI_MAPWINNER );
		int winner = atoi( Info_ValueForKey( s, "winner" ) );
		rtSplit.menu[n] = 0;
		scoreboard();
		centered( SMALL ? 8 : 30, SMALL ? 11 : 16, yellow, winner == -1 ? "It is a tie" : winner ? "The Allies have won" : "The Axis has won" );
		centered( vh - ( SMALL ? 14 : 34 ), SMALL ? 9 : 12, white, menus[n].ready ? "Waiting for the others" : "A: go on" );
		trap_R_SetColor( NULL );
		return;
	}
	menus[n].ready = 0;
	if ( !menus[n].seen ) {
		menus[n].seen = 1;
		if ( cgs.clientinfo[cg.clientNum].team == TEAM_SPECTATOR || !cgs.clientinfo[cg.clientNum].infoValid ) {
			openMenu( n );
		}
	}
	if ( cg.fadeRate ) {
		cg.fadeRate = 0;
	}
	if ( ps->stats[STAT_HEALTH] > 0 && ps->persistant[PERS_TEAM] != TEAM_SPECTATOR ) {
		if ( !cg.renderingThirdPerson ) {
			if ( cg.zoomedBinoc || BG_IsScopedWeapon( cg.weaponSelect ) ) {
				scope();
			} else {
				crosshair();
			}
			crosshairName();
		}
		damage();
		status();
	}
	timeLeft();
	if ( menus[n].scores ) {
		scoreboard();
	} else if ( rtSplit.menu[n] ) {
		drawMenu();
	} else {
		messages();
	}
	if ( views > 1 ) {          /* the lines between the views */
		static const vec4_t black = { 0, 0, 0, 1 };
		if ( vy + vh < 480 ) {
			rect( 0, vh - 1, vw, 2, black );
		}
		if ( vx + vw < 640 ) {
			rect( vw - 1, 0, 2, vh, black );
		}
	}
	if ( views == 3 && n == 2 ) {
		static const vec4_t black = { 0, 0, 0, 1 };
		vx = 320;
		rect( 0, 0, 320, 240, black );
		centered( 110, 10, grey, "Press START to join" );
	}
	trap_R_SetColor( NULL );
}
