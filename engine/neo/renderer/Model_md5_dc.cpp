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

#ifdef DC_HOST_ANALYSIS
#include <malloc.h>
#endif

#ifdef ID_DREAMCAST_PORT

/*
===============================================================================

	Binary MD5 meshes (<file>.md5mesh.dmb, written by tools/d3dc md5mesh.py)

	The text form is read as one file into memory (up to 600 KB) and parsed
	with temporary weight lists; on a fragmented Dreamcast heap that block
	is often not there. The binary form is read in pieces and holds the
	weights in vertex order, already scaled by their bias.

===============================================================================
*/

static const int DMB_VERSION = 2;
static const unsigned short DC_WEIGHT_LAST = 0x8000;

/*
====================
idMD5Mesh::PackWeights

24 bytes per weight (an idVec4 and two ints) become 10: the scaled offset
in 16 bits per component with a scale for the mesh (an error of at most
1/65534 of the largest offset: 0.002 units for a 100 unit model), the bias
in 16 bits (1/131070). The SIMD skinning reads the float form, so the
Dreamcast skins with TransformPacked.
====================
*/
void idMD5Mesh::PackWeights( void ) {
	int i, c;
	float maxv = 0.0f;

	if ( numWeights <= 0 || scaledWeights == NULL ) {
		return;
	}
	for ( i = 0; i < numWeights; i++ ) {
		for ( c = 0; c < 3; c++ ) {
			maxv = Max( maxv, idMath::Fabs( scaledWeights[i][c] ) );
		}
		if ( weightIndex[i*2] / ( int )sizeof( idJointMat ) >= DC_WEIGHT_LAST ) {
			return;		// keep the float form
		}
	}
	weightScale = maxv > 0.0f ? maxv / 32767.0f : 1.0f;
	const float inv = 1.0f / weightScale;
	packedWeights = ( dcWeight_t * )Mem_Alloc( numWeights * sizeof( packedWeights[0] ) );
	packedJoints = ( unsigned short * )Mem_Alloc( numWeights * sizeof( packedJoints[0] ) );
	for ( i = 0; i < numWeights; i++ ) {
		for ( c = 0; c < 3; c++ ) {
			int q = idMath::FtoiFast( scaledWeights[i][c] * inv + ( scaledWeights[i][c] >= 0.0f ? 0.5f : -0.5f ) );
			packedWeights[i].xyz[c] = ( short )idMath::ClampInt( -32767, 32767, q );
		}
		int b = idMath::FtoiFast( scaledWeights[i].w * 65535.0f + 0.5f );
		packedWeights[i].bias = ( unsigned short )idMath::ClampInt( 0, 65535, b );
		packedJoints[i] = ( unsigned short )( weightIndex[i*2] / sizeof( idJointMat ) ) | ( weightIndex[i*2+1] ? DC_WEIGHT_LAST : 0 );
	}
	Mem_Free16( scaledWeights );
	Mem_Free16( weightIndex );
	scaledWeights = NULL;
	weightIndex = NULL;
}

/*
====================
idMD5Mesh::TransformPacked

As idSIMD_Generic::TransformVerts, with the offsets scaled by scale (see
TransformScaledVerts)
====================
*/
void idMD5Mesh::TransformPacked( idDrawVert *verts, const idJointMat *joints, float scale ) const {
	const float s = weightScale * scale;
	const float biasScale = 1.0f / 65535.0f;
	const int numVerts = texCoords.Num();
	int j = 0;

	for ( int i = 0; i < numVerts; i++ ) {
		float x = 0.0f, y = 0.0f, z = 0.0f;
		unsigned short jn;
		do {
			jn = packedJoints[ j ];
			const float *m = joints[ jn & ~DC_WEIGHT_LAST ].ToFloatPtr();
			const dcWeight_t &w = packedWeights[ j ];
			const float wx = w.xyz[0] * s, wy = w.xyz[1] * s, wz = w.xyz[2] * s, ww = w.bias * biasScale;
			x += m[0] * wx + m[1] * wy + m[2] * wz + m[3] * ww;
			y += m[4] * wx + m[5] * wy + m[6] * wz + m[7] * ww;
			z += m[8] * wx + m[9] * wy + m[10] * wz + m[11] * ww;
			j++;
		} while ( !( jn & DC_WEIGHT_LAST ) );
		verts[i].xyz.Set( x, y, z );
	}
}

