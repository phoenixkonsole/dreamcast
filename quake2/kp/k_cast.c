/* The people of Skidrow: how they move, see, fight, run away and die. GPL-2.0-or-later. */
#include "k_local.h"
#include "k_fx.h"
int FS_LoadFile (char *path, void **buffer);
void FS_FreeFile (void *buffer);
void *Z_Malloc (int size);
void Com_DPrintf (char *fmt, ...);

qboolean SV_StepDirection (edict_t *ent, float yaw, float dist);

const char *const k_kinds[K_KINDS] = { "", "thug", "punk", "runt", "bitch", "thug_sit", "enemy_dog" };
vec3_t k_hit;
int k_hitPlace;
enum { P_BODY, P_HEAD, P_RARM, P_LARM, P_RLEG, P_LLEG };

/* ---- movements */
static struct { char name[MAX_QPATH]; moves_t moves; } known[24];
const moves_t *K_Moves (const char *model)
{
	int i, size, n = 0;
	char path[MAX_QPATH], *p, *text;
	for (i=0 ; i<24 && known[i].name[0] ; i++)
		if (!strcmp (known[i].name, model))
			return &known[i].moves;
	if (i == 24)
		return &known[0].moves;
	strcpy (known[i].name, model);
	Com_sprintf (path, sizeof(path), "%s", model);
	if ((p = strrchr (path, '.')))
		strcpy (p, ".anm");
	size = FS_LoadFile (path, (void **)&text);
	if (size <= 0)
		return &known[i].moves;
	for (p=text ; *p ; p++)
		n += *p == '\n';
	known[i].moves.move = Z_Malloc (n * sizeof(move_t));
	for (p=text ; *p && known[i].moves.count < n ; p=strchr (p, '\n') + 1)
	{
		move_t *m = &known[i].moves.move[known[i].moves.count];
		int a, b;
		if (sscanf (p, "%19s %d %d", m->name, &a, &b) != 3)
			break;
		m->first = a;
		m->last = b;
		known[i].moves.count++;
	}
	FS_FreeFile (text);
	return &known[i].moves;
}
const move_t *K_Move (const moves_t *m, const char *name)
{
	int i;
	for (i=0 ; i<m->count ; i++)
		if (!strcmp (m->move[i].name, name))
			return &m->move[i];
	return NULL;
}
/* several names: one that this kind has is chosen by chance */
static const char *const acts[A_COUNT] = { "",
	"amb_stand stand boreda amb pant sniff",
	"talk1 talk2 talk3 talk4 talk5 talk6 whatsup talkme bark",
	"nod_yes comeon talk1 bark", "nod_no nonono talk2 growl",
	"up_yours getdown whomw talk3 melee_amb1 growl bark",
	"walk_guns_dn walk_gdown walk",
	"run_guns_dn run_gun_down run",
	"walk_shoot walk_tg_sht", "run_shoot run_tg_sht", "run_melee run_guns_dn run_gun_down run",
	"pull_guns pull_gun growl", "shoot stand_shoot tg_shoot", "reload tg_reload",
	"melee_amb melee_amb1 stand growl",
	"melee1 melee2 melee3 melee5 low_atk med_atk upr_atk",
	"cards1 cards2 cards3 cards4 cards5 cards6 cards7 ambsit1 ambsit2 ambsit3 ambsit7", "jumpup_nw jumpup_g",
	"evade", "lside_run lside_step", "rside_run rside_step",
	"pain_head p_pain_head2 pain1", "pain_chest pain_chst p_pain_chst pain2 pain1",
	"pain_rarm p_pain_rshd p_pain_rshd2 pain1", "pain_larm p_pain_lshd p_pain_lshd2 pain2",
	"pain_rleg p_pain_rleg pain3", "pain_lleg p_pain_lleg pain3",
	"death1 death2 death3 death4 death5" };
static const char *const actsShotgun[A_COUNT] = { [A_WALKSHOOT] = "walk_shg_sht", [A_RUNSHOOT] = "run_shg_sht", [A_SHOOT] = "shg_shoot" };
static const byte once[A_COUNT] = { [A_TALK] = 1, [A_YES] = 1, [A_NO] = 1, [A_INSULT] = 1, [A_DRAW] = 1, [A_SHOOT] = 1, [A_RELOAD] = 1, [A_MELEE] = 1,
	[A_JUMPUP] = 1, [A_EVADE] = 1, [A_PAIN_HEAD] = 1, [A_PAIN_CHEST] = 1, [A_PAIN_RARM] = 1, [A_PAIN_LARM] = 1, [A_PAIN_RLEG] = 1,
	[A_PAIN_LLEG] = 1, [A_DEATH] = 1 };

static const char *Body (int kind)
{
	return kind == K_DOG ? "models/actors/enemy_dog/enemy_dog.mdx" : va("models/actors/%s/body.mdx", k_kinds[kind]);
}
static const move_t *Pick (edict_t *self, int act)
{
	const moves_t *m = K_Moves (Body (KP(self)->kind));
	const char *p = KP(self)->arm == ARM_SHOTGUN && KP(self)->kind == K_PUNK && actsShotgun[act] ? actsShotgun[act] : acts[act];
	const move_t *found = NULL, *f;
	int n = 0;
	while (*p)
	{
		char name[20];
		int i = 0;
		for ( ; *p && *p != ' ' && i < 19 ; p++)
			name[i++] = *p;
		name[i] = 0;
		while (*p == ' ')
			p++;
		if ((f = K_Move (m, name)) && rand () % ++n == 0)
			found = f;
	}
	return found;
}
void K_Act (edict_t *self, int act)
{
	kp_t *k = KP(self);
	const move_t *m;
	if (k->act == act && !once[act])
		return;
	m = Pick (self, act);
	if (!m)
		m = Pick (self, act = A_STAND);
	k->act = act;
	k->once = once[act];
	if (m)
	{
		k->first = k->frame = m->first;
		k->last = m->last;
	}
}
static qboolean Busy (const kp_t *k)        /* a movement that is not to be broken off */
{
	return k->once && k->act != A_TALK && k->act != A_YES && k->act != A_NO && k->act != A_INSULT;
}

