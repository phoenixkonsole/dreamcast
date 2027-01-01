/* Aliens versus Predator, (c) 1999-2000 Rebellion, on the Dreamcast: start, main loop and controls.
 * The order of the calls follows main() of the port by icculus.org and NakedAVP. See ../LICENSE. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <SDL3/SDL.h>
#include "fixer.h"
#include "3dc.h"
#include "platform.h"
#include "inline.h"
#include "gamedef.h"
#include "gameplat.h"
#include "ffstdio.h"
#include "vision.h"
#include "comp_shp.h"
#include "avp_envinfo.h"
#include "stratdef.h"
#include "bh_types.h"
#include "avp_userprofile.h"
#include "pldnet.h"
#include "cdtrackselection.h"
#include "gammacontrol.h"
#include "opengl.h"
#include "avp_menus.h"
#include "avp_mp_config.h"
#include "npcsetup.h"
#include "cdplayer.h"
#include "hud.h"
#include "player.h"
#include "mempool.h"
#include "avpview.h"
#include "consbind.hpp"
#include "progress_bar.h"
#include "scrshot.hpp"
#include "fmv.h"
#include "a_render.h"
#include "a_sys.h"

char LevelName[] = { "predbit6\0QuiteALongNameActually" };
int DebouncedGotAnyKey;
unsigned char DebouncedKeyboardInput[MAX_NUMBER_OF_INPUT_KEYS];
int GotJoystick, GotMouse = 1, JoystickEnabled, MouseVelX, MouseVelY;
float MouseDeltaX, MouseDeltaY;
double MouseLookYawDelta, MouseLookPitchDelta;
int MouseLookYawEnabled, MouseLookPitchEnabled;
JOYINFOEX JoystickData;
JOYCAPS JoystickCaps;
int WantSound = 1;
char *AvpCDPath = 0;
SDL_Window *window;
static SDL_Surface menuSurface = { 640, 480, 1280, NULL };
SDL_Surface *surface = &menuSurface;

extern int ScanDrawMode;
extern SCREENDESCRIPTORBLOCK ScreenDescriptorBlock;
extern unsigned char KeyboardInput[MAX_NUMBER_OF_INPUT_KEYS];
extern unsigned char GotAnyKey;
extern int NormalFrameTime;
extern int InGameMenusAreRunning( void );
void PMove_ResetMouseLookRemainders( void );

void ResetMouseLookInputState( void )
{
	MouseDeltaX = MouseDeltaY = 0;
	MouseLookYawDelta = MouseLookPitchDelta = 0;
	MouseLookYawEnabled = MouseLookPitchEnabled = 0;
	MouseVelX = MouseVelY = 0;
	PMove_ResetMouseLookRemainders();
}
void DirectReadKeyboard( void ) { }
void DirectReadMouse( void ) { }
void ReadJoysticks( void ) { }
void LoadDeviceAndVideoModePreferences( void ) { }
void SaveDeviceAndVideoModePreferences( void ) { }
void PreviousVideoMode2( void ) { }
void NextVideoMode2( void ) { }
char *GetVideoModeDescription2( void ) { return "PowerVR2"; }
char *GetVideoModeDescription3( void ) { return "640x480"; }
unsigned char *GetScreenShot24( int *w, int *h ) { *w = *h = 0; return NULL; }
int InitialiseWindowsSystem( HANDLE i, int s, int m ) { return 0; }
int ExitWindowsSystem( void ) { return 0; }

/* ---- controls: the buttons press the keys the game has by default, the stick is its mouse */
static void key( int k, int down )
{
	if ( down )
	{
		if ( !KeyboardInput[k] )
			DebouncedKeyboardInput[k] = 1, DebouncedGotAnyKey = 1;
		GotAnyKey = 1;
	}
	KeyboardInput[k] = down;
}
void CheckForWindowsMessages( void )
{
	static int lUsed, lWas, tap;
	static int before;
	float x, y;
	int pad = A_Pad( &x, &y ), now = A_Milliseconds(), ms = now - before;
	int game = AvP.MainLoopRunning && !InGameMenusAreRunning(), l = ( pad & PAD_L ) != 0, plain, held, alien = AvP.PlayerType == I_Alien;

	before = now;
	ms = ms < 1 ? 1 : ms > 100 ? 100 : ms;
	GotAnyKey = 0;
	DebouncedGotAnyKey = 0;
	memset( DebouncedKeyboardInput, 0, sizeof( DebouncedKeyboardInput ) );
	MouseDeltaX = MouseDeltaY = 0;
	MouseVelX = MouseVelY = 0;
	if ( !game )
	{
		static const unsigned char play[] = { KEY_W, KEY_S, KEY_A, KEY_D, KEY_SPACE, KEY_LMOUSE, KEY_RMOUSE, KEY_RIGHTSHIFT, KEY_RIGHTCTRL,
			KEY_FSTOP, KEY_SLASH, KEY_LBRACKET, KEY_RBRACKET, KEY_BACKSPACE, KEY_F1 };
		int i;
		for ( i = 0; i < (int)sizeof( play ); i++ )
			key( play[i], 0 );
		key( KEY_UP, ( pad & PAD_UP ) || y < -0.6f );
		key( KEY_DOWN, ( pad & PAD_DOWN ) || y > 0.6f );
		key( KEY_LEFT, ( pad & PAD_LEFT ) || x < -0.6f );
		key( KEY_RIGHT, ( pad & PAD_RIGHT ) || x > 0.6f );
		key( KEY_CR, ( pad & ( PAD_A | PAD_R ) ) != 0 );
		key( KEY_ESCAPE, ( pad & ( PAD_B | PAD_START ) ) != 0 );
		lWas = l;
		lUsed = 1;
		return;
	}
	key( KEY_CR, 0 );
	key( KEY_UP, 0 );
	key( KEY_DOWN, 0 );
	key( KEY_LEFT, 0 );
	key( KEY_RIGHT, 0 );
	key( KEY_ESCAPE, ( pad & PAD_START ) != 0 );
	key( KEY_W, ( pad & PAD_UP ) != 0 );
	key( KEY_S, ( pad & PAD_DOWN ) != 0 );
	key( KEY_A, ( pad & PAD_LEFT ) != 0 );
	key( KEY_D, ( pad & PAD_RIGHT ) != 0 );
	key( KEY_RIGHTSHIFT, ( pad & PAD_X ) && ( alien || !l ) );
	if ( alien )
	{
		/* L is the tail, the claws are on R; crouching with Y makes it walk on walls */
		key( KEY_LMOUSE, ( pad & PAD_R ) != 0 );
		key( KEY_RMOUSE, l );
		key( KEY_SPACE, ( pad & PAD_A ) != 0 );
		key( KEY_SLASH, ( pad & PAD_B ) != 0 );
		key( KEY_RIGHTCTRL, ( pad & PAD_Y ) != 0 );
	}
	else
	{
		/* L alone, short: next weapon. Held, the other buttons do something else. */
		plain = l ? 0 : pad;
		held = l ? pad : 0;
		if ( l && !lWas )
			lUsed = 0, tap = 0;
		if ( l )
		{
			tap += ms;
			if ( pad & ( PAD_R | PAD_A | PAD_B | PAD_X | PAD_Y ) )
				lUsed = 1;
		}
		key( KEY_RBRACKET, !l && lWas && !lUsed && tap < 350 );
		lWas = l;
		key( KEY_LMOUSE, ( plain & PAD_R ) != 0 );
		key( KEY_RMOUSE, ( held & PAD_R ) != 0 );
		key( KEY_SPACE, ( plain & PAD_A ) != 0 );
		key( KEY_FSTOP, ( plain & PAD_B ) != 0 );       /* flare; Predator: cloak */
		key( KEY_RIGHTCTRL, ( plain & PAD_Y ) != 0 );
		key( KEY_SLASH, ( held & PAD_B ) != 0 );        /* image intensifier; Predator: next sight */
		key( KEY_BACKSPACE, ( held & PAD_X ) != 0 );    /* the weapon before */
		if ( AvP.PlayerType == I_Predator )
		{
			/* nearer in three steps, then as before */
			extern int CameraZoomLevel;
			static int was;
			int zoom = ( held & PAD_A ) != 0;
			if ( zoom && !was )
				CameraZoomLevel = ( CameraZoomLevel + 1 ) & 3;
			was = zoom;
		}
		else
			key( KEY_LBRACKET, ( held & PAD_A ) != 0 );
		key( KEY_F1, ( held & PAD_Y ) != 0 );           /* last message */
	}
	{
		/* the default sensitivity takes 0.15 degrees or so per count: a full turn in 2.2 seconds */
		float t = ms * 1.1f;
		MouseDeltaX = x * t;
		MouseDeltaY = y * t * 0.7f;
		MouseVelX = DIV_FIXED( (int)MouseDeltaX, NormalFrameTime );
		MouseVelY = DIV_FIXED( (int)MouseDeltaY, NormalFrameTime );
	}
}
void InGameFlipBuffers( void )
{
	AR_Begin();
	AR_End();
	A_Frame();
}
void FlipBuffers( void )
{
	AR_ShowSurface( surface->pixels );
	A_Frame();
}
static void screenSize( void )
{
	ScanDrawMode = ScanDrawD3DHardwareRGB;
	ScreenDescriptorBlock.SDB_Width = 640;
	ScreenDescriptorBlock.SDB_Height = 480;
	ScreenDescriptorBlock.SDB_CentreX = ScreenDescriptorBlock.SDB_ProjX = 320;
	ScreenDescriptorBlock.SDB_CentreY = ScreenDescriptorBlock.SDB_ProjY = 240;
	ScreenDescriptorBlock.SDB_ClipLeft = ScreenDescriptorBlock.SDB_ClipUp = 0;
	ScreenDescriptorBlock.SDB_ClipRight = 640;
	ScreenDescriptorBlock.SDB_ClipDown = 480;
}

