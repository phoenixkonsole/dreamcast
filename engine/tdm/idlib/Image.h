/*
===========================================================================

Dreamcast port of The Dark Mod, based on the Doom 3 GPL Source Code.

This program is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version.

===========================================================================
*/

#ifndef __TDM_IMAGE_H__
#define __TDM_IMAGE_H__

#include <boost/filesystem.hpp>
namespace fs = boost::filesystem;

/*
===============================================================================

	Pictures that the game itself reads or writes. The original does it with
	DevIL. The Dreamcast has no such pictures: the light that falls on the
	player is computed from the light list, not read back from a rendered
	picture, and screenshots go the way of the engine.

===============================================================================
*/

class Image {
public:
	enum Format { AUTO_DETECT = 0, TGA, PNG, JPG, GIF, BMP };

	static Format			GetFormatFromString( const char * ) { return TGA; }

							Image( void ) : m_Width( 0 ), m_Height( 0 ), m_Bpp( 0 ) {}
							Image( const idStr &name ) : m_Name( name ), m_Width( 0 ), m_Height( 0 ), m_Bpp( 0 ) {}

	void					Unload( void ) {}
	bool					Init( int, int, int ) { return false; }
	bool					LoadImageFromVfs( const char * = NULL ) { return false; }
	bool					LoadImageFromFile( const fs::path & ) { return false; }
	bool					LoadImageFromMemory( const unsigned char *, unsigned int, const char * = NULL ) { return false; }
	bool					SaveImageToFile( const fs::path &, Format = TGA ) const { return false; }
	bool					SaveImageToVfs( const char *, Format = TGA ) const { return false; }
	unsigned char *			GetImageData( void ) { return NULL; }
	unsigned int			GetDataLength( void ) const { return 0; }

	idStr					m_Name;
	int						m_Width;
	int						m_Height;
	int						m_Bpp;
};

#endif /* !__TDM_IMAGE_H__ */
