/* The buttons of the controller. There are more actions than buttons, so L is a second layer: held
 * down, the other buttons do something else, and a short press of L alone takes the next weapon.
 * GPL-3.0-or-later. */
#include "../../engine/quake2/client/client.h"
#include "q_local.h"

#define TAP 350         /* ms: longer is not a short press */

static const struct { int button, game, second, menu; const char *does, *doesSecond; } map[] = {
#ifdef KINGPIN
	{ PAD_A, K_JOY1, K_JOY2, K_ENTER, "+use", "kp_yes" },
	{ PAD_B, K_JOY3, K_JOY4, K_ESCAPE, "kp_reload", "kp_no" },
	{ PAD_X, K_AUX1, K_AUX2, 0, "+moveup", "kp_order" },
	{ PAD_Y, K_AUX3, K_AUX4, 0, "+movedown", "kp_holster" },
	{ PAD_START, K_ESCAPE, K_ESCAPE, K_ESCAPE },
	{ PAD_UP, K_AUX5, K_AUX6, K_UPARROW, "+forward", "kp_attack" },
	{ PAD_DOWN, K_AUX7, K_AUX8, K_DOWNARROW, "+back", "kp_things" },
	{ PAD_LEFT, K_AUX9, K_AUX10, K_LEFTARROW, "+moveleft", "weapprev" },
	{ PAD_RIGHT, K_AUX11, K_AUX12, K_RIGHTARROW, "+moveright", "kp_light" },
	{ PAD_R, K_AUX13, K_AUX14, K_ENTER, "+attack", "+attack" },
#else
	{ PAD_A, K_JOY1, K_JOY2, K_ENTER, "invuse", "invuse" },
	{ PAD_B, K_JOY3, K_JOY4, K_ESCAPE, "invnext", "weapprev" },
	{ PAD_X, K_AUX1, K_AUX2, 0, "+moveup", "inven" },
	{ PAD_Y, K_AUX3, K_AUX4, 0, "+movedown", "cmd help" },
	{ PAD_START, K_ESCAPE, K_ESCAPE, K_ESCAPE },
	{ PAD_UP, K_AUX5, K_AUX6, K_UPARROW, "+forward", "+forward" },
	{ PAD_DOWN, K_AUX7, K_AUX8, K_DOWNARROW, "+back", "+back" },
	{ PAD_LEFT, K_AUX9, K_AUX10, K_LEFTARROW, "+moveleft", "invprev" },
	{ PAD_RIGHT, K_AUX11, K_AUX12, K_RIGHTARROW, "+moveright", "invnext" },
	{ PAD_R, K_AUX13, K_AUX14, K_ENTER, "+attack", "+attack" },
#endif
};
#define BUTTONS (int)( sizeof( map ) / sizeof( map[0] ) )
#define NEXT K_AUX15

/* the page "controls" of the menu */
const char *Q_PadLine( int i )
{
	static const char *const text[] = {
		"BUTTON ALONE          WITH L HELD",
		"Stick  look           look",
#ifdef KINGPIN
		"Up     forward        crew: attack",
		"Down   back           your things",
		"Left   step left      last weapon",
		"Right  step right     flashlight",
		"R      attack         attack",
		"A      use, open      talk nice, yes",
		"B      reload         talk rude, no",
		"X      jump           crew: stay/come",
		"Y      crouch         weapon away",
#else
		"D-pad  walk           choose item",
		"R      fire           fire",
		"A      use item       use item",
		"B      next item      last weapon",
		"X      jump           list of items",
		"Y      crouch         orders",
#endif
		"L      tap: next weapon",
		"Start  menu           menu",
		"",
		"In menus: A chooses, B goes back" };
	return i < (int)( sizeof( text ) / sizeof( text[0] ) ) ? text[i] : NULL;
}

int q_padTest;          /* buttons that the test script holds down */

