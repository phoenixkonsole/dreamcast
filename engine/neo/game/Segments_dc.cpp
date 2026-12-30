/*
===========================================================================

Doom 3 GPL Source Code

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

===========================================================================
*/

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/DeclSkin.h"
#include "renderer/ModelManager.h"
#include "ui/UserInterface.h"
#include "cm/CollisionModel.h"

#include "gamesys/SysCvar.h"
#include "gamesys/SaveGame.h"
#include "script/Script_Thread.h"
#include "ai/AI.h"
#include "ai/AAS.h"
#include "anim/Anim.h"
#include "BrittleFracture.h"
#include "Camera.h"
#include "Light.h"
#include "Misc.h"
#include "Moveable.h"
#include "Mover.h"
#include "Player.h"
#include "Projectile.h"
#include "Trigger.h"
#include "Weapon.h"
#include "WorldSpawn.h"
#include "Game_local.h"
#include "SmokeParticles.h"
#include "Segments_dc.h"

#ifdef ID_DREAMCAST_PORT

extern void DC_HeapStats( const char *stage );
extern void DC_HoldSounds( bool hold );		// sound/snd_dc.cpp

idSegments dcSegments;

enum {
	SEG_PRESENT		= 1,		// belongs to what is loaded and was spawned
	SEG_GONE		= 2,		// taken, killed, removed: does not come back
	SEG_LOADED		= 4			// in the .map file of the loaded segment
};

static const int	MAX_QUEUED = 192;
static const float	LEAVE_DISTANCE = 64.0f;	// beyond the border before switching

/*
	A state in memory: "key\nvalue\n..." instead of an idDict, which takes
	500 bytes with its hash table
*/
static char *Pack( const idDict &d ) {
	if ( !d.GetNumKeyVals() ) {
		return NULL;
	}
	idStr s;
	for ( int i = 0; i < d.GetNumKeyVals(); i++ ) {
		s += d.GetKeyVal( i )->GetKey();
		s += "\n";
		s += d.GetKeyVal( i )->GetValue();
		s += "\n";
	}
	return Mem_CopyString( s );
}

static void Unpack( const char *p, idDict &d ) {
	idStr part[2];
	d.Clear();
	for ( int k = 0; *p; p++ ) {
		if ( *p != '\n' ) {
			part[k].Append( *p );
		} else if ( k++ == 1 ) {
			d.Set( part[0], part[1] );
			part[0].Clear();
			part[1].Clear();
			k = 0;
		}
	}
}

static void FreeStates( idList<char *> &states ) {
	for ( int i = 0; i < states.Num(); i++ ) {
		Mem_Free( states[i] );
	}
	states.Clear();
}

/*
================
idSegments
================
*/
idSegments::idSegments( void ) {
	numNames = 0;
	Clear();
}

void idSegments::Clear( void ) {
	numSegments = numNames = 0;
	current = start = 0;
	pending = -1;
	pendingFrames = 0;
	shown = false;
	restored = false;
	areaSegment.Clear();
	names.Clear();
	calls.Clear();
	flags.Clear();
	ClearStates();
	mapName.Clear();
	bounds.Zero();
	lastInside[0].Zero();
	lastInside[1].Zero();
	leader = 0;
}

void idSegments::ClearStates( void ) {
	FreeStates( states );
	queue.Clear();
}

static unsigned int NameHash( const char *s ) {
	unsigned int h = 0x811C9DC5;
	for ( ; *s; s++ ) {
		h = ( h ^ ( unsigned char )idStr::ToLower( *s ) ) * 0x01000193;
	}
	return h;
}

