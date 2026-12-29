/*
 * Doom 3 Dreamcast port - input layer, replaces engine/neo/sys/events.cpp.
 *
 * The controller appears to the engine as a gamepad: buttons as K_JOY_*
 * keys, the stick as the right stick (view), so bindings, dead zone and
 * speed are the engine's own (bind, joy_*). Two things the pad has no
 * buttons for are made here: a double tap on "forward" holds the run key,
 * and the left trigger gives the D-pad a second set of functions.
 *
 * Dreamcast keyboard and mouse work next to it, with the bindings of the PC
 * version (in_keyboardMouse 0 switches them off in the game).
 *
 * Licensed under the GPL v3 like the engine it belongs to.
 */

#include "sys/platform.h"
#include "idlib/containers/List.h"
#include "framework/Common.h"
#include "framework/CmdSystem.h"
#include "framework/CVarSystem.h"
#include "framework/KeyInput.h"
#include "sys/sys_public.h"

#ifndef DC_HOST_ANALYSIS
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/mouse.h>
#include <dc/maple/purupuru.h>
#include <dc/vblank.h>
#include <kos/irq.h>
#endif

#include "framework/UsercmdGen.h"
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

/* --------------------------------------------------- keyboard and mouse */

static idCVar in_keyboardMouse( "in_keyboardMouse", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL, "use a Dreamcast keyboard and mouse in the game" );

// Keys and mouse buttons as K_* numbers. The player command generator gets
// the difference to what it saw at its last poll, so nothing sticks when it
// did not poll for a while (menu, map load).
static bool			keyDown[K_LAST_KEY + 1];
static bool			keySeen[K_LAST_KEY + 1];
static short		keyChanges[K_LAST_KEY + 1];
static int			mouseMoved[3];			// x, y, wheel (up is positive)
static int			mouseSeen[3];
static int			lastMousePoll;
static dcPad_t		padNow, menuNow;		// as of the last Sys_GenerateEvents

static void KeyState( int key, bool down ) {
	if ( key && keyDown[key] != down ) {
		keyDown[key] = down;
		QueEvent( SE_KEY, key, down );
	}
}

#ifndef DC_HOST_ANALYSIS

// The mouse reports its movement since the last request and KOS asks at every
// vertical blank, but a game frame takes longer: add the reports up.
static volatile int			mouseSum[3];
static volatile unsigned	mouseClicked;

static void SumMouse( uint32_t, void * ) {
	maple_device_t *dev = maple_enum_type( 0, MAPLE_FUNC_MOUSE );
	mouse_state_t *s = dev ? (mouse_state_t *)maple_dev_status( dev ) : NULL;
	if ( s ) {
		mouseSum[0] += s->dx;
		mouseSum[1] += s->dy;
		mouseSum[2] -= s->dz;
		mouseClicked |= s->buttons;
		s->dx = s->dy = s->dz = 0;		// count every report once
	}
}

// position of the key on a US keyboard, as the PC version binds them
static int KeyNumber( int k ) {
	static const unsigned char other[] = {
		K_ENTER, 0 /* escape: see below */, K_BACKSPACE, K_TAB, K_SPACE, '-', '=', '[', ']', '\\',
		0, ';', '\'', 0 /* console */, ',', '.', '/', K_CAPSLOCK,
		K_F1, K_F2, K_F3, K_F4, K_F5, K_F6, K_F7, K_F8, K_F9, K_F10, K_F11, K_F12,
		0, K_SCROLL, K_PAUSE, K_INS, K_HOME, K_PGUP, K_DEL, K_END, K_PGDN,
		K_RIGHTARROW, K_LEFTARROW, K_DOWNARROW, K_UPARROW,
		K_KP_NUMLOCK, K_KP_SLASH, K_KP_STAR, K_KP_MINUS, K_KP_PLUS, K_KP_ENTER,
		K_KP_END, K_KP_DOWNARROW, K_KP_PGDN, K_KP_LEFTARROW, K_KP_5, K_KP_RIGHTARROW,
		K_KP_HOME, K_KP_UPARROW, K_KP_PGUP, K_KP_INS, K_KP_DEL
	};
	if ( k >= KBD_KEY_A && k <= KBD_KEY_Z ) {
		return 'a' + k - KBD_KEY_A;
	}
	if ( k >= KBD_KEY_1 && k <= KBD_KEY_0 ) {
		return k == KBD_KEY_0 ? '0' : '1' + k - KBD_KEY_1;
	}
	k -= KBD_KEY_ENTER;
	return k >= 0 && k < (int)sizeof( other ) ? other[k] : 0;
}