static void level( void )
{
	int menusActive = 0, completed = 0;

	d3d_light_ctrl.ctrl = LCCM_NORMAL;
	InitOpenGL();
	screenSize();
	InitialiseGammaSettings( RequestedGammaSetting );
	start_of_loaded_shapes = load_precompiled_shapes();
	A_Memory( "before the figures" );
	InitCharacter();
	A_Memory( "figures" );
	LoadRifFile();
	A_Memory( "level" );
	AssignAllSBNames();
	StartGame();
	A_Memory( "game" );
	ffcloseall();
	AvP.MainLoopRunning = 1;
	ScanImagesForFMVs();
	ResetFrameCounter();
	Game_Has_Loaded();
	ResetFrameCounter();
	memset( KeyboardInput, 0, MAX_NUMBER_OF_INPUT_KEYS );
	GotAnyKey = 0;
	A_Memory( "ready" );

	while ( AvP.MainLoopRunning )
	{
		CheckForWindowsMessages();
		if ( AvP.GameMode == I_GM_Menus )
			AvP.GameMode = I_GM_Playing;
		if ( !menusActive && !AvP.LevelCompleted )
		{
			DoAllShapeAnimations();
			UpdateGame();
			AvpShowViews();
			MaintainHUD();
			CheckCDAndChooseTrackIfNeeded();
			if ( InGameMenusAreRunning() )
				SoundSys_StopAll();
		}
		else
		{
			ReadUserInput();
			SoundSys_Management();
			FlushD3DZBuffer();
			ThisFramesRenderingHasBegun();
		}
		menusActive = AvP_InGameMenus();
		if ( AvP.RestartLevel )
			menusActive = 0;
		if ( AvP.LevelCompleted )
		{
			SoundSys_FadeOutFast();
			DoCompletedLevelStatisticsScreen();
			completed = 1;
		}
		ThisFramesRenderingHasFinished();
		InGameFlipBuffers();
		FrameCounterHandler();
		{
			PLAYER_STATUS *p = (PLAYER_STATUS *)( Player->ObStrategyBlock->SBdataptr );
			if ( !menusActive && p->IsAlive && !AvP.LevelCompleted )
				DealWithElapsedTime();
		}
		if ( AvP.RestartLevel )
		{
			AvP.RestartLevel = 0;
			AvP.LevelCompleted = 0;
			FixCheatModesInUserProfile( UserProfilePtr );
			RestartLevel();
		}
	}

	AvP.LevelCompleted = completed;
	FixCheatModesInUserProfile( UserProfilePtr );
	ReleaseAllFMVTextures();
	CONSBIND_WriteKeyBindingsToConfigFile();
	DeInitialisePlayer();
	DeallocatePlayersMirrorImage();
	KillHUD();
	Destroy_CurrentEnvironment();
	DeallocateAllImages();
	EndNPCs();
	ExitGame();
	SoundSys_StopAll();
	SoundSys_ResetFadeLevel();
	CDDA_Stop();
	ClearMemoryPool();
	A_Memory( "after the level" );
}