int idMD5Mesh::WeightJoint( int i ) const {
	return packedJoints[i] & ~DC_WEIGHT_LAST;
}

float idMD5Mesh::WeightBias( int i ) const {
	return packedWeights[i].bias * ( 1.0f / 65535.0f );
}

bool idMD5Mesh::WeightLast( int i ) const {
	return ( packedJoints[i] & DC_WEIGHT_LAST ) != 0;
}

#ifdef DC_HOST_ANALYSIS
static bool dcMD5ForceText;
#endif

static bool DMB_Read( idFile *f, void *dst, int n ) {
	return n <= 0 || f->Read( dst, n ) == n;
}

static bool DMB_ReadString( idFile *f, idStr &s ) {
	unsigned short len;
	char buf[ 256 ];
	if ( !DMB_Read( f, &len, 2 ) || len >= sizeof( buf ) || !DMB_Read( f, buf, len ) ) {
		return false;
	}
	buf[ len ] = '\0';
	s = buf;
	return true;
}

/*
====================
idMD5Mesh::LoadBinary
====================
*/
bool idMD5Mesh::LoadBinary( idFile *f, int numJoints, const idJointMat *joints ) {
	idStr shaderName;
	unsigned int nv, nt, nw;
	idList<unsigned short> perVertex;
	idList<unsigned short> weightJoint;
	idList<int> tris;
	int i, j, k;

	if ( !DMB_ReadString( f, shaderName ) || !DMB_Read( f, &nv, 4 ) || nv > 0x100000 ) {
		return false;
	}
	shader = declManager->FindMaterial( shaderName );

	texCoords.SetNum( nv );
	perVertex.SetNum( nv );
	if ( !DMB_Read( f, texCoords.Ptr(), nv * sizeof( idVec2 ) ) || !DMB_Read( f, perVertex.Ptr(), nv * 2 ) ) {
		return false;
	}
	if ( !DMB_Read( f, &nt, 4 ) || nt > 0x100000 ) {
		return false;
	}
	numTris = nt;
	tris.SetNum( nt * 3 );
	if ( !DMB_Read( f, tris.Ptr(), nt * 12 ) || !DMB_Read( f, &nw, 4 ) || nw > 0x100000 ) {
		return false;
	}
	for ( i = 0; i < tris.Num(); i++ ) {
		if ( tris[ i ] < 0 || tris[ i ] >= ( int )nv ) {
			return false;
		}
	}
	numWeights = 0;
	for ( i = 0; i < ( int )nv; i++ ) {
		if ( !perVertex[ i ] ) {
			return false;		// vertex without any joint weights
		}
		numWeights += perVertex[ i ];
	}
	if ( numWeights != ( int )nw ) {
		return false;
	}
	scaledWeights = ( idVec4 * )Mem_Alloc16( nw * sizeof( scaledWeights[0] ) );
	weightIndex = ( int * )Mem_Alloc16( nw * 2 * sizeof( weightIndex[0] ) );
	weightJoint.SetNum( nw );
	if ( !DMB_Read( f, scaledWeights, nw * sizeof( idVec4 ) ) || !DMB_Read( f, weightJoint.Ptr(), nw * 2 ) ) {
		return false;
	}
	for ( k = 0, i = 0; i < ( int )nv; i++ ) {
		for ( j = 0; j < perVertex[ i ]; j++, k++ ) {
			if ( weightJoint[ k ] >= numJoints ) {
				return false;
			}
			weightIndex[ k * 2 + 0 ] = weightJoint[ k ] * sizeof( idJointMat );
			weightIndex[ k * 2 + 1 ] = 0;
		}
		weightIndex[ k * 2 - 1 ] = 1;
	}
	// padding to 4 bytes
	int pad = ( 4 - ( f->Tell() & 3 ) ) & 3;
	char skip[ 4 ];
	if ( !DMB_Read( f, skip, pad ) ) {
		return false;
	}
	perVertex.Clear();
	weightJoint.Clear();
	FinishMesh( tris.Ptr(), tris.Num(), joints );
	return true;
}

