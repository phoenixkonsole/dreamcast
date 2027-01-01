/* Pictures in the air: lights that shine, fire, smoke, blood, sparks. And the fog, the flashlight, the
 * end of the demo. GPL-2.0-or-later. */
#include "../../engine/quake2/client/client.h"
#include "k_fx.h"

void R_Fog (float density, float r, float g, float b);
void M_PushMenu (void (*draw) (void), const char *(*key) (int k));
void M_ForceMenuOff (void);
void K_Skins (void);
void M_Menu_Main_f (void);

enum { P_CORONA, P_FIRE, P_SMOKE, P_BLOOD, P_SPARK, P_MUZZLE, P_EXPLODE, P_FLAME, P_COUNT };
static const char *const names[P_COUNT] = { "corona", "fire", "smoke/smokeanim1", "blood/blood1", "bullet1", "muzz1", "explode/explode1", "fthrow1" };
static struct image_s *pic[P_COUNT];

typedef struct { vec3_t at, vel; float born, life, size, grow, roll, turn, alpha, gravity; int kind, colour; } bit_t;
#define BITS 96
static bit_t bits[BITS];
static int nextBit;
typedef struct { vec3_t at; short size, kind; int colour; float seen[SPLITS]; } flare_t;
#define FLARES 400
static flare_t *flares;
static int flareCount, check;
static struct { vec3_t at; float until; } flash[4];
static float now;
static int owner;               /* of several players only this one sees it: 0 or -1 to -4 */

static bit_t *Bit (int kind, const vec3_t at, float life, float size)
{
	bit_t *b = &bits[nextBit++ % BITS];
	memset (b, 0, sizeof(*b));
	b->kind = kind;
	VectorCopy (at, b->at);
	b->born = now;
	b->life = life;
	b->size = size;
	b->alpha = 1;
	b->colour = 0xffffff;
	b->roll = rand () % 360;
	return b;
}
static void Flash (const vec3_t at, float time)
{
	static int n;
	n = (n + 1) & 3;
	VectorCopy (at, flash[n].at);
	flash[n].until = now + time;
}
void KF_Muzzle (const vec3_t at, int own)
{
	bit_t *b = Bit (P_MUZZLE, at, 0.07f, own ? 14 : 26);
	b->alpha = 0.9f;
	Flash (at, 0.08f);
}
void KF_Sparks (const vec3_t at, const vec3_t dir, int count)
{
	int i, a;
	for (i=0 ; i<count && i<12 ; i++)
	{
		bit_t *b = Bit (P_SPARK, at, 0.25f + frand () * 0.4f, 2.5f);
		for (a=0 ; a<3 ; a++)
			b->vel[a] = dir[a] * (60 + frand () * 90) + crand () * 70;
		b->gravity = 400;
		b->colour = 0xffd080;
	}
}
void KF_Smoke (const vec3_t at, float size, float time)
{
	bit_t *b = Bit (P_SMOKE, at, time, size * 0.5f);
	b->grow = size / time;
	b->alpha = 0.4f;
	b->turn = crand () * 40;
	b->vel[2] = 14;
	b->colour = 0xb0b0b0;
}
void KF_Hit (const vec3_t at, const vec3_t normal, int how)
{
	vec3_t p;
	VectorMA (at, 3, normal, p);
	KF_Smoke (p, how == 2 ? 10 : 14, 0.5f);
	if (how != 2)
		KF_Sparks (p, normal, how ? 5 : 2);
}
void KF_Blood (const vec3_t at, const vec3_t dir, int amount)
{
	int i, a;
	if (amount > 6)
		amount = 6;
	for (i=0 ; i<amount ; i++)
	{
		bit_t *b = Bit (P_BLOOD, at, 0.4f + frand () * 0.3f, 5 + frand () * 6);
		for (a=0 ; a<3 ; a++)
			b->vel[a] = dir[a] * 40 + crand () * 45;
		b->vel[2] += 40;
		b->gravity = 350;
		b->grow = 12;
	}
}
void KF_Explosion (const vec3_t at, float size)
{
	int i;
	vec3_t up = { 0, 0, 1 };
	bit_t *b = Bit (P_EXPLODE, at, 0.5f, size * 0.7f);
	b->grow = size * 1.6f;
	for (i=0 ; i<4 ; i++)
	{
		vec3_t p;
		VectorSet (p, at[0] + crand () * size * 0.3f, at[1] + crand () * size * 0.3f, at[2] + frand () * size * 0.3f);
		KF_Smoke (p, size * 0.8f, 1 + frand ());
	}
	KF_Sparks (at, up, 12);
	Flash (at, 0.3f);
}
void KF_Flame (const vec3_t at, const vec3_t dir)
{
	int i;
	for (i=0 ; i<3 ; i++)
	{
		bit_t *b = Bit (P_FLAME, at, 0.55f, 8);
		int a;
		for (a=0 ; a<3 ; a++)
			b->vel[a] = dir[a] * (430 + i * 40) + crand () * 24;
		b->grow = 90;
		b->turn = crand () * 200;
	}
	Flash (at, 0.12f);
}