int idSegments::EntityNum( const char *name ) const {
	int lo = 0, hi = numNames;
	const unsigned int h = NameHash( name );
	while ( lo < hi ) {
		const int mid = ( lo + hi ) >> 1;
		if ( names[mid] < h ) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return ( lo < numNames && names[lo] == h ) ? MAX_CLIENTS + lo : 0;
}

idStr idSegments::SegmentFile( int n ) const {
	return idStr( va( "%s_seg%d", mapName.c_str(), n ) );
}

/*
================
idSegments::Begin

Reads the map's directory. "<map>_seg<n>" starts in that segment (tests);
a savegame has set the segment before.
================
*/
idStr idSegments::Begin( const char *name ) {
	const bool keep = restored;
	idStr base = name;
	base.StripFileExtension();
	int first = -1;
	const int at = base.Find( "_seg" );
	if ( at > 0 && idStr::IsNumeric( base.c_str() + at + 4 ) ) {
		first = atoi( base.c_str() + at + 4 );
		base.CapLength( at );
	}

	const int restoredSegment = current;
	idList<byte> oldFlags;
	idList<char *> oldStates;
	idList<queued_t> oldQueue;
	if ( keep ) {
		oldFlags.Swap( flags );
		oldStates.Swap( states );
		oldQueue.Swap( queue );
	}
	Clear();

	idFile *f = fileSystem->OpenFileRead( base + ".dcs" );
	if ( !f ) {
		FreeStates( oldStates );
		return idStr( name );
	}
	char id[4];
	int head[4];
	float b[6];
	f->Read( id, 4 );
	f->Read( head, sizeof( head ) );
	f->Read( b, sizeof( b ) );
	const int numAreas = LittleInt( head[0] );
	const int count = LittleInt( head[3] );
	if ( memcmp( id, "DCS3", 4 ) != 0 || numAreas < 0 || numAreas > 65535 || count < 0
		|| MAX_CLIENTS + count > ENTITYNUM_MAX_NORMAL - 256 ) {
		gameLocal.Error( "%s.dcs is damaged", base.c_str() );
	}
	mapName = base;
	numSegments = LittleInt( head[1] );
	start = LittleInt( head[2] );
	for ( int i = 0; i < 6; i++ ) {
		bounds[i / 3][i % 3] = LittleFloat( b[i] );
	}
	areaSegment.SetNum( ( numAreas + 1 ) & ~1 );
	f->Read( areaSegment.Ptr(), areaSegment.Num() * 2 );
	names.SetNum( count );
	int got = f->Read( names.Ptr(), count * 4 );
	int numCalls = 0;
	f->Seek( numSegments * ( ( count + 7 ) >> 3 ), FS_SEEK_CUR );
	f->Read( &numCalls, 4 );
	numCalls = LittleInt( numCalls );
	if ( numCalls < 0 || numCalls > count ) {
		got = -1;
	} else {
		calls.SetNum( numCalls );
		if ( f->Read( calls.Ptr(), numCalls * 4 ) != numCalls * 4 ) {
			got = -1;
		}
	}
	fileSystem->CloseFile( f );
	if ( got != count * 4 ) {
		gameLocal.Error( "%s.dcs is truncated", base.c_str() );
	}
	numNames = count;

	if ( keep && oldFlags.Num() == count ) {
		flags.Swap( oldFlags );
		states.Swap( oldStates );
		queue.Swap( oldQueue );
		current = restoredSegment;
	} else {
		flags.SetNum( count );
		memset( flags.Ptr(), 0, count );
		states.AssureSize( count, NULL );
		current = first >= 0 ? first : start;
	}
	FreeStates( oldStates );
	if ( current < 0 || current >= numSegments ) {
		gameLocal.Error( "%s has no segment %d", base.c_str(), current );
	}
	gameLocal.Printf( "[DC] segment %d of %d\n", current, numSegments );
	return SegmentFile( current ) + ".map";
}

void idSegments::End( void ) {
	Clear();
	if ( !gameRenderWorld ) {
		return;		// there was no map
	}
	// Everything of the map goes now, not when the next one is there: there is
	// no room for both, not even for the same one twice.
	collisionModelManager->FreeMap();
	static const declType_t purge[] = { DECL_MODELDEF, DECL_AF };
	for ( int i = 0; i < 2; i++ ) {
		for ( int j = 0; j < declManager->GetNumDecls( purge[i] ); j++ ) {
			idDecl *decl = declManager->DC_ParsedDecl( purge[i], j );
			if ( decl ) {
				decl->FreeData();
				decl->Invalidate();
			}
		}
	}
	animationLib.FlushUnusedAnims();
	declManager->DC_FreeEntityDefs( idList<const void *>(), 0 );
	extern void DC_FreeUnusedMedia( void );
	DC_FreeUnusedMedia();
	DC_HeapStats( "map: old one freed" );
}

int idSegments::SegmentForPoint( const idVec3 &p ) const {
	const int area = gameRenderWorld->PointInArea( p );
	if ( area < 0 || area >= areaSegment.Num() || areaSegment[area] >= numSegments ) {
		return -1;
	}
	return areaSegment[area];
}

bool idSegments::IsAway( int entityNum ) const {
	const int i = entityNum - MAX_CLIENTS;
	return i >= 0 && i < numNames && !( flags[i] & ( SEG_PRESENT | SEG_GONE | SEG_LOADED ) ) && !gameLocal.entities[entityNum];
}

bool idSegments::MaySpawn( int entityNum ) const {
	const int i = entityNum - MAX_CLIENTS;
	return i < 0 || i >= numNames || ( !( flags[i] & SEG_GONE ) && !gameLocal.entities[entityNum] );
}

void idSegments::InFile( const char *name ) {
	const int n = EntityNum( name );
	if ( n ) {
		flags[n - MAX_CLIENTS] |= SEG_LOADED;
	}
}

void idSegments::Spawned( int entityNum ) {
	const int i = entityNum - MAX_CLIENTS;
	if ( i >= 0 && i < numNames ) {
		flags[i] |= SEG_PRESENT | SEG_LOADED;
	}
}

/*
===============================================================================

	Calls for entities that are not there

===============================================================================
*/

void idSegments::QueueEvent( int entityNum, const idEventDef *ev, const intptr_t *data ) {
	if ( !IsAway( entityNum ) || ev->GetReturnType() != 0 ) {
		return;
	}
	const char *name = ev->GetName();
	if ( idStr::Icmpn( name, "startSound", 10 ) == 0 || idStr::Icmpn( name, "stopSound", 9 ) == 0
		|| idStr::Icmpn( name, "fadeSound", 9 ) == 0 ) {
		return;				// over by the time the entity is there
	}

	queued_t q;
	q.entityNum = entityNum;
	q.ev = ev;
	memset( q.values, 0, sizeof( q.values ) );
	int numValues = 0, numStrings = 0, numEnts = 0;
	const char *format = ev->GetArgFormat();
	for ( int i = 0; format[i]; i++ ) {
		switch ( format[i] ) {
		case D_EVENT_INTEGER:
			if ( numValues > 7 ) { return; }
			q.values[numValues++] = ( float )( int )data[i];
			break;
		case D_EVENT_FLOAT:
			if ( numValues > 7 ) { return; }
			q.values[numValues++] = *( const float * )&data[i];
			break;
		case D_EVENT_VECTOR: {
			if ( numValues > 5 ) { return; }
			const idVec3 &v = **( const idVec3 * const * )&data[i];
			q.values[numValues++] = v.x;
			q.values[numValues++] = v.y;
			q.values[numValues++] = v.z;
			break;
		}
		case D_EVENT_STRING:
			if ( numStrings > 1 ) { return; }
			q.strings[numStrings++] = *( const char * const * )&data[i];
			break;
		case D_EVENT_ENTITY:
		case D_EVENT_ENTITY_NULL:
			if ( numEnts > 1 ) { return; }
			q.ents[numEnts++] = *( idEntity * const * )&data[i];
			break;
		default:
			return;
		}
	}

	// a script that runs in a loop must not fill the list. What sets a value
	// replaces the one before; of the rest the last few are enough.
	static const char *setters[] = { "time", "speed", "accelTime", "decelTime", "moveTo", "moveToPos", "rotateTo",
		"lock", "open", "close", "show", "hide", "enable", "disable", "On", "Off", NULL };
	bool sets = idStr::Icmpn( name, "set", 3 ) == 0;
	for ( int i = 0; setters[i] && !sets; i++ ) {
		sets = idStr::Icmp( name, setters[i] ) == 0;
	}
	int same = 0;
	for ( int i = queue.Num() - 1; i >= 0; i-- ) {
		const queued_t &o = queue[i];
		if ( o.entityNum != entityNum || o.ev != ev ) {
			continue;
		}
		same++;
		if ( sets ) {
			// setShaderParm( n, value ), setGuiParm( "name", value )
			if ( ev->GetNumArgs() < 2 || ( o.values[0] == q.values[0] && o.strings[0] == q.strings[0] ) ) {
				queue.RemoveIndex( i );
				break;
			}
		} else if ( same == ( ev == &EV_Activate ? 4 : 3 ) ) {
			queue.RemoveIndex( i );
			if ( ev == &EV_Activate ) {		// on and off again: remove a pair
				for ( i = queue.Num() - 1; queue[i].entityNum != entityNum || queue[i].ev != ev; i-- ) {
				}
				queue.RemoveIndex( i );
			}
			break;
		}
	}
	if ( queue.Num() >= MAX_QUEUED ) {
		// from the entity with the most calls, not the single unlock
		int worst = 0, most = 0;
		for ( int i = 0; i < queue.Num(); i++ ) {
			int n = 0;
			for ( int k = i; k < queue.Num(); k++ ) {
				n += queue[k].entityNum == queue[i].entityNum;
			}
			if ( n > most ) {
				most = n;
				worst = i;
			}
		}
		queue.RemoveIndex( worst );
	}
	queue.Append( q );
}

/*
================
idSegments::QueueActivate

Targets of a triggered entity that are in another segment
================
*/
void idSegments::QueueActivate( const idEntity *from ) {
	if ( !Active() ) {
		return;
	}
	intptr_t data[D_EVENT_MAXARGS];
	memset( data, 0, sizeof( data ) );
	const idKeyValue *kv = NULL;
	while ( ( kv = from->spawnArgs.MatchPrefix( "target", kv ) ) != NULL ) {
		const int n = EntityNum( kv->GetValue() );
		if ( n ) {
			QueueEvent( n, &EV_Activate, data );
		}
	}
}

/*
================
idSegments::Called

The segment of a camera or teleport that waits for being triggered, -1 = none
================
*/
int idSegments::Called( void ) const {
	for ( int i = 0; i < queue.Num(); i++ ) {
		if ( queue[i].ev != &EV_Activate || !IsAway( queue[i].entityNum ) ) {
			continue;
		}
		for ( int j = 0; j < calls.Num(); j++ ) {
			if ( calls[j].entity == queue[i].entityNum - MAX_CLIENTS && calls[j].segment != current && calls[j].segment < numSegments ) {
				return calls[j].segment;
			}
		}
	}
	return -1;
}

void idSegments::RunQueue( void ) {
	idEntity *player = gameLocal.GetLocalPlayer();
	for ( int i = 0; i < queue.Num(); ) {
		idEntity *ent = gameLocal.entities[queue[i].entityNum];
		if ( !ent ) {
			if ( !IsAway( queue[i].entityNum ) ) {
				queue.RemoveIndex( i );
			} else {
				i++;
			}
			continue;
		}
		const queued_t q = queue[i];
		queue.RemoveIndex( i );

		intptr_t data[D_EVENT_MAXARGS];
		memset( data, 0, sizeof( data ) );
		idVec3 vectors[3];
		int numValues = 0, numStrings = 0, numEnts = 0, numVectors = 0;
		const char *format = q.ev->GetArgFormat();
		for ( int k = 0; format[k]; k++ ) {
			switch ( format[k] ) {
			case D_EVENT_INTEGER:
				data[k] = ( int )q.values[numValues++];
				break;
			case D_EVENT_FLOAT:
				*( float * )&data[k] = q.values[numValues++];
				break;
			case D_EVENT_VECTOR:
				vectors[numVectors].Set( q.values[numValues], q.values[numValues + 1], q.values[numValues + 2] );
				*( idVec3 ** )&data[k] = &vectors[numVectors++];
				numValues += 3;
				break;
			case D_EVENT_STRING:
				*( const char ** )&data[k] = q.strings[numStrings++].c_str();
				break;
			default: {
				idEntity *arg = q.ents[numEnts++].GetEntity();
				*( idEntity ** )&data[k] = arg ? arg : player;
				break;
			}
			}
		}
		if ( developer.GetBool() ) {
			gameLocal.Printf( "[DC] late %s for %s\n", q.ev->GetName(), ent->name.c_str() );
		}
		if ( q.ev == &EV_Activate ) {
			ent->Signal( SIG_TRIGGER );
		}
		if ( ent->RespondsTo( *q.ev ) ) {
			ent->ProcessEventArgPtr( q.ev, data );
		}
	}
}

/*
===============================================================================

	State of an entity

===============================================================================
*/

static idVec4 ColorOf( const idDict &args ) {
	idVec3 c = args.GetVector( "_color", "1 1 1" );
	return idVec4( c.x, c.y, c.z, 1.0f );
}

static float DefaultParm( const idDict &args, int i ) {
	const char *key = va( "shaderParm%d", i );
	if ( args.FindKey( key ) ) {
		return args.GetFloat( key );
	}
	return i < 4 ? ColorOf( args )[i] : 0.0f;
}

/*
================
idSegments::Capture

What is different from the entity in the map. original: its arguments as
spawned, before scripts and doors changed them. NULL = nothing.
================
*/
void idSegments::Capture( idEntity *ent, const idDict &original, idDict &d ) const {
	d.Clear();
	const bool binaryMover = ent->IsType( idMover_Binary::Type );
	const bool mover = ent->IsType( idMover::Type );
	const bool actor = ent->IsType( idActor::Type );
	const bool light = ent->IsType( idLight::Type );

	if ( ent->IsHidden() != original.GetBool( "hide" ) ) {
		d.SetBool( "hidden", ent->IsHidden() );
	}

	if ( !ent->GetBindMaster() && !binaryMover && !ent->IsType( idTrigger::Type ) && !ent->IsType( idCamera::Type )
		&& !ent->IsType( idBrittleFracture::Type ) && ( actor || !ent->IsType( idAFEntity_Base::Type ) ) ) {
		// (lamps on chains and the like settle by themselves)
		const idVec3 &org = ent->GetPhysics()->GetOrigin();
		const idMat3 &axis = actor ? static_cast<idActor *>( ent )->viewAxis : ent->GetPhysics()->GetAxis();
		idMat3 was;
		if ( !original.GetMatrix( "rotation", "1 0 0 0 1 0 0 0 1", was ) || !original.FindKey( "rotation" ) ) {
			was = idAngles( 0, original.GetFloat( "angle" ), 0 ).ToMat3();
		}
		if ( !org.Compare( original.GetVector( "origin" ), 1.0f ) || !axis.Compare( was, 0.01f ) ) {
			d.SetVector( "org", org );
			d.SetMatrix( "axis", axis );
		}
	}

	if ( actor && ent->health != original.GetInt( "health", "100" ) ) {
		d.SetInt( "health", ent->health );
	}
	if ( ent->IsType( idAI::Type ) && static_cast<idAI *>( ent )->AI_ACTIVATED ) {
		d.SetBool( "act", true );
	}

	if ( !actor && !light && ent->GetRenderEntity()->hModel ) {
		for ( int i = 0; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
			if ( i == SHADERPARM_TIMEOFFSET || i == SHADERPARM_DIVERSITY || i == SHADERPARM_PARTICLE_STOPTIME ) {
				continue;
			}
			const float v = ent->GetRenderEntity()->shaderParms[i];
			if ( idMath::Fabs( v - DefaultParm( original, i ) ) > 0.01f ) {
				d.SetFloat( va( "parm%d", i ), v );
			}
		}
	}
	const idDeclSkin *skin = ent->GetRenderEntity()->customSkin;
	if ( skin && idStr::Icmp( skin->GetName(), original.GetString( "skin" ) ) != 0 ) {
		d.Set( "skin", skin->GetName() );
	}
	for ( int i = 0; i < MAX_RENDERENTITY_GUI; i++ ) {
		const idUserInterface *gui = ent->GetRenderEntity()->gui[i];
		if ( !gui ) {
			continue;
		}
		const idDict &state = gui->State();
		for ( int k = 0, n = 0; k < state.GetNumKeyVals() && n < 24; k++ ) {
			const idKeyValue *kv = state.GetKeyVal( k );
			if ( kv->GetKey().Icmpn( "gui_", 4 ) == 0 && kv->GetValue() != original.GetString( kv->GetKey() ) ) {
				d.Set( va( "g%d%s", i, kv->GetKey().c_str() ), kv->GetValue() );
				n++;
			}
		}
	}

	if ( ent->IsType( idTrigger::Type ) && ent->GetPhysics()->GetContents() == 0 ) {
		d.SetBool( "off", true );
	}
	if ( ent->IsType( idTrigger_Multi::Type ) ) {
		const int left = static_cast<idTrigger_Multi *>( ent )->nextTriggerTime - gameLocal.time;
		if ( left > 5000 ) {
			d.SetInt( "next", left );
		}
	}
	if ( ent->IsType( idTrigger_Count::Type ) && static_cast<idTrigger_Count *>( ent )->count ) {
		d.SetInt( "count", static_cast<idTrigger_Count *>( ent )->count );
	}

	if ( binaryMover ) {
		const idMover_Binary *m = static_cast<idMover_Binary *>( ent );
		if ( !m->enabled ) {
			d.SetBool( "off", true );
		}
		if ( ( m->moverState == MOVER_POS2 || m->moverState == MOVER_1TO2 ) && m->wait < 0.0f ) {
			d.SetBool( "pos2", true );
		}
		if ( ent->IsType( idDoor::Type ) && ent->spawnArgs.GetInt( "locked" ) != original.GetInt( "locked" ) ) {
			d.SetInt( "locked", ent->spawnArgs.GetInt( "locked" ) );
		}
	}
	if ( ent->IsType( idElevator::Type ) ) {
		d.SetInt( "floor", static_cast<idElevator *>( ent )->currentFloor );
	}

	if ( light ) {
		const idLight *l = static_cast<idLight *>( ent );
		const int was = original.GetBool( "start_off" ) ? 0 : l->levels;
		if ( l->currentLevel != was ) {
			d.SetInt( "level", l->currentLevel );
		}
		if ( !l->baseColor.Compare( original.GetVector( "_color", "1 1 1" ), 0.01f ) ) {
			d.SetVector( "base", l->baseColor );
		}
		for ( int i = 3; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
			if ( i != SHADERPARM_TIMEOFFSET && i != SHADERPARM_DIVERSITY
				&& idMath::Fabs( l->renderLight.shaderParms[i] - DefaultParm( original, i ) ) > 0.01f ) {
				d.SetFloat( va( "parm%d", i ), l->renderLight.shaderParms[i] );
			}
		}
		if ( l->renderLight.shaderParms[SHADERPARM_MODE] == 1.0f && !l->fl.takedamage
			&& ( original.GetInt( "health" ) > 0 || original.GetBool( "break" ) ) ) {
			d.SetBool( "broken", true );
		}
	}
	if ( ent->IsType( idFuncEmitter::Type ) ) {
		const bool hidden = static_cast<idFuncEmitter *>( ent )->hidden;
		if ( hidden != original.GetBool( "start_off" ) ) {
			d.SetBool( "emitoff", hidden );
		}
	} else if ( ent->IsType( idStaticEntity::Type ) && static_cast<idStaticEntity *>( ent )->active ) {
		d.SetBool( "act", true );
	}
}

#if defined( DC_HOST_ANALYSIS ) || defined( DC_SEGTOUR )
static bool segTest;
static int segTestBad;

void idSegments::PrintStates( const char *what ) const {
	int n = 0, gone = 0;
	unsigned int sum = 0;
	for ( int i = 0; i < numNames; i++ ) {
		gone += ( flags[i] & SEG_GONE ) != 0;
		n += states[i] != NULL;
		sum = sum * 31 + ( states[i] ? NameHash( states[i] ) : 0 );
	}
	common->Printf( "[SEGTEST] %s: segment %d, %d states (%08x), %d gone\n", what, current, n, sum, gone );
}

void idSegments::CheckState( idEntity *ent, const idDict &want ) const {
	idDict original = ent->spawnArgs;
	const idMapEntity *me = gameLocal.mapFile->FindEntity( ent->name );
	original.SetInt( "locked", me->epairs.GetInt( "locked" ) );
	original.Set( "origin", me->epairs.GetString( "origin" ) );
	original.Delete( "rotation" );
	if ( me->epairs.FindKey( "rotation" ) ) {
		original.Set( "rotation", me->epairs.GetString( "rotation" ) );
	}
	idDict got;
	Capture( ent, original, got );
	if ( want.FindKey( "org" ) && !got.FindKey( "org" ) ) {
		// just below the distance that counts as moved
		got.SetVector( "org", ent->GetPhysics()->GetOrigin() );
		got.Set( "axis", want.GetString( "axis" ) );
	}
	for ( int i = 0; i < want.GetNumKeyVals(); i++ ) {
		const idKeyValue *kv = want.GetKeyVal( i );
		const char *v = got.GetString( kv->GetKey(), "-" );
		if ( kv->GetKey() != "next" && kv->GetValue() != v
			&& !( kv->GetKey() == "org" && got.GetVector( "org" ).Compare( want.GetVector( "org" ), 1.0f ) )
			&& !( kv->GetKey() == "axis" && got.GetMatrix( "axis" ).Compare( want.GetMatrix( "axis" ), 0.02f ) ) ) {
			common->Printf( "[SEGTEST] %s (%s): %s was %s, is %s\n", ent->name.c_str(), ent->GetClassname(), kv->GetKey().c_str(), kv->GetValue().c_str(), v );
			segTestBad++;
		}
	}
}
#endif

/*
================
idSegments::BeforeSpawn

Things that walk or roll appear at their last place. Movers start at their
own place, what is bound to them needs that, and are moved in Apply.
================
*/
void idSegments::BeforeSpawn( const idDict &state, idDict &args ) const {
	const char *spawnClass = args.GetString( "spawnclass" );
	if ( !spawnClass[0] ) {
		const idDict *def = gameLocal.FindEntityDefDict( args.GetString( "classname" ), false );
		spawnClass = def ? def->GetString( "spawnclass" ) : "";
	}
	idTypeInfo *type = idClass::GetClass( spawnClass );
	if ( state.FindKey( "org" ) && !( type && type->IsType( idMover::Type ) ) ) {
		args.Set( "origin", state.GetString( "org" ) );
		args.Set( "rotation", state.GetString( "axis" ) );
		if ( type && type->IsType( idItem::Type ) ) {
			args.SetBool( "dropToFloor", false );		// has done that already
		}
	}
}

void idSegments::Apply( idEntity *ent, const idDict &state ) const {
	const idKeyValue *kv;

	if ( ent->IsType( idMover::Type ) && state.FindKey( "org" ) ) {
		idMover *m = static_cast<idMover *>( ent );
		const idVec3 org = state.GetVector( "org" );
		const idMat3 axis = state.GetMatrix( "axis" );
		const idAngles ang = axis.ToAngles();
		m->physicsObj.SetLinearExtrapolation( EXTRAPOLATION_NONE, 0, 0, org, vec3_origin, vec3_origin );
		m->physicsObj.SetAngularExtrapolation( EXTRAPOLATION_NONE, 0, 0, ang, ang_zero, ang_zero );
		m->SetOrigin( org );
		m->SetAxis( axis );
		m->dest_position = org;
		m->dest_angles = ang;
	}
	if ( ent->IsType( idElevator::Type ) && state.FindKey( "floor" ) ) {
		idElevator *e = static_cast<idElevator *>( ent );
		e->currentFloor = e->pendingFloor = e->lastFloor = state.GetInt( "floor" );
	}

	if ( ent->IsType( idMover_Binary::Type ) ) {
		idMover_Binary *m = static_cast<idMover_Binary *>( ent );
		if ( state.GetBool( "off" ) ) {
			m->Enable( false );
		}
		if ( ent->IsType( idDoor::Type ) && state.FindKey( "locked" ) ) {
			ent->spawnArgs.SetInt( "locked", state.GetInt( "locked" ) );
			static_cast<idDoor *>( ent )->SetAASAreaState( state.GetInt( "locked" ) != 0 );
		}
		if ( state.GetBool( "pos2" ) ) {
			m->SetMoverState( MOVER_POS2, gameLocal.time );
			if ( m->areaPortal ) {
				m->SetPortalState( true );
			}
			if ( ent->IsType( idDoor::Type ) ) {
				static_cast<idDoor *>( ent )->SetAASAreaState( false );
			}
			m->physicsObj.Evaluate( 0, gameLocal.time );
		}
	}

	if ( ent->IsType( idTrigger::Type ) && state.GetBool( "off" ) ) {
		static_cast<idTrigger *>( ent )->Disable();
	}
	if ( ent->IsType( idTrigger_Multi::Type ) && state.FindKey( "next" ) ) {
		static_cast<idTrigger_Multi *>( ent )->nextTriggerTime = gameLocal.time + state.GetInt( "next" );
	}
	if ( ent->IsType( idTrigger_Count::Type ) ) {
		static_cast<idTrigger_Count *>( ent )->count = state.GetInt( "count" );
	}

	if ( ent->IsType( idLight::Type ) ) {
		idLight *l = static_cast<idLight *>( ent );
		if ( state.GetBool( "broken" ) ) {
			// as it looks after BecomeBroken, without the effects
			l->fl.takedamage = false;
			if ( l->brokenModel.Length() ) {
				l->SetModel( l->brokenModel );
			}
			const char *shader = l->spawnArgs.GetString( "mtr_broken" );
			if ( shader[0] ) {
				l->SetShader( shader );
			}
			l->renderEntity.shaderParms[SHADERPARM_MODE] = 1.0f;
		}
		if ( state.FindKey( "base" ) ) {
			l->baseColor = state.GetVector( "base" );
		}
		if ( state.FindKey( "level" ) ) {
			l->currentLevel = state.GetInt( "level" );
		}
		for ( int i = 3; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
			if ( ( kv = state.FindKey( va( "parm%d", i ) ) ) != NULL ) {
				l->renderLight.shaderParms[i] = atof( kv->GetValue() );
			}
		}
		l->SetLightLevel();
	} else {
		for ( int i = 0; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
			if ( ( kv = state.FindKey( va( "parm%d", i ) ) ) != NULL ) {
				ent->renderEntity.shaderParms[i] = atof( kv->GetValue() );
			}
		}
	}

	if ( ent->IsType( idFuncEmitter::Type ) ) {
		idFuncEmitter *e = static_cast<idFuncEmitter *>( ent );
		if ( state.FindKey( "emitoff" ) ) {
			e->hidden = state.GetBool( "emitoff" );
			e->renderEntity.shaderParms[SHADERPARM_PARTICLE_STOPTIME] = e->hidden ? MS2SEC( 1 ) : 0.0f;
		}
	} else if ( ent->IsType( idStaticEntity::Type ) ) {
		static_cast<idStaticEntity *>( ent )->active = state.GetBool( "act" );
	}

	if ( ( kv = state.FindKey( "skin" ) ) != NULL ) {
		ent->SetSkin( declManager->FindSkin( kv->GetValue() ) );
	}
	for ( int i = 0; i < MAX_RENDERENTITY_GUI; i++ ) {
		idUserInterface *gui = ent->renderEntity.gui[i];
		const char *prefix = va( "g%dgui_", i );
		if ( gui && state.MatchPrefix( prefix ) ) {
			const idStr p = prefix;
			for ( kv = state.MatchPrefix( p ); kv; kv = state.MatchPrefix( p, kv ) ) {
				gui->SetStateString( kv->GetKey().c_str() + 2, kv->GetValue() );
			}
			gui->StateChanged( gameLocal.time );
		}
	}

	if ( state.FindKey( "health" ) ) {
		ent->health = state.GetInt( "health" );
	}
	if ( ent->IsType( idAI::Type ) && state.GetBool( "act" ) ) {
		static_cast<idAI *>( ent )->Activate( gameLocal.GetLocalPlayer() );
	}
	if ( state.FindKey( "hidden" ) ) {
		if ( state.GetBool( "hidden" ) ) {
			ent->Hide();
		} else {
			ent->Show();
		}
	}
	ent->BecomeActive( TH_UPDATEVISUALS | TH_PHYSICS );
}

/*
===============================================================================

	Changing the segment

===============================================================================
*/

/*
================
idSegments::Keep

Does the entity stay when segment "to" replaces the current one?
================
*/
bool idSegments::Keep( idEntity *ent, const idList<byte> &wanted, int to, const idEntity *ground ) const {
	// what is bound together stays together
	idEntity *root = ent;
	for ( int i = 0; root->GetBindMaster() && i < 32; i++ ) {
		root = root->GetBindMaster();
	}
	if ( root->IsType( idPlayer::Type ) || ent->IsType( idPlayer::Type ) || ent->IsType( idWeapon::Type ) || ent == gameLocal.world ) {
		return true;
	}
	// not bound to the player while the weapon has none to show, but needed for the next one
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		const idPlayer *player = static_cast<const idPlayer *>( gameLocal.entities[i] );
		if ( player && player->weapon.GetEntity() && player->weapon.GetEntity()->IsWorldModel( ent ) ) {
			return true;
		}
	}
	// the elevator under the player, with its doors
	if ( ground && ( root == ground || ( ground->GetTeamMaster() && root->GetTeamMaster() == ground->GetTeamMaster() ) ) ) {
		return true;
	}
	const int n = root->entityNumber - MAX_CLIENTS;
	if ( n >= 0 && n < numNames && wanted[n] ) {
		return true;
	}
	// walked, rolled or was thrown there, or was made by the game. Doors,
	// lifts and machines do not leave their segment.
	const bool moves = n < 0 || n >= numNames || root->IsType( idActor::Type ) || root->IsType( idMoveable::Type )
		|| root->IsType( idItem::Type );
	return moves && !root->IsType( idTrigger::Type ) && SegmentForPoint( root->GetPhysics()->GetAbsBounds().GetCenter() ) == to;
}

