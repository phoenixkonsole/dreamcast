/* Texts of the later program that the demos do not have, in words of our own */
#include "3dc.h"
#include "module.h"
#include "inline.h"
#include "gamedef.h"
#include "langenum.h"
static const struct { short number; const char *text; } own[] = {
	{ TEXTSTRING_MAINMENU_TITLE, "Aliens versus Predator" },
	{ TEXTSTRING_START_MARINE_DEMO, "Start Marine Demo" },
	{ TEXTSTRING_START_ALIEN_DEMO, "Start Alien Demo" },
	{ TEXTSTRING_DIFFICULTY_LEVEL, "Difficulty" },
	{ TEXTSTRING_DIFFICULTY_EASY, "Training" },
	{ TEXTSTRING_DIFFICULTY_MEDIUM, "Realistic" },
	{ TEXTSTRING_DIFFICULTY_HARD, "Director's Cut" },
	{ TEXTSTRING_AVOPTIONS_TITLE, "Picture and Sound" },
	{ TEXTSTRING_AVOPTIONS_GAMMASETTING, "Brightness" },
	{ TEXTSTRING_AVOPTIONS_EFFECTSVOLUME, "Volume" },
	{ TEXTSTRING_DETAILLEVELS_TITLE, "Details" },
	{ TEXTSTRING_INGAME_PRESSANYKEYTOCONTINUE, "Press a button" },
	{ TEXTSTRING_INGAME_MESSAGENUMBER, "Message" },
	{ TEXTSTRING_INGAME_MARINE_PISTOL, "Pistol" },
	{ TEXTSTRING_INGAME_TWOPISTOLS, "Two Pistols" },
	{ TEXTSTRING_INGAME_SKEETER, "Skeeter" },
	{ TEXTSTRING_INGAME_FREEMODE, "Free mode" },
	{ TEXTSTRING_INGAME_TRACKMODE, "Tracking mode" },
	{ TEXTSTRING_CONTINUE, "Continue" },
	{ TEXTSTRING_LEVELBRIEFING_TITLE, "Briefing" },
	{ TEXTSTRING_MOUSECONTROLS_AUTOCENTRE, "Centre while walking" },
};
void A_OwnTexts( char **texts )
{
	unsigned i;
	for ( i = 0; i < sizeof( own ) / sizeof( own[0] ); i++ )
		texts[own[i].number] = (char *)own[i].text;
}
