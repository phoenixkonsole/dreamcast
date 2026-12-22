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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

/*
===============================================================================

	Dreamcast port: binary AAS files (<file>.dcb).

	tools/d3dc/d3dc/aas.py writes the content of the text file in binary.
	The text loader needs the whole file in memory (1.9 MB for
	demo_mars_city1) plus the lexer; this reader streams it through a 16 KB
	buffer. For map segments the file holds only the reachabilities inside
	the segment.

===============================================================================
*/

#include <stdio.h>
#include <stdlib.h>

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "tools/compilers/aas/AASFile_local.h"

#ifdef ID_DREAMCAST_PORT

#define DAS_VERSION		1

#ifdef DC_HOST_ANALYSIS
/*
================
AAS_Checksum

Over everything the loaders build; text and binary must give the same.
================
*/
static void AAS_Hash( unsigned int &h, const void *p, int n ) {
	const byte *b = ( const byte * )p;
	for ( int i = 0; i < n; i++ ) {
		h = ( h ^ b[i] ) * 16777619u;
	}
}

void AAS_PrintChecksum( idAASFile *file ) {
	unsigned int h = 2166136261u;
	int numReach = 0;
	FILE *dump = getenv( "DC_AAS_DUMP" ) ? fopen( getenv( "DC_AAS_DUMP" ), "w" ) : NULL;
	for ( int i = 0; i < file->GetNumAreas(); i++ ) {
		const aasArea_t &a = file->GetArea( i );
		if ( dump ) {
			fprintf( dump, "%d f%d c%d t%d %.9g %.9g %.9g b %.9g %.9g %.9g %.9g %.9g %.9g\n", i, a.flags, a.contents, a.travelFlags,
				a.center.x, a.center.y, a.center.z, a.bounds[0].x, a.bounds[0].y, a.bounds[0].z, a.bounds[1].x, a.bounds[1].y, a.bounds[1].z );
			for ( const idReachability *r = a.reach; r; r = r->next ) {
				fprintf( dump, "  r %d %d %.9g %.9g %.9g %.9g %.9g %.9g %d %d\n", r->travelType, r->toAreaNum, r->start.x, r->start.y, r->start.z,
					r->end.x, r->end.y, r->end.z, r->edgeNum, r->travelTime );
			}
		}
		AAS_Hash( h, &a.flags, sizeof( a.flags ) );
		AAS_Hash( h, &a.contents, sizeof( a.contents ) );
		AAS_Hash( h, &a.travelFlags, sizeof( a.travelFlags ) );
		AAS_Hash( h, &a.center, sizeof( a.center ) );
		AAS_Hash( h, &a.bounds, sizeof( a.bounds ) );
		for ( const idReachability *r = a.reach; r; r = r->next ) {
			AAS_Hash( h, &r->travelType, sizeof( r->travelType ) );
			AAS_Hash( h, &r->toAreaNum, sizeof( r->toAreaNum ) );
			AAS_Hash( h, &r->start, sizeof( r->start ) );
			AAS_Hash( h, &r->end, sizeof( r->end ) );
			AAS_Hash( h, &r->edgeNum, sizeof( r->edgeNum ) );
			AAS_Hash( h, &r->travelTime, sizeof( r->travelTime ) );
			numReach++;
		}
		for ( const idReachability *r = a.rev_reach; r; r = r->rev_next ) {
			AAS_Hash( h, &r->fromAreaNum, sizeof( r->fromAreaNum ) );
		}
	}
	for ( int i = 0; i < file->GetNumNodes(); i++ ) {
		const aasNode_t &node = file->GetNode( i );	// has padding: field by field
		AAS_Hash( h, &node.planeNum, sizeof( node.planeNum ) );
		AAS_Hash( h, node.children, sizeof( node.children ) );
	}
	for ( int i = 0; i < file->GetNumClusters(); i++ ) {
		AAS_Hash( h, &file->GetCluster( i ), sizeof( aasCluster_t ) );
	}
	for ( int i = 0; i < file->GetNumPortals(); i++ ) {
		const aasPortal_t &p = file->GetPortal( i );	// maxAreaTravelTime: set by routing
		AAS_Hash( h, &p.areaNum, sizeof( p.areaNum ) );
		AAS_Hash( h, p.clusters, sizeof( p.clusters ) );
		AAS_Hash( h, p.clusterAreaNum, sizeof( p.clusterAreaNum ) );
	}
	if ( dump ) {
		fclose( dump );
	}
	common->Printf( "[DC] aas %s: %d areas, %d reachabilities, checksum %08x\n",
		file->GetName(), file->GetNumAreas(), numReach, h );
}
#endif