void idSegments::StripEntity( idMapEntity *ent ) const {
	static const char *const keep[] = { "name", "classname", "origin", "rotation", "locked" };
	idDict d;
	d.SetGranularity( 1 );
	for ( int i = 0; i < 5; i++ ) {
		const idKeyValue *kv = ent->epairs.FindKey( keep[i] );
		if ( kv ) {
			d.Set( kv->GetKey(), kv->GetValue() );
		}
	}
	ent->epairs.Clear();
	ent->epairs.SetGranularity( 1 );
	ent->epairs = d;
}

void idSegments::StripMap( idMapFile *map ) const {
	for ( int i = 1; Active() && i < map->GetNumEntities(); i++ ) {
		StripEntity( map->GetEntity( i ) );
	}
}

/*
================
idSegments::LoadPlaces

<map>_seg<n>.dcl, see tools/d3dc/d3dc/statics.py. The models belong to the
world as if they were part of its collision.
================
*/
void idSegments::LoadPlaces( void ) {
	FreePlaces();
	if ( !Active() ) {
		return;
	}
	idFile *f = fileSystem->OpenFileRead( SegmentFile( current ) + ".dcl" );
	if ( !f ) {
		return;
	}
	char id[4];
	int numModels = 0, count = 0;
	bool ok = f->Read( id, 4 ) == 4 && memcmp( id, "DCL1", 4 ) == 0;
	f->ReadInt( numModels );
	f->ReadInt( count );
	ok &= numModels >= 0 && numModels <= 4096 && count >= 0 && count <= 16384;
	idStrList models;
	for ( int i = 0; ok && i < numModels; i++ ) {
		int length = 0;
		char name[MAX_STRING_CHARS];
		f->ReadInt( length );
		ok = length > 0 && length < ( int )sizeof( name ) && f->Read( name, length ) == length;
		if ( ok ) {
			name[length] = 0;
			models.Append( idClipModel::CheckModel( name ) ? name : "" );
		}
	}
	places.SetGranularity( 1 );
	places.Resize( ok ? count : 0 );
	for ( int i = 0; ok && i < count; i++ ) {
		int model;
		float v[12];
		ok = f->Read( &model, 4 ) == 4 && f->Read( v, sizeof( v ) ) == sizeof( v );
		model = LittleInt( model );
		ok &= model >= 0 && model < numModels;
		if ( !ok || !models[model].Length() ) {
			continue;
		}
		for ( int j = 0; j < 12; j++ ) {
			v[j] = LittleFloat( v[j] );
		}
		idClipModel *m = new idClipModel( models[model] );
#ifdef DC_TDM
		m->SetContents( CONTENTS_SOLID | CONTENTS_OPAQUE );
#else
		m->SetContents( CONTENTS_SOLID );
#endif
		m->Link( gameLocal.clip, gameLocal.world, 0, idVec3( v[0], v[1], v[2] ),
			idMat3( idVec3( v[3], v[4], v[5] ), idVec3( v[6], v[7], v[8] ), idVec3( v[9], v[10], v[11] ) ) );
		places.Append( m );
	}
	fileSystem->CloseFile( f );
	if ( !ok ) {
		gameLocal.Warning( "%s.dcl is damaged", SegmentFile( current ).c_str() );
	}
}

