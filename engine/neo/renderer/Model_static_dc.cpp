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


// before Str.h makes macros of strcmp and others
#ifdef DC_HOST_ANALYSIS
#include <algorithm>
#include <map>
#include <queue>
#include <vector>
#endif

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"
#include "renderer/tr_local.h"

#include "renderer/Model_local.h"
#include "renderer/ModelManager.h"
#include "cm/CollisionModel.h"

#ifdef ID_DREAMCAST_PORT

/*
===============================================================================

	Finished static models (<file>.lwo.dsm, <file>.ase.dsm)

	Reading an .ase or .lwo takes the whole file in memory, lists of the
	parser, tables to join vertices and then the normals: up to half a second
	and several hundred KB for one model. The analysis build does that on the
	PC and writes what is left at the end (DC_WRITE_MODELS=<folder>).

	Little endian: "DSM1", bounds, number of surfaces; per surface: id, length
	and name of the material, bounds, number of vertices and indexes, vertices
	(position, texture coordinate, normal, color), indexes with 16 bits.

===============================================================================
*/

struct dsmVertex_t {
	float			xyz[3];
	float			st[2];
	float			normal[3];
	byte			color[4];
};

class dsmReader {
public:
	explicit		dsmReader( idFile *file ) : f( file ), pos( 0 ), len( 0 ), failed( false ) {}

	void			Read( void *to, int bytes ) {
		byte *out = (byte *)to;
		while ( bytes > 0 ) {
			if ( pos == len ) {
				len = failed ? 0 : f->Read( buffer, sizeof( buffer ) );
				pos = 0;
				if ( len <= 0 ) {
					len = 0;
					failed = true;
					memset( out, 0, bytes );
					return;
				}
			}
			const int n = Min( bytes, len - pos );
			memcpy( out, buffer + pos, n );
			pos += n;
			out += n;
			bytes -= n;
		}
	}
	int				Int( void ) { int v; Read( &v, 4 ); return LittleInt( v ); }
	// a count: no more than the format or the memory can take
	int				Count( int most ) {
		const int n = Int();
		if ( n < 0 || n > most ) {
			failed = true;
			return 0;
		}
		return n;
	}
	bool			Failed( void ) const { return failed; }

private:
	idFile *		f;
	int				pos, len;
	bool			failed;
	byte			buffer[8192];
};

/*
====================
idRenderModelStatic::DC_LoadFinished
====================
*/
bool idRenderModelStatic::DC_LoadFinished( void ) {
	idFile *f = fileSystem->OpenFileRead( va( "%s.dsm", name.c_str() ) );
	if ( !f ) {
		return false;
	}
	dsmReader *r = new dsmReader( f );
	char id[4];
	r->Read( id, 4 );
	bool ok = memcmp( id, "DSM1", 4 ) == 0;
	if ( ok ) {
		r->Read( &bounds, sizeof( bounds ) );
		const int numSurfaces = r->Count( 1024 );
		surfaces.SetGranularity( 1 );
		surfaces.Resize( numSurfaces );
		for ( int i = 0; i < numSurfaces && !r->Failed(); i++ ) {
			modelSurface_t surf;
			surf.id = r->Int();
			char shader[MAX_STRING_CHARS];
			const int length = r->Count( sizeof( shader ) - 1 );
			r->Read( shader, length );
			shader[length] = 0;
			idBounds triBounds;
			r->Read( &triBounds, sizeof( triBounds ) );
			const int numVerts = r->Count( 65535 );
			const int numIndexes = r->Count( 1 << 20 );
			if ( r->Failed() ) {
				break;
			}
			surf.shader = declManager->FindMaterial( shader );
			srfTriangles_t *tri = R_AllocStaticTriSurf();
			surf.geometry = tri;
			tri->bounds = triBounds;
			tri->numVerts = numVerts;
			tri->numIndexes = numIndexes;
			tri->tangentsCalculated = true;		// never needed without bump maps
			R_AllocStaticTriSurfVerts( tri, numVerts );
			R_AllocStaticTriSurfIndexes( tri, numIndexes );
			for ( int j = 0; j < numVerts; j++ ) {
				dsmVertex_t v;
				r->Read( &v, sizeof( v ) );
				idDrawVert &d = tri->verts[j];
				d.Clear();
				d.xyz.Set( v.xyz[0], v.xyz[1], v.xyz[2] );
				d.st.Set( v.st[0], v.st[1] );
				d.normal.Set( v.normal[0], v.normal[1], v.normal[2] );
				memcpy( d.color, v.color, 4 );
			}
			for ( int j = 0; j < numIndexes; j++ ) {
				unsigned short index;
				r->Read( &index, 2 );
				index = LittleShort( index );
				if ( index >= numVerts ) {
					index = 0;
					ok = false;
				}
				tri->indexes[j] = index;
			}
			AddSurface( surf );
		}
		ok &= !r->Failed();
	}
	delete r;
	fileSystem->CloseFile( f );
	if ( !ok ) {
		common->Warning( "%s.dsm is damaged", name.c_str() );
		PurgeModel();
		return false;
	}
	purged = false;
	return true;
}

