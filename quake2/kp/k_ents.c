/* Things of the levels: doors with keys, boxes to push, triggers, areas of the gangs, cut scenes.
 * GPL-2.0-or-later. */
#include "k_local.h"
#include "k_fx.h"

void K_GroupHostile (int g);
void InitTrigger (edict_t *self);
void door_use (edict_t *self, edict_t *other, edict_t *activator);
void func_explosive_explode (edict_t *self, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point);

/* ---- doors: SP_func_door() and SP_func_door_rotating() end with this */
void K_DoorSounds (edict_t *e)
{
	int n = e->sounds;
	if (n == 1)
		return;
	if (n < 1 || n > 6)
		n = 3;
	e->moveinfo.sound_start = gi.soundindex (va("world/doors/dr%d_strt.wav", n));
	e->moveinfo.sound_middle = gi.soundindex (va("world/doors/dr%d_mid.wav", n));
	e->moveinfo.sound_end = gi.soundindex (va(n == 2 || n == 3 ? "world/doors/dr%d_endb.wav" : "world/doors/dr%d_end.wav", n));
}
static edict_t *Team (edict_t *door) { return door->teammaster ? door->teammaster : door; }
static void Unlock (edict_t *door)
{
	for (door=Team (door) ; door ; door=door->teamchain)
	{
		door->kp.key = 0;
		door->kp.option = 1;
	}
}
/* A door turns away from whoever opens it. */
void K_DoorAway (edict_t *self, edict_t *who)
{
	vec3_t mid, to;
	float turn;
	if (!who || self->movedir[1] == 0 || self->spawnflags & 1 || self->moveinfo.state != 1)
		return;
	VectorAdd (self->absmin, self->absmax, mid);
	VectorScale (mid, 0.5f, mid);
	VectorSubtract (who->s.origin, mid, to);
	/* where the middle goes when the angle grows */
	turn = -(mid[1] - self->s.origin[1]) * to[0] + (mid[0] - self->s.origin[0]) * to[1];
	self->moveinfo.end_angles[1] = self->moveinfo.start_angles[1] + (turn > 0 ? -1 : 1) * self->moveinfo.distance;
	self->pos2[1] = self->moveinfo.end_angles[1];
}
static void UseDoor (edict_t *door, edict_t *player)
{
	edict_t *e;
	int key = 0, open = 0;
	door = Team (door);
	for (e=door ; e ; e=e->teamchain)
	{
		if (e->kp.key)
			key = e->kp.key;
		open |= e->kp.option || !e->targetname;
	}
	if (door->moveinfo.state != 1)      /* open already: shuts */
	{
		if (door->moveinfo.state == 0 && door->moveinfo.wait >= 0)
			for (e=door ; e ; e=e->teamchain)
				e->nextthink = level.time + FRAMETIME;
		return;
	}
	if (key > 0)
	{
		gitem_t *it = FindItemByClassname (va("key_key%d", key));
		if (it && player->client->pers.inventory[ITEM_INDEX(it)])
		{
			gi.sound (door, CHAN_ITEM, gi.soundindex ("world/doors/dr_unlock.wav"), 1, ATTN_NORM, 0);
			Unlock (door);
			key = 0;
			open = 1;
		}
	}
	if (key || !open)
	{
		if (level.time > door->touch_debounce_time)
		{
			gi.sound (door, CHAN_ITEM, gi.soundindex ("world/doors/dr_locked.wav"), 1, ATTN_NORM, 0);
			K_Text (player, "Locked");
			door->touch_debounce_time = level.time + 1;
		}
		return;
	}
	door_use (door, player, player);
}
/* the button for everything: doors, switches, people, the dead */
void K_Activate (edict_t *p)
{
	vec3_t f, s, e, wide = { 6, 6, 6 }, less = { -6, -6, -6 };
	trace_t t;
	edict_t *o;
	if (p->client->ps.pmove.pm_flags & PMF_DUCKED && K_Search (p))
		return;
	AngleVectors (p->client->v_angle, f, NULL, NULL);
	VectorCopy (p->s.origin, s);
	s[2] += p->viewheight;
	VectorMA (s, 88, f, e);
	t = gi.trace (s, vec3_origin, vec3_origin, e, p, MASK_SHOT | CONTENTS_WINDOW);
	if (t.ent == world || !t.ent)
		t = gi.trace (s, less, wide, e, p, MASK_SHOT | CONTENTS_WINDOW);
	o = t.ent;
	if (o && o != world && o->inuse)
	{
		if (!strncmp (o->classname, "func_door", 9))
		{
			UseDoor (o, p);
			return;
		}
		if (!strcmp (o->classname, "func_button"))
		{
			if (o->use && (!o->targetname || !o->kp.key))
				o->use (o, p, p);
			return;
		}
		if (!strcmp (o->classname, "pawn_o_matic"))
		{
			K_ShopOpen (p, o);
			return;
		}
	}
	if (K_TalkTo (p))
		K_Talk (p, true);
	else
		K_Search (p);
}
/* held down while walking backwards: the box comes along. Called for each command of the player. */
void K_Pull (edict_t *p, float forward)
{
	vec3_t f, e;
	trace_t t;
	if (forward > -50 || !(p->client->buttons & BUTTON_USE) || level.time < p->client->kp_pull)
		return;
	p->client->kp_pull = level.time + FRAMETIME;
	AngleVectors (p->client->v_angle, f, NULL, NULL);
	f[2] = 0;
	VectorNormalize (f);
	VectorMA (p->s.origin, 56, f, e);
	t = gi.trace (p->s.origin, vec3_origin, vec3_origin, e, p, MASK_SHOT);
	if (t.ent && !strncmp (t.ent->classname, "props_crate", 11) && t.ent->groundentity)
		M_walkmove (t.ent, anglemod (p->client->v_angle[YAW] + 180), 12);
}

