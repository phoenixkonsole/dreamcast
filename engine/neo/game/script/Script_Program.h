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

#ifndef __SCRIPT_PROGRAM_H__
#define __SCRIPT_PROGRAM_H__

#include "idlib/containers/StrList.h"
#include "idlib/containers/StaticList.h"
#include "idlib/containers/HashIndex.h"
#include "idlib/math/Vector.h"

#include "GameBase.h"
#ifdef ID_DREAMCAST_PORT
#include "PagedStatements.h"
#endif

class idEventDef;
class idVarDef;
class idTypeDef;
class idEntity;
class idSaveGame;
class idRestoreGame;

#define MAX_STRING_LEN		128
#ifdef ID_DREAMCAST_PORT
// the original value: the demo needs 147,320 bytes (all map scripts are
// part of doom_main.script)
#define MAX_GLOBALS			196608
#else
#define MAX_GLOBALS			296608			// in bytes - DG: increased this for better support of mods that use the vanilla game dll
#endif
#define MAX_STRINGS			1024
#define MAX_FUNCS			3072
#define MAX_STATEMENTS		81920			// statement_t - 18 bytes last I checked

typedef enum {
	ev_error = -1, ev_void, ev_scriptevent, ev_namespace, ev_string, ev_float, ev_vector, ev_entity, ev_field, ev_function, ev_virtualfunction, ev_pointer, ev_object, ev_jumpoffset, ev_argsize, ev_boolean
} etype_t;

class function_t {
#ifdef ID_DREAMCAST_PORT
	friend class idProgram;
#endif
public:
						function_t();

	size_t				Allocated( void ) const;
	void				SetName( const char *name );
	const char			*Name( void ) const;
	void				Clear( void );

private:
	idStr				name;
public:
	const idEventDef	*eventdef;
	idVarDef			*def;
	const idTypeDef		*type;
	int					firstStatement;
	int					numStatements;
	int					parmTotal;
	int					locals;			// total ints of parms + locals
	int					filenum;			// source file defined in
	idList<int>			parmSize;
};

typedef union eval_s {
	const char			*stringPtr;
	float				_float;
	float				vector[ 3 ];
	function_t			*function;
	int					_int;
	int					entity;
} eval_t;

/***********************************************************************

idTypeDef

Contains type information for variables and functions.

***********************************************************************/

class idTypeDef {
#ifdef ID_DREAMCAST_PORT
	friend class idProgram;
#endif
private:
	etype_t						type;
	idStr						name;
	int							size;

	// function types are more complex
	idTypeDef					*auxType;					// return type
	idList<idTypeDef *>			parmTypes;
	idStrList					parmNames;
	idList<const function_t *>	functions;

public:
	idVarDef					*def;						// a def that points to this type

						idTypeDef( const idTypeDef &other );
						idTypeDef( etype_t etype, idVarDef *edef, const char *ename, int esize, idTypeDef *aux );
	void				operator=( const idTypeDef& other );
	size_t				Allocated( void ) const;

	bool				Inherits( const idTypeDef *basetype ) const;
	bool				MatchesType( const idTypeDef &matchtype ) const;
	bool				MatchesVirtualFunction( const idTypeDef &matchfunc ) const;
	void				AddFunctionParm( idTypeDef *parmtype, const char *name );
	void				AddField( idTypeDef *fieldtype, const char *name );

	void				SetName( const char *newname );
	const char			*Name( void ) const;

	etype_t				Type( void ) const;
	int					Size( void ) const;

	idTypeDef			*SuperClass( void ) const;

	idTypeDef			*ReturnType( void ) const;
	void				SetReturnType( idTypeDef *type );

	idTypeDef			*FieldType( void ) const;
	void				SetFieldType( idTypeDef *type );

	idTypeDef			*PointerType( void ) const;
	void				SetPointerType( idTypeDef *type );

	int					NumParameters( void ) const;
	idTypeDef			*GetParmType( int parmNumber ) const;
	const char			*GetParmName( int parmNumber ) const;

	int					NumFunctions( void ) const;
	int					GetFunctionNumber( const function_t *func ) const;
	const function_t	*GetFunction( int funcNumber ) const;
	void				AddFunction( const function_t *func );
};