/* ---- what they notice */
qboolean K_See (edict_t *a, edict_t *b)
{
	vec3_t s, e;
	trace_t t;
	VectorCopy (a->s.origin, s);
	s[2] += a->viewheight;
	VectorCopy (b->s.origin, e);
	e[2] += b->viewheight;
	t = gi.trace (s, vec3_origin, vec3_origin, e, a, MASK_OPAQUE);
	return t.fraction == 1 || t.ent == b;
}
static float Far (edict_t *a, edict_t *b)
{
	vec3_t v;
	VectorSubtract (a->s.origin, b->s.origin, v);
	return VectorLength (v);
}
static qboolean GroupHostile (int g)
{
	int i;
	if (g >= 60)
		return true;
	for (i=0 ; i<level.kp_groups ; i++)
		if (level.kp_group[i] == g)
			return true;
	return false;
}
static void GroupTurns (int g)
{
	if (g > 1 && !GroupHostile (g) && level.kp_groups < 16)
		level.kp_group[level.kp_groups++] = g;
}
void K_GroupHostile (int g) { GroupTurns (g); }
qboolean K_Hostile (edict_t *self, edict_t *other)
{
	kp_t *k = KP(self), *o = KP(other);
	if (self == other || other->health <= 0)
		return false;
	if (self->client)
		return o->kind && K_Hostile (other, self);
	if (k->hired)
		return o->kind && !o->hired && K_Hostile (other, PLAYER);
	if (other->client || o->hired)
		return k->angry >= 1 || GroupHostile (k->group);
	return false;
}
void K_Angry (edict_t *self, edict_t *enemy, qboolean friends)
{
	kp_t *k = KP(self);
	int i;
	if (self->health <= 0 || !k->kind || self->svflags & SVF_NOCLIENT || !enemy || enemy == self)
		return;
	if (K_NoWeapons ())
		return;
	if (k->state == DO_SCRIPT)
		return;
	if (k->hired)
	{
		if (!enemy->client)
			self->enemy = enemy;
		return;
	}
	k->angry = 2;
	if (!self->enemy || self->enemy->health <= 0)
	{
		self->enemy = enemy;
		k->shootAt = level.time + 0.3f + random () * 0.5f + k->reactdelay * 0.1f;
	}
	if (k->state != DO_FIGHT && k->state != DO_FLEE)
	{
		if (k->state == DO_SIT)
			K_Act (self, A_JUMPUP);
		else if (k->arm != ARM_MELEE)
			K_Act (self, A_DRAW);
		k->state = DO_FIGHT;
		k->until = level.time + 30;
		k->pathAt = 0;
		/* those who are cowards run */
		if (k->moral <= 1 && k->kind != K_DOG && (k->arm == ARM_MELEE || self->health < self->max_health / 2))
		{
			k->state = DO_FLEE;
			k->until = level.time + 8 + random () * 6;
		}
	}
	k->lastSeen = level.time;
	VectorCopy (enemy->s.origin, k->seenAt);
	if (!friends || !k->group)
		return;
	GroupTurns (k->group);
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
	{
		edict_t *e = &g_edicts[i];
		if (!e->inuse || !e->kp.kind || e == self || e->health <= 0 || e->kp.state == DO_FIGHT || e->kp.group != k->group)
			continue;
		if (Far (e, self) < 900 && ((k->localteam && e->kp.localteam && !strcmp (k->localteam, e->kp.localteam)) || K_See (e, self)))
			K_Angry (e, enemy, false);
	}
}
/* somebody makes a noise: those who wait for trouble go and look */
void K_Noise (edict_t *who, float radius)
{
	int i;
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
	{
		edict_t *e = &g_edicts[i];
		kp_t *k = KP(e);
		if (!e->inuse || !k->kind || e->health <= 0 || e->svflags & SVF_NOCLIENT || !K_Hostile (e, who) || Far (e, who) > radius)
			continue;
		if (k->state == DO_FIGHT || k->state == DO_FLEE || k->state == DO_SCRIPT || k->hired)
			continue;
		if (k->guard_target && Far (e, who) > 400)
			continue;
		if (K_See (e, who))
			K_Angry (e, who, true);
		else if (k->state != DO_SEARCH)
		{
			k->state = DO_SEARCH;
			k->until = level.time + 12;
			k->pathAt = 0;
			VectorCopy (who->s.origin, k->seenAt);
		}
	}
}
static void Look (edict_t *self)
{
	kp_t *k = KP(self);
	int i;
	edict_t *best = NULL;
	float bestDist = 1e9f, d;
	if (k->hired)
	{
		for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
		{
			edict_t *e = &g_edicts[i];
			if (!e->inuse || !e->kp.kind || e->health <= 0 || e->svflags & SVF_NOCLIENT || !K_Hostile (self, e))
				continue;
			/* who does not know of us yet is left alone until the boss begins */
			if (e->kp.state != DO_FIGHT && Far (e, self) > 250)
				continue;
			if ((d = Far (e, self)) < bestDist && d < 900 && K_See (self, e))
			{
				bestDist = d;
				best = e;
			}
		}
	}
	else
		for (i=1 ; i<globals.num_edicts ; i++)
		{
			edict_t *e = &g_edicts[i];
			vec3_t f, v;
			if (i > maxclients->value && !level.kp_gang)
				break;
			if (!e->inuse || (!e->client && !e->kp.hired) || e->health <= 0 || e->flags & FL_NOTARGET || !K_Hostile (self, e))
				continue;
			d = Far (self, e);
			if (d > 1400 || d >= bestDist)
				continue;
			AngleVectors (self->s.angles, f, NULL, NULL);
			VectorSubtract (e->s.origin, self->s.origin, v);
			VectorNormalize (v);
			if (DotProduct (f, v) < 0.25f && d > 90 && !(self->enemy == e && k->state == DO_FIGHT))
				continue;
			if (e->client && e->client->ps.pmove.pm_flags & PMF_DUCKED && d > 700)
				continue;
			if (K_See (self, e))
			{
				bestDist = d;
				best = e;
			}
		}
	if (best)
	{
		if (k->hired)
		{
			self->enemy = best;
			k->lastSeen = level.time;
			VectorCopy (best->s.origin, k->seenAt);
		}
		else
		{
			if (k->state != DO_FIGHT && k->state != DO_FLEE && level.time > k->talkUntil && k->kind != K_DOG)
			{
				K_Say (self, k->kind == K_BITCH ? va("actors/female/profanity/level2/f_cuss2-%d", 1 + rand () % 4)
					: va("actors/male/profanity/level2/cuss2-%d", 1 + rand () % 17), 1);
				k->talkUntil = level.time + 6 + random () * 6;
			}
			K_Angry (self, best, true);
			self->enemy = best;
		}
	}
}

