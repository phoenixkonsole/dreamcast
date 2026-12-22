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


#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"
#include "renderer/tr_local.h"

#include "renderer/Model_local.h"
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
		fwrite( &s.id, 4, 1, f );
		n = idStr::Length( s.shader->GetName() );
		fwrite( &n, 4, 1, f );
		fwrite( s.shader->GetName(), 1, n, f );
		fwrite( &tri->bounds, 1, sizeof( tri->bounds ), f );
		fwrite( &tri->numVerts, 4, 1, f );
		fwrite( &tri->numIndexes, 4, 1, f );
		for ( int j = 0; j < tri->numVerts; j++ ) {
			const idDrawVert &d = tri->verts[j];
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
		for ( int j = 0; j < tri->numIndexes; j++ ) {
			const unsigned short index = tri->indexes[j];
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