/***********************************************************************

idScriptObject

In-game representation of objects in scripts.  Use the idScriptVariable template
(below) to access variables.

***********************************************************************/

class idScriptObject {
private:
	idTypeDef					*type;

public:
	byte						*data;

								idScriptObject();
								~idScriptObject();

	void						Save( idSaveGame *savefile ) const;			// archives object for save game file
	void						Restore( idRestoreGame *savefile );			// unarchives object from save game file

	void						Free( void );
	bool						SetType( const char *typeName );
	void						ClearObject( void );
	bool						HasObject( void ) const;
	idTypeDef					*GetTypeDef( void ) const;
	const char					*GetTypeName( void ) const;
	const function_t			*GetConstructor( void ) const;
	const function_t			*GetDestructor( void ) const;
	const function_t			*GetFunction( const char *name ) const;

	byte						*GetVariable( const char *name, etype_t etype ) const;
};

/***********************************************************************

idScriptVariable

Helper template that handles looking up script variables stored in objects.
If the specified variable doesn't exist, or is the wrong data type, idScriptVariable
will cause an error.

***********************************************************************/

template<class type, etype_t etype, class returnType>
class idScriptVariable {
private:
	type				*data;

public:
						idScriptVariable();
	bool				IsLinked( void ) const;
	void				Unlink( void );
	void				LinkTo( idScriptObject &obj, const char *name );
	idScriptVariable	&operator=( const returnType &value );
						operator returnType() const;
};

template<class type, etype_t etype, class returnType>
ID_INLINE idScriptVariable<type, etype, returnType>::idScriptVariable() {
	data = NULL;
}

template<class type, etype_t etype, class returnType>
ID_INLINE bool idScriptVariable<type, etype, returnType>::IsLinked( void ) const {
	return ( data != NULL );
}

template<class type, etype_t etype, class returnType>
ID_INLINE void idScriptVariable<type, etype, returnType>::Unlink( void ) {
	data = NULL;
}

template<class type, etype_t etype, class returnType>
ID_INLINE void idScriptVariable<type, etype, returnType>::LinkTo( idScriptObject &obj, const char *name ) {
	data = ( type * )obj.GetVariable( name, etype );
	if ( !data ) {
		gameError( "Missing '%s' field in script object '%s'", name, obj.GetTypeName() );
	}
}

template<class type, etype_t etype, class returnType>
ID_INLINE idScriptVariable<type, etype, returnType> &idScriptVariable<type, etype, returnType>::operator=( const returnType &value ) {
	// check if we attempt to access the object before it's been linked
	assert( data );

	// make sure we don't crash if we don't have a pointer
	if ( data ) {
		*data = ( type )value;
	}
	return *this;
}

template<class type, etype_t etype, class returnType>
ID_INLINE idScriptVariable<type, etype, returnType>::operator returnType() const {
	// check if we attempt to access the object before it's been linked
	assert( data );

	// make sure we don't crash if we don't have a pointer
	if ( data ) {
		return ( const returnType )*data;
	} else {
		// reasonably safe value
		return ( const returnType )0;
	}
}

/***********************************************************************

Script object variable access template instantiations

These objects will automatically handle looking up of the current value
of a variable in a script object.  They can be stored as part of a class
for up-to-date values of the variable, or can be used in functions to
sample the data for non-dynamic values.

***********************************************************************/

typedef idScriptVariable<int, ev_boolean, int>				idScriptBool;
typedef idScriptVariable<float, ev_float, float>			idScriptFloat;
typedef idScriptVariable<float, ev_float, int>				idScriptInt;
typedef idScriptVariable<idVec3, ev_vector, idVec3>			idScriptVector;
typedef idScriptVariable<idStr, ev_string, const char *>	idScriptString;

/***********************************************************************

idCompileError

Causes the compiler to exit out of compiling the current function and
display an error message with line and file info.

***********************************************************************/

class idCompileError : public idException {
public:
	idCompileError( const char *text ) : idException( text ) {}
};

/***********************************************************************

idVarDef

Define the name, type, and location of variables, functions, and objects
defined in script.

***********************************************************************/