/* ---- walking */
static void Turn (edict_t *self, float yaw)
{
	self->ideal_yaw = yaw;
	M_ChangeYaw (self);
}
static void Face (edict_t *self, const vec3_t to)
{
	vec3_t v;
	VectorSubtract (to, self->s.origin, v);
	Turn (self, vectoyaw (v));
}
static void OpenDoor (edict_t *self, float yaw)
{
	vec3_t f, e;
	trace_t t;
	yaw *= M_PI / 180;
	VectorSet (f, cos (yaw), sin (yaw), 0);
	VectorMA (self->s.origin, 48, f, e);
	t = gi.trace (self->s.origin, vec3_origin, vec3_origin, e, self, MASK_SOLID);
	if (t.ent && t.ent != world && !strncmp (t.ent->classname, "func_door", 9) && !t.ent->kp.key)
	{
		edict_t *door = t.ent->teammaster ? t.ent->teammaster : t.ent;
		if (door->use && door->moveinfo.state == 1)
			door->use (door, self, self);
	}
}
static qboolean Step (edict_t *self, float yaw, float dist)
{
	static const float side[] = { 0, 40, -40, 80, -80, 120, -120 };
	kp_t *k = KP(self);
	int i;
	float s = self->s.origin[0], t = self->s.origin[1];
	if (!self->groundentity && self->movetype == MOVETYPE_STEP)
		return true;
	if (level.time < k->stuck)      /* goes round something */
		yaw += k->turn;
	for (i=0 ; i<7 ; i++)
		if (SV_StepDirection (self, anglemod (yaw + side[i] * (k->turn < 0 ? -1 : 1)), dist))
		{
			if (!self->inuse)
				return false;
			if (i)
			{
				if (i == 1 || i == 3)
					OpenDoor (self, yaw);
				k->turn = side[i] * (k->turn < 0 ? -1 : 1) * 0.7f;
				k->stuck = level.time + 0.4f;
			}
			if (fabs (self->s.origin[0] - s) + fabs (self->s.origin[1] - t) < 1 && level.time > k->stuck + 1)
			{
				k->turn = rand () & 1 ? 60 : -60;
			}
			return true;
		}
	OpenDoor (self, yaw);
	k->turn = rand () & 1 ? 90 : -90;
	k->stuck = level.time + 0.5f;
	return false;
}
static int pathFrame;
/* one step on the way to a place; true: there */
static qboolean Go (edict_t *self, const vec3_t to, float dist, float near)
{
	kp_t *k = KP(self);
	vec3_t v;
	float d;
	VectorSubtract (to, self->s.origin, v);
	d = sqrt (v[0]*v[0] + v[1]*v[1]);
	if (d < near && fabs (v[2]) < 80)
		return true;
	if (level.time >= k->pathAt && pathFrame != level.framenum)
	{
		static vec3_t mins = { -14, -14, -4 }, maxs = { 14, 14, 24 };
		trace_t t = gi.trace (self->s.origin, mins, maxs, (float *)to, self, MASK_SOLID);
		k->pathAt = level.time + 1.2f + random () * 0.6f;
		k->paths = k->at = 0;
		if (t.fraction < 1 || fabs (v[2]) > 60)
		{
			pathFrame = level.framenum;
			K_NavPath (self, to);
			/* the first place may lie behind us */
			if (k->paths > 1)
			{
				vec3_t a, b;
				VectorCopy (k->path[1], a);
				VectorSubtract (a, self->s.origin, b);
				t = gi.trace (self->s.origin, mins, maxs, a, self, MASK_SOLID);
				if (t.fraction == 1 && fabs (b[2]) < 40)
					k->at = 1;
			}
		}
	}
	while (k->at < k->paths)
	{
		vec3_t a;
		VectorCopy (k->path[k->at], a);
		VectorSubtract (a, self->s.origin, v);
		v[2] = 0;
		if (VectorLength (v) > 28)
			break;
		k->at++;
		VectorSubtract (to, self->s.origin, v);
	}
	Step (self, vectoyaw (v), dist);
	return false;
}

/* ---- voices */
void K_Say (edict_t *self, const char *sound, float quiet)
{
	gi.sound (self, CHAN_VOICE, gi.soundindex (va("%s.wav", sound)), 1, quiet, 0);
}
static void Swear (edict_t *self)
{
	kp_t *k = KP(self);
	static const char *const m[] = { "diediedie", "diefuck", "eatlead1", "eatlead2", "fucker", "fuckyou1", "fuckyou2", "pieceshit", "ratfuck", "takesome" };
	static const char *const f[] = { "f_backoff", "f_die", "f_die2", "f_die3", "f_takethat", "infacemf" };
	if (level.time < k->talkUntil || k->kind == K_DOG)
		return;
	k->talkUntil = level.time + 5 + random () * 8;
	if (k->hired)
		K_Say (self, k->kind == K_BITCH ? va("actors/female/hiredgirl/orders/fighting/fight%d", 1 + rand () % 5) : va("actors/male/hiredguy/fighting/fight%d", 1 + rand () % 5), 1);
	else
		K_Say (self, k->kind == K_BITCH ? va("actors/female/fighting/%s", f[rand () % 6]) : va("actors/male/fighting/%s", m[rand () % 10]), 1);
}
static void Steps (edict_t *self)
{
	if (KP(self)->kind != K_DOG && (KP(self)->frame - KP(self)->first) % 3 == 1 && self->groundentity)
		gi.sound (self, CHAN_BODY, gi.soundindex (va("actors/player/step pavement/step%d.wav", 1 + (rand () & 3))), 0.5f, ATTN_IDLE, 0);
}

