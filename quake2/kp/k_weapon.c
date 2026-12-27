/* The player's weapons. GPL-2.0-or-later. */
#include "k_local.h"
#include "k_fx.h"
#include "../../engine/quake2/game/m_player.h"

enum { S_READY, S_FIRE, S_RELOAD, S_DOWN, S_UP };
static qboolean firstHand;
#define PERS(e) (&(e)->client->pers.kp)
#define INV(e, name) ((e)->client->pers.inventory[ITEM_INDEX(FindItem (name))])

void K_WeaponPrecache (void)
{
	static const char *const s[] = { "weapons/pistol/pistolf1.wav", "weapons/pistol/pistolf2.wav", "weapons/pistol/pistolf3.wav", "weapons/pistol/pistolf4.wav",
		"weapons/pistol/clip_in.wav", "weapons/pistol/clip_out.wav", "weapons/shotgun/shotgf1b.wav", "weapons/shotgun/shotgr1b.wav", "weapons/melee/swing.wav",
		"weapons/melee/pipehitbody.wav", "weapons/melee/pipehitcement.wav", "world/doors/dr_locked.wav", "world/pickups/cash.wav" };
	int i;
	for (i=0 ; i<sizeof(s)/sizeof(s[0]) ; i++)
		gi.soundindex ((char *)s[i]);
}
static int Kind (edict_t *e) { return e->client->pers.weapon ? e->client->pers.weapon->weapmodel : W_NONE; }
static void Play (edict_t *e, const char *name, int state)
{
	gclient_t *c = e->client;
	const move_t *m = K_Move (K_Moves (c->pers.weapon->view_model), name);
	c->kp_state = state;
	c->kp_first = m ? m->first : 0;
	c->kp_last = m ? m->last : 0;
	c->ps.gunframe = state == S_UP ? c->kp_last : c->kp_first;
}
void K_WeaponUp (edict_t *e)       /* at the end of ChangeWeapon() */
{
	if (!e->client->pers.weapon)
		return;
	if (e->client->kp_holster || K_NoWeapons ())
	{
		e->client->ps.gunindex = 0;
		e->client->kp_holster = 1;
		e->client->kp_state = S_READY;
		return;
	}
	Play (e, Kind (e) == W_SILENCED ? "s_putaway" : "putaway", S_UP);
}
static int MaxClip (edict_t *e) { return PERS(e)->mods & M_RELOAD ? 20 : 10; }
static qboolean Hold (edict_t *e, vec3_t start, vec3_t f)
{
	vec3_t r;
	AngleVectors (e->client->v_angle, f, r, NULL);
	VectorCopy (e->s.origin, start);
	start[2] += e->viewheight;
	return true;
}
static void Mark (vec3_t at, cplane_t *plane, int flags, qboolean melee)
{
	int metal = flags & (0x800000 | 0x1000000), wood = flags & 0x8000000;
	KF_Hit (at, plane->normal, metal ? 1 : wood ? 2 : 0);
	if (melee)
		gi.positioned_sound (at, world, CHAN_AUTO, gi.soundindex (va("weapons/melee/pipehit%s.wav", metal ? "tin" : wood ? "wood" : flags & 0x4000000 ? "tile" : flags & 0x400000 ? "gravel" : "cement")), 1, ATTN_NORM, 0);
	else if (rand () % 3 == 0)
		gi.positioned_sound (at, world, CHAN_AUTO, gi.soundindex (metal ? va("weapons/bullethit_tin%s.wav", rand () & 1 ? "" : rand () & 1 ? "2" : "3") : va("weapons/ric%d.wav", 1 + rand () % 3)), 0.6f, ATTN_NORM, 0);
}
void K_Bullet (edict_t *self, vec3_t start, vec3_t dir, int damage, int kick, float spread, int count, int mod)
{
	int i;
	vec3_t ang, f, r, u, end;
	vectoangles (dir, ang);
	AngleVectors (ang, f, r, u);
	for (i=0 ; i<count ; i++)
	{
		trace_t t;
		vec3_t d;
		VectorMA (f, crandom () * spread, r, d);
		VectorMA (d, crandom () * spread * 0.8f, u, d);
		VectorMA (start, 4096, d, end);
		t = gi.trace (start, NULL, NULL, end, self, MASK_SHOT);
		if (t.fraction == 1 || t.surface && t.surface->flags & SURF_SKY)
			continue;
		if (t.ent && t.ent->takedamage)
		{
			if (t.ent->kp.kind || t.ent->client)
				KF_Blood (t.endpos, d, damage / 3 + 2);
			else
				Mark (t.endpos, &t.plane, t.surface ? t.surface->flags : 0, false);
			T_Damage (t.ent, self, self, d, t.endpos, t.plane.normal, damage, kick, DAMAGE_BULLET, mod);
		}
		else if (i < 5)
			Mark (t.endpos, &t.plane, t.surface ? t.surface->flags : 0, false);
	}
}
static void Swing (edict_t *e, int damage)
{
	vec3_t s, f, end, lo = { -6, -6, -6 }, hi = { 6, 6, 6 };
	trace_t t;
	Hold (e, s, f);
	VectorMA (s, 74, f, end);
	t = gi.trace (s, NULL, NULL, end, e, MASK_SHOT);
	if (t.fraction == 1)
		t = gi.trace (s, lo, hi, end, e, MASK_SHOT);
	if (t.fraction == 1)
		return;
	if (t.ent && t.ent->takedamage)
	{
		qboolean body = t.ent->kp.kind != 0;
		if (body)
		{
			KF_Blood (t.endpos, f, 5);
			gi.sound (t.ent, CHAN_AUTO, gi.soundindex (t.endpos[2] > t.ent->s.origin[2] + 21 ? "weapons/melee/pipehithead.wav" : "weapons/melee/pipehitbody.wav"), 1, ATTN_NORM, 0);
		}
		else
			Mark (t.endpos, &t.plane, t.surface ? t.surface->flags : 0, true);
		T_Damage (t.ent, e, e, f, t.endpos, t.plane.normal, damage, 50, 0, MOD_HIT);
	}
	else
		Mark (t.endpos, &t.plane, t.surface ? t.surface->flags : 0, true);
	K_Noise (e, 250);
}
static void Kick (edict_t *e, float up)
{
	e->client->kick_angles[0] = -up;
	e->client->kick_angles[1] = crandom () * up * 0.3f;
}
static void Fire (edict_t *e)
{
	kpers_t *p = PERS(e);
	vec3_t s, f, at, r;
	int n = e->client->ps.gunframe - e->client->kp_first;
	Hold (e, s, f);
	AngleVectors (e->client->v_angle, NULL, r, NULL);
	VectorMA (s, 26, f, at);
	VectorMA (at, 8, r, at);
	at[2] -= 8;
	switch (Kind (e))
	{
	case W_PIPE:
	case W_CROWBAR:
		if (n == 0)
			gi.sound (e, CHAN_WEAPON, gi.soundindex ("weapons/melee/swing.wav"), 1, ATTN_NORM, 0);
		if (n == (Kind (e) == W_PIPE ? 1 : 3))
			Swing (e, Kind (e) == W_PIPE ? 20 : 32);
		break;
	case W_PISTOL:
	case W_SILENCED:
		if (n)
			break;
		p->clip--;
		INV(e, "Bullets")--;
		if (Kind (e) == W_SILENCED)
		{
			gi.sound (e, CHAN_WEAPON, gi.soundindex ("weapons/pistol/silencer.wav"), 1, ATTN_IDLE, 0);
			K_Noise (e, 180);
			p->silencer--;
		}
		else
		{
			gi.sound (e, CHAN_WEAPON, gi.soundindex (p->mods & M_MAGNUM ? va("weapons/pistol/pistola%d.wav", 1 + (rand () & 3)) : va("weapons/pistol/pistolf%d.wav", 1 + (rand () & 3))), 1, ATTN_NORM, 0);
			KF_Muzzle (at, 1);
			K_Noise (e, 1400);
		}
		Kick (e, p->mods & M_MAGNUM ? 3 : 1.5f);
		K_Bullet (e, s, f, p->mods & M_MAGNUM ? 24 : 14, 4, 0.012f, 1, MOD_BLASTER);
		break;
	case W_SHOTGUN:
		if (n)
			break;
		p->clipShotgun--;
		INV(e, "Shells")--;
		gi.sound (e, CHAN_WEAPON, gi.soundindex ("weapons/shotgun/shotgf1b.wav"), 1, ATTN_NORM, 0);
		KF_Muzzle (at, 1);
		K_Noise (e, 1800);
		Kick (e, 5);
		K_Bullet (e, s, f, 7, 8, 0.055f, 12, MOD_SHOTGUN);
		break;
	case W_FLAME:
		INV(e, "Gas")--;
		if (n % 3 == 0)
			gi.sound (e, CHAN_WEAPON, gi.soundindex (va("weapons/flame_thrower/flame%d.wav", 1 + rand () % 3)), 1, ATTN_NORM, 0);
		KF_Flame (at, f);
		{
			int i;
			for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
			{
				edict_t *o = &g_edicts[i];
				vec3_t v;
				float d;
				if (!o->inuse || !o->takedamage || !o->kp.kind && strncmp (o->classname, "props", 5))
					continue;
				VectorSubtract (o->s.origin, s, v);
				d = VectorNormalize (v);
				if (d < 330 && DotProduct (v, f) > (d < 80 ? 0.7f : 0.94f) && K_See (e, o))
					T_Damage (o, e, e, f, vec3_origin, vec3_origin, 9, 0, 0, MOD_HYPERBLASTER);
			}
		}
		K_Noise (e, 900);
		break;
	}
}
void K_Reload (edict_t *e)
{
	gclient_t *c = e->client;
	kpers_t *p = PERS(e);
	if (c->kp_state != S_READY || c->kp_holster || e->health <= 0)
		return;
	switch (Kind (e))
	{
	case W_PISTOL:
	case W_SILENCED:
		if (p->clip >= MaxClip (e) || INV(e, "Bullets") <= p->clip)
			return;
		gi.sound (e, CHAN_ITEM, gi.soundindex ("weapons/pistol/clip_out.wav"), 1, ATTN_NORM, 0);
		Play (e, Kind (e) == W_SILENCED ? "s_reload" : "reload", S_RELOAD);
		break;
	case W_SHOTGUN:
		if (p->clipShotgun >= 8 || INV(e, "Shells") <= p->clipShotgun)
			return;
		Play (e, "reload_cycle", S_RELOAD);
		gi.sound (e, CHAN_ITEM, gi.soundindex ("weapons/shotgun/shotgr1b.wav"), 1, ATTN_NORM, 0);
	}
}
static qboolean Loaded (edict_t *e)
{
	kpers_t *p = PERS(e);
	switch (Kind (e))
	{
	case W_PISTOL:
	case W_SILENCED:
		if (p->clip > INV(e, "Bullets"))
			p->clip = INV(e, "Bullets");
		return p->clip > 0;
	case W_SHOTGUN:
		if (p->clipShotgun > INV(e, "Shells"))
			p->clipShotgun = INV(e, "Shells");
		return p->clipShotgun > 0;
	case W_FLAME:
		return INV(e, "Gas") > 0;
	}
	return true;
}
void NoAmmoWeaponChange (edict_t *e)
{
	e->client->newweapon = INV(e, "Shotgun") && INV(e, "Shells") ? FindItem ("Shotgun") : INV(e, "Pistol") && INV(e, "Bullets") ? FindItem ("Pistol")
		: INV(e, "Crowbar") ? FindItem ("Crowbar") : FindItem ("Pipe");
}
void K_Holster (edict_t *e)
{
	gclient_t *c = e->client;
	if (!c->pers.weapon || K_NoWeapons ())
		return;
	if (c->kp_holster)
	{
		c->kp_holster = 0;
		c->newweapon = c->pers.weapon;
		ChangeWeapon (e);
	}
	else if (c->kp_state == S_READY)
	{
		c->kp_holster = 2;
		Play (e, Kind (e) == W_SILENCED ? "s_putaway" : "putaway", S_DOWN);
		gi.sound (e, CHAN_ITEM, gi.soundindex ("weapons/pistol/holster.wav"), 0.7f, ATTN_IDLE, 0);
	}
}
/* ten times a second */
void K_WeaponThink (edict_t *e)
{
	gclient_t *c = e->client;
	qboolean fire = ((c->buttons | c->latched_buttons) & BUTTON_ATTACK) != 0, moving;
	int kind = Kind (e);
	if (e->health <= 0 || c->kp_cut)
		return;
	c->latched_buttons &= ~BUTTON_ATTACK;
	if (c->kp_holster == 1)
	{
		if (c->newweapon && !K_NoWeapons ())
		{
			c->kp_holster = 0;
			ChangeWeapon (e);
		}
		else if (fire && !K_NoWeapons ())
			K_Holster (e);
		else
			c->newweapon = NULL;
		return;
	}
	switch (c->kp_state)
	{
	case S_UP:
		if (--c->ps.gunframe <= c->kp_first)
			c->kp_state = S_READY;
		else
			return;
		break;
	case S_DOWN:
		if (++c->ps.gunframe > c->kp_last)
		{
			if (c->kp_holster)
			{
				c->kp_holster = 1;
				c->ps.gunindex = 0;
				c->kp_state = S_READY;
			}
			else
				ChangeWeapon (e);
		}
		return;
	case S_RELOAD:
		if (++c->ps.gunframe <= c->kp_last)
		{
			if (kind != W_SHOTGUN && c->ps.gunframe == c->kp_last - 6)
				gi.sound (e, CHAN_ITEM, gi.soundindex ("weapons/pistol/clip_in.wav"), 1, ATTN_NORM, 0);
			return;
		}
		if (kind == W_SHOTGUN)
		{
			PERS(e)->clipShotgun++;
			c->kp_state = S_READY;
			if (!fire && PERS(e)->clipShotgun < 8 && INV(e, "Shells") > PERS(e)->clipShotgun)
			{
				K_Reload (e);
				return;
			}
		}
		else
		{
			PERS(e)->clip = INV(e, "Bullets") < MaxClip (e) ? INV(e, "Bullets") : MaxClip (e);
			c->kp_state = S_READY;
		}
		break;
	case S_FIRE:
		c->ps.gunframe++;
		if (c->ps.gunframe <= c->kp_last)
		{
			if (kind == W_PISTOL && PERS(e)->mods & M_ROF && fire && c->ps.gunframe > c->kp_first + 1)
				break;
			if (kind == W_FLAME && !fire)
				break;
			if (kind != W_FLAME || Loaded (e))
				Fire (e);
			return;
		}
		if (kind == W_SHOTGUN)
		{	/* the next one goes in */
			if (c->kp_last != K_Move (K_Moves (c->pers.weapon->view_model), "cock")->last)
			{
				Play (e, "cock", S_FIRE);
				c->ps.gunframe = c->kp_first + 1;
				gi.sound (e, CHAN_ITEM, gi.soundindex ("weapons/shotgun/shotgr1b.wav"), 1, ATTN_NORM, 0);
				return;
			}
		}
		if (kind == W_SILENCED && PERS(e)->silencer <= 0)
		{	/* worn out */
			INV(e, "Silencer") = 0;
			c->newweapon = FindItem ("Pistol");
			K_Text (e, "The silencer is worn out");
			ChangeWeapon (e);
			return;
		}
		break;
	}
	c->kp_state = S_READY;
	if (c->newweapon && c->newweapon != c->pers.weapon)
	{
		Play (e, kind == W_SILENCED ? "s_putaway" : "putaway", S_DOWN);
		return;
	}
	c->newweapon = NULL;
	if (fire)
	{
		if (Loaded (e))
		{
			static int side;
			Play (e, kind == W_PIPE ? (++side & 1 ? "powr" : "powl") : kind == W_SILENCED ? "s_pow" : "pow", S_FIRE);
			Fire (e);
			return;
		}
		K_Reload (e);
		if (c->kp_state == S_READY && (kind == W_FLAME || !INV(e, kind == W_SHOTGUN ? "Shells" : "Bullets")))
			NoAmmoWeaponChange (e);
		return;
	}
	moving = e->groundentity && fabs (e->velocity[0]) + fabs (e->velocity[1]) > 60;
	{
		const move_t *m = K_Move (K_Moves (c->pers.weapon->view_model), moving || kind == W_SILENCED ? kind == W_SILENCED ? "s_walk" : "walk" : "active");
		if (!m)
			return;
		if (kind == W_SILENCED && !moving)
			c->ps.gunframe = m->first;
		else if (c->ps.gunframe < m->first || c->ps.gunframe >= m->last)
			c->ps.gunframe = m->first;
		else
			c->ps.gunframe++;
	}
}