typedef union varEval_s {
	idScriptObject			**objectPtrPtr;
	char					*stringPtr;
	float					*floatPtr;
	idVec3					*vectorPtr;
	function_t				*functionPtr;
	int						*intPtr;
	byte					*bytePtr;
	int						*entityNumberPtr;
	int						virtualFunction;
	int						jumpOffset;
	int						stackOffset;		// offset in stack for local variables
	int						argSize;
	varEval_s				*evalPtr;
	int						ptrOffset;
} varEval_t;

class idVarDefName;

class idVarDef {
	friend class idVarDefName;
#ifdef ID_DREAMCAST_PORT
	friend class idProgram;
#endif

public:
	int						num;			// global index/ID of variable
	varEval_t				value;
	idVarDef *				scope;			// function, namespace, or object the var was defined in
	int						numUsers;		// number of users if this is a constant

	typedef enum {
		uninitialized, initializedVariable, initializedConstant, stackVariable
	} initialized_t;

	initialized_t			initialized;

public:
							idVarDef( idTypeDef *typeptr = NULL );
							~idVarDef();
#ifdef ID_DREAMCAST_PORT
	// ~14,500 defs in the demo: from a pool without per-block heap overhead
	static void *			operator new( size_t size );
	static void				operator delete( void *ptr );
#endif

	const char *			Name( void ) const;
	const char *			GlobalName( void ) const;

	void					SetTypeDef( idTypeDef *_type ) { typeDef = _type; }
	idTypeDef *				TypeDef( void ) const { return typeDef; }
	etype_t					Type( void ) const { return ( typeDef != NULL ) ? typeDef->Type() : ev_void; }

	int						DepthOfScope( const idVarDef *otherScope ) const;

	void					SetFunction( function_t *func );
	void					SetObject( idScriptObject *object );
	void					SetValue( const eval_t &value, bool constant );
	void					SetString( const char *string, bool constant );

	idVarDef *				Next( void ) const { return next; }		// next var def with same name

	void					PrintInfo( idFile *file, int instructionPointer ) const;

private:
	idTypeDef *				typeDef;
	idVarDefName *			name;		// name of this var
	idVarDef *				next;		// next var with the same name
#ifdef ID_DREAMCAST_PORT
public:
	unsigned short			slot;		// index in scriptDefSlots, see scriptDefRef
#endif
};

/***********************************************************************

  idVarDefName

***********************************************************************/

#ifdef ID_DREAMCAST_PORT
#include "idlib/DC_NamePool.h"
extern dcNamePool scriptDefNames;	// cleared with the program's data
extern const dcSwap_t *dc_scriptSwap;
const int DC_SCRIPT_PAGES = 16;		// of 4 KB, in the heap at a time
#endif

class idVarDefName {
public:
							idVarDefName( void ) { defs = NULL; }
#ifdef ID_DREAMCAST_PORT
							idVarDefName( const char *n ) { name.Set( scriptDefNames, n ); defs = NULL; }
#else
							idVarDefName( const char *n ) { name = n; defs = NULL; }
#endif

	const char *			Name( void ) const { return name; }
	idVarDef *				GetDefs( void ) const { return defs; }

	void					AddDef( idVarDef *def );
	void					RemoveDef( idVarDef *def );

private:
#ifdef ID_DREAMCAST_PORT
	dcPooledName			name;
#else
	idStr					name;
#endif
	idVarDef *				defs;
};

/***********************************************************************

  Variable and type defintions

***********************************************************************/

extern	idTypeDef	type_void;
extern	idTypeDef	type_scriptevent;
extern	idTypeDef	type_namespace;
extern	idTypeDef	type_string;
extern	idTypeDef	type_float;
extern	idTypeDef	type_vector;
extern	idTypeDef	type_entity;
extern  idTypeDef	type_field;
extern	idTypeDef	type_function;
extern	idTypeDef	type_virtualfunction;
extern  idTypeDef	type_pointer;
extern	idTypeDef	type_object;
extern	idTypeDef	type_jumpoffset;	// only used for jump opcodes
extern	idTypeDef	type_argsize;		// only used for function call and thread opcodes
extern	idTypeDef	type_boolean;