/* ---- fighting */
static void Shoot (edict_t *self)
{
	kp_t *k = KP(self);
	vec3_t start, dir, f, r, to;
	float far;
	if (!self->enemy)
		return;
	AngleVectors (self->s.angles, f, r, NULL);
	VectorCopy (self->s.origin, start);
	start[2] += 22;
	VectorMA (start, 24, f, start);
	VectorMA (start, 7, r, start);
	VectorCopy (self->enemy->s.origin, to);
	to[2] += self->enemy->viewheight * 0.6f;
	VectorSubtract (to, start, dir);
	far = VectorNormalize (dir);
	KF_Muzzle (start, 0);
	switch (k->arm)
	{
	case ARM_SHOTGUN:
		gi.sound (self, CHAN_WEAPON, gi.soundindex ("weapons/shotgun/shotgf1b.wav"), 0.55f, ATTN_NORM, 0);
		K_Bullet (self, start, dir, 5, 6, 0.07f, 8, MOD_SHOTGUN);
		k->clip -= 2;
		break;
	case ARM_TOMMY:
		gi.sound (self, CHAN_WEAPON, gi.soundindex (va("weapons/machinegun/machgf%db.wav", 1 + rand () % 5)), 0.55f, ATTN_NORM, 0);
		K_Bullet (self, start, dir, 6, 2, 0.06f, 1, MOD_MACHINEGUN);
		k->clip--;
		break;
	default:
		gi.sound (self, CHAN_WEAPON, gi.soundindex (va("weapons/pistol/pistolf%d.wav", 1 + rand () % 4)), 0.55f, ATTN_NORM, 0);
		K_Bullet (self, start, dir, k->hired ? 10 : 7, 2, far > 500 ? 0.06f : 0.045f, 1, MOD_BLASTER);
		k->clip--;
	}
}
static void Strike (edict_t *self)
{
	kp_t *k = KP(self);
	vec3_t v, dir;
	trace_t t;
	if (!self->enemy)
		return;
	gi.sound (self, CHAN_WEAPON, gi.soundindex (k->arm == ARM_BITE ? "actors/dog/dg_lunge.wav" : "weapons/melee/swing.wav"), 1, ATTN_NORM, 0);
	VectorSubtract (self->enemy->s.origin, self->s.origin, dir);
	if (VectorNormalize (dir) > 84)
		return;
	VectorMA (self->s.origin, 90, dir, v);
	t = gi.trace (self->s.origin, NULL, NULL, v, self, MASK_SHOT);
	if (!t.ent || !t.ent->takedamage)
		return;
	if (k->arm != ARM_BITE)
		gi.sound (t.ent, CHAN_AUTO, gi.soundindex ("weapons/melee/pipehitbody.wav"), 1, ATTN_NORM, 0);
	T_Damage (t.ent, self, self, dir, t.endpos, vec3_origin, k->arm == ARM_BITE ? 6 + rand () % 5 : 8 + rand () % 8, 60, 0, MOD_HIT);
}
static void Fight (edict_t *self)
{
	kp_t *k = KP(self);
	edict_t *e = self->enemy;
	float d, run = k->kind == K_DOG ? 30 : 22;
	qboolean see, near = k->arm == ARM_MELEE || k->arm == ARM_BITE;
	if (!e || !e->inuse || e->health <= 0)
	{
		self->enemy = NULL;
		k->state = k->hired ? DO_FOLLOW : DO_HOME;
		k->until = level.time + 20;
		k->pathAt = 0;
		return;
	}
	see = K_See (self, e);
	d = Far (self, e);
	if (see)
	{
		k->lastSeen = level.time;
		VectorCopy (e->s.origin, k->seenAt);
		if (d < 900)
			Swear (self);
	}
	else if (level.time - k->lastSeen > 2.5f && !k->once)
	{
		k->state = DO_SEARCH;
		k->until = level.time + 15;
		return;
	}
	if (k->act == A_MELEE)
	{
		Face (self, e->s.origin);
		if (k->frame - k->first == (k->last - k->first) / 2)
			Strike (self);
		return;
	}
	if (k->act == A_SHOOT)
	{
		Face (self, e->s.origin);
		if (k->arm == ARM_TOMMY ? k->burst > 0 : k->frame == k->first)
		{
			if (see && FacingIdeal (self))
				Shoot (self);
			k->burst--;
		}
		return;
	}
	if (Busy (k))
	{
		Face (self, e->s.origin);
		return;
	}
	if (near)
	{
		if (d < 66 && fabs (e->s.origin[2] - self->s.origin[2]) < 50)
		{
			Face (self, e->s.origin);
			if (level.time > k->shootAt && FacingIdeal (self))
			{
				K_Act (self, A_MELEE);
				k->shootAt = level.time + 0.7f + random () * 0.7f;
			}
			else
				K_Act (self, A_READY);
			return;
		}
		K_Act (self, A_RUNMELEE);
		Steps (self);
		Go (self, e->s.origin, run, 40);
		return;
	}
	if (k->clip <= 0 && k->arm != ARM_TOMMY)
	{
		k->clip = k->arm == ARM_SHOTGUN ? 10 : 10;
		K_Act (self, A_RELOAD);
		gi.sound (self, CHAN_WEAPON, gi.soundindex ("weapons/pistol/clip_in.wav"), 0.7f, ATTN_NORM, 0);
		return;
	}
	if (see && level.time > k->shootAt && d < (k->arm == ARM_SHOTGUN ? 420 : 1100))
	{
		Face (self, e->s.origin);
		if (FacingIdeal (self))
		{
			if (k->arm != ARM_TOMMY || k->burst <= 0)
			{
				if (k->burst <= 0)
					k->burst = k->arm == ARM_TOMMY ? 6 + rand () % 6 : k->arm == ARM_SHOTGUN ? 1 : 2 + rand () % 3;
			}
			K_Act (self, A_SHOOT);
			k->shootAt = level.time + (k->burst > 1 && k->arm != ARM_TOMMY ? 0.4f : k->arm == ARM_SHOTGUN ? 1.5f : 0.9f + random ());
			if (k->arm != ARM_SHOTGUN && rand () % 3 == 0)
				k->fireUntil = level.time + 1.5f;       /* moves aside afterwards */
		}
		else
			K_Act (self, A_STAND);
		return;
	}
	if (see && d < (k->arm == ARM_SHOTGUN ? 260 : 520) && !(k->guard_target == NULL && k->moral > 5 && d > 300))
	{
		if (level.time < k->fireUntil)
		{
			vec3_t v;
			float yaw;
			qboolean left = (int)(k->fireUntil * 3) & 1;
			VectorSubtract (e->s.origin, self->s.origin, v);
			yaw = vectoyaw (v);
			K_Act (self, left ? A_SIDE_L : A_SIDE_R);
			if (!M_walkmove (self, anglemod (yaw + (left ? 90 : -90)), 14))
				k->fireUntil = 0;
			Face (self, e->s.origin);
			return;
		}
		Face (self, e->s.origin);
		K_Act (self, A_STAND);
		return;
	}
	if (k->guard_target && see)
	{
		Face (self, e->s.origin);
		K_Act (self, A_STAND);
		return;
	}
	K_Act (self, A_RUN);
	Steps (self);
	Go (self, see ? e->s.origin : k->seenAt, run, 40);
}