void idSegments::FreePlaces( void ) {
	places.DeleteContents( true );
}

bool idSegments::ReadWanted( int segment, idList<byte> &wanted ) const {
	idFile *f = fileSystem->OpenFileRead( mapName + ".dcs" );
	if ( !f ) {
		return false;
	}
	const int row = ( numNames + 7 ) >> 3;
	idList<byte> bits;
	bits.SetNum( row );
	// see mapsegments.py directory: head, bounds, areas, names, bits
	const bool ok = f->Seek( 4 + 4 * 4 + 6 * 4 + areaSegment.Num() * 2 + numNames * 4 + segment * row, FS_SEEK_SET ) == 0
		&& f->Read( bits.Ptr(), row ) == row;
	fileSystem->CloseFile( f );
	wanted.SetNum( numNames );
	for ( int i = 0; i < numNames; i++ ) {
		wanted[i] = ( bits[i >> 3] >> ( i & 7 ) ) & 1;
	}
	return ok;
}

/*
================
idSegments::OriginOf

For scripts that ask for the position of something in another segment, such
as a place to put the player. Rare, so it searches the map files.
================
*/
bool idSegments::OriginOf( int entityNum, idVec3 &origin ) const {
	const int n = entityNum - MAX_CLIENTS;
	if ( n < 0 || n >= numNames ) {
		return false;
	}
	for ( int i = 0; i < numSegments; i++ ) {
		idList<byte> wanted;
		if ( !ReadWanted( i, wanted ) || !wanted[n] ) {
			continue;
		}
		char *text;
		if ( fileSystem->ReadFile( SegmentFile( i ) + ".map", ( void ** )&text ) <= 0 ) {
			continue;
		}
		bool found = false;
		for ( const char *p = text; !found && ( p = strstr( p, "\"name\" \"" ) ) != NULL; ) {
			p += 8;
			const char *end = strchr( p, '"' );
			if ( !end ) {
				break;
			}
			if ( NameHash( idStr( p, 0, end - p ) ) == names[n] ) {
				// from the start of the entity to its end
				const char *from = p;
				while ( from > text && *from != '{' ) {
					from--;
				}
				const char *at = strstr( from, "\"origin\" \"" ), *close = strchr( p, '}' );
				found = at && ( !close || at < close ) && sscanf( at + 10, "%f %f %f", &origin.x, &origin.y, &origin.z ) == 3;
				break;
			}
			p = end;
		}
		fileSystem->FreeFile( text );
		if ( found ) {
			return true;
		}
	}
	return false;
}

