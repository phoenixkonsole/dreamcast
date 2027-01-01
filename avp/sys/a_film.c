/* Plays by itself, for films and long tests: make EXTRA=-DA_FILM. Walks to the next enemy through the net of the
 * modules that the enemies use, too, aims and fires. (c) 2026 Pascal Papara, see ../LICENSE */
#ifdef A_FILM
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "3dc.h"
#include "module.h"
#include "inline.h"
#include "stratdef.h"
#include "gamedef.h"
#include "bh_types.h"
#include "bh_ais.h"
#include "dynblock.h"
#include "pfarlocs.h"
#include "pheromon.h"
#include "los.h"
#include "equipmnt.h"
#include "weapons.h"
#include "a_sys.h"
extern VIEWDESCRIPTORBLOCK *Global_VDB_Ptr;
extern int NormalFrameTime;

static int hostile( const STRATEGYBLOCK *s )
{
	switch ( s->I_SBtype )
	{
	case I_BehaviourAlien: case I_BehaviourPredatorAlien: case I_BehaviourFaceHugger: case I_BehaviourQueenAlien:
		return AvP.PlayerType != I_Alien;
	case I_BehaviourMarine: case I_BehaviourSeal: case I_BehaviourAutoGun:
		return AvP.PlayerType != I_Marine;
	case I_BehaviourPredator: case I_BehaviourXenoborg:
		return 1;
	default:
		return 0;
	}
}
static float away( const VECTORCH *a, const VECTORCH *b )
{
	float x = a->vx - b->vx, y = a->vy - b->vy, z = a->vz - b->vz;
	return sqrtf( x * x + y * y + z * z );
}
/* The plan is a text "ms:room,from ms:room,from ...": at this time of the level to the entry of the room that leads
 * to "from". "scan" goes to all of them, for five seconds each, and says what happened there. */