extern	idVarDef	def_void;
extern	idVarDef	def_scriptevent;
extern	idVarDef	def_namespace;
extern	idVarDef	def_string;
extern	idVarDef	def_float;
extern	idVarDef	def_vector;
extern	idVarDef	def_entity;
extern	idVarDef	def_field;
extern	idVarDef	def_function;
extern	idVarDef	def_virtualfunction;
extern	idVarDef	def_pointer;
extern	idVarDef	def_object;
extern	idVarDef	def_jumpoffset;		// only used for jump opcodes
extern	idVarDef	def_argsize;		// only used for function call and thread opcodes
extern	idVarDef	def_boolean;

#ifdef ID_DREAMCAST_PORT
/*
Dreamcast port: statements refer to their operands by a 16 bit slot instead
of a pointer (12 instead of 20 bytes per statement, ~67,000 statements in the
demo). Slots are stable: varDefs renumbers defs when the compiler frees one,
slots never move. Slot 0 is NULL, the static def_* follow, then every def in
the order it was allocated. scriptDefRef behaves like an idVarDef pointer.
*/
extern idVarDef **scriptDefSlots;

class scriptDefRef {
public:
	operator idVarDef *() const { return scriptDefSlots[ slot ]; }
	idVarDef *operator->() const { return scriptDefSlots[ slot ]; }
	scriptDefRef &operator=( idVarDef *def ) { slot = def ? def->slot : 0; return *this; }
	unsigned short Slot( void ) const { return slot; }
private:
	unsigned short slot;
};
#endif

typedef struct statement_s {
#ifdef ID_DREAMCAST_PORT
	unsigned char	op;
	unsigned char	flags;
#else
	unsigned short	op;
	unsigned short	flags; // DG: added this for ugly hacks
#endif
	enum {
		// op is OP_OBJECTCALL and when the statement was created the function/method
		// implementation hasn't been parsed yet (only the declaration/prototype)
		// see idCompiler::EmitFunctionParms() and idProgram::CalculateChecksum()
		FLAG_OBJECTCALL_IMPL_NOT_PARSED_YET = 1,
	};
	// DG: moved linenumber and file up here to prevent wasting 8 bytes of padding on 64bit
#if defined( ID_DREAMCAST_PORT ) && !defined( DC_HOST_ANALYSIS )
	// Dreamcast: no source positions, they only serve messages (8 instead of
	// 12 bytes per statement, 270 KB for the demo scripts). The host build
	// keeps them: it compiles the scripts. See DC_SET_STATEMENT_LINE.
	static const unsigned short	linenumber = 0;
	static const unsigned short	file = 0;
#define DC_SET_STATEMENT_LINE( st, l, f )	( ( void )( l ), ( void )( f ) )
#else
	unsigned short	linenumber;
	unsigned short	file;
#define DC_SET_STATEMENT_LINE( st, l, f )	( ( st )->linenumber = ( l ), ( st )->file = ( f ) )
#endif
#ifdef ID_DREAMCAST_PORT
	scriptDefRef	a;
	scriptDefRef	b;
	scriptDefRef	c;
#else
	idVarDef		*a;
	idVarDef		*b;
	idVarDef		*c;
#endif
} statement_t;

/***********************************************************************

idProgram

Handles compiling and storage of script data.  Multiple idProgram objects
would represent seperate programs with no knowledge of each other.  Scripts
meant to access shared data and functions should all be compiled by a
single idProgram.

***********************************************************************/

#ifdef ID_DREAMCAST_PORT
/*
Dreamcast port: the initial values of the script globals. Only 14 KB of the
147 KB the demo needs are not zero, so only the runs that are not are kept.
*/
class dcSparseBytes {
public:
						dcSparseBytes( void ) : num( 0 ) {}
	void				Set( const byte *src, int n );
	void				CopyTo( byte *dst ) const;		// Num() bytes
	byte				Get( int i ) const;
	int					Num( void ) const { return num; }
	void				Clear( void ) { spans.Clear(); data.Clear(); num = 0; }
	size_t				Allocated( void ) const { return spans.Allocated() + data.Allocated(); }

private:
	struct span_t {
		int				start;
		int				length;
		int				offset;		// in data
	};
	idList<span_t>		spans;
	idList<byte>		data;
	int					num;
};