// only monsters and weapons keep pointers to entity definitions
static void FreeEntityDefs( size_t minSize ) {
	idList<const void *> used;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( idAI::Type ) ) {
			used.Append( static_cast<idAI *>( ent )->DC_ProjectileDef() );
		} else if ( ent->IsType( idWeapon::Type ) ) {
			static_cast<idWeapon *>( ent )->DC_UsedDefs( used );
		}
	}
	declManager->DC_FreeEntityDefs( used, minSize );
}

bool idSegments::Switch( int to ) {
	pending = -1;
	if ( !Active() || to < 0 || to >= numSegments || to == current ) {
		return false;
	}
	const int startTime = Sys_Milliseconds();
	idPlayer *player = Player( leader );
	int i, j;

	DC_HeapStats( "segment: before" );

	// The new map comes when the old one is gone, there is no room for both.
	// The directory knows what is in it.
	idList<byte> wanted;
	if ( !ReadWanted( to, wanted ) ) {
		gameLocal.Warning( "Couldn't load segment %d of %s", to, mapName.c_str() );
		return false;
	}

	// decide first: removing an entity changes what is bound to it
	idEntity *ground = NULL;
	if ( player && player->GetPhysics()->HasGroundContacts() && player->GetPhysics()->GetNumContacts() ) {
		const int g = player->GetPhysics()->GetContact( 0 ).entityNum;
		if ( g >= 0 && g < ENTITYNUM_MAX_NORMAL ) {
			ground = gameLocal.entities[g];
		}
	}
	idList< idEntityPtr<idEntity> > leaving;
	leaving.SetGranularity( 128 );
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
#ifdef DC_HOST_ANALYSIS
		const int num = ent->entityNumber - MAX_CLIENTS;
		if ( getenv( "DC_SEGLOG" ) && Keep( ent, wanted, to, ground ) && ( num < 0 || num >= numNames || !wanted[num] ) ) {
			common->Printf( "[SEGLOG] %d keeps %s (%s) health %d at %s\n", to, ent->name.c_str(), ent->GetClassname(), ent->health, ent->GetPhysics()->GetOrigin().ToString( 0 ) );
		}
#endif
		if ( !Keep( ent, wanted, to, ground ) ) {
#ifdef DC_HOST_ANALYSIS
			if ( getenv( "DC_SEGLOG" ) && ( num < 0 || num >= numNames ) ) {
				common->Printf( "[SEGLOG] %d drops %s (%s) at %s\n", to, ent->name.c_str(), ent->GetClassname(), ent->GetPhysics()->GetOrigin().ToString( 0 ) );
			}
#endif
			idEntityPtr<idEntity> p;
			p = ent;
			leaving.Append( p );
		}
	}

	// remember them
	for ( i = 0; i < numNames; i++ ) {
		if ( ( flags[i] & SEG_PRESENT ) && !gameLocal.entities[MAX_CLIENTS + i] ) {
			flags[i] = SEG_GONE;
			Mem_Free( states[i] );
			states[i] = NULL;
		}
		flags[i] &= ~SEG_LOADED;
	}
	for ( i = 0; i < leaving.Num(); i++ ) {
		idEntity *ent = leaving[i].GetEntity();
		const int n = ent->entityNumber - MAX_CLIENTS;
		if ( n < 0 || n >= numNames ) {
			continue;
		}
		flags[n] &= ~SEG_PRESENT;
		Mem_Free( states[n] );
		states[n] = NULL;
		if ( ( ent->IsType( idAI::Type ) && ent->health <= 0 )
			|| ( ent->IsType( idBrittleFracture::Type ) && static_cast<idBrittleFracture *>( ent )->IsBroken() ) ) {
			flags[n] |= SEG_GONE;
			continue;
		}
		// scripts and doors write into spawnArgs: compare with the map file
		idDict original = ent->spawnArgs;
		const idMapEntity *me = gameLocal.mapFile ? gameLocal.mapFile->FindEntity( ent->name ) : NULL;
		original.SetInt( "locked", 0 );
		if ( me ) {
			original.SetInt( "locked", me->epairs.GetInt( "locked" ) );
			original.Set( "origin", me->epairs.GetString( "origin" ) );
			original.Delete( "rotation" );
			if ( me->epairs.FindKey( "rotation" ) ) {
				original.Set( "rotation", me->epairs.GetString( "rotation" ) );
			}
		}
		idDict state;
		Capture( ent, original, state );
		states[n] = Pack( state );
	}

	// GUIs only they use
	idList<idUserInterface *> guis;
	for ( i = 0; i < leaving.Num(); i++ ) {
		idEntity *ent = leaving[i].GetEntity();
		const renderEntity_t *re = ent->GetRenderEntity();
		for ( j = 0; j < MAX_RENDERENTITY_GUI; j++ ) {
			if ( re->gui[j] ) {
				guis.AddUnique( re->gui[j] );
			}
		}
	}

	// pointers to entities that are not checked by the game
	for ( i = 0; i < 2; i++ ) {
		if ( idPlayer *p = Player( i ) ) {
			p->focusGUIent = NULL;
			p->focusUI = NULL;
			p->focusCharacter = NULL;
			p->focusVehicle = NULL;
		}
	}
	gameLocal.lastGUIEnt = NULL;

	DC_HoldSounds( true );
	const int numLeaving = leaving.Num();
	for ( i = 0; i < leaving.Num(); i++ ) {
		idEntity *ent = leaving[i].GetEntity();
		if ( ent ) {
			idThread::DC_EntityGone( ent->entityNumber );
			for ( j = 0; j < 2; j++ ) {
				idPlayer *p = Player( j );
				if ( p && p->privateCameraView == ent ) {
					p->privateCameraView = NULL;
				}
			}
			for ( idEntity *l = gameLocal.spawnedEntities.Next(); l; l = l->spawnNode.Next() ) {
				if ( l->IsType( idLight::Type ) && static_cast<idLight *>( l )->lightParent == ent ) {
					static_cast<idLight *>( l )->lightParent = NULL;
				} else if ( l->IsType( idDoor::Type ) && static_cast<idDoor *>( l )->companionDoor == ent ) {
					static_cast<idDoor *>( l )->companionDoor = NULL;
				}
			}
			delete ent;
		}
	}
	leaving.Clear();
	delete gameLocal.mapFile;
	gameLocal.mapFile = NULL;

	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		const renderEntity_t *re = ent->GetRenderEntity();
		for ( j = 0; j < MAX_RENDERENTITY_GUI; j++ ) {
			guis.Remove( re->gui[j] );
		}
	}
	for ( i = 0; i < guis.Num(); i++ ) {
		for ( j = 0; j < declManager->GetNumDecls( DECL_MATERIAL ); j++ ) {
			const idMaterial *m = static_cast<const idMaterial *>( declManager->DC_ParsedDecl( DECL_MATERIAL, j ) );
			if ( m && m->GlobalGui() == guis[i] ) {
				break;
			}
		}
		if ( j == declManager->GetNumDecls( DECL_MATERIAL ) ) {
			uiManager->DeAlloc( guis[i] );
		}
	}

	FreePlaces();

	// collision models nobody uses, the world and the AI data; then the new ones
	idList<bool> used;
	used.AssureSize( collisionModelManager->DC_NumModels(), false );
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		const idPhysics *phys = ent->GetPhysics();
		for ( j = 0; j < phys->GetNumClipModels(); j++ ) {
			const idClipModel *cm = phys->GetClipModel( j );
			if ( cm && !cm->IsTraceModel() && !cm->IsRenderModel() && cm->Handle() > 0 && cm->Handle() < used.Num() ) {
				used[cm->Handle()] = true;
			}
		}
	}
	idClipModel::DC_FreeUnusedTraceModels();
	gameLocal.clip.DC_MarkModels( used );
	collisionModelManager->DC_FreeModels( used.Ptr() );
	for ( i = 0; i < gameLocal.aasList.Num(); i++ ) {
		gameLocal.aasList[i]->DC_LeaveSegment();
	}
	// animations and ragdolls by definition; parsed again when needed
	idList<const idDecl *> modelDefs;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		if ( ent->GetAnimator() && ent->GetAnimator()->ModelDef() ) {
			modelDefs.AddUnique( ent->GetAnimator()->ModelDef() );
		}
	}
	static const declType_t purge[] = { DECL_MODELDEF, DECL_AF };
	for ( i = 0; i < 2; i++ ) {
		for ( j = 0; j < declManager->GetNumDecls( purge[i] ); j++ ) {
			idDecl *decl = declManager->DC_ParsedDecl( purge[i], j );
			if ( decl && !modelDefs.Find( decl ) ) {
				decl->FreeData();
				decl->Invalidate();
			}
		}
	}
	animationLib.FlushUnusedAnims();
	// scripts do not run now: all their pages can go
	gameLocal.program.DC_TrimStatements( 0 );
	gameLocal.program.DC_TrimStatements( 0 );
	// smoke in the air points to a stage of its particle system, not to the
	// system: the search would not see that
	gameLocal.smokeParticles->Shutdown();
	gameLocal.smokeParticles->Init();
	FreeEntityDefs( 0 );
	if ( gameSoundWorld ) {
		gameSoundWorld->DC_TrimEmitters();
	}
	extern void DC_FreeUnusedMedia( void );
	DC_FreeUnusedMedia();
	DC_HeapStats( "segment: old one freed" );

	current = to;
	idMapFile *newMap = new idMapFile;
	gameLocal.mapFile = newMap;
	if ( !newMap->Parse( SegmentFile( to ) + ".map" ) ) {
		gameLocal.Error( "Couldn't load segment %d of %s", to, mapName.c_str() );
	}
	newMap->RemovePrimitiveData();
	collisionModelManager->DC_LoadSegment( newMap->GetName(), newMap->GetGeometryCRC() );
	LoadPlaces();
	gameLocal.LoadAAS();

	// doors that stayed close their AI areas again
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( idDoor::Type ) ) {
			static_cast<idDoor *>( ent )->SetAASAreaState( static_cast<idDoor *>( ent )->aas_area_closed );
		}
	}

	// spawn what is missing, as at the start of a map
	const gameState_t oldState = gameLocal.gamestate;
	gameLocal.gamestate = GAMESTATE_STARTUP;
	idList<int> spawned;
	spawned.SetGranularity( 128 );
	for ( i = 1; i < newMap->GetNumEntities(); i++ ) {
		idDict args = newMap->GetEntity( i )->epairs;
		const char *name = args.GetString( "name" );
		const int n = EntityNum( name );
		InFile( name );
		if ( gameLocal.InhibitEntitySpawn( args ) || idStr::Icmp( name, "dc_segment_start" ) == 0 || ( n && !MaySpawn( n ) ) ) {
			continue;
		}
		if ( n ) {
			args.SetInt( "spawn_entnum", n );
			if ( states[n - MAX_CLIENTS] ) {
				idDict state;
				Unpack( states[n - MAX_CLIENTS], state );
				BeforeSpawn( state, args );
			}
			Spawned( n );
			spawned.Append( n );
		}
		gameLocal.CacheDictionaryMedia( &args );
		gameLocal.SpawnEntityDef( args );
		StripEntity( newMap->GetEntity( i ) );
		if ( ( i & 3 ) == 0 ) {
			R_DC_MoveAllGeometry();		// not all of it in main memory at once
		}
		if ( n && gameLocal.entities[n] && gameLocal.entities[n]->IsType( idAI::Type ) ) {
			FreeEntityDefs( 16 * 1024 );	// theirs take 800 KB together
		}
	}
	gameLocal.gamestate = oldState;
	delete[] gameLocal.locationEntities;
	gameLocal.locationEntities = NULL;
	gameLocal.SpreadLocations();

	// they find their targets and masters
	idEvent::ServiceEvents();

	for ( i = 0; i < spawned.Num(); i++ ) {
		const int n = spawned[i] - MAX_CLIENTS;
		if ( gameLocal.entities[spawned[i]] && states[n] ) {
			idDict state;
			Unpack( states[n], state );
			Apply( gameLocal.entities[spawned[i]], state );
#if defined( DC_HOST_ANALYSIS ) || defined( DC_SEGTOUR )
			if ( segTest ) {
				CheckState( gameLocal.entities[spawned[i]], state );
			}
#endif
		}
		Mem_Free( states[n] );
		states[n] = NULL;
	}
	// those that stayed can have targets among them
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		if ( ent->spawnArgs.MatchPrefix( "target" ) ) {
			ent->FindTargets();
		}
	}
	RunQueue();
	// monsters and people need theirs only to spawn; those of damage and
	// projectiles stay, to read them in a fight would take too long
	FreeEntityDefs( 16 * 1024 );
	R_DC_MoveAllGeometry();

	// During a cinematic only its own entities think, see idGameLocal::RunFrame.
	// The PC has the whole map by then and has run a few steps of it, but these
	// have not shown themselves to the renderer yet: the hangar of the intro was
	// without roof, rock and lamps. People need their first animation too.
	if ( gameLocal.inCinematic ) {
		const bool newFrame = gameLocal.isNewFrame;
		gameLocal.isNewFrame = true;
		for ( i = 0; i < spawned.Num() * 3; i++ ) {
			idEntity *ent = gameLocal.entities[spawned[i % spawned.Num()]];
			if ( ent && !ent->cinematic && !ent->IsHidden() && ent->IsType( idActor::Type ) ) {
				ent->Think();
			}
		}
		// crates drop onto what is below them, ten steps as in idSessionLocal::ExecuteMapChange
		const int time = gameLocal.time, previousTime = gameLocal.previousTime;
		for ( int step = 0; step < 10; step++ ) {
			gameLocal.previousTime = gameLocal.time;
			gameLocal.time += USERCMD_MSEC;
			for ( i = 0; i < spawned.Num(); i++ ) {
				idEntity *ent = gameLocal.entities[spawned[i]];
				if ( ent && !ent->cinematic && ent->IsType( idMoveable::Type ) && ( ent->thinkFlags & TH_PHYSICS ) ) {
					ent->Think();
				}
			}
		}
		gameLocal.time = time;
		gameLocal.previousTime = previousTime;
		// heads and what they hold are no entities of the map
		for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
			const idEntity *root = ent->GetBindMaster() ? ent->GetBindMaster() : ent;
			if ( !ent->cinematic && !root->IsType( idPlayer::Type ) && !root->IsType( idWeapon::Type ) ) {
				ent->Present();
			}
		}
		gameLocal.isNewFrame = newFrame;
	}

	if ( gameLocal.Coop() && !gameLocal.inCinematic ) {
		GatherPlayers();
	}
	for ( i = 0; i < 2; i++ ) {
		if ( const idPlayer *p = Player( i ) ) {
			lastInside[i] = p->GetPhysics()->GetOrigin();
			const int at = SegmentForPoint( lastInside[i] + idVec3( 0, 0, 16 ) );
			if ( at >= 0 && at != current && gameLocal.inCinematic ) {
				// only the camera is here: back as soon as it is done
				lastInside[i].z += 2.0f * LEAVE_DISTANCE;
			}
		}
	}
	int numStates = 0, bytes = 0;
	for ( i = 0; i < numNames; i++ ) {
		if ( states[i] ) {
			numStates++;
			bytes += strlen( states[i] ) + 1;
		}
	}
	DC_HeapStats( "segment: loaded" );
	gameLocal.Printf( "[DC] segment %d: %d entities left, %d spawned, %d states (%d bytes), %d calls waiting, %d script pages, %d ms\n",
		current, numLeaving, spawned.Num(), numStates, bytes, queue.Num(), gameLocal.program.DC_ResidentStatements(), Sys_Milliseconds() - startTime );
	DC_HoldSounds( false );
	return true;
}

