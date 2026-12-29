/* Player 2 at the same console. The game knows one player, entity 0. The other one is a figure of the
 * game like its own companions, but the controller thinks for it, and jk_isLocal makes the rules
 * of movement, sabers and Force treat it like player 1 (JK_WHO in q_shared.h).
 * Part of the game, for Jedi Outcast and Jedi Academy. GPL-2.0-or-later. */
#include "g_local.h"
#include "g_functions.h"
#include "b_local.h"
#include "g_items.h"
#include "wp_saber.h"
#include "../cgame/cg_local.h"
#include "../../shared/jk/jk_split.h"
#include "../../code/qcommon/ojk_saved_game_helper.h"

#define BACK 4000           /* ms until a dead player is back */
#define SAVE 1000           /* ms between two copies of what a player owns */

typedef struct {
	gentity_t *ent;
	qboolean ready, hidden;
	playerState_t alive;            /* what it had when it was last alive */
	int savedAt, diedAt, health, painAt;
	int power, item, score;
} local_t;
static local_t local[JK_PLAYERS];
static int nextTry, away;
typedef struct {                    /* in a saved game */
	int there, score, power, item, health, armor, weapon, weapons, force, ammo[AMMO_MAX], inventory[INV_MAX];
	float origin[3], yaw;
} saved_t;
static saved_t saved[JK_PLAYERS];   /* there: it waits for player 2 to come back */
gentity_t *jk_cmdSelf;

extern void SetNPCGlobals( gentity_t *ent );
extern void ChangeWeapon( gentity_t *ent, int newWeapon );
extern void PM_CheckForceUseButton( gentity_t *ent, usercmd_t *ucmd );
extern void Svcmd_SaberAttackCycle_f( void );
extern void Cmd_UseInventory_f( gentity_t *ent );
extern void ItemUse_Bacta( gentity_t *ent );
extern qboolean PM_AdjustAnglesToGripper( gentity_t *ent, usercmd_t *ucmd );
extern qboolean stop_icarus;
#ifdef JK2_MODE
extern void WP_SaberInitBladeData( gentity_t *ent );
extern void ForceThrow( gentity_t *self, qboolean pull );
extern void NPC_Spawn_Go( gentity_t *ent );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *psWeaponModel );
#else
extern void ForceThrow( gentity_t *self, qboolean pull, qboolean fake );
extern gentity_t *NPC_Spawn_Do( gentity_t *ent, qboolean fullSpawnNow );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *psWeaponModel, int boltNum, int weaponNum );
extern void WP_SaberAddG2SaberModels( gentity_t *ent, int specificSaberNum );
extern void G_RemoveWeaponModels( gentity_t *ent );
#endif

gentity_t *JK_Local( int n ) { return n ? local[n].ent && local[n].ready ? local[n].ent : NULL : &g_entities[0]; }
int JK_LocalPower( int n ) { return n ? local[n].power : cg.forcepowerSelect; }
int JK_LocalItem( int n ) { return n ? local[n].item : cg.inventorySelect; }
int JK_Score( int n ) { return local[n].score; }
qboolean JK_Split( void ) {
	for ( int n = 1; n < JK_PLAYERS; n++ ) {
		if ( JK_Local( n ) ) {
			return (qboolean)!in_camera;
		}
	}
	return qfalse;
}
static qboolean living( int n ) {
	gentity_t *e = JK_Local( n );
	return (qboolean)( e && e->inuse && e->client && e->health > 0 );
}

