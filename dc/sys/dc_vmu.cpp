/*
===============================================================================

	Dreamcast port: saved games and settings on a memory card (VMU).

	A card has 200 blocks of 512 bytes. A saved game takes 100 to 190 of
	them, so there is one per card; another card holds another one. The
	compressor (framework/File_Lzma.cpp) works in video memory: main memory
	has no room for it, and the textures come back from the disc.

===============================================================================
*/
#include <kos.h>
#include <dc/maple/vmu.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <time.h>

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/CVarSystem.h"
#include "framework/File_Lzma.h"
#include "framework/Session_local.h"
#include "dc_gui.h"
#include "dc_vmu.h"
#include "dc_world.h"

namespace {

#ifdef DC_TDM
const char *const	SAVE_NAME = "DARKMOD_SAVE";
const char *const	CONFIG_NAME = "DARKMOD__CFG";
const char *const	GAME = "The Dark Mod";
const char			LETTER = 'T';
#else
const char *const	SAVE_NAME = "DOOM3___SAVE";
const char *const	CONFIG_NAME = "DOOM3____CFG";
const char *const	GAME = "Doom 3";
const char			LETTER = 'D';
#endif

const int	HEADER = sizeof( vmu_hdr_t ) + 512;		// with one icon
const int	CAPACITY = 200 * VMU_BLOCK_SIZE;

const char *result = "";
bool		stored;
bool		failed;			// result says why

// ------------------------------------------------------------ the package

// a letter in the five pixel font of the menu, in the colors of the game
void Header( byte *to, const char *title, int dataLen ) {
	static const byte glyphs[2][5] = { { 0x7f, 0x41, 0x41, 0x22, 0x1c }, { 0x01, 0x01, 0x7f, 0x01, 0x01 } };
	vmu_hdr_t &h = *(vmu_hdr_t *)to;
	memset( to, 0, HEADER );
	memset( h.desc_short, ' ', sizeof( h.desc_short ) );
	memset( h.desc_long, ' ', sizeof( h.desc_long ) );
	memcpy( h.desc_short, GAME, strlen( GAME ) );
	memcpy( h.desc_long, title, Min( strlen( title ), sizeof( h.desc_long ) ) );
	strcpy( h.app_id, "DHEWM3DC" );
	h.icon_cnt = 1;
	h.data_len = dataLen;
	h.icon_pal[0] = 0xf112;
	h.icon_pal[1] = LETTER == 'D' ? 0xfc31 : 0xfca6;
	h.icon_pal[2] = 0xf445;
	byte *icon = to + sizeof( vmu_hdr_t );
	for ( int y = 0; y < 32; y++ ) {
		for ( int x = 0; x < 32; x++ ) {
			const int gx = ( x - 6 ) >> 2, gy = ( y - 2 ) >> 2;
			int c = x < 1 || y < 1 || x > 30 || y > 30 ? 2 : 0;
			if ( x >= 6 && y >= 2 && gx < 5 && gy < 7 && ( glyphs[LETTER == 'T'][gx] >> gy & 1 ) ) {
				c = 1;
			}
			icon[y * 16 + x / 2] |= x & 1 ? c : c << 4;
		}
	}
	// the checksum of the whole package, with 0 in its place
	unsigned n = 0;
	for ( int i = 0; i < HEADER + dataLen; i++ ) {
		n ^= to[i] << 8;
		for ( int bit = 0; bit < 8; bit++ ) {
			n = n & 0x8000 ? n << 1 ^ 4129 : n << 1;
		}
	}
	h.crc = n & 0xffff;
}

// -------------------------------------------------------------- the cards

// Reads up to blocks blocks of a file. to: at least that long
int ReadBlocks( maple_device_t *dev, const char *name, void *to, int blocks ) {
	vmu_root_t root;
	int size = -1;
	if ( vmufs_root_read( dev, &root ) < 0 ) {
		return -1;
	}
	vmu_dir_t *dir = (vmu_dir_t *)malloc( vmufs_dir_blocks( &root ) );
	uint16_t *fat = (uint16_t *)malloc( vmufs_fat_blocks( &root ) );
	if ( dir && fat && vmufs_dir_read( dev, &root, dir ) >= 0 && vmufs_fat_read( dev, &root, fat ) >= 0 ) {
		const int i = vmufs_dir_find( &root, dir, name );
		if ( i >= 0 ) {
			vmu_dir_t entry = dir[i];
			entry.filesize = Min( (int)entry.filesize, blocks );
			// -3: there is more in the file than asked for
			const int status = vmufs_file_read( dev, fat, &entry, to );
			if ( status >= 0 || ( status == -3 && entry.filesize < dir[i].filesize ) ) {
				size = entry.filesize * VMU_BLOCK_SIZE;
			}
		}
	}
	free( dir );
	free( fat );
	return size;
}

maple_device_t *Card( int i ) {
	return maple_enum_type( i, MAPLE_FUNC_MEMCARD );
}

// the card with the file
maple_device_t *Find( const char *name, vmu_hdr_t &header ) {
	static byte block[VMU_BLOCK_SIZE] __attribute__( ( aligned( 32 ) ) );
	for ( int i = 0; Card( i ); i++ ) {
		if ( ReadBlocks( Card( i ), name, block, 1 ) == VMU_BLOCK_SIZE ) {
			memcpy( &header, block, sizeof( header ) );
			if ( !memcmp( header.app_id, "DHEWM3DC", 8 ) ) {
				return Card( i );
			}
		}
	}
	return NULL;
}

// the card that has the file already, else the first one with enough room
const char *Store( const char *name, byte *package, int size ) {
	const int blocks = ( size + VMU_BLOCK_SIZE - 1 ) / VMU_BLOCK_SIZE;
	if ( !Card( 0 ) ) {
		return "NO MEMORY CARD";
	}
	vmu_hdr_t header;
	maple_device_t *dev = Find( name, header );
	for ( int i = 0; !dev && Card( i ); i++ ) {
		if ( vmufs_free_blocks( Card( i ) ) >= blocks ) {
			dev = Card( i );
		}
	}
	const int start = Sys_Milliseconds();
	int status = dev ? vmufs_write( dev, name, package, size, VMUFS_OVERWRITE ) : -7;
	if ( status == -7 ) {
		static char text[40];
		sprintf( text, "CARD FULL  %d BLOCKS NEEDED", blocks );
		return text;
	}
	common->Printf( "[DC] memory card: %s, %d blocks, status %d, %d ms\n", name, blocks, status, Sys_Milliseconds() - start );
	return status < 0 ? "MEMORY CARD ERROR" : NULL;
}

// --------------------------------------------------------- the saved game

class idFile_Vmu : public idFile {
public:
	idFile_Vmu( bool write, const char *text ) {
		writing = write;
		title = text;
		pos = end = 0;
		started = Sys_Milliseconds();
		overflow = false;
		data = (byte *)DC_WorldAlloc( CAPACITY );
	}
	virtual ~idFile_Vmu() {
		if ( writing && !failed ) {
			if ( !data || overflow ) {
				result = data ? "TOO MUCH FOR A MEMORY CARD" : "NOT ENOUGH MEMORY";
				failed = true;
			} else {
				common->Printf( "[DC] saved game: %d bytes, %d ms to compress\n", end, Sys_Milliseconds() - started );
				Header( data, title, end );
				const char *error = Store( SAVE_NAME, data, HEADER + end );
				result = error ? error : "GAME SAVED";
				stored = !error;
			}
		}
		if ( data ) {
			DC_WorldFree( data );
		}
	}
	bool Load() {
		vmu_hdr_t header;
		maple_device_t *dev = data ? Find( SAVE_NAME, header ) : NULL;
		if ( !dev || header.data_len > (unsigned)( CAPACITY - HEADER ) ) {
			return false;
		}
		end = header.data_len;
		return ReadBlocks( dev, SAVE_NAME, data, CAPACITY / VMU_BLOCK_SIZE ) >= HEADER + end;
	}
	virtual const char *GetName() { return SAVE_NAME; }
	virtual const char *GetFullPath() { return SAVE_NAME; }
	virtual int Write( const void *from, int len ) {
		if ( !data || end + len > CAPACITY - HEADER ) {
			overflow = true;
			return len;
		}
		memcpy( data + HEADER + end, from, len );
		end += len;
		return len;
	}
	virtual int Read( void *to, int len ) {
		len = Min( len, end - pos );
		memcpy( to, data + HEADER + pos, len );
		pos += len;
		return len;
	}
	virtual int Length() { return end; }
	virtual int Tell() { return pos; }
	virtual int Seek( long offset, fsOrigin_t origin ) {
		pos = origin == FS_SEEK_SET ? offset : origin == FS_SEEK_CUR ? pos + offset : end + offset;
		return 0;
	}

private:
	byte *	data;
	int		pos, end, started;
	bool	writing, overflow;
	idStr	title;
};

void *Alloc( int bytes ) {
	return DC_WorldAlloc( bytes );
}

void Free( void *mem ) {
	DC_WorldFree( mem );
}

idFile *OpenWrite( const char *name ) {
	stored = failed = false;
	// the map and the time
	idStr title = sessLocal.mapSpawnData.serverInfo.GetString( "si_map" );
	title.StripPath();
	title.Replace( "demo_", "" );
	title.Replace( "_", " " );
	const time_t now = time( NULL );
	const struct tm *t = localtime( &now );
	title = va( "%.18s %02d.%02d. %02d:%02d", title.c_str(), t->tm_mday, t->tm_mon + 1, t->tm_hour, t->tm_min );
	return new idFile_Vmu( true, title );
}

idFile *OpenRead() {
	idFile_Vmu *f = new idFile_Vmu( false, "" );
	if ( !f->Load() ) {
		delete f;
		return NULL;
	}
	return f;
}

bool Stored() {
	return stored;
}

const dcSaveStore_t store = { Alloc, Free, OpenWrite, OpenRead, Stored };

// ----------------------------------------------------------- the settings

const char *const settings[] = { "joy_invertLook", "in_keyboardMouse", "sensitivity", "joy_yawSpeed", "joy_pitchSpeed", "in_rumble" };
const int numSettings = sizeof( settings ) / sizeof( settings[0] );
char saved[256];		// as they are on the card

void Settings( char *to, int size ) {
	to[0] = 0;
	for ( int i = 0; i < numSettings; i++ ) {
		idStr::snPrintf( to + strlen( to ), size - strlen( to ), "%s %s\n", settings[i], cvarSystem->GetCVarString( settings[i] ) );
	}
}

void LoadSettings() {
	static byte package[2 * VMU_BLOCK_SIZE] __attribute__( ( aligned( 32 ) ) );
	vmu_hdr_t header;
	maple_device_t *dev = Find( CONFIG_NAME, header );
	if ( dev && ReadBlocks( dev, CONFIG_NAME, package, 2 ) == sizeof( package ) && header.data_len < sizeof( saved ) ) {
		memcpy( saved, package + HEADER, header.data_len );
		saved[header.data_len] = 0;
		for ( const char *s = saved; *s; ) {
			char name[64], value[64];
			if ( sscanf( s, "%63s %63s", name, value ) == 2 ) {
				for ( int i = 0; i < numSettings; i++ ) {
					if ( !idStr::Cmp( name, settings[i] ) ) {
						cvarSystem->SetCVarString( name, value );
					}
				}
			}
			const char *next = strchr( s, '\n' );
			s = next ? next + 1 : "";
		}
		cvarSystem->SetCVarBool( "m_invertLook", cvarSystem->GetCVarBool( "joy_invertLook" ) );
	} else {
		Settings( saved, sizeof( saved ) );		// nothing to store until something changes
	}
}

}