// NULL for the second one without two players
idPlayer *idSegments::Player( int n ) const {
	return n == 0 ? gameLocal.GetLocalPlayer() : gameLocal.Coop() ? static_cast<idPlayer *>( gameLocal.entities[n] ) : NULL;
}

/*
================
idSegments::GatherPlayers

Only one segment is loaded: whoever is not in it comes to the player who is,
also from the dead, where a body would have no floor. A few steps behind in
the doorway are fine.
================
*/
void idSegments::GatherPlayers( void ) {
	bool inside[2], alive[2];
	for ( int i = 0; i < 2; i++ ) {
		alive[i] = Player( i )->health > 0;
		inside[i] = alive[i] && SegmentForPoint( Player( i )->GetPhysics()->GetOrigin() + idVec3( 0, 0, 16 ) ) == current;
	}
	if ( inside[leader ^ 1] ? !inside[leader] : !alive[leader] ) {
		leader ^= 1;			// a teleport took only one of them
	}
	idPlayer *first = Player( leader ), *other = Player( leader ^ 1 );
	if ( !alive[leader] || inside[leader ^ 1] ) {
		return;
	}
	if ( other->health <= 0 ) {
		other->Revive( first );
	} else if ( ( other->GetPhysics()->GetOrigin() - first->GetPhysics()->GetOrigin() ).LengthSqr() > Square( 2.0f * LEAVE_DISTANCE ) ) {
		other->JoinPartner( first );
	}
}

