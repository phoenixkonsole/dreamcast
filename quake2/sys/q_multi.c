/* The menu for several players: at this console, and through a network. GPL-2.0-or-later. */
#include "../../engine/quake2/client/client.h"
#include "../../engine/quake2/client/qmenu.h"
#include "q_split.h"
#include <ctype.h>

void M_PushMenu (void (*draw) (void), const char *(*key) (int k));
const char *Default_MenuKey (menuframework_s *m, int key);
void M_ForceMenuOff (void);
void M_Print (int cx, int cy, char *str);
const char *NET_Line (void);
int FS_LoadFile (char *path, void **buffer);

#ifdef KINGPIN
static const char *const maps[] = { "sr1", "sr2", "sr3", "sewer" };
static const char *const mapNames[] = { "Skidrow 1", "Skidrow 2", "Skidrow 3", "Sewer", 0 };
static const char *looks[] = { "thug/1", "thug/2", "thug/3", "runt/1", "runt/2", "runt/3", "bitch/1", "bitch/2", "bitch/3", 0 };
static const char *lookNames[] = { "Thug 1", "Thug 2", "Thug 3", "Runt 1", "Runt 2", "Runt 3", "Lady 1", "Lady 2", "Lady 3", 0 };
#else
static const char *const maps[] = { "demo1", "demo2", "demo3" };
static const char *const mapNames[] = { "Outer Base", "Installation", "Comm Center", 0 };
static const char *looks[] = { "male/grunt", "male/cipher", "male/claymore", "male/flak", "male/major", "male/viper", "female/athena", "female/brianna", "female/cobalt", "female/jungle", 0 };
static const char *lookNames[] = { "Grunt", "Cipher", "Claymore", "Flak", "Major", "Viper", "Athena", "Brianna", "Cobalt", "Jungle", 0 };
#endif
static const char *names[] = { "Player 1", "Ace", "Bishop", "Blaze", "Cobra", "Doc", "Echo", "Fox", "Ghost", "Hawk", "Joker", "Raven", "Tank", 0 };
static const char *counts[] = { "1", "2", "3", "4", 0 }, *rules[] = { "deathmatch", "cooperative", 0 }, *nets[] = { "no", "this network", "internet", 0 };
static const char *skills[] = { "easy", "medium", "hard", 0 };
static const char *frags[] = { "none", "5", "10", "20", "30", 0 }, *minutes[] = { "none", "5", "10", "20", 0 };

/* ---- a game of our own */
enum { L_PLAYERS, L_RULES, L_MAP, L_SKILL, L_FRAGS, L_TIME, L_NET, L_NAME, L_LOOK, L_COUNT };
static menuframework_s menu, join;
static menulist_s list[L_COUNT];
static menuaction_s start, find;
static const struct { const char *name; const char **values; int first; } lines[L_COUNT] = {
	{ "players here", counts, 1 }, { "rules", rules, 0 }, { "level", (const char **)mapNames, 0 }, { "enemies", skills, 1 }, { "frag limit", frags, 2 },
	{ "time limit", minutes, 0 }, { "network game", nets, 0 }, { "your name", names, 0 }, { "your look", lookNames, 0 } };

