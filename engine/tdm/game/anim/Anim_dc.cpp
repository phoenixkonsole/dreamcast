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

	Dreamcast port: binary MD5 animations (<file>.md5anim.dca).

	tools/d3dc/d3dc/anims.py writes them. Only the header and the joint
	table stay in memory; the frame data (bounds, base frame, components
	quantized to 16 bits) is read from the file when the animation is
	played and kept in a cache with a budget of dc_animCacheKB. The least
	recently used animations are dropped from the cache when it is full.
	Of long animations (cinematics, up to 0.7 MB) only the bounds, the base
	frame and two windows of frames are cached, the windows follow the
	playback. Two, because a blend at the loop point needs the last and the
	first frame.
	No pointer into the cache is kept across calls: idMD5Anim decodes the
	frames it needs into the caller's buffers (FrameComponents).

===============================================================================
*/

#include "precompiled_game.h"
#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "framework/FileSystem.h"

#include "Game_local.h"

#include "anim/Anim.h"

#ifdef ID_DREAMCAST_PORT

#define DCA_VERSION			1
#define DCA_HEADER_MAX		16384
#define DCA_STREAM_SIZE		( 48 * 1024 )	// longer frame data is read in windows
#define DCA_WINDOW_SIZE		( 12 * 1024 )

static idCVar dc_animCacheKB( "dc_animCacheKB", "1024", CVAR_GAME | CVAR_INTEGER, "Dreamcast: memory for the frames of animations being played, in KB" );

class dcAnimCache {
public:
	static void			Link( const idMD5Anim *anim );
	static void			Unlink( const idMD5Anim *anim );
	static void			MakeRoom( int size, const idMD5Anim *keep );
	static bool			Reclaim( void );

	static idMD5Anim *	head;		// most recently used
	static idMD5Anim *	tail;
	static const idMD5Anim *busy;	// being read, not to be dropped by Reclaim
	static int			used;
	static int			loads;
	static int			loadedBytes;
};

idMD5Anim *	dcAnimCache::head = NULL;
idMD5Anim *	dcAnimCache::tail = NULL;
const idMD5Anim *dcAnimCache::busy = NULL;
int			dcAnimCache::used = 0;
int			dcAnimCache::loads = 0;
int			dcAnimCache::loadedBytes = 0;

void dcAnimCache::Link( const idMD5Anim *anim ) {
	idMD5Anim *a = const_cast<idMD5Anim *>( anim );
	a->dcPrev = NULL;
	a->dcNext = head;
	if ( head ) {
		head->dcPrev = a;
	} else {
		tail = a;
	}
	head = a;
}

void dcAnimCache::Unlink( const idMD5Anim *anim ) {
	if ( anim->dcPrev ) {
		anim->dcPrev->dcNext = anim->dcNext;
	} else if ( head == anim ) {
		head = anim->dcNext;
	}
	if ( anim->dcNext ) {
		anim->dcNext->dcPrev = anim->dcPrev;
	} else if ( tail == anim ) {
		tail = anim->dcPrev;
	}
	anim->dcPrev = anim->dcNext = NULL;
}

void dcAnimCache::MakeRoom( int size, const idMD5Anim *keep ) {
	int budget = dc_animCacheKB.GetInteger() * 1024;
	while ( tail && used + size > budget ) {
		idMD5Anim *victim = tail;
		if ( victim == keep ) {
			victim = victim->dcPrev;
			if ( !victim ) {
				break;
			}
		}
		victim->FreeFrameData();
	}
}

#ifndef DC_HOST_ANALYSIS
extern bool (*dc_reclaimMemory)( void );	// idlib/Heap.cpp
#endif

// The heap is full: give up the least recently used frames. The readers copy
// what they need out of FrameData() before they allocate anything.
bool dcAnimCache::Reclaim( void ) {
	idMD5Anim *victim = tail;
	if ( victim && victim == busy ) {
		victim = victim->dcPrev;
	}
	if ( !victim ) {
		return false;
	}
	victim->FreeFrameData();
	return true;
}

/*
====================
idMD5Anim::FreeFrameData
====================
*/
void idMD5Anim::FreeFrameData( void ) {
	if ( dcData ) {
		dcAnimCache::Unlink( this );
		Mem_Free( dcData );
		dcData = NULL;
		dcAnimCache::used -= CacheSize();
	}
}

// bounds, base frame, minimum and scale of the components
int idMD5Anim::HeadSize( void ) const {
	return numFrames * 6 * sizeof( short ) + numJoints * sizeof( idJointQuat ) + numAnimatedComponents * 2 * sizeof( float );
}