/*
================
idSegments::Frame

The player may be a little beyond the border, both segments have the floor
there. So walking to and fro in a doorway does not load every time.
================
*/
void idSegments::Frame( void ) {
#ifdef DC_SEGTOUR
	DC_SegmentTest();
#endif
	if ( !Active() || gameLocal.isMultiplayer ) {
		return;
	}
	bool alive = false;
	for ( int i = 0; i < 2; i++ ) {
		alive |= Player( i ) && Player( i )->health > 0;
	}
	if ( !alive || gameLocal.inCinematic ) {
		pending = -1;
		return;
	}
	if ( pending >= 0 ) {
		// a picture with "Loading" comes first
		if ( shown || ++pendingFrames > 10 ) {
			Switch( pending );
		}
		return;
	}
#if defined( DC_HOST_ANALYSIS ) || defined( DC_SEGTOUR )
	const int called = segTest ? -1 : Called();		// the tour goes its own way
#else
	const int called = Called();
#endif
	if ( called >= 0 ) {
		leader = 0;
		pending = called;
		pendingFrames = 0;
		shown = false;
		return;
	}
	for ( int i = 0; i < 2; i++ ) {
		const idPlayer *player = Player( i );
		if ( !player || player->health <= 0 ) {
			continue;
		}
		const idVec3 org = player->GetPhysics()->GetOrigin();
		const int seg = SegmentForPoint( org + idVec3( 0, 0, 16 ) );
		if ( seg == current ) {
			lastInside[i] = org;
		} else if ( seg >= 0 && ( org - lastInside[i] ).LengthSqr() > Square( LEAVE_DISTANCE ) ) {
			leader = i;			// the other one comes along
			pending = seg;
			pendingFrames = 0;
			shown = false;
			return;
		}
	}
}

