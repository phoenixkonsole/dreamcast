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

#include "framework/File_Lzma.h"

/*
===============================================================================

	LZMA compressed savegames.

	A VMU has 100 KB. A savegame of a part of a map has 0.6 to 1 MB, deflate
	leaves 140 KB of that, LZMA with this window 100 KB, and 70 KB together
	with what idSaveGame::WriteDict leaves out.

	The file starts with SAVE_LZMA_MAGIC, followed by a raw LZMA stream
	(lc 3, lp 0, pb 2) with an end marker. The compressor takes the longest
	match and looks one byte ahead, as the fast mode of xz.

===============================================================================
*/

static const char	SAVE_LZMA_MAGIC[4] = { 'D', 'C', 'S', '1' };
static const int	WINDOW = 128 * 1024;
static const int	AHEAD = 4096;				// not compressed yet, at most
static const int	MAX_DISTANCE = WINDOW - AHEAD;
static const int	HASH_BITS = 14;
static const int	CHAIN_DEPTH = 24;
static const int	MIN_AHEAD = 273 + 4;		// longest match and one hash
static const int	IO_SIZE = 4096;

#ifdef ID_DREAMCAST_PORT
const dcSaveStore_t *dc_saveStore;
#endif

static void *WorkAlloc( int bytes ) {
#ifdef ID_DREAMCAST_PORT
	if ( dc_saveStore ) {
		return dc_saveStore->Alloc( bytes );
	}
#endif
	return Mem_Alloc( bytes );
}

static void WorkFree( void *mem ) {
#ifdef ID_DREAMCAST_PORT
	if ( dc_saveStore ) {
		if ( mem ) {
			dc_saveStore->Free( mem );
		}
		return;
	}
#endif
	Mem_Free( mem );
}

typedef unsigned short prob_t;

enum { STATES = 12, POS_STATES = 4, LEN_STATES = 4, END_POS = 14, FULL_DISTANCES = 128 };

struct lenProbs_t {
	prob_t	choice, choice2;
	prob_t	low[POS_STATES][8];
	prob_t	mid[POS_STATES][8];
	prob_t	high[256];
};

struct probs_t {
	prob_t	isMatch[STATES][POS_STATES];
	prob_t	isRep[STATES], isRepG0[STATES], isRepG1[STATES], isRepG2[STATES];
	prob_t	isRep0Long[STATES][POS_STATES];
	prob_t	slot[LEN_STATES][64];
	prob_t	special[FULL_DISTANCES - END_POS + 1];
	prob_t	align[16];
	lenProbs_t	len, repLen;
	prob_t	literal[8][0x300];
};

static int AfterLiteral( int s )	{ return s < 4 ? 0 : s < 10 ? s - 3 : s - 6; }
static int AfterMatch( int s )		{ return s < 7 ? 7 : 10; }
static int AfterRep( int s )		{ return s < 7 ? 8 : 11; }
static int AfterShortRep( int s )	{ return s < 7 ? 9 : 11; }

class idFile_Lzma : public idFile {
public:
							idFile_Lzma( idFile *file, bool write );
	virtual					~idFile_Lzma( void );

	bool					IsValid( void ) const { return valid; }
	idFile *				Detach( void ) { idFile *f = inner; inner = NULL; return f; }

	virtual const char *	GetName( void ) { return inner->GetName(); }
	virtual const char *	GetFullPath( void ) { return inner->GetFullPath(); }
	virtual int				Read( void *buffer, int len );
	virtual int				Write( const void *buffer, int len );
	virtual int				Length( void ) { return position; }
	virtual ID_TIME_T		Timestamp( void ) { return inner->Timestamp(); }
	virtual int				Tell( void ) { return position; }
	virtual void			ForceFlush( void ) {}
	virtual void			Flush( void ) {}
	virtual int				Seek( long offset, fsOrigin_t origin ) { return -1; }

private:
	idFile *				inner;
	bool					writing;
	bool					valid;
	bool					finished;
	int						position;		// uncompressed bytes read or written