int idMD5Anim::CacheSize( void ) const {
	return dcWinFrames ? HeadSize() + 2 * dcWinFrames * numAnimatedComponents * ( int )sizeof( short ) : dcDataSize;
}

/*
====================
idMD5Anim::FrameWords

The quantized components of a frame. A pointer into the cache, valid until
the next call.
====================
*/
const unsigned short *idMD5Anim::FrameWords( int frame ) const {
	const byte *data = FrameData();
	unsigned short *words = ( unsigned short * )( const_cast<byte *>( data ) + HeadSize() );
	if ( !dcWinFrames ) {
		return words + frame * numAnimatedComponents;
	}
	for ( int i = 0; i < 2; i++ ) {
		int w = dcWinLast ^ i;
		if ( dcWinFirst[w] >= 0 && frame >= dcWinFirst[w] && frame < dcWinFirst[w] + dcWinFrames ) {
			dcWinLast = w;
			return words + ( w * dcWinFrames + frame - dcWinFirst[w] ) * numAnimatedComponents;
		}
	}
	// read the frames from this one on, at the end the last ones
	int w = dcWinLast ^ 1;
	int first = Min( frame, numFrames - dcWinFrames );
	int frameBytes = numAnimatedComponents * sizeof( short );
	unsigned short *dest = words + w * dcWinFrames * numAnimatedComponents;
	const idMD5Anim *oldBusy = dcAnimCache::busy;
	dcAnimCache::busy = this;
	idFile *f = fileSystem->OpenFileRead( name + ".dca" );
	if ( !f || f->Seek( dcDataOffset + HeadSize() + first * frameBytes, FS_SEEK_SET ) != 0
			|| f->Read( dest, dcWinFrames * frameBytes ) != dcWinFrames * frameBytes ) {
		gameLocal.Warning( "could not read frame %d of %s", first, name.c_str() );
		memset( dest, 0, dcWinFrames * frameBytes );
	}
	if ( f ) {
		fileSystem->CloseFile( f );
	}
	dcAnimCache::busy = oldBusy;
	dcAnimCache::loadedBytes += dcWinFrames * frameBytes;
	dcWinFirst[w] = first;
	dcWinLast = w;
	return dest + ( frame - first ) * numAnimatedComponents;
}

/*
====================
idMD5Anim::FrameData

The frame data of a binary animation, read into the cache if needed.
====================
*/
const byte *idMD5Anim::FrameData( void ) const {
	if ( dcData ) {
		if ( dcAnimCache::head != this ) {
			dcAnimCache::Unlink( this );
			dcAnimCache::Link( this );
		}
		return dcData;
	}

#ifndef DC_HOST_ANALYSIS
	dc_reclaimMemory = dcAnimCache::Reclaim;
#endif
	const int size = CacheSize();
	const int readSize = dcWinFrames ? HeadSize() : dcDataSize;
	dcAnimCache::MakeRoom( size, this );
	dcData = ( byte * )Mem_Alloc( size );
	dcWinFirst[0] = dcWinFirst[1] = -1;
	dcAnimCache::used += size;
	dcAnimCache::Link( this );
	dcAnimCache::loads++;
	dcAnimCache::loadedBytes += readSize;

	const idMD5Anim *oldBusy = dcAnimCache::busy;
	dcAnimCache::busy = this;
	idStr fileName = name + ".dca";
	idFile *f = fileSystem->OpenFileRead( fileName );
	bool ok = f && f->Seek( dcDataOffset, FS_SEEK_SET ) == 0 && f->Read( dcData, readSize ) == readSize;
	if ( f ) {
		fileSystem->CloseFile( f );
	}
	if ( !ok ) {
		// keep going with a still base pose rather than garbage
		gameLocal.Warning( "could not read the frames of %s", fileName.c_str() );
		memset( dcData, 0, size );
		short *b = ( short * )dcData;
		for ( int i = 0; i < numFrames; i++ ) {
			b[i * 6 + 0] = b[i * 6 + 1] = b[i * 6 + 2] = -16;
			b[i * 6 + 3] = b[i * 6 + 4] = b[i * 6 + 5] = 16;
		}
		idJointQuat *base = ( idJointQuat * )( dcData + numFrames * 6 * sizeof( short ) );
		for ( int i = 0; i < numJoints; i++ ) {
			base[i].q.Set( 0.0f, 0.0f, 0.0f, 1.0f );
		}
	}
	dcAnimCache::busy = oldBusy;
#ifdef DC_HOST_ANALYSIS
	if ( getenv( "DC_ANIMCACHE_LOG" ) ) {
		common->Printf( "[DC] anim cache: load %s %d bytes, %d in use, %d loads %d bytes\n", name.c_str(), size,
			dcAnimCache::used, dcAnimCache::loads, dcAnimCache::loadedBytes );
	}
#endif
	return dcData;
}