/* ---- the lights of the level */
static int Colour (const char *s)
{
	float c[3], m;
	if (sscanf (s, "%f %f %f", &c[0], &c[1], &c[2]) != 3)
		return 0xffffff;
	m = c[0] > c[1] ? c[0] : c[1];
	m = m > c[2] ? m : c[2];
	if (m <= 0)
		return 0xffffff;
	return (int)(c[0] / m * 255) << 16 | (int)(c[1] / m * 255) << 8 | (int)(c[2] / m * 255);
}
static void Level (void)
{
	char *p = CM_EntityString (), *t, key[64], name[64];
	float density = 0, fog[3] = { 0, 0, 0 };
	int i, first = 1;
	flareCount = 0;
	if (!flares)
		flares = Z_Malloc (FLARES * sizeof(flare_t));
	while (1)
	{
		flare_t f;
		int health = 0, any = 0, flags = 0;
		t = COM_Parse (&p);
		if (!p || t[0] != '{')
			break;
		memset (&f, 0, sizeof(f));
		f.colour = 0xffffff;
		name[0] = 0;
		while (1)
		{
			t = COM_Parse (&p);
			if (!p || t[0] == '}')
				break;
			strncpy (key, t, 63);
			t = COM_Parse (&p);
			if (!strcmp (key, "classname"))
				strncpy (name, t, 63);
			else if (!strcmp (key, "origin"))
				sscanf (t, "%f %f %f", &f.at[0], &f.at[1], &f.at[2]);
			else if (!strcmp (key, "health"))
				health = atoi (t);
			else if (!strcmp (key, "spawnflags"))
				flags = atoi (t);
			else if (!strcmp (key, "_color") || !strcmp (key, "color"))
				f.colour = Colour (t);
			else if (first && !strcmp (key, "fogdensity"))
				density = atof (t);
			else if (first && !strcmp (key, "fogval"))
				sscanf (t, "%f %f %f", &fog[0], &fog[1], &fog[2]);
		}
		first = 0;
		if (!strcmp (name, "lightflare"))
			any = 1, f.kind = P_CORONA, f.size = health ? health : 32;
		else if (!strncmp (name, "light_fire", 10))
			any = 1, f.kind = P_FIRE, f.size = 34, f.colour = 0xffffff;
		else if (!strncmp (name, "smoke_", 6))
			any = 1, f.kind = P_SMOKE, f.size = strstr (name, "med") ? 40 : strstr (name, "esm") ? 14 : 24;
		if (any && flareCount < FLARES)
			flares[flareCount++] = f;
	}
	R_Fog (density, fog[0], fog[1], fog[2]);
	for (i=0 ; i<P_COUNT ; i++)
		pic[i] = re.RegisterSkin (va("sprites/%s.tga", names[i]));
	memset (bits, 0, sizeof(bits));
}
void KC_Level (void)
{
	Level ();
	K_Skins ();
}