/* ---- every tenth of a second */
static void NextCorner (edict_t *self)
{
	kp_t *k = KP(self);
	edict_t *c = self->goalentity;
	if (!c)
		return;
	if (c->wait > 0)
		k->idleAt = level.time + c->wait;
	if (c->kp.name)
		gi.sound (self, CHAN_VOICE, gi.soundindex (c->kp.name), 1, ATTN_NORM, 0);
	self->goalentity = c->target ? G_PickTarget (c->target) : NULL;
	if (!self->goalentity)
	{
		k->state = DO_STAND;
		VectorCopy (self->s.origin, k->home);
	}
}
static qboolean InTerritory (int group)
{
	int i;
	for (i=0 ; i<level.kp_visits ; i++)
		if (level.kp_visit[i].group == group && level.time - level.kp_visit[i].time < 0.5f)
			return true;
	return false;
}
static void Think (edict_t *self)
{
	kp_t *k = KP(self);
	edict_t *p = K_Near (self);
	float d;

	self->nextthink = level.time + FRAMETIME;
	if (self->linkcount != self->monsterinfo.linkcount)
	{
		self->monsterinfo.linkcount = self->linkcount;
		M_CheckGround (self);
	}
	M_CatagorizePosition (self);
	k->frame++;
	if (k->frame > k->last)
	{
		if (k->once)
		{
			k->once = 0;
			if (k->state == DO_SIT)
				K_Act (self, A_SIT);
			else
			{
				k->act = A_NONE;
				K_Act (self, k->state == DO_FIGHT && k->arm == ARM_MELEE ? A_READY : A_STAND);
			}
		}
		else if (k->act == A_STAND || k->act == A_SIT)
		{	/* another one of the kind */
			int act = k->act;
			k->act = A_NONE;
			K_Act (self, act);
		}
		else
			k->frame = k->first;
	}
	if (Busy (k) && k->state != DO_FIGHT && k->state != DO_SIT)
	{
		self->s.frame = k->frame;
		return;
	}
	d = p->inuse ? Far (self, p) : 1e9f;
	if (k->state != DO_SCRIPT && k->state != DO_FLEE && (level.framenum + self->s.number) % (k->state == DO_FIGHT ? 3 : 4) == 0)
		Look (self);

	switch (k->state)
	{
	case DO_FIGHT:
		Fight (self);
		break;
	case DO_FLEE:
		if (level.time >= k->pathAt)
		{
			K_NavAway (self, self->enemy ? self->enemy->s.origin : k->seenAt);
			k->pathAt = level.time + 4;
		}
		if (k->at < k->paths)
		{
			vec3_t to;
			VectorCopy (k->path[k->paths-1], to);
			k->pathAt = level.time + 4;
			K_Act (self, A_RUN);
			Steps (self);
			if (Go (self, to, 24, 30))
				k->pathAt = 0;
		}
		else
			K_Act (self, A_STAND);
		if (level.time > k->until && (!self->enemy || !K_See (self, self->enemy)))
		{
			k->angry = 0;
			self->enemy = NULL;
			k->state = DO_STAND;
			VectorCopy (self->s.origin, k->home);
		}
		break;
	case DO_SEARCH:
		K_Act (self, A_RUN);
		Steps (self);
		if (Go (self, k->seenAt, k->kind == K_DOG ? 28 : 20, 36) || level.time > k->until)
		{
			self->enemy = NULL;
			k->state = k->hired ? DO_FOLLOW : DO_HOME;
			k->until = level.time + 30;
			k->idleAt = level.time + 3;
			k->pathAt = 0;
		}
		break;
	case DO_FOLLOW:
		if (self->enemy && self->enemy->inuse && self->enemy->health > 0 && level.time - k->lastSeen < 6)
		{
			Fight (self);
			k->state = DO_FOLLOW;
			break;
		}
		self->enemy = NULL;
		if (!p->inuse || p->health <= 0)
			break;
		if (d > 100 && !(d < 160 && k->act == A_STAND))
		{
			qboolean run = d > 220 || (k->act == A_RUN && d > 130);
			K_Act (self, run ? A_RUN : A_WALK);
			if (run)
				Steps (self);
			Go (self, p->s.origin, run ? 23 : 10, 90);
			if (d > 1600 && !K_See (self, p) && p->groundentity)
			{	/* lost: comes round the corner behind us */
				vec3_t f, at;
				trace_t t;
				AngleVectors (p->s.angles, f, NULL, NULL);
				VectorMA (p->s.origin, -120, f, at);
				t = gi.trace (p->s.origin, self->mins, self->maxs, at, p, MASK_MONSTERSOLID);
				if (!t.startsolid && t.fraction > 0.5f)
				{
					VectorMA (p->s.origin, -120 * t.fraction + 8, f, self->s.origin);
					gi.linkentity (self);
				}
			}
		}
		else
		{
			K_Act (self, A_STAND);
			if (d < 40)
			{	/* makes room */
				vec3_t v;
				VectorSubtract (self->s.origin, p->s.origin, v);
				Step (self, vectoyaw (v), 10);
			}
			else
				Turn (self, self->ideal_yaw);
		}
		break;
	case DO_HOLD:
		if (self->enemy && self->enemy->inuse && self->enemy->health > 0 && level.time - k->lastSeen < 3)
		{
			char *g = k->guard_target;
			k->guard_target = "";
			Fight (self);
			k->guard_target = g;
			k->state = DO_HOLD;
			break;
		}
		self->enemy = NULL;
		K_Act (self, A_STAND);
		break;
	case DO_WALK:
		if (!self->goalentity)
		{
			k->state = DO_STAND;
			break;
		}
		if (level.time < k->idleAt || level.time < k->noticed)
		{
			K_Act (self, A_STAND);
			break;
		}
		K_Act (self, A_WALK);
		if (Go (self, self->goalentity->s.origin, 8, 24))
			NextCorner (self);
		break;
	case DO_HOME:
		if (level.time < k->idleAt)
		{
			K_Act (self, A_STAND);
			Turn (self, anglemod (k->homeYaw + 90 * sin (level.time)));
			break;
		}
		K_Act (self, A_WALK);
		if (Go (self, k->home, 8, 24) || level.time > k->until)
		{
			k->state = self->goalentity ? DO_WALK : DO_STAND;
			K_Act (self, A_STAND);
		}
		break;
	case DO_SIT:
		K_Act (self, A_SIT);
		break;
	case DO_SCRIPT:
		if (self->goalentity && level.time >= k->idleAt)
		{
			K_Act (self, A_WALK);
			if (Go (self, self->goalentity->s.origin, 9, 24))
				NextCorner (self);
			k->state = DO_SCRIPT;
		}
		else if (!k->once)
			K_Act (self, k->talked ? A_TALK : A_STAND);
		break;
	case DO_WARN:
		Face (self, p->s.origin);
		if (!k->once)
			K_Act (self, A_STAND);
		if (level.time > k->until)
		{
			if (d < 380 && InTerritory (k->group) && K_See (self, p))
			{
				if (++k->talked > 3)
					K_Angry (self, p, true);
				else
				{
					K_Act (self, A_INSULT);
					K_Say (self, k->kind == K_BITCH ? va("actors/female/profanity/level%d/f_cuss%d-%d", k->talked, k->talked, 1 + rand () % 3)
						: k->talked == 1 ? "actors/male/profanity/level1/beatit" : k->talked == 2 ? va("actors/male/profanity/level2/cuss2-%d", 1 + rand () % 17)
						: va("actors/male/profanity/level3/cuss3-%d", 1 + (rand () & 1)), 1);
					k->until = level.time + 4;
				}
			}
			else
			{
				k->state = self->goalentity ? DO_WALK : DO_STAND;
				k->noticed = level.time + 5;
			}
		}
		break;
	default:
		if (level.time < k->noticed && d < 260 && p->health > 0)
			Face (self, p->s.origin);
		else
			Turn (self, k->homeYaw);
		if (!k->once)
			K_Act (self, A_STAND);
		if (k->kind != K_DOG && (level.framenum + self->s.number) % 10 == 0)
			K_TalkIdle (self);
	}
	if ((k->state == DO_STAND || k->state == DO_WALK) && !k->hired && k->group > 1 && d < 300 && level.time > k->noticed && k->kind != K_DOG
		&& InTerritory (k->group) && K_See (self, p))
	{
		k->state = DO_WARN;
		k->until = level.time + 0.3f;
	}
	self->s.frame = k->frame;
	self->s.skinnum = k->clothes;
}

