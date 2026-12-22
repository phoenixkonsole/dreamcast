/*
 * Doom 3 Dreamcast port - input layer, replaces engine/neo/sys/events.cpp.
 *
 * The controller appears to the engine as a gamepad: buttons as K_JOY_*
 * keys, the stick as the right stick (view), so bindings, dead zone and
 * speed are the engine's own (bind, joy_*). Two things the pad has no
 * buttons for are made here: a double tap on "forward" holds the run key,
 * and the left trigger gives the D-pad a second set of functions.
 *
 * Licensed under the GPL v3 like the engine it belongs to.
 */

#include "sys/platform.h"
#include "idlib/containers/List.h"
#include "framework/Common.h"
#include "framework/CmdSystem.h"
#include "framework/KeyInput.h"
#include "sys/sys_public.h"

#ifndef DC_HOST_ANALYSIS
#include <dc/maple.h>
#include <dc/maple/controller.h>
#endif

#include "dc_input.h"

static const int	MAX_QUED_EVENTS = 256;
static sysEvent_t	eventQue[MAX_QUED_EVENTS];
static int			eventHead = 0;
static int			eventTail = 0;

// set while an interactive in-game GUI has the input
bool D3_IN_interactiveIngameGuiActive = false;

static void QueEvent( sysEventType_t type, int value, int value2 ) {
	if ( eventHead - eventTail >= MAX_QUED_EVENTS ) {
		eventTail++;	// overflow: drop the oldest event
	}
	sysEvent_t &ev = eventQue[eventHead & ( MAX_QUED_EVENTS - 1 )];
	ev.evType = type;
	ev.evValue = value;
	ev.evValue2 = value2;
	ev.evPtrLength = 0;
	ev.evPtr = NULL;
	eventHead++;
}

/* ----------------------------------------------------------- controller */

// what the player command generator reads: changes since its last poll
struct joyEvent_t { short action, value; };
static joyEvent_t	joyEvents[64];
static int			numJoyEvents = 0;
static bool			buttons[J_ACTION_MAX + 1];
static bool			triggers[2];
static int			axes[MAX_JOYSTICK_AXIS];

static void JoyEvent( int action, int value ) {
	if ( numJoyEvents == 64 ) {
		// nobody reads them (menu, map load): only the last state counts
		numJoyEvents = 0;
		for ( int i = J_ACTION_FIRST; i <= J_ACTION_MAX; i++ ) {
			if ( i != action ) {
				joyEvents[numJoyEvents].action = i;
				joyEvents[numJoyEvents++].value = buttons[i];
			}
		}
		for ( int i = 0; i < MAX_JOYSTICK_AXIS; i++ ) {
			joyEvents[numJoyEvents].action = J_AXIS_MIN + i;
			joyEvents[numJoyEvents++].value = axes[i];
		}
	}
	joyEvents[numJoyEvents].action = action;
	joyEvents[numJoyEvents++].value = value;
}

static void Button( int action, bool down ) {
	if ( buttons[action] != down ) {
		buttons[action] = down;
		JoyEvent( action, down );
		QueEvent( SE_KEY, K_FIRST_JOY + action - J_ACTION_FIRST, down );
	}
}

static void Axis( int axis, int value ) {
	if ( axes[axis] != value ) {
		axes[axis] = value;
		JoyEvent( J_AXIS_MIN + axis, value );
	}
}

static void Trigger( int n, int value, bool down ) {
	Axis( n ? AXIS_RIGHT_TRIG : AXIS_LEFT_TRIG, value );
	if ( triggers[n] != down ) {
		triggers[n] = down;
		QueEvent( SE_KEY, n ? K_JOY_TRIGGER2 : K_JOY_TRIGGER1, down );
	}
}

void DC_PadState( dcPad_t &pad ) {
	memset( &pad, 0, sizeof( pad ) );
#ifndef DC_HOST_ANALYSIS
	maple_device_t *dev = maple_enum_type( 0, MAPLE_FUNC_CONTROLLER );
	const cont_state_t *s = dev ? (const cont_state_t *)maple_dev_status( dev ) : NULL;
	if ( s ) {
		pad.connected = true;
		pad.buttons = s->buttons;
		pad.x = s->joyx;
		pad.y = s->joyy;
		pad.left = s->ltrig;
		pad.right = s->rtrig;
	}
#endif
}

