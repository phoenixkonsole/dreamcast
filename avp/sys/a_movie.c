/* The video screens in the levels: noise, as in the original when no message comes. The demos have none for them. */
#include <stdlib.h>
#include <string.h>
#include "3dc.h"
#include "module.h"
#include "inline.h"
#include "stratdef.h"
#include "gamedef.h"
#include "fmv.h"
#include "avp_menus.h"
#include "avp_userprofile.h"
#include "a_render.h"
#include "a_sys.h"

int VolumeOfNearestVideoScreen, PanningOfNearestVideoScreen;
int SmackerSoundVolume = ONE_FIXED / 512, MoviesAreActive, IntroOutroMoviesAreActive = 1;
int FmvColourRed, FmvColourGreen, FmvColourBlue;
extern IMAGEHEADER ImageHeaderArray[];
extern int NumImages;
static D3DTexture *screens[10];
static int count;

void ScanImagesForFMVs( void )
{
	int i;
	count = 0;
	for ( i = 0; i < NumImages && count < 10; i++ )
		if ( strstr( ImageHeaderArray[i].ImageName, "FMVs" ) && ImageHeaderArray[i].D3DTexture )
			screens[count++] = ImageHeaderArray[i].D3DTexture;
}
void UpdateAllFMVTextures( void )
{
	static uint8_t noise[128 * 32 * 4];
	static int part;
	unsigned seed = FastRandom();
	int i;
	if ( !count )
		return;
	for ( i = 0; i < 128 * 32; i++ )
	{
		int l = seed >> 24 & seed >> 16 & 255;
		seed = seed * 1664525 + 1013904223;
		noise[i * 4] = noise[i * 4 + 1] = noise[i * 4 + 2] = l;
		noise[i * 4 + 3] = 255;
	}
	part = ( part + 1 ) % ( 3 * count );
	if ( screens[part / 3]->w == 128 && screens[part / 3]->h >= 96 )
		AR_UpdateTexture( screens[part / 3]->id, 0, part % 3 * 32, 128, 32, noise );
	FmvColourRed = FmvColourGreen = FmvColourBlue = ( 48 + ( seed & 31 ) ) << 8;
}
void ReleaseAllFMVTextures( void ) { count = 0; }
void InitialiseTriggeredFMVs( void ) { }
void StartTriggerPlotFMV( int n ) { }
void StartFMVAtFrame( int n, int f ) { }
void GetFMVInformation( int *m, int *f ) { if ( m ) *m = 0; if ( f ) *f = 0; }
void StartMenuBackgroundBink( void ) { }
int PlayMenuBackgroundBink( void ) { return 0; }
int PresentMenuBackgroundBink( void ) { return 0; }
void EndMenuBackgroundBink( void ) { }
void PlayBinkedFMV( char *name ) { }
