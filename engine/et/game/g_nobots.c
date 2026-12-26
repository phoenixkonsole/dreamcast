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

// g_nobots.c
// Dreamcast port: the maps of the game have no navigation data, so there are no bots and botai/ is
// left out. What the game asks it for, and the few functions of it that have nothing to do with bots.

#include "../game/g_local.h"
#include "../botai/botai.h"

int BotAISetupClient( int client, struct bot_settings_s *settings ) { return 0; }
int BotAIShutdownClient( int client ) { return 0; }
void BotCalculateMg42Spots( void ) { }
gentity_t *BotFindEntityForName( char *name ) { return NULL; }
int BotGetTargetDynamite( int *list, int listSize, gentity_t* target ) { return 0; }
void BotMoveToIntermission( int client ) { }
void BotPickupWeapon( int client, int weaponnum, qboolean alreadyHave ) { }
void BotRecordPain( int client, int enemy, int mod ) { }
void BotRecordTeamChange( int client ) { }
void BotRecordTeamDeath( int client ) { }
void BotRecordVoiceChat( int client, int destclient, const char *id, int mode, qboolean noResponse ) { }
void BotSetBlockEnt( int client, int blocker ) { }
void BotSetPOW( int entityNum, qboolean isPOW ) { }
qboolean BotSinglePlayer() { return 0; }
void BotSpeedBonus( int clientNum ) { }
void Bot_ScriptEvent( int entityNum, char *eventStr, char *params ) { }
void Bot_TeamScriptEvent( int team, char *eventStr, char *params ) { }
void G_SetAASBlockingEntity( gentity_t *ent, int blocking ) { }

void BotSetIdealViewAngles( int clientNum, vec3_t angle ) { }
void BotInitMovementAutonomyPos( gentity_t *bot ) { }
qboolean Bot_ScriptInitBot( int entnum ) { return qfalse; }
void BotRecordDeath( int client, int enemy ) { }
void BotRecordKill( int client, int enemy ) { }

char *ClientName( int client, char *name, int size ) {
	char buf[MAX_INFO_STRING];

	if ( client < 0 || client >= MAX_CLIENTS ) {
		G_Printf( S_COLOR_RED "ClientName: client out of range\n" );
		return "[client out of range]";
	}
	trap_GetConfigstring( CS_PLAYERS + client, buf, sizeof( buf ) );
	strncpy( name, Info_ValueForKey( buf, "n" ), size - 1 );
	name[size - 1] = '\0';
	Q_CleanStr( name );
	return name;
}

char *stristr( char *str, char *charset ) {
	int i;

	while ( *str ) {
		for ( i = 0; charset[i] && str[i]; i++ ) {
			if ( toupper( charset[i] ) != toupper( str[i] ) ) {
				break;
			}
		}
		if ( !charset[i] ) {
			return str;
		}
		str++;
	}
	return NULL;
}

float AngleDifference( float ang1, float ang2 ) {
	float diff;

	diff = ang1 - ang2;
	if ( ang1 > ang2 ) {
		if ( diff > 180.0 ) {
			diff -= 360.0;
		}
	} else {
		if ( diff < -180.0 ) {
			diff += 360.0;
		}
	}
	return diff;
}

int FindClientByName( char *name ) {
	int i, j;
	char buf[MAX_INFO_STRING];

	for ( j = 0; j < level.numConnectedClients; j++ ) {
		i = level.sortedClients[j];
		ClientName( i, buf, sizeof( buf ) );
		if ( !Q_stricmp( buf, name ) ) {
			return i;
		}
	}

	for ( j = 0; j < level.numConnectedClients; j++ ) {
		i = level.sortedClients[j];
		ClientName( i, buf, sizeof( buf ) );
		if ( stristr( buf, name ) ) {
			return i;
		}
	}

	return -1;
}

int ClientFromName( char *name ) {
	int i;
	char buf[MAX_INFO_STRING];
	static int maxclients;

	if ( !maxclients ) {
		maxclients = trap_Cvar_VariableIntegerValue( "sv_maxclients" );
	}
	for ( i = 0; i < maxclients && i < MAX_CLIENTS; i++ ) {
		if ( !g_entities[i].inuse ) {
			continue;
		}
		trap_GetConfigstring( CS_PLAYERS + i, buf, sizeof( buf ) );
		Q_CleanStr( buf );
		if ( !Q_stricmp( Info_ValueForKey( buf, "n" ), name ) ) {
			return i;
		}
	}
	return -1;
}

qboolean G_ConstructionBegun( gentity_t* ent ) {
	if ( G_ConstructionIsPartlyBuilt( ent ) ) {
		return qtrue;
	}

	if ( ent->s.angles2[0] ) {
		return qtrue;
	}

	return qfalse;
}

qboolean G_ConstructionIsFullyBuilt( gentity_t* ent ) {
	if ( ent->s.angles2[1] != 1 ) {
		return qfalse;
	}
	return qtrue;
}

qboolean G_ConstructionIsPartlyBuilt( gentity_t* ent ) {
	if ( G_ConstructionIsFullyBuilt( ent ) ) {
		return qtrue;
	}

	if ( ent->count2 ) {
		if ( !ent->grenadeFired ) {
			return qfalse;
		} else {
			return qtrue;
		}
	}

	return qfalse;
}

gentity_t* G_ConstructionForTeam( gentity_t* toi, team_t team ) {
	gentity_t* targ = toi->target_ent;
	if ( !targ || targ->s.eType != ET_CONSTRUCTIBLE ) {
		return NULL;
	}

	if ( targ->spawnflags & 4 ) {
		if ( team == TEAM_ALLIES ) {
			return targ->chain;
		}
	} else if ( targ->spawnflags & 8 ) {
		if ( team == TEAM_AXIS ) {
			return targ->chain;
		}
	}

	return targ;
}

gentity_t* G_IsConstructible( team_t team, gentity_t* toi ) {
	gentity_t* ent;

	if ( !toi || toi->s.eType != ET_OID_TRIGGER ) {
		return NULL;
	}

	if ( !( ent = G_ConstructionForTeam( toi, team ) ) ) {
		return NULL;
	}

	if ( G_ConstructionIsFullyBuilt( ent ) ) {
		return NULL;
	}

	if ( ent->chain && G_ConstructionBegun( ent->chain ) ) {
		return NULL;
	}

	return ent;
}
