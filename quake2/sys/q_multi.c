/* The menu for several players: at this console, and through a network. GPL-2.0-or-later. */
#include "../../engine/quake2/client/client.h"
#include "../../engine/quake2/client/qmenu.h"
#include "q_split.h"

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
static const char *counts[] = { "1", "2", "3", "4", 0 }, *rules[] = { "deathmatch", "cooperative", 0 }, *yesno[] = { "no", "yes", 0 };
static const char *skills[] = { "easy", "medium", "hard", 0 };
static const char *frags[] = { "none", "5", "10", "20", "30", 0 }, *minutes[] = { "none", "5", "10", "20", 0 };

/* ---- a game of our own */
enum { L_PLAYERS, L_RULES, L_MAP, L_SKILL, L_FRAGS, L_TIME, L_NET, L_NAME, L_LOOK, L_COUNT };
static menuframework_s menu, join;
static menulist_s list[L_COUNT];
static menuaction_s start, find;
static const struct { const char *name; const char **values; int first; } lines[L_COUNT] = {
	{ "players here", counts, 1 }, { "rules", rules, 0 }, { "level", (const char **)mapNames, 0 }, { "enemies", skills, 1 }, { "frag limit", frags, 2 },
	{ "time limit", minutes, 0 }, { "network game", yesno, 0 }, { "your name", names, 0 }, { "your look", lookNames, 0 } };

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
	Cvar_SetValue ("net_game", net);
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
	find.generic.name = "find a game in the network";
	find.generic.callback = Find;
	Menu_AddItem (&menu, &start);
	Menu_AddItem (&menu, &find);
	M_PushMenu (Draw, Key);
}

/* ---- the games of others */
#define GAMES 5
static struct { netadr_t adr; char text[40]; } games[GAMES];
static int ngames, asked;
static menuaction_s game[GAMES], again, dial;
static menulist_s part[4];
static const char *numbers[257];
void M_AddToServerList (netadr_t adr, char *info)
{
	int i, n = 0;
	for (i=0 ; i<ngames ; i++)
		if (NET_CompareAdr (adr, games[i].adr))
			break;
	if (i == GAMES)
		return;
	games[i].adr = adr;
	while (*info == ' ')
		info++;
	for ( ; *info && n < 39 ; info++)
		if (*info >= ' ' && (*info != ' ' || (n && games[i].text[n-1] != ' ')))
			games[i].text[n++] = *info;
	games[i].text[n] = 0;
	game[i].generic.name = games[i].text;
	if (i == ngames)
		ngames++;
}
static void Connect (const char *to)
{
	Cvar_SetValue ("net_game", 1);
	Cvar_SetValue ("split", 1);
	M_ForceMenuOff ();
	Cbuf_AddText (va("connect %s\n", to));
}
static void Go (void *self)
{
	int i = (menuaction_s *)self - game;
	if (i < ngames)
		Connect (NET_AdrToString (games[i].adr));
}
static void Dial (void *none)
{
	char to[32];
	sprintf (to, "%d.%d.%d.%d", part[0].curvalue, part[1].curvalue, part[2].curvalue, part[3].curvalue);
	Cvar_FullSet ("net_last", to, CVAR_ARCHIVE);
	Connect (to);
}
static void Ask (void *none)
{
	Cvar_SetValue ("net_game", 1);
	if (none)
		ngames = 0;
	asked = cls.realtime;
	CL_PingServers_f ();
}
static void DrawJoin (void)
{
	int i, y = viddef.height/2 - 76;
	if (cls.realtime - asked > 2000)        /* the line may have come up only now */
		Ask (NULL);
#ifdef KINGPIN
	if (!Com_ServerState ())
		re.DrawStretchPic (0, 0, viddef.width, viddef.height, "backround");
	re.DrawFill (30, 36, viddef.width - 60, 170, 0);
#else
	if (cls.state == ca_disconnected)
		re.DrawStretchPic (0, 0, viddef.width, viddef.height, "conback");
	re.DrawFill (20, 36, viddef.width - 40, 170, 0);
#endif
	Menu_DrawString (viddef.width/2 - 118, y, NET_Line ());
	for (i=0 ; i<GAMES ; i++)
		if (i >= ngames)
			game[i].generic.name = i || ngames ? "-" : "looking for games ...";
	Menu_AdjustCursor (&join, 1);
	Menu_Draw (&join);
}
static const char *KeyJoin (int key) { return Default_MenuKey (&join, key); }
static void Find (void *none)
{
	static char digits[256][4];
	static const char *const said[4] = { "address", ".", ".", "." };
	int i, ip[4] = { 192, 168, 0, 1 };
	Me (NULL);
	if (Com_ServerState () || cls.state != ca_disconnected)
	{
		SV_Shutdown ("The game is over\n", false);
		CL_Disconnect ();
		SCR_EndLoadingPlaque ();
	}
	sscanf (Cvar_VariableString ("net_last"), "%d.%d.%d.%d", &ip[0], &ip[1], &ip[2], &ip[3]);
	for (i=0 ; i<256 ; i++)
	{
		sprintf (digits[i], "%d", i);
		numbers[i] = digits[i];
	}
	join.x = viddef.width / 2 - 118;
	join.y = viddef.height / 2 - 60;
	join.nitems = 0;
	for (i=0 ; i<GAMES ; i++)
	{
		game[i].generic.type = MTYPE_ACTION;
		game[i].generic.flags = QMF_LEFT_JUSTIFY;
		game[i].generic.y = i * 10;
		game[i].generic.callback = Go;
		Menu_AddItem (&join, &game[i]);
	}
	again.generic.type = dial.generic.type = MTYPE_ACTION;
	again.generic.flags = dial.generic.flags = QMF_LEFT_JUSTIFY;
	again.generic.y = 58;
	again.generic.name = "search again";
	again.generic.callback = Ask;
	Menu_AddItem (&join, &again);
	for (i=0 ; i<4 ; i++)
	{
		part[i].generic.type = MTYPE_SPINCONTROL;
		part[i].generic.x = 80;
		part[i].generic.y = 76 + i * 10;
		part[i].generic.name = said[i];
		part[i].itemnames = numbers;
		part[i].curvalue = ip[i] & 255;
		Menu_AddItem (&join, &part[i]);
	}
	dial.generic.y = 118;
	dial.generic.name = "connect to this address";
	dial.generic.callback = Dial;
	Menu_AddItem (&join, &dial);
	Ask (&again);
	M_PushMenu (DrawJoin, KeyJoin);
}