/* ---- pain and death */
int K_DamagePlace (edict_t *targ, vec3_t point, int damage)
{
	vec3_t v, f, r;
	float z, side;
	k_hitPlace = P_BODY;
	if (!KP(targ)->kind || KP(targ)->kind == K_DOG || (!point[0] && !point[1] && !point[2]))
		return damage;
	VectorSubtract (point, targ->s.origin, v);
	AngleVectors (targ->s.angles, f, r, NULL);
	z = v[2];
	side = DotProduct (v, r);
	if (z > 21)
	{
		k_hitPlace = P_HEAD;
		return damage * 5 / 2;
	}
	if (z < -2)
	{
		k_hitPlace = side > 0 ? P_RLEG : P_LLEG;
		return (damage * 3 + 3) / 4;
	}
	if (fabs (side) > 9)
	{
		k_hitPlace = side > 0 ? P_RARM : P_LARM;
		return (damage * 3 + 3) / 4;
	}
	return damage;
}
static void Wound (edict_t *self, int damage)
{
	kp_t *k = KP(self);
	int part = k_hitPlace == P_HEAD ? 0 : k_hitPlace >= P_RLEG ? 2 : 1, shift, n;
	if (k->kind == K_DOG)
	{
		n = self->health < self->max_health / 3 ? 2 : 1;
		k->clothes = k->clothes / 3 * 3 + n;
	}
	else
	{
		shift = 18 + part * 2;
		n = k->clothes >> shift & 3;
		if (n < 2)
			k->clothes += 1 << shift;
	}
	self->s.skinnum = k->clothes;
}
static void Pain (edict_t *self, edict_t *other, float kick, int damage)
{
	static const byte act[] = { A_PAIN_CHEST, A_PAIN_HEAD, A_PAIN_RARM, A_PAIN_LARM, A_PAIN_RLEG, A_PAIN_LLEG };
	kp_t *k = KP(self);
	int l;
	Wound (self, damage);
	if (k->hired && other->client)
	{
		if (++k->hurt == 1)
			K_Say (self, k->kind == K_BITCH ? "actors/female/hiredgirl/changemind" : va("actors/male/hiredguy/wounded/friendlyfire%d", 1 + (rand () & 1)), 1);
		if (k->hurt > 3)
		{
			k->hired = 0;
			k->leader = NULL;
			k->group = 999;
			k->state = DO_STAND;
		}
	}
	if (other != self && (other->client || other->kp.kind) && !(k->hired && other->client))
	{
		if (k->group < 2 && other->client)
			k->angry = 2;
		if (K_NoWeapons ())
			;
		else if (other->client || k->hired || other->kp.hired)
		{
			K_Angry (self, other, true);
			if (!self->enemy || k->hired || rand () % 3 == 0)
				self->enemy = other;
			if (!k->hired && k->moral < 4 && self->health < self->max_health / 4 && k->state == DO_FIGHT && rand () % 3 == 0)
			{
				k->state = DO_FLEE;
				k->until = level.time + 8;
				k->pathAt = 0;
			}
		}
	}
	if (level.time < self->pain_debounce_time)
		return;
	self->pain_debounce_time = level.time + 1.2f + random ();
	if (k->kind == K_DOG)
		K_Say (self, "actors/dog/dg_yelp", 1);
	else if (k->kind == K_BITCH)
		K_Say (self, va("actors/female/pain%d", 1 + (rand () & 3)), 1);
	else
	{
		l = self->health * 4 / (self->max_health ? self->max_health : 100);
		l = l < 0 ? 0 : l > 3 ? 3 : l;
		K_Say (self, va("actors/male/pain%d_%d", 25 * (l+1), 1 + (rand () & 1)), 1);
	}
	k->talkUntil = level.time + 2;
	if (k->state != DO_SCRIPT && (damage > 9 || k_hitPlace == P_HEAD || rand () % 3 == 0))
		K_Act (self, act[k_hitPlace]);
}
static void DeadThink (edict_t *self)
{
	kp_t *k = KP(self);
	if (k->frame < k->last)
		self->s.frame = ++k->frame;
	self->nextthink = level.time + FRAMETIME;
	if (k->frame >= k->last)
	{
		self->nextthink = level.time + 3;
		if (level.time - k->born > 90 && (Far (self, K_Near (self)) > 1200 || !K_See (self, K_Near (self))))
			G_FreeEdict (self);         /* they get dragged off after a while */
	}
}
static void DropThing (edict_t *self, const char *name, int count)
{
	gitem_t *it = FindItemByClassname ((char *)name);
	edict_t *e;
	if (!it)
		return;
	e = Drop_Item (self, it);
	if (e && count)
		e->count = count;
}
static void Die (edict_t *self, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point)
{
	kp_t *k = KP(self);
	self->deadflag = DEAD_DEAD;
	Wound (self, damage);
	if (k->state == DO_DEAD)
	{
		if (self->health < -80)
			K_Debris (self, "gib", 5);
		return;
	}
	k->state = DO_DEAD;
	k->born = level.time;
	if (k->hired)
		level.kp_gang--;
	k->hired = 0;
	self->takedamage = DAMAGE_YES;
	self->s.modelindex2 = 0;
	if (k->kind == K_DOG)
		K_Say (self, "actors/dog/dg_die", 1);
	else if (k_hitPlace != P_HEAD)
		K_Say (self, k->kind == K_BITCH ? va("actors/female/death%d", 1 + (rand () & 1)) : va("actors/male/death%d", 1 + (rand () & 3)), 1);
	k->act = A_NONE;
	K_Act (self, A_DEATH);
	self->s.frame = k->frame;
	VectorSet (self->mins, -16, -16, -24);
	VectorSet (self->maxs, 16, 16, -8);
	self->movetype = MOVETYPE_TOSS;
	self->svflags |= SVF_DEADMONSTER;
	self->think = DeadThink;
	self->nextthink = level.time + FRAMETIME;
	gi.linkentity (self);
	if (k->item)
		DropThing (self, k->item, 0);
	else if (k->arm == ARM_PISTOL)
		DropThing (self, "ammo_bullets", 5 + rand () % 6);
	if (k->arm == ARM_PISTOL && !K_Near (self)->client->pers.inventory[ITEM_INDEX(FindItem ("Pistol"))] && rand () % 3 == 0)
		DropThing (self, "weapon_pistol", 0);
	if (k->arm == ARM_SHOTGUN && k->kind == K_PUNK && !K_Near (self)->client->pers.inventory[ITEM_INDEX(FindItem ("Shotgun"))] && rand () % 2 == 0)
		DropThing (self, "weapon_shotgun", 0);
	if (self->deathtarget)
	{
		char *t = self->target;
		self->target = self->deathtarget;
		G_UseTargets (self, attacker);
		self->target = t;
	}
}
/* crouched over somebody who is dead */
qboolean K_Search (edict_t *player)
{
	int i;
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
	{
		edict_t *e = &g_edicts[i];
		if (!e->inuse || !e->kp.kind || e->kp.state != DO_DEAD || e->kp.searched || Far (e, player) > 72)
			continue;
		e->kp.searched = 1;
		if (e->kp.cash > 0)
		{
			player->client->pers.kp.cash += e->kp.cash;
			K_Text (player, va("$%d", e->kp.cash));
			gi.sound (player, CHAN_ITEM, gi.soundindex ("world/pickups/cash.wav"), 1, ATTN_NORM, 0);
			if (rand () % 3 == 0)
				K_Say (player, va("actors/player/male/money%d", 1 + (rand () & 1)), 1);
		}
		else
		{
			K_Text (player, "Nothing");
			if (rand () & 1)
				K_Say (player, va("actors/player/male/nomoney%d", 1 + (rand () & 1)), 1);
		}
		return true;
	}
	return false;
}

