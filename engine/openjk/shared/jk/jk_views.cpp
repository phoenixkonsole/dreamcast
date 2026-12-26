/* The pictures of up to four players on one screen: the scene is put together once and drawn for
 * each of them. Everybody is seen from behind. Part of cgame, for both games. GPL-2.0-or-later. */
#include "../cgame/cg_local.h"
#include "../cgame/cg_media.h"
#include "../cgame/cg_camera.h"
#include "../game/g_local.h"
#include "../game/g_items.h"
#include "../../shared/jk/jk_split.h"

extern qboolean CG_CalcFOVFromX( float fov_x );
extern int inv_icons[];
extern void cgi_CM_SnapPVS( vec3_t origin, byte *buffer );
extern float CG_ForceSpeedFOV( void );

static struct { float range; vec3_t eye, look, axis[3]; } view[4];

/* parts of the screen: the hardware cuts pictures off at tiles of 32 pixels */
static void rect( int n, int players, int *x, int *y, int *w ) {
	*w = players > 2 ? 320 : 640;
	*x = players > 2 ? ( n & 1 ) * 320 : 0;
	*y = ( players > 2 ? n >> 1 : n ) * 256;
}
#define HEIGHT 224

static void camera( int n, gentity_t *ent ) {
	static const vec3_t mins = { -5, -5, -5 }, maxs = { 5, 5, 5 };
	const centity_t *cent = &cg_entities[ent->s.number];
	const float before = view[n].range;
	vec3_t angles, focus, end, forward;
	trace_t tr;
	float range;
	VectorCopy( n ? jk_view[n] : cg.predicted_player_state.viewangles, angles );
	angles[ROLL] = 0;
	if ( ent->health <= 0 ) {
		angles[PITCH] = 25;
	}
	VectorCopy( cent->lerpOrigin, view[n].look );
	view[n].look[2] += ent->health > 0 ? ent->client->ps.viewheight : 0;
	VectorCopy( view[n].look, focus );
	focus[2] += 14;
	CG_Trace( &tr, view[n].look, mins, maxs, focus, ent->s.number, MASK_SOLID );
	VectorCopy( tr.endpos, focus );
	AngleVectors( angles, forward, NULL, NULL );
	VectorMA( focus, -80, forward, end );
	CG_Trace( &tr, focus, mins, maxs, end, ent->s.number, MASK_SOLID | CONTENTS_PLAYERCLIP );
	range = 80 * tr.fraction;
	if ( before && range > before + cg.frametime * 0.12f ) {        /* back slowly, forward at once */
		range = before + cg.frametime * 0.12f;
	}
	view[n].range = range > 1 ? range : 1;
	VectorMA( focus, -range, forward, view[n].eye );
	AnglesToAxis( angles, view[n].axis );
	VectorCopy( angles, cg.refdefViewAngles );
}

static void bar( float x, float y, float w, float h, int is, int most, const vec4_t color ) {
	static const vec4_t dark = { 0, 0, 0, 0.55f };
	CG_FillRect( x - 1, y - 1, w + 2, h + 2, dark );
	if ( is > 0 && most > 0 ) {
		CG_FillRect( x, y, w * ( is > most ? most : is ) / most, h, color );
	}
}
static void number( int x, int y, int value, const vec4_t color ) {
	cgi_R_Font_DrawString( x, y, va( "%i", value ), color, cgs.media.qhFontSmall, -1, 0.75f );
}
/* a point of the level on the screen */
static qboolean onScreen( const vec3_t point, const refdef_t *rd, float *x, float *y ) {
	vec3_t d;
	float depth;
	VectorSubtract( point, rd->vieworg, d );
	depth = DotProduct( d, rd->viewaxis[0] );
	if ( depth < 1 ) {
		return qfalse;
	}
	*x = rd->x + rd->width * 0.5f * ( 1 - DotProduct( d, rd->viewaxis[1] ) / ( depth * tanf( DEG2RAD( rd->fov_x * 0.5f ) ) ) );
	*y = rd->y + rd->height * 0.5f * ( 1 - DotProduct( d, rd->viewaxis[2] ) / ( depth * tanf( DEG2RAD( rd->fov_y * 0.5f ) ) ) );
	return (qboolean)( *x > rd->x + 8 && *x < rd->x + rd->width - 8 && *y > rd->y + 8 && *y < rd->y + rd->height - 8 );
}
static void aim( gentity_t *ent, int n, const refdef_t *rd ) {
	trace_t tr;
	vec3_t end;
	float x, y;
	if ( ent->client->ps.weapon == WP_SABER || ent->client->ps.weapon == WP_NONE || ent->client->ps.weapon == WP_MELEE ) {
		return;
	}
	VectorMA( view[n].look, 4096, rd->viewaxis[0], end );
	CG_Trace( &tr, view[n].look, vec3_origin, vec3_origin, end, ent->s.number, MASK_SHOT );
	if ( onScreen( tr.endpos, rd, &x, &y ) ) {
		static const vec4_t enemy = { 1, 0.25f, 0.2f, 1 }, other = { 1, 1, 1, 0.8f };
		const gentity_t *hit = tr.entityNum < ENTITYNUM_WORLD ? &g_entities[tr.entityNum] : NULL;
		cgi_R_SetColor( hit && hit->client && hit->health > 0 && ( hit->client->playerTeam == TEAM_ENEMY || JK_FOES( hit, ent ) ) ? enemy : other );
		CG_DrawPic( x - 8, y - 8, 16, 16, cgs.media.crosshairShader[1] );
		cgi_R_SetColor( NULL );
	}
}
static void state( int n, gentity_t *ent, int x, int y, int w ) {
	static const vec4_t red = { 0.85f, 0.12f, 0.1f, 0.85f }, green = { 0.15f, 0.75f, 0.2f, 0.85f }, blue = { 0.25f, 0.45f, 1, 0.85f },
		white = { 1, 1, 1, 1 }, gold = { 1, 0.8f, 0.2f, 1 };
	const playerState_t *ps = &ent->client->ps;
	const int bottom = y + HEIGHT, most = ps->stats[STAT_MAX_HEALTH], power = JK_LocalPower( n ), item = JK_LocalItem( n );
	int right = x + w - 34;
	if ( jk_foes ) {
		cgi_R_Font_DrawString( x + 10, y + 8, va( "%i", JK_Score( n ) ), gold, cgs.media.qhFontSmall, -1, 1 );
	}
	if ( ent->health <= 0 ) {
		return;
	}
	bar( x + 12, bottom - 32, 70, 5, ps->stats[STAT_ARMOR], most, green );
	bar( x + 12, bottom - 24, 70, 5, ent->health, most, red );
	bar( x + 12, bottom - 16, 70, 5, ps->forcePower, ps->forcePowerMax, blue );
	number( x + 87, bottom - 28, ent->health, white );
	if ( ps->weapon > WP_NONE && ps->weapon < WP_NUM_WEAPONS && cg_weapons[ps->weapon].weaponIcon ) {
		CG_DrawPic( right, bottom - 36, 24, 24, cg_weapons[ps->weapon].weaponIcon );
		if ( ps->weapon != WP_SABER && weaponData[ps->weapon].ammoIndex > AMMO_NONE ) {
			number( right - 2, bottom - 50, ps->ammo[weaponData[ps->weapon].ammoIndex], white );
		}
		right -= 28;
	}
	if ( power >= 0 && power < MAX_SHOWPOWERS && ( ps->forcePowersKnown & ( 1 << showPowers[power] ) ) ) {
		CG_DrawPic( right, bottom - 36, 24, 24, force_icons[showPowers[power]] );
		right -= 28;
	}
	if ( item >= 0 && item < INV_MAX && ps->inventory[item] > 0 && inv_icons[item] ) {
		CG_DrawPic( right, bottom - 36, 24, 24, inv_icons[item] );
		number( right - 2, bottom - 50, ps->inventory[item], white );
	}
}