class dasReader {
public:
	dasReader( idFile *file ) : f( file ), pos( 0 ), len( 0 ), failed( false ) {}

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
	void String( idStr &s ) {
		char tmp[MAX_STRING_CHARS];
		int n = Short();
		if ( n >= ( int )sizeof( tmp ) ) {
			failed = true;
			n = 0;
		}
		Read( tmp, n );
		tmp[n] = '\0';
		s = tmp;
	}
	// count of a section, sanity checked
	int Count( void ) {
		int n = Int();
		if ( n < 0 || n > ( 1 << 22 ) ) {
			failed = true;
			return 0;
		}
		return n;
	}
	bool Failed( void ) const { return failed; }

private:
	idFile *	f;
	int			pos, len;
	bool		failed;
	byte		buf[16384];
};

/*
================
ReadReachabilities
================
*/
static void ReadReachabilities( dasReader &r, aasArea_t &area, int i ) {
	int numReach = r.Count();
	for ( int j = 0; j < numReach && !r.Failed(); j++ ) {
		idReachability reach, *newReach;
		reach.travelType = r.Int();
		reach.toAreaNum = r.Int();
		reach.start.x = r.Float(); reach.start.y = r.Float(); reach.start.z = r.Float();
		reach.end.x = r.Float(); reach.end.y = r.Float(); reach.end.z = r.Float();
		reach.edgeNum = r.Int();
		reach.travelTime = r.Int();
		if ( reach.travelType == TFL_SPECIAL ) {
			idReachability_Special *special = new idReachability_Special();
			int pairs = r.Count();
			for ( int k = 0; k < pairs; k++ ) {
				idStr key, value;
				r.String( key );
				r.String( value );
				special->dict.Set( key, value );
			}
			newReach = special;
		} else {
			newReach = new idReachability();
		}
		newReach->CopyBase( reach );
		newReach->fromAreaNum = i;
		newReach->next = area.reach;
		area.reach = newReach;
	}
}

/*
================
idAASFileLocal::DC_FreeReachabilities
================
*/
void idAASFileLocal::DC_FreeReachabilities( void ) {
	DeleteReachabilities();
	for ( int i = 0; i < areas.Num(); i++ ) {
		areas[i].travelFlags = AreaContentsTravelFlags( i );
	}
}

/*
================
idAASFileLocal::DC_LoadReachabilities

The segments of a map differ in nothing else.
================
*/
bool idAASFileLocal::DC_LoadReachabilities( const idStr &fileName, unsigned int mapFileCRC ) {
	idFile *f = fileSystem->OpenFileRead( fileName + ".dcr" );
	if ( !f ) {
		return false;
	}
	dasReader *r = new dasReader( f );
	char id[4];
	r->Read( id, 4 );
	const int version = r->Int();
	const unsigned int c = (unsigned int)r->Int();
	bool ok = memcmp( id, "DCR1", 4 ) == 0 && version == DAS_VERSION && c == mapFileCRC && c == crc && r->Count() == areas.Num();
	for ( int i = 0; ok && i < areas.Num(); i++ ) {
		ReadReachabilities( *r, areas[i], i );
		ok = !r->Failed();
	}
	delete r;
	fileSystem->CloseFile( f );
	if ( !ok ) {
		common->Warning( "%s.dcr does not fit", fileName.c_str() );
		return false;
	}
	LinkReversedReachability();
	name = fileName;
	return true;
}