/* ---- what breaks */
void K_Debris (edict_t *self, const char *type, int count)
{
	static const struct { const char *type, *model; int kinds; } piece[] = {
		{ "wood", "models/props/wood/wood%d.md2", 5 }, { "metal", "models/props/metal/metal%d.md2", 5 },
		{ "glass", "models/props/glass/glass%d.md2", 3 }, { "gib", "models/props/gibs/gib%d.mdx", 5 } };
	int i, k;
	vec3_t mid;
	for (k=0 ; k<3 && strcmp (piece[k].type, type) ; k++) ;
	VectorAdd (self->absmin, self->absmax, mid);
	VectorScale (mid, 0.5f, mid);
	if (count > 8)
		count = 8;
	for (i=0 ; i<count ; i++)
	{
		edict_t *e = G_Spawn ();
		int a;
		for (a=0 ; a<3 ; a++)
		{
			e->s.origin[a] = mid[a] + crandom () * self->size[a] * 0.4f;
			e->velocity[a] = crandom () * 140;
			e->avelocity[a] = crandom () * 500;
		}
		e->velocity[2] = 80 + random () * 160;
		e->classname = "debris";
		e->movetype = MOVETYPE_BOUNCE;
		e->solid = SOLID_NOT;
		e->s.modelindex = gi.modelindex (va((char *)piece[k].model, 1 + rand () % piece[k].kinds));
		e->think = G_FreeEdict;
		e->nextthink = level.time + 3 + random () * 3;
		gi.linkentity (e);
	}
}
static void Broken (edict_t *self, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point)
{
	const char *type = KP(self)->type ? KP(self)->type : "metal";
	vec3_t mid;
	int n = self->size[0] * self->size[1] * self->size[2] / 20000 + 3;
	VectorAdd (self->absmin, self->absmax, mid);
	VectorScale (mid, 0.5f, mid);
	self->takedamage = DAMAGE_NO;
	K_Debris (self, type, n);
	gi.positioned_sound (mid, world, CHAN_AUTO, gi.soundindex (!strcmp (type, "wood") ? "world/boardbreak.wav" : !strcmp (type, "glass") ? "world/glasbrk.wav" : "world/metalbreak.wav"), 1, ATTN_NORM, 0);
	if (self->dmg)
	{
		KF_Explosion (mid, self->dmg + 40);
		gi.positioned_sound (mid, world, CHAN_AUTO, gi.soundindex ("world/explosion1.wav"), 1, ATTN_NONE, 0);
		T_RadiusDamage (self, attacker, self->dmg * 2, NULL, self->dmg * 2 + 60, MOD_EXPLOSIVE);
	}
	else
		KF_Smoke (mid, 40, 1);
	G_UseTargets (self, attacker);
	G_FreeEdict (self);
}
static void BrokenUse (edict_t *self, edict_t *other, edict_t *activator) { Broken (self, self, activator ? activator : world, 0, vec3_origin); }
static void Appear (edict_t *self, edict_t *other, edict_t *activator)
{
	self->solid = SOLID_BSP;
	self->svflags &= ~SVF_NOCLIENT;
	self->use = NULL;
	KillBox (self);
	gi.linkentity (self);
}
static void SP_Explosive (edict_t *self)
{
	int i;
	const char *type = KP(self)->type ? KP(self)->type : "metal";
	self->movetype = MOVETYPE_PUSH;
	gi.setmodel (self, self->model);
	for (i=1 ; i<=(!strcmp (type, "glass") ? 3 : 5) ; i++)
		gi.modelindex (va("models/props/%s/%s%d.md2", type, type, i));
	if (self->spawnflags & 1)
	{
		self->svflags |= SVF_NOCLIENT;
		self->solid = SOLID_NOT;
		self->use = Appear;
	}
	else
	{
		self->solid = SOLID_BSP;
		if (self->targetname)
			self->use = BrokenUse;
	}
	if (self->use != BrokenUse || self->health)
	{
		if (!self->health)
			self->health = 100;
		self->die = Broken;
		self->takedamage = DAMAGE_YES;
	}
	gi.linkentity (self);
}

