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
Dreamcast port: precompiled base script program.

Compiling doom_main.script takes about 21 s on the SH-4. The analysis build
(make -C dc analysis) compiles it on the PC and writes the finished program
with WritePrecompiled. The Dreamcast build loads that file in Startup and
rebuilds the same idProgram state, so map scripts still compile on top.

All pointers are written as indices:
  varDef refs   0 = NULL, 1..NUM_STATIC = static def_*, else varDefs index + 1 + NUM_STATIC
  type refs     same scheme with the static type_* and types
  functions     index + 1 (0 = NULL)
  global memory offset into variables[]
The file is checked against the format version, the event definitions of the
game code and length and timestamp of every compiled script file. If anything
differs, the engine compiles the scripts as before.
*/

#include "precompiled_game.h"
#include "sys/platform.h"
#include "idlib/hashing/CRC32.h"
#include "framework/FileSystem.h"

#include "gamesys/Event.h"
#include "Game_local.h"

#include "script/Script_Program.h"

#ifdef ID_DREAMCAST_PORT

#ifdef DC_HOST_ANALYSIS
#include <stdio.h>
#endif

namespace {

const unsigned int	PRECOMPILED_MAGIC	= 0x31435344;	// "DSC1"
const unsigned int	PRECOMPILED_VERSION	= 1;

enum {
	VALUE_ZERO,
	VALUE_INT,		// stack offset, jump offset, virtual function, object field offset
	VALUE_GLOBAL,	// pointer into variables[]
	VALUE_FUNCTION	// function_t pointer
};

idTypeDef *const staticTypes[] = {
	&type_void, &type_scriptevent, &type_namespace, &type_string, &type_float,
	&type_vector, &type_entity, &type_field, &type_function, &type_virtualfunction,
	&type_pointer, &type_object, &type_jumpoffset, &type_argsize, &type_boolean
};

idVarDef *const staticDefs[] = {
	&def_void, &def_scriptevent, &def_namespace, &def_string, &def_float,
	&def_vector, &def_entity, &def_field, &def_function, &def_virtualfunction,
	&def_pointer, &def_object, &def_jumpoffset, &def_argsize, &def_boolean
};

const int NUM_STATIC = sizeof( staticTypes ) / sizeof( staticTypes[ 0 ] );

// identifies the game code the program was compiled against
unsigned int EventSignature( void ) {
	unsigned int sum = 0;
	for ( int i = 0; i < idEventDef::NumEventCommands(); i++ ) {
		const idEventDef *ev = idEventDef::GetEventCommand( i );
		unsigned int crc;
		CRC32_InitChecksum( crc );
		CRC32_UpdateChecksum( crc, ev->GetName(), strlen( ev->GetName() ) + 1 );
		CRC32_UpdateChecksum( crc, ev->GetArgFormat(), strlen( ev->GetArgFormat() ) + 1 );
		char ret = ev->GetReturnType();
		CRC32_UpdateChecksum( crc, &ret, 1 );
		CRC32_FinishChecksum( crc );
		sum += crc;		// event numbering differs between builds, so ignore the order
	}
	return sum ^ ( unsigned int )idEventDef::NumEventCommands();
}

// reads the file in blocks, all values little endian
class BlockReader {
public:
	BlockReader( idFile *f ) : file( f ), pos( 0 ), len( 0 ), failed( false ) {}

	unsigned int U32( void ) {
		byte b[ 4 ];
		Bytes( b, 4 );
		return b[ 0 ] | ( b[ 1 ] << 8 ) | ( b[ 2 ] << 16 ) | ( ( unsigned int )b[ 3 ] << 24 );
	}
	int I32( void ) { return ( int )U32(); }
	unsigned short U16( void ) {
		byte b[ 2 ];
		Bytes( b, 2 );
		return b[ 0 ] | ( b[ 1 ] << 8 );
	}
	void Str( idStr &out ) {
		unsigned int n = U32();
		if ( n > 4096 ) {
			failed = true;
			n = 0;
		}
		char tmp[ 4097 ];
		Bytes( tmp, n );
		tmp[ n ] = 0;
		out = tmp;
	}
	void Bytes( void *dst, int n ) {
		byte *out = ( byte * )dst;
		while ( n > 0 ) {
			if ( pos == len ) {
				len = failed ? 0 : file->Read( buffer, BLOCK );
				pos = 0;
				if ( len <= 0 ) {
					len = 0;
					failed = true;
					memset( out, 0, n );
					return;
				}
			}
			int chunk = Min( n, len - pos );
			memcpy( out, buffer + pos, chunk );
			pos += chunk;
			out += chunk;
			n -= chunk;
		}
	}
	bool Failed( void ) const { return failed; }

private:
	idFile *	file;
	// disc reads are aligned and batched below stdio, see dc/sys/dc_discio.cpp
	static const int BLOCK = 8192;
	byte		buffer[ BLOCK ];
	int			pos;
	int			len;
	bool		failed;
};

}