/* a place for ent beside another player */
static qboolean place( gentity_t *near, gentity_t *ent, vec3_t org ) {
	static const vec3_t mins = { -16, -16, -24 }, maxs = { 16, 16, 40 };
	const int skip = ent ? ent->s.number : ENTITYNUM_NONE;
	trace_t tr;
	vec3_t start, end, dir, angles = { 0, 0, 0 };
	int i, k;
	for ( k = 0; k < 6; k++ ) {
		for ( i = 0; i < 12; i++ ) {         /* not behind: the camera needs room there */
			static const short turn[12] = { 90, -90, 60, -60, 30, -30, 0, 120, -120, 150, -150, 180 };
			angles[YAW] = near->client->ps.viewangles[YAW] + turn[i];
			AngleVectors( angles, dir, NULL, NULL );
			VectorCopy( near->currentOrigin, start );
			start[2] += k & 1 ? 17 : 1;     /* over a step */
			VectorMA( start, 48 + 32 * ( k >> 1 ), dir, end );
			gi.trace( &tr, start, mins, maxs, end, near->s.number, MASK_PLAYERSOLID & ~CONTENTS_BODY, (EG2_Collision)0, 0 );
			if ( tr.startsolid || tr.fraction < 1 ) {
				continue;
			}
			VectorCopy( end, start );
			end[2] -= 96;
			gi.trace( &tr, start, mins, maxs, end, skip, MASK_PLAYERSOLID, (EG2_Collision)0, 0 );
			if ( tr.startsolid || tr.allsolid || tr.fraction == 1 ) {
				continue;
			}
			VectorCopy( tr.endpos, org );
			org[2] += 1;
			return qtrue;
		}
	}
	return qfalse;
}
static void look( gentity_t *ent, int n, float yaw ) {
	vec3_t angles = { 0, 0, 0 };
	angles[YAW] = yaw;
	SetClientViewAngle( ent, angles );
	if ( n ) {
		VectorCopy( angles, jk_view[n] );
	}
}
static void moveTo( gentity_t *ent, int n, gentity_t *near, vec3_t org ) {
	G_SetOrigin( ent, org );
	VectorCopy( org, ent->client->ps.origin );
	VectorCopy( org, ent->s.origin );
	VectorCopy( org, ent->s.origin2 );
	VectorClear( ent->client->ps.velocity );
	ent->client->ps.eFlags ^= EF_TELEPORT_BIT;
	ent->client->ps.groundEntityNum = ENTITYNUM_NONE;
	look( ent, n, near->client->ps.viewangles[YAW] );
	gi.linkentity( ent );
}

/* weapon in hand, whatever was there before */
static void arm( gentity_t *ent, int weapon ) {
#ifdef JK2_MODE
	if ( ent->weaponModel >= 0 && ent->ghoul2.size() ) {
		gi.G2API_RemoveGhoul2Model( ent->ghoul2, ent->weaponModel );
	}
	ent->weaponModel = -1;
#else
	G_RemoveWeaponModels( ent );
#endif
	ent->client->ps.weapon = ent->s.weapon = weapon;
	if ( ent->NPC ) {
		ChangeWeapon( ent, weapon );
	}
	if ( weapon == WP_SABER ) {
#ifdef JK2_MODE
		G_CreateG2AttachedWeaponModel( ent, ent->client->ps.saberModel );
#else
		WP_SaberAddG2SaberModels( ent, -1 );
#endif
	} else if ( weapon != WP_NONE && weaponData[weapon].weaponMdl[0] ) {
#ifdef JK2_MODE
		G_CreateG2AttachedWeaponModel( ent, weaponData[weapon].weaponMdl );
#else
		G_CreateG2AttachedWeaponModel( ent, weaponData[weapon].weaponMdl, ent->handRBolt, 0 );
#endif
	}
	ent->client->ps.weaponstate = WEAPON_READY;
	ent->client->ps.weaponTime = 250;
}
static void saberOff( gentity_t *ent ) {
#ifdef JK2_MODE
	ent->client->ps.saberActive = qfalse;
	ent->client->ps.saberLength = 0;
#else
	ent->client->ps.SaberDeactivate();
#endif
}

