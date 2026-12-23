/*
Dreamcast port: strings that live as long as the engine, back to back in
16 KB chunks instead of one heap block each (an idStr takes 32 bytes plus a
heap block for anything longer than 19 characters).
*/
#ifndef __DC_NAMEPOOL_H__
#define __DC_NAMEPOOL_H__

#include "idlib/Str.h"
#include "idlib/containers/List.h"

#ifdef ID_DREAMCAST_PORT

class dcNamePool {
public:
					dcNamePool( void ) : used( CHUNK ) {}
					~dcNamePool( void ) { chunks.DeleteContents( true ); }

	// returns a copy that stays valid until the pool is destroyed
	const char *	Add( const char *name ) {
		const int len = idStr::Length( name ) + 1;
		if ( len > CHUNK ) {
			return "";
		}
		if ( used + len > CHUNK ) {
			chunks.Append( new chunk_t );
			used = 0;
		}
		char *out = chunks[ chunks.Num() - 1 ]->text + used;
		memcpy( out, name, len );
		used += len;
		return out;
	}
	int				Allocated( void ) const { return chunks.Num() * CHUNK; }
	void			Clear( void ) { chunks.DeleteContents( true ); used = CHUNK; }

private:
	static const int CHUNK = 16384;
	struct chunk_t { char text[ CHUNK ]; };
	idList<chunk_t *>	chunks;
	int					used;
};

// a name in a pool, with the idStr calls the engine uses on names
class dcPooledName {
public:
	const char *	c_str( void ) const { return s; }
	int				Length( void ) const { return idStr::Length( s ); }
	int				Icmp( const char *text ) const { return idStr::Icmp( s, text ); }
	int				Cmp( const char *text ) const { return idStr::Cmp( s, text ); }
	int				Cmpn( const char *text, int n ) const { return idStr::Cmpn( s, text, n ); }
	int				Allocated( void ) const { return 0; }
					operator const char *( void ) const { return s; }
	void			Set( dcNamePool &pool, const char *text ) { s = pool.Add( text ); }

	const char *	s;
};

#endif
#endif
