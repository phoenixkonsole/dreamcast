/*
===========================================================================

Wolfenstein: Enemy Territory GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company. 

This file is part of the Wolfenstein: Enemy Territory GPL Source Code (Wolf ET Source Code).  

Wolf ET Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Wolf ET Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Wolf ET Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the Wolf: ET Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Wolf ET Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

/*
 * $Id: botlib_stub.c,v 1.3 2004/01/31 04:03:49 ikkyo Exp $
 *
 * rain - this is a stub botlib so that we can compile without changes to
 * the rest of the engine.  This way, we can drop in the real botlib later
 * if we get access to it.
 *
 * Notes:
 * + The l_* files are pilfered from extractfuncs.  They work, but
 *   I believe they're a bit out-of-date versus the real versions..
 * + I don't yet return real handles for the PC functions--instead, I
 *   pass around the real pointer to the source_t struct.  This is
 *   probably a bad thing, and it should be fixed down the road.
 */

#include "../game/q_shared.h"
#include "../game/botlib.h"
#include "l_script.h"
#include "l_precomp.h"

void botlib_stub( void );
int PC_LoadSourceHandle( const char * );
int PC_FreeSourceHandle( int );
int PC_ReadTokenHandle( int, pc_token_t * );
int PC_SourceFileAndLine( int, char *, int * );
void PC_UnreadLastTokenHandle( int );

botlib_import_t botimport;

botlib_export_t *GetBotLibAPI( int version, botlib_import_t *imports ) {
	static botlib_export_t botlib_export;

	botimport = *imports;

	// Dreamcast port: nothing calls the others without bots
	botlib_export.PC_AddGlobalDefine = PC_AddGlobalDefine;
	botlib_export.PC_RemoveAllGlobalDefines = PC_RemoveAllGlobalDefines;
	botlib_export.PC_LoadSourceHandle = PC_LoadSourceHandle;
	botlib_export.PC_FreeSourceHandle = PC_FreeSourceHandle;
	botlib_export.PC_ReadTokenHandle = PC_ReadTokenHandle;
	botlib_export.PC_SourceFileAndLine = PC_SourceFileAndLine;
	botlib_export.PC_UnreadLastTokenHandle = PC_UnreadLastTokenHandle;


	return &botlib_export;
}

void botlib_stub( void ) {
	botimport.Print( PRT_WARNING, "WARNING: botlib stub!\n" );
}