void DC_StoreSettings() {
	static byte package[2 * VMU_BLOCK_SIZE] __attribute__( ( aligned( 32 ) ) );
	char now[sizeof( saved )];
	Settings( now, sizeof( now ) );
	if ( !idStr::Cmp( now, saved ) ) {
		return;
	}
	strcpy( saved, now );		// without a card this is not tried again and again
	memset( package, 0, sizeof( package ) );
	memcpy( package + HEADER, now, strlen( now ) );
	Header( package, "Settings", strlen( now ) );
	Store( CONFIG_NAME, package, sizeof( package ) );
}

// the command behind saveGame: it may have given up before it opened the file
static void DC_SaveDone_f( const idCmdArgs &args ) {
	if ( !result ) {
		result = "NOT POSSIBLE NOW";
	}
}

void DC_VmuInit() {
	dc_saveStore = &store;
	cmdSystem->AddCommand( "dcSaveDone", DC_SaveDone_f, CMD_FL_SYSTEM, "after saveGame from the menu" );
	LoadSettings();
}

void DC_SaveGame() {
	result = NULL;
	DC_Command( "saveGame vmu\ndcSaveDone\n" );
}

const char *DC_SaveResult() {
	return result;
}

const char *DC_SavedGame() {
	static char title[sizeof( vmu_hdr_t::desc_long ) + 1];
	vmu_hdr_t header;
	if ( !Find( SAVE_NAME, header ) ) {
		return NULL;
	}
	memcpy( title, header.desc_long, sizeof( header.desc_long ) );
	for ( int i = sizeof( header.desc_long ); i > 0 && title[i - 1] == ' '; i-- ) {
		title[i - 1] = 0;
	}
	return title;
}

void DC_LoadGame() {
	DC_Command( "loadGame vmu\n" );
}