	byte *					window;			// the last WINDOW bytes, at their position modulo WINDOW
	probs_t *				p;
	byte *					io;
	int						ioPos, ioEnd;
	unsigned int			range;
	int						state;
	unsigned int			rep[4];			// distances - 1
	unsigned int			at;				// next byte to compress or to decompress

	// compressor
	int *					head;			// last position + 1 of a hash
	int *					prev;			// the one before that
	unsigned int			fill;			// end of what is in the window
	unsigned int			hashed;			// positions before are in the chains
	unsigned long long		low;
	byte					cache;
	unsigned int			cacheSize;
	int						nextLen;		// what was found when looking ahead
	unsigned int			nextDist, nextAt;

	byte					Win( unsigned int pos ) const { return window[pos & ( WINDOW - 1 )]; }
	void					OutByte( byte b );
	void					ShiftLow( void );
	void					Bit( prob_t &prob, int bit );
	void					Tree( prob_t *probs, int bits, int value );
	void					ReverseTree( prob_t *probs, int bits, int value );
	void					Direct( unsigned int value, int bits );
	void					Length( lenProbs_t &l, int len );
	void					Literal( void );
	void					Match( unsigned int dist, int len );
	void					Rep( int index, int len );
	void					Insert( unsigned int end );
	int						MatchLength( unsigned int pos, unsigned int dist, int max ) const;
	int						Find( unsigned int pos, unsigned int &dist );
	void					Step( void );

	// decompressor
	unsigned int			code;
	int						pendingLen;		// rest of a match, for the next Read
	int						zeros;			// bytes read behind the end of the file

	int						InByte( void );
	int						GetBit( prob_t &prob );
	int						GetTree( prob_t *probs, int bits );
	int						GetReverseTree( prob_t *probs, int bits );
	int						GetLength( lenProbs_t &l );
	bool					Next( void );
};

idFile_Lzma::idFile_Lzma( idFile *file, bool write ) {
	inner = file;
	writing = write;
	finished = false;
	position = 0;
	ioPos = ioEnd = 0;
	at = fill = hashed = 0;
	state = 0;
	rep[0] = rep[1] = rep[2] = rep[3] = 0;
	range = 0xFFFFFFFFu;
	low = 0;
	cache = 0;
	cacheSize = 1;
	nextLen = 0;
	nextDist = 0;
	nextAt = 0xFFFFFFFFu;
	code = 0;
	pendingLen = zeros = 0;
	head = prev = NULL;
	window = ( byte * )WorkAlloc( WINDOW );
	p = ( probs_t * )Mem_Alloc( sizeof( *p ) );
	io = ( byte * )Mem_Alloc( IO_SIZE );
	valid = window != NULL && p != NULL && io != NULL;
	if ( writing && valid ) {
		head = ( int * )WorkAlloc( sizeof( int ) << HASH_BITS );
		prev = ( int * )WorkAlloc( WINDOW * sizeof( int ) );
		valid = head != NULL && prev != NULL;
		if ( valid ) {
			memset( head, 0, sizeof( int ) << HASH_BITS );
		}
	}
	if ( !valid ) {
		return;
	}
	for ( unsigned int i = 0; i < sizeof( *p ) / sizeof( prob_t ); i++ ) {
		( ( prob_t * )p )[i] = 1024;
	}
	if ( !writing ) {
		for ( int i = 0; i < 5; i++ ) {
			code = code << 8 | InByte();
		}
	}
}

idFile_Lzma::~idFile_Lzma( void ) {
	if ( writing && valid && inner != NULL ) {
		while ( at < fill ) {
			Step();
		}
		// the end marker: a match with a distance no file has
		const int ps = at & 3;
		Bit( p->isMatch[state][ps], 1 );
		Bit( p->isRep[state], 0 );
		Match( 0xFFFFFFFFu, 2 );
		for ( int i = 0; i < 5; i++ ) {
			ShiftLow();
		}
		inner->Write( io, ioPos );
	}
	WorkFree( prev );
	WorkFree( head );
	WorkFree( window );
	Mem_Free( io );
	Mem_Free( p );
	if ( inner != NULL ) {
		fileSystem->CloseFile( inner );
	}
}

/*
===============================================================================

	compressor

===============================================================================
*/