/* a new figure becomes player n */
static void equip( gentity_t *ent, int n ) {
	const playerState_t *from = &player->client->ps;
	playerState_t *ps = &ent->client->ps;
	int i;
	ent->client->playerTeam = player->client->playerTeam;
	ent->client->enemyTeam = player->client->enemyTeam;
	ent->client->NPC_class = player->client->NPC_class;
	ent->client->ps.persistant[PERS_TEAM] = player->client->ps.persistant[PERS_TEAM];
	ps->stats[STAT_WEAPONS] = from->stats[STAT_WEAPONS];
	memcpy( ps->ammo, from->ammo, sizeof( ps->ammo ) );
	memcpy( ps->inventory, from->inventory, sizeof( ps->inventory ) );
	ps->forcePowersKnown = from->forcePowersKnown;
	memcpy( ps->forcePowerLevel, from->forcePowerLevel, sizeof( ps->forcePowerLevel ) );
	ps->forcePowerMax = from->forcePowerMax;
	ps->forcePower = from->forcePowerMax;
	ps->saberAnimLevel = from->saberAnimLevel;
	ps->batteryCharge = from->batteryCharge;
	ent->max_health = ent->client->pers.maxHealth = ps->stats[STAT_MAX_HEALTH] = from->stats[STAT_MAX_HEALTH];
	ent->health = ps->stats[STAT_HEALTH] = ps->stats[STAT_MAX_HEALTH];
	ps->stats[STAT_ARMOR] = from->stats[STAT_MAX_HEALTH] / 2;
	ent->clipmask = MASK_PLAYERSOLID;
	ent->contents = CONTENTS_BODY;
	ent->mass = 10;
	ent->client->crouchheight = CROUCH_MAXS_2;
	ent->client->standheight = DEFAULT_MAXS_2;
	ent->e_PainFunc = painF_NULL;
	ent->e_TouchFunc = touchF_NULL;
	ent->e_UseFunc = useF_NULL;
	ent->flags &= ~FL_NOTARGET;
	ent->NPC->scriptFlags |= SCF_DONT_FIRE;
	ent->NPC->aiFlags = 0;
	{
		static const saber_colors_t colors[JK_PLAYERS] = { SABER_BLUE, SABER_GREEN };
#ifdef JK2_MODE
		ps->saberColor = colors[n];
#else
		static const byte tint[JK_PLAYERS][3] = { { 255, 255, 255 }, { 120, 220, 120 } };
		ps->forcePowerRegenRate = from->forcePowerRegenRate;
		ps->forcePowerRegenAmount = from->forcePowerRegenAmount;
		ps->saberStylesKnown = from->saberStylesKnown;
		for ( i = 0; i < 2; i++ ) {
			for ( int k = 0; k < MAX_BLADES; k++ ) {
				ps->saber[i].blade[k].color = colors[n];
			}
		}
		for ( i = 0; i < 3; i++ ) {
			ent->client->renderInfo.customRGBA[i] = tint[n][i];
		}
		ent->client->renderInfo.customRGBA[3] = 255;
#endif
	}
	WP_SaberInitBladeData( ent );
	if ( saved[n].there ) {
		const saved_t *s = &saved[n];
		ent->health = ps->stats[STAT_HEALTH] = s->health;
		ps->stats[STAT_ARMOR] = s->armor;
		ps->stats[STAT_WEAPONS] = s->weapons;
		ps->forcePower = s->force;
		memcpy( ps->ammo, s->ammo, sizeof( ps->ammo ) );
		memcpy( ps->inventory, s->inventory, sizeof( ps->inventory ) );
	}
	arm( ent, saved[n].there ? saved[n].weapon : from->weapon );
	saberOff( ent );
	look( ent, n, player->client->ps.viewangles[YAW] );
	local[n].power = cg.forcepowerSelect;
	local[n].item = INV_BACTA_CANISTER;
	local[n].savedAt = local[n].diedAt = 0;
	local[n].ready = qtrue;
	if ( saved[n].there ) {
		static const vec3_t mins = { -16, -16, -24 }, maxs = { 16, 16, 40 };
		trace_t tr;
		local[n].power = saved[n].power;
		local[n].item = saved[n].item;
		gi.trace( &tr, saved[n].origin, mins, maxs, saved[n].origin, ent->s.number, MASK_PLAYERSOLID, (EG2_Collision)0, 0 );
		if ( !tr.startsolid ) {
			moveTo( ent, n, player, saved[n].origin );
			look( ent, n, saved[n].yaw );
		}
		saved[n].there = 0;
	}
	gi.linkentity( ent );
	printf( "player %i is there\n", n + 1 );
}
static void spawn( int n ) {
	gentity_t *s, *ent = NULL;
	vec3_t org;
	int i;
	for ( i = 0; i < JK_PLAYERS && !( living( i ) && place( JK_Local( i ), NULL, org ) ); i++ );
	if ( i == JK_PLAYERS || !( s = G_Spawn() ) ) {
		return;
	}
	s->classname = "NPC_spawner";
#ifdef JK2_MODE
	s->NPC_type = G_NewString( "Kyle" );
#else
	s->NPC_type = G_NewString( "player" );
#endif
	s->count = 1;
	s->wait = 500;
	s->e_UseFunc = useF_NULL;
	G_SetOrigin( s, org );
	VectorCopy( org, s->s.origin );
	s->s.angles[YAW] = player->client->ps.viewangles[YAW];
	gi.linkentity( s );
#ifdef JK2_MODE
	NPC_Spawn_Go( s );
	for ( i = 1; i < globals.num_entities && !ent; i++ ) {
		gentity_t *e = &g_entities[i];
		if ( PInUse( i ) && e->client && e->NPC && e->e_ThinkFunc == thinkF_NPC_Begin && VectorCompare( e->currentOrigin, org ) ) {
			ent = e;
		}
	}
#else
	i = 0;
	ent = NPC_Spawn_Do( s, qfalse );
#endif
	if ( ent ) {
		local[n].ent = ent;
		local[n].ready = qfalse;
		jk_isLocal[ent->s.number & 1023] = n;
	}
}
static void leave( int n ) {
	gentity_t *ent = local[n].ent;
	if ( ent ) {
		jk_isLocal[ent->s.number & 1023] = 0;
		if ( ent->inuse && ent->client ) {
			if ( ent->client->ps.saberEntityNum > 0 && ent->client->ps.saberEntityNum < ENTITYNUM_WORLD ) {
				G_FreeEntity( &g_entities[ent->client->ps.saberEntityNum] );
			}
			G_FreeEntity( ent );
		}
	}
	local[n].ent = NULL;
	local[n].ready = qfalse;
}
/* during a scene the others are away */
static void hide( gentity_t *ent, local_t *l, qboolean yes ) {
	if ( yes ) {
		ent->s.eFlags |= EF_NODRAW;
		ent->client->ps.eFlags |= EF_NODRAW;
		ent->contents = 0;
		ent->takedamage = qfalse;
		ent->flags |= FL_NOTARGET;
	} else {
		ent->s.eFlags &= ~EF_NODRAW;
		ent->client->ps.eFlags &= ~EF_NODRAW;
		ent->contents = CONTENTS_BODY;
		ent->takedamage = qtrue;
		ent->flags &= ~FL_NOTARGET;
	}
	l->hidden = yes;
	gi.linkentity( ent );
}