/*
Dreamcast port: a list that never moves its elements (function_t pointers
are kept everywhere) with a capacity set at run time: the precompiled
program knows how many functions it has.
*/
template< class type >
class dcFixedList {
public:
						dcFixedList( void ) : list( NULL ), num( 0 ), size( 0 ) {}
						~dcFixedList( void ) { delete[] list; }
	void				Reserve( int capacity ) {
							assert( num == 0 );
							if ( capacity != size ) {
								delete[] list;
								list = capacity ? new type[capacity] : NULL;
								size = capacity;
							}
						}
	int					Num( void ) const { return num; }
	int					Max( void ) const { return size; }
	void				SetNum( int n ) { assert( n >= 0 && n <= size ); num = n; }
	void				Clear( void ) { num = 0; }
	type *				Alloc( void ) { return num < size ? &list[num++] : NULL; }
	size_t				MemoryUsed( void ) const { return num * sizeof( type ); }
	type &				operator[]( int index ) { assert( index >= 0 && index < num ); return list[index]; }
	const type &		operator[]( int index ) const { assert( index >= 0 && index < num ); return list[index]; }

private:
	type *				list;
	int					num;
	int					size;
};

#define DC_SPARE_FUNCS		64		// functions and bytes of globals a precompiled
#define DC_SPARE_GLOBALS	4096	// program leaves for scripts compiled later
#endif

class idProgram {
private:
	idStrList									fileList;
	idStr										filename;
	int											filenum;

	int											numVariables;
#ifdef ID_DREAMCAST_PORT
	// sized for the program: 196 KB static -> 151 KB (demo), defaults 147 -> 26 KB
	byte *										variables;
	int											maxVariables;
	void										SetMaxVariables( int size );
	dcSparseBytes								variableDefaults;
	dcFixedList<function_t>						functions;		// 245 KB static -> 174 KB (demo)
#else
	byte										variables[ MAX_GLOBALS ];
	idStaticList<byte,MAX_GLOBALS>				variableDefaults;
	idStaticList<function_t,MAX_FUNCS>			functions;
#endif
#ifdef ID_DREAMCAST_PORT
	PagedStatements<statement_t, MAX_STATEMENTS> statements;
#else
	idStaticList<statement_t,MAX_STATEMENTS>	statements;
#endif
	idList<idTypeDef *>							types;
	idList<idVarDefName *>						varDefNames;
	idHashIndex									varDefNameHash;
	idList<idVarDef *>							varDefs;
#ifdef ID_DREAMCAST_PORT
	idList<idVarDef *>							defSlots;		// see scriptDefRef
	int											top_slots;
	void										ResetSlots( int keep );
	void										AssignSlot( idVarDef *def );
#endif

	idVarDef									*sysDef;

	int											top_functions;
	int											top_statements;
	int											top_types;
	int											top_defs;
	int											top_files;

	void										CompileStats( void );
	byte										*ReserveMem(int size);
#ifdef ID_DREAMCAST_PORT
	// Script_Precompiled.cpp: the compiled base program as a binary file,
	// written on the PC and loaded on the Dreamcast instead of compiling
	bool										LoadPrecompiled( const char *defaultScript );
#ifdef DC_HOST_ANALYSIS
	bool										WritePrecompiled( const char *defaultScript, const char *path ) const;
#endif
#endif
	idVarDef									*AllocVarDef(idTypeDef *type, const char *name, idVarDef *scope);

public:
	idVarDef									*returnDef;
	idVarDef									*returnStringDef;

												idProgram();
												~idProgram();

	// save games
	void										Save( idSaveGame *savefile ) const;
	bool										Restore( idRestoreGame *savefile );
	int											CalculateChecksum( bool forOldSavegame ) const;		// Used to insure program code has not
																						//    changed between savegames

	void										Startup( const char *defaultScript );
	void										Restart( void );
	bool										CompileText( const char *source, const char *text, bool console );
	const function_t							*CompileFunction( const char *functionName, const char *text );
	void										CompileFile( const char *filename );
	void										BeginCompilation( void );
	void										FinishCompilation( void );
	void										DisassembleStatement( idFile *file, int instructionPointer ) const;
	void										Disassemble( void ) const;
	void										FreeData( void );

	const char									*GetFilename( int num );
	int											GetFilenum( const char *name );
	int											GetLineNumberForStatement( int index );
	const char									*GetFilenameForStatement( int index );

