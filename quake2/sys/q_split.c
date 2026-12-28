/* Players 2 to 4 at one console: clients of the server without a network in between. GPL-2.0-or-later. */
#include "../../engine/quake2/server/server.h"
#include "q_split.h"

split_t splits[SPLITS];
static cvar_t *split, *net_game;

void Split_Init (void)
{
	split = Cvar_Get ("split", "1", CVAR_LATCH);
	net_game = Cvar_Get ("net_game", "0", 0);
}
int Split_Count (void)
{
	int i, n = 1;
	if (!split || split->value < 2 || !svs.clients || sv.state != ss_game)
		return 1;
	for (i=1 ; i<SPLITS && i<maxclients->value ; i++)
		if (svs.clients[i].split && svs.clients[i].state == cs_spawned)
			n = i + 1;
	return n;
}
qboolean Split_Alone (void) { return split && split->value > 1 && !net_game->value && svs.clients; }
int Split_Rules (void) { return Cvar_VariableValue ("deathmatch") ? 1 : Cvar_VariableValue ("coop") ? 2 : 0; }
void Split_Reserve (void)
{
	int i;
	memset (splits, 0, sizeof(splits));
	for (i=1 ; i<SPLITS && i<split->value && i<maxclients->value ; i++)
		svs.clients[i].split = true;
}
void SV_UserinfoChanged (client_t *cl);

static void Connect (int n)
{
#ifdef KINGPIN
	static const char *skin[SPLITS] = { "thug/1", "runt/2", "thug/3", "bitch/4" };
#else
	static const char *skin[SPLITS] = { "male/grunt", "female/athena", "male/cipher", "female/jungle" };
#endif
	client_t *c = &svs.clients[n];
	netadr_t none;
	memset (&none, 0, sizeof(none));
	memset (c, 0, sizeof(*c));
	c->split = true;
	c->edict = EDICT_NUM(n+1);
	c->edict->s.number = n+1;
	Com_sprintf (c->userinfo, sizeof(c->userinfo), "\\name\\Player %d\\skin\\%s\\hand\\2\\fov\\90\\ip\\loopback", n+1, skin[n]);
	Netchan_Setup (NS_SERVER, &c->netchan, none, 0);
	SZ_Init (&c->datagram, c->datagram_buf, sizeof(c->datagram_buf));
	c->datagram.allowoverflow = true;
	ge->ClientConnect (c->edict, c->userinfo);
	SV_UserinfoChanged (c);
	c->state = cs_connected;
}
static void Begin (int n)
{
	client_t *c = &svs.clients[n];
	split_t *s = &splits[n];
	memset (s, 0, sizeof(*s));
	c->edict = EDICT_NUM(n+1);
	c->edict->s.number = n+1;
	c->state = cs_spawned;
	ge->ClientBegin (c->edict);
	s->ps = s->old = c->edict->client->ps;
	s->now = s->ps.pmove;
}
static short Turn (float a) { return ANGLE2SHORT(a); }
void Split_Think (int msec)
{
	int i, k;
	float look, up;
	if (!split || split->value < 2 || sv.state != ss_game || svs.clients[0].state != cs_spawned)
		return;
	look = Cvar_VariableValue ("look_x") * msec * 0.001f;
	up = Cvar_VariableValue ("look_y") * msec * 0.001f * (Cvar_VariableValue ("look_invert") ? -1 : 1);
	for (i=1 ; i<SPLITS && i<maxclients->value ; i++)
	{
		client_t *c = &svs.clients[i];
		split_t *s = &splits[i];
		usercmd_t cmd;
		float speed, pitch;
		if (!c->split)
			continue;
		if (c->state == cs_free || c->state == cs_zombie)
			Connect (i);
		if (c->state == cs_connected)
			Begin (i);
		c->lastmessage = svs.realtime;
		if (sv_paused->value)
			continue;
		s->angles[YAW] -= s->lookX * look;
		s->angles[PITCH] += s->lookY * up;
		pitch = SHORT2ANGLE(c->edict->client->ps.pmove.delta_angles[PITCH]);
		if (pitch > 180)
			pitch -= 360;
		if (s->angles[PITCH] + pitch > 89)
			s->angles[PITCH] = 89 - pitch;
		if (s->angles[PITCH] + pitch < -89)
			s->angles[PITCH] = -89 - pitch;
		memset (&cmd, 0, sizeof(cmd));
		cmd.msec = msec > 100 ? 100 : msec;
		for (k=0 ; k<3 ; k++)
			cmd.angles[k] = Turn (s->angles[k]);
		speed = Cvar_VariableValue ("cl_run") ? 400 : 200;
		cmd.forwardmove = speed * (!!(s->act & SPLIT_FORWARD) - !!(s->act & SPLIT_BACK));
		cmd.sidemove = speed * (!!(s->act & SPLIT_RIGHT) - !!(s->act & SPLIT_LEFT));
		cmd.upmove = speed * (!!(s->act & SPLIT_UP) - !!(s->act & SPLIT_DOWN));
		cmd.buttons = (s->act & SPLIT_ATTACK ? BUTTON_ATTACK : 0) | (s->act & SPLIT_USE ? BUTTON_USE : 0) | (s->act ? BUTTON_ANY : 0);
		cmd.lightlevel = 128;
		ge->ClientThink (c->edict, &cmd);
		s->now = c->edict->client->ps.pmove;
	}
}
void Split_Sent (int n)
{
	client_t *c = &svs.clients[n];
	split_t *s = &splits[n];
	SZ_Clear (&c->netchan.message);
	SZ_Clear (&c->datagram);
	if (c->state != cs_spawned || !c->edict->client)
		return;
	s->old = s->ps;
	s->ps = c->edict->client->ps;
}
static void Text (char *to, int size, const byte *from, int n)
{
	int i;
	for (i=0 ; i<n && i<size-1 && from[i] ; i++)
		to[i] = from[i];
	to[i] = 0;
}
/* what the game sends to one player alone */
void Split_Message (int n, byte *d, int size)
{
	split_t *s = &splits[n];
	int i;
	if (size < 2)
		return;
	switch (d[0])
	{
	case svc_layout:
		Text (s->layout, sizeof(s->layout), d+1, size-1);
		break;
	case svc_centerprint:
		Text (s->center, sizeof(s->center), d+1, size-1);
		s->centerTime = curtime + 2500;
		break;
	case svc_inventory:
		for (i=0 ; i<MAX_ITEMS && i*2+2 < size ; i++)
			s->inventory[i] = (short)(d[1+i*2] | d[2+i*2] << 8);
		break;
	}
}
void Split_Note (int n, const char *text)
{
	Text (splits[n].note, sizeof(splits[n].note), (const byte *)text, 256);
	splits[n].note[strcspn (splits[n].note, "\n")] = 0;
	splits[n].noteTime = curtime + 3000;
}
void Split_Command (int n, const char *text)
{
	client_t *c = &svs.clients[n];
	if (Split_Count () <= n || c->state != cs_spawned || sv_paused->value)
		return;
	Cmd_TokenizeString ((char *)text, false);
	ge->ClientCommand (c->edict);
}
void Split_Areas (const vec3_t at, byte *bits)
{
	CM_WriteAreaBits (bits, CM_LeafArea (CM_PointLeafnum ((float *)at)));
}
int Split_Score (int n, char *name, int size)
{
	Com_sprintf (name, size, "%s", svs.clients[n].name);
	return svs.clients[n].edict && svs.clients[n].edict->client ? svs.clients[n].edict->client->ps.stats[STAT_FRAGS] : 0;
}