static void key( int k, qboolean down ) { Key_Event( k, down, Sys_Milliseconds() ); }
void Q_PadInit( void )
{
	int i;
	for ( i = 0; i < BUTTONS; i++ )
	{
		if ( map[i].does )
		{
			Key_SetBinding( map[i].game, (char *)map[i].does );
			Key_SetBinding( map[i].second, (char *)map[i].doesSecond );
		}
	}
	Key_SetBinding( NEXT, "weapnext" );
}
void M_Menu_Main_f( void );
static int others;      /* what the other controllers press in the menu */
/* once per picture: which buttons are down, and how many ms have passed */
void Q_Pad( int buttons, int ms )
{
	static int held[BUTTONS], layer, layerTime;     /* layer: 1 L is down, 2 and was used or is no longer short */
	static int hold, next, block;
	int i, menu;
#ifndef Q_WINDOW
	if ( cls.key_dest == key_console && cls.state == ca_active )
		cls.key_dest = key_game;        /* nobody types here */
#endif
	menu = cls.key_dest == key_menu || cls.key_dest == key_console || cls.state != ca_active || cl.cinematictime > 0;
	buttons |= q_padTest | others;
	others = 0;
	block &= buttons;
	buttons &= ~block;
	if ( ( cls.state == ca_connecting || cls.state == ca_connected ) && !Com_ServerState() && ( buttons & ( PAD_B | PAD_START ) ) )
	{       /* a server that does not answer: nothing else would lead away from here */
		block = buttons;
		CL_Disconnect();
		SCR_EndLoadingPlaque();
		M_Menu_Main_f();
		return;
	}
	if ( cls.disable_screen || ( cls.state != ca_active && cls.state != ca_disconnected ) )
		buttons = 0;            /* a menu that opens while a level loads would leave the screen dark */
	if ( buttons & PAD_L )
	{
		if ( !layer )
		{
			layer = menu ? 2 : 1;
			layerTime = 0;
		}
		else if ( ( layerTime += ms ) > TAP )
			layer = 2;
	}
	for ( i = 0; i < BUTTONS; i++ )
	{
		int down = ( buttons & map[i].button ) != 0;
		if ( down && !held[i] )
		{
			held[i] = menu ? map[i].menu : layer ? map[i].second : map[i].game;
#ifndef Q_WINDOW
			if ( cls.key_dest == key_console && cls.state == ca_disconnected )
				held[i] = K_ESCAPE;     /* after an error: any button leads to the menu */
#endif
			hold = 0;
			next = 400;
			if ( held[i] )
				key( held[i], true );
			if ( layer )
				layer = 2;
		}
		else if ( down && cls.key_dest == key_menu && held[i] == map[i].menu && ( map[i].button & ( PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT ) ) )
		{       /* held down it goes on; numbers get faster, an address has many */
			if ( ( hold += ms ) >= next )
			{
				key( held[i], false );
				key( held[i], true );
				next = hold + ( hold > 1500 && ( map[i].button & ( PAD_LEFT | PAD_RIGHT ) ) ? 1 : 90 );
			}
		}
		else if ( !down && held[i] )
		{       /* the key it was, also if L was let go before */
			key( held[i], false );
			held[i] = 0;
		}
	}
	if ( layer && !( buttons & PAD_L ) )
	{
		if ( layer == 1 && !menu )
		{
			key( NEXT, true );
			key( NEXT, false );
		}
		layer = 0;
	}
}

/* The controllers of players 2 to 4: the same buttons, but in the game nothing goes through the keys.
 * The menu listens to all of them. */
void Q_PadOther (int n, int buttons, float x, float y, int ms)
{
	static const struct { const char *name; int bit; } acts[] = { { "+forward", SPLIT_FORWARD }, { "+back", SPLIT_BACK }, { "+moveleft", SPLIT_LEFT },
		{ "+moveright", SPLIT_RIGHT }, { "+moveup", SPLIT_UP }, { "+movedown", SPLIT_DOWN }, { "+attack", SPLIT_ATTACK }, { "+use", SPLIT_USE } };
	static struct { const char *held[BUTTONS]; int layer, time, was; } pads[SPLITS];
	split_t *s = &splits[n];
	static int was[SPLITS], fresh[SPLITS], wait[SPLITS];
	int i, k, away = cls.key_dest != key_game || cls.state != ca_active, all;
	all = buttons | ( y < -0.5f ? PAD_UP : y > 0.5f ? PAD_DOWN : 0 ) | ( x < -0.5f ? PAD_LEFT : x > 0.5f ? PAD_RIGHT : 0 );
	fresh[n] = ( fresh[n] | ( all & ~was[n] ) ) & all;      /* only what was pressed since the menu is there */
	if ( !away )
		fresh[n] &= PAD_START;
	was[n] = all;
	others |= fresh[n];
	wait[n] = away ? all : wait[n] & all;                   /* and the game waits until it was let go */
	buttons &= ~( wait[n] | PAD_START );
	s->lookX = away ? 0 : x;
	s->lookY = away ? 0 : y;
	s->act = 0;
	if (away)
		buttons = 0;
	if (buttons & PAD_L)
	{
		if (!pads[n].layer)
		{
			pads[n].layer = 1;
			pads[n].time = 0;
		}
		else if ((pads[n].time += ms) > TAP)
			pads[n].layer = 2;
	}
	for (i=0 ; i<BUTTONS ; i++)
	{
		int down = (buttons & map[i].button) != 0;
		const char *c;
		if (!down)
		{
			pads[n].held[i] = NULL;
			continue;
		}
		if (!pads[n].held[i])
		{
			c = pads[n].held[i] = pads[n].layer ? map[i].doesSecond : map[i].does;
			if (c && c[0] != '+')
				Split_Command (n, !strncmp (c, "cmd ", 4) ? c + 4 : c);
			if (pads[n].layer)
				pads[n].layer = 2;
		}
		c = pads[n].held[i];
		for (k=0 ; c && k<sizeof(acts)/sizeof(acts[0]) ; k++)
			if (!strcmp (c, acts[k].name))
				s->act |= acts[k].bit;
	}
	if (pads[n].layer && !(buttons & PAD_L))
	{
		if (pads[n].layer == 1 && !away)
			Split_Command (n, "weapnext");
		pads[n].layer = 0;
	}
}
