/* The picture for two to four players: the scene is made once, then drawn from every pair of eyes. A bar
 * of 32 lines lies between the upper and the lower views, because the chip cuts in squares of 32
 * points; it shows the score. GPL-2.0-or-later. */
#include "../../engine/quake2/client/client.h"
#include "q_split.h"

int split_view, split_shown = 1;
static refdef_t shown[SPLITS];
static byte areas[SPLITS][MAX_MAP_AREAS/8];
static float stepped[SPLITS];
static int lastZ[SPLITS];

void V_ClearScene (void);
void CL_AddViewWeapon (player_state_t *ps, player_state_t *ops);
float CalcFov (float fov_x, float width, float height);
int entitycmpfnc (const entity_t *, const entity_t *);
void SCR_ExecuteLayoutString (char *s);
void SCR_DrawStats (void);
void SCR_CheckDrawCenterString (void);
void SCR_DrawCrosshair (void);
void CL_DrawInventory (void);
void DrawString (int x, int y, char *s);
void DrawAltString (int x, int y, char *s);
#ifdef KINGPIN
void KC_View (int viewer, qboolean light);
#endif
extern int r_numentities, r_numdlights, r_numparticles;
extern entity_t r_entities[];
extern dlight_t r_dlights[];
extern particle_t r_particles[];
extern lightstyle_t r_lightstyles[];

