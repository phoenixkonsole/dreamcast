#include "3dc.h"
#include "module.h"
#include "platform.h"
#include "kshape.h"
#include "progress_bar.h"
#include "chnktexi.h"
#include "awtexld.h"
#include "ffstdio.h"
#include "inline.h"
#include "gamedef.h"
#include "psnd.h"
extern "C"
{
#include "language.h"
#include "avp_menus.h"
extern SCREENDESCRIPTORBLOCK ScreenDescriptorBlock;
extern int DebouncedGotAnyKey;
extern int GotAnyKey;

extern void MinimalNetCollectMessages(void);
extern void NetSendMessages(void);

extern void ThisFramesRenderingHasBegun(void);
extern void ThisFramesRenderingHasFinished(void);

extern int AAFontImageNumber;
extern int FadingGameInAfterLoading;

extern void InGameFlipBuffers();

extern void RenderStringCentred(char *stringPtr, int centreX, int y, int colour);

extern void D3D_Rectangle(int x0, int y0, int x1, int y1, int r, int g, int b, int a);
};



static int CurrentPosition=0;
static int LoadingInProgress=0;

static void Draw_Progress_Bar(void) {

	ThisFramesRenderingHasBegun();

	ColourFillBackBuffer(0);

	if (LoadingInProgress != 0) {
		D3D_Rectangle(120, 436, 520, 442, 24, 40, 32, 255);
		D3D_Rectangle(120, 436, 120+MUL_FIXED(400,CurrentPosition), 442, 96, 200, 140, 255);
	}

	FlushD3DZBuffer();

	RenderBriefingText(ScreenDescriptorBlock.SDB_Height/2, ONE_FIXED);

	if (LoadingInProgress == 0) {
		RenderStringCentred(GetTextString(TEXTSTRING_INGAME_PRESSANYKEYTOCONTINUE), ScreenDescriptorBlock.SDB_Width/2, (ScreenDescriptorBlock.SDB_Height*23)/24-9, 0xffffffff);
	}

	ThisFramesRenderingHasFinished();

	InGameFlipBuffers();
}

void Start_Progress_Bar()
{
	AAFontImageNumber = CL_LoadImageOnce("Common\\aa_font.RIM",LIO_D3DTEXTURE|LIO_RELATIVEPATH|LIO_RESTORABLE);

	/* the demos have no pictures for the bar */

	//draw initial progress bar

	CurrentPosition=0;
	LoadingInProgress=1;

	Draw_Progress_Bar();
}

void Set_Progress_Bar_Position(int pos)
{
	int NewPosition = DIV_FIXED(pos,PBAR_LENGTH);
	if(NewPosition>CurrentPosition)
	{
		CurrentPosition=NewPosition;

		Draw_Progress_Bar();

		/*
		If this is a network game , then check the received network messages from 
		time to time (~every second).
		Has nothing to do with the progress bar , but this is a convenient place to
		do the check.
		*/
		
		if(AvP.Network != I_No_Network)
		{
			static int LastSendTime;
			int time=GetTickCount();
			if(time-LastSendTime>1000 || time<LastSendTime)
			{
				//time to check our messages 
				LastSendTime=time;

				MinimalNetCollectMessages();
				//send messages , mainly  needed so that the host will send the game description
				//allowing people to join while the host is loading
				NetSendMessages();
			}
		}
		
	}
}

extern "C"
{

void Game_Has_Loaded(void)
{
	extern int NormalFrameTime;

	SoundSys_StopAll();
	SoundSys_Management();

	LoadingInProgress = 0;

	int f = 65536;
	int inputWasReleased = 0;
	ResetFrameCounter();
	do
	{
		CheckForWindowsMessages();
		ReadUserInput();

		if (!GotAnyKey) inputWasReleased = 1;
	
		ColourFillBackBufferQuad
		(
			0,
			0,
			(ScreenDescriptorBlock.SDB_Height*11)/12,
			ScreenDescriptorBlock.SDB_Width-1,
			ScreenDescriptorBlock.SDB_Height-1
		);

		if (f)
		{

			int h = MUL_FIXED((ScreenDescriptorBlock.SDB_Height)/24,ONE_FIXED-f);

			f-=NormalFrameTime;
			if (f<0) f=0;
		} else {
		}

		Draw_Progress_Bar();

		FrameCounterHandler();

		/* If in a network game then we may as well check the network messages while waiting*/
		if(AvP.Network != I_No_Network)
		{
			MinimalNetCollectMessages();

			//send messages , mainly  needed so that the host will send the game description
			//allowing people to join while the host is loading
			NetSendMessages();
			
		}
		
	}
	while(!inputWasReleased || !DebouncedGotAnyKey);

	FadingGameInAfterLoading=ONE_FIXED;

}

};