void Sys_GenerateEvents( void ) {
#ifndef DC_HOST_ANALYSIS
	static bool escape, shifted;
	static unsigned lastDpad;
	static int lastForward = -1000;
	static bool forward, run;
	const unsigned DPAD = CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT;
	dcPad_t pad;
	DC_PadState( pad );
	const bool start = ( pad.buttons & CONT_START ) != 0;
	if ( start != escape ) {
		escape = start;
		if ( !dc_paused ) {		// there it closes the menu
			QueEvent( SE_KEY, K_ESCAPE, start );
		}
	}
	if ( dc_paused ) {
		// the pause menu reads the pad itself, the game sees released buttons
		pad.buttons = 0;
		pad.x = pad.y = pad.left = pad.right = 0;
	}

	// double tap: run until "forward" is released
	const bool fwd = ( pad.buttons & CONT_Y ) != 0;
	if ( fwd && !forward ) {
		const int now = Sys_Milliseconds();
		run = now - lastForward < 350;
		lastForward = now;
	} else if ( !fwd ) {
		run = false;
	}
	forward = fwd;

	Button( J_BTN_SOUTH, ( pad.buttons & CONT_A ) != 0 );
	Button( J_BTN_EAST, ( pad.buttons & CONT_B ) != 0 );
	Button( J_BTN_WEST, ( pad.buttons & CONT_X ) != 0 );
	Button( J_BTN_NORTH, fwd );
	Button( J_BTN_LSTICK, run );

	// the set is chosen when the D-pad gets pressed and stays until its release
	const unsigned dpad = pad.buttons & DPAD;
	if ( dpad && !lastDpad ) {
		shifted = pad.left > 64;
	}
	lastDpad = dpad;
	const unsigned first = shifted ? 0 : dpad, second = shifted ? dpad : 0;
	Button( J_DPAD_UP, ( first & CONT_DPAD_UP ) != 0 );
	Button( J_DPAD_DOWN, ( first & CONT_DPAD_DOWN ) != 0 );
	Button( J_DPAD_LEFT, ( first & CONT_DPAD_LEFT ) != 0 );
	Button( J_DPAD_RIGHT, ( first & CONT_DPAD_RIGHT ) != 0 );
	Button( J_BTN_LPADDLE1, ( second & CONT_DPAD_UP ) != 0 );
	Button( J_BTN_LPADDLE2, ( second & CONT_DPAD_DOWN ) != 0 );
	Button( J_BTN_RPADDLE1, ( second & CONT_DPAD_LEFT ) != 0 );
	Button( J_BTN_RPADDLE2, ( second & CONT_DPAD_RIGHT ) != 0 );

	Axis( AXIS_RIGHT_X, idMath::ClampInt( -32767, 32767, pad.x * 258 ) );
	Axis( AXIS_RIGHT_Y, idMath::ClampInt( -32767, 32767, pad.y * 258 ) );
	// A clicks in the PDA and on monitors, like the fire trigger
	const bool click = D3_IN_interactiveIngameGuiActive && ( pad.buttons & CONT_A );
	Trigger( 0, pad.left * 128, pad.left > 64 );
	Trigger( 1, click ? 32640 : pad.right * 128, click || pad.right > 64 );
#endif
}

