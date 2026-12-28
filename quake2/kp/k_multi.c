/* Several players: their bodies, places to begin and things to find when they fight each other. The demo
 * has only the game for one, so the places are taken from its net of ways. GPL-2.0-or-later. */
#include "k_local.h"
void Com_DPrintf (char *fmt, ...);

edict_t *K_Near (edict_t *self)     /* the player it is about */
{
	edict_t *best = &g_edicts[1];
	float dist = 1e9f;
	int i;
	if (maxclients->value == 1)
		return best;
	for (i=1 ; i<=maxclients->value ; i++)
	{
		edict_t *e = &g_edicts[i];
		vec3_t v;
		float d;
		if (!e->inuse || !e->client || e->health <= 0)
			continue;
		VectorSubtract (e->s.origin, self->s.origin, v);
		if ((d = VectorLength (v)) < dist)
		{
			dist = d;
			best = e;
		}
	}
	return best;
}
/* ---- how the others see a player */
void K_PlayerBody (edict_t *e)
{
	static const struct { const char *name; int kind; } kinds[] = { { "thug", K_THUG }, { "runt", K_RUNT }, { "bitch", K_BITCH } };
	const char *skin = Info_ValueForKey (e->client->pers.userinfo, "skin"), *n = strchr (skin, '/');
	int i, kind = K_THUG, arm, c = n ? atoi (n + 1) & 63 : 1;
	if (maxclients->value == 1)
		return;
	for (i=0 ; i<3 ; i++)
		if (!strncmp (skin, kinds[i].name, strlen (kinds[i].name)))
			kind = kinds[i].kind;
	arm = e->client->pers.weapon && e->client->pers.weapon->weapmodel > W_CROWBAR ? ARM_PISTOL : ARM_MELEE;
	e->kp.kind = 0;             /* not one of the cast */
	e->kp.clothes = c | c << 6 | c << 12;
	e->kp.arm = arm;
	e->s.modelindex = gi.modelindex ((char *)K_Body (kind));
	e->s.modelindex2 = e->client->kp_holster || e->health <= 0 ? 0 : gi.modelindex ((char *)K_WeaponModel (kind, arm));
	e->s.skinnum = e->kp.clothes;
	e->s.renderfx |= RF_MINLIGHT;
	e->client->kp_body = kind;
}
/* ten times a second */
void K_PlayerFrame (edict_t *e)
{
	kp_t *k = KP(e);
	gclient_t *c = e->client;
	float speed = sqrt (e->velocity[0]*e->velocity[0] + e->velocity[1]*e->velocity[1]);
	int act, end = k->last;
	if (maxclients->value == 1 || !c->kp_body)
		return;
	if (e->health <= 0)
		act = A_DEATH;
	else if (c->kp_state == S_FIRE)
		act = k->arm == ARM_MELEE ? A_MELEE : speed > 60 ? A_RUNSHOOT : A_SHOOT;
	else if (c->kp_state == S_RELOAD && speed < 60)
		act = A_RELOAD;
	else
		act = speed > 210 ? A_RUN : speed > 30 ? A_WALK : A_STAND;
	if (act != k->act)
	{
		k->kind = c->kp_body;
		k->act = A_NONE;
		K_Act (e, act);
		k->kind = 0;
		k->act = act;
	}
	else if (++k->frame > end)
		k->frame = act == A_DEATH ? end : k->first;
	e->s.frame = k->frame;
}

/* ---- everybody against everybody */
typedef struct { vec3_t at; } place_t;
static place_t place[96];
static int places;
static edict_t *ghost;
static qboolean Stands (vec3_t at)          /* room for a figure, moved to the ground */
{
	static vec3_t mins = { -20, -20, -24 }, maxs = { 20, 20, 34 };
	vec3_t top, to;
	trace_t t;
	VectorCopy (at, top);
	top[2] += 16;
	VectorCopy (top, to);
	to[2] -= 120;
	t = gi.trace (top, mins, maxs, to, NULL, MASK_PLAYERSOLID);
	if (t.startsolid || t.allsolid || t.fraction == 1 || t.plane.normal[2] < 0.8f || gi.pointcontents (t.endpos) & MASK_WATER)
		return false;
	VectorCopy (t.endpos, at);
	return true;
}
static float Apart (const vec3_t a, const vec3_t b)
{
	float x = a[0]-b[0], y = a[1]-b[1], z = a[2]-b[2];
	return sqrt (x*x + y*y + z*z);
}
static void Prepare (edict_t *self)
{
	static const char *const things[] = { "weapon_shotgun", "ammo_shells", "item_health_lg", "ammo_bullets", "weapon_flamethrower", "item_health_sm",
		"weapon_crowbar", "ammo_shells", "ammo_bullets", "item_health_sm", "weapon_shotgun", "ammo_flametank" };
	int i, k, n = K_NavCount (), tries;
	unsigned seed = 7;          /* the same places every time */
	edict_t *e;
	places = 0;
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
	{	/* every way is open, and stays in this level */
		e = &g_edicts[i];
		if (!e->inuse || !e->classname)
			continue;
		e->kp.key = 0;
		if (!strcmp (e->classname, "target_changelevel") || !strcmp (e->classname, "misc_cutscene_trigger"))
			G_FreeEdict (e);
		else if (!strncmp (e->classname, "info_player_", 12) && places < 96)
		{
			VectorCopy (e->s.origin, place[places].at);
			if (Stands (place[places].at))
				places++;
		}
	}
	for (tries=0 ; n && tries<4000 && places<96 ; tries++)
	{
		vec3_t at;
		seed = seed * 1103515245 + 12345;
		K_NavPlace ((seed >> 8) % n, at);
		if (!Stands (at))
			continue;
		for (k=0 ; k<places && Apart (place[k].at, at) > 200 ; k++) ;
		if (k < places)
			continue;
		VectorCopy (at, place[places].at);
		places++;
	}
	for (i=0, k=places-1 ; i<18 && k>8 ; i++, k -= i & 1 ? 2 : 1)
	{
		e = G_Spawn ();
		e->classname = (char *)things[i % 12];
		VectorCopy (place[k].at, e->s.origin);
		SpawnItem (e, FindItemByClassname (e->classname));
		Com_DPrintf ("%s at %g %g %g\n", things[i % 12], place[k].at[0], place[k].at[1], place[k].at[2]);
	}
	G_FreeEdict (self);
}
void K_MultiSpawn (void)
{
	places = 0;
	if (!deathmatch->value)
		return;
	ghost = G_Spawn ();
	ghost->classname = "places";
	ghost->think = Prepare;
	ghost->nextthink = level.time + FRAMETIME;
}
/* the one of some that is farthest from everybody */
qboolean K_Begin (edict_t *who, vec3_t at)
{
	int i, k, best = -1;
	float bestDist = -1;
	for (i=0 ; places && i<12 ; i++)
	{
		int n = rand () % places;
		float d = 3000;
		for (k=1 ; k<=maxclients->value ; k++)
			if (&g_edicts[k] != who && g_edicts[k].inuse && g_edicts[k].health > 0)
			{
				float x = Apart (g_edicts[k].s.origin, place[n].at);
				d = x < d ? x : d;
			}
		if (d > bestDist)
		{
			bestDist = d;
			best = n;
		}
	}
	if (best < 0)
		return false;
	VectorCopy (place[best].at, at);
	return true;
}
