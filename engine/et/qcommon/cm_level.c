/*
(c) 2026 Pascal Papara. GPL-3.0-or-later like the engine.

The collision model of a level that et/tools/etdata/level.py has prepared. Every
part is a file that goes to memory as it is. What the renderer needs as well it
gets from here. Takes the place of cm_load.c and cm_patch.c.
*/
#include "cm_local.h"

clipMap_t cm;
int c_pointcontents;
int c_traces, c_brush_traces, c_patch_traces;
cvar_t *cm_noAreas, *cm_noCurves, *cm_playerCurveClip, *cm_optimize;
cbrush_t *box_brush;
int box_contents;
static cmodel_t box_model;
static vec3_t box_bounds[2];
static cmHead_t head;

/* The part of a level. In slow memory if there is some, see RT_SlowAlloc(). */
void *CM_ReadPart( const char *name, int part, int size, qboolean slow ) {
	char file[MAX_QPATH];
	fileHandle_t f;
	byte *data = NULL;

	if ( !size ) {
		return NULL;
	}
	COM_StripExtension( name, file );
	Q_strcat( file, sizeof( file ), va( "/%02i", part ) );
	if ( FS_FOpenFileRead( file, &f, qfalse ) < size ) {
		Com_Error( ERR_DROP, "%s: missing or of the wrong size", file );
	}
	if ( slow ) {
		int slot = part == PART_VISIBILITY ? SLOW_VIS : part == PART_GRID ? SLOW_GRID : SLOW_ENTITIES;
		data = RT_SlowAlloc( slot, ( size + 3 ) & ~3 );
		if ( data ) {
			static int piece[1024];
			int at;
			for ( at = 0; at < size; at += sizeof( piece ) ) {
				int n = size - at < (int)sizeof( piece ) ? size - at : (int)sizeof( piece );
				FS_Read( piece, n, f );
				RT_SlowWrite( data + at, piece, ( n + 3 ) & ~3 );
			}
		}
	}
	if ( !data ) {
		data = Hunk_Alloc( size + 4, h_high );
		FS_Read( data, size, f );
	}
	FS_FCloseFile( f );
	return data;
}
const cmHead_t *CM_Head( void ) { return &head; }
const cNode_t *CM_Nodes( int *count ) { *count = cm.numNodes; return cm.nodes; }
const cLeaf_t *CM_Leafs( int *count ) { *count = cm.numLeafs; return cm.leafs; }
const unsigned short *CM_LeafSurfaces( void ) { return cm.leafsurfaces; }
cplane_t *CM_Planes( void ) { return cm.planes; }
dshader_t *CM_Shaders( int *count ) { *count = cm.numShaders; return cm.shaders; }
const cmodel_t *CM_Models( int *count ) { *count = cm.numSubModels; return cm.cmodels; }

/* ------------------------------------------------------------- brushes */
/* The brushes keep 16 bit of the number of the test. */
void CM_NextCheck( void ) {
	if ( ++cm.checkcount > 65535 ) {
		int i;
		for ( i = 0; i < cm.numBrushes; i++ ) {
			cm.brushes[i].checkcount = 0;
		}
		cm.checkcount = 1;
	}
}
void CM_Bounds( const cbrush_t *b, vec3_t bounds[2] ) {
	if ( b == box_brush ) {
		VectorCopy( box_bounds[0], bounds[0] );
		VectorCopy( box_bounds[1], bounds[1] );
		return;
	}
	VectorMA( head.brushOrigin, head.brushScale, b->bounds[0], bounds[0] );
	VectorMA( head.brushOrigin, head.brushScale, b->bounds[1], bounds[1] );
}
/* The order of the first six: -x x -y y -z z */
void CM_Side( const cbrush_t *b, vec3_t bounds[2], int i, cplane_t *p ) {
	if ( i < 6 ) {
		int axis = i >> 1;
		VectorClear( p->normal );
		if ( i & 1 ) {
			p->normal[axis] = 1;
			p->dist = bounds[1][axis];
			p->type = axis;
			p->signbits = 0;
		} else {
			p->normal[axis] = -1;
			p->dist = -bounds[0][axis];
			p->type = PLANE_NON_AXIAL;
			p->signbits = 1 << axis;
		}
	} else {
		const cbrushside_t *s = &cm.brushsides[CM_FirstSide( b ) + i - 6];
		/* the sides of an octahedron folded to a square */
		float x = ( (int)( s->normal & 8191 ) - 4096 ) * ( 1.0f / 4095 ), y = ( (int)( s->normal >> 13 & 8191 ) - 4096 ) * ( 1.0f / 4095 );
		float ax = fabs( x ), ay = fabs( y );
		p->normal[2] = 1 - ax - ay;
		if ( p->normal[2] < 0 ) {
			p->normal[0] = x >= 0 ? 1 - ay : ay - 1;
			p->normal[1] = y >= 0 ? 1 - ax : ax - 1;
		} else {
			p->normal[0] = x;
			p->normal[1] = y;
		}
		VectorNormalizeFast( p->normal );
		p->dist = s->dist;
		p->type = PLANE_NON_AXIAL;
		p->signbits = ( p->normal[0] < 0 ) | ( p->normal[1] < 0 ) << 1 | ( p->normal[2] < 0 ) << 2;
	}
}
int CM_SideFlags( const cbrush_t *b, int i ) {
	if ( b == box_brush ) {
		return 0;
	}
	if ( i >= 6 ) {
		return cm.sideFlags[cm.brushsides[CM_FirstSide( b ) + i - 6].normal >> 26];
	}
	return cm.shaders[cm.axial[b->axial * 6 + i]].surfaceFlags;
}