/*
====================
idRenderModelMD5::LoadBinary

Spawning a character or a weapon needs its joints, default pose and bounds.
The meshes (1.1 MB on demo_mars_city1) are read when the model is drawn for
the first time and then stay: the surfaces of cached dynamic models share
the indexes of their deformInfo. The game keeps pointers to the joints, so
reading the meshes leaves them alone.
====================
*/
bool idRenderModelMD5::LoadBinary( bool meshesOnly ) {
	char magic[ 4 ];
	unsigned int header[ 3 ];
	float fileBounds[ 6 ];
	int i;

#ifdef DC_HOST_ANALYSIS
	if ( dcMD5ForceText || getenv( "DC_MD5_TEXT" ) ) {
		return false;
	}
#endif
#ifdef DC_HOST_ANALYSIS
	size_t dcm0 = mallinfo2().uordblks;
#endif
	idFile *f = fileSystem->OpenFileRead( name + ".dmb" );
	if ( !f ) {
		return false;
	}
	bool ok = DMB_Read( f, magic, 4 ) && !memcmp( magic, "DMB1", 4 ) && DMB_Read( f, header, sizeof( header ) )
		&& header[0] == ( unsigned int )DMB_VERSION && header[1] < 1024 && header[2] < 256
		&& DMB_Read( f, fileBounds, sizeof( fileBounds ) )
		&& ( !meshesOnly || header[1] == ( unsigned int )joints.Num() );
	if ( ok ) {
		int numJoints = header[1];
		if ( !meshesOnly ) {
			joints.SetGranularity( 1 );
			joints.SetNum( numJoints );
			defaultPose.SetGranularity( 1 );
			defaultPose.SetNum( numJoints );
		} else {
			meshes.SetGranularity( 1 );
			meshes.SetNum( header[2] );
		}
		idJointMat *poseMat3 = ( idJointMat * )_alloca16( numJoints * sizeof( *poseMat3 ) );

		for ( i = 0; i < numJoints && ok; i++ ) {
			idJointQuat pose;
			idStr jointName;
			int parent;
			float tq[ 6 ];
			ok = DMB_ReadString( f, jointName ) && DMB_Read( f, &parent, 4 ) && DMB_Read( f, tq, sizeof( tq ) )
				&& parent < i;
			if ( !ok ) {
				break;
			}
			pose.t.Set( tq[0], tq[1], tq[2] );
			pose.q.Set( tq[3], tq[4], tq[5], 0.0f );
			pose.q.w = pose.q.CalcW();
			// as in LoadModel: the file holds the pose in model space
			poseMat3[ i ].SetRotation( pose.q.ToMat3() );
			poseMat3[ i ].SetTranslation( pose.t );
			if ( meshesOnly ) {
				continue;
			}
			joints[ i ].name = jointName;
			joints[ i ].parent = parent < 0 ? NULL : &joints[ parent ];
			if ( parent >= 0 ) {
				pose.q = ( poseMat3[ i ].ToMat3() * poseMat3[ parent ].ToMat3().Transpose() ).ToQuat();
				pose.t = ( poseMat3[ i ].ToVec3() - poseMat3[ parent ].ToVec3() ) * poseMat3[ parent ].ToMat3().Transpose();
			}
			defaultPose[ i ] = pose;
		}
		for ( i = 0; i < meshes.Num() && ok; i++ ) {
			ok = meshes[ i ].LoadBinary( f, numJoints, poseMat3 );
		}
		if ( ok && !meshesOnly ) {
			bounds[0].Set( fileBounds[0], fileBounds[1], fileBounds[2] );
			bounds[1].Set( fileBounds[3], fileBounds[4], fileBounds[5] );
		}
	}
	fileSystem->CloseFile( f );
	dcMeshesPending = ok && !meshesOnly;
	if ( !ok && meshesOnly ) {
		common->Warning( "%s.dmb: could not read the meshes", name.c_str() );
		meshes.Clear();
		return false;
	}
	if ( !ok ) {
		common->Warning( "%s.dmb is damaged, loading the text form", name.c_str() );
		PurgeModel();
		purged = false;
		return false;
	}
	if ( !meshesOnly ) {
		fileSystem->ReadFile( name, NULL, &timeStamp );
	}
#ifdef DC_HOST_ANALYSIS
	if ( getenv( "DC_MEMLOG" ) ) {
		int verts = 0, weights = 0;
		for ( i = 0; i < meshes.Num(); i++ ) {
			verts += meshes[i].NumVerts();
			weights += meshes[i].NumWeights();
		}
		common->Printf( "[DC] md5 mesh %s: %d bytes, %d joints %d meshes %d verts %d weights\n", name.c_str(),
			( int )( mallinfo2().uordblks - dcm0 ), joints.Num(), meshes.Num(), verts, weights );
	}
	if ( getenv( "DC_MD5CHECK" ) && !meshesOnly ) {
		LoadBinary( true );
		CompareWithText();
	}
#endif
	return true;
}