void idFile_Lzma::OutByte( byte b ) {
	io[ioPos++] = b;
	if ( ioPos == IO_SIZE ) {
		inner->Write( io, IO_SIZE );
		ioPos = 0;
	}
}

void idFile_Lzma::ShiftLow( void ) {
	if ( ( unsigned int )low < 0xFF000000u || ( low >> 32 ) != 0 ) {
		const byte carry = ( byte )( low >> 32 );
		do {
			OutByte( ( byte )( cache + carry ) );
			cache = 0xFF;
		} while ( --cacheSize != 0 );
		cache = ( byte )( ( unsigned int )low >> 24 );
	}
	cacheSize++;
	low = ( unsigned int )low << 8;
}

void idFile_Lzma::Bit( prob_t &prob, int bit ) {
	const unsigned int bound = ( range >> 11 ) * prob;
	if ( !bit ) {
		range = bound;
		prob += ( 2048 - prob ) >> 5;
	} else {
		low += bound;
		range -= bound;
		prob -= prob >> 5;
	}
	while ( range < ( 1u << 24 ) ) {
		range <<= 8;
		ShiftLow();
	}
}

void idFile_Lzma::Tree( prob_t *probs, int bits, int value ) {
	int m = 1;
	while ( bits-- > 0 ) {
		const int bit = ( value >> bits ) & 1;
		Bit( probs[m], bit );
		m = m << 1 | bit;
	}
}

void idFile_Lzma::ReverseTree( prob_t *probs, int bits, int value ) {
	int m = 1;
	while ( bits-- > 0 ) {
		const int bit = value & 1;
		value >>= 1;
		Bit( probs[m], bit );
		m = m << 1 | bit;
	}
}

void idFile_Lzma::Direct( unsigned int value, int bits ) {
	while ( bits-- > 0 ) {
		range >>= 1;
		if ( ( value >> bits ) & 1 ) {
			low += range;
		}
		while ( range < ( 1u << 24 ) ) {
			range <<= 8;
			ShiftLow();
		}
	}
}

void idFile_Lzma::Length( lenProbs_t &l, int len ) {
	const int ps = at & 3;
	len -= 2;
	if ( len < 8 ) {
		Bit( l.choice, 0 );
		Tree( l.low[ps], 3, len );
	} else if ( len < 16 ) {
		Bit( l.choice, 1 );
		Bit( l.choice2, 0 );
		Tree( l.mid[ps], 3, len - 8 );
	} else {
		Bit( l.choice, 1 );
		Bit( l.choice2, 1 );
		Tree( l.high, 8, len - 16 );
	}
}

void idFile_Lzma::Literal( void ) {
	const int symbol = Win( at );
	prob_t *probs = p->literal[at ? Win( at - 1 ) >> 5 : 0];
	Bit( p->isMatch[state][at & 3], 0 );
	int m = 1;
	int bit = 7;
	if ( state >= 7 ) {
		const int match = Win( at - rep[0] - 1 );
		for ( ; bit >= 0; bit-- ) {
			const int mb = ( match >> bit ) & 1, b = ( symbol >> bit ) & 1;
			Bit( probs[( ( 1 + mb ) << 8 ) + m], b );
			m = m << 1 | b;
			if ( mb != b ) {
				bit--;
				break;
			}
		}
	}
	for ( ; bit >= 0; bit-- ) {
		const int b = ( symbol >> bit ) & 1;
		Bit( probs[m], b );
		m = m << 1 | b;
	}
	state = AfterLiteral( state );
	at++;
}

// isMatch and isRep are out already
void idFile_Lzma::Match( unsigned int dist, int len ) {
	Length( p->len, len );
	int slot = dist;
	if ( dist >= 4 ) {
		int n = 31;
		while ( !( dist >> n ) ) {
			n--;
		}
		slot = n * 2 + ( ( dist >> ( n - 1 ) ) & 1 );
	}
	Tree( p->slot[Min( len - 2, LEN_STATES - 1 )], 6, slot );
	if ( slot >= 4 ) {
		const int bits = ( slot >> 1 ) - 1;
		const unsigned int base = ( 2u | ( slot & 1 ) ) << bits;
		if ( slot < END_POS ) {
			ReverseTree( p->special + base - slot, bits, dist - base );
		} else {
			Direct( ( dist - base ) >> 4, bits - 4 );
			ReverseTree( p->align, 4, dist & 15 );
		}
	}
	rep[3] = rep[2];
	rep[2] = rep[1];
	rep[1] = rep[0];
	rep[0] = dist;
	state = AfterMatch( state );
	at += len;
}