/*
================
idAASFileLocal::LoadBinary
================
*/
bool idAASFileLocal::LoadBinary( const idStr &fileName, unsigned int mapFileCRC ) {
	idFile *f = fileSystem->OpenFileRead( fileName );
	if ( !f ) {
		return false;
	}
	dasReader *rp = new dasReader( f );		// 16 KB buffer: not on the stack
	dasReader &r = *rp;
	char id[4];
	r.Read( id, 4 );
	int version = r.Int();
	unsigned int c = ( unsigned int )r.Int();
	if ( memcmp( id, "DAS1", 4 ) != 0 || version != DAS_VERSION || ( mapFileCRC && c != mapFileCRC ) ) {
		common->Warning( "%s is not a DAS%d file for this map", fileName.c_str(), DAS_VERSION );
		delete rp;
		fileSystem->CloseFile( f );
		return false;
	}

	Clear();

	// settings: the text block of the original file
	int settingsLen = r.Count();
	char *text = ( char * )Mem_Alloc( settingsLen + 1 );
	r.Read( text, settingsLen );
	text[settingsLen] = '\0';
	idLexer src( text, settingsLen, fileName, LEXFL_NOFATALERRORS | LEXFL_NOSTRINGESCAPECHARS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
	bool settingsOk = settings.FromParser( src );
	Mem_Free( text );

	int n = r.Count();
	planeList.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		idVec3 normal;
		normal.x = r.Float(); normal.y = r.Float(); normal.z = r.Float();
		planeList[i].SetNormal( normal );
		planeList[i].SetDist( r.Float() );
	}
	n = r.Count();
	vertices.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		vertices[i].x = r.Float(); vertices[i].y = r.Float(); vertices[i].z = r.Float();
	}
	n = r.Count();
	edges.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		edges[i].vertexNum[0] = r.Int();
		edges[i].vertexNum[1] = r.Int();
	}
	n = r.Count();
	edgeIndex.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		edgeIndex[i] = r.Int();
	}
	n = r.Count();
	faces.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		aasFace_t &face = faces[i];
		face.planeNum = r.Int();
		face.flags = r.Int();
		face.areas[0] = r.Int();
		face.areas[1] = r.Int();
		face.firstEdge = r.Int();
		face.numEdges = r.Int();
	}
	n = r.Count();
	faceIndex.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		faceIndex[i] = r.Int();
	}

	n = r.Count();
	areas.SetNum( n );
	for ( int i = 0; i < n && !r.Failed(); i++ ) {
		aasArea_t &area = areas[i];
		area.flags = r.Int();
		area.contents = r.Int();
		area.firstFace = r.Int();
		area.numFaces = r.Int();
		area.cluster = r.Int();
		area.clusterAreaNum = r.Int();
		area.reach = NULL;
		area.rev_reach = NULL;
		area.bounds.Zero();
		area.center.Zero();
		area.travelFlags = AreaContentsTravelFlags( i );
		ReadReachabilities( r, area, i );
	}
	n = r.Count();
	nodes.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		nodes[i].planeNum = r.Int();
		nodes[i].children[0] = r.Int();
		nodes[i].children[1] = r.Int();
	}
	n = r.Count();
	portals.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		aasPortal_t &p = portals[i];
		p.areaNum = r.Int();
		p.clusters[0] = r.Int();
		p.clusters[1] = r.Int();
		p.clusterAreaNum[0] = r.Int();
		p.clusterAreaNum[1] = r.Int();
	}
	n = r.Count();
	portalIndex.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		portalIndex[i] = r.Int();
	}
	n = r.Count();
	clusters.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		aasCluster_t &cl = clusters[i];
		cl.numAreas = r.Int();
		cl.numReachableAreas = r.Int();
		cl.firstPortal = r.Int();
		cl.numPortals = r.Int();
	}

	bool ok = !r.Failed() && settingsOk;
	delete rp;
	fileSystem->CloseFile( f );
	if ( !ok ) {
		common->Warning( "%s is damaged", fileName.c_str() );
		Clear();
		return false;
	}

	LinkReversedReachability();
	FinishAreas();
	if ( MaxTreeDepth() > MAX_AAS_TREE_DEPTH ) {
		common->Warning( "%s: tree too deep", fileName.c_str() );
		Clear();
		return false;
	}
	return true;
}

#endif
