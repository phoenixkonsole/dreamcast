/* What is on the screen, and the commands of the buttons. GPL-2.0-or-later. */
#include "k_local.h"

void K_Holster (edict_t *e);
void HelpComputer (edict_t *ent);
/* the numbers of the values are those of Quake II as far as they mean the same */
enum { STAT_CLIP = 18, STAT_WEAPON = 19, STAT_CASH = 20, STAT_MOOD = 21, STAT_GANG1 = 22, STAT_GANG2 = 24, STAT_LIGHT = 26, STAT_KEY = 27 };

const char k_statusbar[] =
	"if 1 xl 4 yb -52 pic 0 yb -18 num 3 1 endif "
	"if 19 xr -58 yb -48 pic 19 endif "
	"if 2 xr -52 yb -18 num 2 18 xr -30 num 3 3 endif "
	"if 20 xl 38 yb -20 pic 28 xl 54 yb -18 num 4 20 endif "
	"if 21 xv 152 yt 4 pic 21 endif "
	"if 22 xl 4 yt 4 pic 22 xl 4 yt 38 num 3 23 endif "
	"if 24 xl 36 yt 4 pic 24 xl 36 yt 38 num 3 25 endif "
	"if 27 xr -58 yb -80 pic 27 endif "
	"if 7 xv 90 yb -60 pic 7 xv 120 yb -52 stat_string 8 endif "
	"if 10 xv 0 yv 150 stat_string 10 endif "
	"if 29 xv 138 yt 4 num 3 14 endif ";