static void Show (int kind, const vec3_t at, float w, float h, float roll, int colour, float alpha, int shines)
{
	entity_t e;
	if (alpha <= 0.01f || !pic[kind])
		return;
	memset (&e, 0, sizeof(e));
	e.flags = RF_PUFF | RF_TRANSLUCENT;
	e.skin = pic[kind];
	VectorCopy (at, e.origin);
	e.oldorigin[0] = w;
	e.oldorigin[1] = h;
	e.oldorigin[2] = roll;
	e.skinnum = colour;
	e.alpha = alpha > 1 ? 1 : alpha;
	e.frame = shines;
	e.owner = owner;
	V_AddEntity (&e);
}
/* ---- steps sound like the ground: what the flags of a texture say, as far as the demo shows it */
static const struct { int flag; const char *name; } grounds[] = { { 0, "pavement" }, { 0x800000, "metal heavy" }, { 0x1000000, "metal light" },
	{ 0x8000000, "wood" }, { 0x4000000, "gravel" }, { 0x200000, "rug" }, { 0x400000, "marble" }, { 0x80000, "puddle" }, { 0, "water" } };
#define GROUNDS (sizeof(grounds)/sizeof(grounds[0]))
static struct sfx_s *steps[GROUNDS][4];
void KC_Steps (void)
{
	int i, k;
	for (i=0 ; i<GROUNDS ; i++)
		for (k=0 ; k<4 ; k++)
			steps[i][k] = S_RegisterSound (va("actors/player/step %s/step%d.wav", grounds[i].name, k+1));
}
struct sfx_s *KC_Step (vec3_t at)
{
	vec3_t to;
	trace_t t;
	int i, kind = 0;
	VectorCopy (at, to);
	to[2] -= 40;
	if (CM_PointContents (to, 0) & MASK_WATER || (to[2] += 18, CM_PointContents (to, 0) & MASK_WATER))
		kind = GROUNDS - 1;
	else
	{
		to[2] = at[2] - 60;
		t = CM_BoxTrace (at, to, vec3_origin, vec3_origin, 0, MASK_SOLID);
		for (i=1 ; t.fraction < 1 && t.surface && i<GROUNDS-1 ; i++)
			if (t.surface->flags & grounds[i].flag)
				kind = i;
	}
	return steps[kind][rand () & 3];
}

