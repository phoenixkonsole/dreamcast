/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

/*
===============================================================================

	Dreamcast port: binary collision models (.dcm).

	The converter (tools/d3dc/d3dc/collision.py) writes the content of a .cm
	file in binary. Loading the text needs the whole file in memory (7.4 MB
	for demo_mars_city1) plus the lexer; this reader streams it through a
	16 KB buffer and builds the same structures as ParseCollisionModel.

===============================================================================
*/

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"
#include "renderer/Material.h"

#include "cm/CollisionModel_local.h"

#ifdef ID_DREAMCAST_PORT

/*
===============================================================================

	Per-trace state of vertices and edges (see cm_scratch_t)

===============================================================================
*/

#ifdef CM_COMPACT
idCMScratch cm_scratch;
static const int cm_noCount = 0;

idCMScratch::idCMScratch( void ) {
	memset( buckets, 0, sizeof( buckets ) );
	memset( blocks, 0, sizeof( blocks ) );
	numBlocks = 0;
	used = 0;
	epoch = 1;
	count = &cm_noCount;
	lastCount = -1;
}

idCMScratch::~idCMScratch( void ) {
	Free();
}

void idCMScratch::Free( void ) {
	for ( int i = 0; i < numBlocks; i++ ) {
		Mem_Free( blocks[i] );
		blocks[i] = NULL;
	}
	numBlocks = 0;
	used = 0;
	epoch++;
}

cm_scratch_t &idCMScratch::Add( const void *key, int h, int checkCount ) {
	if ( used == numBlocks * BLOCK ) {
		if ( numBlocks == MAX_BLOCKS ) {
			common->FatalError( "idCMScratch: more than %d vertices and edges in one trace", MAX_BLOCKS * BLOCK );
		}
		blocks[numBlocks++] = ( cm_scratch_t * )Mem_Alloc( BLOCK * sizeof( cm_scratch_t ) );
	}
	int index = used++;
	cm_scratch_t &e = blocks[index / BLOCK][index % BLOCK];
	bucket_t &b = buckets[h];
	e.key = key;
	e.next = b.epoch == epoch ? b.head : -1;
	e.checkcount = checkCount - 1;
	e.side = 0;
	e.sideSet = 0;
	b.epoch = epoch;
	b.head = index;
	return e;
}
#endif

#ifdef DC_HOST_ANALYSIS
/*
================
CM_TraceTest

DC_TRACETEST=<n>: n random translations, rotations and contents tests with
point, box and octahedron trace models against the world model. The
checksum must not change between the original (DC_CM_ORIGINAL) and the
compact structures.
================
*/
#include <stdlib.h>

static void CM_HashFloat( unsigned int &h, float f ) {
	unsigned int u;
	memcpy( &u, &f, 4 );
	h = ( h ^ u ) * 16777619u;
}