void DC_BindController( void ) {
	static const char *binds[][2] = {
		{ "JOY_STICK2_UP", "_lookup" }, { "JOY_STICK2_DOWN", "_lookdown" },
		{ "JOY_STICK2_LEFT", "_left" }, { "JOY_STICK2_RIGHT", "_right" },
		{ "JOY_BTN_NORTH", "_forward" }, { "JOY_BTN_SOUTH", "_back" },
		{ "JOY_BTN_WEST", "_moveleft" }, { "JOY_BTN_EAST", "_moveright" },
		{ "JOY_BTN_LSTICK", "_speed" },
		{ "JOY_TRIGGER2", "_attack" }, { "JOY_TRIGGER1", "_moveup" },
		{ "JOY_DPAD_UP", "_impulse11" },		// flashlight
		{ "JOY_DPAD_DOWN", "_movedown" },
		{ "JOY_DPAD_LEFT", "_impulse13" },		// reload
		{ "JOY_DPAD_RIGHT", "_impulse14" },		// next weapon
		{ "JOY_BTN_LPADDLE1", "_impulse19" },	// left trigger and up: PDA
		{ "JOY_BTN_LPADDLE2", "_zoom" },
		{ "JOY_BTN_RPADDLE1", "_impulse15" },	// previous weapon
		{ "JOY_BTN_RPADDLE2", "_impulse0" },	// fists
	};
	for ( unsigned i = 0; i < sizeof( binds ) / sizeof( binds[0] ); i++ ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "bind %s \"%s\"\n", binds[i][0], binds[i][1] ) );
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "seta in_toggleCrouch 1\nseta joy_triggerThreshold 0.25\nseta joy_deadZone 0.15\n" );
}

/* ----------------------------------------------------- engine interface */

void Sys_InitInput( void ) {
}

void Sys_ShutdownInput( void ) {
}

void Sys_InitScanTable( void ) {
}

sysEvent_t Sys_GetEvent( void ) {
	if ( eventTail < eventHead ) {
		return eventQue[( eventTail++ ) & ( MAX_QUED_EVENTS - 1 )];
	}
	sysEvent_t ev;
	memset( &ev, 0, sizeof( ev ) );
	ev.evType = SE_NONE;
	return ev;
}

void Sys_ClearEvents( void ) {
	eventHead = eventTail = 0;
}

unsigned char Sys_GetConsoleKey( bool shifted ) {
	return shifted ? '~' : '`';
}

unsigned char Sys_MapCharForKey( int key ) {
	return (unsigned char)key;
}

const char *Sys_GetScancodeName( int key ) {
	return NULL;
}

const char *Sys_GetLocalizedScancodeName( int key ) {
	return NULL;
}

const char *Sys_GetLocalizedScancodeNameUTF8( int key ) {
	return NULL;
}

int Sys_GetKeynumForScancodeName( const char *name ) {
	return 0;
}

const char *Sys_GetLocalizedJoyKeyName( int key ) {
	return NULL;
}

int Sys_PollKeyboardInputEvents( void ) {
	return 0;
}

int Sys_ReturnKeyboardInputEvent( const int n, int &ch, bool &state ) {
	return 0;
}

void Sys_EndKeyboardInputEvents( void ) {
}

int Sys_PollMouseInputEvents( void ) {
	return 0;
}

int Sys_ReturnMouseInputEvent( const int n, int &action, int &value ) {
	return 0;
}

void Sys_EndMouseInputEvents( void ) {
}

void Sys_SetRumble( int device, int low, int hi ) {
	// open: Puru Puru (jump) pack
}

int Sys_PollJoystickInputEvents( int deviceNum ) {
	return deviceNum == 0 ? numJoyEvents : 0;
}

int Sys_ReturnJoystickInputEvent( const int n, int &action, int &value ) {
	if ( n < 0 || n >= numJoyEvents ) {
		return 0;
	}
	action = joyEvents[n].action;
	value = joyEvents[n].value;
	return 1;
}

void Sys_EndJoystickInputEvents() {
	numJoyEvents = 0;
}

void Sys_GrabMouseCursor( bool grabIt ) {
}

// Several GUIs can be active at once (the PDA in front of a monitor), see
// sys/events.cpp.
void Sys_SetInteractiveIngameGuiActive( bool active, idUserInterface *ui ) {
	static idList<idUserInterface *> active_;
	if ( ui == NULL ) {
		active_.Clear();
	} else if ( active ) {
		active_.AddUnique( ui );
	} else {
		active_.Remove( ui );
	}
	D3_IN_interactiveIngameGuiActive = active_.Num() != 0;
}