/* --------------------------------------------------------------- level */
void CM_LoadMap( const char *name, qboolean clientload, int *checksum ) {
	fileHandle_t f;
	int i, *vis;

	if ( !name || !name[0] ) {
		Com_Error( ERR_DROP, "CM_LoadMap: NULL name" );
	}
	cm_noAreas = Cvar_Get( "cm_noAreas", "0", CVAR_CHEAT );
	if ( !strcmp( cm.name, name ) && clientload ) {
		*checksum = head.checksum;
		return;
	}
	memset( &cm, 0, sizeof( cm ) );
	if ( FS_FOpenFileRead( name, &f, qfalse ) < (int)sizeof( head ) ) {
		Com_Error( ERR_DROP, "Couldn't load %s", name );
	}
	FS_Read( &head, sizeof( head ), f );
	FS_FCloseFile( f );
	if ( head.ident != CM_IDENT ) {
		Com_Error( ERR_DROP, "%s is not made for this version", name );
	}
	*checksum = head.checksum;

#define PART( to, count, part ) cm.to = CM_ReadPart( name, part, head.size[part], qfalse ); cm.count = head.size[part] / sizeof( *cm.to )
	PART( shaders, numShaders, PART_SHADERS );
	PART( planes, numPlanes, PART_PLANES );
	PART( nodes, numNodes, PART_NODES );
	PART( leafs, numLeafs, PART_LEAFS );
	PART( leafsurfaces, numLeafSurfaces, PART_LEAFSURFACES );
	PART( cmodels, numSubModels, PART_MODELS );
	PART( brushsides, numBrushSides, PART_SIDES );
	cm.sideFlags = (const int *)cm.brushsides;
	cm.brushsides = (cbrushside_t *)( cm.sideFlags + 64 );
	cm.numBrushSides -= 64 * sizeof( int ) / sizeof( *cm.brushsides );
	cm.axial = CM_ReadPart( name, PART_AXIAL, head.size[PART_AXIAL], qfalse );
	if ( cm.numSubModels > MAX_SUBMODELS - 2 ) {
		Com_Error( ERR_DROP, "MAX_SUBMODELS exceeded" );
	}
	/* these two with one more for CM_TempBoxModel() */
#define PART1( to, count, part ) \
	cm.count = head.size[part] / sizeof( *cm.to ); \
	cm.to = Hunk_Alloc( head.size[part] + sizeof( *cm.to ), h_high ); \
	COM_StripExtension( name, file ); \
	if ( FS_FOpenFileRead( va( "%s/%02i", file, part ), &f, qfalse ) < head.size[part] ) { \
		Com_Error( ERR_DROP, "%s: a part is missing", name ); \
	} \
	FS_Read( cm.to, head.size[part], f ); \
	FS_FCloseFile( f )
	{
		char file[MAX_QPATH];
		PART1( leafbrushes, numLeafBrushes, PART_LEAFBRUSHES );
		PART1( brushes, numBrushes, PART_BRUSHES );
	}
	for ( i = 0; i < cm.numSubModels; i++ ) {
		cmodel_t *m = &cm.cmodels[i];
		int k;
		for ( k = 0; k < 3; k++ ) {         // spread the mins / maxs by a pixel
			m->mins[k] -= 1;
			m->maxs[k] += 1;
		}
		m->leaf.cluster = m->leaf.area = 0;
		m->leaf.firstLeafBrush = m->firstLeafBrush;
		m->leaf.numLeafBrushes = m->numLeafBrushes;
		m->leaf.firstLeafSurface = m->leaf.numLeafSurfaces = 0;
	}
	for ( i = 0; i < cm.numLeafs; i++ ) {
		if ( cm.leafs[i].cluster >= cm.numClusters ) {
			cm.numClusters = cm.leafs[i].cluster + 1;
		}
		if ( cm.leafs[i].area >= cm.numAreas ) {
			cm.numAreas = cm.leafs[i].area + 1;
		}
	}
	cm.areas = Hunk_Alloc( cm.numAreas * sizeof( *cm.areas ), h_high );
	cm.areaPortals = Hunk_Alloc( cm.numAreas * cm.numAreas * sizeof( *cm.areaPortals ), h_high );
	cm.entityString = CM_ReadPart( name, PART_ENTITIES, head.size[PART_ENTITIES], qtrue );
	cm.numEntityChars = head.size[PART_ENTITIES];

	CM_ForgetVis();
	vis = CM_ReadPart( name, PART_VISIBILITY, head.size[PART_VISIBILITY], qtrue );
	if ( vis ) {
		cm.vised = qtrue;
		cm.numClusters = vis[0];
		cm.clusterBytes = vis[1];
		cm.visibility = (byte *)( vis + 2 );
	} else {
		cm.clusterBytes = ( cm.numClusters + 31 ) & ~31;
		cm.visibility = Hunk_Alloc( cm.clusterBytes, h_high );
		memset( cm.visibility, 255, cm.clusterBytes );
	}

	box_brush = &cm.brushes[cm.numBrushes];
	memset( box_brush, 0, sizeof( *box_brush ) );
	box_contents = CONTENTS_BODY;
	memset( &box_model, 0, sizeof( box_model ) );
	box_model.leaf.numLeafBrushes = 1;
	box_model.leaf.firstLeafBrush = cm.numLeafBrushes;
	cm.leafbrushes[cm.numLeafBrushes] = cm.numBrushes;

	CM_FloodAreaConnections();
	if ( !clientload ) {
		Q_strncpyz( cm.name, name, sizeof( cm.name ) );
	}
}
void CM_ClearMap( void ) {
	Com_Memset( &cm, 0, sizeof( cm ) );
}

