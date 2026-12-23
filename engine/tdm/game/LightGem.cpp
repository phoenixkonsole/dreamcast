/*****************************************************************************
                    The Dark Mod GPL Source Code

 This file is part of the The Dark Mod Source Code, originally based
 on the Doom 3 GPL Source Code as published in 2011.

 The Dark Mod Source Code is free software: you can redistribute it
 and/or modify it under the terms of the GNU General Public License as
 published by the Free Software Foundation, either version 3 of the License,
 or (at your option) any later version. For details, see LICENSE.TXT.

 Project: The Dark Mod (http://www.thedarkmod.com/)

 $Revision$ (Revision of last commit)
 $Date$ (Date of last commit)
 $Author$ (Author of last commit)

******************************************************************************/

#include "precompiled_game.h"
#pragma hdrstop

static bool versioned = RegisterVersionedFile("$Id$");

#include "LightGem.h"
#include "darkModLAS.h"
#include "Player.h"

//------------------------
// Construction/Destruction
//----------------------------------------------------
LightGem::LightGem() : m_LastTime( -1 ), m_LastValue( 0.0f )
{
}

LightGem::~LightGem()
{
}

//----------------------------------------------------
// Initialization
//----------------------------------------------------
void LightGem::Initialize()
{
}

void LightGem::Deinitialize()
{
}

void LightGem::Clear()
{
	m_LastTime = -1;
	m_LastValue = 0.0f;
}

// The original adds a small model at the place of the player.
void LightGem::SpawnLightGemEntity( idMapFile *	a_mapFile )
{
}

void LightGem::InitializeLightGemEntity( void )
{
}

//----------------------------------------------------
// State Persistence
//----------------------------------------------------

void LightGem::Save( idSaveGame & a_saveGame )
{
	a_saveGame.WriteFloat( m_LastValue );
}

void LightGem::Restore( idRestoreGame & a_savedGame )
{
	a_savedGame.ReadFloat( m_LastValue );
	m_LastTime = -1;
}

//----------------------------------------------------
// Calculation
//----------------------------------------------------

// Dreamcast port: the original renders a small model from above and below into
// a picture and reads its brightness back. Here the light system that tells the
// guards how bright a body or an open door is does it for the player as well:
// ambient light plus every light in sight, with its falloff and with shadows.
float LightGem::Calculate( idPlayer *player )
{
	// If player is hidden (i.e the whole player entity is actually hidden)
	if ( player->GetModelDefHandle() == -1 ) {
		return 0.0f;
	}
	if ( m_LastTime >= 0 && gameLocal.time >= m_LastTime && gameLocal.time - m_LastTime < DARKMOD_LG_INTERVAL ) {
		return m_LastValue;
	}
	m_LastTime = gameLocal.time;

	const idVec3 eye = player->GetEyePosition();
	const idVec3 &origin = player->GetPhysics()->GetOrigin();
	// leaning moves the head out of the shadow, the body follows it a little
	idVec3 low( origin.x + ( eye.x - origin.x ) * 0.3f, origin.y + ( eye.y - origin.y ) * 0.3f, origin.z + 8.0f );
	idVec3 high( low.x, low.y, eye.z );

	m_LastValue = idMath::ClampFloat( 0.0f, 1.0f, LAS.queryLightingAlongLine( low, high, player, true ) );
	return m_LastValue;
}