/* effects are left out when they are far away: from everybody */
float JK_ViewDistance( const vec3_t origin ) {
	float d = DistanceSquared( origin, cg.refdef.vieworg );
	int i;
	if ( JK_Split() ) {
		for ( i = 1; i < 4; i++ ) {
			const gentity_t *ent = JK_Local( i );
			if ( ent ) {
				d = Q_min( d, DistanceSquared( origin, ent->currentOrigin ) );
			}
		}
	}
	return d;
}

void JK_DrawViews( void ) {
	const int players = JK_Players();
	static const vec4_t line = { 0, 0, 0, 1 };
	const refdef_t whole = cg.refdef;
	refdef_t seen[4];
	int n, last = 0, x, y, w;
	for ( n = 0; n < players; n++ ) {
		if ( JK_Local( n ) ) {
			last = n;
		}
	}
	for ( n = 0; n < players; n++ ) {
		gentity_t *ent = JK_Local( n );
		rect( n, players, &x, &y, &w );
		if ( !ent ) {
			CG_FillRect( x, y, w, HEIGHT, line );
			continue;
		}
		camera( n, ent );
		cg.refdef.x = x;
		cg.refdef.y = y;
		cg.refdef.width = w;
		cg.refdef.height = HEIGHT;
		VectorCopy( view[n].eye, cg.refdef.vieworg );
		AxisCopy( view[n].axis, cg.refdef.viewaxis );
		CG_CalcFOVFromX( players > 2 ? 85 : 105 );
		cgi_CM_SnapPVS( cg.refdef.vieworg, cg.snap->areamask );
		memcpy( cg.refdef.areamask, cg.snap->areamask, sizeof( cg.refdef.areamask ) );
		cg.refdef.rdflags = ( whole.rdflags & ~RDF_ForceSightOn ) | RDF_DRAWSKYBOX | ( n != last ? RDF_AGAIN : 0 );
#ifndef JK2_MODE
		if ( ent->client->ps.forcePowersActive & ( 1 << FP_SEE ) ) {
			cg.refdef.rdflags |= RDF_ForceSightOn;
		}
#endif
		cgi_R_RenderScene( &cg.refdef );
		seen[n] = cg.refdef;
		JK_Ears( n, players, ent->s.number, cg.refdef.vieworg, cg.refdef.viewaxis );
	}
	for ( n = 0; n < players; n++ ) {
		gentity_t *ent = JK_Local( n );
		if ( ent ) {
			rect( n, players, &x, &y, &w );
			aim( ent, n, &seen[n] );
			state( n, ent, x, y, w );
		}
	}
	CG_FillRect( 0, HEIGHT, 640, 32, line );
	if ( players == 3 ) {
		CG_FillRect( 320, 256, 320, HEIGHT, line );
	}
	if ( players > 2 ) {
		CG_FillRect( 319, 0, 2, 480, line );
	}
	cg.refdef = whole;
	CGCam_DrawWideScreen();
	CG_DrawScrollText();
	CG_DrawCaptionText();
}