static int Index (const char **of, const char *what)
{
	int i;
	for (i=0 ; of[i] ; i++)
		if (!strcmp (of[i], what))
			return i;
	return 0;
}
static void Me (void *none)
{
	Cvar_Set ("name", (char *)names[list[L_NAME].curvalue]);
	Cvar_Set ("skin", (char *)looks[list[L_LOOK].curvalue]);
}
static void Start (void *none)
{
	int here = list[L_PLAYERS].curvalue + 1, net = list[L_NET].curvalue, fight = !list[L_RULES].curvalue;
	Me (NULL);
	Cvar_SetValue ("deathmatch", fight);
	Cvar_SetValue ("coop", !fight);
	Cvar_SetValue ("skill", list[L_SKILL].curvalue);
	Cvar_SetValue ("maxclients", fight ? (net ? 8 : here > 2 ? here : 2) : net ? 4 : here > 2 ? here : 2);
	Cvar_SetValue ("split", here);
	Cvar_SetValue ("net_game", net > 0);
	Cvar_SetValue ("public", net == 2);
	Cvar_Set ("hostname", (char *)names[list[L_NAME].curvalue]);
	Cvar_SetValue ("fraglimit", atoi (frags[list[L_FRAGS].curvalue]));
	Cvar_SetValue ("timelimit", atoi (minutes[list[L_TIME].curvalue]));
	Cvar_SetValue ("dmflags", 16 + 32);     /* things act at once, the level stays */
	cl.servercount = -1;
	M_ForceMenuOff ();
	Cbuf_AddText (va("loading ; killserver ; wait ; map %s\n", maps[list[L_MAP].curvalue]));
	cls.key_dest = key_game;
}
static void Find (void *none);
/* the more important one of two lines */
static const char *Said (void)
{
	const char *line = Online_Line ();
	return line[0] ? line : NET_Line ();
}
static void Draw (void)
{
#ifndef KINGPIN
	int w, h;
	re.DrawGetPicSize (&w, &h, "m_banner_multiplayer");
	re.DrawPic (viddef.width/2 - w/2, viddef.height/2 - 110, "m_banner_multiplayer");
#else
	if (!Com_ServerState ())
		re.DrawStretchPic (0, 0, viddef.width, viddef.height, "backround");
	re.DrawFill (30, 36, viddef.width - 60, 170, 0);
	Menu_DrawString (viddef.width/2 - 44, 44, "MULTIPLAYER");
#endif
	list[L_SKILL].generic.flags = list[L_RULES].curvalue ? 0 : QMF_GRAYED;
	list[L_FRAGS].generic.flags = list[L_TIME].generic.flags = list[L_RULES].curvalue ? QMF_GRAYED : 0;
	Menu_AdjustCursor (&menu, 1);
	Menu_Draw (&menu);
	if (list[L_NET].curvalue == 2)
	{
		if (!Com_ServerState () && !Cvar_VariableValue ("net_game"))
		{	/* the line needs its time; meanwhile the rest can be chosen */
			Cvar_SetValue ("net_game", 1);
			NET_Config (true);
		}
		Menu_DrawString (viddef.width/2 - 4*strlen (Said ()), menu.y + 158, (char *)Said ());
	}
}
static const char *Key (int key)
{
	const char *s = Default_MenuKey (&menu, key);
	Me (NULL);
	return s;
}
void M_Menu_Multiplayer_f (void)
{
	int i, y = 0;
	menu.x = viddef.width / 2;
	menu.y = viddef.height / 2 - 60;
	menu.nitems = 0;
	for (i=0 ; i<L_COUNT ; i++)
	{
		list[i].generic.type = MTYPE_SPINCONTROL;
		list[i].generic.name = lines[i].name;
		list[i].generic.y = y += i == L_NET || i == L_NAME ? 14 : 10;
		if (!list[i].itemnames)
			list[i].curvalue = lines[i].first;
		list[i].itemnames = lines[i].values;
		Menu_AddItem (&menu, &list[i]);
	}
	list[L_NAME].curvalue = Index (names, Cvar_VariableString ("name"));
	list[L_LOOK].curvalue = Index (looks, Cvar_VariableString ("skin"));
	start.generic.type = find.generic.type = MTYPE_ACTION;
	start.generic.flags = find.generic.flags = QMF_LEFT_JUSTIFY;
	start.generic.x = find.generic.x = -84;
	start.generic.y = y + 16;
	start.generic.name = "start this game";
	start.generic.callback = Start;
	find.generic.y = y + 28;
	find.generic.name = "find a game";
	find.generic.callback = Find;
	Menu_AddItem (&menu, &start);
	Menu_AddItem (&menu, &find);
	M_PushMenu (Draw, Key);
}

