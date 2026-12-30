/* The buttons of the controller. There are more actions than buttons, so L is a second layer: held
 * down, the other buttons do something else, and a short press of L alone takes the next weapon.
 * GPL-3.0-or-later. */
#include "../../engine/rtcw/client/client.h"
#include "rt_local.h"
#include "rt_save.h"

#define TAP 350         /* ms: longer is not a short press */
#define HOLD 400        /* ms: then a direction held down in a menu goes on by itself ... */
#define AGAIN 110       /* ... this often */

/* in the menus: K_JOY2 is "back" (UI_PadKey), Start begins what is chosen, or closes the menu of the game */
static const struct { int button, game, second, menu; } map[] = {
	{ PAD_A, K_JOY1, K_JOY5, K_MOUSE1 },
	{ PAD_B, K_JOY2, K_JOY6, K_JOY2 },
	{ PAD_X, K_JOY3, K_JOY7, 0 },
	{ PAD_Y, K_JOY4, K_JOY8, 0 },
	{ PAD_UP, K_UPARROW, K_JOY9, K_UPARROW },
	{ PAD_DOWN, K_DOWNARROW, K_JOY10, K_DOWNARROW },
	{ PAD_LEFT, K_LEFTARROW, K_JOY11, K_LEFTARROW },
	{ PAD_RIGHT, K_RIGHTARROW, K_JOY12, K_RIGHTARROW },
	{ PAD_R, K_MOUSE1, K_JOY13, K_MOUSE1 },
	{ PAD_START, K_ESCAPE, K_ESCAPE, K_ESCAPE },
};
#define BUTTONS (int)( sizeof( map ) / sizeof( map[0] ) )
#define NEXT K_JOY14

/* What they do, in the order of map[]: alone and with L held down. The menu "Controls" shows the names. */
enum { USE, KICK, RELOAD, PREVIOUS, JUMP, ZOOM, CROUCH, ITEM, FORWARD, SPRINT, BACK, BOOK, LEFT, ITEM_PREVIOUS, RIGHT, ITEM_NEXT,
	FIRE, SECOND, LOOK_UP, LOOK_DOWN };
static const struct { const char *does, *name; } actions[] = {
	{ "+activate", "Use" }, { "+kick", "Kick" }, { "+reload", "Reload" }, { "weapprev", "Previous weapon" },
	{ "+moveup", "Jump" }, { "+zoom", "Binoculars" }, { "+movedown", "Crouch" }, { "+useitem", "Use item" },
	{ "+forward", "Forward" }, { "+forward;+sprint", "Sprint" }, { "+back", "Back" }, { "notebook", "Notebook" },
	{ "+moveleft", "Step left" }, { "itemprev", "Previous item" }, { "+moveright", "Step right" }, { "itemnext", "Next item" },
	{ "+attack", "Fire" }, { "weapalt", "Other mode of weapon" }, { "+lookup", "Look up" }, { "+lookdown", "Look down" },
};
enum { STANDARD, BUTTONS_MOVE, STICK_MOVES, LAYOUTS };
static const byte layouts[LAYOUTS][BUTTONS - 1][2] = {
	{ { USE, KICK }, { RELOAD, PREVIOUS }, { JUMP, ZOOM }, { CROUCH, ITEM },
	  { FORWARD, SPRINT }, { BACK, BOOK }, { LEFT, ITEM_PREVIOUS }, { RIGHT, ITEM_NEXT }, { FIRE, SECOND } },
	{ { BACK, BOOK }, { RIGHT, ITEM_NEXT }, { LEFT, ITEM_PREVIOUS }, { FORWARD, SPRINT },
	  { JUMP, ZOOM }, { CROUCH, ITEM }, { RELOAD, PREVIOUS }, { USE, KICK }, { FIRE, SECOND } },
	{ { USE, KICK }, { RELOAD, PREVIOUS }, { JUMP, ZOOM }, { CROUCH, ITEM },
	  { LOOK_UP, SPRINT }, { LOOK_DOWN, BOOK }, { LEFT, ITEM_PREVIOUS }, { RIGHT, ITEM_NEXT }, { FIRE, SECOND } },
};
static cvar_t *layout, *invert;