static int Man (int health, int max)
{
	int n = max > 0 ? (health * 10 + max - 1) / max : 0;
	return gi.imageindex (va("h_man%d0", n < 0 ? 0 : n > 10 ? 10 : n));
}
void K_SetStats (edict_t *e)
{
	gclient_t *c = e->client;
	short *s = c->ps.stats;
	kpers_t *p = &c->pers.kp;
	edict_t *o;
	int i, n = 0, kind = c->pers.weapon ? c->pers.weapon->weapmodel : 0;
	short icon = s[STAT_PICKUP_ICON], name = s[STAT_PICKUP_STRING];
	memset (s, 0, sizeof(c->ps.stats));
	if (level.time <= c->pickup_msg_time)
	{
		s[STAT_PICKUP_ICON] = icon;
		s[STAT_PICKUP_STRING] = name;
	}
	s[STAT_HEALTH_ICON] = e->health > 0 ? Man (e->health, e->max_health) : gi.imageindex ("h_man00");
	s[STAT_HEALTH] = e->health > 0 ? e->health : 0;
	s[28] = gi.imageindex ("h_money");
	s[STAT_CASH] = p->cash;
	if (kind && !c->kp_holster)
	{
		s[STAT_WEAPON] = gi.imageindex (c->pers.weapon->icon);
		if (c->ammo_index)
		{
			s[STAT_AMMO_ICON] = 1;
			s[STAT_AMMO] = c->pers.inventory[c->ammo_index];
			s[STAT_CLIP] = kind == W_SHOTGUN ? p->clipShotgun : kind == W_FLAME ? 0 : p->clip;
			s[STAT_AMMO] -= s[STAT_CLIP];
			if (s[STAT_AMMO] < 0)
				s[STAT_AMMO] = 0;
		}
	}
	/* how the one in front of us feels */
	if (level.framenum % 3 == 0)
	{
		o = K_TalkTo (e);
		c->kp_mood = !o ? 0 : gi.imageindex (KP(o)->hired || KP(o)->group == 1 ? "head_pos" : K_Hostile (o, e) ? "head_neg" : KP(o)->angry > 0.3f || KP(o)->state == DO_WARN ? "neg" : "neutral");
	}
	s[STAT_MOOD] = c->kp_mood;
	if (level.kp_gang)
		for (i=maxclients->value+1 ; i<globals.num_edicts && n<2 ; i++)
			if (g_edicts[i].inuse && KP(&g_edicts[i])->hired && g_edicts[i].health > 0)
			{
				s[STAT_GANG1 + n*2] = KP(&g_edicts[i])->state == DO_HOLD ? gi.imageindex ("h_man_hold") : Man (g_edicts[i].health, g_edicts[i].max_health);
				s[STAT_GANG1 + n*2 + 1] = g_edicts[i].health;
				n++;
			}
	s[STAT_LIGHT] = p->light;
	s[STAT_LAYOUTS] = c->kp_shop.keeper || c->showhelp ? 1 : 0;
	if (c->showscores || level.intermissiontime)
		s[STAT_LAYOUTS] = 1;
	if (level.time < c->kp_textTime)
		s[10] = CS_GENERAL + (e - g_edicts - 1);
	s[29] = deathmatch->value != 0;
	s[STAT_FRAGS] = c->resp.score;
}
void K_Text (edict_t *p, const char *text)
{
	char s[41];
	int n = strlen (text), i;
	if (n > 40)
		n = 40;
	for (i=0 ; i<(40 - n) / 2 ; i++)
		s[i] = ' ';
	Com_sprintf (s + i, n + 1, "%s", text);
	gi.configstring (CS_GENERAL + (p - g_edicts - 1), s);
	p->client->kp_textTime = level.time + 3;
}
static void Things (edict_t *p)
{
	char s[1024];
	int i, n, y = 60;
	n = Com_sprintf2 (s, sizeof(s), "xv 56 yv 40 string2 \"What you carry\" ");
	for (i=1 ; i<game.num_items && n<900 ; i++)
		if (p->client->pers.inventory[i] && !(itemlist[i].flags & IT_AMMO))
		{
			n += Com_sprintf2 (s + n, sizeof(s) - n, "xv 56 yv %d picn %s xv 112 yv %d string \"%s\" ", y, itemlist[i].icon, y + 8, itemlist[i].pickup_name);
			y += 26;
			if (y > 200)
				break;
		}
	gi.WriteByte (svc_layout);
	gi.WriteString (s);
	gi.unicast (p, true);
}
qboolean K_Command (edict_t *e, const char *cmd)
{
	static const char *const cmds[] = { "kp_yes", "kp_no", "kp_stay", "kp_follow", "kp_attack", "kp_holster", "kp_reload", "kp_light", "kp_things", "kp_order" };
	int i;
#ifndef __sh__
	if (!strcmp (cmd, "goto"))
	{	/* for tests: place and direction */
		e->s.origin[0] = atof (gi.argv (1));
		e->s.origin[1] = atof (gi.argv (2));
		e->s.origin[2] = atof (gi.argv (3));
		e->client->ps.pmove.delta_angles[1] = ANGLE2SHORT(atof (gi.argv (4)) - e->client->resp.cmd_angles[1]);
		e->client->ps.pmove.delta_angles[0] = ANGLE2SHORT(atof (gi.argv (5)) - e->client->resp.cmd_angles[0]);
		VectorClear (e->velocity);
		gi.linkentity (e);
		return true;
	}
	if (!strcmp (cmd, "into"))
	{	/* into a trigger, by its target or its kind */
		edict_t *t = G_Find (NULL, FOFS(target), gi.argv (1));
		if (!t)
			t = G_Find (NULL, FOFS(classname), gi.argv (1));
		if (t)
		{
			for (i=0 ; i<3 ; i++)
				e->s.origin[i] = (t->absmin[i] + t->absmax[i]) / 2;
			e->s.origin[2] = t->absmin[2] + 34;
			VectorClear (e->velocity);
			gi.linkentity (e);
		}
		else
			gi.dprintf ("no %s\n", gi.argv (1));
		return true;
	}
	if (!strcmp (cmd, "cash"))
	{
		e->client->pers.kp.cash += atoi (gi.argv (1));
		return true;
	}
#endif
	for (i=0 ; i<10 && Q_stricmp ((char *)cmds[i], (char *)cmd) ; i++) ;
	if (i == 10)
		return false;
	if (e->health <= 0 || e->client->kp_cut || e->client->kp_shop.keeper)
		return true;
	switch (i)
	{
	case 0: K_Talk (e, true); break;
	case 1: K_Talk (e, false); break;
	case 2: case 3: case 4: K_Order (e, i - 2); break;
	case 5: K_Holster (e); break;
	case 6: K_Reload (e); break;
	case 7:
		{
			gitem_t *it = FindItem ("Flashlight");
			if (e->client->pers.inventory[ITEM_INDEX(it)])
				it->use (e, it);
			else
				K_Text (e, "No flashlight");
		}
		break;
	case 8:
		e->client->showhelp = !e->client->showhelp;
		if (e->client->showhelp)
			Things (e);
		break;
	case 9:
		{
			int k, hold = 0;
			for (k=maxclients->value+1 ; k<globals.num_edicts ; k++)
				hold |= g_edicts[k].inuse && KP(&g_edicts[k])->hired && KP(&g_edicts[k])->state == DO_HOLD;
			K_Order (e, hold ? 1 : 0);
		}
	}
	return true;
}
/* how long the text got */
int Com_sprintf2 (char *s, int size, const char *format, ...)
{
	va_list a;
	int n;
	if (size < 1)
		return 0;
	va_start (a, format);
	n = vsnprintf (s, size, format, a);
	va_end (a);
	return n < size ? n : size - 1;
}