/* ---- the games of others */
#define GAMES 9
static struct { netadr_t adr; char text[40]; qboolean here; int players; } games[GAMES];
static int ngames, asked;
static menuaction_s game[GAMES], again, other, dial;
static menulist_s part[5];
static const char *numbers[257], *ports[101];
/* "            name    level  1/ 8" */
void M_AddToServerList (netadr_t adr, char *info)
{
	char name[17], map[MAX_QPATH], *p, *end;
	int i, n, now, most;
	if (!(p = strchr (info, '/')))
		return;                         /* "wrong version" */
	for (end = p ; end > info && isdigit (end[-1]) ; end--) ;
	for ( ; end > info && end[-1] == ' ' ; end--) ;
	if (end == info || sscanf (end, "%d/%d", &now, &most) != 2)
		return;
	for (p = end ; p > info && p[-1] != ' ' ; p--) ;
	Com_sprintf (map, sizeof(map), "%.*s", (int)(end - p), p);
	while (*info == ' ')
		info++;
	for (n=0 ; info < p && n < 16 ; info++)
		if (*info >= ' ' && *info < 127)
			name[n++] = *info;
	while (n && name[n-1] == ' ')
		n--;
	name[n] = 0;
	for (i=0 ; i<ngames && !NET_CompareAdr (adr, games[i].adr) ; i++) ;
	if (i == GAMES)
	{	/* a game that is not on this disc makes room for one that is */
		for (i=0 ; i<GAMES && games[i].here ; i++) ;
		if (i == GAMES || FS_LoadFile (va("maps/%s.bsp", map), NULL) <= 0)
			return;
	}
	else if (i == ngames)
		ngames++;
	games[i].adr = adr;
	games[i].here = FS_LoadFile (va("maps/%s.bsp", map), NULL) > 0;
	games[i].players = now;
	n = cls.realtime - asked;
	Com_sprintf (games[i].text, sizeof(games[i].text), "%-16.16s %-8.8s %2d/%-2d %3d", name[0] ? name : "?", map, now, most, n < 999 ? n : 999);
}
static void Connect (const char *to)
{
	Cvar_SetValue ("net_game", 1);
	Cvar_SetValue ("public", 0);
	Cvar_SetValue ("split", 1);
	M_ForceMenuOff ();
	Cbuf_AddText (va("connect %s\n", to));
}
static void Go (void *self)
{
	int i = (menuaction_s *)self - game;
	if (i < ngames && games[i].here)
		Connect (NET_AdrToString (games[i].adr));
}
static void Ask (void *none)
{
	Cvar_SetValue ("net_game", 1);
	if (none)
		ngames = 0;
	asked = cls.realtime;
	CL_PingServers_f ();
}
static void Back (void)
{
#ifdef KINGPIN
	if (!Com_ServerState ())
		re.DrawStretchPic (0, 0, viddef.width, viddef.height, "backround");
#else
	if (cls.state == ca_disconnected)
		re.DrawStretchPic (0, 0, viddef.width, viddef.height, "conback");
#endif
	re.DrawFill (8, 36, viddef.width - 16, 176, 0);
}
static void DrawJoin (void)
{
	int i, x = join.x - 16, y = viddef.height/2 - 80;
	if (cls.realtime - asked > 2000)        /* the line may have come up only now */
		Ask (NULL);
	Back ();
	Menu_DrawString (x, y, (char *)NET_Line ());
	Menu_DrawString (x, y + 10, (char *)Online_Line ());
	Menu_DrawStringDark (x, y + 24, "Name             Level     Who   Ping");
	for (i=0 ; i<GAMES ; i++)
	{
		game[i].generic.name = i < ngames ? games[i].text : i || ngames ? "" : "looking for games ...";
		game[i].generic.flags = QMF_LEFT_JUSTIFY | (i < ngames && !games[i].here ? QMF_GRAYED : 0);
	}
	Menu_AdjustCursor (&join, 1);
	Menu_Draw (&join);
	i = join.cursor;
	if (i < ngames && !games[i].here)
		Menu_DrawStringDark (x, y + 158, "This level is not on this disc");
}
static const char *KeyJoin (int key) { return Default_MenuKey (&join, key); }