void CM_TraceTest( idCollisionModelManager *cm, cmHandle_t model ) {
	const char *env = getenv( "DC_TRACETEST" );
	if ( !env ) {
		return;
	}
	int n = atoi( env );
	idBounds world;
	cm->GetModelBounds( model, world );
	idRandom rnd( 12345 );
	idTraceModel box( idBounds( idVec3( -16, -16, 0 ), idVec3( 16, 16, 72 ) ) );
	idTraceModel oct;
	oct.SetupOctahedron( idBounds( idVec3( -12, -12, -12 ), idVec3( 12, 12, 12 ) ) );
	const idTraceModel *trms[3] = { NULL, &box, &oct };
	unsigned int h = 2166136261u;
	int hits = 0, contents = 0;
	int start = Sys_Milliseconds();
	FILE *dump = getenv( "DC_TRACEDUMP" ) ? fopen( getenv( "DC_TRACEDUMP" ), model ? "a" : "w" ) : NULL;
	for ( int i = 0; i < n; i++ ) {
		idVec3 a, b;
		for ( int k = 0; k < 3; k++ ) {
			a[k] = world[0][k] + rnd.RandomFloat() * ( world[1][k] - world[0][k] );
			b[k] = a[k] + rnd.CRandomFloat() * 512.0f;
		}
		const idTraceModel *trm = trms[i % 3];
		idMat3 axis = idAngles( 0, rnd.RandomFloat() * 360.0f, 0 ).ToMat3();
		trace_t tr;
		memset( &tr, 0, sizeof( tr ) );
		cm->Translation( &tr, a, b, trm, axis, CONTENTS_SOLID | CONTENTS_PLAYERCLIP, model, vec3_origin, mat3_identity );
		CM_HashFloat( h, tr.fraction );
		for ( int k = 0; k < 3; k++ ) {
			CM_HashFloat( h, tr.endpos[k] );
			CM_HashFloat( h, tr.fraction < 1.0f ? tr.c.normal[k] : 0.0f );
		}
		hits += tr.fraction < 1.0f;
		if ( dump ) {
			fprintf( dump, "T%d f=%.9g n=%.9g %.9g %.9g d=%.9g e=%.9g %.9g %.9g\n", i, tr.fraction,
				tr.c.normal[0], tr.c.normal[1], tr.c.normal[2], tr.c.dist, tr.endpos[0], tr.endpos[1], tr.endpos[2] );
		}
		if ( trm ) {
			idRotation rot( a, idVec3( 0, 0, 1 ), rnd.CRandomFloat() * 90.0f );
			memset( &tr, 0, sizeof( tr ) );
			cm->Rotation( &tr, a, rot, trm, axis, CONTENTS_SOLID | CONTENTS_PLAYERCLIP, model, vec3_origin, mat3_identity );
			CM_HashFloat( h, tr.fraction );
			hits += tr.fraction < 1.0f;
			for ( int k = 0; k < 3; k++ ) {
				CM_HashFloat( h, tr.fraction < 1.0f ? tr.c.normal[k] : 0.0f );
				CM_HashFloat( h, tr.endAxis[0][k] );
			}
		}
		if ( dump ) {
			fprintf( dump, "%d %08x f=%.9g n=%.9g %.9g %.9g e=%.9g %.9g %.9g\n", i, h, tr.fraction,
				tr.c.normal[0], tr.c.normal[1], tr.c.normal[2], tr.endpos[0], tr.endpos[1], tr.endpos[2] );
		}
		int c = cm->Contents( a, trm, axis, -1, model, vec3_origin, mat3_identity );
		contents += c != 0;
		h = ( h ^ ( unsigned int )c ) * 16777619u;
	}
	if ( dump ) {
		fclose( dump );
	}
	common->Printf( "[DC] tracetest %s: %d traces, %d hits, %d in contents, checksum %08x, %d ms\n",
		cm->GetModelName( model ), n, hits, contents, h, Sys_Milliseconds() - start );
}
#endif

#define DCM_FILE_EXT		"dcm"
#define DCM_VERSION			1

class dcmReader {
public:
	dcmReader( idFile *file ) : f( file ), pos( 0 ), len( 0 ), failed( false ) {}

	void Read( void *dst, int n ) {
		byte *d = ( byte * )dst;
		while ( n > 0 ) {
			if ( pos == len ) {
				len = failed ? 0 : f->Read( buf, sizeof( buf ) );
				pos = 0;
				if ( len <= 0 ) {
					len = 0;
					failed = true;
					memset( d, 0, n );
					return;
				}
			}
			int c = Min( n, len - pos );
			memcpy( d, buf + pos, c );
			d += c; pos += c; n -= c;
		}
	}
	int Int( void ) { int v; Read( &v, 4 ); return LittleInt( v ); }
	float Float( void ) { float v; Read( &v, 4 ); return LittleFloat( v ); }
	int Short( void ) { unsigned short v; Read( &v, 2 ); return ( unsigned short )LittleShort( v ); }
	void Vec( float *v, int n ) { for ( int i = 0; i < n; i++ ) { v[i] = Float(); } }
	bool Failed( void ) const { return failed; }

private:
	idFile *	f;
	int			pos, len;
	bool		failed;
	byte		buf[16384];
};

static int dcNodesLeft;		// of the model being read, for blocks that fit

/*
================
idCollisionModelManagerLocal::ReadBinaryNodes
================
*/
cm_node_t *idCollisionModelManagerLocal::ReadBinaryNodes( dcmReader &r, cm_model_t *model, cm_node_t *parent ) {
	model->numNodes++;
	cm_node_t *node = AllocNode( model, Max( 1, Min( dcNodesLeft, NODE_BLOCK_SIZE_LARGE ) ) );
	dcNodesLeft--;
	node->brushes = NULL;
	node->polygons = NULL;
	node->parent = parent;
	node->planeType = r.Int();
	node->planeDist = r.Float();
	if ( node->planeType != -1 && !r.Failed() ) {
		node->children[0] = ReadBinaryNodes( r, model, node );
		node->children[1] = ReadBinaryNodes( r, model, node );
	}
	return node;
}

