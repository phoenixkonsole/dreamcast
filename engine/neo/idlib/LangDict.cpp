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
#include "idlib/Lexer.h"
#include "framework/FileSystem.h"

#include "idlib/LangDict.h"

/*
============
idLangDict::idLangDict
============
*/
#ifndef ID_DREAMCAST_PORT
idLangDict::idLangDict( void ) {
	args.SetGranularity( 256 );
	hash.SetGranularity( 256 );
	hash.Clear( 4096, 8192 );
	baseID = 0;
}
#else
idLangDict::idLangDict( void ) {
	strings.SetGranularity( 256 );
	baseID = 0;
}
#endif

/*
============
idLangDict::~idLangDict
============
*/
idLangDict::~idLangDict( void ) {
	Clear();
}

/*
============
idLangDict::Clear
============
*/
#ifndef ID_DREAMCAST_PORT
void idLangDict::Clear( void ) {
	args.Clear();
	hash.Clear();
#ifdef ID_DREAMCAST_PORT
	names.Clear();
#endif
}
#else
void idLangDict::Clear( void ) {
	strings.Clear();
	names.Clear();
}
#endif

#ifdef DC_TDM
// characters that Load exchanges, for languages whose letters are elsewhere in the fonts
static unsigned int	dcRemapCount;
static const char *	dcRemap;
#endif