static int DCA_Int( const byte *p ) {
	int v;
	memcpy( &v, p, 4 );
	return LittleInt( v );
}

static float DCA_Float( const byte *p ) {
	float v;
	memcpy( &v, p, 4 );
	return LittleFloat( v );
}

static int DCA_Short( const byte *p ) {
	short v;
	memcpy( &v, p, 2 );
	return LittleShort( v );
}

/*
====================
idMD5Anim::LoadBinary

Reads the header and joint table of <filename>.dca.
====================
*/
bool idMD5Anim::LoadBinary( const char *filename ) {
	idStr fileName = filename;
	fileName += ".dca";
	idFile *f = fileSystem->OpenFileRead( fileName );
	if ( !f ) {
		return false;
	}
	int len = Min( f->Length(), DCA_HEADER_MAX );
	byte *buf = ( byte * )Mem_Alloc( len );
	bool ok = f->Read( buf, len ) == len && len >= 52 && memcmp( buf, "DCA1", 4 ) == 0 && DCA_Int( buf + 4 ) == DCA_VERSION;
	int fileLength = f->Length();
	fileSystem->CloseFile( f );
	if ( !ok ) {
		gameLocal.Warning( "%s is not a DCA%d animation", fileName.c_str(), DCA_VERSION );
		Mem_Free( buf );
		return false;
	}

	Free();
	name = filename;
	numFrames = DCA_Int( buf + 8 );
	numJoints = DCA_Int( buf + 12 );
	frameRate = DCA_Int( buf + 16 );
	numAnimatedComponents = DCA_Int( buf + 20 );
	totaldelta.Set( DCA_Float( buf + 24 ), DCA_Float( buf + 28 ), DCA_Float( buf + 32 ) );
	baseRoot.q.Set( DCA_Float( buf + 36 ), DCA_Float( buf + 40 ), DCA_Float( buf + 44 ), DCA_Float( buf + 48 ) );
	baseRoot.t.Zero();
	if ( numFrames <= 0 || numJoints <= 0 || frameRate <= 0 || numAnimatedComponents < 0 || numAnimatedComponents > numJoints * 6 ) {
		ok = false;
	}

	int pos = 52;
	jointInfo.SetGranularity( 1 );
	jointInfo.SetNum( ok ? numJoints : 0 );
	for ( int i = 0; ok && i < numJoints; i++ ) {
		char jointName[256];
		int n = pos + 2 <= len ? ( unsigned short )DCA_Short( buf + pos ) : 256;
		if ( n >= ( int )sizeof( jointName ) || pos + 2 + n + 6 > len ) {
			ok = false;
			break;
		}
		memcpy( jointName, buf + pos + 2, n );
		jointName[n] = '\0';
		pos += 2 + n;
		jointInfo[i].nameIndex = animationLib.JointIndex( jointName );
		jointInfo[i].parentNum = DCA_Short( buf + pos );
		jointInfo[i].animBits = DCA_Short( buf + pos + 2 );
		jointInfo[i].firstComponent = DCA_Short( buf + pos + 4 );
		pos += 6;
		if ( jointInfo[i].parentNum >= i || ( i != 0 && jointInfo[i].parentNum < 0 ) || ( jointInfo[i].animBits & ~63 ) ) {
			ok = false;
		}
	}
	pos = ( pos + 3 ) & ~3;
	if ( ok && pos + 4 <= len ) {
		dcDataSize = DCA_Int( buf + pos );
		dcDataOffset = pos + 4;
		int expected = numFrames * 6 * sizeof( short ) + numJoints * sizeof( idJointQuat )
			+ numAnimatedComponents * 2 * sizeof( float ) + numFrames * numAnimatedComponents * sizeof( short );
		ok = dcDataSize == expected && dcDataOffset + dcDataSize <= fileLength;
	} else {
		ok = false;
	}
	Mem_Free( buf );
	if ( !ok ) {
		gameLocal.Warning( "%s is damaged", fileName.c_str() );
		Free();
		return false;
	}

	dcWinFrames = 0;
	if ( dcDataSize > DCA_STREAM_SIZE && numAnimatedComponents ) {
		int n = Max( 2, DCA_WINDOW_SIZE / ( numAnimatedComponents * ( int )sizeof( short ) ) );
		if ( n * 2 < numFrames ) {
			dcWinFrames = n;
		}
	}

	// we don't count last frame because it would cause a 1 frame pause at the end
	animLength = ( ( numFrames - 1 ) * 1000 + frameRate - 1 ) / frameRate;

#ifdef DC_HOST_ANALYSIS
	common->Printf( "[DC] anim %s: %d frames %d joints %d components %d bytes (binary, %d on demand)\n", filename, numFrames, numJoints,
		numAnimatedComponents, ( int )Allocated(), dcDataSize );
	if ( getenv( "DC_ANIMCHECK" ) ) {
		CompareWithText( filename );
	}
#endif
	return true;
}