#ifdef DC_HOST_ANALYSIS
#include <stdio.h>

bool dcReadModelText;		// for the comparison


/*
====================
SimplifySurface

DC_SIMPLIFY_MODELS=1 (The Dark Mod: a torch holder has 868 triangles, on the
Dreamcast it covers 30 pixels). Edges collapse onto one of their ends, so
vertices keep their texture coordinates and normals. The error is the mean of
the squared distances to the planes of the triangles that went, in the five
dimensions position and texture (Garland's quadrics). Vertices at one place
move together, seams stay closed.
====================
*/
namespace {
struct quadric_t {
	double	a[15], b[5], c, planes;
	quadric_t() { memset( this, 0, sizeof( *this ) ); }
	void Add( const quadric_t &o ) {
		for ( int i = 0; i < 15; i++ ) { a[i] += o.a[i]; }
		for ( int i = 0; i < 5; i++ ) { b[i] += o.b[i]; }
		c += o.c;
		planes += o.planes;
	}
	double At( const double *x ) const {
		double r = c;
		for ( int i = 0, k = 0; i < 5; i++ ) {
			r += 2.0 * b[i] * x[i];
			for ( int j = i; j < 5; j++, k++ ) {
				r += ( i == j ? 1.0 : 2.0 ) * a[k] * x[i] * x[j];
			}
		}
		return r;
	}
};

struct collapse_t {
	double	cost;
	int		from, to, stamp;
	bool operator<( const collapse_t &o ) const { return cost > o.cost; }
};

double Dot5( const double *a, const double *b ) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] + a[4] * b[4];
}

// the squared distance to a plane through p with the directions e1 and e2
quadric_t PlaneQuadric( const double *p, const double *e1, const double *e2 ) {
	quadric_t q;
	const double p1 = Dot5( p, e1 ), p2 = Dot5( p, e2 );
	for ( int i = 0, k = 0; i < 5; i++ ) {
		for ( int j = i; j < 5; j++, k++ ) {
			q.a[k] = ( i == j ? 1.0 : 0.0 ) - e1[i] * e1[j] - e2[i] * e2[j];
		}
		q.b[i] = p1 * e1[i] + p2 * e2[i] - p[i];
	}
	q.c = Dot5( p, p ) - p1 * p1 - p2 * p2;
	q.planes = 1.0;
	return q;
}

idVec3 TriNormal( const idVec3 &a, const idVec3 &b, const idVec3 &c ) {
	return ( b - a ).Cross( c - a );
}