/*
============
idLangDict::Load
============
*/
bool idLangDict::Load( const char *fileName, bool clear /* _D3XP */ ) {

	if ( clear ) {
		Clear();
	}

	const char *buffer = NULL;
	idLexer src( LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT );

	int len = idLib::fileSystem->ReadFile( fileName, (void**)&buffer );
	if ( len <= 0 ) {
		// let whoever called us deal with the failure (so sys_lang can be reset)
		return false;
	}
	src.LoadMemory( buffer, strlen( buffer ), fileName );
	if ( !src.IsLoaded() ) {
		return false;
	}

	idToken tok, tok2;
	src.ExpectTokenString( "{" );
	while ( src.ReadToken( &tok ) ) {
		if ( tok == "}" ) {
			break;
		}
		if ( src.ReadToken( &tok2 ) ) {
			if ( tok2 == "}" ) {
				break;
			}
#ifdef ID_DREAMCAST_PORT
			if ( tok.Cmpn( "#font_", 6 ) != 0 ) {
#ifdef DC_TDM
				if ( dcRemapCount > 0 ) {
					tok2.Remap( dcRemapCount, dcRemap );
				}
#endif
				Insert( tok, tok2 );
			}
#else
			idLangKeyValue kv;
			kv.key = tok;
			kv.value = tok2;
			// DG: D3LE has #font_ entries in english.lang, maybe from D3BFG? not supported here, just skip them
			if(kv.key.Cmpn("#font_", 6) != 0) {
				assert( kv.key.Cmpn( STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 );
				hash.Add( GetHashKey( kv.key ), args.Append( kv ) );
			}
#endif
		}
	}
	idLib::common->Printf( "%i strings read from %s\n", GetNumKeyVals(), fileName );
	idLib::fileSystem->FreeFile( (void*)buffer );

	return true;
}

/*
============
idLangDict::Save
============
*/
void idLangDict::Save( const char *fileName ) {
	idFile *outFile = idLib::fileSystem->OpenFileWrite( fileName );
	outFile->WriteFloatString( "// string table\n// english\n//\n\n{\n" );
	for ( int j = 0; j < GetNumKeyVals(); j++ ) {
		const idLangKeyValue &kv = *GetKeyVal( j );
		outFile->WriteFloatString( "\t\"%s\"\t\"", kv.key.c_str() );
		int l = kv.value.Length();
		char slash = '\\';
		char tab = 't';
		char nl = 'n';
		for ( int k = 0; k < l; k++ ) {
			char ch = kv.value[k];
			if ( ch == '\t' ) {
				outFile->Write( &slash, 1 );
				outFile->Write( &tab, 1 );
			} else if ( ch == '\n' || ch == '\r' ) {
				outFile->Write( &slash, 1 );
				outFile->Write( &nl, 1 );
			} else {
				outFile->Write( &ch, 1 );
			}
		}
		outFile->WriteFloatString( "\"\n" );
	}
	outFile->WriteFloatString( "\n}\n" );
	idLib::fileSystem->CloseFile( outFile );
}

/*
============
idLangDict::GetString
============
*/
#ifndef ID_DREAMCAST_PORT
const char *idLangDict::GetString( const char *str ) const {

	if ( str == NULL || str[0] == '\0' ) {
		return "";
	}

	if ( idStr::Cmpn( str, STRTABLE_ID, STRTABLE_ID_LENGTH ) != 0 ) {
		return str;
	}

	int hashKey = GetHashKey( str );
	for ( int i = hash.First( hashKey ); i != -1; i = hash.Next( i ) ) {
		if ( args[i].key.Cmp( str ) == 0 ) {
			return args[i].value;
		}
	}

	idLib::common->Warning( "Unknown string id %s", str );
	return str;
}
#else
const char *idLangDict::GetString( const char *str ) const {
	unsigned int key;
	bool found;

	if ( str == NULL || str[0] == '\0' ) {
		return "";
	}
	if ( idStr::Cmpn( str, STRTABLE_ID, STRTABLE_ID_LENGTH ) != 0 ) {
		return str;
	}
	if ( PackKey( str, key ) ) {
		int i = FindKey( key, found );
		if ( found ) {
			return strings[i].value;
		}
	}
	idLib::common->Warning( "Unknown string id %s", str );
	return str;
}

#ifdef DC_TDM
const char *idLangDict::GetString( const char *str, bool warn ) const {
	unsigned int key;
	bool found = false;

	if ( !warn && str != NULL && idStr::Cmpn( str, STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 ) {
		if ( PackKey( str, key ) ) {
			FindKey( key, found );
		}
		if ( !found ) {
			return str;
		}
	}
	return GetString( str );
}

bool idLangDict::Load( const char *fileName, bool clear, unsigned int remapCount, const char *remap ) {
	dcRemapCount = remapCount;
	dcRemap = remap;
	const bool loaded = Load( fileName, clear );
	dcRemapCount = 0;
	return loaded;
}

void idLangDict::Print( void ) const {
	idLib::common->Printf( "%d strings\n", strings.Num() );
}
#endif

/*
============
idLangDict::PackKey
============
*/
bool idLangDict::PackKey( const char *str, unsigned int &key ) {
	unsigned int value = 0;
	int digits = 0;
	for ( const char *s = str + STRTABLE_ID_LENGTH; *s; s++, digits++ ) {
		if ( *s < '0' || *s > '9' || digits >= 8 ) {
			return false;
		}
		value = value * 10 + *s - '0';
	}
	key = ( digits << 27 ) | value;		// 99,999,999 needs 27 bits
	return digits > 0;
}

// the position of the key, or where to insert it
int idLangDict::FindKey( unsigned int key, bool &found ) const {
	int lo = 0, hi = strings.Num();
	while ( lo < hi ) {
		int mid = ( lo + hi ) >> 1;
		if ( strings[mid].key < key ) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	found = lo < strings.Num() && strings[lo].key == key;
	return lo;
}

void idLangDict::Insert( const char *keyText, const char *value ) {
	dcString_t s;
	bool found;
	if ( idStr::Cmpn( keyText, STRTABLE_ID, STRTABLE_ID_LENGTH ) != 0 || !PackKey( keyText, s.key ) ) {
		idLib::common->Warning( "string id %s is not a number, ignored", keyText );
		return;
	}
	int i = FindKey( s.key, found );
	s.value = names.Add( value );
	if ( found ) {
		strings[i] = s;		// a file loaded later (english001.lang) replaces strings
	} else {
		strings.Insert( s, i );
	}
}
#endif

/*
============
idLangDict::AddString
============
*/
#ifndef ID_DREAMCAST_PORT
const char *idLangDict::AddString( const char *str ) {

	if ( ExcludeString( str ) ) {
		return str;
	}

	int c = args.Num();
	for ( int j = 0; j < c; j++ ) {
		if ( idStr::Cmp( args[j].value, str ) == 0 ){
			return args[j].key;
		}
	}

	int id = GetNextId();
	idLangKeyValue kv;
	// _D3XP
#ifdef ID_DREAMCAST_PORT
	kv.key.Set( names, va( "#str_%08i", id ) );
	kv.value.Set( names, str );
#else
	kv.key = va( "#str_%08i", id );
	// kv.key = va( "#str_%05i", id );
	kv.value = str;
#endif
	c = args.Append( kv );
	assert( kv.key.Cmpn( STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 );
	hash.Add( GetHashKey( kv.key ), c );
	return args[c].key;
}
#else
const char *idLangDict::AddString( const char *str ) {
	// only for the localization tools of the PC
	if ( ExcludeString( str ) ) {
		return str;
	}
	for ( int j = 0; j < strings.Num(); j++ ) {
		if ( idStr::Cmp( strings[j].value, str ) == 0 ) {
			return GetKeyVal( j )->key.c_str();
		}
	}
	static char key[32];
	idStr::snPrintf( key, sizeof( key ), "#str_%08i", GetNextId() );
	Insert( key, str );
	return key;
}
#endif

/*
============
idLangDict::GetNumKeyVals
============
*/
#ifndef ID_DREAMCAST_PORT
int idLangDict::GetNumKeyVals( void ) const {
	return args.Num();
}
#else
int idLangDict::GetNumKeyVals( void ) const {
	return strings.Num();
}
#endif

/*
============
idLangDict::GetKeyVal
============
*/
#ifndef ID_DREAMCAST_PORT
const idLangKeyValue * idLangDict::GetKeyVal( int i ) const {
	return &args[i];
}
#else
const idLangKeyValue * idLangDict::GetKeyVal( int i ) const {
	// built for the caller, valid until the next call
	static char key[32];
	static idLangKeyValue kv;
	idStr::snPrintf( key, sizeof( key ), "#str_%0*u", ( int )( strings[i].key >> 27 ), strings[i].key & ( ( 1u << 27 ) - 1 ) );
	kv.key.s = key;
	kv.value.s = strings[i].value;
	return &kv;
}
#endif

/*
============
idLangDict::AddKeyVal
============
*/
#ifndef ID_DREAMCAST_PORT
void idLangDict::AddKeyVal( const char *key, const char *val ) {
	idLangKeyValue kv;
#ifdef ID_DREAMCAST_PORT
	kv.key.Set( names, key );
	kv.value.Set( names, val );
#else
	kv.key = key;
	kv.value = val;
#endif
	assert( kv.key.Cmpn( STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 );
	hash.Add( GetHashKey( kv.key ), args.Append( kv ) );
}
#else
void idLangDict::AddKeyVal( const char *key, const char *val ) {
	Insert( key, val );
}
#endif

/*
============
idLangDict::ExcludeString
============
*/
bool idLangDict::ExcludeString( const char *str ) const {
	if ( str == NULL ) {
		return true;
	}

	int c = strlen( str );
	if ( c <= 1 ) {
		return true;
	}

	if ( idStr::Cmpn( str, STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 ) {
		return true;
	}

	if ( idStr::Icmpn( str, "gui::", strlen( "gui::" ) ) == 0 ) {
		return true;
	}

	if ( str[0] == '$' ) {
		return true;
	}

	int i;
	for ( i = 0; i < c; i++ ) {
		if ( isalpha( str[i] ) ) {
			break;
		}
	}
	if ( i == c ) {
		return true;
	}

	return false;
}

/*
============
idLangDict::GetNextId
============
*/
#ifndef ID_DREAMCAST_PORT
int idLangDict::GetNextId( void ) const {
	int c = args.Num();

	//Let and external user supply the base id for this dictionary
	int id = baseID;

	if ( c == 0 ) {
		return id;
	}

	idStr work;
	for ( int j = 0; j < c; j++ ) {
		work = args[j].key;
		work.StripLeading( STRTABLE_ID );
		int test = atoi( work );
		if ( test > id ) {
			id = test;
		}
	}
	return id + 1;
}
#else
int idLangDict::GetNextId( void ) const {
	int id = baseID;
	for ( int j = 0; j < strings.Num(); j++ ) {
		id = Max( id, ( int )( strings[j].key & ( ( 1u << 27 ) - 1 ) ) );
	}
	return strings.Num() ? id + 1 : id;
}
#endif

/*
============
idLangDict::GetHashKey
============
*/
#ifndef ID_DREAMCAST_PORT
int idLangDict::GetHashKey( const char *str ) const {
	int hashKey = 0;
	// DG: Replace assertion for invalid entries with a warning that's shown only once
	//     (for D3LE mod that seems to have lots of entries like #str_adil_exis_pda_01_audio_info)
	const char* strbk = str;
	static bool warnedAboutInvalidKey = false;
	for ( str += STRTABLE_ID_LENGTH; str[0] != '\0'; str++ ) {
		// assert( str[0] >= '0' && str[0] <= '9' );
		if(!warnedAboutInvalidKey && (str[0] < '0' || str[0] > '9')) {
			// The "hash" code here very obviously expects numbers, but apparently it still somehow works,
			// so just warn about it and otherwise accept those entries, seems to work for D3LE?
			idLib::common->Warning( "We have at least one invalid key in a language dict: %s\n"
			                        " (might still work, but Doom3 really wants #str_01234, i.e. only a number after '#str_')\n", strbk );
			warnedAboutInvalidKey = true;
		}
		// DG end
		hashKey = hashKey * 10 + str[0] - '0';
	}
	return hashKey;
}
#endif
