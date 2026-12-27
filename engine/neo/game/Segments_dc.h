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

#ifndef __SEGMENTS_DC_H__
#define __SEGMENTS_DC_H__

/*
	Dreamcast port: a map is cut into segments (tools/d3dc/mapsegments.py),
	of which one is in memory. The game keeps running when the player walks
	into the next one: player, weapons, scripts and the entities without a
	place stay, the collision, the AI data and the other entities are
	exchanged.

	Every named entity of the whole map has a fixed entity number, so script
	variables stay valid while it is not there. What changed about an entity
	(taken, dead, locked, open, moved, ...) is kept in a small dictionary and
	applied when it returns. Script calls and triggers for an entity of
	another segment wait until that segment is loaded; cameras and teleports
	take the player's view or place, their segment is loaded at once.
*/

class idSegments {
public:
						idSegments( void );

	bool				Active( void ) const { return numNames > 0; }

						// before the map is loaded: the file to load for it
	idStr				Begin( const char *mapName );
	void				End( void );

						// name of the map without the segment
	const char *		MapName( void ) const { return mapName.c_str(); }
	idBounds			WorldBounds( void ) const { return bounds; }
	int					FirstDynamic( void ) const { return MAX_CLIENTS + numNames; }

						// fixed entity number of a named map entity, 0 = none
	int					EntityNum( const char *name ) const;
	bool				IsAway( int entityNum ) const;
	bool				MaySpawn( int entityNum ) const;
	void				InFile( const char *name );
	void				Spawned( int entityNum );

						// for entities of segments that are not loaded
	void				QueueEvent( int entityNum, const idEventDef *ev, const intptr_t *data );
	void				QueueActivate( const idEntity *from );
						// where the map file puts them
	bool				OriginOf( int entityNum, idVec3 &origin ) const;

						// every game frame before the entities think
	void				Frame( void );
	bool				Switch( int to );
						// a switch follows with the next game frame
	bool				Pending( void ) { shown = true; return pending >= 0; }
						// the segment of a triggered camera or teleport, -1 = none
	int					Called( void ) const;
	int					Current( void ) const { return current; }
	int					NumSegments( void ) const { return numSegments; }
	int					SegmentForPoint( const idVec3 &p ) const;

						// what the map file says about the entities is in them now;
						// keeps only what Capture compares with
	void				StripMap( idMapFile *map ) const;
						// collision of the decoration that is drawn with the map
	void				LoadPlaces( void );
	void				FreePlaces( void );

	void				Save( idSaveGame *savefile ) const;
	void				Restore( idRestoreGame *savefile );

private:
	struct queued_t {
		int						entityNum;
		const idEventDef *		ev;
		idEntityPtr<idEntity>	ents[2];
		float					values[8];
		idStr					strings[2];
	};

	idStr				mapName;
	idBounds			bounds;
	int					numSegments;
	int					current;
	int					start;
	int					pending;
	int					pendingFrames;
	bool				shown;				// the picture says so
	bool				restored;
	idList<unsigned short>	areaSegment;
	int					numNames;
	idList<unsigned int>	names;			// sorted hashes
	idList<byte>		flags;				// per name, SEG_*
	idList<char *>		states;				// per name, NULL = as in the map
	idList<queued_t>	queue;
	idVec3				lastInside[2];		// per player
	int					leader;				// the player who goes to the next segment
	struct call_t {
		unsigned short	entity;				// index of the name
		unsigned short	segment;
	};
	idList<idClipModel *>	places;
	idList<call_t>		calls;				// cameras and teleports

	idStr				SegmentFile( int n ) const;
	void				Clear( void );
	void				ClearStates( void );
	void				StripEntity( idMapEntity *ent ) const;
	bool				ReadWanted( int segment, idList<byte> &wanted ) const;
	bool				Keep( idEntity *ent, const idList<byte> &wanted, int to, const idEntity *ground ) const;
	void				Capture( idEntity *ent, const idDict &original, idDict &d ) const;
	void				BeforeSpawn( const idDict &state, idDict &args ) const;
	void				Apply( idEntity *ent, const idDict &state ) const;
	void				RunQueue( void );
	class idPlayer *	Player( int n ) const;
	void				GatherPlayers( void );
#if defined( DC_HOST_ANALYSIS ) || defined( DC_SEGTOUR )
public:
	void				PrintStates( const char *what ) const;
private:
	void				CheckState( idEntity *ent, const idDict &want ) const;
#endif
};

extern idSegments		dcSegments;
#if defined( DC_HOST_ANALYSIS ) || defined( DC_SEGTOUR )
void					DC_SegmentTest( void );
#endif

#endif /* !__SEGMENTS_DC_H__ */