// false: nothing would be left
bool SimplifySurface( std::vector<idDrawVert> &verts, std::vector<int> &indexes, double eps, bool texture = true ) {
	const int nv = verts.size(), nt = indexes.size() / 3;
	double area = 0, texArea = 0;
	for ( int i = 0; i < nt; i++ ) {
		const idDrawVert &a = verts[indexes[i * 3]], &b = verts[indexes[i * 3 + 1]], &c = verts[indexes[i * 3 + 2]];
		area += TriNormal( a.xyz, b.xyz, c.xyz ).Length();
		const idVec2 s = b.st - a.st, t = c.st - a.st;
		texArea += fabs( s.x * t.y - s.y * t.x );
	}
	const double tex = texture && texArea > 1e-9 ? 0.25 * sqrt( area / texArea ) : 0.0;
	std::vector<double> x( nv * 5 );
	std::vector<int> place( nv );
	std::map<std::vector<float>, int> places;
	std::vector<std::vector<int> > wedges, tris;
	for ( int i = 0; i < nv; i++ ) {
		const idDrawVert &v = verts[i];
		const float key[3] = { v.xyz.x, v.xyz.y, v.xyz.z };
		const std::vector<float> k( key, key + 3 );
		std::map<std::vector<float>, int>::iterator it = places.find( k );
		if ( it == places.end() ) {
			it = places.insert( std::make_pair( k, ( int )wedges.size() ) ).first;
			wedges.push_back( std::vector<int>() );
		}
		place[i] = it->second;
		wedges[it->second].push_back( i );
		for ( int j = 0; j < 3; j++ ) {
			x[i * 5 + j] = v.xyz[j];
		}
		x[i * 5 + 3] = v.st.x * tex;
		x[i * 5 + 4] = v.st.y * tex;
	}
	const int np = wedges.size();
	tris.resize( np );
	std::vector<quadric_t> q( nv );
	std::vector<bool> gone( nt, false );
	std::map<std::pair<int, int>, int> edges;		// of places
	for ( int i = 0; i < nt; i++ ) {
		const int *t = &indexes[i * 3];
		const int p[3] = { place[t[0]], place[t[1]], place[t[2]] };
		if ( p[0] == p[1] || p[1] == p[2] || p[0] == p[2] ) {
			gone[i] = true;
			continue;
		}
		for ( int j = 0; j < 3; j++ ) {
			tris[p[j]].push_back( i );
			edges[ std::make_pair( Min( p[j], p[( j + 1 ) % 3] ), Max( p[j], p[( j + 1 ) % 3] ) ) ]++;
		}
		double e1[5], e2[5];
		for ( int j = 0; j < 5; j++ ) {
			e1[j] = x[t[1] * 5 + j] - x[t[0] * 5 + j];
			e2[j] = x[t[2] * 5 + j] - x[t[0] * 5 + j];
		}
		double l = sqrt( Dot5( e1, e1 ) );
		for ( int j = 0; j < 5; j++ ) { e1[j] /= l; }
		const double d = Dot5( e1, e2 );
		for ( int j = 0; j < 5; j++ ) { e2[j] -= d * e1[j]; }
		l = sqrt( Dot5( e2, e2 ) );
		if ( l < 1e-6 ) {
			continue;
		}
		for ( int j = 0; j < 5; j++ ) { e2[j] /= l; }
		const quadric_t plane = PlaneQuadric( &x[t[0] * 5], e1, e2 );
		for ( int j = 0; j < 3; j++ ) {
			q[t[j]].Add( plane );
		}
	}
	// the outline: distance to the line of an edge with one triangle
	for ( int i = 0; i < nt; i++ ) {
		for ( int j = 0; j < 3 && !gone[i]; j++ ) {
			const int a = indexes[i * 3 + j], b = indexes[i * 3 + ( j + 1 ) % 3];
			if ( edges[ std::make_pair( Min( place[a], place[b] ), Max( place[a], place[b] ) ) ] != 1 ) {
				continue;
			}
			double e1[5] = { 0 }, none[5] = { 0 };
			idVec3 dir = verts[b].xyz - verts[a].xyz;
			dir.Normalize();
			for ( int k = 0; k < 3; k++ ) { e1[k] = dir[k]; }
			double p[5];
			memcpy( p, &x[a * 5], sizeof( p ) );
			quadric_t line = PlaneQuadric( p, e1, none );
			// position only
			line.a[3] = line.a[4] = line.a[7] = line.a[8] = line.a[10] = line.a[11] = line.a[12] = line.a[13] = line.a[14] = 0.0;
			line.c -= p[3] * p[3] + p[4] * p[4];
			line.b[3] = line.b[4] = 0.0;
			q[a].Add( line );
			q[b].Add( line );
		}
	}

	std::vector<int> stamp( np, 0 ), target( nv, -1 );
	std::priority_queue<collapse_t> heap;
	// where the vertices of a place would go; false: not all have a partner
	auto partners = [&]( int from, int to, std::vector<std::pair<int, int> > &moves ) {
		moves.clear();
		for ( size_t w = 0; w < wedges[from].size(); w++ ) {
			const int v = wedges[from][w];
			int partner = -1;
			bool used = false;
			for ( size_t t = 0; t < tris[from].size() && partner < 0; t++ ) {
				const int *idx = &indexes[tris[from][t] * 3];
				if ( gone[tris[from][t]] || ( idx[0] != v && idx[1] != v && idx[2] != v ) ) {
					continue;
				}
				used = true;
				for ( int j = 0; j < 3; j++ ) {
					if ( place[idx[j]] == to ) {
						partner = idx[j];
					}
				}
			}
			if ( used && partner < 0 ) {
				return false;
			}
			if ( used ) {
				moves.push_back( std::make_pair( v, partner ) );
			}
		}
		return !moves.empty();
	};
	auto push = [&]( int from, int to ) {
		std::vector<std::pair<int, int> > moves;
		if ( !partners( from, to, moves ) ) {
			return;
		}
		double cost = 0;
		for ( size_t i = 0; i < moves.size(); i++ ) {
			quadric_t s = q[moves[i].first];
			s.Add( q[moves[i].second] );
			cost = Max( cost, s.At( &x[moves[i].second * 5] ) / Max( s.planes, 1.0 ) );
		}
		if ( cost <= eps * eps ) {
			const collapse_t c = { cost, from, to, stamp[from] + stamp[to] };
			heap.push( c );
		}
	};
	for ( std::map<std::pair<int, int>, int>::iterator it = edges.begin(); it != edges.end(); ++it ) {
		push( it->first.first, it->first.second );
		push( it->first.second, it->first.first );
	}
	std::vector<std::pair<int, int> > moves;
	while ( !heap.empty() ) {
		const collapse_t c = heap.top();
		heap.pop();
		if ( c.stamp != stamp[c.from] + stamp[c.to] || !partners( c.from, c.to, moves ) ) {
			continue;
		}
		// no triangle may turn over or become a line
		const idVec3 to = verts[wedges[c.to][0]].xyz;
		bool ok = true;
		for ( size_t i = 0; i < tris[c.from].size() && ok; i++ ) {
			const int t = tris[c.from][i];
			if ( gone[t] ) {
				continue;
			}
			idVec3 p[3];
			bool shared = false;
			for ( int j = 0; j < 3; j++ ) {
				p[j] = verts[indexes[t * 3 + j]].xyz;
				shared |= place[indexes[t * 3 + j]] == c.to;
			}
			if ( shared ) {
				continue;
			}
			const idVec3 before = TriNormal( p[0], p[1], p[2] );
			for ( int j = 0; j < 3; j++ ) {
				if ( place[indexes[t * 3 + j]] == c.from ) {
					p[j] = to;
				}
			}
			const idVec3 after = TriNormal( p[0], p[1], p[2] );
			ok = before * after > 0.5f * before.Length() * after.Length() && after.Length() > 1e-4f;
		}
		if ( !ok ) {
			continue;
		}
		for ( size_t i = 0; i < moves.size(); i++ ) {
			q[moves[i].second].Add( q[moves[i].first] );
		}
		for ( size_t i = 0; i < tris[c.from].size(); i++ ) {
			const int t = tris[c.from][i];
			if ( gone[t] ) {
				continue;
			}
			int *idx = &indexes[t * 3];
			bool shared = false;
			for ( int j = 0; j < 3; j++ ) {
				shared |= place[idx[j]] == c.to;
			}
			if ( shared ) {
				gone[t] = true;
				continue;
			}
			for ( int j = 0; j < 3; j++ ) {
				for ( size_t k = 0; k < moves.size(); k++ ) {
					if ( idx[j] == moves[k].first ) {
						idx[j] = moves[k].second;
						break;
					}
				}
			}
			tris[c.to].push_back( t );
		}
		tris[c.from].clear();
		// costs around it are new
		stamp[c.to]++;
		stamp[c.from] = -1000000000;
		std::vector<int> around;
		for ( size_t i = 0; i < tris[c.to].size(); i++ ) {
			for ( int j = 0; j < 3 && !gone[tris[c.to][i]]; j++ ) {
				const int p = place[indexes[tris[c.to][i] * 3 + j]];
				if ( p != c.to && std::find( around.begin(), around.end(), p ) == around.end() ) {
					around.push_back( p );
				}
			}
		}
		for ( size_t i = 0; i < around.size(); i++ ) {
			push( c.to, around[i] );
			push( around[i], c.to );
		}
	}

	std::vector<idDrawVert> outVerts;
	std::vector<int> outIndexes, number( nv, -1 );
	for ( int i = 0; i < nt; i++ ) {
		for ( int j = 0; j < 3 && !gone[i]; j++ ) {
			const int v = indexes[i * 3 + j];
			if ( number[v] < 0 ) {
				number[v] = outVerts.size();
				outVerts.push_back( verts[v] );
			}
			outIndexes.push_back( number[v] );
		}
	}
	if ( !outIndexes.size() ) {
		return false;
	}
	verts.swap( outVerts );
	indexes.swap( outIndexes );
	return true;
}
}

