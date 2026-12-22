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
#include "framework/miniz/miniz.h"

#include "framework/File_Deflate.h"

/*
===============================================================================

	Deflate compressed savegames.

	A compressed savegame starts with SAVE_DEFLATE_MAGIC, followed by a zlib
	stream of what an uncompressed savegame holds. A mars_city1 savegame
	shrinks from 2.35 MB to about 0.4 MB. Files without the magic are read
	as they are, so older savegames still load.

	The wrapper owns the file it wraps and closes it when deleted.

===============================================================================
*/

static const char	SAVE_DEFLATE_MAGIC[4] = { 'D', 'C', 'Z', '1' };
static const int	DEFLATE_IO_SIZE = 16 * 1024;

class idFile_Deflate : public idFile {
public:
							idFile_Deflate( idFile *file, bool write );
	virtual					~idFile_Deflate( void );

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
	mz_stream				stream;
	byte *					io;
};

idFile_Deflate::idFile_Deflate( idFile *file, bool write ) {
	inner = file;
	writing = write;
	finished = false;
	position = 0;
	memset( &stream, 0, sizeof( stream ) );
	io = ( byte * )Mem_Alloc( DEFLATE_IO_SIZE );
	if ( writing ) {
		valid = io != NULL && mz_deflateInit( &stream, MZ_DEFAULT_LEVEL ) == MZ_OK;
		stream.next_out = io;
		stream.avail_out = DEFLATE_IO_SIZE;
	} else {
		valid = io != NULL && mz_inflateInit( &stream ) == MZ_OK;
		stream.next_in = io;
		stream.avail_in = 0;
	}
}

idFile_Deflate::~idFile_Deflate( void ) {
	if ( writing && valid && inner != NULL ) {
		// finish the stream
		int status;
		do {
			status = mz_deflate( &stream, MZ_FINISH );
			int n = DEFLATE_IO_SIZE - stream.avail_out;
			if ( n > 0 ) {
				inner->Write( io, n );
			}
			stream.next_out = io;
			stream.avail_out = DEFLATE_IO_SIZE;
		} while ( status == MZ_OK );
		if ( status != MZ_STREAM_END ) {
			common->Warning( "idFile_Deflate: could not finish '%s'", inner->GetName() );
		}
	}
	// both are safe on a stream that never got its state
	if ( writing ) {
		mz_deflateEnd( &stream );
	} else {
		mz_inflateEnd( &stream );
	}
	Mem_Free( io );
	if ( inner != NULL ) {
		fileSystem->CloseFile( inner );
	}
}

int idFile_Deflate::Write( const void *buffer, int len ) {
	if ( !writing || !valid ) {
		return 0;
	}
	stream.next_in = ( const unsigned char * )buffer;
	stream.avail_in = len;
	while ( stream.avail_in > 0 ) {
		if ( mz_deflate( &stream, MZ_NO_FLUSH ) != MZ_OK ) {
			valid = false;
			common->Warning( "idFile_Deflate: compression of '%s' failed", inner->GetName() );
			return 0;
		}
		if ( stream.avail_out == 0 ) {
			inner->Write( io, DEFLATE_IO_SIZE );
			stream.next_out = io;
			stream.avail_out = DEFLATE_IO_SIZE;
		}
	}
	position += len;
	return len;
}

int idFile_Deflate::Read( void *buffer, int len ) {
	if ( writing || !valid ) {
		return 0;
	}
	stream.next_out = ( unsigned char * )buffer;
	stream.avail_out = len;
	while ( stream.avail_out > 0 && !finished ) {
		if ( stream.avail_in == 0 ) {
			int n = inner->Read( io, DEFLATE_IO_SIZE );
			stream.next_in = io;
			stream.avail_in = n > 0 ? n : 0;
		}
		int status = mz_inflate( &stream, MZ_NO_FLUSH );
		if ( status == MZ_STREAM_END ) {
			finished = true;
		} else if ( status != MZ_OK ) {
			// MZ_BUF_ERROR with no input left: the file is cut short
			valid = false;
			break;
		}
	}
	int got = len - stream.avail_out;
	position += got;
	return got;
}

/*
================
DeflateFileWrite
================
*/
idFile *DeflateFileWrite( idFile *file ) {
	if ( file == NULL ) {
		return NULL;
	}
	idFile_Deflate *f = new idFile_Deflate( file, true );
	if ( !f->IsValid() ) {
		// the compressor needs 170 KB on the Dreamcast: store it as it is
		common->Warning( "DeflateFileWrite: no memory to compress '%s'", file->GetName() );
		f->Detach();
		delete f;
		return file;
	}
	file->Write( SAVE_DEFLATE_MAGIC, sizeof( SAVE_DEFLATE_MAGIC ) );
	return f;
}

/*
================
DeflateFileRead
================
*/
idFile *DeflateFileRead( idFile *file ) {
	char magic[4];

	if ( file == NULL ) {
		return NULL;
	}
	if ( file->Read( magic, sizeof( magic ) ) != sizeof( magic ) || memcmp( magic, SAVE_DEFLATE_MAGIC, sizeof( magic ) ) != 0 ) {
		file->Seek( 0, FS_SEEK_SET );
		return file;
	}
	return new idFile_Deflate( file, false );
}