/* back from the dead, beside a living player or where it died */
static qboolean revive( gentity_t *ent, int n ) {
	gclient_t *client = ent->client;
	gentity_t *near = NULL;
	vec3_t org;
	int i, saber = client->ps.saberEntityNum, shots;
	for ( i = 0; i < JK_PLAYERS && !near; i++ ) {
		if ( i != n && living( i ) && place( JK_Local( i ), ent, org ) ) {
			near = JK_Local( i );
		}
	}
	if ( !near ) {
		return qfalse;
	}
	shots = client->ps.persistant[PERS_SPAWN_COUNT];
	{
		int seq = client->ps.eventSequence, time = client->ps.commandTime, flags = client->ps.eFlags & EF_TELEPORT_BIT;
		int delta[3];
		memcpy( delta, client->ps.delta_angles, sizeof( delta ) );
		memcpy( &client->ps, &local[n].alive, sizeof( client->ps ) );
		memcpy( client->ps.delta_angles, delta, sizeof( delta ) );
		client->ps.eventSequence = seq;
		client->ps.commandTime = time;
		client->ps.eFlags = flags;
	}
	client->ps.persistant[PERS_SPAWN_COUNT] = shots + 1;
	client->ps.saberEntityNum = saber;
	client->ps.saberInFlight = qfalse;
	client->ps.saberLockTime = 0;
	client->ps.saberLockEnemy = ENTITYNUM_NONE;
	client->ps.saberMove = LS_READY;
	client->ps.saberBlocked = BLOCKED_NONE;
	client->ps.pm_type = PM_NORMAL;
	client->ps.pm_flags = 0;
	client->ps.pm_time = 0;
	client->ps.forcePowersActive = 0;
	client->ps.forcePower = client->ps.forcePowerMax;
	memset( client->ps.powerups, 0, sizeof( client->ps.powerups ) );
#ifndef JK2_MODE
	client->ps.heldClient = client->ps.heldByClient = ENTITYNUM_NONE;
#endif
	ent->health = client->ps.stats[STAT_HEALTH] = client->ps.stats[STAT_MAX_HEALTH];
	client->ps.stats[STAT_ARMOR] = client->ps.stats[STAT_MAX_HEALTH] / 2;
	client->damage_blood = client->damage_armor = 0;
	ent->takedamage = qtrue;
	ent->contents = CONTENTS_BODY;
	ent->clipmask = MASK_PLAYERSOLID;
	ent->flags &= ~( FL_DISINTEGRATED | FL_NOTARGET );
	ent->svFlags &= ~SVF_BROADCAST;
	ent->s.eFlags = client->ps.eFlags;
	ent->s.loopSound = 0;
	ent->enemy = NULL;
	ent->maxs[2] = client->standheight;
	if ( ent->NPC ) {
		ent->NPC->timeOfDeath = 0;
	}
	if ( saber <= 0 || saber >= ENTITYNUM_WORLD || !g_entities[saber].inuse || g_entities[saber].owner != ent ) {
		client->ps.saberEntityNum = ENTITYNUM_NONE;
	}
	WP_SaberInitBladeData( ent );
	arm( ent, client->ps.weapon );
	saberOff( ent );
	client->ps.legsAnimTimer = client->ps.torsoAnimTimer = 0;
	NPC_SetAnim( ent, SETANIM_BOTH, BOTH_STAND2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_RESTART );
	moveTo( ent, n, near, org );
	if ( !n ) {
		cg.weaponSelect = client->ps.weapon;
		cg.missionStatusDeadTime = level.time + 1000000;
		stop_icarus = qfalse;
	}
	local[n].diedAt = 0;
	return qtrue;
}
/* qtrue: back or on its way */
static qboolean dead( gentity_t *ent, int n ) {
	int i, others = 0;
	for ( i = 0; i < JK_PLAYERS; i++ ) {
		others += i != n && living( i );
	}
	if ( !local[n].diedAt ) {
		local[n].diedAt = level.time;
	}
	if ( level.time - local[n].diedAt < BACK || !local[n].savedAt ) {
		return qtrue;
	}
	if ( others ) {
		revive( ent, n );
	}
	return (qboolean)( others != 0 );
}
static void keep( gentity_t *ent, int n ) {
	if ( !local[n].savedAt || level.time - local[n].savedAt >= SAVE ) {
		if ( !ent->client->ps.saberInFlight && ent->client->ps.weapon != WP_NONE ) {
			memcpy( &local[n].alive, &ent->client->ps, sizeof( local[n].alive ) );
			local[n].savedAt = level.time;
		}
	}
	local[n].diedAt = 0;
}