/* ---- things that stand about */
static const struct prop { const char *name, *model; float w, h; short health, frames; char push; const char *type; } props[] = {
	{ "props_crate_32", "models/props/crate/crate32.mdx", 16, 32, 0, 0, 1, "wood" },
	{ "props_crate_48", "models/props/crate/crate48.mdx", 24, 48, 0, 0, 1, "wood" },
	{ "props_ammocrate_bust", "models/props/crate/crush.mdx", 16, 32, 20, 0, 0, "wood" },
	{ "props_chair", "models/props/chair/chair.mdx", 10, 30, 30, 0, 2, "wood" },
	{ "props_phone", "models/props/phone/phone.mdx", 0, 0, 0 },
	{ "props_radio", "models/props/radio/radio.mdx", 10, 16, 20, 0, 0, "metal" },
	{ "props_tv", "models/props/tv/tv.md2", 14, 24, 30, 0, 0, "glass" },
	{ "props_fan", "models/props/fan/fan.mdx", 0, 0, 0, 1 },
	{ "props_shelf", "models/props/shelf/pistol.mdx", 0, 0, 0 },
	{ "props_tablesetA", "models/props/tablesets/set.mdx", 0, 0, 0 },
	{ "props_antenna1b", "models/props/ant1b/antenna.mdx", 0, 0, 0 },
	{ "props_antenna2a", "models/props/ant2a/antenna.mdx", 0, 0, 0 },
	{ "props_antenna2c", "models/props/ant2c/antenna.mdx", 0, 0, 0 },
	{ "props_trashcanA", "models/props/t_can/tris.md2", 12, 36, 0, 0, 2, "metal" },
	{ "props_trashcan_fall", "models/props/t_can2/tris.md2", 12, 36, 0, 0, 2, "metal" },
	{ "props_wall_fall", "models/props/wall/wall.mdx", 0, 0, 0, 2 },
	{ "props_extinguisherA", "models/pu_icon/exting/tris.md2", 6, 24, 10, 0, 0, "metal" },
	{ "props_motorcycle", "models/props/moto/moto.mdx", 28, 44, 0 },
	{ "props_motorcycle_runaway", "models/props/runaway/moto.mdx", 0, 0, 0, 1 },
	{ "props_trashbottle", "models/props/trashbottle/tris.md2" }, { "props_trashbottle_vert", "models/props/trashbottle_vert/tris.md2" },
	{ "props_trashcorner", "models/props/trashcorner/tris.md2" }, { "props_trashpaper", "models/props/trashpaper/tris.md2" },
	{ "props_trashwall", "models/props/trashwall/tris.md2" },
	{ NULL }
};
static const struct prop *PropOf (edict_t *self)
{
	const struct prop *p;
	for (p=props ; p->name && strcmp (p->name, self->classname) ; p++) ;
	return p;
}
static void Push (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	vec3_t v;
	float yaw;
	if (!other->client || !other->groundentity || other->groundentity == self)
		return;
	VectorSubtract (self->s.origin, other->s.origin, v);
	yaw = vectoyaw (v);
	if (PropOf (self)->push == 1)
		yaw = (int)((yaw + 45) / 90) * 90;      /* boxes go straight */
	M_walkmove (self, anglemod (yaw), 32 * FRAMETIME);
	if (level.time > self->touch_debounce_time)
	{
		self->touch_debounce_time = level.time + 1.1f;
		if (PropOf (self)->push == 1)
			gi.sound (self, CHAN_BODY, gi.soundindex (va("world/crate%d.wav", 1 + rand () % 3)), 0.6f, ATTN_IDLE, 0);
		else if (!strncmp (self->classname, "props_trashcan", 14))
			gi.sound (self, CHAN_BODY, gi.soundindex (va("world/can%d.wav", 1 + (rand () & 1))), 0.6f, ATTN_IDLE, 0);
	}
}
static void PropPain (edict_t *self, edict_t *other, float kick, int damage) { }
static void PropDie (edict_t *self, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point)
{
	const struct prop *p = PropOf (self);
	char *item = KP(self)->item;
	vec3_t at;
	VectorCopy (self->s.origin, at);
	at[2] += 12;
	self->takedamage = DAMAGE_NO;
	if (!strcmp (self->classname, "props_ammocrate_bust") && meansOfDeath != MOD_HIT)
		self->dmg = 50;             /* ammunition is not to be shot at */
	if (!strcmp (self->classname, "props_extinguisherA"))
	{
		KF_Smoke (at, 120, 4);
		gi.sound (world, CHAN_AUTO, gi.soundindex ("world/pipehiss.wav"), 1, ATTN_NORM, 0);
	}
	if (!strcmp (self->classname, "props_radio"))
	{
		edict_t *r = G_Find (NULL, FOFS(classname), "misc_skidrow_radio");
		int i;
		if (r)
			G_UseTargets (r, attacker);
		for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)     /* the guard has a reason to go now */
			if (g_edicts[i].inuse && g_edicts[i].kp.kind && KP(&g_edicts[i])->guard_target && !strcmp (KP(&g_edicts[i])->guard_target, "radio_guard"))
			{
				KP(&g_edicts[i])->guard_target = NULL;
				K_Angry (&g_edicts[i], attacker, true);
			}
	}
	K_Debris (self, p->type ? p->type : "metal", 6);
	gi.positioned_sound (at, world, CHAN_AUTO, gi.soundindex (p->type && !strcmp (p->type, "wood") ? "world/boardbreak.wav" : "world/metalbreak.wav"), 1, ATTN_NORM, 0);
	if (self->dmg)
	{
		KF_Explosion (at, 90);
		gi.positioned_sound (at, world, CHAN_AUTO, gi.soundindex ("world/explosion1.wav"), 1, ATTN_NONE, 0);
		T_RadiusDamage (self, attacker, self->dmg * 2, self, 160, MOD_BARREL);
	}
	else if (item)
	{
		gitem_t *it = FindItemByClassname (item);
		if (it)
		{
			edict_t *e = Drop_Item (self, it);
			VectorCopy (at, e->s.origin);
			VectorSet (e->velocity, 0, 0, 120);
			gi.linkentity (e);
		}
	}
	G_UseTargets (self, attacker);
	G_FreeEdict (self);
}
static void PropFall (edict_t *self)
{
	if (++self->s.frame < K_Moves (self->model)->move[0].last)
		self->nextthink = level.time + FRAMETIME;
}
static void PropUse (edict_t *self, edict_t *other, edict_t *activator)
{
	self->think = PropFall;
	self->nextthink = level.time + FRAMETIME;
	self->use = NULL;
	gi.sound (self, CHAN_AUTO, gi.soundindex ("world/brickfall.wav"), 1, ATTN_NORM, 0);
}
static void SP_Prop (edict_t *self)
{
	const struct prop *p = PropOf (self);
	self->model = (char *)p->model;
	self->s.modelindex = gi.modelindex ((char *)p->model);
	self->s.renderfx |= KP(self)->option ? 0 : 0;
	if (p->frames == 1)
		self->s.effects |= EF_ANIM_ALLFAST;
	if (p->frames == 2)
		self->use = PropUse;
	if (!strcmp (p->name, "props_shelf"))
		self->s.modelindex2 = gi.modelindex ("models/props/shelf/shotgun.mdx");
	if (!strcmp (p->name, "props_motorcycle_runaway"))
		self->s.renderfx |= RF_FULLBRIGHT;
	if (!strcmp (p->name, "props_tv"))
		self->s.modelindex2 = gi.modelindex ("models/props/tv/screen1.md2");
	if (st.item)
		KP(self)->item = st.item;
	if (!p->h)
	{
		self->solid = SOLID_NOT;
		self->movetype = MOVETYPE_NONE;
		gi.linkentity (self);
		return;
	}
	self->solid = SOLID_BBOX;
	self->movetype = p->push ? MOVETYPE_STEP : MOVETYPE_NONE;
	VectorSet (self->mins, -p->w, -p->w, p->push == 1 || !strcmp (p->name, "props_ammocrate_bust") ? -p->h / 2 : 0);
	VectorSet (self->maxs, p->w, p->w, self->mins[2] + p->h);
	if (!strcmp (p->name, "props_motorcycle"))
		VectorSet (self->mins, -28, -28, -24);
	if (p->health || self->health && self->health < 500)
	{
		if (!self->health)
			self->health = p->health;
		self->takedamage = DAMAGE_YES;
		self->pain = PropPain;
		self->die = PropDie;
	}
	if (p->push)
	{
		self->touch = Push;
		self->mass = 200;
		self->clipmask = MASK_MONSTERSOLID;
		self->think = M_droptofloor;
		self->nextthink = level.time + 2 * FRAMETIME;
	}
	gi.linkentity (self);
}