namespace {
void AddBox( std::vector<idDrawVert> &verts, std::vector<int> &indexes, const idBounds &box, idDrawVert v ) {
	static const int faces[36] = { 0,2,1, 1,2,3, 4,5,6, 5,7,6, 0,1,4, 1,5,4, 2,6,3, 3,6,7, 0,4,2, 2,4,6, 1,3,5, 3,7,5 };
	const int first = verts.size();
	for ( int j = 0; j < 8; j++ ) {
		v.xyz.Set( box[j & 1].x, box[( j >> 1 ) & 1].y, box[j >> 2].z );
		verts.push_back( v );
	}
	for ( int j = 0; j < 36; j++ ) {
		indexes.push_back( first + faces[j] );
	}
}

/*
A chain is 32 links of 80 triangles, a tree 337 branches. Small parts become
boxes. Of what is still more than 300 triangles, the parts with the least
surface go: twigs, never anything above one percent of the whole.
*/
void SimplifyParts( std::vector<idDrawVert> &verts, std::vector<int> &indexes ) {
	std::map<std::vector<float>, int> places;
	std::vector<int> part( verts.size() );			// union-find over the vertices
	auto find = [&]( int i ) {
		while ( part[i] != i ) {
			i = part[i] = part[part[i]];
		}
		return i;
	};
	for ( size_t i = 0; i < verts.size(); i++ ) {
		const float key[3] = { verts[i].xyz.x, verts[i].xyz.y, verts[i].xyz.z };
		part[i] = places.insert( std::make_pair( std::vector<float>( key, key + 3 ), ( int )i ) ).first->second;
	}
	for ( size_t i = 0; i < indexes.size(); i += 3 ) {
		part[find( indexes[i] )] = find( indexes[i + 1] );
		part[find( indexes[i + 1] )] = find( indexes[i + 2] );
	}
	struct part_t {
		double				area;
		idBounds			box;
		std::vector<int>	indexes;
	};
	std::map<int, part_t> parts;
	double total = 0;
	for ( size_t i = 0; i < indexes.size(); i += 3 ) {
		std::pair<std::map<int, part_t>::iterator, bool> at = parts.insert( std::make_pair( find( indexes[i] ), part_t() ) );
		part_t &p = at.first->second;
		if ( at.second ) {
			p.area = 0;
			p.box.Clear();
		}
		const double area = TriNormal( verts[indexes[i]].xyz, verts[indexes[i + 1]].xyz, verts[indexes[i + 2]].xyz ).Length();
		p.area += area;
		total += area;
		for ( int j = 0; j < 3; j++ ) {
			p.box.AddPoint( verts[indexes[i + j]].xyz );
			p.indexes.push_back( indexes[i + j] );
		}
	}
	std::vector<const part_t *> order;
	for ( std::map<int, part_t>::const_iterator i = parts.begin(); i != parts.end(); ++i ) {
		order.push_back( &i->second );
	}
	std::stable_sort( order.begin(), order.end(), []( const part_t *a, const part_t *b ) { return a->area > b->area; } );
	std::vector<idDrawVert> outVerts;
	std::vector<int> outIndexes;
	for ( size_t i = 0; i < order.size(); i++ ) {
		const part_t &p = *order[i];
		if ( outIndexes.size() >= 3 * 300 && p.area < 0.01 * total ) {
			break;
		}
		const idVec3 size = p.box[1] - p.box[0];
		int thin = 0;
		for ( int j = 0; j < 3; j++ ) {
			thin += size[j] <= 14.0f;
		}
		if ( p.indexes.size() > 36 && thin >= 2 && size.x + size.y + size.z < 64.0f ) {
			AddBox( outVerts, outIndexes, p.box, verts[p.indexes[0]] );
			continue;
		}
		std::map<int, int> number;
		for ( size_t j = 0; j < p.indexes.size(); j++ ) {
			std::pair<std::map<int, int>::iterator, bool> at = number.insert( std::make_pair( p.indexes[j], ( int )outVerts.size() ) );
			if ( at.second ) {
				outVerts.push_back( verts[p.indexes[j]] );
			}
			outIndexes.push_back( at.first->second );
		}
	}
	verts.swap( outVerts );
	indexes.swap( outIndexes );
}
}