// also makes the menu buttons, which work with the option switched off
static void KeyboardAndMouse( dcPad_t &menu, bool &escape ) {
	const bool use = in_keyboardMouse.GetBool() && !dc_paused;
	maple_device_t *dev = maple_enum_type( 0, MAPLE_FUNC_KEYBOARD );
	kbd_state_t *kbd = dev ? kbd_get_state( dev ) : NULL;
	static const struct { unsigned char key; unsigned short button; } menuKeys[] = {
		{ KBD_KEY_UP, CONT_DPAD_UP }, { KBD_KEY_DOWN, CONT_DPAD_DOWN }, { KBD_KEY_LEFT, CONT_DPAD_LEFT },
		{ KBD_KEY_RIGHT, CONT_DPAD_RIGHT }, { KBD_KEY_W, CONT_DPAD_UP }, { KBD_KEY_S, CONT_DPAD_DOWN },
		{ KBD_KEY_A, CONT_DPAD_LEFT }, { KBD_KEY_D, CONT_DPAD_RIGHT }, { KBD_KEY_ENTER, CONT_A },
		{ KBD_KEY_SPACE, CONT_A }, { KBD_KEY_ESCAPE, CONT_B }, { KBD_KEY_BACKSPACE, CONT_B }
	};
	for ( int k = KBD_KEY_A; k <= KBD_KEY_PAD_PERIOD; k++ ) {
		KeyState( KeyNumber( k ), use && kbd && kbd->key_states[k].is_down );
	}
	const unsigned mods = use && kbd ? kbd->cond.modifiers.raw : 0;		// ctrl, shift, alt, S; left and right
	KeyState( K_CTRL, ( mods & 0x11 ) != 0 );
	KeyState( K_SHIFT, ( mods & 0x22 ) != 0 );
	KeyState( K_ALT, ( mods & 0x44 ) != 0 );
	if ( kbd ) {
		menu.connected = true;
		for ( unsigned i = 0; i < sizeof( menuKeys ) / sizeof( menuKeys[0] ); i++ ) {
			if ( kbd->key_states[menuKeys[i].key].is_down ) {
				menu.buttons |= menuKeys[i].button;
			}
		}
		escape |= kbd->key_states[KBD_KEY_ESCAPE].is_down;
	}

	static bool summing = false;
	if ( !summing ) {
		summing = vblank_handler_add( SumMouse, NULL ) != NULL;
	}
	dev = maple_enum_type( 0, MAPLE_FUNC_MOUSE );
	const mouse_state_t *mouse = dev ? (const mouse_state_t *)maple_dev_status( dev ) : NULL;
	const int irq = irq_disable();
	const int moved[3] = { mouseSum[0], mouseSum[1], mouseSum[2] };
	const unsigned clicked = mouseClicked | ( mouse ? mouse->buttons : 0 );
	mouseSum[0] = mouseSum[1] = mouseSum[2] = 0;
	mouseClicked = 0;
	irq_restore( irq );
	KeyState( K_MOUSE1, use && ( clicked & MOUSE_LEFTBUTTON ) );
	KeyState( K_MOUSE2, use && ( clicked & MOUSE_RIGHTBUTTON ) );
	KeyState( K_MOUSE3, use && ( clicked & MOUSE_MIDDLEBUTTON ) );
	KeyState( K_MOUSE4, use && ( clicked & MOUSE_SIDEBUTTON ) );
	if ( use ) {
		for ( int i = 0; i < 3; i++ ) {
			mouseMoved[i] += moved[i];
		}
		for ( int n = abs( moved[2] ); n > 0; n-- ) {
			const int key = moved[2] > 0 ? K_MWHEELUP : K_MWHEELDOWN;
			QueEvent( SE_KEY, key, true );
			QueEvent( SE_KEY, key, false );
		}
	}
	menu.buttons |= ( clicked & MOUSE_LEFTBUTTON ? CONT_A : 0 ) | ( clicked & MOUSE_RIGHTBUTTON ? CONT_B : 0 )
		| ( moved[2] > 0 ? CONT_DPAD_UP : moved[2] < 0 ? CONT_DPAD_DOWN : 0 );
}
#endif