#ifdef DC_HOST_ANALYSIS
/*
====================
idRenderModelMD5::CompareWithText

DC_MD5CHECK=1: compare a binary mesh with the text form
====================
*/
void idRenderModelMD5::CompareWithText( void ) {
	idRenderModelMD5 text;
	text.name = name;
	dcMD5ForceText = true;
	text.LoadModel();
	dcMD5ForceText = false;

	bool same = text.joints.Num() == joints.Num() && text.meshes.Num() == meshes.Num() && text.bounds.Compare( bounds, 0.01f );
	float wdiff = 0.0f, pdiff = 0.0f;
	for ( int i = 0; same && i < joints.Num(); i++ ) {
		same = text.joints[i].name == joints[i].name && ( text.joints[i].parent ? text.joints[i].parent - text.joints.Ptr() : -1 ) ==
			( joints[i].parent ? joints[i].parent - joints.Ptr() : -1 );
		pdiff = Max( pdiff, ( text.defaultPose[i].t - defaultPose[i].t ).LengthFast() );
	}
	for ( int i = 0; same && i < meshes.Num(); i++ ) {
		const idMD5Mesh &a = text.meshes[i], &b = meshes[i];
		same = a.shader == b.shader && a.numWeights == b.numWeights && a.numTris == b.numTris && a.texCoords.Num() == b.texCoords.Num()
			&& a.deformInfo->numIndexes == b.deformInfo->numIndexes && a.deformInfo->numOutputVerts == b.deformInfo->numOutputVerts
			&& a.deformInfo->numDupVerts == b.deformInfo->numDupVerts;
		for ( int j = 0; same && j < a.numWeights; j++ ) {
			same = a.packedJoints[j] == b.packedJoints[j];
			for ( int c = 0; c < 3; c++ ) {
				wdiff = Max( wdiff, idMath::Fabs( a.packedWeights[j].xyz[c] * a.weightScale - b.packedWeights[j].xyz[c] * b.weightScale ) );
			}
			wdiff = Max( wdiff, idMath::Fabs( a.WeightBias( j ) - b.WeightBias( j ) ) );
		}
		for ( int j = 0; same && j < a.deformInfo->numIndexes; j++ ) {
			same = a.deformInfo->indexes[j] == b.deformInfo->indexes[j];
		}
		for ( int j = 0; same && j < a.texCoords.Num(); j++ ) {
			same = a.texCoords[j] == b.texCoords[j];
		}
	}
	common->Printf( "[DC] md5check %s: %s, weights %g, pose %g\n", name.c_str(), same ? "OK" : "DIFFERENT", wdiff, pdiff );
}
#endif

#endif /* ID_DREAMCAST_PORT */