/* ---- the beginning */
static const char *Weapon (int kind, int arm)
{
	if (kind == K_DOG)
		return NULL;
	if (kind == K_PUNK)
		return arm == ARM_SHOTGUN ? "shotgun" : arm == ARM_MELEE ? NULL : "gun";
	if (arm == ARM_MELEE)
		return "pipe";
	return kind == K_BITCH ? "gun" : "r_pstl";
}
const char *K_Body (int kind) { return Body (kind); }
const char *K_WeaponModel (int kind, int arm) { return va("models/actors/%s/%s.mdx", k_kinds[kind], Weapon (kind, arm)); }
static void Appear (edict_t *self)
{
	kp_t *k = KP(self);
	KillBox (self);
	self->svflags &= ~SVF_NOCLIENT;
	self->solid = SOLID_BBOX;
	self->takedamage = DAMAGE_AIM;
	self->movetype = MOVETYPE_STEP;
	self->use = K_CastUse;
	self->think = Think;
	self->nextthink = level.time + FRAMETIME + random () * 0.1f;
	self->s.origin[2] += 1;
	if (k->state != DO_SIT)
		M_droptofloor (self);
	gi.linkentity (self);
	k->born = level.time;
	VectorCopy (self->s.origin, k->home);
	VectorCopy (self->s.origin, self->s.old_origin);
	if (self->target && k->state != DO_SIT)
	{
		self->goalentity = G_PickTarget (self->target);
		if (self->goalentity)
			k->state = DO_WALK;
	}
	K_TalkSpawn (self);
}
static void AppearUse (edict_t *self, edict_t *other, edict_t *activator)
{
	Appear (self);
	if (KP(self)->group >= 60 && activator && activator->client)
	{	/* they were called because of us */
		KP(self)->state = KP(self)->state == DO_SIT ? DO_SIT : DO_SEARCH;
		KP(self)->until = level.time + 20;
		VectorCopy (activator->s.origin, KP(self)->seenAt);
	}
}
void K_CastUse (edict_t *self, edict_t *other, edict_t *activator)
{
	if (activator && activator->client && GroupHostile (KP(self)->group))
		K_Angry (self, activator, false);
}
void K_CastPrecache (int kind, int arm, int skins)
{
	const char *w = Weapon (kind, arm);
	gi.modelindex ((char *)Body (kind));
	if (w)
		gi.modelindex (va("models/actors/%s/%s.mdx", k_kinds[kind], w));
}
void K_CastSpawn (edict_t *self)
{
	kp_t *k = KP(self);
	const char *w;
	int a = 1, b = 1, c = 1, i;
	if (deathmatch->value)
	{
		G_FreeEdict (self);
		return;
	}
	if (!k->kind)
	{
		static const char *const names[K_KINDS] = { "", "cast_thug", "cast_punk", "cast_runt", "cast_bitch", "cast_thug_sit", "cast_dog" };
		for (i=1 ; i<K_KINDS ; i++)
			if (!strcmp (self->classname, names[i]))
				k->kind = i;
		k->arm = k->kind == K_DOG ? ARM_BITE : self->spawnflags & 64 ? ARM_MELEE : self->spawnflags & 128 ? ARM_SHOTGUN : k->kind == K_PUNK ? ARM_TOMMY : ARM_PISTOL;
		if (k->artskins)
			sscanf (k->artskins, "%d %d %d", &a, &b, &c);
		k->clothes = k->kind == K_DOG ? (k->skin > 1 ? 3 : 0) : (a & 63) | (b & 63) << 6 | (c & 63) << 12;
		if (st.item)
			k->item = st.item;
	}
	self->item = NULL;
	K_CastPrecache (k->kind, k->arm, k->clothes);
	self->s.modelindex = gi.modelindex ((char *)Body (k->kind));
	w = Weapon (k->kind, k->arm);
	self->s.modelindex2 = w ? gi.modelindex (va("models/actors/%s/%s.mdx", k_kinds[k->kind], w)) : 0;
	self->s.skinnum = k->clothes;
	self->s.renderfx |= RF_MINLIGHT;
	VectorSet (self->mins, -16, -16, -24);
	VectorSet (self->maxs, 16, 16, k->kind == K_DOG ? 16 : 48);
	self->viewheight = k->kind == K_DOG ? 8 : 34;
	self->svflags |= SVF_MONSTER;
	self->clipmask = MASK_MONSTERSOLID;
	self->mass = 200;
	self->yaw_speed = 35;
	if (!self->health)
		self->health = k->kind == K_DOG ? 40 : k->hired ? 150 : 70 + k->moral * 6;
	self->max_health = self->health;
	self->gib_health = -200;
	self->pain = Pain;
	self->die = Die;
	k->clip = 10;
	k->homeYaw = self->s.angles[YAW];
	self->ideal_yaw = k->homeYaw;
	k->state = k->kind == K_SITTER ? DO_SIT : DO_STAND;
	k->last = -1;
	if (k->group == 999)
		k->group = 100;
	K_Act (self, k->state == DO_SIT ? A_SIT : A_STAND);
	k->frame = k->first + rand () % (k->last - k->first + 1);
	self->s.frame = k->frame;
	if (self->spawnflags & 2 && self->targetname)
	{
		self->svflags |= SVF_NOCLIENT;
		self->solid = SOLID_NOT;
		self->movetype = MOVETYPE_NONE;
		self->use = AppearUse;
		gi.linkentity (self);
		return;
	}
	gi.linkentity (self);
	/* the ground may be a thing that is spawned later */
	self->think = Appear;
	self->nextthink = level.time + 2 * FRAMETIME;
}