/* ---- areas and events */
static void Visit (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	int i;
	if (!other->client || other->client->kp_cut)
		return;
	for (i=0 ; i<level.kp_visits && level.kp_visit[i].group != KP(self)->group ; i++) ;
	if (i >= 8)
		return;
	if (i == level.kp_visits)
		level.kp_visits++;
	level.kp_visit[i].group = KP(self)->group;
	level.kp_visit[i].time = level.time;
}
static void Turns (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!other->client)
		return;
	K_GroupHostile (KP(self)->group);
	self->touch = NULL;
}
static void SP_Territory (edict_t *self)
{
	InitTrigger (self);
	self->touch = Visit;
	gi.linkentity (self);
}
static void SP_Hostile (edict_t *self)
{
	InitTrigger (self);
	self->touch = Turns;
	gi.linkentity (self);
}
static void UnlockTouch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	edict_t *e = NULL;
	if (!other->client || !self->target)
		return;
	while ((e = G_Find (e, FOFS(targetname), self->target)))
		if (!strncmp (e->classname, "func_door", 9))
		{
			Unlock (e);
			gi.sound (e, CHAN_ITEM, gi.soundindex ("world/doors/dr_deadbolt.wav"), 1, ATTN_NORM, 0);
		}
	self->touch = NULL;
}
static void SP_Unlock (edict_t *self)
{
	InitTrigger (self);
	self->touch = UnlockTouch;
	gi.linkentity (self);
}
static void MotoTouch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	int *inv;
	qboolean coil, battery;
	if (!other->client || level.time < self->touch_debounce_time)
		return;
	self->touch_debounce_time = level.time + 4;
	inv = other->client->pers.inventory;
	coil = inv[ITEM_INDEX(FindItem ("Coil"))] > 0;
	battery = inv[ITEM_INDEX(FindItem ("Battery"))] > 0;
	if (!coil || !battery)
	{
		K_Text (other, !coil && !battery ? "It needs a coil and a battery" : coil ? "It needs a battery" : "It needs a coil");
		return;
	}
	self->touch = NULL;
	G_UseTargets (self, other);
}
static void SP_Moto (edict_t *self)
{
	InitTrigger (self);
	self->touch = MotoTouch;
	gi.linkentity (self);
}
/* sparks */
static void Splash (edict_t *self)
{
	vec3_t dir;
	VectorSet (dir, crandom () * 0.4f, crandom () * 0.4f, 1);
	KF_Sparks (self->s.origin, dir, KP(self)->fxdensity ? KP(self)->fxdensity / 2 : self->count ? self->count : 10);
	if (rand () % 3 == 0)
		gi.sound (self, CHAN_AUTO, gi.soundindex ("world/arc.wav"), 0.8f, ATTN_NORM, 0);
	if (level.time < self->timestamp)
		self->nextthink = level.time + 0.1f + random () * 0.3f;
}
static void SplashUse (edict_t *self, edict_t *other, edict_t *activator)
{
	self->timestamp = level.time + KP(self)->deadticks * 0.5f;
	self->think = Splash;
	self->nextthink = level.time + FRAMETIME;
}
static void SP_Splash (edict_t *self)
{
	self->use = SplashUse;
	gi.linkentity (self);
}
static void SP_Thing (edict_t *self) { gi.linkentity (self); }