/*
================
idCollisionModelManagerLocal::LoadBinaryCollisionModelFile
================
*/
bool idCollisionModelManagerLocal::LoadBinaryCollisionModelFile( const char *name, unsigned int mapFileCRC, const char *modelName ) {
	idStr fileName = name;
	fileName.SetFileExtension( DCM_FILE_EXT );
	idFile *f = fileSystem->OpenFileRead( fileName );
	if ( !f ) {
		return false;
	}
	dcmReader *rp = new dcmReader( f );		// 16 KB buffer: not on the stack
	dcmReader &r = *rp;
	char id[4];
	r.Read( id, 4 );
	int version = r.Int();
	unsigned int crc = ( unsigned int )r.Int();
	if ( memcmp( id, "DCM1", 4 ) != 0 || version != DCM_VERSION ) {
		common->Warning( "%s is not a DCM%d file", fileName.c_str(), DCM_VERSION );
		delete rp;
		fileSystem->CloseFile( f );
		return false;
	}
	if ( mapFileCRC && crc != mapFileCRC ) {
		common->Printf( "%s is out of date\n", fileName.c_str() );
		delete rp;
		fileSystem->CloseFile( f );
		return false;
	}

	// strings: names, materials and contents; materials and contents are
	// resolved when first used
	int numStrings = r.Int();
	idList<idStr> strings;
	idList<const idMaterial *> materials;
	idList<int> contents;
	strings.SetNum( numStrings );
	materials.AssureSize( numStrings, NULL );
	contents.AssureSize( numStrings, -1 );
	for ( int i = 0; i < numStrings && !r.Failed(); i++ ) {
		int n = r.Short();
		char tmp[MAX_STRING_CHARS];
		if ( n >= ( int )sizeof( tmp ) ) {
			common->Error( "%s: string too long", fileName.c_str() );
		}
		r.Read( tmp, n );
		tmp[n] = '\0';
		strings[i] = tmp;
	}

	int numFileModels = r.Int();
	for ( int m = 0; m < numFileModels && !r.Failed(); m++ ) {
		cm_model_t *model = AllocModel();
		int nameIndex = r.Short();
		model->name = modelName ? modelName : nameIndex < numStrings ? strings[nameIndex].c_str() : "";
		// a door between two segments is already there
		const bool have = loaded && FindModel( model->name ) >= 0;
		if ( !have ) {
			models[ModelSlot()] = model;
		}

		model->numVertices = model->maxVertices = r.Int();
#ifdef CM_COMPACT
		if ( model->numVertices > CM_MAX_VERTICES ) {
			common->Error( "%s: model %s has more than %d vertices", fileName.c_str(), model->name.c_str(), CM_MAX_VERTICES );
		}
#endif
		model->vertices = ( cm_vertex_t * )Mem_Alloc( model->maxVertices * sizeof( cm_vertex_t ) );
		for ( int i = 0; i < model->numVertices; i++ ) {
			cm_vertex_t &v = model->vertices[i];
			r.Vec( v.p.ToFloatPtr(), 3 );
		}

		model->numEdges = model->maxEdges = r.Int();
		model->edges = ( cm_edge_t * )Mem_Alloc( model->maxEdges * sizeof( cm_edge_t ) );
		for ( int i = 0; i < model->numEdges; i++ ) {
			cm_edge_t &e = model->edges[i];
			e.vertexNum[0] = r.Int();
			e.vertexNum[1] = r.Int();
			e.internal = r.Short();
			e.numUsers = r.Short();
			e.normal = vec3_origin;
			model->numInternalEdges += e.internal;
		}

		int numNodes = r.Int();
		dcNodesLeft = numNodes;
		model->node = ReadBinaryNodes( r, model, NULL );
		if ( model->numNodes != numNodes ) {
			common->Error( "%s: model %s has %d nodes instead of %d", fileName.c_str(), model->name.c_str(), model->numNodes, numNodes );
		}

		int polygonMemory = r.Int();
		int numPolygons = r.Int();
		if ( polygonMemory >= 0 ) {
			CM_DC_NewBlocks( model->polygonBlock, polygonMemory );
		}
		for ( int i = 0; i < numPolygons && !r.Failed(); i++ ) {
			int numEdges = r.Short();
			int mat = r.Short();
			cm_polygon_t *p = AllocPolygon( model, numEdges );
			p->numEdges = numEdges;
			for ( int k = 0; k < numEdges; k++ ) {
				p->edges[k] = r.Int();
			}
			float pl[4];
			r.Vec( pl, 4 );
			p->plane.SetNormal( idVec3( pl[0], pl[1], pl[2] ) );
			p->plane.SetDist( pl[3] );
			r.Vec( p->bounds[0].ToFloatPtr(), 3 );
			r.Vec( p->bounds[1].ToFloatPtr(), 3 );
			if ( mat >= numStrings ) {
				common->Error( "%s: bad material index", fileName.c_str() );
			}
			if ( !materials[mat] ) {
				materials[mat] = declManager->FindMaterial( strings[mat] );
			}
			p->material = materials[mat];
			p->contents = p->material->GetContentFlags();
			p->checkcount = 0;
			R_FilterPolygonIntoTree( model, model->node, NULL, p );
		}

		int brushMemory = r.Int();
		int numBrushes = r.Int();
		if ( brushMemory >= 0 ) {
			CM_DC_NewBlocks( model->brushBlock, brushMemory );
		}
		for ( int i = 0; i < numBrushes && !r.Failed(); i++ ) {
			int numPlanes = r.Short();
			int kind = r.Short() & 0xff;
			int value = r.Int();
			cm_brush_t *b = AllocBrush( model, numPlanes );
			b->numPlanes = numPlanes;
			for ( int k = 0; k < numPlanes; k++ ) {
				float pl[4];
				r.Vec( pl, 4 );
				b->planes[k].SetNormal( idVec3( pl[0], pl[1], pl[2] ) );
				b->planes[k].SetDist( pl[3] );
			}
			r.Vec( b->bounds[0].ToFloatPtr(), 3 );
			r.Vec( b->bounds[1].ToFloatPtr(), 3 );
			if ( kind == 1 ) {
				b->contents = value;		// old .cm files use a single integer
			} else {
				if ( value >= numStrings ) {
					common->Error( "%s: bad contents index", fileName.c_str() );
				}
				if ( contents[value] == -1 ) {
					contents[value] = ContentsFromString( strings[value] );
				}
				b->contents = contents[value];
			}
			b->checkcount = 0;
			b->primitiveNum = 0;
			R_FilterBrushIntoTree( model, model->node, NULL, b );
		}

		FinishLoadedModel( model );
		if ( have ) {
			FreeModel( model );
		}
	}

	bool ok = !r.Failed();
	delete rp;
	fileSystem->CloseFile( f );
	if ( !ok ) {
		common->Error( "%s is truncated", fileName.c_str() );
	}
	return true;
}