void A_Main( void )
{
	static int once;
	int start;
	A_SysInit();
	InitGameDirectories( "", NULL );
	LoadCDTrackList();
	SetFastRandom();
#if MARINE_DEMO
	ffInit( "fastfile/mffinfo.txt", "fastfile/" );
#elif PREDATOR_DEMO
	ffInit( "fastfile/ffinfo.txt", "fastfile/" );
#else
	ffInit( "alienfastfile/ffinfo.txt", "alienfastfile/" );
#endif
	InitGame();
	screenSize();
	InitOpenGL();
	InitialVideoMode();
	Env_List[0]->main = LevelName;
	InitialiseSystem();
	InitialiseRenderer();
	LoadKeyConfiguration();
	SoundSys_Start();
	CDDA_Start();
	InitTextStrings();
	AvP.LevelCompleted = 0;
	LoadSounds( "PLAYER" );
	A_Memory( "started" );
	for ( ;; )
	{
		AvP.CurrentEnv = AvP.StartingEnv = 0;
#if ALIEN_DEMO
		AvP.PlayerType = I_Alien;
		SetLevelToLoad( AVP_ENVIRONMENT_INVASION_A );
#elif PREDATOR_DEMO
		AvP.PlayerType = I_Predator;
		SetLevelToLoad( AVP_ENVIRONMENT_INVASION_P );
#else
		AvP.PlayerType = I_Marine;
		SetLevelToLoad( AVP_ENVIRONMENT_INVASION );
#endif
		screenSize();
		/* the menu draws into memory the level needs */
		if ( !( surface->pixels = memalign( 32, 640 * 480 * 2 ) ) )
			A_Fatal( "Not enough memory for the menu" );
		memset( surface->pixels, 0, 640 * 480 * 2 );
		start = AvP_MainMenus() || !once;
		free( surface->pixels );
		surface->pixels = NULL;
		if ( start )
			level();
	}
}
PROCESSORTYPES ReadProcessorType( void ) { return PType_PentiumMMX; }