/*
===============================================================================

	Savegames

===============================================================================
*/

void idSegments::Save( idSaveGame *savefile ) const {
	int i, n;

	savefile->WriteInt( numNames );
	if ( !numNames ) {
		return;
	}
	savefile->WriteInt( current );
	savefile->Write( flags.Ptr(), numNames );
	for ( i = n = 0; i < numNames; i++ ) {
		n += states[i] != NULL;
	}
	savefile->WriteInt( n );
	for ( i = 0; i < numNames; i++ ) {
		if ( states[i] ) {
			savefile->WriteInt( i );
			savefile->WriteString( states[i] );
		}
	}
	savefile->WriteInt( queue.Num() );
	for ( i = 0; i < queue.Num(); i++ ) {
		const queued_t &q = queue[i];
		savefile->WriteInt( q.entityNum );
		savefile->WriteString( q.ev->GetName() );
		for ( n = 0; n < 8; n++ ) {
			savefile->WriteFloat( q.values[n] );
		}
		for ( n = 0; n < 2; n++ ) {
			savefile->WriteString( q.strings[n] );
			q.ents[n].Save( savefile );
		}
	}
}

void idSegments::Restore( idRestoreGame *savefile ) {
	int i, n, num, count;

	Clear();
	savefile->ReadInt( count );
	if ( !count ) {
		return;
	}
	if ( count < 0 || count > MAX_GENTITIES ) {
		savefile->Error( "idSegments::Restore: bad number of entities" );
	}
	savefile->ReadInt( current );
	flags.SetNum( count );
	savefile->Read( flags.Ptr(), count );
	states.AssureSize( count, NULL );
	savefile->ReadInt( num );
	for ( i = 0; i < num; i++ ) {
		savefile->ReadInt( n );
		if ( n < 0 || n >= count || states[n] ) {
			savefile->Error( "idSegments::Restore: bad entity" );
		}
		idStr state;
		savefile->ReadString( state );
		states[n] = Mem_CopyString( state );
	}
	savefile->ReadInt( num );
	for ( i = 0; i < num; i++ ) {
		queued_t q;
		idStr name;
		savefile->ReadInt( q.entityNum );
		savefile->ReadString( name );
		q.ev = idEventDef::FindEvent( name );
		for ( n = 0; n < 8; n++ ) {
			savefile->ReadFloat( q.values[n] );
		}
		for ( n = 0; n < 2; n++ ) {
			savefile->ReadString( q.strings[n] );
			q.ents[n].Restore( savefile );
		}
		if ( q.ev && q.entityNum >= MAX_CLIENTS && q.entityNum < MAX_CLIENTS + count ) {
			queue.Append( q );
		}
	}
	restored = true;
}

#if defined( DC_HOST_ANALYSIS ) || defined( DC_SEGTOUR )
/*
================
DC_SegmentTest

DC_SEGTEST=1: visits every segment of the map twice through the border check
of the game and compares what comes back with what was there, then quits.
DC_SEGTEST=n: n frames in each segment.
================
*/
void DC_SegmentTest( void ) {
#ifdef DC_HOST_ANALYSIS
	static const int frames = Max( 20, atoi( getenv( "DC_SEGTEST" ) ) );
	static const bool save = !getenv( "DC_SEGNOSAVE" );
#else
	static const int frames = 40;		// make OPT="-Os -DDC_SEGTOUR"
	static const bool save = false;
#endif
	static int step = 0, wait = 0, bad = 0;
	static idVec3 target;
	static bool loading = false;
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player || !dcSegments.Active() || gameLocal.time < 1000 ) {
		return;
	}
	segTest = true;
	player->fl.takedamage = false;
	if ( gameLocal.inCinematic ) {
		gameLocal.SkipCinematic();
		return;
	}
	if ( wait-- > 0 ) {
		return;
	}
	const int n = dcSegments.NumSegments();
	if ( step > 0 && dcSegments.Current() != ( step - 1 ) % n ) {
		bad++;
		common->Printf( "[SEGTEST] segment %d not reached, in %d, at %s from %s\n", ( step - 1 ) % n, dcSegments.Current(),
			player->GetPhysics()->GetOrigin().ToString( 0 ), target.ToString( 0 ) );
	}
	static bool saved = false;
	if ( step == n && !saved && save ) {
		saved = true;				// the second round goes on from a savegame
		dcSegments.PrintStates( "saved" );
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "saveGame segtest\nloadGame segtest\n" );
		wait = 5;
		loading = true;
		return;
	}
	if ( loading ) {
		loading = false;
		dcSegments.PrintStates( "loaded" );
	}
	if ( step == 2 * n ) {
		common->Printf( "[SEGTEST] %d segments twice, %d not reached, %d states differ\n", n, bad, segTestBad );
#ifdef DC_HOST_ANALYSIS
		common->Quit();
#endif
		step++;
	}
	if ( step > 2 * n ) {
		return;
	}
	idMapFile *map = new idMapFile;
	idVec3 to = vec3_origin;
	const idVec3 here = player->GetPhysics()->GetOrigin();
	if ( map->Parse( va( "%s_seg%d.map", dcSegments.MapName(), step % n ) ) ) {
		for ( int i = 1; i < map->GetNumEntities(); i++ ) {
			const idDict &e = map->GetEntity( i )->epairs;
			const idVec3 org = e.GetVector( "origin" );
			if ( e.FindKey( "origin" ) && dcSegments.SegmentForPoint( org + idVec3( 0, 0, 17 ) ) == step % n ) {
				// far enough to count as left
				if ( to == vec3_origin || ( org - here ).LengthSqr() > ( to - here ).LengthSqr() ) {
					to = org + idVec3( 0, 0, 1 );
				}
			}
		}
	}
	delete map;
	step++;
	wait = frames;
	if ( to == vec3_origin ) {		// nothing in it to stand at
		dcSegments.Switch( ( step - 1 ) % n );
		wait = 0;
		return;
	}
	target = to;
	player->GetPhysics()->SetOrigin( to );
	player->GetPhysics()->SetLinearVelocity( vec3_origin );
}
#endif

/*
================
DC_SegmentLoading

For the platform code: 1 = write "Loading" over the picture, 2 = on black,
a camera or a teleport waits for its segment
================
*/
int DC_SegmentLoading( void ) {
	const bool pending = dcSegments.Pending();
	return dcSegments.Called() >= 0 && !gameLocal.inCinematic ? 2 : pending;
}

#endif
