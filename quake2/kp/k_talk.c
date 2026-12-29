/* Talking: two buttons, friendly or not. Who somebody is decides what he says to that. People in the
 * first group can be hired. GPL-2.0-or-later. */
#include "k_local.h"

enum { WHO_ANY, WHO_MAGIC, WHO_LEROY, WHO_BETTY, WHO_BETH, WHO_LISA, WHO_LAMONT, WHO_MONA, WHO_LENNY, WHO_MOMO, WHO_SHARKY, WHO_BERNIE };
static const struct { const char *name; int who; } people[] = {
	{ "magicj", WHO_MAGIC }, { "leroy", WHO_LEROY }, { "betty", WHO_BETTY }, { "beth", WHO_BETH }, { "lisa", WHO_LISA },
	{ "lamont", WHO_LAMONT }, { "mona", WHO_MONA }, { "lenny", WHO_LENNY }, { "momo", WHO_MOMO }, { "sharky", WHO_SHARKY } };

enum { STORY_CROWBAR = 1, STORY_WATCH = 2, STORY_KEY = 4, STORY_COVER = 8, STORY_ASKED = 16 };
enum { DO_NOTHING, GIVE_CROWBAR, GIVE_KEY, OPEN_BAR, HIRE };

static struct { edict_t *who; char sound[MAX_QPATH]; float time; int then; } later[8];
static void Later (edict_t *who, const char *sound, float after, int then)
{
	int i;
	for (i=0 ; i<7 && later[i].who ; i++) ;
	later[i].who = who;
	Com_sprintf (later[i].sound, sizeof(later[i].sound), "%s", sound);
	later[i].time = level.time + after;
	later[i].then = then;
}
static void Mouth (edict_t *self, const char *sound, int act)
{
	kp_t *k = KP(self);
	if (sound[0])
		K_Say (self, sound, 1);
	if (act && k->state != DO_FIGHT && k->state != DO_SIT && k->state != DO_FLEE)
		K_Act (self, act);
	k->talkUntil = level.time + 3;
}
static const char *Voice (edict_t *self, const char *man, int men, const char *woman, int women)
{
	return KP(self)->kind == K_BITCH ? va("actors/female/%s%d", woman, 1 + rand () % women) : va("actors/male/%s%d", man, 1 + rand () % men);
}
static const char *Hired (edict_t *self, const char *what)
{
	return va("actors/%s/%s", KP(self)->kind == K_BITCH ? "female/hiredgirl" : "male/hiredguy", what);
}
void K_TalkSpawn (edict_t *self)
{
	int i;
	if (KP(self)->hired)
		KP(self)->state = DO_FOLLOW;
	if (!KP(self)->name)
		return;
	for (i=0 ; i<sizeof(people)/sizeof(people[0]) ; i++)
		if (!Q_stricmp (KP(self)->name, (char *)people[i].name))
			KP(self)->script = people[i].who;
}
static qboolean Has (edict_t *p, const char *item) { return p->client->pers.inventory[ITEM_INDEX(FindItemByClassname ((char *)item))] > 0; }
static qboolean Armed (edict_t *p)
{
	return p->client->pers.weapon && p->client->pers.weapon->weapmodel >= W_PISTOL && !K_NoWeapons () && !p->client->kp_holster;
}

/* somebody in front of the player */
edict_t *K_TalkTo (edict_t *p)
{
	int i;
	edict_t *best = NULL;
	float bestScore = 0.8f;
	vec3_t f, v;
	AngleVectors (p->client->v_angle, f, NULL, NULL);
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
	{
		edict_t *e = &g_edicts[i];
		float d, s;
		if (!e->inuse || !e->kp.kind || e->health <= 0 || e->svflags & SVF_NOCLIENT || e->kp.kind == K_DOG)
			continue;
		VectorSubtract (e->s.origin, p->s.origin, v);
		d = VectorNormalize (v);
		if (d > 260)
			continue;
		s = DotProduct (f, v) - d * 0.0004f;
		if (s > bestScore && K_See (p, e))
		{
			bestScore = s;
			best = e;
		}
	}
	return best;
}