extern const char *A_FilmPlan( void );
extern AIMODULE *AIModuleArray;
extern int AIModuleArraySize;
static int score_way, score_seen, score_shots, score_hits, planned;
static void place( STRATEGYBLOCK *me, int room, int entry )
{
	AIMODULE *r = AIModuleArray + room;
	FARENTRYPOINT *e = FALLP_EntryPoints[room].entryPointsList + entry;
	VECTORCH to = e->position;
	EULER turn = { 0, 0, 0 };
	to.vx += r->m_world.vx;
	to.vy += r->m_world.vy - 200;
	to.vz += r->m_world.vz;
	/* looks into the room */
	turn.EulerY = (int)( atan2f( r->m_world.vx - to.vx, r->m_world.vz - to.vz ) * 652 ) & 4095;
	me->DynPtr->Position = me->DynPtr->PrevPosition = to;
	me->DynPtr->LinVelocity.vx = me->DynPtr->LinVelocity.vy = me->DynPtr->LinVelocity.vz = 0;
	me->DynPtr->OrientEuler = turn;
	CreateEulerMatrix( &turn, &me->DynPtr->OrientMat );
	TransposeMatrixCH( &me->DynPtr->OrientMat );
	me->DynPtr->PrevOrientMat = me->DynPtr->OrientMat;
	printf( "[FILM] %d ms: placed in %d,%d at %d %d %d\n", A_Milliseconds(), room, entry, to.vx, to.vy, to.vz );
}
static void plan( STRATEGYBLOCK *me )
{
	static int start, room = -1, entry, until;
	const char *p = A_FilmPlan();
	int now = A_Milliseconds();
	if ( !start )
		start = now;
	now -= start;
	if ( !p )
		return;
	if ( *p == 's' )
	{
		if ( now < until )
			return;
		if ( room >= 0 )
			printf( "[SCAN] %d,%d way %d seen %d shots %d hits %d\n", room, entry, score_way, score_seen, score_shots, score_hits );
		score_way = score_seen = score_shots = score_hits = 0;
		entry++;
		while ( room < 0 || entry >= FALLP_EntryPoints[room].numEntryPoints )
			if ( entry = 0, ++room >= AIModuleArraySize )
			{
				printf( "[SCAN] end\n" );
				exit( 0 );
			}
		until = now + 5000;
		place( me, room, entry );
		return;
	}
	for ( int i = 0; *p; i++ )
	{
		int at, r, e, n = 0;
		if ( sscanf( p, "%d:%d,%d %n", &at, &r, &e, &n ) < 3 )
			break;
		if ( i == planned && now >= at )
		{
			planned++;
			if ( r <= -2 )          /* "ms:-2,n": to the marine n, "ms:-3,n": he dies of a fall */
			{
				extern DAMAGE_PROFILE FallingDamage;
				int die = r == -3;
				for ( r = 0; r < NumActiveStBlocks; r++ )
				{
					STRATEGYBLOCK *s = ActiveStBlockList[r];
					if ( s->I_SBtype == I_BehaviourMarine && !NPC_IsDead( s ) && s->containingModule && e-- <= 0 )
					{
						if ( die )
						{
							printf( "[FILM] marine at %d %d %d dies\n", s->DynPtr->Position.vx, s->DynPtr->Position.vy, s->DynPtr->Position.vz );
							CauseDamageToObject( s, &FallingDamage, 50 * ONE_FIXED, NULL );
							break;
						}
						place( me, s->containingModule->m_aimodule->m_index, 0 );
						/* before him, where it is open, eye to eye */
						me->DynPtr->Position = s->DynPtr->Position;
						me->DynPtr->Position.vx += s->DynPtr->OrientMat.mat31 / 26;
						me->DynPtr->Position.vz += s->DynPtr->OrientMat.mat33 / 26;
						me->DynPtr->Position.vy -= 200;
						me->DynPtr->PrevPosition = me->DynPtr->Position;
						me->DynPtr->OrientEuler.EulerY = ( s->DynPtr->OrientEuler.EulerY + 2048 ) & 4095;
						CreateEulerMatrix( &me->DynPtr->OrientEuler, &me->DynPtr->OrientMat );
						TransposeMatrixCH( &me->DynPtr->OrientMat );
						printf( "[FILM] marine at %d %d %d\n", s->DynPtr->Position.vx, s->DynPtr->Position.vy, s->DynPtr->Position.vz );
						break;
					}
				}
				return;
			}
			if ( r < 0 )            /* "ms:-1,n": as if mission n was done; what it leads to is written in the level */
			{
				extern void SendRequestToMissionStrategy( STRATEGYBLOCK *, BOOL, int );
				for ( r = 0; r < NumActiveStBlocks; r++ )
					if ( ActiveStBlockList[r]->I_SBtype == I_BehaviourMissionComplete && e-- == 0 )
						SendRequestToMissionStrategy( ActiveStBlockList[r], 1, 0 );
				return;
			}
			place( me, r, e );
			return;
		}
		if ( !n )
			break;
		p += n;
	}
}
void A_Film( STRATEGYBLOCK *me )
{
	static int stuck, side, kills, last = -1, lastAlive, busy;
	static float turn, wasX, wasY, wasZ;
	static VECTORCH goal;
	static int look, full, whole;
	extern int PlayerDamagedOverlayIntensity;
	static float free_ = 9999;
	PLAYER_STATUS *p = (PLAYER_STATUS *)me->SBdataptr;
	const VECTORCH *at = &me->DynPtr->Position;
	const MATRIXCH *m = &Global_VDB_Ptr->VDB_Mat;
	STRATEGYBLOCK *enemy = NULL;
	MODULE *room = me->containingModule;
	AIMODULE *here = room ? room->m_aimodule : NULL;
	float near = 1e9f, x, y, z, lx, ly, lz, yaw, pitch, dt = NormalFrameTime / 65536.0f, eye;
	int i, seen = 0, alive = 0, aim, close = 0, alien = AvP.PlayerType == I_Alien;
	static int arms;
	if ( !p->IsAlive )
		return;
	plan( me );
	p->IsImmortal = 1;
	if ( !full )
		full = p->Health, whole = p->Armour;
	if ( p->Health < full / 2 )
		p->Health = full, p->Armour = whole;
	if ( PlayerDamagedOverlayIntensity > ONE_FIXED / 5 )      /* the film shall show the game, not the pain */
		PlayerDamagedOverlayIntensity = ONE_FIXED / 5;
	eye = Global_VDB_Ptr->VDB_World.vy;
	if ( AvP.PlayerType == I_Predator )
	{
		/* shows the weapons, 12 seconds each; with the blades it has to go close, too */
		int weapon = p->WeaponSlot[p->SelectedWeaponSlot].WeaponIDNumber;
		p->FieldCharge = 30 * ONE_FIXED;
		alien = weapon == WEAPON_PRED_WRISTBLADE;
		if ( ( arms += NormalFrameTime ) > 12 * ONE_FIXED || ( weapon == WEAPON_PRED_MEDICOMP && arms > ONE_FIXED ) )
			p->Mvt_InputRequests.Flags.Rqst_NextWeapon = 1, arms = 0;
	}
	if ( here )
	{
		if ( last != here->m_index )
			printf( "[FILM] %d ms: room %d at %d %d %d\n", A_Milliseconds(), last = here->m_index, at->vx, at->vy, at->vz );
	}
	/* asks ten times a second, not to slow down what is measured with this */
	static STRATEGYBLOCK *lastEnemy;
	static int lastSeen, ask;
	int asking = ( ask -= NormalFrameTime ) < 0;
	if ( asking )
		ask = ONE_FIXED / 10;
	for ( i = 0; i < NumActiveStBlocks; i++ )
	{
		STRATEGYBLOCK *s = ActiveStBlockList[i];
		float r;
		int v;
		if ( !hostile( s ) || !s->DynPtr || NPC_IsDead( s ) )
			continue;
		alive++;
		r = away( at, &s->DynPtr->Position );
		v = !asking ? s == lastEnemy && lastSeen : s->SBdptr && r < 30000 && IsThisObjectVisibleFromThisPosition_WithIgnore( s->SBdptr, me->SBdptr, &Global_VDB_Ptr->VDB_World, 30000 );
		if ( v > seen || ( v == seen && r < near ) )
			enemy = s, near = r, seen = v;
	}
	lastEnemy = enemy, lastSeen = seen;
	if ( alive < lastAlive )
		printf( "[FILM] %d ms: hit %d, %d left\n", A_Milliseconds(), ++kills, alive );
	score_hits += alive < lastAlive;
	score_seen += seen;
	lastAlive = alive;
	if ( seen )
	{
		goal = enemy->DynPtr->Position;
		goal.vy -= enemy->I_SBtype == I_BehaviourFaceHugger ? 0 : alien ? 900 : 700;
	}
	else if ( ( look -= NormalFrameTime ) < 0 )
	{
		/* where it is open, best straight on and where it has not been */
		float best = -1;
		int k;
		look = ONE_FIXED / 8;
		for ( k = -7; k <= 7; k++ )
		{
			float angle = k * 0.2f, l, w;
			VECTORCH d, from = Global_VDB_Ptr->VDB_World;
			d.vx = 65536 * ( sinf( angle ) * m->mat11 / 65536 + cosf( angle ) * m->mat13 / 65536 );
			d.vy = 0;
			d.vz = 65536 * ( sinf( angle ) * m->mat31 / 65536 + cosf( angle ) * m->mat33 / 65536 );
			Normalise( &d );
			from.vy += 500;
			LOS_ObjectHitPtr = 0;
			FindPolygonInLineOfSight( &d, &from, 0, me->SBdptr );
			l = LOS_ObjectHitPtr ? LOS_Lambda : 12000;
			l = l > 12000 ? 12000 : l;
			w = l * ( 1.2f - fabsf( angle ) * 0.45f );
			if ( w > best )
			{
				best = w;
				free_ = l;
				goal.vx = from.vx + MUL_FIXED( d.vx, 6000 );
				goal.vy = from.vy - 500;
				goal.vz = from.vz + MUL_FIXED( d.vz, 6000 );
			}
		}
		if ( stuck > 1 )
		{
			/* something low is in the way: another direction for a while */
			float angle = ( rand() % 628 ) / 100.0f;
			goal.vx = at->vx + 6000 * sinf( angle );
			goal.vz = at->vz + 6000 * cosf( angle );
			look = ONE_FIXED * 3 / 2;
			stuck = 0;
		}
		else if ( free_ < 1600 )
		{
			/* a corner: turn round */
			goal.vx = at->vx + MUL_FIXED( m->mat11, 3000 ) - MUL_FIXED( m->mat13, 3000 );
			goal.vz = at->vz + MUL_FIXED( m->mat31, 3000 ) - MUL_FIXED( m->mat33, 3000 );
		}
	}
	x = goal.vx - Global_VDB_Ptr->VDB_World.vx;
	y = goal.vy - Global_VDB_Ptr->VDB_World.vy;
	z = goal.vz - Global_VDB_Ptr->VDB_World.vz;
	lx = ( x * m->mat11 + y * m->mat21 + z * m->mat31 ) / 65536;
	ly = ( x * m->mat12 + y * m->mat22 + z * m->mat32 ) / 65536;
	lz = ( x * m->mat13 + y * m->mat23 + z * m->mat33 ) / 65536;
	yaw = atan2f( lx, lz );
	pitch = atan2f( ly, sqrtf( lx * lx + lz * lz ) );
	/* a hand on the stick: not at once and not more than the stick does */
	x = yaw * ( seen ? 2.2f : 1.4f );
	x = x > 1 ? 1 : x < -1 ? -1 : x;
	turn += ( x - turn ) * ( dt * 12 > 1 ? 1 : dt * 12 );
	p->Mvt_TurnIncrement = turn * 65536;
	p->Mvt_AnalogueTurning = 1;
	p->Mvt_InputRequests.Flags.Rqst_TurnRight = turn > 0;
	p->Mvt_InputRequests.Flags.Rqst_TurnLeft = turn < 0;
	i = p->ViewPanX;
	i = i > 2048 ? i - 4096 : i;
	y = pitch * 652 * ( dt * 5 > 1 ? 1 : dt * 5 );
	i += y;
	i = i > 700 ? 700 : i < -700 ? -700 : i;
	p->ViewPanX = i & 4095;
	aim = seen && fabsf( yaw ) < 0.12f && fabsf( pitch ) < 0.15f;
	close = seen && near < ( alien ? 1300 : 3500 );
	if ( alien ? close && fabsf( yaw ) < 0.5f : aim )
		p->Mvt_InputRequests.Flags.Rqst_FirePrimaryWeapon = 1;
	/* walks when the way is about ahead; stands off from what bites */
	if ( !close && fabsf( yaw ) < 0.9f )
	{
		p->Mvt_InputRequests.Flags.Rqst_Forward = 1;
		p->Mvt_MotionIncrement = seen && !alien ? 30000 : 65536;
	}
	else if ( close && !alien )
	{
		p->Mvt_InputRequests.Flags.Rqst_Backward = 1;
		p->Mvt_MotionIncrement = -40000;
	}
	score_shots += p->Mvt_InputRequests.Flags.Rqst_FirePrimaryWeapon;
	x = at->vx - wasX, y = at->vy - wasY, z = at->vz - wasZ;
	busy += dt * 1000;
	if ( busy > 500 )
	{
		x = x > 3000 || x < -3000 ? 0 : x, z = z > 3000 || z < -3000 ? 0 : z;
		score_way += sqrtf( x * x + z * z );
		stuck = !close && x * x + y * y + z * z < 300 * 300 ? stuck + 1 : 0;
		wasX = at->vx, wasY = at->vy, wasZ = at->vz;
		busy = 0;
		if ( stuck > 1 )
			side = rand() % 3 - 1;
		if ( !stuck )
			side = 0;
	}
	if ( stuck )
		p->Mvt_InputRequests.Flags.Rqst_Operate = busy < 60;
	if ( stuck > 3 )
		p->Mvt_InputRequests.Flags.Rqst_Jump = busy < 60;
	if ( side )
	{
		p->Mvt_InputRequests.Flags.Rqst_SideStepLeft = side < 0;
		p->Mvt_InputRequests.Flags.Rqst_SideStepRight = side > 0;
		p->Mvt_SideStepIncrement = side * 65536;
	}
}
#endif