bool DC_ToggleKeyboardMouse( bool toggle ) {
	if ( toggle ) {
		in_keyboardMouse.SetBool( !in_keyboardMouse.GetBool() );
	}
	return in_keyboardMouse.GetBool();
}

// ------------------------------------------------------------- jump pack

static idCVar in_rumble( "in_rumble", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL, "shake the jump pack when the player shoots or is hit" );

bool DC_ToggleRumble( bool toggle ) {
	if ( toggle ) {
		in_rumble.SetBool( !in_rumble.GetBool() );
		DC_Rumble( 0.7f );
	}
	return in_rumble.GetBool();
}

// Two players: each keeps the socket the controller was found in, so pulling
// one out does not give the other one's to its player.
extern bool DC_CoopGame( void );
extern int DC_PdaPlayer( void );
static int			padPort[2] = { -1, -1 };

// One push that fades away. strength: 0..1
void DC_RumblePlayer( float strength, int player ) {
#ifndef DC_HOST_ANALYSIS
	maple_device_t *dev = NULL;
	if ( in_rumble.GetBool() ) {
		if ( !DC_CoopGame() ) {
			dev = maple_enum_type( 0, MAPLE_FUNC_PURUPURU );
		} else if ( player >= 0 && player < 2 && padPort[player] >= 0 ) {
			for ( int unit = 1; unit <= 2 && !dev; unit++ ) {
				maple_device_t *d = maple_enum_dev( padPort[player], unit );
				dev = d && ( d->info.functions & MAPLE_FUNC_PURUPURU ) ? d : NULL;
			}
		}
	}
	if ( !dev || strength <= 0.0f ) {
		return;
	}
	purupuru_effect_t effect;
	effect.raw = 0;
	effect.motor = 1;
	effect.fpow = idMath::ClampInt( 1, 7, (int)( strength * 7.0f + 0.5f ) );
	effect.conv = true;
	effect.freq = 26;
	effect.inc = 1;
	purupuru_rumble( dev, &effect );		// busy: this one is left out
#ifdef DC_FRAMESTATS
	printf( "[DC] rumble %d\n", (int)effect.fpow );
#endif
#endif
}

void DC_Rumble( float strength ) {
	DC_RumblePlayer( strength, 0 );
}

// 1 to 10, then 1 again
int DC_MouseSpeed( int step ) {
	int speed = idMath::ClampInt( 1, 10, idMath::Ftoi( cvarSystem->GetCVarFloat( "sensitivity" ) ) );
	if ( step ) {
		speed = ( speed + step + 9 ) % 10 + 1;
		cvarSystem->SetCVarFloat( "sensitivity", speed );
	}
	return speed;
}

// how fast the stick turns the view; 5 is what the game comes with
int DC_StickSpeed( int step ) {
	int speed = idMath::ClampInt( 1, 10, idMath::Ftoi( ( cvarSystem->GetCVarFloat( "joy_yawSpeed" ) - 90.0f ) / 30.0f ) );
	if ( step ) {
		speed = ( speed + step + 9 ) % 10 + 1;
		const int yaw = 90 + 30 * speed;
		cvarSystem->SetCVarInteger( "joy_yawSpeed", yaw );
		cvarSystem->SetCVarInteger( "joy_pitchSpeed", yaw * 130 / 240 );
	}
	return speed;
}

// The stick moves through the menus like the D-pad.
static unsigned StickAsDpad( const dcPad_t &pad, int num ) {
	static unsigned held[2];
	const int x = pad.x, y = pad.y, ax = abs( x ), ay = abs( y );
	if ( Max( ax, ay ) < 40 ) {
		held[num] = 0;
	} else if ( !held[num] && Max( ax, ay ) > 80 ) {
		held[num] = ax > ay ? ( x < 0 ? CONT_DPAD_LEFT : CONT_DPAD_RIGHT ) : ( y < 0 ? CONT_DPAD_UP : CONT_DPAD_DOWN );
	}
	return held[num];
}