static void Window (int n, int all)
{
	if (all == 2)
		R_Window (0, n * 256, 640, 224, 2);
	else
		R_Window ((n & 1) * 320, (n >> 1) * 256, 320, 224, 1);
}
static float Wide (float fov, int all)      /* two flat views: more to the sides */
{
	return all > 2 ? fov : atan (tan (fov * (M_PI/360)) * 1.4f) * (360/M_PI);
}
static void View (int n)
{
	split_t *s = &splits[n];
	player_state_t *ps = &s->ps, *ops = &s->old;
	refdef_t *r = &cl.refdef;
	float lerp = cl.lerpfrac;
	int i;
	if (abs (ops->pmove.origin[0] - ps->pmove.origin[0]) > 256*8 || abs (ops->pmove.origin[1] - ps->pmove.origin[1]) > 256*8
		|| abs (ops->pmove.origin[2] - ps->pmove.origin[2]) > 256*8 || (ps->pmove.pm_flags ^ ops->pmove.pm_flags) & PMF_NO_PREDICTION)
		ops = ps;
	if (ps->pmove.pm_flags & PMF_NO_PREDICTION || ps->pmove.pm_type == PM_FREEZE || ps->pmove.pm_type >= PM_DEAD)
		for (i=0 ; i<3 ; i++)
		{
			r->vieworg[i] = ops->pmove.origin[i]*0.125f + ops->viewoffset[i]
				+ lerp * (ps->pmove.origin[i]*0.125f + ps->viewoffset[i] - ops->pmove.origin[i]*0.125f - ops->viewoffset[i]);
			r->viewangles[i] = LerpAngle (ops->viewangles[i], ps->viewangles[i], lerp);
		}
	else
	{
		int up = s->now.origin[2] - lastZ[n];
		if (s->now.pm_flags & PMF_ON_GROUND && up > 63 && up < 160)
			stepped[n] += up * 0.125f;      /* stairs: the eyes follow slowly */
		stepped[n] -= cls.frametime * 160;
		if (stepped[n] < 0)
			stepped[n] = 0;
		if (stepped[n] > 24)
			stepped[n] = 24;
		for (i=0 ; i<3 ; i++)
		{
			r->vieworg[i] = s->now.origin[i]*0.125f + ops->viewoffset[i] + lerp * (ps->viewoffset[i] - ops->viewoffset[i]);
			r->viewangles[i] = s->angles[i] + SHORT2ANGLE(s->now.delta_angles[i]);
		}
		r->vieworg[2] -= stepped[n];
	}
	lastZ[n] = s->now.origin[2];
	for (i=0 ; i<3 ; i++)
		r->viewangles[i] += LerpAngle (ops->kick_angles[i], ps->kick_angles[i], lerp);
	AngleVectors (r->viewangles, cl.v_forward, cl.v_right, cl.v_up);
	r->fov_x = ops->fov + lerp * (ps->fov - ops->fov);
	for (i=0 ; i<4 ; i++)
		r->blend[i] = ps->blend[i];
	r->rdflags = ps->rdflags;
	CL_AddViewWeapon (ps, ops);
}
static void Scene (int all)
{
	int n, i;
	V_ClearScene ();
	split_view = 1;
	CL_AddEntities ();
	cl.refdef.rdflags = cl.frame.playerstate.rdflags;
	shown[0] = cl.refdef;
	for (n=1 ; n<all ; n++)
	{
		split_view = n + 1;
		View (n);
		shown[n] = cl.refdef;
#ifdef KINGPIN
		KC_View (n + 1, splits[n].ps.stats[26] != 0);
#endif
	}
	split_view = 0;
	cl.refdef = shown[0];
	AngleVectors (cl.refdef.viewangles, cl.v_forward, cl.v_right, cl.v_up);
	qsort (r_entities, r_numentities, sizeof(entity_t), (int (*) (const void *, const void *))entitycmpfnc);
	for (n=0 ; n<all ; n++)
	{
		refdef_t *r = &shown[n];
		for (i=0 ; i<3 ; i++)
			r->vieworg[i] += 1.0f/16;
		r->x = r->y = 0;
		r->width = all == 2 ? 640 : 320;
		r->height = 224;
		r->fov_x = Wide (r->fov_x, all);
		r->fov_y = CalcFov (r->fov_x, r->width, r->height);
		r->width = all == 2 ? 320 : 320;
		r->height = all == 2 ? 112 : 224;
		r->time = cl.time * 0.001f;
		r->viewer = n + 1;
		Split_Areas (r->vieworg, areas[n]);
		r->areabits = areas[n];
		r->num_entities = r_numentities;
		r->entities = r_entities;
		r->num_particles = r_numparticles;
		r->particles = r_particles;
		r->num_dlights = r_numdlights;
		r->dlights = r_dlights;
		r->lightstyles = r_lightstyles;
	}
}
static void Lines (const char *s, int y)
{
	while (*s)
	{
		int n = strcspn (s, "\n"), i, x;
		if (n > 40)
			n = 40;
		for (i=0, x=(viddef.width - n*8) / 2 ; i<n ; i++)
			re.DrawChar (x + i*8, y, s[i]);
		s += strcspn (s, "\n");
		y += 8;
		if (*s)
			s++;
	}
}
static void Status (int n, int all)
{
	static player_state_t keep;
	static int things[MAX_ITEMS];
	split_t *s = &splits[n];
	int now = curtime, show;
	keep = cl.frame.playerstate;
	if (n)
		cl.frame.playerstate = s->ps;
	SCR_DrawCrosshair ();
	SCR_DrawStats ();
	if (!n)
		SCR_CheckDrawCenterString ();
	else
	{
		if (now < s->centerTime)
			Lines (s->center, viddef.height * 0.35f);
		if (now < s->noteTime)
			DrawString (4, viddef.height / 2 + 12, s->note);
	}
	show = cl.frame.playerstate.stats[STAT_LAYOUTS];
	if (show & 3)
	{	/* made for a screen of 240 lines */
		if (all == 2)
			R_Window (0, n * 256, 640, 224, 224/240.0f);
		else
			R_Window ((n & 1) * 320, (n >> 1) * 256, 320, 224, 224/240.0f);
		if (show & 1)
			SCR_ExecuteLayoutString (n ? s->layout : cl.layout);
		if (show & 2)
		{
			if (n)
			{
				memcpy (things, cl.inventory, sizeof(things));
				memcpy (cl.inventory, s->inventory, sizeof(things));
			}
			CL_DrawInventory ();
			if (n)
				memcpy (cl.inventory, things, sizeof(things));
		}
	}
	cl.frame.playerstate = keep;
}
static void Bar (int all)
{
	int n, rules = Split_Rules ();
	char name[32], line[64];
	for (n=0 ; n<all ; n++)
	{
		int x, frags = Split_Score (n, name, sizeof(name));
		if (rules == 1)
			Com_sprintf (line, sizeof(line), "%s %d", name, frags);
		else
			Com_sprintf (line, sizeof(line), "%s", name);
		if (strlen (line) > 18)
			line[18] = 0;
		x = all == 2 ? 160 - strlen (line) * 4 : 80 + (n & 1) * 160 - strlen (line) * 4;
		DrawAltString (x, n < all / 2 || (all == 3 && n < 2) ? 112 : 120, line);
	}
}
/* a film or the end of a level: everybody sees the same */
static qboolean Same (int all)
{
	int n;
	for (n=0 ; n<all ; n++)
	{
		pmove_state_t *p = n ? &splits[n].ps.pmove : &cl.frame.playerstate.pmove;
		if (p->pm_type != PM_FREEZE || abs (p->origin[0] - cl.frame.playerstate.pmove.origin[0]) > 8 || abs (p->origin[1] - cl.frame.playerstate.pmove.origin[1]) > 8)
			return false;
	}
	return true;
}
qboolean Split_Render (void)
{
	int all = Split_Count (), n;
	split_shown = 1;
	if (all < 2 || Same (all))
		return false;
	split_shown = all;
	if (cl.frame.valid && (cl.force_refdef || !cl_paused->value))
	{
		cl.force_refdef = false;
		Scene (all);
	}
	else if (!shown[all-1].entities)
		return true;
	for (n=0 ; n<all ; n++)
	{
		vrect_t keep = scr_vrect;
		Window (n, all);
		scr_vrect.x = scr_vrect.y = 0;
		scr_vrect.width = viddef.width;
		scr_vrect.height = viddef.height;
		re.RenderFrame (&shown[n]);
		Status (n, all);
		scr_vrect = keep;
	}
	R_Window (0, 0, 640, 480, 2);
	Bar (all);
	return true;
}
int Split_Ears (float at[][3])
{
	int all = split_shown, n;
	for (n=0 ; all > 1 && n<all ; n++)
		VectorCopy (shown[n].vieworg, at[n]);
	return all;
}