/* player 1 is dead: does the game go on? */
qboolean JK_PlayerDead( gentity_t *self ) {
	static int again;
	if ( JK_Players() < 2 || !JK_Split() ) {
		return qfalse;
	}
	if ( !dead( self, 0 ) && !again ) {         /* nobody is left */
		again = 1;
		gi.SendConsoleCommand( "load *respawn\n" );
	}
	return qtrue;
}
void JK_LocalDied( gentity_t *self, gentity_t *attacker ) {
	if ( jk_foes && JK_PLAYER( self->s.number ) ) {
		if ( attacker && attacker != self && attacker->client && JK_PLAYER( attacker->s.number ) ) {
			local[jk_isLocal[attacker->s.number & 1023]].score++;
		} else if ( !attacker || attacker == self || !attacker->client ) {
			local[jk_isLocal[self->s.number & 1023]].score--;
		}
	}
}
/* together they do not hurt each other */
qboolean JK_NoHarm( gentity_t *targ, gentity_t *attacker ) {
	return (qboolean)( targ && attacker && targ != attacker && !jk_foes && targ->client && attacker->client &&
		( jk_isLocal[targ->s.number & 1023] || jk_isLocal[attacker->s.number & 1023] ) &&
		JK_PLAYER( targ->s.number ) && JK_PLAYER( attacker->s.number ) );
}