void idFile_Lzma::Rep( int index, int len ) {
	const int ps = at & 3;
	Bit( p->isMatch[state][ps], 1 );
	Bit( p->isRep[state], 1 );
	if ( index == 0 ) {
		Bit( p->isRepG0[state], 0 );
		Bit( p->isRep0Long[state][ps], len > 1 );
	} else {
		Bit( p->isRepG0[state], 1 );
		Bit( p->isRepG1[state], index > 1 );
		if ( index > 1 ) {
			Bit( p->isRepG2[state], index > 2 );
		}
		const unsigned int dist = rep[index];
		for ( int i = index; i > 0; i-- ) {
			rep[i] = rep[i - 1];
		}
		rep[0] = dist;
	}
	if ( len > 1 ) {
		Length( p->repLen, len );
		state = AfterRep( state );
	} else {
		state = AfterShortRep( state );
	}
	at += len;
}

// all positions before end
void idFile_Lzma::Insert( unsigned int end ) {
	for ( ; hashed < end; hashed++ ) {
		if ( hashed + 3 > fill ) {
			continue;
		}
		const unsigned int h = ( ( Win( hashed ) | Win( hashed + 1 ) << 8 | Win( hashed + 2 ) << 16 ) * 2654435761u ) >> ( 32 - HASH_BITS );
		prev[hashed & ( WINDOW - 1 )] = head[h];
		head[h] = hashed + 1;
	}
}

int idFile_Lzma::MatchLength( unsigned int pos, unsigned int dist, int max ) const {
	int n = 0;
	while ( n < max && Win( pos + n ) == Win( pos + n - dist - 1 ) ) {
		n++;
	}
	return n;
}

// the longest match, of equal ones the nearest
int idFile_Lzma::Find( unsigned int pos, unsigned int &dist ) {
	const int max = Min( ( int )( fill - pos ), 273 );
	int best = 2;
	if ( max < 3 ) {
		return 0;
	}
	Insert( pos );
	const unsigned int h = ( ( Win( pos ) | Win( pos + 1 ) << 8 | Win( pos + 2 ) << 16 ) * 2654435761u ) >> ( 32 - HASH_BITS );
	int c = head[h];
	for ( int depth = CHAIN_DEPTH; c > 0 && depth > 0; depth-- ) {
		const unsigned int d = pos - c;		// distance - 1
		if ( d >= ( unsigned int )MAX_DISTANCE ) {
			break;
		}
		if ( best >= max ) {
			break;
		}
		if ( Win( pos + best ) == Win( pos + best - d - 1 ) ) {
			const int n = MatchLength( pos, d, max );
			// three bytes from far away cost more than they save
			if ( n > best && ( n > 3 || d < 4096 ) ) {
				best = n;
				dist = d;
			}
		}
		c = prev[( c - 1 ) & ( WINDOW - 1 )];
	}
	return best > 2 ? best : 0;
}