/* ---- the shop */
static void SP_Pawn (edict_t *self)
{
	self->solid = SOLID_NOT;
	VectorSet (self->mins, -24, -24, -24);
	VectorSet (self->maxs, 24, 24, 24);
	self->solid = SOLID_BBOX;
	self->movetype = MOVETYPE_NONE;
	gi.linkentity (self);
}

/* ---- cut scenes */
static qboolean Intro (void) { return !strcmp (level.mapname, "sr1"); }
static edict_t *Person (const char *name)
{
	int i;
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
		if (g_edicts[i].inuse && KP(&g_edicts[i])->kind && KP(&g_edicts[i])->name && !strcmp (KP(&g_edicts[i])->name, name))
			return &g_edicts[i];
	return NULL;
}
static void CutTouch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	edict_t *c;
	if (!other->client || !self->target || other->health <= 0)
		return;
	c = G_Find (NULL, FOFS(targetname), self->target);
	self->touch = NULL;
	if (c)
		K_CutStart (c);
}
static void CutUse (edict_t *self, edict_t *other, edict_t *activator)
{
	edict_t *c = self->target ? G_Find (NULL, FOFS(targetname), self->target) : NULL;
	if (c)
		K_CutStart (c);
}
static void SP_CutTrigger (edict_t *self)
{
	InitTrigger (self);
	self->touch = CutTouch;
	gi.linkentity (self);
}
static void SP_CutUse (edict_t *self) { self->use = CutUse; }
static void SP_Camera (edict_t *self)
{
	if (KP(self)->name)
		gi.soundindex (KP(self)->name);
}
qboolean K_CutStart (edict_t *camera)
{
	edict_t *p = PLAYER, *a, *b, *c;
	int i;
	if (!p->inuse || !p->client)
		return false;
	for (i=1 ; i<=maxclients->value ; i++)
	{	/* everybody watches */
		edict_t *e = &g_edicts[i];
		if (!e->inuse || !e->client)
			continue;
		e->client->kp_cut = camera;
		e->client->kp_cutTime = level.time;
		e->client->kp_skip = 0;
		e->client->kp_shop.keeper = NULL;
		VectorClear (e->velocity);
		e->flags |= FL_NOTARGET;
	}
	if (KP(camera)->name)
		gi.sound (p, CHAN_NO_PHS_ADD+CHAN_ITEM, gi.soundindex (KP(camera)->name), 1, ATTN_NONE, 0);
	if (Intro () && camera->targetname && !strncmp (camera->targetname, "cam_", 4))
	{	/* two of the gang and the one that gets the beating */
		a = Person ("ToughGuy1");
		b = Person ("ToughGuy2");
		c = Person ("IntroGuy");
		if (a && b && c)
		{
			vec3_t v;
			KP(a)->state = KP(b)->state = KP(c)->state = DO_SCRIPT;
			KP(a)->idleAt = KP(b)->idleAt = KP(c)->idleAt = level.time + 1000;
			VectorSubtract (c->s.origin, a->s.origin, v);
			a->s.angles[YAW] = vectoyaw (v);
			VectorSubtract (c->s.origin, b->s.origin, v);
			b->s.angles[YAW] = vectoyaw (v);
			KP(a)->talked = 1;
			switch (camera->targetname[4])
			{
			case '1': break;
			case '2': K_Act (b, A_MELEE); K_Act (c, A_PAIN_CHEST); break;
			default: K_Act (c, A_DEATH); KP(c)->act = A_DEATH; break;
			}
		}
	}
	return true;
}
void K_CutEnd (edict_t *p)
{
	static const char *const who[] = { "ToughGuy1", "ToughGuy2", "IntroGuy" };
	int i;
	edict_t *e;
	for (i=1 ; i<=maxclients->value ; i++)
	{
		e = &g_edicts[i];
		if (!e->inuse || !e->client || !e->client->kp_cut)
			continue;
		e->client->kp_cut = NULL;
		e->client->ps.pmove.pm_flags &= ~PMF_NO_PREDICTION;
		e->client->ps.gunindex = e->client->kp_holster || !e->client->pers.weapon ? 0 : gi.modelindex (e->client->pers.weapon->view_model);
		e->flags &= ~FL_NOTARGET;
	}
	gi.sound (p, CHAN_NO_PHS_ADD+CHAN_ITEM, gi.soundindex ("-"), 1, ATTN_NONE, 0);
	if (Intro ())
		for (i=0 ; i<3 ; i++)
			if ((e = Person (who[i])))
				G_FreeEdict (e);
}
/* the view of the player while a camera is on; at the end of each frame of the server */
void K_CutThink (edict_t *p)
{
	gclient_t *cl = p->client;
	edict_t *c = cl->kp_cut, *n;
	kp_t *k = KP(c);
	float t = level.time - cl->kp_cutTime, m = 0;
	vec3_t at, ang, f, r, u;
	int i;
	if (t >= (c->wait > 0 ? c->wait : 5) || (cl->kp_skip && t > 0.3f))
	{
		qboolean skip = t < (c->wait > 0 ? c->wait : 5);
		cl->kp_skip = 0;
		n = c->target && !skip ? G_Find (NULL, FOFS(targetname), c->target) : NULL;
		if (!n || n->classname[5] != 'c')
		{
			if (!strcmp (level.mapname, "bike"))
				return;             /* the last ride: the level ends by itself */
			K_CutEnd (p);
			return;
		}
		K_CutStart (n);
		c = n;
		k = KP(c);
		t = 0;
	}
	/* waits, then moves for some seconds, gently at both ends */
	if (t > c->delay)
	{
		float full = c->count ? c->count : c->wait, x = (t - c->delay) / (full > 0 ? full : 1);
		m = x >= 1 ? full : (x * x * (3 - 2 * x)) * full;
	}
	VectorCopy (k->cameraorigin, at);
	if (!at[0] && !at[1] && !at[2])
		VectorCopy (c->s.origin, at);
	VectorCopy (k->cameraangle, ang);
	AngleVectors (ang, f, r, u);
	for (i=0 ; i<3 ; i++)
		at[i] += m * (k->cameravel[i] + f[i] * k->cameravelrel[0] + r[i] * k->cameravelrel[1] + u[i] * k->cameravelrel[2]);
	if (k->target2 && (n = G_Find (NULL, FOFS(targetname), k->target2)))
	{
		VectorSubtract (n->s.origin, at, f);
		vectoangles (f, ang);
	}
	for (i=0 ; i<3 ; i++)
		cl->ps.pmove.origin[i] = at[i] * 8;
	VectorCopy (ang, cl->ps.viewangles);
	VectorClear (cl->ps.viewoffset);
	VectorClear (cl->ps.kick_angles);
	cl->ps.pmove.pm_type = PM_FREEZE;
	cl->ps.pmove.pm_flags |= PMF_NO_PREDICTION;
	cl->ps.gunindex = 0;
	cl->ps.blend[3] = 0;
	cl->ps.fov = 90;
	memset (cl->ps.stats, 0, sizeof(cl->ps.stats));
}
/* the end of the demo */
qboolean K_ChangeLevel (edict_t *self)
{
	if (!self->map || !strstr (self->map, ".tga"))
		return false;
	gi.AddCommandString ("kp_end\n");
	return true;
}