/* at the start of each step of the game */
void JK_SplitFrame( void ) {
	static qboolean started;
	const int players = JK_Players();
	int i;
	if ( !started ) {           /* the variables of the game are new for each level, those of the engine are not */
		memset( jk_isLocal, 0, 1024 );
		started = qtrue;
	}
	jk_scene = in_camera;
	jk_foes = players > 1 && JK_Versus();
	for ( i = players; i < JK_PLAYERS; i++ ) {
		leave( i );
	}
	if ( players < 2 || !player || !player->client || !player->inuse ) {
		return;
	}
	if ( in_camera ) {
		away = 1;
		return;
	}
	cg.zoomMode = 0;            /* all see themselves from behind */
	if ( player->health > 0 ) {
		keep( player, 0 );
	}
	for ( i = 1; i < players; i++ ) {
		gentity_t *ent = local[i].ent;
		if ( ent && ( !ent->inuse || !ent->client || !ent->NPC ) ) {
			leave( i );
		} else if ( !ent && level.time > nextTry && level.time > 1500 && player->health > 0 ) {
			nextTry = level.time + 300;
			spawn( i );
		}
	}
	away = 0;
}

/* instead of the thinking of a figure of the game */
qboolean JK_LocalThink( gentity_t *self ) {
	const int n = jk_isLocal[self->s.number & 1023];
	local_t *l = &local[n];
	usercmd_t cmd;
	gclient_t *client = self->client;
	int i, acts, sel;
	if ( !n ) {
		return qfalse;
	}
	self->nextthink = level.time + FRAMETIME / 2;
	if ( !l->ready ) {
		const int style = cg.saberAnimLevelPending;
		equip( self, n );
		cg.saberAnimLevelPending = style;
	}
	memset( &cmd, 0, sizeof( cmd ) );
	cmd.serverTime = level.time;
	cmd.weapon = client->ps.weapon;
	acts = JK_PadActions( n );
	if ( in_camera ) {
		if ( !l->hidden ) {
			hide( self, l, qtrue );
		}
		return qtrue;
	}
	if ( l->hidden ) {
		vec3_t org;
		hide( self, l, qfalse );
		if ( self->health > 0 && place( player, self, org ) ) {
			moveTo( self, n, player, org );
		}
	}
	if ( self->health <= 0 ) {
		JK_PadCmd( n, &cmd );           /* forget it */
		cmd.buttons = cmd.forwardmove = cmd.rightmove = cmd.upmove = 0;
		for ( i = 0; i < 3; i++ ) {
			cmd.angles[i] = client->pers.cmd_angles[i];
		}
		ClientThink( self->s.number, &cmd );
		VectorCopy( self->s.origin, self->s.origin2 );
		if ( !dead( self, n ) ) {
			l->diedAt = level.time;         /* all are dead: player 1 decides */
		}
		l->health = self->health;
		return qtrue;
	}
	keep( self, n );
	if ( self->health < l->health && level.time > l->painAt ) {
		l->painAt = level.time + 700;
		G_AddEvent( self, EV_PAIN, self->health );
	}
	l->health = self->health;
	/* what player 1 finds is for all */
	client->ps.stats[STAT_WEAPONS] |= player->client->ps.stats[STAT_WEAPONS];
	client->ps.forcePowersKnown |= player->client->ps.forcePowersKnown;
	for ( i = 0; i < NUM_FORCE_POWERS; i++ ) {
		client->ps.forcePowerLevel[i] = Q_max( client->ps.forcePowerLevel[i], player->client->ps.forcePowerLevel[i] );
	}
	JK_PadCmd( n, &cmd );
	for ( i = 0; i < 3; i++ ) {
		cmd.angles[i] = ANGLE2SHORT( jk_view[n][i] ) - client->ps.delta_angles[i];
	}
	if ( client->ps.eFlags & EF_FORCE_GRIPPED ) {
		cmd.buttons = cmd.forwardmove = cmd.rightmove = cmd.upmove = 0;
		PM_AdjustAnglesToGripper( self, &cmd );
	}
	if ( acts & JK_ACT_JOIN ) {
		vec3_t org;
		if ( player->health > 0 && place( player, self, org ) ) {
			moveTo( self, n, player, org );
			return qtrue;
		}
	}
	if ( ( acts & JK_ACT_WEAPON ) && client->ps.weaponTime <= 0 && !client->ps.saberInFlight ) {
		int w = client->ps.weapon, k;
		for ( k = 1; k < MAX_PLAYER_WEAPONS; k++ ) {
			w = w + 1 >= MAX_PLAYER_WEAPONS ? 1 : w + 1;
			if ( ( client->ps.stats[STAT_WEAPONS] & ( 1 << w ) ) && ( weaponData[w].ammoIndex == AMMO_NONE ||
				client->ps.ammo[weaponData[w].ammoIndex] >= Q_min( weaponData[w].energyPerShot, weaponData[w].altEnergyPerShot ) ) ) {
				break;
			}
		}
		if ( k < MAX_PLAYER_WEAPONS && w != client->ps.weapon ) {
			saberOff( self );
			arm( self, w );
			G_AddEvent( self, EV_CHANGE_WEAPON, w );
		}
	}
	if ( acts & JK_ACT_STYLE ) {
		jk_cmdSelf = self;
		Svcmd_SaberAttackCycle_f();
		jk_cmdSelf = NULL;
	}
	if ( ( acts & JK_ACT_BACTA ) && client->ps.inventory[INV_BACTA_CANISTER] > 0 && self->health < client->ps.stats[STAT_MAX_HEALTH] ) {
		ItemUse_Bacta( self );
	}
	if ( acts & JK_ACT_PUSH ) {
#ifdef JK2_MODE
		ForceThrow( self, qfalse );
#else
		ForceThrow( self, qfalse, qfalse );
#endif
	}
	if ( acts & ( JK_ACT_NEXTFORCE | JK_ACT_PREVFORCE ) ) {
		const int step = acts & JK_ACT_NEXTFORCE ? 1 : MAX_SHOWPOWERS - 1;
		for ( i = 0; i < MAX_SHOWPOWERS; i++ ) {
			l->power = ( l->power + step ) % MAX_SHOWPOWERS;
			if ( ( client->ps.forcePowersKnown & ( 1 << showPowers[l->power] ) ) && client->ps.forcePowerLevel[showPowers[l->power]] ) {
				break;
			}
		}
	}
	if ( acts & ( JK_ACT_NEXTITEM | JK_ACT_USEITEM ) ) {
		if ( acts & JK_ACT_NEXTITEM ) {
			for ( i = 0; i < INV_MAX; i++ ) {       /* glasses are for one player only */
				l->item = ( l->item + 1 ) % INV_MAX;
				if ( client->ps.inventory[l->item] > 0 && ( l->item == INV_BACTA_CANISTER || l->item == INV_SEEKER || l->item == INV_SENTRY ) ) {
					break;
				}
			}
		}
		if ( ( acts & JK_ACT_USEITEM ) && client->ps.inventory[l->item] > 0 ) {
			sel = cg.inventorySelect;
			cg.inventorySelect = l->item;
			Cmd_UseInventory_f( self );
			cg.inventorySelect = sel;
		}
	}
	sel = cg.forcepowerSelect;
	cg.forcepowerSelect = l->power;
	PM_CheckForceUseButton( self, &cmd );
	cg.forcepowerSelect = sel;
	{
		const int style = cg.saberAnimLevelPending;
		self->NPC->last_ucmd = cmd;
		ClientThink( self->s.number, &cmd );
		cg.saberAnimLevelPending = style;
	}
	VectorCopy( self->s.origin, self->s.origin2 );
	/* the game may hold or turn the view */
	if ( fabs( AngleDelta( jk_view[n][YAW], client->ps.viewangles[YAW] ) ) > 1 ) {
		jk_view[n][YAW] = client->ps.viewangles[YAW];
	}
	if ( fabs( AngleDelta( jk_view[n][PITCH], client->ps.viewangles[PITCH] ) ) > 1 ) {
		jk_view[n][PITCH] = AngleNormalize180( client->ps.viewangles[PITCH] );
	}
	return qtrue;
}