void idFile_Lzma::Step( void ) {
	const int max = Min( ( int )( fill - at ), 273 );
	int repLen = 0, repIndex = 0;
	for ( int i = 0; i < 4; i++ ) {
		if ( rep[i] < at && rep[i] < ( unsigned int )MAX_DISTANCE ) {
			const int n = MatchLength( at, rep[i], max );
			if ( n > repLen ) {
				repLen = n;
				repIndex = i;
			}
		}
	}
	unsigned int dist = nextDist;
	int len = nextAt == at ? nextLen : Find( at, dist );
	nextAt = 0xFFFFFFFFu;

	if ( repLen >= 2 && ( repLen + 1 >= len || ( repLen + 2 >= len && dist >= 512 ) || ( repLen + 3 >= len && dist >= 32768 ) ) ) {
		Rep( repIndex, repLen );
		return;
	}
	if ( len >= 3 ) {
		// a better one at the next byte?
		if ( len < 64 && max > len ) {
			nextLen = Find( at + 1, nextDist );
			nextAt = at + 1;
			const bool better = nextLen > len + 1 || ( nextLen == len + 1 && nextDist < dist * 128 ) ||
				( nextLen == len && nextDist < dist / 128 );
			if ( better ) {
				Literal();
				return;
			}
		}
		Bit( p->isMatch[state][at & 3], 1 );
		Bit( p->isRep[state], 0 );
		Match( dist, len );
		return;
	}
	if ( rep[0] < at && rep[0] < ( unsigned int )MAX_DISTANCE && Win( at ) == Win( at - rep[0] - 1 ) ) {
		Rep( 0, 1 );
		return;
	}
	Literal();
}

int idFile_Lzma::Write( const void *buffer, int len ) {
	if ( !writing || !valid ) {
		return 0;
	}
	const byte *b = ( const byte * )buffer;
	for ( int left = len; left > 0; ) {
		const unsigned int to = fill & ( WINDOW - 1 );
		const int n = Min( Min( left, AHEAD - ( int )( fill - at ) ), WINDOW - ( int )to );
		memcpy( window + to, b, n );
		fill += n;
		b += n;
		left -= n;
		while ( fill - at >= ( unsigned int )MIN_AHEAD ) {
			Step();
		}
	}
	position += len;
	return len;
}

/*
===============================================================================

	decompressor

===============================================================================
*/

int idFile_Lzma::InByte( void ) {
	if ( ioPos == ioEnd ) {
		ioEnd = inner->Read( io, IO_SIZE );
		ioPos = 0;
		if ( ioEnd <= 0 ) {
			ioEnd = 0;
			if ( ++zeros > 8 ) {
				valid = false;		// cut short
			}
			return 0;
		}
	}
	return io[ioPos++];
}

int idFile_Lzma::GetBit( prob_t &prob ) {
	const unsigned int bound = ( range >> 11 ) * prob;
	int bit;
	if ( code < bound ) {
		range = bound;
		prob += ( 2048 - prob ) >> 5;
		bit = 0;
	} else {
		code -= bound;
		range -= bound;
		prob -= prob >> 5;
		bit = 1;
	}
	if ( range < ( 1u << 24 ) ) {
		range <<= 8;
		code = code << 8 | InByte();
	}
	return bit;
}

int idFile_Lzma::GetTree( prob_t *probs, int bits ) {
	int m = 1;
	for ( int i = 0; i < bits; i++ ) {
		m = m << 1 | GetBit( probs[m] );
	}
	return m - ( 1 << bits );
}

int idFile_Lzma::GetReverseTree( prob_t *probs, int bits ) {
	int m = 1, value = 0;
	for ( int i = 0; i < bits; i++ ) {
		const int bit = GetBit( probs[m] );
		m = m << 1 | bit;
		value |= bit << i;
	}
	return value;
}

int idFile_Lzma::GetLength( lenProbs_t &l ) {
	const int ps = at & 3;
	if ( !GetBit( l.choice ) ) {
		return 2 + GetTree( l.low[ps], 3 );
	}
	if ( !GetBit( l.choice2 ) ) {
		return 10 + GetTree( l.mid[ps], 3 );
	}
	return 18 + GetTree( l.high, 8 );
}