// Both show the state Sys_GenerateEvents worked with. A button read again
// later in the frame could be a new one, which would then count twice.
void DC_PadState( dcPad_t &pad ) {
	pad = padNow;
}

void DC_MenuState( dcPad_t &pad ) {
	pad = menuNow;
}

static void ReadPad( dcPad_t &pad, int num = 0 ) {
	memset( &pad, 0, sizeof( pad ) );
#ifndef DC_HOST_ANALYSIS
	maple_device_t *dev = padPort[num] >= 0 ? maple_enum_dev( padPort[num], 0 ) : NULL;
	if ( !dev || !( dev->info.functions & MAPLE_FUNC_CONTROLLER ) ) {
		dev = NULL;
		for ( int port = 0; port < MAPLE_PORT_COUNT && !dev; port++ ) {
			if ( port == padPort[num ^ 1] ) {
				continue;		// the other player's, pulled out or not
			}
			maple_device_t *d = maple_enum_dev( port, 0 );
			if ( d && ( d->info.functions & MAPLE_FUNC_CONTROLLER ) ) {
				dev = d;
				padPort[num] = port;
			}
		}
	}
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

#ifdef DC_TDM
static int tapObjectives;

void DC_TapObjectives( void ) {
	tapObjectives = Sys_Milliseconds() + 150;
}
#endif

// ------------------------------------------------------- second player

static dcPad_t		padTwo;			// as of the last DC_SecondUsercmd or Sys_GenerateEvents

int DC_NumControllers() {
	int num = 0;
#ifndef DC_HOST_ANALYSIS
	while ( num < MAPLE_PORT_COUNT && maple_enum_type( num, MAPLE_FUNC_CONTROLLER ) ) {
		num++;
	}
#endif
	return num;
}

// the one whose button the menu got; the keyboard belongs to the first
int DC_MenuPlayer( unsigned button ) {
	return ( padTwo.buttons & button ) && !( padNow.buttons & button ) ? 1 : 0;
}

bool DC_PadConnected( int player ) {
	return player ? padTwo.connected : padNow.connected;
}

#ifdef DC_FRAMESTATS
static idCVar g_coopWalk( "g_coopWalk", "0", CVAR_GAME | CVAR_INTEGER, "for tests: the second player turns, walks and shoots alone" );
#endif

// The second controller has the layout of the first one, DC_BindController.
// idUsercmdGen has room for one player only.
void DC_SecondUsercmd( usercmd_t &cmd, int msec ) {
	static unsigned before;
	static int lastForward = -1000;
	static bool run, crouch;
	static idVec2 angles, look;		// pitch, yaw
	ReadPad( padTwo, 1 );
	dcPad_t pad = padTwo;
	const int reader = DC_PdaPlayer();
	if ( dc_paused || reader == 0 ) {
		memset( &pad, 0, sizeof( pad ) );
	}
#ifndef DC_HOST_ANALYSIS
	enum { LEFT = 1 << 16, RIGHT = 1 << 17 };
	if ( reader == 1 ) {		// the stick moves the pointer of the PDA, A clicks
		static float rest[2];
		const int stick[2] = { pad.x, pad.y };
		short *const to[2] = { &cmd.mx, &cmd.my };
		for ( int i = 0; i < 2; i++ ) {
			const float v = idMath::ClampFloat( 0.0f, 1.0f, ( abs( stick[i] ) * ( 1.0f / 127.0f ) - 0.15f ) / 0.85f );
			rest[i] += ( stick[i] < 0 ? -1.0f : 1.0f ) * v * v * msec * 0.45f;
			const int whole = (int)rest[i];
			rest[i] -= whole;
			*to[i] += whole;
		}
		if ( pad.buttons & CONT_A ) {
			pad.right = 255;
		}
		pad.x = pad.y = 0;
	}
	unsigned now = pad.buttons | ( pad.left > 64 ? LEFT : 0 ) | ( pad.right > 64 ? RIGHT : 0 );
#ifdef DC_FRAMESTATS
	if ( g_coopWalk.GetInteger() ) {
		const int t = Sys_Milliseconds() % 8000;
		pad.x = t < 1500 ? 60 : 0;
		now |= ( t > 1500 && t < 3500 ? CONT_Y : 0 ) | ( t > 4000 && t < 6000 ? RIGHT : 0 );
	}
#endif
	const unsigned pressed = now & ~before;
	before = now;

	const float axis[2] = { pad.y * ( 1.0f / 127.0f ), pad.x * ( 1.0f / 127.0f ) };
	const float speed[2] = { cvarSystem->GetCVarFloat( "joy_pitchSpeed" ) * ( cvarSystem->GetCVarBool( "joy_invertLook" ) ? -1.0f : 1.0f ),
		-cvarSystem->GetCVarFloat( "joy_yawSpeed" ) };
	for ( int i = 0; i < 2; i++ ) {
		const float v = idMath::ClampFloat( 0.0f, 1.0f, ( idMath::Fabs( axis[i] ) - 0.15f ) / 0.85f );
		if ( v <= 0.0f ) {
			look[i] = 0.0f;
			continue;
		}
		look[i] = Min( idMath::Pow( 1.04712854805f, v * 100.0f ) * 0.01f, look[i] + msec * 0.003f );
		angles[i] += msec * 0.001f * look[i] * speed[i] * ( axis[i] < 0.0f ? -1.0f : 1.0f );
	}
	angles[0] = idMath::ClampFloat( -179.0f, 179.0f, angles[0] );
	angles[1] = idMath::AngleNormalize180( angles[1] );

	if ( pressed & CONT_Y ) {
		const int time = Sys_Milliseconds();
		run = time - lastForward < 350;
		lastForward = time;
	} else if ( !( now & CONT_Y ) ) {
		run = false;
	}
	const bool shift = ( now & LEFT ) != 0;
	int impulse = -1;
	if ( pressed & CONT_DPAD_UP ) {
		impulse = shift ? 19 : 11;		// PDA, flashlight
	} else if ( pressed & CONT_DPAD_LEFT ) {
		impulse = shift ? 15 : 13;
	} else if ( pressed & CONT_DPAD_RIGHT ) {
		impulse = shift ? 0 : 14;
	} else if ( ( pressed & CONT_DPAD_DOWN ) && !shift ) {
		crouch = !crouch;
	}
	if ( impulse >= 0 ) {
		cmd.impulse = impulse;
		cmd.flags ^= UCF_IMPULSE_SEQUENCE;
	}
	cmd.buttons = ( now & RIGHT ? BUTTON_ATTACK : 0 ) | ( run ? BUTTON_RUN : 0 ) | ( shift && ( now & CONT_DPAD_DOWN ) ? BUTTON_ZOOM : 0 );
	cmd.forwardmove = ( now & CONT_Y ? 127 : 0 ) - ( now & CONT_A ? 127 : 0 );
	cmd.rightmove = ( now & CONT_B ? 127 : 0 ) - ( now & CONT_X ? 127 : 0 );
	cmd.upmove = shift ? 127 : crouch ? -127 : 0;
	cmd.angles[PITCH] = ANGLE2SHORT( angles[0] );
	cmd.angles[YAW] = ANGLE2SHORT( angles[1] );
	cmd.angles[ROLL] = 0;
#endif
}

void Sys_GenerateEvents( void ) {
#ifndef DC_HOST_ANALYSIS
	static bool escape, shifted;
	static unsigned lastDpad;
	static int lastForward = -1000;
	static bool forward, run;
	const unsigned DPAD = CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT;
	if ( !DC_CoopGame() ) {
		padPort[1] = -1;
	}
	ReadPad( padNow );
	menuNow = padNow;
	menuNow.buttons |= StickAsDpad( padNow, 0 );
	if ( DC_CoopGame() ) {		// both can open the menu and use it
		ReadPad( padTwo, 1 );
		menuNow.connected |= padTwo.connected;
		menuNow.buttons |= padTwo.buttons | StickAsDpad( padTwo, 1 );
	}
	bool start = ( menuNow.buttons & CONT_START ) != 0;
	KeyboardAndMouse( menuNow, start );
	dcPad_t pad = padNow;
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

#ifdef DC_TDM
	// The left trigger: held to creep and to choose with the D-pad, a short
	// press without the D-pad jumps. Jumps are loud, none must slip in.
	static int pressed, jump;
	static bool left, used;
	const int now = Sys_Milliseconds();
	if ( pad.left > 64 ) {
		if ( !left ) {
			pressed = now;
			used = false;
		}
		used |= dpad != 0;
	} else if ( left && !used && now - pressed < 250 ) {
		jump = now + 150;
	}
	left = pad.left > 64;
	Button( J_BTN_LSHOULDER, now < jump );
	Button( J_BTN_RSHOULDER, now < tapObjectives );
#endif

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
#ifdef DC_TDM
		{ "JOY_TRIGGER2", "_attack" }, { "JOY_TRIGGER1", "_button5" },		// creep
		{ "JOY_BTN_LSHOULDER", "_moveup" },		// short press of the left trigger
		{ "JOY_BTN_RSHOULDER", "_impulse19" },	// objectives, from the pause menu
		{ "JOY_DPAD_UP", "_impulse41" },		// use
		{ "JOY_DPAD_DOWN", "_impulse23" },		// crouch
		{ "JOY_DPAD_LEFT", "_impulse45" }, { "JOY_DPAD_RIGHT", "_impulse46" },			// lean
		{ "JOY_BTN_LPADDLE1", "_impulse51" },	// left trigger and up: use item
		{ "JOY_BTN_LPADDLE2", "_impulse14" },	// next weapon
		{ "JOY_BTN_RPADDLE1", "_impulse48" }, { "JOY_BTN_RPADDLE2", "_impulse47" },	// choose item
		{ "c", "_impulse23" }, { "f", "_impulse41" }, { "TAB", "_impulse19" }, { "SPACE", "_moveup" },
#else
		{ "JOY_TRIGGER2", "_attack" }, { "JOY_TRIGGER1", "_moveup" },
		{ "JOY_DPAD_UP", "_impulse11" },		// flashlight
		{ "JOY_DPAD_DOWN", "_movedown" },
		{ "JOY_DPAD_LEFT", "_impulse13" },		// reload
		{ "JOY_DPAD_RIGHT", "_impulse14" },		// next weapon
		{ "JOY_BTN_LPADDLE1", "_impulse19" },	// left trigger and up: PDA
		{ "JOY_BTN_LPADDLE2", "_zoom" },
		{ "JOY_BTN_RPADDLE1", "_impulse15" },	// previous weapon
		{ "JOY_BTN_RPADDLE2", "_impulse0" },	// fists
#endif
	};
	for ( unsigned i = 0; i < sizeof( binds ) / sizeof( binds[0] ); i++ ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "bind %s \"%s\"\n", binds[i][0], binds[i][1] ) );
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "unbind F5\nunbind F9\nunbind F12\nunbind t\nunbind y\n"		// no quick saves, screenshots and chat
		"seta in_toggleCrouch 1\nseta joy_triggerThreshold 0.25\nseta joy_deadZone 0.15\n" );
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
	int num = 0;
	for ( int i = 0; i <= K_LAST_KEY; i++ ) {	// mouse buttons are keys here, too
		if ( keyDown[i] != keySeen[i] ) {
			keySeen[i] = keyDown[i];
			keyChanges[num++] = i;
		}
	}
	return num;
}

int Sys_ReturnKeyboardInputEvent( const int n, int &ch, bool &state ) {
	ch = keyChanges[n];
	state = keySeen[ch];
	return 1;
}

void Sys_EndKeyboardInputEvents( void ) {
}

int Sys_PollMouseInputEvents( void ) {
	const int now = Sys_Milliseconds();
	const bool stale = now - lastMousePoll > 500;	// moved in a menu or while loading
	lastMousePoll = now;
	int any = 0;
	for ( int i = 0; i < 3; i++ ) {
		mouseSeen[i] = stale ? 0 : mouseMoved[i];
		mouseMoved[i] = 0;
		any |= mouseSeen[i];
	}
	return any ? 3 : 0;
}

int Sys_ReturnMouseInputEvent( const int n, int &action, int &value ) {
	action = M_DELTAX + n;
	value = mouseSeen[n];
	return value != 0;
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