	idTypeDef									*AllocType( idTypeDef &type );
	idTypeDef									*AllocType( etype_t etype, idVarDef *edef, const char *ename, int esize, idTypeDef *aux );
	idTypeDef									*GetType( idTypeDef &type, bool allocate );
	idTypeDef									*FindType( const char *name );

	idVarDef									*AllocDef( idTypeDef *type, const char *name, idVarDef *scope, bool constant );
	idVarDef									*GetDef( const idTypeDef *type, const char *name, const idVarDef *scope ) const;
	void										FreeDef( idVarDef *d, const idVarDef *scope );
	idVarDef									*FindFreeResultDef( idTypeDef *type, const char *name, idVarDef *scope, const idVarDef *a, const idVarDef *b );
	idVarDef									*GetDefList( const char *name ) const;
#ifdef ID_DREAMCAST_PORT
												// $name of every entity of the map gets its fixed number,
												// see Segments_dc.h
	void										DC_SetSegmentEntities( void );
#endif
	void										AddDefToNameList( idVarDef *def, const char *name );

	function_t									*FindFunction( const char *name ) const;						// returns NULL if function not found
	function_t									*FindFunction( const char *name, const idTypeDef *type ) const;	// returns NULL if function not found
	function_t									&AllocFunction( idVarDef *def );
	function_t									*GetFunction( int index );
	int											GetFunctionIndex( const function_t *func );

	void										SetEntity( const char *name, idEntity *ent );

	statement_t									*AllocStatement( void );
	statement_t									&GetStatement( int index );
	int											NumStatements( void ) { return statements.Num(); }
#ifdef ID_DREAMCAST_PORT
	// between frames, when no thread runs
	void										DC_TrimStatements( int keep ) { statements.Trim( keep ); }
	int											DC_ResidentStatements( void ) const { return statements.Resident(); }
#endif

	int											GetReturnedInteger( void );

	void										ReturnFloat( float value );
	void										ReturnInteger( int value );
	void										ReturnVector( idVec3 const &vec );
	void										ReturnString( const char *string );
	void										ReturnEntity( idEntity *ent );

	int											NumFilenames( void ) { return fileList.Num( ); }
};

/*
================
idProgram::GetStatement
================
*/
ID_INLINE statement_t &idProgram::GetStatement( int index ) {
	return statements[ index ];
}

/*
================
idProgram::GetFunction
================
*/
ID_INLINE function_t *idProgram::GetFunction( int index ) {
	return &functions[ index ];
}

/*
================
idProgram::GetFunctionIndex
================
*/
ID_INLINE int idProgram::GetFunctionIndex( const function_t *func ) {
	return func - &functions[0];
}

/*
================
idProgram::GetReturnedInteger
================
*/
ID_INLINE int idProgram::GetReturnedInteger( void ) {
	return *returnDef->value.intPtr;
}

/*
================
idProgram::ReturnFloat
================
*/
ID_INLINE void idProgram::ReturnFloat( float value ) {
	*returnDef->value.floatPtr = value;
}

/*
================
idProgram::ReturnInteger
================
*/
ID_INLINE void idProgram::ReturnInteger( int value ) {
	*returnDef->value.intPtr = value;
}

/*
================
idProgram::ReturnVector
================
*/
ID_INLINE void idProgram::ReturnVector( idVec3 const &vec ) {
	*returnDef->value.vectorPtr = vec;
}

/*
================
idProgram::ReturnString
================
*/
ID_INLINE void idProgram::ReturnString( const char *string ) {
	idStr::Copynz( returnStringDef->value.stringPtr, string, MAX_STRING_LEN );
}

/*
================
idProgram::GetFilename
================
*/
ID_INLINE const char *idProgram::GetFilename( int num ) {
	return fileList[ num ];
}

/*
================
idProgram::GetLineNumberForStatement
================
*/
ID_INLINE int idProgram::GetLineNumberForStatement( int index ) {
	return statements[ index ].linenumber;
}

/*
================
idProgram::GetFilenameForStatement
================
*/
ID_INLINE const char *idProgram::GetFilenameForStatement( int index ) {
	return GetFilename( statements[ index ].file );
}

#endif /* !__SCRIPT_PROGRAM_H__ */