/*
================
Map segments, see game/Segments_dc.h
================
*/
int idCollisionModelManagerLocal::ModelSlot( void ) {
	for ( int i = 0; i < numModels; i++ ) {
		if ( !models[i] ) {
			return i;
		}
	}
	if ( numModels >= MAX_SUBMODELS ) {
		common->Error( "LoadModel: no free slots" );
	}
	return numModels++;
}

void idCollisionModelManagerLocal::DC_FreeModels( const bool *used ) {
	for ( int i = 0; i < numModels; i++ ) {
		if ( models[i] && ( i == 0 || !used[i] ) ) {
			FreeModel( models[i] );
			models[i] = NULL;
		}
	}
	while ( numModels > 0 && !models[numModels - 1] ) {
		numModels--;
	}
}

void idCollisionModelManagerLocal::DC_LoadSegment( const char *name, unsigned int crc ) {
	// the world comes first in the file and gets handle 0 again
	if ( !LoadBinaryCollisionModelFile( name, crc ) || !models[0] || models[0]->name.Icmp( "worldMap" ) != 0 ) {
		common->Error( "couldn't load the collision of %s", name );
	}
	mapName = name;
	mapFileTime = 0;
}

#ifdef DC_HOST_ANALYSIS
/*
================
idCollisionModelManagerLocal::DC_WriteModel

As collision.py write_dcm, with one model.
================
*/
void CM_DC_CollectPolygons_r( cm_node_t *node, idList<cm_polygon_t *> &list, int count );