/* the lights of the level that this player sees, and his flashlight */
void KC_View (int viewer, qboolean light)
{
	int i, n = viewer > 0 ? viewer - 1 : 0;
	float dt = cls.frametime, *eye = cl.refdef.vieworg;
	vec3_t v;
	owner = -viewer;
	for (i=0 ; i<flareCount ; i++)
	{
		flare_t *f = &flares[i];
		float *seen = &f->seen[n];
		float d, front;
		VectorSubtract (f->at, eye, v);
		front = DotProduct (v, cl.v_forward);
		if (front < 8)
			continue;
		d = VectorLength (v);
		if (d > 1500 || front < d * 0.5f)
			continue;
		if ((i + check) % 5 == 0)
		{	/* may it be seen? */
			vec3_t to;
			trace_t t;
			VectorMA (f->at, -4 / d, v, to);
			t = CM_BoxTrace (eye, to, vec3_origin, vec3_origin, 0, CONTENTS_SOLID);
			if (t.fraction == 1)
				*seen = *seen > 0 ? *seen : 0.01f;
			else
				*seen = *seen < 0 ? *seen : -0.01f;
		}
		if (*seen > 0)
			*seen = *seen + dt * 5 > 1 ? 1 : *seen + dt * 5;
		else
			*seen = *seen - dt * 5 < -1 ? -1 : *seen - dt * 5;
		if (f->kind == P_CORONA)
		{
			float a = *seen > 0 ? *seen : 1 + *seen < 0 || *seen == 0 ? 0 : 1 + *seen;
			if (d < 100)
				a *= d / 100;
			Show (P_CORONA, f->at, f->size * 0.8f, f->size * 0.8f, 0, f->colour, a * 0.55f, 1);
		}
		else if (*seen > 0 && f->kind == P_FIRE)
		{
			int k;
			for (k=0 ; k<3 ; k++)
			{
				float t = now * 1.7f + k * 0.33f + i;
				vec3_t p;
				t -= (int)t;
				VectorSet (p, f->at[0] + sin (now * 3 + k * 2) * 4, f->at[1] + cos (now * 4 + k) * 4, f->at[2] - 8 + t * 34);
				Show (P_FIRE, p, f->size * (1 - t * 0.5f), f->size * (1 - t * 0.5f), k * 120 + t * 60, 0xffffff, (1 - t) * (t < 0.2f ? t * 5 : 1), 1);
			}
		}
		else if (*seen > 0)
		{
			int k;
			for (k=0 ; k<2 && d < 900 ; k++)
			{
				float t = now * 0.4f + k * 0.5f + i * 0.37f;
				vec3_t p;
				t -= (int)t;
				VectorSet (p, f->at[0] + t * 5, f->at[1], f->at[2] + t * f->size * 1.6f);
				Show (P_SMOKE, p, f->size * (0.4f + t), f->size * (0.4f + t), k * 90 + t * 40, 0xc0c0c0, 0.3f * (1 - t) * (t < 0.2f ? t * 5 : 1), 0);
			}
		}
	}
	if (light)
	{
		vec3_t to;
		trace_t t;
		VectorMA (eye, 700, cl.v_forward, to);
		t = CM_BoxTrace (eye, to, vec3_origin, vec3_origin, 0, CONTENTS_SOLID);
		VectorMA (t.endpos, -24, cl.v_forward, to);
		V_AddLight (to, 110 + 130 * t.fraction, 0.9f, 0.9f, 0.75f);
	}
	owner = 0;
}
/* once per picture, with the view known */
void KC_Frame (void)
{
	static const byte shines[P_COUNT] = { 1, 1, 0, 0, 1, 1, 1, 1 };
	int i;
	float dt = cls.frametime;
	now = cls.realtime * 0.001f;
	check++;
	KC_View (split_view, cl.frame.playerstate.stats[26] != 0);
	for (i=0 ; i<BITS ; i++)
	{
		bit_t *b = &bits[i];
		float t = now - b->born, left;
		if (b->life <= 0)
			continue;
		if (t >= b->life || t < 0)
		{
			b->life = 0;
			continue;
		}
		VectorMA (b->at, dt, b->vel, b->at);
		b->vel[2] -= b->gravity * dt;
		left = 1 - t / b->life;
		Show (b->kind, b->at, b->size + b->grow * t, b->size + b->grow * t, b->roll + b->turn * t, b->colour, b->alpha * (left > 0.6f ? 1 : left / 0.6f), shines[b->kind]);
	}
	for (i=0 ; i<4 ; i++)
		if (flash[i].until > now)
			V_AddLight (flash[i].at, 160 + rand () % 40, 1, 0.8f, 0.45f);
}

/* ---- the end */
static char *end;
void Menu_DrawString (int x, int y, const char *string);
static void EndDraw (void)
{
	re.DrawFill (0, 0, viddef.width, viddef.height, 0);
	re.DrawStretchPic (end[0] == 'l' ? 40 : 0, 0, end[0] == 'l' ? viddef.width - 80 : viddef.width, viddef.height, end);
	if (end[0] == 'l')
	{	/* beside the name of Xatrix, not over it */
		Menu_DrawString (12, 190, "Dreamcast Port");
		Menu_DrawString (12, 201, "by Pascal Papara");
	}
}
static const char *EndKey (int k)
{
	M_ForceMenuOff ();
	M_Menu_Main_f ();
	return NULL;
}
static void End_f (void)
{
	Cbuf_ExecuteText (EXEC_NOW, "killserver\n");
	CL_Disconnect ();
	end = "end";
	M_PushMenu (EndDraw, EndKey);
}
static void Title_f (void)
{
	end = "logo";
	SCR_EndLoadingPlaque ();
	M_PushMenu (EndDraw, EndKey);
}
void KC_Init (void) { Cmd_AddCommand ("kp_end", End_f); Cmd_AddCommand ("kp_title", Title_f); }
