/* Sound: for now only the interface. GPL-2.0-or-later. */
#include "client/client.h"
#include "client/snd_local.h"
#include "jk_local.h"
int s_entityWavVol[MAX_GENTITIES];
qboolean s_soundMuted, s_soundStarted, gbInsideLoadSound;
cvar_t *s_initsound;
void S_Init( void ) { s_initsound = Cvar_Get( "s_initsound", "1", 0 ); }
void S_Shutdown( void ) { }
void S_AddAmbientLoopingSound( const vec3_t origin, unsigned char volume, sfxHandle_t h ) { }
void S_StartAmbientSound( const vec3_t origin, int ent, unsigned char volume, sfxHandle_t h ) { }
void S_StartSound( const vec3_t origin, int ent, soundChannel_t chan, sfxHandle_t h ) { }
void S_StartLocalSound( sfxHandle_t h, int chan ) { }
void S_StartLocalLoopingSound( sfxHandle_t h ) { }
void S_RestartMusic( void ) { }
void S_StartBackgroundTrack( const char *intro, const char *loop, qboolean cgameStart ) { }
void S_StopBackgroundTrack( void ) { }
float S_GetSampleLengthInMilliSeconds( sfxHandle_t h ) { return 1000; }
void S_StopSounds( void ) { }
void S_StopAllSounds( void ) { }
void S_ClearSoundBuffer( void ) { }
void S_ClearLoopingSounds( void ) { }
void S_AddLoopingSound( int ent, const vec3_t origin, const vec3_t velocity, sfxHandle_t h, soundChannel_t chan ) { }
void S_Respatialize( int ent, const vec3_t origin, vec3_t axis[3], qboolean inwater ) { }
void S_UpdateEntityPosition( int ent, const vec3_t origin ) { }
void S_Update( void ) { }
void S_DisableSounds( void ) { }
void S_BeginRegistration( void ) { }
sfxHandle_t S_RegisterSound( const char *name ) { return 0; }
void S_ReloadAllUsedSounds( void ) { }
qboolean SND_RegisterAudio_LevelLoadEnd( qboolean all ) { return qfalse; }
int SND_FreeOldestSound( void ) { return 0; }
void Music_SetLevelName( const char *n ) { }
qboolean S_FileExists( const char *name ) { return FS_FileExists( name ); }
