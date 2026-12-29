#pragma once

// first controller; x and y -128..127, triggers 0..255, buttons CONT_*
struct dcPad_t {
	bool		connected;
	unsigned	buttons;
	int			x, y, left, right;
};
void DC_PadState( dcPad_t &pad );
void DC_MenuState( dcPad_t &pad );		// the same plus keyboard and mouse as pad buttons
bool DC_ToggleKeyboardMouse( bool toggle );
int DC_MouseSpeed( int step );		// 1 to 10; step 0: only tell
int DC_StickSpeed( int step );
bool DC_ToggleRumble( bool toggle );
void DC_Rumble( float strength );		// 0..1
void DC_RumblePlayer( float strength, int player );
bool DC_PadConnected( int player );
int DC_NumControllers();
int DC_MenuPlayer( unsigned button );
void DC_BindController( void );

extern bool dc_paused;		// Session.cpp: no game frames while the pause menu is open
#ifdef DC_TDM
void DC_TapObjectives( void );
#endif