#ifdef DC_HOST_ANALYSIS
bool dcAnimForceText = false;
/*
====================
idMD5Anim::CompareWithText

Every frame of the binary animation against the text file.
====================
*/
void idMD5Anim::CompareWithText( const char *filename ) const {
	static float worstQ = 0.0f, worstT = 0.0f;
	idMD5Anim *text = new idMD5Anim();
	dcAnimForceText = true;
	bool ok = text->LoadAnim( filename );
	dcAnimForceText = false;
	if ( !ok ) {
		common->Printf( "[DC] animcheck %s: no text file\n", filename );
		delete text;
		return;
	}
	bool same = text->numFrames == numFrames && text->numJoints == numJoints && text->frameRate == frameRate
		&& text->numAnimatedComponents == numAnimatedComponents && text->animLength == animLength;
	for ( int i = 0; same && i < numJoints; i++ ) {
		same = text->jointInfo[i].nameIndex == jointInfo[i].nameIndex && text->jointInfo[i].parentNum == jointInfo[i].parentNum
			&& text->jointInfo[i].animBits == jointInfo[i].animBits && text->jointInfo[i].firstComponent == jointInfo[i].firstComponent;
	}
	float dq = 0.0f, dt = 0.0f, dd = ( text->totaldelta - totaldelta ).LengthFast();
	bool boundsOk = true;
	if ( same ) {
		int *index = new int[numJoints];
		idJointQuat *a = new idJointQuat[numJoints], *b = new idJointQuat[numJoints];
		for ( int i = 0; i < numJoints; i++ ) {
			index[i] = i;
		}
		for ( int f = 0; f < numFrames; f++ ) {
			GetSingleFrame( f, a, index, numJoints );
			text->GetSingleFrame( f, b, index, numJoints );
			for ( int i = 0; i < numJoints; i++ ) {
				for ( int k = 0; k < 4; k++ ) {
					dq = Max( dq, idMath::Fabs( a[i].q[k] - b[i].q[k] ) );
				}
				for ( int k = 0; k < 3; k++ ) {
					dt = Max( dt, idMath::Fabs( a[i].t[k] - b[i].t[k] ) );
				}
			}
			idBounds bb, tb;
			FrameBounds( f, bb );
			text->FrameBounds( f, tb );
			if ( !bb.ContainsPoint( tb[0] ) || !bb.ContainsPoint( tb[1] ) || ( bb[1] - bb[0] ).Length() > ( tb[1] - tb[0] ).Length() + 4.0f ) {
				boundsOk = false;
			}
		}
		// interpolated frames and the origin between frames
		for ( int t = 0; t < animLength; t += 37 ) {
			frameBlend_t fb;
			ConvertTimeToFrame( t, 1, fb );
			GetInterpolatedFrame( fb, a, index, numJoints );
			text->GetInterpolatedFrame( fb, b, index, numJoints );
			idVec3 oa, ob;
			GetOrigin( oa, t, 1 );
			text->GetOrigin( ob, t, 1 );
			dt = Max( dt, ( oa - ob ).LengthFast() );
			for ( int i = 0; i < numJoints; i++ ) {
				for ( int k = 0; k < 4; k++ ) {
					dq = Max( dq, idMath::Fabs( a[i].q[k] - b[i].q[k] ) );
				}
				for ( int k = 0; k < 3; k++ ) {
					dt = Max( dt, idMath::Fabs( a[i].t[k] - b[i].t[k] ) );
				}
			}
		}
		delete[] index;
		delete[] a;
		delete[] b;
	}
	worstQ = Max( worstQ, dq );
	worstT = Max( worstT, dt );
	common->Printf( "[DC] animcheck %s: %s, bounds %s, max diff quat %g pos %g delta %g (worst so far %g %g)\n", filename,
		same ? "header same" : "HEADER DIFFERS", boundsOk ? "ok" : "WRONG", dq, dt, dd, worstQ, worstT );
	delete text;
}
#endif

#endif