/*
================
idProgram::LoadPrecompiled
================
*/
bool idProgram::LoadPrecompiled( const char *defaultScript ) {
	idStr path = va( "%s.dcbin", defaultScript );
	idFile *f = fileSystem->OpenFileRead( path );
	if ( !f ) {
		return false;
	}

	BlockReader *in = new BlockReader( f );
	int tStart = Sys_Milliseconds();
	const char *problem = NULL;
	int i, j, n;

	if ( in->U32() != PRECOMPILED_MAGIC || in->U32() != PRECOMPILED_VERSION ) {
		problem = "unknown format";
	} else if ( in->U32() != EventSignature() ) {
		problem = "built for other game code";
	} else if ( in->U32() != MAX_STRING_LEN || in->U32() != MAX_GLOBALS ) {
		problem = "other program limits";
	}

	// the script sources must not have changed
	idStrList files;
	if ( !problem ) {
		n = in->I32();
		for ( i = 0; i < n && !in->Failed(); i++ ) {
			idStr &name = files.Alloc();
			in->Str( name );
			int length = in->I32();
			unsigned int stamp = in->U32();
			ID_TIME_T timestamp = 0;
			if ( fileSystem->ReadFile( name, NULL, &timestamp ) != length || ( unsigned int )timestamp != stamp ) {
				problem = va( "%s changed", name.c_str() );
				break;
			}
		}
	}

	if ( problem || in->Failed() ) {
		gameLocal.Printf( "Precompiled scripts %s not used: %s\n", path.c_str(), problem ? problem : "truncated" );
		delete in;
		fileSystem->CloseFile( f );
		return false;
	}

	FreeData();

	for ( i = 0; i < files.Num(); i++ ) {
		fileList.Append( files[ i ] );
	}
	in->Str( filename );
	filenum = in->I32();

	// global memory
	numVariables = in->I32();
	if ( numVariables < 0 || numVariables > MAX_GLOBALS ) {
		numVariables = 0;
		problem = "global memory";
	} else {
		// sized for this program plus scripts compiled later
		const int n = numVariables;
		numVariables = 0;
		SetMaxVariables( Min( n + DC_SPARE_GLOBALS, MAX_GLOBALS ) );
		numVariables = n;
		dcPrecompiled = true;
		in->Bytes( variables, numVariables );
	}

	// allocate everything first so that references resolve in any order
	const int numTypes = in->I32();
	const int numDefs = in->I32();
	const int numFunctions = in->I32();
	const int numStatements = in->I32();
	if ( !problem && ( numTypes < 0 || numDefs < 0 || numFunctions < 0 || numFunctions > MAX_FUNCS
		|| numStatements < 0 || numStatements > MAX_STATEMENTS || in->Failed() ) ) {
		problem = "counts";
	}
	if ( !problem ) {
		types.SetGranularity( 256 );
		varDefs.SetGranularity( 1024 );
		types.Resize( numTypes );
		for ( i = 0; i < numTypes; i++ ) {
			types.Append( new idTypeDef( ev_void, NULL, "", 0, NULL ) );
		}
		varDefs.Resize( numDefs );
		for ( i = 0; i < numDefs; i++ ) {
			idVarDef *def = new idVarDef( NULL );
			def->num = varDefs.Append( def );
			AssignSlot( def );
		}
		functions.Reserve( Min( numFunctions + DC_SPARE_FUNCS, MAX_FUNCS ) );
		functions.SetNum( numFunctions );
	}

	#define TYPE_REF( r ) ( ( r ) == 0 ? NULL : ( int )( r ) <= NUM_STATIC ? staticTypes[ ( r ) - 1 ] : \
		( int )( r ) - 1 - NUM_STATIC < numTypes ? types[ ( r ) - 1 - NUM_STATIC ] : ( problem = "type", ( idTypeDef * )NULL ) )
	#define DEF_REF( r ) ( ( r ) == 0 ? NULL : ( int )( r ) <= NUM_STATIC ? staticDefs[ ( r ) - 1 ] : \
		( int )( r ) - 1 - NUM_STATIC < numDefs ? varDefs[ ( r ) - 1 - NUM_STATIC ] : ( problem = "def", ( idVarDef * )NULL ) )
	#define FUNC_REF( r ) ( ( r ) == 0 ? NULL : ( int )( r ) <= numFunctions ? &functions[ ( r ) - 1 ] : ( problem = "function", ( function_t * )NULL ) )

	for ( i = 0; i < numTypes && !problem && !in->Failed(); i++ ) {
		idTypeDef *t = types[ i ];
		t->type = ( etype_t )in->I32();
		in->Str( t->name );
		t->size = in->I32();
		unsigned int r = in->U32();
		t->auxType = TYPE_REF( r );
		r = in->U32();
		t->def = DEF_REF( r );
		n = in->I32();
		for ( j = 0; j < n && !problem && !in->Failed(); j++ ) {
			r = in->U32();
			t->parmTypes.Append( TYPE_REF( r ) );
			in->Str( t->parmNames.Alloc() );
		}
		n = in->I32();
		for ( j = 0; j < n && !problem && !in->Failed(); j++ ) {
			r = in->U32();
			t->functions.Append( FUNC_REF( r ) );
		}
	}

	for ( i = 0; i < numDefs && !problem && !in->Failed(); i++ ) {
		idVarDef *def = varDefs[ i ];
		idStr name;
		in->Str( name );
		unsigned int r = in->U32();
		def->typeDef = TYPE_REF( r );
		r = in->U32();
		def->scope = DEF_REF( r );
		def->numUsers = in->I32();
		def->initialized = ( idVarDef::initialized_t )in->I32();
		const int kind = in->I32();
		const int v = in->I32();
		switch ( kind ) {
		case VALUE_ZERO:
			break;
		case VALUE_INT:
			def->value.ptrOffset = v;
			break;
		case VALUE_GLOBAL:
			if ( v < 0 || v > numVariables ) {
				problem = "global offset";
			} else {
				def->value.bytePtr = &variables[ v ];
			}
			break;
		case VALUE_FUNCTION:
			def->value.functionPtr = FUNC_REF( ( unsigned int )v );
			break;
		default:
			problem = "value";
			break;
		}
		AddDefToNameList( def, name );
	}

	for ( i = 0; i < numFunctions && !problem && !in->Failed(); i++ ) {
		function_t &func = functions[ i ];
		func.Clear();
		in->Str( func.name );
		idStr eventName;
		in->Str( eventName );
		if ( eventName.Length() ) {
			func.eventdef = idEventDef::FindEvent( eventName );
			if ( !func.eventdef ) {
				problem = "event";
			}
		}
		unsigned int r = in->U32();
		func.def = DEF_REF( r );
		r = in->U32();
		func.type = TYPE_REF( r );
		func.firstStatement = in->I32();
		func.numStatements = in->I32();
		func.parmTotal = in->I32();
		func.locals = in->I32();
		func.filenum = in->I32();
		n = in->I32();
		if ( n < 0 || n > 256 ) {
			problem = "parameters";
			break;
		}
		func.parmSize.SetNum( n );
		for ( j = 0; j < n; j++ ) {
			func.parmSize[ j ] = in->I32();
		}
	}

	for ( i = 0; i < numStatements && !problem && !in->Failed(); i++ ) {
		statement_t *st = AllocStatement();
		st->op = in->U16();
		st->flags = in->U16();
		{
			unsigned short line = in->U16();
			unsigned short file = in->U16();
			DC_SET_STATEMENT_LINE( st, line, file );
		}
		unsigned int r = in->U32();
		st->a = DEF_REF( r );
		r = in->U32();
		st->b = DEF_REF( r );
		r = in->U32();
		st->c = DEF_REF( r );
	}

	unsigned int r = in->U32();
	returnDef = DEF_REF( r );
	r = in->U32();
	returnStringDef = DEF_REF( r );
	r = in->U32();
	sysDef = DEF_REF( r );
	if ( !problem && in->U32() != PRECOMPILED_MAGIC ) {
		problem = "trailer";
	}

	#undef TYPE_REF
	#undef DEF_REF
	#undef FUNC_REF

	const bool failed = problem || in->Failed();
	delete in;
	fileSystem->CloseFile( f );

	if ( failed ) {
		gameLocal.Warning( "Precompiled scripts %s are broken (%s), compiling", path.c_str(), problem ? problem : "truncated" );
		FreeData();
		return false;
	}

	if ( !statements.SwapOut( dc_scriptSwap ) ) {
		gameLocal.Printf( "[DC] no swap memory for the scripts\n" );
	}

	gameLocal.Printf( "Loaded precompiled scripts %s: %d functions, %d statements (%d in swap memory), %d ms\n",
		path.c_str(), functions.Num(), statements.Num(), statements.Swapped(), Sys_Milliseconds() - tStart );
	return true;
}