static void WriteNodes_r( FILE *f, const cm_node_t *node ) {
	fwrite( &node->planeType, 4, 1, f );
	fwrite( &node->planeDist, 4, 1, f );
	if ( node->planeType != -1 ) {
		WriteNodes_r( f, node->children[0] );
		WriteNodes_r( f, node->children[1] );
	}
}

// the count of a model that was just built lacks the first node
static int CountNodes_r( const cm_node_t *node ) {
	return node->planeType == -1 ? 1 : 1 + CountNodes_r( node->children[0] ) + CountNodes_r( node->children[1] );
}

static void WriteInt( FILE *f, int v ) {
	fwrite( &v, 4, 1, f );
}

static void WriteShort( FILE *f, int v ) {
	const unsigned short s = v;
	fwrite( &s, 2, 1, f );
}

bool idCollisionModelManagerLocal::DC_WriteModel( const char *modelName, const char *path ) {
	cm_model_t *model = LoadRenderModel( modelName );
	if ( !model ) {
		return false;
	}
	idList<cm_polygon_t *> polygons;
	checkCount++;
	CM_DC_CollectPolygons_r( model->node, polygons, checkCount );
	// what is simple enough for a trace model (moveables) stays closed
	if ( polygons.Num() > MAX_TRACEMODEL_POLYS && getenv( "DC_SIMPLIFY_MODELS" ) ) {
		extern void DC_SimplifyCollision( const char *name );		// renderer/Model_static_dc.cpp
		DC_SimplifyCollision( modelName );
		FreeModel( model );
		model = LoadRenderModel( modelName );
		polygons.Clear();
		checkCount++;
		CM_DC_CollectPolygons_r( model->node, polygons, checkCount );
	}
	FILE *f = polygons.Num() && model->numBrushes == 0 ? fopen( path, "wb" ) : NULL;
	if ( !f ) {
		FreeModel( model );
		return false;
	}
	idStrList strings;
	strings.Append( modelName );
	int memory = 0;
	for ( int i = 0; i < polygons.Num(); i++ ) {
		strings.AddUnique( polygons[i]->material->GetName() );
		memory += sizeof( cm_polygon_t ) + ( polygons[i]->numEdges - 1 ) * sizeof( polygons[i]->edges[0] );
	}
	fwrite( "DCM1", 1, 4, f );
	WriteInt( f, DCM_VERSION );
	WriteInt( f, 0 );
	WriteInt( f, strings.Num() );
	for ( int i = 0; i < strings.Num(); i++ ) {
		WriteShort( f, strings[i].Length() );
		fwrite( strings[i].c_str(), 1, strings[i].Length(), f );
	}
	WriteInt( f, 1 );
	WriteShort( f, 0 );
	WriteInt( f, model->numVertices );
	for ( int i = 0; i < model->numVertices; i++ ) {
		fwrite( model->vertices[i].p.ToFloatPtr(), 4, 3, f );
	}
	WriteInt( f, model->numEdges );
	for ( int i = 0; i < model->numEdges; i++ ) {
		const cm_edge_t &e = model->edges[i];
		WriteInt( f, e.vertexNum[0] );
		WriteInt( f, e.vertexNum[1] );
		WriteShort( f, e.internal );
		WriteShort( f, e.numUsers );
	}
	WriteInt( f, CountNodes_r( model->node ) );
	WriteNodes_r( f, model->node );
	WriteInt( f, memory );
	WriteInt( f, polygons.Num() );
	// a node lists the last one first
	for ( int i = polygons.Num() - 1; i >= 0; i-- ) {
		const cm_polygon_t *p = polygons[i];
		WriteShort( f, p->numEdges );
		WriteShort( f, strings.FindIndex( p->material->GetName() ) );
		for ( int k = 0; k < p->numEdges; k++ ) {
			WriteInt( f, p->edges[k] );
		}
		const float plane[4] = { p->plane.Normal().x, p->plane.Normal().y, p->plane.Normal().z, p->plane.Dist() };
		fwrite( plane, 4, 4, f );
		fwrite( p->bounds[0].ToFloatPtr(), 4, 3, f );
		fwrite( p->bounds[1].ToFloatPtr(), 4, 3, f );
	}
	WriteInt( f, -1 );		// no brushes
	WriteInt( f, 0 );
	fclose( f );
	FreeModel( model );
	return true;
}
#endif

#endif