/* an address by hand */
static menuframework_s address;
static void Dial (void *none)
{
	char to[32];
	sprintf (to, "%d.%d.%d.%d:%d", part[0].curvalue, part[1].curvalue, part[2].curvalue, part[3].curvalue, 27900 + part[4].curvalue);
	Cvar_FullSet ("net_last", to, CVAR_ARCHIVE);
	Connect (to);
}
static void DrawAddress (void)
{
	Back ();
	Menu_DrawString (address.x, viddef.height/2 - 76, (char *)NET_Line ());
	Menu_AdjustCursor (&address, 1);
	Menu_Draw (&address);
}
static const char *KeyAddress (int key) { return Default_MenuKey (&address, key); }
static void Other (void *none)
{
	static char digits[256][4], places[100][6];
	static const char *const said[5] = { "address", ".", ".", ".", "port" };
	int i, ip[5] = { 192, 168, 0, 1, PORT_SERVER };
	sscanf (Cvar_VariableString ("net_last"), "%d.%d.%d.%d:%d", &ip[0], &ip[1], &ip[2], &ip[3], &ip[4]);
	for (i=0 ; i<256 ; i++)
	{
		sprintf (digits[i], "%d", i);
		numbers[i] = digits[i];
	}
	for (i=0 ; i<100 ; i++)
	{
		sprintf (places[i], "%d", 27900 + i);
		ports[i] = places[i];
	}
	address.x = viddef.width / 2 - 118;
	address.y = viddef.height / 2 - 40;
	address.nitems = address.cursor = 0;
	for (i=0 ; i<5 ; i++)
	{
		part[i].generic.type = MTYPE_SPINCONTROL;
		part[i].generic.x = 80;
		part[i].generic.y = i * 12;
		part[i].generic.name = said[i];
		part[i].itemnames = i < 4 ? numbers : ports;
		part[i].curvalue = i < 4 ? ip[i] & 255 : ip[4] >= 27900 && ip[4] < 28000 ? ip[4] - 27900 : 10;
		Menu_AddItem (&address, &part[i]);
	}
	dial.generic.type = MTYPE_ACTION;
	dial.generic.flags = QMF_LEFT_JUSTIFY;
	dial.generic.y = 72;
	dial.generic.name = "connect to this address";
	dial.generic.callback = Dial;
	Menu_AddItem (&address, &dial);
	M_PushMenu (DrawAddress, KeyAddress);
}
static void Find (void *none)
{
	int i;
	Me (NULL);
	if (Com_ServerState () || cls.state != ca_disconnected)
	{
		SV_Shutdown ("The game is over\n", false);
		CL_Disconnect ();
		SCR_EndLoadingPlaque ();
	}
	join.x = viddef.width / 2 - 136;
	join.y = viddef.height / 2 - 44;
	join.nitems = 0;
	for (i=0 ; i<GAMES ; i++)
	{
		game[i].generic.type = MTYPE_ACTION;
		game[i].generic.flags = QMF_LEFT_JUSTIFY;
		game[i].generic.y = i * 10;
		game[i].generic.callback = Go;
		Menu_AddItem (&join, &game[i]);
	}
	again.generic.type = other.generic.type = MTYPE_ACTION;
	again.generic.flags = other.generic.flags = QMF_LEFT_JUSTIFY;
	again.generic.y = 96;
	again.generic.name = "search again";
	again.generic.callback = Ask;
	Menu_AddItem (&join, &again);
	other.generic.y = 108;
	other.generic.name = "enter an address";
	other.generic.callback = Other;
	Menu_AddItem (&join, &other);
	Ask (&again);
	M_PushMenu (DrawJoin, KeyJoin);
}