/* ---- the gang goes along */
void K_GangSave (edict_t *player)
{
	int i, n = 0;
	kpers_t *s = &player->client->pers.kp;
	memset (s->gang, 0, sizeof(s->gang));
	for (i=maxclients->value+1 ; i<globals.num_edicts && n<2 ; i++)
	{
		edict_t *e = &g_edicts[i];
		if (!e->inuse || !e->kp.hired || e->health <= 0 || e->kp.state == DO_HOLD || Far (e, player) > 900)
			continue;
		s->gang[n].kind = e->kp.kind;
		s->gang[n].arm = e->kp.arm;
		s->gang[n].clothes = e->kp.clothes;
		s->gang[n].health = e->health;
		s->gang[n].max_health = e->max_health;
		s->gang[n].script = e->kp.script;
		Com_sprintf (s->gang[n].name, sizeof(s->gang[n].name), "%s", e->kp.name ? e->kp.name : "");
		n++;
		G_FreeEdict (e);            /* the level keeps its people when we come back */
		level.kp_gang--;
	}
}
void K_GangLoad (edict_t *player)
{
	static const short place[][2] = { {-48,40}, {-48,-40}, {-80,0}, {0,56}, {0,-56}, {56,40}, {56,-40}, {64,0} };
	kpers_t *s = &player->client->pers.kp;
	int i, k;
	for (i=0 ; i<2 ; i++)
	{
		edict_t *e;
		vec3_t f, r, at;
		trace_t t;
		if (!s->gang[i].kind)
			continue;
		AngleVectors (player->s.angles, f, r, NULL);
		e = G_Spawn ();
		e->classname = "gang";
		e->kp.kind = s->gang[i].kind;
		e->kp.arm = s->gang[i].arm;
		e->kp.clothes = s->gang[i].clothes;
		e->kp.group = 1;
		e->kp.moral = 6;
		e->kp.hired = 1;
		e->health = s->gang[i].health;
		if (s->gang[i].name[0])
		{
			e->kp.name = gi.TagMalloc (16, TAG_LEVEL);
			strcpy (e->kp.name, s->gang[i].name);
		}
		for (k=0 ; k<8 ; k++)
		{
			VectorMA (player->s.origin, place[(k+i)%8][0], f, at);
			VectorMA (at, place[(k+i)%8][1], r, at);
			t = gi.trace (player->s.origin, player->mins, player->maxs, at, player, MASK_PLAYERSOLID);
			if (t.fraction == 1 && !t.startsolid)
				break;
		}
		VectorCopy (at, e->s.origin);
		VectorCopy (player->s.angles, e->s.angles);
		K_CastSpawn (e);
		e->max_health = s->gang[i].max_health;
		e->nextthink = level.time + 0.2f * (i + 1);
		e->kp.hired = 1;
		level.kp_gang++;
		s->gang[i].kind = 0;
	}
}

/* the client asks for it while it loads a level */
int Com_ServerState (void);
void R_ActorSkins (int actor, int skin);
void K_Skins (void)
{
	int i;
	if (!Com_ServerState ())
		return;                 /* somebody else has the game: they load when they are seen */
	for (i=1 ; globals.edicts && i<=maxclients->value ; i++)
		if (g_edicts[i].inuse && g_edicts[i].client->kp_body)
			R_ActorSkins (g_edicts[i].client->kp_body, g_edicts[i].kp.clothes);
	for (i=1 ; i<globals.num_edicts ; i++)
		if (g_edicts[i].inuse && g_edicts[i].kp.kind && g_edicts[i].kp.kind != K_DOG)
			R_ActorSkins (g_edicts[i].kp.kind, g_edicts[i].kp.clothes);
}