/* ---- */
static void SP_None (edict_t *self) { G_FreeEdict (self); }
static const struct { const char *name; void (*spawn)(edict_t *); } spawns[] = {
	{ "cast_*", K_CastSpawn }, { "props_*", SP_Prop }, { "func_explosive", SP_Explosive }, { "ai_territory", SP_Territory },
	{ "ai_boundary", SP_Territory }, { "ai_event_hostile", SP_Hostile }, { "ai_guard", SP_Thing }, { "trigger_unlock", SP_Unlock },
	{ "trigger_motorcycle", SP_Moto }, { "target_splash", SP_Splash }, { "pawn_o_matic", SP_Pawn }, { "path_corner_cast", SP_Thing },
	{ "misc_cutscene_camera", SP_Camera }, { "misc_cutscene_trigger", SP_CutTrigger }, { "misc_use_cutscene", SP_CutUse },
	{ "misc_skidrow_radio", SP_Thing }, { "misc_*", SP_None }, { "light*", SP_None }, { "junior*", SP_None }, { "smoke*", SP_None }, { "elements*", SP_None },
	{ "SP_*", SP_None } };
qboolean K_Spawn (edict_t *ent)
{
	int i;
	if (!strncmp (ent->classname, "light", 5) && ent->targetname)
		return false;               /* can be switched */
	for (i=0 ; i<sizeof(spawns)/sizeof(spawns[0]) ; i++)
	{
		int n = strlen (spawns[i].name) - 1;
		if (spawns[i].name[n] == '*' ? !strncmp (spawns[i].name, ent->classname, n) : !strcmp (spawns[i].name, ent->classname))
		{
			if (spawns[i].spawn == SP_Prop && !PropOf (ent)->name)
				break;
			spawns[i].spawn (ent);
			return true;
		}
	}
	return false;
}
qboolean K_NoWeapons (void)
{
	return !strcmp (level.mapname, "bar_sr") || !strcmp (level.mapname, "pawn_sr") || !strcmp (level.mapname, "bike");
}
void K_WorldSpawn (void)
{
	K_NavLoad ();
	K_MultiSpawn ();
	K_WeaponPrecache ();
	level.pic_health = gi.imageindex ("h_man100");
}