int rt_padTest;         /* buttons that the test script holds down */

static void key( int k, int down ) { Com_QueueEvent( 0, SE_KEY, k, down, 0, NULL ); }

static void bindAll( void ) {
	int i, k, n = layout->integer < 0 || layout->integer >= LAYOUTS ? STANDARD : layout->integer;
	layout->modified = invert->modified = qfalse;
	for ( i = 0; i < BUTTONS - 1; i++ ) {
		for ( k = 0; k < 2; k++ ) {
			int a = layouts[n][i][k];
			Cvar_Set( va( "rt_key%d%c", i, 'a' + k ), actions[a].name );
			if ( invert->integer && ( a == LOOK_UP || a == LOOK_DOWN ) ) {
				a ^= LOOK_UP ^ LOOK_DOWN;
			}
			Key_SetBinding( k ? map[i].second : map[i].game, actions[a].does );
		}
	}
	Cvar_Set( "rt_keystick", n == STICK_MOVES ? "Walk and turn" : "Look around" );
	Key_SetBinding( NEXT, "weapnext" );
	Key_SetBinding( K_MOUSE2, "weapnext" );
	Key_SetBinding( K_MWHEELUP, "weapprev" );
	Key_SetBinding( K_MWHEELDOWN, "weapnext" );
}

/* The stick up and down, -1 to 1: returns how far to look down. */
float RT_PadStick( float down, int menu ) {
	int walk = !menu && layout->integer == STICK_MOVES;
	static int was;
	if ( walk || was ) {
		was = walk ? (int)( down * 508 ) : 0;           /* j_forward is -1/4 */
		Com_QueueEvent( 0, SE_JOYSTICK_AXIS, j_forward_axis->integer, was, 0, NULL );
	}
	return walk ? 0 : !menu && invert->integer ? -down : down;
}

/* ---- what the menus change stays on the memory card */
static const struct { const char *name, *normal; } kept[] = {     /* normal: the title does not know those of the game itself */
	{ "rt_layout" }, { "rt_invert" }, { "rt_aimhelp", "1" }, { "sensitivity" }, { "cl_run" }, { "s_volume" }, { "s_musicvolume" }, { "r_dynamiclight" },
	{ "r_fastsky" }, { "r_gamma" }, { "cg_autoswitch", "2" }, { "cg_markTime", "20000" }, { "cg_brassTime", "1250" },
	{ "cg_coronafardist", "1536" }, { "cg_wolfparticles", "1" }, { "cg_particleDist", "1024" }, { "cg_cursorHints", "1" },
	{ "cg_drawCrosshair", "4" }, { "cg_crosshairSize", "24" }, { "cg_crosshairAlpha", "0.5" }, { "cg_hudAlpha", "0.8" },
	{ "cg_viewsize", "100" },
};
#define KEPT (int)( sizeof( kept ) / sizeof( kept[0] ) )
#define SETTINGS RT_HOMEPATH "/main/save/" RT_SETTINGS
static char known[KEPT][24];

