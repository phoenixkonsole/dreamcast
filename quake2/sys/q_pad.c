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
/* once per picture: which buttons are down, and how many ms have passed */
void Q_Pad( int buttons, int ms )
{
	static int held[BUTTONS], layer, layerTime;     /* layer: 1 L is down, 2 and was used or is no longer short */
	int i, menu;
#ifndef Q_WINDOW
	if ( cls.key_dest == key_console && cls.state == ca_active )
		cls.key_dest = key_game;        /* nobody types here */
#endif
	menu = cls.key_dest == key_menu || cls.key_dest == key_console || cls.state != ca_active || cl.cinematictime > 0;
	buttons |= q_padTest;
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
			if ( held[i] )
				key( held[i], true );
			if ( layer )
				layer = 2;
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

/* the controllers of players 2 to 4: the same buttons, but nothing goes through the keys */
void Q_PadOther (int n, int buttons, float x, float y, int ms)
{
	static const struct { const char *name; int bit; } acts[] = { { "+forward", SPLIT_FORWARD }, { "+back", SPLIT_BACK }, { "+moveleft", SPLIT_LEFT },
		{ "+moveright", SPLIT_RIGHT }, { "+moveup", SPLIT_UP }, { "+movedown", SPLIT_DOWN }, { "+attack", SPLIT_ATTACK }, { "+use", SPLIT_USE } };
	static struct { const char *held[BUTTONS]; int layer, time, was; } pads[SPLITS];
	split_t *s = &splits[n];
	int i, k, away = cls.key_dest != key_game;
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
			if (map[i].button == PAD_START)
			{
				key (K_ESCAPE, true);
				key (K_ESCAPE, false);
				return;
			}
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