/* ---- saved games */
int JK_SaveSkip( gentity_t *ent ) {
	int n;
	for ( n = 1; n < JK_PLAYERS; n++ ) {
		if ( local[n].ent && ent == local[n].ent ) {
			return 1;
		}
		if ( local[n].ent && ent->owner == local[n].ent && ent->classname && !Q_stricmp( ent->classname, "lightsaber" ) ) {
			return 2;
		}
	}
	return 0;
}
/* somebody holds player 2 or is held: that would be half of it */
qboolean JK_SaveBusy( void ) {
	int n;
	for ( n = 1; n < JK_PLAYERS; n++ ) {
		const gentity_t *e = JK_Local( n );
		if ( e && e->client && ( e->client->ps.saberLockTime > level.time || ( e->client->ps.eFlags & EF_FORCE_GRIPPED ) ||
			( e->client->ps.forcePowersActive & ( 1 << FP_GRIP ) ) ) ) {
			return qtrue;
		}
	}
	return qfalse;
}
void JK_SaveLocals( void ) {
	ojk::SavedGameHelper game( gi.saved_game );
	static saved_t all[JK_PLAYERS];
	int n;
	memset( all, 0, sizeof( all ) );
	for ( n = 0; n < JK_PLAYERS; n++ ) {
		const gentity_t *e = JK_Local( n );
		saved_t *s = &all[n];
		s->score = local[n].score;
		if ( n && e && e->client && e->health > 0 ) {
			const playerState_t *ps = &e->client->ps;
			s->there = 1;
			s->power = local[n].power;
			s->item = local[n].item;
			s->health = e->health;
			s->armor = ps->stats[STAT_ARMOR];
			s->weapon = ps->weapon;
			s->weapons = ps->stats[STAT_WEAPONS];
			s->force = ps->forcePower;
			memcpy( s->ammo, ps->ammo, sizeof( s->ammo ) );
			memcpy( s->inventory, ps->inventory, sizeof( s->inventory ) );
			VectorCopy( e->currentOrigin, s->origin );
			s->yaw = ps->viewangles[YAW];
		}
	}
	game.write_chunk( INT_ID( 'J', 'K', 'P', '2' ), (const uint8_t *)all, (int)sizeof( all ) );
}
void JK_LoadLocals( void ) {
	ojk::SavedGameHelper game( gi.saved_game );
	int n;
	game.read_chunk( INT_ID( 'J', 'K', 'P', '2' ), (uint8_t *)saved, (int)sizeof( saved ) );
	for ( n = 0; n < JK_PLAYERS; n++ ) {
		local[n].score = saved[n].score;
	}
}
/* The tables of the animations are too large to be saved. Some are read only when a figure
 * appears, so after loading they can be missing or have another number. */
