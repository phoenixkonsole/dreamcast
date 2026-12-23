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

#ifndef __FILE_LZMA_H__
#define __FILE_LZMA_H__

/*
===============================================================================

	Compressed savegames, see File_Lzma.cpp. Both take over the given file.

===============================================================================
*/

// Returns a file that compresses what is written to it into file, or file
// itself if there is no memory for that.
idFile *	LzmaFileWrite( idFile *file );

// Returns a file that reads a file written through LzmaFileWrite, or the
// file itself if it is not compressed.
idFile *	LzmaFileRead( idFile *file );

#ifdef ID_DREAMCAST_PORT
// Where savegames go and where the compressor works (850 KB), NULL: files and
// main memory. See dc/sys/dc_vmu.cpp.
struct dcSaveStore_t {
	void *		(*Alloc)( int bytes );
	void		(*Free)( void *mem );
	idFile *	(*OpenWrite)( const char *title );	// closing it stores it
	idFile *	(*OpenRead)( void );
	bool		(*Stored)( void );					// did the last one get stored?
};
extern const dcSaveStore_t *dc_saveStore;
#endif

#endif /* !__FILE_LZMA_H__ */