// the collision is made from the render model: coarser still
void DC_SimplifyCollision( const char *name ) {
	idRenderModel *model = renderModelManager->CheckModel( name );
	if ( !model ) {
		return;
	}
	const idBounds bounds = model->Bounds( NULL );
	const float eps = idMath::ClampFloat( 0.3f, 2.0f, 0.02f * ( bounds[1] - bounds[0] ).Length() );
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		srfTriangles_t *tri = model->Surface( i )->geometry;
		if ( !tri || tri->numIndexes <= 36 ) {
			continue;
		}
		std::vector<idDrawVert> verts( tri->verts, tri->verts + tri->numVerts );
		std::vector<int> indexes( tri->indexes, tri->indexes + tri->numIndexes );
		// chains, ropes, twigs: a limit for the number, up to 6 units off
		float e = eps;
		while ( e > 0.05f && !SimplifySurface( verts, indexes, e, false ) ) {
			e *= 0.5f;		// thin links
		}
		while ( e >= eps && e < 6.0f && indexes.size() > 3 * 200 && SimplifySurface( verts, indexes, e, false ) ) {
			e *= 1.5f;
		}
		idBounds box;
		box.Clear();
		for ( size_t j = 0; j < verts.size(); j++ ) {
			box.AddPoint( verts[j].xyz );
		}
		const idVec3 size = box[1] - box[0];
		int thin = 0;
		for ( int j = 0; j < 3; j++ ) {
			thin += size[j] <= 8.0f;
		}
		if ( indexes.size() > 3 * 200 && thin >= 2 && tri->numVerts >= 8 ) {
			verts.resize( 1 );
			indexes.clear();
			AddBox( verts, indexes, box, verts[0] );
		}
		SimplifyParts( verts, indexes );
		if ( ( int )verts.size() > tri->numVerts || ( int )indexes.size() > tri->numIndexes ) {
			continue;		// no room, cannot be: a part has at least 8 corners
		}
		tri->numVerts = verts.size();
		tri->numIndexes = indexes.size();
		for ( int j = 0; j < tri->numVerts; j++ ) {
			tri->verts[j] = verts[j];
		}
		for ( int j = 0; j < tri->numIndexes; j++ ) {
			tri->indexes[j] = indexes[j];
		}
	}
}