char jk_animOf[MAX_ANIM_FILES][MAX_QPATH];
#ifdef JK2_MODE
extern qboolean G_ParseAnimFileSet( const char *filename, const char *animCFG, int *animFileIndex );
#else
extern int G_ParseAnimFileSet( const char *skeletonName, const char *modelName );
#endif
typedef struct { char name[MAX_QPATH], of[MAX_QPATH]; } anims_t;
void JK_SaveAnims( void ) {
	ojk::SavedGameHelper game( gi.saved_game );
	int i;
	game.write_chunk<int32_t>( INT_ID( 'J', 'K', 'A', 'N' ), level.numKnownAnimFileSets );
	for ( i = 0; i < level.numKnownAnimFileSets; i++ ) {
		anims_t a;
		memset( &a, 0, sizeof( a ) );
		Q_strncpyz( a.name, level.knownAnimFileSets[i].filename, MAX_QPATH );
		Q_strncpyz( a.of, jk_animOf[i], MAX_QPATH );
		game.write_chunk( INT_ID( 'J', 'K', 'A', 'F' ), (const uint8_t *)&a, (int)sizeof( a ) );
	}
}
void JK_LoadAnims( int *now ) {
	ojk::SavedGameHelper game( gi.saved_game );
	int i, n = 0;
	game.read_chunk<int32_t>( INT_ID( 'J', 'K', 'A', 'N' ), n );
	for ( i = 0; i < MAX_ANIM_FILES; i++ ) {
		now[i] = i;
	}
	for ( i = 0; i < n && i < MAX_ANIM_FILES; i++ ) {
		anims_t a;
		game.read_chunk( INT_ID( 'J', 'K', 'A', 'F' ), (uint8_t *)&a, (int)sizeof( a ) );
#ifdef JK2_MODE
		G_ParseAnimFileSet( a.name, a.of, &now[i] );
#else
		now[i] = G_ParseAnimFileSet( a.name, a.of[0] ? a.of : NULL );
#endif
	}
}