/* -------------------------------------------------------------- models */
cmodel_t *CM_ClipHandleToModel( clipHandle_t handle ) {
	if ( handle >= 0 && handle < cm.numSubModels ) {
		return &cm.cmodels[handle];
	}
	if ( handle != BOX_MODEL_HANDLE && handle != CAPSULE_MODEL_HANDLE ) {
		Com_Error( ERR_DROP, "CM_ClipHandleToModel: bad handle %i", handle );
	}
	return &box_model;
}
clipHandle_t CM_InlineModel( int index ) {
	if ( index < 0 || index >= cm.numSubModels ) {
		Com_Error( ERR_DROP, "CM_InlineModel: bad number" );
	}
	return index;
}
int CM_NumClusters( void ) { return cm.numClusters; }
int CM_NumInlineModels( void ) { return cm.numSubModels; }
char *CM_EntityString( void ) { return cm.entityString; }
int CM_LeafCluster( int leafnum ) {
	if ( leafnum < 0 || leafnum >= cm.numLeafs ) {
		Com_Error( ERR_DROP, "CM_LeafCluster: bad number" );
	}
	return cm.leafs[leafnum].cluster;
}
int CM_LeafArea( int leafnum ) {
	if ( leafnum < 0 || leafnum >= cm.numLeafs ) {
		Com_Error( ERR_DROP, "CM_LeafArea: bad number" );
	}
	return cm.leafs[leafnum].area;
}
clipHandle_t CM_TempBoxModel( const vec3_t mins, const vec3_t maxs, int capsule ) {
	VectorCopy( mins, box_model.mins );
	VectorCopy( maxs, box_model.maxs );
	if ( capsule ) {
		return CAPSULE_MODEL_HANDLE;
	}
	VectorCopy( mins, box_bounds[0] );
	VectorCopy( maxs, box_bounds[1] );
	return BOX_MODEL_HANDLE;
}
void CM_SetTempBoxModelContents( int contents ) {
	box_contents = contents;
}
void CM_ModelBounds( clipHandle_t model, vec3_t mins, vec3_t maxs ) {
	cmodel_t *m = CM_ClipHandleToModel( model );
	VectorCopy( m->mins, mins );
	VectorCopy( m->maxs, maxs );
}