/*
====================
DC_WriteModels

DC_WRITE_MODELS=<folder>: every .lwo and .ase the game has. With
DC_MODELS_BINARY=1 from the .dsm that are there: the output must be the same.
====================
*/
static void WriteModel( const idRenderModelStatic &m, FILE *f ) {
	fwrite( "DSM1", 1, 4, f );
	fwrite( &m.bounds, 1, sizeof( m.bounds ), f );
	int n = m.surfaces.Num();
	fwrite( &n, 4, 1, f );
	for ( int i = 0; i < m.surfaces.Num(); i++ ) {
		const modelSurface_t &s = m.surfaces[i];
		const srfTriangles_t *tri = s.geometry;
		std::vector<idDrawVert> verts( tri->verts, tri->verts + tri->numVerts );
		std::vector<int> indexes( tri->indexes, tri->indexes + tri->numIndexes );
		if ( getenv( "DC_SIMPLIFY_MODELS" ) && tri->numIndexes > 36 ) {
			const double size = ( m.bounds[1] - m.bounds[0] ).Length();
			SimplifySurface( verts, indexes, idMath::ClampFloat( 0.1f, 1.0f, 0.01f * size ) );
		}
		const int numVerts = verts.size(), numIndexes = indexes.size();
		fwrite( &s.id, 4, 1, f );
		n = idStr::Length( s.shader->GetName() );
		fwrite( &n, 4, 1, f );
		fwrite( s.shader->GetName(), 1, n, f );
		fwrite( &tri->bounds, 1, sizeof( tri->bounds ), f );
		fwrite( &numVerts, 4, 1, f );
		fwrite( &numIndexes, 4, 1, f );
		for ( int j = 0; j < numVerts; j++ ) {
			const idDrawVert &d = verts[j];
			dsmVertex_t v;
			for ( int k = 0; k < 3; k++ ) {
				v.xyz[k] = d.xyz[k];
				v.normal[k] = d.normal[k];
			}
			v.st[0] = d.st[0];
			v.st[1] = d.st[1];
			memcpy( v.color, d.color, 4 );
			fwrite( &v, sizeof( v ), 1, f );
		}
		for ( int j = 0; j < numIndexes; j++ ) {
			const unsigned short index = indexes[j];
			fwrite( &index, 2, 1, f );
		}
	}
}