// decodes one literal or the start of a match, false: the end
bool idFile_Lzma::Next( void ) {
	const int ps = at & 3;
	if ( !GetBit( p->isMatch[state][ps] ) ) {
		prob_t *probs = p->literal[at ? Win( at - 1 ) >> 5 : 0];
		int m = 1;
		if ( state >= 7 ) {
			int match = Win( at - rep[0] - 1 );
			do {
				const int mb = ( match >> 7 ) & 1;
				match <<= 1;
				const int b = GetBit( probs[( ( 1 + mb ) << 8 ) + m] );
				m = m << 1 | b;
				if ( mb != b ) {
					break;
				}
			} while ( m < 0x100 );
		}
		while ( m < 0x100 ) {
			m = m << 1 | GetBit( probs[m] );
		}
		window[at & ( WINDOW - 1 )] = ( byte )m;
		at++;
		state = AfterLiteral( state );
		return true;
	}
	if ( GetBit( p->isRep[state] ) ) {
		if ( !GetBit( p->isRepG0[state] ) ) {
			if ( !GetBit( p->isRep0Long[state][ps] ) ) {
				state = AfterShortRep( state );
				pendingLen = 1;
				return true;
			}
		} else {
			int index = 1;
			if ( GetBit( p->isRepG1[state] ) ) {
				index = 2 + GetBit( p->isRepG2[state] );
			}
			const unsigned int dist = rep[index];
			for ( int i = index; i > 0; i-- ) {
				rep[i] = rep[i - 1];
			}
			rep[0] = dist;
		}
		pendingLen = GetLength( p->repLen );
		state = AfterRep( state );
	} else {
		rep[3] = rep[2];
		rep[2] = rep[1];
		rep[1] = rep[0];
		pendingLen = GetLength( p->len );
		state = AfterMatch( state );
		const int slot = GetTree( p->slot[Min( pendingLen - 2, LEN_STATES - 1 )], 6 );
		unsigned int dist = slot;
		if ( slot >= 4 ) {
			const int bits = ( slot >> 1 ) - 1;
			dist = ( 2u | ( slot & 1 ) ) << bits;
			if ( slot < END_POS ) {
				dist += GetReverseTree( p->special + dist - slot, bits );
			} else {
				unsigned int direct = 0;
				for ( int i = 0; i < bits - 4; i++ ) {
					range >>= 1;
					const int bit = code >= range;
					if ( bit ) {
						code -= range;
					}
					direct = direct << 1 | bit;
					if ( range < ( 1u << 24 ) ) {
						range <<= 8;
						code = code << 8 | InByte();
					}
				}
				dist += direct << 4;
				dist += GetReverseTree( p->align, 4 );
			}
		}
		if ( dist == 0xFFFFFFFFu ) {
			pendingLen = 0;
			finished = true;
			return false;
		}
		rep[0] = dist;
	}
	if ( rep[0] >= at || rep[0] >= ( unsigned int )WINDOW ) {
		valid = false;		// damaged
		pendingLen = 0;
	}
	return valid;
}

int idFile_Lzma::Read( void *buffer, int len ) {
	byte *b = ( byte * )buffer;
	int got = 0;
	if ( writing || !valid ) {
		return 0;
	}
	while ( got < len ) {
		if ( pendingLen > 0 ) {
			const byte c = Win( at - rep[0] - 1 );
			window[at & ( WINDOW - 1 )] = c;
			at++;
			pendingLen--;
			b[got++] = c;
			continue;
		}
		const unsigned int before = at;
		if ( finished || !valid || !Next() ) {
			break;
		}
		if ( at != before ) {
			b[got++] = Win( before );
		}
	}
	position += got;
	return got;
}

/*
================
LzmaFileWrite
================
*/
idFile *LzmaFileWrite( idFile *file ) {
	if ( file == NULL ) {
		return NULL;
	}
	idFile_Lzma *f = new idFile_Lzma( file, true );
	if ( !f->IsValid() ) {
		common->Warning( "LzmaFileWrite: no memory to compress '%s'", file->GetName() );
		f->Detach();
		delete f;
		return file;
	}
	file->Write( SAVE_LZMA_MAGIC, sizeof( SAVE_LZMA_MAGIC ) );
	return f;
}

/*
================
LzmaFileRead
================
*/
idFile *LzmaFileRead( idFile *file ) {
	char magic[4];

	if ( file == NULL ) {
		return NULL;
	}
	if ( file->Read( magic, sizeof( magic ) ) != sizeof( magic ) || memcmp( magic, SAVE_LZMA_MAGIC, sizeof( magic ) ) != 0 ) {
		file->Seek( 0, FS_SEEK_SET );
		return file;
	}
	return new idFile_Lzma( file, false );
}