static void Person (edict_t *self, edict_t *p, qboolean friendly)
{
	kp_t *k = KP(self);
	kpers_t *s = &p->client->pers.kp;
	static const char *const lisa[] = { "needgun", "findpiece", "pawnomatic1", "pawnomatic2", "getstrapped", "toughbastards", "tearup", "ripshreds" };
	static const char *const beth[] = { "gamegoing", "radioloud", "distracted", "notgoback", "pullshit" };
	int n = k->talked++;
	if (!friendly && k->script != WHO_LENNY && k->script != WHO_MOMO)
	{
		k->angry += k->moral >= 4 ? 0.34f : 0.2f;
		if (k->script == WHO_LEROY)
		{
			static const char *const l[] = { "mybitch1", "stepoff", "fuckyou", "warned", "die" };
			Later (self, va("actors/skidrow/leroy/%s", l[n > 4 ? 4 : n]), 1.6f, 0);
		}
		else if (k->script == WHO_MAGIC)
			Later (self, n & 1 ? "actors/skidrow/magicj/fuckshit" : "actors/skidrow/magicj/fuckup", 1.6f, 0);
		else if (k->script == WHO_MONA)
			Later (self, va("actors/female/mona/angry%d", 1 + n % 5), 1.6f, 0);
		else
			Later (self, k->kind == K_BITCH ? va("actors/female/profanity/level1/f_cuss1-%d", 1 + rand () % 5) : va("actors/male/profanity/level1/cuss1-%d", 1 + rand () % 10), 1.6f, 0);
		if (k->angry >= 1 && k->moral >= 4)
			K_Angry (self, p, true);
		return;
	}
	switch (k->script)
	{
	case WHO_MAGIC:
		if (Armed (p))
			Later (self, "actors/skidrow/magicj/piecedown", 1.2f, 0);
		else if (s->story & STORY_CROWBAR)
			Later (self, n & 1 ? "actors/skidrow/magicj/rottenboards" : "actors/skidrow/magicj/beback", 1.5f, 0);
		else if (!(s->story & STORY_ASKED))
		{
			s->story |= STORY_ASKED;
			Later (self, "actors/skidrow/magicj/gimmedollar", 1.5f, 0);
		}
		else if (s->cash < 1)
		{
			K_Say (p, "actors/player/male/p_nodollar", 1);
			Later (self, "actors/skidrow/magicj/getbacktome", 1.8f, 0);
		}
		else
		{
			s->cash--;
			K_Say (p, "actors/player/male/p_heresdollar", 1);
			Later (self, "actors/skidrow/magicj/gotdollar", 1.8f, 0);
			Later (self, "actors/skidrow/magicj/crowbar", 4.5f, GIVE_CROWBAR);
			s->story |= STORY_CROWBAR;
		}
		return;
	case WHO_LEROY:
		Later (self, n & 1 ? "actors/skidrow/leroy/cool" : "actors/skidrow/leroy/whatsup", 1.5f, 0);
		return;
	case WHO_BETH:
		Later (self, Armed (p) ? n & 1 ? "actors/female/beth_specific/droppiece" : "actors/female/beth_specific/putaway" : va("actors/female/beth_specific/%s", beth[n % 5]), 1.5f, 0);
		return;
	case WHO_LISA:
		Later (self, va("actors/female/lisa_specific/%s", lisa[n % 8]), 1.5f, 0);
		return;
	case WHO_LAMONT:
		Later (self, n & 1 ? "actors/male/lamont/lookinat1" : "actors/male/lamont/fuckinprob", 1.5f, 0);
		return;
	case WHO_MONA:
		Later (self, va("actors/female/mona/%s%d", n & 1 ? "lamont" : "lenny", 1 + n / 2 % 4), 1.5f, 0);
		return;
	case WHO_LENNY:
		if (!friendly)
			Later (self, "actors/male/lenny/leave", 1.5f, 0);
		else if (s->story & STORY_KEY)
			Later (self, n & 1 ? "actors/male/lenny/thanks2" : "actors/male/lenny/wallsafe", 1.5f, 0);
		else if (Has (p, "item_watch"))
		{
			Later (self, "actors/male/lenny/gotwatch", 1.2f, 0);
			Later (self, "actors/male/lenny/thanks1", 4, GIVE_KEY);
			Later (self, "actors/male/lenny/key", 7, 0);
			Later (self, "actors/male/lenny/wallsafe", 11, 0);
			s->story |= STORY_KEY;
		}
		else
		{
			static const char *const l[] = { "intro", "intro2", "stole1", "watch1", "watch2", "killhim", "watch3", "stole2" };
			Later (self, va("actors/male/lenny/%s", l[n % 8]), 1.5f, 0);
			s->story |= STORY_WATCH;
		}
		return;
	case WHO_MOMO:
		if (!friendly)
			Later (self, va("actors/male/momo/hostile%d", 1 + (rand () & 1)), 1.5f, 0);
		else if (Armed (p))
			Later (self, "actors/male/momo/shoot1", 1.2f, 0);
		else if (s->story & STORY_COVER)
			Later (self, "actors/male/momo/welcome", 1.2f, OPEN_BAR);
		else if (!(k->shown & 1))
		{
			k->shown |= 1;
			Later (self, "actors/male/momo/cover1", 1.5f, 0);
			K_Text (p, "$5");
		}
		else if (s->cash >= 5)
		{
			s->cash -= 5;
			s->story |= STORY_COVER;
			K_Say (p, "actors/player/male/heresmoney", 1);
			Later (self, "actors/male/momo/goin", 2, OPEN_BAR);
		}
		else
		{
			K_Say (p, va("actors/player/male/nomoney%d", 1 + (rand () & 1)), 1);
			Later (self, va("actors/male/momo/comeback%d", 1 + (rand () & 1)), 2, 0);
		}
		return;
	}
	if (k->group == 1 && k->cash < 0 && !k->hired)
	{
		int price = -k->cash;
		if (level.kp_gang >= 2)
			Later (self, Hired (self, "full1"), 1.5f, 0);
		else if (!(k->shown & 1))
		{
			int say = price <= 10 ? 10 : price <= 25 ? 25 : price <= 50 ? 50 : price <= 75 ? 75 : 100;
			k->shown |= 1;
			Later (self, Hired (self, va("%dbucks%d", say, 1 + (rand () & 1))), 1.5f, 0);
			K_Text (p, va("$%d", price));
		}
		else if (s->cash < price)
		{
			K_Say (p, va("actors/player/male/nomoney%d", 1 + (rand () & 1)), 1);
			Later (self, Hired (self, k->kind == K_BITCH ? "comeback1" : "comeback"), 2, 0);
		}
		else
		{
			s->cash -= price;
			k->cash = price;
			K_Say (p, "actors/player/male/heresmoney", 1);
			Later (self, Hired (self, va("gotcash%d", 1 + (rand () & 1))), 2, HIRE);
		}
		return;
	}
	if (KP(self)->kind == K_BITCH)
	{
		static const char *const f[] = { "alright", "cool", "goingon", "hanging", "heybaby", "new", "whatdo", "whatgot", "ok", "scared", "weapon1", "seennothing" };
		Later (self, va("actors/female/neutral/%s", Armed (p) && n < 1 ? "pistol" : f[rand () % 12]), 1.5f, 0);
	}
	else
		Later (self, Armed (p) && n < 2 ? va("actors/male/specific/weapon%d", 1 + rand () % 3) : va("actors/male/neutral/talk%d", 1 + rand () % 16), 1.5f, 0);
}
void K_Talk (edict_t *p, qboolean friendly)
{
	edict_t *e;
	kp_t *k;
	if (p->health <= 0 || level.time < p->client->kp_talk)
		return;
	p->client->kp_talk = level.time + 1.2f;
	e = K_TalkTo (p);
	K_Say (p, friendly ? va("actors/player/male/neutral/play%d", 1 + rand () % 10)
		: va("actors/player/male/profanity/level%d/cuss%d-%d", 1 + (rand () & 1), 1, 1 + rand () % 10), 1);
	if (!friendly)
		K_Say (p, va("actors/player/male/profanity/level1/cuss1-%d", 1 + rand () % 10), 1);
	if (!e)
		return;
	k = KP(e);
	if (k->state == DO_FIGHT || k->state == DO_FLEE || k->state == DO_SEARCH || k->state == DO_SCRIPT || k->script == WHO_SHARKY)
		return;
	k->noticed = level.time + 8;
	if (k->hired)
	{
		if (friendly)
			K_Order (p, k->state == DO_HOLD ? 1 : 0);
		return;
	}
	if (k->group > 1 && k->script == WHO_ANY)
	{	/* the gangs do not like to be spoken to */
		k->state = DO_WARN;
		k->until = level.time + 1.5f;
		if (!friendly && ++k->talked > 2)
			K_Angry (e, p, true);
		return;
	}
	Person (e, p, friendly);
}
/* what they say by themselves; about once a second for each */
void K_TalkIdle (edict_t *self)
{
	kp_t *k = KP(self);
	edict_t *p = K_Near (self);
	kpers_t *s;
	vec3_t v;
	float d;
	if (!p->inuse || p->health <= 0 || level.time < k->talkUntil || k->hired)
		return;
	s = &p->client->pers.kp;
	VectorSubtract (self->s.origin, p->s.origin, v);
	d = VectorLength (v);
	if (d > 420 || !K_See (self, p))
		return;
	if (d < 170 && !(k->shown & 2))
	{
		k->shown |= 2;
		k->noticed = level.time + 6;
		k->talkUntil = level.time + 6;
		switch (k->script)
		{
		case WHO_MAGIC: Mouth (self, s->story & STORY_CROWBAR ? "actors/skidrow/magicj/beback" : "actors/skidrow/magicj/gimmedollar", A_TALK); s->story |= STORY_ASKED; return;
		case WHO_LENNY: Mouth (self, Has (p, "item_watch") ? "actors/male/lenny/gotwatch" : s->story & STORY_KEY ? "actors/male/lenny/great" : "actors/male/lenny/intro", A_TALK); return;
		case WHO_MOMO: Mouth (self, s->story & STORY_COVER ? "actors/male/momo/iamback" : "actors/male/momo/cover1", A_TALK);
			if (!(s->story & STORY_COVER))
			{
				k->shown |= 1;
				K_Text (p, "$5");
			}
			return;
		case WHO_LEROY: Mouth (self, "actors/skidrow/leroy/whatsup", A_TALK); return;
		case WHO_BETH: Mouth (self, "actors/female/beth_specific/gamegoing", A_TALK); return;
		case WHO_LISA: Mouth (self, "actors/female/lisa_specific/needgun", A_TALK); return;
		case WHO_MONA: Mouth (self, "actors/female/mona/nobar1", A_TALK); return;
		case WHO_SHARKY: return;
		}
		if (k->group < 2)
		{
			Mouth (self, k->kind == K_BITCH ? "actors/female/neutral/heybaby" : va("actors/male/neutral/talk%d", 1 + rand () % 16), A_TALK);
			return;
		}
	}
	if (rand () % 8)
		return;
	k->talkUntil = level.time + 8 + rand () % 10;
	switch (k->script)
	{
	case WHO_MAGIC: Mouth (self, va("actors/skidrow/magicj/idle%d", 1 + (rand () & 3)), A_TALK); break;
	case WHO_LENNY: Mouth (self, va("actors/male/lenny/idle%d", 1 + rand () % 6), A_TALK); break;
	case WHO_MOMO: Mouth (self, va("actors/male/momo/idle%d", 1 + (rand () & 3)), A_TALK); break;
	case WHO_LEROY: Mouth (self, va("actors/skidrow/leroy/conv%d", 1 + rand () % 11), A_TALK); break;
	case WHO_BETTY: Mouth (self, "actors/female/ambient/uhuh", A_TALK); break;
	case WHO_SHARKY: return;
	default:
		if (k->kind == K_BITCH)
		{
			static const char *const f[] = { "baby", "cmon", "ohyeah", "shit", "talkinbout", "thatsit", "thatsright", "uhuh" };
			Mouth (self, va("actors/female/ambient/%s", f[rand () & 7]), A_TALK);
		}
		else
			Mouth (self, va("actors/male/ambient/conv%d", rand () % 20), A_TALK);
	}
	k->talkUntil = level.time + 8 + rand () % 10;
}
void K_Order (edict_t *p, int order)     /* 0 stay, 1 follow me, 2 attack him */
{
	static const char *const player[] = { "hold/hold", "followme/follow", "moveout/moveout" };
	int i, n = 0;
	edict_t *victim = NULL;
	if (order == 2)
	{
		vec3_t f, s, e;
		trace_t t;
		AngleVectors (p->client->v_angle, f, NULL, NULL);
		VectorCopy (p->s.origin, s);
		s[2] += p->viewheight;
		VectorMA (s, 2000, f, e);
		t = gi.trace (s, NULL, NULL, e, p, MASK_SHOT);
		victim = t.ent && t.ent->kp.kind && t.ent->health > 0 && !t.ent->kp.hired ? t.ent : NULL;
	}
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
	{
		edict_t *e = &g_edicts[i];
		if (!e->inuse || !e->kp.hired || e->health <= 0)
			continue;
		if (order == 0)
		{
			e->kp.state = DO_HOLD;
			e->enemy = NULL;
		}
		else
		{
			e->kp.state = DO_FOLLOW;
			e->kp.pathAt = 0;
			if (victim)
			{
				e->enemy = victim;
				e->kp.lastSeen = level.time + 4;
				VectorCopy (victim->s.origin, e->kp.seenAt);
				victim->kp.angry = 2;
			}
		}
		if (!n++)
			Later (e, order ? va("actors/%s", e->kp.kind == K_BITCH ? va("female/hiredgirl/orders/followme/response%d", 1 + rand () % 5) : va("male/hiredguy/orders/response%d", 1 + rand () % 5))
				: e->kp.kind == K_BITCH ? "actors/female/hiredgirl/orders/hold/alright" : va("actors/male/hiredguy/waiting%d", 1 + (rand () & 1)), 1.4f, 0);
	}
	if (n)
		K_Say (p, va("actors/player/male/%s%d", player[order], 1 + rand () % 5), 1);
}
static void Give (edict_t *p, const char *item)
{
	gitem_t *it = FindItemByClassname ((char *)item);
	p->client->pers.inventory[ITEM_INDEX(it)]++;
	if (it->use && it->flags & IT_WEAPON)
		it->use (p, it);
	p->client->ps.stats[STAT_PICKUP_STRING] = CS_ITEMS + ITEM_INDEX(it);
	p->client->ps.stats[STAT_PICKUP_ICON] = gi.imageindex (it->icon);
	p->client->pickup_msg_time = level.time + 3;
	gi.sound (p, CHAN_ITEM, gi.soundindex ("world/pickups/generic.wav"), 1, ATTN_NORM, 0);
}
void K_TalkForget (void) { memset (later, 0, sizeof(later)); }
/* what they are about to say or do */
void K_Frame (void)
{
	int i;
	edict_t *p, *e;
	if (level.time < 0.3f)
		memset (later, 0, sizeof(later));
	for (i=0 ; i<8 ; i++)
	{
		e = later[i].who;
		if (!e || level.time < later[i].time)
			continue;
		later[i].who = NULL;
		p = K_Near (e);
		if (!e->inuse || e->health <= 0 || !p->inuse || !e->kp.kind)
			continue;
		if (e->kp.state != DO_FIGHT)
			Mouth (e, later[i].sound, strstr (later[i].sound, "cuss") ? A_INSULT : later[i].then ? A_YES : A_TALK);
		switch (later[i].then)
		{
		case GIVE_CROWBAR:
			Give (p, "weapon_crowbar");
			break;
		case GIVE_KEY:
			p->client->pers.inventory[ITEM_INDEX(FindItemByClassname ("item_watch"))] = 0;
			Give (p, "key_key4");
			e->kp.item = NULL;
			break;
		case OPEN_BAR:
			for (e=NULL ; (e = G_Find (e, FOFS(targetname), "bardoor_sr")) ; )
				e->kp.key = 0;
			break;
		case HIRE:
			e->kp.hired = 1;
			e->kp.leader = p;
			e->kp.state = DO_FOLLOW;
			e->kp.angry = 0;
			e->kp.pathAt = 0;
			e->max_health = 150;
			e->health = 150;
			level.kp_gang++;
			if (e->kp.kind != K_BITCH)
				Later (e, va("actors/male/hiredguy/hired%d", 1 + rand () % 3), 2.5f, 0);
			break;
		}
	}
}