void DC_WriteModels( const char *folder ) {
	int written = 0, skipped = 0, collision = 0;
	static const char *const types[] = { ".lwo", ".ase" };
	dcReadModelText = getenv( "DC_MODELS_BINARY" ) == NULL;
	for ( int t = 0; t < 2; t++ ) {
		idFileList *files = fileSystem->ListFilesTree( "models", types[t], true );
		for ( int i = 0; i < files->GetNumFiles(); i++ ) {
			idStr name = files->GetFile( i );
			name.ToLower();
			idRenderModelStatic *m = new idRenderModelStatic;
			m->InitFromFile( name );
			bool ok = !m->IsDefaultModel();
			for ( int j = 0; j < m->surfaces.Num(); j++ ) {
				ok &= m->surfaces[j].geometry->numVerts <= 65535;
			}
			if ( ok ) {
				idStr path = va( "%s/%s.dsm", folder, name.c_str() );
				fileSystem->CreateOSPath( path );
				FILE *f = fopen( path, "wb" );
				if ( !f ) {
					common->Warning( "cannot write %s", path.c_str() );
					break;
				}
				WriteModel( *m, f );
				fclose( f );
				written++;
				collision += collisionModelManager->DC_WriteModel( name, va( "%s/%s.dcm", folder, name.c_str() ) );
			} else {
				skipped++;
			}
			delete m;
		}
		fileSystem->FreeFileList( files );
	}
	dcReadModelText = false;
	common->Printf( "[DC] %d static models written, %d skipped, %d collision models\n", written, skipped, collision );
}
#endif

#endif