/* whether one is different. One that nobody knew before is no change of the player. */
static qboolean settingsLook( void ) {
	qboolean changed = qfalse;
	int i;
	for ( i = 0; i < KEPT; i++ ) {
		const char *v = Cvar_VariableString( kept[i].name );
		changed |= known[i][0] && strncmp( known[i], v, sizeof( known[i] ) - 1 );
		Q_strncpyz( known[i], v, sizeof( known[i] ) );
	}
	return changed;
}
static void settingsRead( void ) {
	char line[128], name[64], value[64];
	FILE *f;
	int i;
	if ( RT_SaveOpen( SETTINGS, "rb", &f ) && f ) {
		while ( fgets( line, sizeof( line ), f ) ) {
			for ( i = 0; sscanf( line, "%63s %63s", name, value ) == 2 && i < KEPT; i++ ) {
				if ( !strcmp( name, kept[i].name ) ) {
					Cvar_Set( name, value );
				}
			}
		}
		fclose( f );
		printf( "[RT] settings from the memory card\n" );
	}
	for ( i = 0; i < KEPT; i++ ) {
		if ( kept[i].normal ) {
			Cvar_Get( kept[i].name, kept[i].normal, CVAR_ARCHIVE );
		}
	}
	settingsLook();
}
static void settingsWrite( void ) {
	FILE *f;
	int i;
	if ( settingsLook() && RT_SaveOpen( SETTINGS, "wb", &f ) && f ) {
		for ( i = 0; i < KEPT; i++ ) {
			if ( known[i][0] ) {
				fprintf( f, "%s %s\n", kept[i].name, known[i] );
			}
		}
		fclose( f );
	}
}
static void defaults( void ) {
	int i;
	for ( i = 0; i < KEPT; i++ ) {
		if ( Cvar_VariableString( kept[i].name )[0] ) {
			Cvar_Reset( kept[i].name );
		}
	}
}

void RT_PadInit( void ) {
	static qboolean once;
	layout = Cvar_Get( "rt_layout", "0", CVAR_ARCHIVE );
	invert = Cvar_Get( "rt_invert", "0", CVAR_ARCHIVE );
	if ( !once ) {
		once = qtrue;
		Cmd_AddCommand( "rt_defaults", defaults );
		settingsRead();
	}
	bindAll();
}
/* once per picture: which buttons are down, and how many ms have passed */
void RT_Pad( int buttons, int ms ) {
	static int held[BUTTONS], layer, layerTime;     /* layer: 1 L is down, 2 and was used or is no longer short */
	static int repeat, wasMenu, idle;            /* repeat: ms until a direction held in a menu goes on */
	int i, menu = Key_GetCatcher() != 0;
	if ( layout->modified || invert->modified ) {
		bindAll();
	}
	RT_Auto( ms );
	buttons |= rt_padTest;
	idle = buttons ? 0 : idle + ms;
	if ( menu && !wasMenu ) {
		settingsLook();
	} else if ( wasMenu && ( !menu || ( idle >= 1500 && idle - ms < 1500 ) ) ) {
		settingsWrite();
	}
	wasMenu = menu;
	if ( buttons & PAD_L ) {
		if ( !layer ) {
			layer = menu ? 2 : 1;
			layerTime = 0;
		} else if ( ( layerTime += ms ) > TAP ) {
			layer = 2;
		}
	}
	for ( i = 0; i < BUTTONS; i++ ) {
		int down = ( buttons & map[i].button ) != 0;
		if ( down && !held[i] ) {
			repeat = HOLD;
			held[i] = menu ? map[i].menu : layer ? map[i].second : map[i].game;
			if ( map[i].button == PAD_START && Key_GetCatcher() & KEYCATCH_UI && clc.state < CA_CONNECTED ) {
				held[i] = K_MOUSE1;                     /* the title: "press Start" */
			} else if ( map[i].button == PAD_B && menu && !( Key_GetCatcher() & KEYCATCH_UI ) ) {
				held[i] = K_ESCAPE;
			}
			if ( held[i] ) {
				key( held[i], qtrue );
			}
			if ( layer ) {
				layer = 2;
			}
		} else if ( down && menu && held[i] == map[i].menu && map[i].button & ( PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT ) ) {
			if ( ( repeat -= ms ) <= 0 ) {
				repeat = AGAIN;
				key( held[i], qtrue );
			}
		} else if ( !down && held[i] ) {            /* the key it was, also if L was let go before */
			key( held[i], qfalse );
			held[i] = 0;
		}
	}
	if ( layer && !( buttons & PAD_L ) ) {
		if ( layer == 1 && !menu ) {
			key( NEXT, qtrue );
			key( NEXT, qfalse );
		}
		layer = 0;
	}
}