#ifdef DC_HOST_ANALYSIS

/*
================
idProgram::WritePrecompiled

Analysis build only. Called after the base program compiled.
================
*/
bool idProgram::WritePrecompiled( const char *defaultScript, const char *path ) const {
	FILE *f = fopen( path, "wb" );
	if ( !f ) {
		gameLocal.Warning( "Can't write %s", path );
		return false;
	}

	struct Writer {
		FILE *f;
		void U32( unsigned int v ) {
			byte b[ 4 ] = { ( byte )v, ( byte )( v >> 8 ), ( byte )( v >> 16 ), ( byte )( v >> 24 ) };
			fwrite( b, 1, 4, f );
		}
		void U16( unsigned int v ) {
			byte b[ 2 ] = { ( byte )v, ( byte )( v >> 8 ) };
			fwrite( b, 1, 2, f );
		}
		void Str( const char *s ) {
			unsigned int n = s ? strlen( s ) : 0;
			assert( n <= 4096 );
			U32( n );
			fwrite( s, 1, n, f );
		}
	} out = { f };

	bool ok = true;
	auto typeRef = [&]( const idTypeDef *t ) -> unsigned int {
		if ( !t ) {
			return 0;
		}
		for ( int k = 0; k < NUM_STATIC; k++ ) {
			if ( t == staticTypes[ k ] ) {
				return k + 1;
			}
		}
		int index = types.FindIndex( const_cast<idTypeDef *>( t ) );
		if ( index < 0 ) {
			gameLocal.Warning( "WritePrecompiled: unknown type %s", t->Name() );
			ok = false;
		}
		return index + 1 + NUM_STATIC;
	};
	auto defRef = [&]( const idVarDef *d ) -> unsigned int {
		if ( !d ) {
			return 0;
		}
		for ( int k = 0; k < NUM_STATIC; k++ ) {
			if ( d == staticDefs[ k ] ) {
				return k + 1;
			}
		}
		if ( d->num < 0 || d->num >= varDefs.Num() || varDefs[ d->num ] != d ) {
			gameLocal.Warning( "WritePrecompiled: unknown def" );
			ok = false;
		}
		return d->num + 1 + NUM_STATIC;
	};
	auto funcRef = [&]( const function_t *fn ) -> unsigned int {
		if ( !fn ) {
			return 0;
		}
		const int index = fn - &functions[ 0 ];
		if ( index < 0 || index >= functions.Num() ) {
			gameLocal.Warning( "WritePrecompiled: unknown function" );
			ok = false;
		}
		return index + 1;
	};

	// the static types and defs are not written, so they must be untouched
	for ( int k = 0; k < NUM_STATIC; k++ ) {
		if ( staticTypes[ k ]->parmTypes.Num() || staticTypes[ k ]->functions.Num() || staticDefs[ k ]->name ) {
			gameLocal.Warning( "WritePrecompiled: static type %s was changed", staticTypes[ k ]->Name() );
			ok = false;
		}
	}

	int i, j;
	out.U32( PRECOMPILED_MAGIC );
	out.U32( PRECOMPILED_VERSION );
	out.U32( EventSignature() );
	out.U32( MAX_STRING_LEN );
	out.U32( MAX_GLOBALS );

	out.U32( fileList.Num() );
	for ( i = 0; i < fileList.Num(); i++ ) {
		ID_TIME_T timestamp = 0;
		const int length = fileSystem->ReadFile( fileList[ i ], NULL, &timestamp );
		out.Str( fileList[ i ] );
		out.U32( length );
		out.U32( ( unsigned int )timestamp );
	}
	out.Str( defaultScript );	// filename holds an OS path of this PC
	out.U32( filenum );

	out.U32( numVariables );
	fwrite( variables, 1, numVariables, f );

	out.U32( types.Num() );
	out.U32( varDefs.Num() );
	out.U32( functions.Num() );
	out.U32( statements.Num() );

	for ( i = 0; i < types.Num(); i++ ) {
		const idTypeDef *t = types[ i ];
		out.U32( t->type );
		out.Str( t->name );
		out.U32( t->size );
		out.U32( typeRef( t->auxType ) );
		out.U32( defRef( t->def ) );
		out.U32( t->parmTypes.Num() );
		for ( j = 0; j < t->parmTypes.Num(); j++ ) {
			out.U32( typeRef( t->parmTypes[ j ] ) );
			out.Str( t->parmNames[ j ] );
		}
		out.U32( t->functions.Num() );
		for ( j = 0; j < t->functions.Num(); j++ ) {
			out.U32( funcRef( t->functions[ j ] ) );
		}
	}

	const byte *globalStart = variables;
	const byte *globalEnd = variables + maxVariables;
	for ( i = 0; i < varDefs.Num(); i++ ) {
		const idVarDef *def = varDefs[ i ];
		out.Str( def->Name() );
		out.U32( typeRef( def->typeDef ) );
		out.U32( defRef( def->scope ) );
		out.U32( def->numUsers );
		out.U32( def->initialized );

		int kind = VALUE_INT;
		int v = def->value.ptrOffset;
		if ( def->value.ptrOffset == 0 ) {
			kind = VALUE_ZERO;
		} else if ( def->initialized == idVarDef::stackVariable ) {
			kind = VALUE_INT;
		} else if ( def->Type() == ev_function ) {
			kind = VALUE_FUNCTION;
			v = funcRef( def->value.functionPtr );
		} else if ( def->value.bytePtr >= globalStart && def->value.bytePtr <= globalEnd ) {
			kind = VALUE_GLOBAL;
			v = def->value.bytePtr - globalStart;
		} else if ( ( unsigned int )def->value.ptrOffset > 0x01000000u && ( unsigned int )def->value.ptrOffset < 0xff000000u ) {
			// looks like a pointer to something that is not written
			gameLocal.Warning( "WritePrecompiled: %s holds an unknown pointer", def->GlobalName() );
			ok = false;
		}
		out.U32( kind );
		out.U32( v );
	}

	for ( i = 0; i < functions.Num(); i++ ) {
		const function_t &func = functions[ i ];
		out.Str( func.name );
		out.Str( func.eventdef ? func.eventdef->GetName() : "" );
		out.U32( defRef( func.def ) );
		out.U32( typeRef( func.type ) );
		out.U32( func.firstStatement );
		out.U32( func.numStatements );
		out.U32( func.parmTotal );
		out.U32( func.locals );
		out.U32( func.filenum );
		out.U32( func.parmSize.Num() );
		for ( j = 0; j < func.parmSize.Num(); j++ ) {
			out.U32( func.parmSize[ j ] );
		}
	}

	for ( i = 0; i < statements.Num(); i++ ) {
		const statement_t &st = statements[ i ];
		out.U16( st.op );
		out.U16( st.flags );
		out.U16( st.linenumber );
		out.U16( st.file );
		out.U32( defRef( st.a ) );
		out.U32( defRef( st.b ) );
		out.U32( defRef( st.c ) );
	}

	out.U32( defRef( returnDef ) );
	out.U32( defRef( returnStringDef ) );
	out.U32( defRef( sysDef ) );
	out.U32( PRECOMPILED_MAGIC );

	const bool written = ( fclose( f ) == 0 );
	if ( !ok || !written ) {
		remove( path );
		gameLocal.Warning( "WritePrecompiled: %s not written", path );
		return false;
	}
	gameLocal.Printf( "Wrote precompiled scripts for %s to %s\n", defaultScript, path );
	return true;
}

#endif // DC_HOST_ANALYSIS

#endif // ID_DREAMCAST_PORT
