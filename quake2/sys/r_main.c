/*
 * The renderer: levels, figures, pictures and sparks as strips for r_pvr.c. It takes the place of
 * ref_gl of the original and keeps its interface (client/ref.h). Its data is made on the PC by
 * tools/q2data, see r_world.h. Parts follow ref_gl by id Software. GPL-2.0-or-later.
 */
#ifdef __DREAMCAST__
#include <kos.h>
#include <dc/matrix.h>
#endif
#include <ctype.h>
#include "../../engine/quake2/client/client.h"
#include "r_local.h"
#include "r_texture.h"
#include "r_world.h"

#define NEARW 2.0f
#define MAXCORNERS 2600         /* of a figure */

typedef struct image_s {
	char name[MAX_QPATH];
	struct image_s *next;       /* same hash */
	int slot, w, h, used, pic;
	qboolean alpha, missing;
	float right, bottom;        /* where the picture ends in its texture */
} image_t;
enum { MOD_NONE, MOD_WORLD, MOD_MESH, MOD_SPRITE };
#define PARTS 5
typedef struct model_s {
	struct model_s *part[PARTS];    /* Kingpin: drawn together with it */
	int actor;                  /* 1 + kind of figure whose clothes are chosen */
	char name[MAX_QPATH];
	int type, used;
	void *data;
	image_t **skins;
	int nskins;
	int sub;                    /* MOD_WORLD: number of the part */
} model_t;

#define IMAGES 768
#define HASH 256
#define MODELS 384
static image_t images[IMAGES], *hashed[HASH];
static model_t models[MODELS];
static int nimages, nmodels, sequence;
static float palette[256][3];
static uint32_t palette32[256];
static uint32_t cinPalette[256];

extern cplane_t *map_planes;
static struct {
	byte *file;
	int nodes, leafs, surfs, texinfos, nmodels, pages, textures;
	wnode_t *node; wleaf_t *leaf; uint16_t *mark; wsurf_t *surf; wcorner_t *corner;
	float (*vert)[3]; wtexinfo_t *info; char (*name)[64]; wmodel_t *model; byte *light;
	image_t **texture;
	int *chain, *next;          /* surfaces by texture */
	int page[255];
} world;
static struct { image_t *side[6]; float rotate; vec3_t axis; } sky;
static int visframe, frame, oldCluster, oldCluster2;

static refdef_t view;
static vec3_t vfwd, vright, vup;
static float base[3][4], mat[3][4];         /* to the screen: x * w, y * w, w */
static cplane_t frustum[4];
static float left, top, right, bottom, depth;
static qboolean foggy;
static int drawFlags;           /* 1: no clipping needed */
static cvar_t *r_lightlevel, *r_speeds, *r_novis, *r_nolight;
static int dotSlot = -1, glowSlot = -1, rawSlot = -1;

static const float dots[16][256] =
#include "anormtab.h"
;
static const float turbsin[256] = {
#include "warpsin.h"
};
static int countSurfs, countMesh, dropped;

/* ------------------------------------------------------------------ strips */
#define POLY 64
static unsigned short fan[POLY + 1][POLY], list3[384];
static void Strips_Init (void)
{
	int n, i, a, b;
	for (n=3 ; n<=POLY ; n++)
	{	/* a polygon as a strip: 0 1 n-1 2 n-2 ... */
		fan[n][0] = 0;
		for (i=1, a=1, b=n-1 ; i<n ; i++)
			fan[n][i] = i&1 ? a++ : b--;
		fan[n][n-1] |= RT_LAST;
	}
	for (i=0 ; i<384 ; i++)
		list3[i] = i | (i%3 == 2 ? RT_LAST : 0);
}

static inline float Inverse (float x)       /* of a positive number */
{
#ifdef __DREAMCAST__
	__asm__ ("fsrra %0" : "+f" (x));
	return x * x;
#else
	return 1.0f / x;
#endif
}
static uint32_t Color (float r, float g, float b, float a)
{
#define C8(x) ((uint32_t)((x) <= 0 ? 0 : (x) >= 1 ? 255 : (x) * 255))
	return C8(a)<<24 | C8(r)<<16 | C8(g)<<8 | C8(b);
}

static void Matrix_Use (float m[3][4])
{
	memcpy (mat, m, sizeof(mat));
#ifdef __DREAMCAST__
	{
		static matrix_t x __attribute__((aligned(32)));
		int i;
		for (i=0 ; i<4 ; i++)
		{
			x[i][0] = m[0][i]; x[i][1] = m[1][i]; x[i][2] = 0; x[i][3] = m[2][i];
		}
		mat_load (&x);
	}
#endif
}
static inline void Transform (const float *p, float *o)     /* x*w, y*w, w */
{
#ifdef __DREAMCAST__
	float x = p[0], y = p[1], z = p[2], w = 1;
	mat_trans_nodiv (x, y, z, w);
	o[0] = x; o[1] = y; o[2] = w;
#else
	int i;
	for (i=0 ; i<3 ; i++)
		o[i] = mat[i][0]*p[0] + mat[i][1]*p[1] + mat[i][2]*p[2] + mat[i][3];
#endif
}
static void Matrix_Entity (const vec3_t origin, const vec3_t angles, float o[3][4])
{
	vec3_t f, r, u;
	int i;
	AngleVectors ((float *)angles, f, r, u);
	for (i=0 ; i<3 ; i++)
	{
		o[i][0] = DotProduct (base[i], f);
		o[i][1] = -DotProduct (base[i], r);
		o[i][2] = DotProduct (base[i], u);
		o[i][3] = DotProduct (base[i], origin) + base[i][3];
	}
}

/* corners with x*w, y*w, w in x, y, z: cut at the near plane, on the screen. Returns how many. */
static qboolean cut;            /* the last call of Clip() had to cut */
static int Clip (rtVertex_t *v, int n)
{
	static rtVertex_t t[POLY];
	int i, out = 0, m = 0, l = 0, r = 0, a = 0, b = 0;
	for (i=0 ; i<n ; i++)
		out += v[i].z < NEARW;
	cut = out != 0;
	if (out == n)
		return 0;
	if (out)
	{
		for (i=0 ; i<n && m<POLY-1 ; i++)
		{
			const rtVertex_t *p = &v[i], *q = &v[i+1 == n ? 0 : i+1];
			if (p->z >= NEARW)
				t[m++] = *p;
			if ((p->z >= NEARW) != (q->z >= NEARW))
			{
				float f = (NEARW - p->z) / (q->z - p->z);
				rtVertex_t *o = &t[m++];
				o->x = p->x + (q->x - p->x) * f;
				o->y = p->y + (q->y - p->y) * f;
				o->z = NEARW;
				o->u = p->u + (q->u - p->u) * f;
				o->v = p->v + (q->v - p->v) * f;
				o->argb = p->argb;
			}
		}
		n = m;
		memcpy (v, t, n * sizeof(*v));
	}
	for (i=0 ; i<n ; i++)
	{
		float w = Inverse (v[i].z);
		v[i].x *= w;
		v[i].y *= w;
		v[i].z = w * depth;
		l += v[i].x < left;
		r += v[i].x > right;
		a += v[i].y < top;
		b += v[i].y > bottom;
	}
	return l == n || r == n || a == n || b == n ? 0 : n;
}

/* ---------------------------------------------------------------- pictures */
static void State (rtState_t *s, int list, int texture)
{
	memset (s, 0, sizeof(*s));
	s->list = list;
	s->texture = texture;
	s->src = list == RT_LIST_BLEND ? RT_SRC_ALPHA : RT_ONE;
	s->dst = list == RT_LIST_BLEND ? RT_INV_SRC_ALPHA : RT_ZERO;
	s->depth = RT_DEPTH_GEQUAL;
	s->depthWrite = list != RT_LIST_BLEND;
	s->fog = foggy;
}
static image_t *Image_Find (const char *name, qboolean pic)
{
	char n[MAX_QPATH];
	unsigned h = 0;
	image_t *i;
	void *data;
	int size, k;

	for (k=0 ; name[k] && k<MAX_QPATH-1 ; k++)
	{
		n[k] = name[k] == '\\' ? '/' : tolower (name[k]);
		if (n[k] == '.' && !strchr (name+k, '/'))
			break;          /* .pcx, .wal, .tga are all .rtx here */
		h = h * 31 + n[k];
	}
	n[k] = 0;
	for (i=hashed[h%HASH] ; i ; i=i->next)
		if (!strcmp (i->name, n))
			break;
	if (i && (i->slot >= 0 || i->missing))
	{
		i->used = sequence;
		i->pic |= pic;
		return i->missing ? NULL : i;
	}
	if (!i)
	{
		if (nimages == IMAGES)
		{
			Com_Printf ("too many pictures: %s\n", n);
			return NULL;
		}
		i = &images[nimages++];
		strcpy (i->name, n);
		i->next = hashed[h%HASH];
		hashed[h%HASH] = i;
	}
	i->used = sequence;
	i->pic = pic;
	i->slot = -1;
	size = FS_LoadFile (va("%s.rtx", n), &data);
	if (!data || size < (int)sizeof(rtTexture_t) || memcmp (data, "RTX1", 4))
	{
		if (data)
			FS_FreeFile (data);
		Com_DPrintf ("no picture %s\n", n);
		i->missing = true;
		return NULL;
	}
	{
		const rtTexture_t *t = data;
		i->w = t->ow;
		i->h = t->oh;
		i->alpha = t->alpha & 1;
		i->right = t->alpha & 2 ? (float)t->ow / t->w : 1;
		i->bottom = t->alpha & 2 ? (float)t->oh / t->h : 1;
		i->slot = RTB_NewTexture ();
		if (!RTB_UploadPacked (i->slot, t, size))
			Com_Printf ("no video memory for %s\n", n);
	}
	FS_FreeFile (data);
	return i;
}
static void Image_Free (image_t *i)
{
	if (i->slot >= 0)
		RTB_FreeTexture (i->slot);
	i->slot = -1;
}
static struct image_s *R_RegisterSkin (char *name) { return Image_Find (name, false); }
static image_t *R_RegisterPic (char *name)
{
	if (name[0] == '/' || name[0] == '\\')
		return Image_Find (name+1, strncmp (name+1, "models/", 7) != 0);
	return Image_Find (va("pics/%s", name), true);
}

static void MakeDots (void)
{
	static byte p[32*32*4];
	int x, y;
	for (y=0 ; y<16 ; y++)
		for (x=0 ; x<16 ; x++)
		{
			float d = sqrt ((x-7.5f)*(x-7.5f) + (y-7.5f)*(y-7.5f)) / 7.5f;
			byte *o = p + (y*16+x)*4;
			o[0] = o[1] = o[2] = 255;
			o[3] = d < 0.55f ? 255 : d < 1 ? 255 * (1-d) / 0.45f : 0;
		}
	RTB_Upload (dotSlot = RTB_NewTexture (), 16, 16, p, 1);
	for (y=0 ; y<32 ; y++)
		for (x=0 ; x<32 ; x++)
		{
			float d = sqrt ((x-15.5f)*(x-15.5f) + (y-15.5f)*(y-15.5f)) / 15.0f;
			byte *o = p + (y*32+x)*4;
			d = d >= 1 ? 0 : (1-d);
			o[0] = o[1] = o[2] = d * 255;
			o[3] = 255;
		}
	RTB_Upload (glowSlot = RTB_NewTexture (), 32, 32, p, 0);
}

/* ------------------------------------------------------------------ levels */
static void World_Free (void)
{
	int i;
	for (i=0 ; i<world.pages ; i++)
		RTB_FreeTexture (world.page[i]);
	if (world.texture)
		Z_Free (world.texture);
	if (world.chain)
		Z_Free (world.chain);
	if (world.file)
		FS_FreeFile (world.file);
	memset (&world, 0, sizeof(world));
}
void R_DropWorld (void) { World_Free (); }
static void R_BeginRegistration (char *map)
{
	char name[MAX_QPATH];
	worldHead_t *h;
	int size, i;

	sequence++;
	oldCluster = oldCluster2 = -9;
	World_Free ();
	Com_sprintf (name, sizeof(name), "maps/%s.qdw", map);
	size = FS_LoadFile (name, (void **)&world.file);
	if (!world.file)
		Com_Error (ERR_DROP, "%s is not on the disc", name);
	h = (worldHead_t *)world.file;
	if (memcmp (h->magic, "QDW1", 4))
		Com_Error (ERR_DROP, "%s is not from this converter", name);
#define LUMP(a, n) (void *)(world.file + h->lump[n].at)
#define COUNT(n, t) (h->lump[n].size / (int)sizeof(t))
	world.node = LUMP(node, W_NODES);       world.nodes = COUNT(W_NODES, wnode_t);
	world.leaf = LUMP(leaf, W_LEAFS);       world.leafs = COUNT(W_LEAFS, wleaf_t);
	world.mark = LUMP(mark, W_MARKS);
	world.surf = LUMP(surf, W_SURFS);       world.surfs = COUNT(W_SURFS, wsurf_t);
	world.corner = LUMP(corner, W_CORNERS);
	world.vert = LUMP(vert, W_VERTS);
	world.info = LUMP(info, W_TEXINFO);     world.texinfos = COUNT(W_TEXINFO, wtexinfo_t);
	world.name = LUMP(name, W_NAMES);
	world.model = LUMP(model, W_MODELS);    world.nmodels = COUNT(W_MODELS, wmodel_t);
	world.light = LUMP(light, W_LIGHT);
	i = world.textures = COUNT(W_NAMES, char[64]);
	world.texture = Z_Malloc ((i+1) * sizeof(image_t *));
	world.chain = Z_Malloc ((i+1 + world.surfs) * sizeof(int));
	world.next = world.chain + i+1;
	while (--i >= 0)
	{
		world.texture[i] = Image_Find (va("textures/%s", world.name[i]), false);
		world.chain[i] = -1;
	}
	for (i=0 ; i<h->pages ; i++)
	{
		void *data;
		size = FS_LoadFile (va("maps/%s.l%02x", map, i), &data);
		world.page[i] = RTB_NewTexture ();
		world.pages = i + 1;
		if (data)
		{
			if (!RTB_UploadPacked (world.page[i], data, size))
				Com_Printf ("no video memory for light %d\n", i);
			FS_FreeFile (data);
		}
	}
}
static void Model_Free (model_t *m)
{
	if (m->type == MOD_MESH || m->type == MOD_SPRITE)
	{
		FS_FreeFile (m->data);
		Z_Free (m->skins);
	}
	memset (m, 0, sizeof(*m));
}
#ifdef KINGPIN
static const char *kinds[] = { "thug", "punk", "runt", "bitch", "thug_sit" };
static struct model_s *R_RegisterModel (char *name);
static void Model_Parts (model_t *m)
{
	static const char *of[][PARTS+1] = {
		{ "v_colt/pistol", "handl", "handr", "clip" }, { "silencer_mdx/pistol", "handl", "handr", "clip" },
		{ "shotgun/shotgun", "hand", "shell" }, { "blakjak/blakjak", "hand" }, { "crowbar/crowbar", "hand" }, { "v_flamegun/flamegun", "hand" },
		{ "props/moto/moto", "chrome" }, { "props/ride/body", "head", "legs", "cap", "cigar", "moto" },
		{ "props/runaway/body", "head", "legs", "cap", "cigar", "moto" }, { "/moto_paint", "moto_chrome" }, { "props/ride/moto", "moto_chrome", "moto_paint" } , { "props/runaway/moto", "moto_chrome", "moto_paint" } };
	char path[MAX_QPATH], *file, *end = strstr (m->name, ".mdx");
	int i, k;
	if (!end || strlen (m->name) >= sizeof(path))
		return;
	strcpy (path, m->name);
	path[end - m->name] = 0;
	file = strrchr (path, '/') + 1;
	if (!strncmp (path, "models/actors/", 14) && !strcmp (file, "body"))
	{
		for (i=0 ; i<sizeof(kinds)/sizeof(kinds[0]) ; i++)
			if (!strncmp (path+14, kinds[i], strlen (kinds[i])) && path[14 + strlen (kinds[i])] == '/')
				m->actor = i + 1;
		strcpy (file, "head.mdx");
		m->part[0] = R_RegisterModel (path);
		strcpy (file, "legs.mdx");
		m->part[1] = R_RegisterModel (path);
		return;
	}
	for (i=0 ; i<sizeof(of)/sizeof(of[0]) ; i++)
		if (strlen (path) > strlen (of[i][0]) && !strcmp (path + strlen (path) - strlen (of[i][0]), of[i][0]))
		{
			for (k=0 ; k<PARTS && of[i][k+1] ; k++)
			{
				strcpy (file, of[i][k+1]);
				strcat (file, ".mdx");
				m->part[k] = R_RegisterModel (path);
			}
			return;
		}
}
/* the clothes: body.. of 6 bits for head, body, legs, then 2 bits each for how hurt they are */
static image_t *Actor_Find (int actor, int part, int skin)
{
	static const char *name[3] = { "head", "body", "legs" };
	static byte use[5][3][64];      /* not everybody's clothes are in the demo: 1 + the number to take */
	image_t *i = NULL;
	int n = skin >> part*6 & 63, h = skin >> (18 + part*2) & 3, t, k;
	byte *u = &use[actor-1][part][n];
	for (t=*u ? 9 : 0 ; t<10 && !i ; t++)
	{
		int m = *u ? *u - 1 : t == 0 ? n : t == 1 ? n % 10 : t - 1;
		const char *kind = actor == 2 || actor == 5 ? "thug" : kinds[actor-1];
		for (k=0 ; k<2 && !i ; k++, kind="thug")
			i = Image_Find (va("models/actors/%s/%s_%03d%s", kind, name[part], m, h ? "p1" : ""), false);
		if (i)
			*u = m + 1;
	}
	return i;
}
/* the same ones are asked for in every picture, so they are remembered until the next level (sequence) */
static struct { int key; image_t *image; } worn[64];
static image_t *Actor_Skin (int actor, int part, int skin)
{
	int key = sequence << 15 | actor << 12 | part << 8 | (skin >> (18 + part*2) & 3 ? 64 : 0) | (skin >> part*6 & 63);
	int at = (key ^ key >> 6 ^ key >> 10) & 63;
	if (worn[at].key != key || !worn[at].image)
	{
		worn[at].image = Actor_Find (actor, part, skin);
		worn[at].key = key;
	}
	return worn[at].image;
}
void R_ActorSkins (int actor, int skin)     /* loads them before the level starts */
{
	int i, h;
	for (i=0 ; i<3 ; i++)
		for (h=0 ; h<2 ; h++)
			Actor_Skin (actor, i, (skin & 0x3ffff) | h << (18 + i*2));
}
#endif
static struct model_s *R_RegisterModel (char *name)
{
	model_t *m, *empty = NULL;
	int i, size;
	if (!name[0])
		return NULL;
	for (i=0 ; i<nmodels ; i++)
	{
		if (!models[i].name[0])
			empty = &models[i];
		else if (!strcmp (models[i].name, name))
			break;
	}
	m = &models[i];
	if (i == nmodels)
	{
		if (empty)
			m = empty;
		else if (nmodels == MODELS)
			Com_Error (ERR_DROP, "too many models");
		else
			nmodels++;
		memset (m, 0, sizeof(*m));
		if (name[0] == '*')
		{
			m->type = MOD_WORLD;
			m->sub = atoi (name+1);
		}
		else if (strstr (name, ".bsp"))
			m->type = MOD_WORLD;
		else
		{
			size = FS_LoadFile (name, &m->data);
			if (!m->data)
			{
				Com_DPrintf ("no model %s\n", name);
				return NULL;
			}
			if (!memcmp (m->data, "QMD1", 4))
			{
				meshHead_t *h = m->data;
				m->type = MOD_MESH;
				m->nskins = h->skins;
			}
			else if (!memcmp (m->data, "IDS2", 4))
			{
				m->type = MOD_SPRITE;
				m->nskins = ((dsprite_t *)m->data)->numframes;
			}
			else
			{
				Com_Printf ("%s: unknown kind of model\n", name);
				FS_FreeFile (m->data);
				m->data = NULL;
				return NULL;
			}
			m->skins = Z_Malloc ((m->nskins+1) * sizeof(image_t *));
		}
		strncpy (m->name, name, sizeof(m->name)-1);
	}
	m->used = sequence;
	for (i=0 ; i<m->nskins ; i++)
		m->skins[i] = Image_Find (m->type == MOD_SPRITE ? ((dsprite_t *)m->data)->frames[i].name
			: (char *)m->data + ((meshHead_t *)m->data)->atSkins + i*64, false);
#ifdef KINGPIN
	Model_Parts (m);
#endif
	return m;
}
static void R_EndRegistration (void)
{
	int i;
	for (i=0 ; i<nmodels ; i++)
		if (models[i].name[0] && models[i].used != sequence)
			Model_Free (&models[i]);
	for (i=0 ; i<nimages ; i++)
	{
		if (images[i].used != sequence && !images[i].pic)
			Image_Free (&images[i]);
		images[i].missing = images[i].missing && images[i].pic;
	}
	Com_Printf ("%d KB of textures\n", RTB_TextureMemory () / 1024);
}
static void R_SetSky (char *name, float rotate, vec3_t axis)
{
	static const char *side[6] = { "rt", "bk", "lf", "ft", "up", "dn" };
	int i;
	sky.rotate = rotate;
	VectorCopy (axis, sky.axis);
	for (i=0 ; i<6 ; i++)
		sky.side[i] = Image_Find (va("env/%s%s", name, side[i]), false);
}

/* ------------------------------------------------------------------- light */
static void Light_Unpack (unsigned c, float *o)
{
	o[0] = (c >> 11) * (1.0f/31);
	o[1] = (c >> 5 & 63) * (1.0f/63);
	o[2] = (c & 31) * (1.0f/31);
}
/* the light of a floor below: down through the tree, then the texel of its light map */
static int Light_Below (int n, const vec3_t start, const vec3_t end, float *o)
{
	while (n >= 0)
	{
		const wnode_t *node = &world.node[n];
		const cplane_t *p = &map_planes[node->plane];
		float front, back, f;
		int side, i, r;
		vec3_t mid;
		if (p->type < 3)
		{
			front = start[p->type] - p->dist;
			back = end[p->type] - p->dist;
		}
		else
		{
			front = DotProduct (start, p->normal) - p->dist;
			back = DotProduct (end, p->normal) - p->dist;
		}
		side = front < 0;
		if ((back < 0) == side)
		{
			n = node->child[side];
			continue;
		}
		f = front / (front - back);
		for (i=0 ; i<3 ; i++)
			mid[i] = start[i] + (end[i] - start[i]) * f;
		if ((r = Light_Below (node->child[side], start, mid, o)))
			return r;
		for (i=0 ; i<node->numsurf ; i++)
		{
			const wsurf_t *s = &world.surf[node->firstsurf + i];
			const wtexinfo_t *t = &world.info[s->texinfo];
			int ds, dt;
			if (s->page == 255 || s->page >= world.pages)
				continue;
			ds = (int)(DotProduct (mid, t->vecs[0]) + t->vecs[0][3]) - s->mins[0];
			dt = (int)(DotProduct (mid, t->vecs[1]) + t->vecs[1][3]) - s->mins[1];
			if (ds < 0 || dt < 0 || ds >> 4 > s->ext[0] || dt >> 4 > s->ext[1])
				continue;
			Light_Unpack (RTB_Texel (world.page[s->page], s->lx + (ds >> 4), s->ly + (dt >> 4)), o);
			return 1;
		}
		n = node->child[!side];
		return Light_Below (n, mid, end, o);
	}
	return 0;
}
static void Light_Point (const vec3_t p, float *o)
{
	vec3_t end;
	int i;
	if (!world.file)
	{
		o[0] = o[1] = o[2] = 1;
		return;
	}
	VectorCopy (p, end);
	end[2] -= 2048;
	VectorClear (o);
	Light_Below (0, p, end, o);
	for (i=0 ; i<view.num_dlights ; i++)
	{
		const dlight_t *d = &view.dlights[i];
		vec3_t to;
		float add;
		VectorSubtract (p, d->origin, to);
		add = (d->intensity - VectorLength (to)) * (1.0f/256);
		if (add > 0)
			VectorMA (o, add, (float *)d->color, o);
	}
}
/* light that changes: the light map of this surface is made again when a style has a new value */
static void Light_Update (wsurf_t *s)
{
	static uint16_t out[34*34];
	float *was = (float *)(world.light + s->light);
	const byte *l;
	int n = (s->ext[0]+1) * (s->ext[1]+1), i, k;
	static int sum[34*34][3];
	qboolean same = true;
	for (k=0 ; k<4 && s->styles[k] != 255 ; k++)
		if (was[k] != view.lightstyles[s->styles[k]].white)
			same = false;
	if (same || n > 34*34)
		return;
	l = (byte *)(was + 4);
	memset (sum, 0, n * sizeof(sum[0]));
	for (k=0 ; k<4 && s->styles[k] != 255 ; k++)
	{
		const lightstyle_t *st = &view.lightstyles[s->styles[k]];
		int f[3];
		was[k] = st->white;
		for (i=0 ; i<3 ; i++)
			f[i] = st->rgb[i] * 256;
		for (i=0 ; i<n ; i++, l+=3)
		{
			sum[i][0] += l[0] * f[0];
			sum[i][1] += l[1] * f[1];
			sum[i][2] += l[2] * f[2];
		}
	}
	for (i=0 ; i<n ; i++)
	{
		int r = sum[i][0] >> 8, g = sum[i][1] >> 8, b = sum[i][2] >> 8, m = r > g ? r : g;
		m = b > m ? b : m;
		if (m > 255)
		{
			r = r * 255 / m;
			g = g * 255 / m;
			b = b * 255 / m;
		}
		out[i] = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
	}
	RTB_Rect (world.page[s->page], s->lx, s->ly, s->ext[0]+1, s->ext[1]+1, out);
}

/* ---------------------------------------------------------------- surfaces */
static wsurf_t *transparent[256];
static int transparentModel[256];
static int ntransparent;
static const entity_t *current;

static image_t *Surf_Texture (const wsurf_t *s, const wtexinfo_t **info)
{
	const wtexinfo_t *t = &world.info[s->texinfo];
	int f = current ? current->frame : (int)(view.time * 2);
	if (t->next >= 0 && t->frames > 0)
		for (f %= t->frames ; f > 0 && t->next >= 0 ; f--)
			t = &world.info[t->next];
	*info = t;
	return world.texture[t->texture];
}

/* what shines onto it: a spot for every light nearby */
static void Surf_Lights (const wsurf_t *s, const rtVertex_t *flat, int n, const vec3_t origin)
{
	const cplane_t *p = &map_planes[s->plane];
	const wcorner_t *c = &world.corner[s->first];
	int i, k;
	for (i=0 ; i<view.num_dlights ; i++)
	{
		const dlight_t *d = &view.dlights[i];
		static rtVertex_t v[POLY];
		vec3_t at, a, b, near;
		float dist, r, bright;
		int l = 0, m = 0, u = 0, o = 0, count;
		rtState_t st;
		VectorSubtract (d->origin, origin, at);
		dist = DotProduct (at, p->normal) - p->dist;
		if (s->side)
			dist = -dist;
		if (dist < -2 || dist >= d->intensity - 16)
			continue;
		if (dist < 0)
			dist = 0;
		r = sqrt (d->intensity * d->intensity - dist * dist);
		bright = (d->intensity - dist) * (0.4f/256);     /* it is added to the finished picture, not to the light */
		VectorMA (at, s->side ? dist : -dist, (float *)p->normal, near);
		VectorSet (a, 0, 0, 0);
		a[fabs (p->normal[0]) > 0.7f ? 1 : 0] = 1;
		CrossProduct ((float *)p->normal, a, b);
		VectorNormalize (b);
		CrossProduct ((float *)p->normal, b, a);
		r = 0.5f / r;
		for (k=0 ; k<n ; k++)
		{
			vec3_t to;
			float x, y;
			VectorSubtract (world.vert[c[k].vert], near, to);
			x = v[k].u = 0.5f + DotProduct (to, a) * r;
			y = v[k].v = 0.5f + DotProduct (to, b) * r;
			l += x < 0; m += x > 1; u += y < 0; o += y > 1;
			v[k].x = flat[k].x; v[k].y = flat[k].y; v[k].z = flat[k].z;
			v[k].argb = Color (d->color[0] * bright, d->color[1] * bright, d->color[2] * bright, 1);
		}
		if (l == n || m == n || u == n || o == n || !(count = Clip (v, n)))
			continue;
		State (&st, RT_LIST_BLEND, glowSlot);
		st.src = st.dst = RT_ONE;
		st.fog = 0;
		st.clampU = st.clampV = 1;
		RTB_Strips (&st, v, fan[count], count);
	}
}
static void Surf_Draw (wsurf_t *s, const vec3_t origin)
{
	static rtVertex_t v[384], flat[POLY];
	const wcorner_t *c = &world.corner[s->first];
	const wtexinfo_t *t;
	image_t *im = Surf_Texture (s, &t);
	float us, vs, move = 0;
	uint32_t argb = 0xffffffff;
	int n = s->corners, i, count;
	rtState_t st;

	countSurfs++;
	us = 1.0f / (32 * t->w);
	vs = 1.0f / (32 * t->h);
	State (&st, RT_LIST_OPAQUE, im ? im->slot : -1);
	if (t->flags & (SURF_TRANS33|SURF_TRANS66))
	{
		State (&st, RT_LIST_BLEND, st.texture);
		argb = t->flags & SURF_TRANS33 ? 0x55ffffff : 0xa8ffffff;
	}
	else if (im && im->alpha)
		st.list = RT_LIST_PUNCH;
	if (t->flags & SURF_FLOWING)
	{
		move = -64 * ((view.time / 40.0f) - (int)(view.time / 40.0f));
		if (t->flags & SURF_WARP)
			move = -(view.time * 0.5f - (int)(view.time * 0.5f));
	}
	if (s->page == 255 && (t->flags & SURF_WARP))
	{
		for ( ; n>0 ; n-=count, c+=count)
		{
			count = n > 384 ? 384 : n;
			for (i=0 ; i<count ; i+=3)
			{
				rtVertex_t q[4];
				int k;
				for (k=0 ; k<3 ; k++)
				{
					float a = c[i+k].u * (1.0f/32), b = c[i+k].v * (1.0f/32), o[3];
					Transform (world.vert[c[i+k].vert], o);
					q[k].x = o[0]; q[k].y = o[1]; q[k].z = o[2];
					q[k].u = (a + turbsin[(int)((b*0.125f + view.time) * (256/(2*M_PI))) & 255] * 0.5f) * (1.0f/64) + move;
					q[k].v = (b + turbsin[(int)((a*0.125f + view.time) * (256/(2*M_PI))) & 255] * 0.5f) * (1.0f/64);
					q[k].argb = argb;
				}
				if ((k = Clip (q, 3)))
					RTB_Strips (&st, q, fan[k], k);
			}
		}
		return;
	}
	if (n > POLY-2)
		n = POLY-2;
	for (i=0 ; i<n ; i++)
	{
		float o[3];
		Transform (world.vert[c[i].vert], o);
		v[i].x = o[0];
		v[i].y = o[1];
		v[i].z = o[2];
		v[i].u = c[i].u * us + move;
		v[i].v = c[i].v * vs;
		v[i].argb = argb;
	}
	if (view.num_dlights)
		memcpy (flat, v, n * sizeof(*v));
	if (!(count = Clip (v, n)))
		return;
	RTB_Strips (&st, v, fan[count], count);
	if (s->page == 255 || s->page >= world.pages || st.list == RT_LIST_BLEND || r_nolight->value)
		return;
	if (s->light >= 0)
		Light_Update (s);
	if (!cut)
	{	/* the usual case, everything stays where it was */
		for (i=0 ; i<n ; i++)
		{
			v[i].u = c[i].lu * (1.0f/65536);
			v[i].v = c[i].lv * (1.0f/65536);
		}
	}
	else
	{
		for (i=0 ; i<n ; i++)
		{
			float o[3];
			Transform (world.vert[c[i].vert], o);
			v[i].x = o[0];
			v[i].y = o[1];
			v[i].z = o[2];
			v[i].u = c[i].lu * (1.0f/65536);
			v[i].v = c[i].lv * (1.0f/65536);
			v[i].argb = 0xffffffff;
		}
		count = Clip (v, n);
	}
	State (&st, RT_LIST_BLEND, world.page[s->page]);
	st.fog = foggy * 2;
	st.src = RT_OTHER;
	st.dst = RT_ZERO;
	st.clampU = st.clampV = 1;
	RTB_Strips (&st, v, fan[count], count);
	if (view.num_dlights)
		Surf_Lights (s, flat, n, origin);
}
static void Surf_Add (int number, int sub)
{
	wsurf_t *s = &world.surf[number];
	int flags = world.info[s->texinfo].flags;
	if (flags & (SURF_SKY|SURF_NODRAW))
		return;
	if (flags & (SURF_TRANS33|SURF_TRANS66))
	{
		if (ntransparent < 256)
		{
			transparentModel[ntransparent] = sub;
			transparent[ntransparent++] = s;
		}
		return;
	}
	{
		int t = world.info[s->texinfo].texture;
		world.next[number] = world.chain[t];
		world.chain[t] = number;
	}
}
static void Chains_Draw (const vec3_t origin)
{
	int i;
	for (i=0 ; i<world.textures ; i++)
	{
		int n = world.chain[i];
		for ( ; n >= 0 ; n=world.next[n])
			Surf_Draw (&world.surf[n], origin);
		world.chain[i] = -1;
	}
}

static qboolean Box_Hidden (const vec3_t mins, const vec3_t maxs)
{
	int i;
	for (i=0 ; i<4 ; i++)
		if (BOX_ON_PLANE_SIDE ((float *)mins, (float *)maxs, &frustum[i]) == 2)
			return true;
	return false;
}
static qboolean Node_Hidden (const short *m)
{
	vec3_t a, b;
	VectorSet (a, m[0], m[1], m[2]);
	VectorSet (b, m[3], m[4], m[5]);
	return Box_Hidden (a, b);
}
static int World_Leaf (const vec3_t p)
{
	int n = 0;
	while (n >= 0)
	{
		const wnode_t *node = &world.node[n];
		const cplane_t *pl = &map_planes[node->plane];
		n = node->child[(pl->type < 3 ? p[pl->type] : DotProduct (p, pl->normal)) - pl->dist < 0];
	}
	return -1 - n;
}
static void World_Mark (void)
{
	static byte both[MAX_MAP_LEAFS/8];
	vec3_t p;
	byte *vis;
	int leaf = World_Leaf (view.vieworg), c = world.leaf[leaf].cluster, c2, i;

	/* near the surface of water both sides count */
	VectorCopy (view.vieworg, p);
	p[2] += CM_LeafContents (CM_PointLeafnum (view.vieworg)) ? 16 : -16;
	i = World_Leaf (p);
	c2 = (CM_LeafContents (CM_PointLeafnum (p)) & CONTENTS_SOLID) ? c : world.leaf[i].cluster;
	if (c2 < 0)
		c2 = c;
	if (c == oldCluster && c2 == oldCluster2)
		return;
	oldCluster = c;
	oldCluster2 = c2;
	visframe++;
	if (r_novis->value || c < 0)
	{
		for (i=0 ; i<world.leafs ; i++)
			world.leaf[i].visframe = visframe;
		for (i=0 ; i<world.nodes ; i++)
			world.node[i].visframe = visframe;
		return;
	}
	vis = CM_ClusterPVS (c);
	memcpy (both, vis, (CM_NumClusters () + 7) >> 3);
	if (c2 != c)
	{
		vis = CM_ClusterPVS (c2);
		for (i=(CM_NumClusters () + 7) >> 3 ; i-- > 0 ; )
			both[i] |= vis[i];
	}
	for (i=0 ; i<world.leafs ; i++)
	{
		int k = world.leaf[i].cluster, n;
		if (k < 0 || !(both[k>>3] & 1<<(k&7)))
			continue;
		world.leaf[i].visframe = visframe;
		for (n=world.leaf[i].parent ; n != 0xffff && world.node[n].visframe != visframe ; n=world.node[n].parent)
			world.node[n].visframe = visframe;
	}
}
static void World_Walk (int n)
{
	while (n >= 0)
	{
		wnode_t *node = &world.node[n];
		const cplane_t *p = &map_planes[node->plane];
		int side, i;
		if (node->visframe != visframe || Node_Hidden (node->mins))
			return;
		side = (p->type < 3 ? view.vieworg[p->type] : DotProduct (view.vieworg, p->normal)) - p->dist < 0;
		World_Walk (node->child[side]);
		for (i=0 ; i<node->numsurf ; i++)
		{
			wsurf_t *s = &world.surf[node->firstsurf + i];
			if (s->visframe == frame && s->side == side)
				Surf_Add (node->firstsurf + i, 0);
		}
		n = node->child[!side];
	}
	{
		const wleaf_t *l = &world.leaf[-1-n];
		int i;
		if (l->visframe != visframe || Node_Hidden (l->mins))
			return;
		if (view.areabits && !(view.areabits[l->area>>3] & 1<<(l->area&7)))
			return;
		for (i=0 ; i<l->nummark ; i++)
			world.surf[world.mark[l->firstmark + i]].visframe = frame;
	}
}

static void Sub_Draw (const entity_t *e, const model_t *m)
{
	const wmodel_t *w;
	float t[3][4];
	vec3_t eye, mins, maxs, a;
	int i, start = ntransparent;
	qboolean turned = e->angles[0] || e->angles[1] || e->angles[2];

	if (m->sub <= 0 || m->sub >= world.nmodels)
		return;
	w = &world.model[m->sub];
	for (i=0 ; i<3 ; i++)
	{
		mins[i] = e->origin[i] + (turned ? -w->radius : w->mins[i]);
		maxs[i] = e->origin[i] + (turned ? w->radius : w->maxs[i]);
	}
	if (Box_Hidden (mins, maxs))
		return;
	VectorSubtract (view.vieworg, e->origin, eye);
	if (turned)
	{
		vec3_t f, r, u, v;
		VectorCopy (eye, v);
		AngleVectors ((float *)e->angles, f, r, u);
		eye[0] = DotProduct (v, f);
		eye[1] = -DotProduct (v, r);
		eye[2] = DotProduct (v, u);
	}
	VectorCopy (e->angles, a);
	Matrix_Entity (e->origin, a, t);
	Matrix_Use (t);
	current = e;
	for (i=0 ; i<w->numsurf ; i++)
	{
		const wsurf_t *s = &world.surf[w->firstsurf + i];
		const cplane_t *p = &map_planes[s->plane];
		if ((DotProduct (eye, p->normal) - p->dist < 0) == s->side)
			Surf_Add (w->firstsurf + i, 0);
	}
	Chains_Draw (e->origin);
	while (ntransparent > start)
		Surf_Draw (transparent[--ntransparent], e->origin);
	current = NULL;
	Matrix_Use (base);
}

/* ----------------------------------------------------------------- figures */
static void Mesh_Light (const entity_t *e, float *l)
{
	int i;
	if (e->flags & (RF_SHELL_HALF_DAM|RF_SHELL_GREEN|RF_SHELL_RED|RF_SHELL_BLUE|RF_SHELL_DOUBLE))
	{
		VectorClear (l);
		if (e->flags & RF_SHELL_HALF_DAM) { l[0] = 0.56f; l[1] = 0.59f; l[2] = 0.45f; }
		if (e->flags & RF_SHELL_DOUBLE) { l[0] = 0.9f; l[1] = 0.7f; }
		if (e->flags & RF_SHELL_RED) l[0] = 1;
		if (e->flags & RF_SHELL_GREEN) l[1] = 1;
		if (e->flags & RF_SHELL_BLUE) l[2] = 1;
		return;
	}
	if ((e->flags & RF_FULLBRIGHT) || (view.rdflags & RDF_NOWORLDMODEL))
		l[0] = l[1] = l[2] = 1;
	else
	{
		Light_Point (e->origin, l);
		if (e->flags & RF_WEAPONMODEL)
		{
			float m = l[0] > l[1] ? l[0] : l[1];
			r_lightlevel->value = 150 * (l[2] > m ? l[2] : m);
		}
	}
	if ((e->flags & RF_MINLIGHT) && l[0] <= 0.1f && l[1] <= 0.1f && l[2] <= 0.1f)
		l[0] = l[1] = l[2] = 0.1f;
#ifdef KINGPIN
	if (e->flags & RF_MINLIGHT && l[0] < 0.18f && l[1] < 0.18f && l[2] < 0.18f)
		for (i=0 ; i<3 ; i++)
			l[i] = 0.14f + l[i] * 0.4f;
	if (e->flags & RF_WEAPONMODEL && l[0] < 0.25f && l[1] < 0.25f && l[2] < 0.25f)
		for (i=0 ; i<3 ; i++)
			l[i] = 0.25f + l[i] * 0.3f;      /* the levels are darker than those of Quake II */
#endif
	if (e->flags & RF_GLOW)
		for (i=0 ; i<3 ; i++)
		{
			float s = l[i] + 0.1f * sin (view.time * 7);
			l[i] = s < l[i] * 0.8f ? l[i] * 0.8f : s;
		}
	if ((view.rdflags & RDF_IRGOGGLES) && (e->flags & RF_IR_VISIBLE))
	{
		l[0] = 1;
		l[1] = l[2] = 0;
	}
}
static void Mesh_Draw (entity_t *e, const model_t *m)
{
	static struct { float x, y, z, w; uint32_t argb; } p[1024];
	static rtVertex_t v[MAXCORNERS];
	const meshHead_t *h = m->data;
	const mcorner_t *c = (const mcorner_t *)((byte *)h + h->atCorners);
	const unsigned short *strip = (const unsigned short *)((byte *)h + h->atStrips);
	const mframe_t *now, *old;
	const float *shade = dots[((int)(e->angles[1] * (16 / 360.0f))) & 15];
	float t[3][4], back = e->backlerp, front, move[3], fs[3], bs[3], light[3], alpha, puff = 0, shades[3];
	vec3_t a, delta, f, r, u;
	image_t *skin;
	rtState_t st;
	int fn, fo, i, k, near = 0, l = 0, rr = 0, tt = 0, b = 0;
	qboolean shell = (e->flags & (RF_SHELL_HALF_DAM|RF_SHELL_GREEN|RF_SHELL_RED|RF_SHELL_BLUE|RF_SHELL_DOUBLE)) != 0;

	if (h->verts > 1024 || h->corners > MAXCORNERS)
		return;
	fn = e->frame;
	fo = e->oldframe;
	i = h->places ? h->places : h->frames;
	if (fn < 0 || fn >= i)
		fn = fo = 0;
	if (fo < 0 || fo >= i)
		fo = fn;
	front = 1 - back;
	if (h->places)
	{	/* some frames of the original lie in the middle between two that are here */
		const unsigned short *place = (const unsigned short *)((byte *)h + h->atPlaces);
		int an = place[fn], ao = place[fo], hn = an >> 15, ho = ao >> 15;
		an &= 0x7fff;
		ao &= 0x7fff;
		if (an == ao && hn != ho)
		{
			front = hn ? front * 0.5f : 0.5f - front * 0.5f;
			fo = an;
			fn = an + 1;
		}
		else if (an == ao)
		{
			front = hn ? 0.5f : 1;
			fo = an;
			fn = an + hn;
		}
		else if (ho && !hn && an == ao + 1)
		{
			front = 0.5f + front * 0.5f;
			fo = ao;
			fn = an;
		}
		else
		{
			fo = ao + ho;
			fn = an;
		}
	}
	now = (const mframe_t *)((byte *)h + h->atFrames + fn * h->framesize);
	old = (const mframe_t *)((byte *)h + h->atFrames + fo * h->framesize);

	VectorSubtract (e->oldorigin, e->origin, delta);
	VectorCopy (e->angles, a);
	AngleVectors (a, f, r, u);
	move[0] = DotProduct (delta, f);
	move[1] = -DotProduct (delta, r);
	move[2] = DotProduct (delta, u);
	for (i=0 ; i<3 ; i++)
	{
		move[i] = back * move[i] + (1 - front) * old->move[i] + front * now->move[i];
		fs[i] = front * now->scale[i];
		bs[i] = (1 - front) * old->scale[i];
	}
	if (!(e->flags & RF_WEAPONMODEL))
	{	/* the box around it, turned any way */
		vec3_t mins, maxs;
		float size = 0;
		for (i=0 ; i<3 ; i++)
		{
			float x = fabs (now->move[i]), y = fabs (now->move[i] + now->scale[i] * 255);
			size += (x > y ? x : y) * (x > y ? x : y);
		}
		size = sqrt (size) + 8;
		for (i=0 ; i<3 ; i++)
		{
			mins[i] = e->origin[i] - size;
			maxs[i] = e->origin[i] + size;
		}
		if (!(view.rdflags & RDF_NOWORLDMODEL) && Box_Hidden (mins, maxs))
			return;
	}
	Mesh_Light (e, light);
	alpha = e->flags & RF_TRANSLUCENT ? e->alpha : 1;
	if (shell)
		puff = e->flags & RF_WEAPONMODEL ? 0.5f : 4;
	Matrix_Entity (e->origin, a, t);
	Matrix_Use (t);
	depth = e->flags & RF_DEPTHHACK ? 16 : 1;
	for (i=0 ; i<3 ; i++)
		shades[i] = light[i] * 255;

	for (i=0 ; i<h->verts ; i++)
	{
		const uint8_t *n = now->v[i], *o = old->v[i];
		float q[3], s[3], d;
		int cr, cg, cb;
		q[0] = move[0] + n[0] * fs[0] + o[0] * bs[0];
		q[1] = move[1] + n[1] * fs[1] + o[1] * bs[1];
		q[2] = move[2] + n[2] * fs[2] + o[2] * bs[2];
		if (shell)
		{
			q[0] += puff * bytedirs[n[3]][0];
			q[1] += puff * bytedirs[n[3]][1];
			q[2] += puff * bytedirs[n[3]][2];
			d = 1;
		}
		else
			d = shade[n[3]];
		Transform (q, s);
		p[i].w = s[2];
		if (s[2] < NEARW)
		{
			near++;
			p[i].x = s[0];
			p[i].y = s[1];
		}
		else
		{
			float w = Inverse (s[2]);
			p[i].x = s[0] * w;
			p[i].y = s[1] * w;
			p[i].z = w * depth;
			l += p[i].x < left;
			rr += p[i].x > right;
			tt += p[i].y < top;
			b += p[i].y > bottom;
		}
		cr = shades[0] * d;
		cg = shades[1] * d;
		cb = shades[2] * d;
		p[i].argb = (cr > 255 ? 255 : cr) << 16 | (cg > 255 ? 255 : cg) << 8 | (cb > 255 ? 255 : cb);
	}
	Matrix_Use (base);
	if (near == h->verts || l == h->verts || rr == h->verts || tt == h->verts || b == h->verts)
	{
		depth = 1;
		return;
	}
	countMesh++;
	skin = e->skin;
	if (!skin)
	{
		skin = e->skinnum >= 0 && e->skinnum < m->nskins ? m->skins[e->skinnum] : NULL;
		if (!skin && m->nskins)
			skin = m->skins[0];
	}
	State (&st, alpha < 1 ? RT_LIST_BLEND : skin && skin->alpha ? RT_LIST_PUNCH : RT_LIST_OPAQUE, shell || !skin ? -1 : skin->slot);
	{
		uint32_t al = (uint32_t)(alpha * 255) << 24;
		for (i=0 ; i<h->corners ; i++, c++)
		{
			k = c->vert;
			v[i].x = p[k].x;
			v[i].y = p[k].y;
			v[i].z = near && p[k].w < NEARW ? 0 : p[k].z;
			v[i].u = c->u;
			v[i].v = c->v;
			v[i].argb = p[k].argb | al;
		}
		c -= h->corners;
	}
	if (!near)
		RTB_Strips (&st, v, strip, h->strips);
	else
	{	/* one triangle after the other */
		int start = 0;
		for (i=0 ; i<h->strips ; i++)
		{
			if (i - start >= 2)
			{
				rtVertex_t q[4];
				for (k=0 ; k<3 ; k++)
				{
					int n = strip[i-2+k] & ~RT_LAST;
					q[k] = v[n];
					q[k].z = p[c[n].vert].w;
					if (q[k].z >= NEARW)
					{
						q[k].x *= q[k].z;
						q[k].y *= q[k].z;
					}
				}
				if ((k = Clip (q, 3)))
					RTB_Strips (&st, q, fan[k], k);
			}
			if (strip[i] & RT_LAST)
				start = i + 1;
		}
	}
	depth = 1;
}

static void Quad (const rtState_t *st, const vec3_t p, float l, float r, float d, float u, uint32_t argb)
{
	rtVertex_t v[5];
	int i;
	for (i=0 ; i<4 ; i++)
	{
		float o[3], x = i == 0 || i == 3 ? l : r, y = i < 2 ? u : d;
		vec3_t q;
		VectorMA (p, x, vright, q);
		VectorMA (q, y, vup, q);
		Transform (q, o);
		v[i].x = o[0]; v[i].y = o[1]; v[i].z = o[2];
		v[i].u = i == 0 || i == 3 ? 0 : 1;
		v[i].v = i < 2 ? 0 : 1;
		v[i].argb = argb;
	}
	if ((i = Clip (v, 4)))
		RTB_Strips (st, v, fan[i], i);
}
static void Sprite_Draw (const entity_t *e, const model_t *m)
{
	const dsprite_t *s = m->data;
	int n = (unsigned)e->frame % s->numframes;
	const dsprframe_t *f = &s->frames[n];
	float alpha = e->flags & RF_TRANSLUCENT ? e->alpha : 1;
	rtState_t st;
	if (!m->skins[n])
		return;
	State (&st, alpha < 1 ? RT_LIST_BLEND : RT_LIST_PUNCH, m->skins[n]->slot);
	st.clampU = st.clampV = 1;
	Quad (&st, e->origin, -f->origin_x, f->width - f->origin_x, -f->origin_y, f->height - f->origin_y, Color (1, 1, 1, alpha));
}
#ifdef KINGPIN
/* a picture in the air: oldorigin = width, height, how far it is turned; skinnum = colour; frame 1 = shines */
static void Puff_Draw (const entity_t *e)
{
	static const float side[4][2] = { {-1,1}, {1,1}, {1,-1}, {-1,-1} };
	const image_t *im = e->skin;
	float a = e->oldorigin[2] * (M_PI/180), c = cos (a), s = sin (a);
	rtVertex_t v[5];
	rtState_t st;
	int i;
	if (!im)
		return;
	State (&st, RT_LIST_BLEND, im->slot);
	if (e->frame)
	{
		st.dst = RT_ONE;
		st.fog = 0;
	}
	st.clampU = st.clampV = 1;
	for (i=0 ; i<4 ; i++)
	{
		float o[3], x = side[i][0] * e->oldorigin[0] * 0.5f, y = side[i][1] * e->oldorigin[1] * 0.5f;
		vec3_t q;
		VectorMA (e->origin, x*c - y*s, vright, q);
		VectorMA (q, x*s + y*c, vup, q);
		Transform (q, o);
		v[i].x = o[0]; v[i].y = o[1]; v[i].z = o[2];
		v[i].u = i == 0 || i == 3 ? 0 : im->right;
		v[i].v = i < 2 ? 0 : im->bottom;
		v[i].argb = (e->skinnum & 0xffffff) | (uint32_t)(e->alpha * 255) << 24;
	}
	if ((i = Clip (v, 4)))
		RTB_Strips (&st, v, fan[i], i);
}
#endif
static void Beam_Draw (const entity_t *e)
{
	vec3_t dir, a, b, first[6];
	rtVertex_t v[5];
	rtState_t st;
	int i, k;
	uint32_t argb = (palette32[e->skinnum & 255] & 0xffffff) | (uint32_t)(e->alpha * 255) << 24;
	VectorSubtract (e->oldorigin, e->origin, dir);
	if (VectorNormalize (dir) == 0)
		return;
	PerpendicularVector (a, dir);
	CrossProduct (dir, a, b);
	for (i=0 ; i<6 ; i++)
	{
		VectorMA (e->origin, e->frame * 0.5f * cos (i * (M_PI/3)), a, first[i]);
		VectorMA (first[i], e->frame * 0.5f * sin (i * (M_PI/3)), b, first[i]);
	}
	State (&st, RT_LIST_BLEND, -1);
	VectorSubtract (e->oldorigin, e->origin, dir);
	for (i=0 ; i<6 ; i++)
	{
		for (k=0 ; k<4 ; k++)
		{
			vec3_t p;
			float o[3];
			VectorCopy (first[(k == 1 || k == 2 ? i+1 : i) % 6], p);
			if (k >= 2)
				VectorAdd (p, dir, p);
			Transform (p, o);
			v[k].x = o[0]; v[k].y = o[1]; v[k].z = o[2];
			v[k].u = v[k].v = 0;
			v[k].argb = argb;
		}
		if ((k = Clip (v, 4)))
			RTB_Strips (&st, v, fan[k], k);
	}
}
static void Entities_Draw (qboolean blended)
{
	int i;
	for (i=0 ; i<view.num_entities ; i++)
	{
		entity_t *e = &view.entities[i];
		if (((e->flags & RF_TRANSLUCENT) != 0) != blended)
			continue;
		if (view.viewer && e->owner && (e->owner > 0 ? e->owner == view.viewer : -e->owner != view.viewer))
			continue;
		if (e->flags & RF_BEAM)
			Beam_Draw (e);
#ifdef KINGPIN
		else if (e->flags & RF_PUFF)
			Puff_Draw (e);
#endif
		else if (!e->model)
			continue;
		else if (e->model->type == MOD_WORLD)
			Sub_Draw (e, e->model);
		else if (e->model->type == MOD_MESH)
#ifdef KINGPIN
		{
			int k, actor = e->model->actor;
			if (actor)
				e->skin = Actor_Skin (actor, 1, e->skinnum);
			Mesh_Draw (e, e->model);
			for (k=0 ; k<PARTS ; k++)
				if (e->model->part[k])
				{
					int s = e->skinnum;
					e->skin = actor ? Actor_Skin (actor, k*2, s) : NULL;
					if (!actor)
						e->skinnum = 0;
					Mesh_Draw (e, e->model->part[k]);
					e->skinnum = s;
				}
		}
#else
			Mesh_Draw (e, e->model);
#endif
		else if (e->model->type == MOD_SPRITE)
			Sprite_Draw (e, e->model);
	}
}
static void Particles_Draw (void)
{
	const particle_t *p = view.particles;
	rtState_t st;
	int i;
	State (&st, RT_LIST_BLEND, dotSlot);
	st.clampU = st.clampV = 1;
	for (i=0 ; i<view.num_particles ; i++, p++)
	{	/* a triangle around the dot */
		rtVertex_t v[3];
		float o[3], w, s;
		uint32_t argb = (palette32[p->color & 255] & 0xffffff) | (uint32_t)((p->alpha > 1 ? 1 : p->alpha) * 255) << 24;
		Transform (p->origin, o);
		if (o[2] < NEARW * 2)
			continue;
		w = Inverse (o[2]);
		o[0] *= w;
		o[1] *= w;
		if (o[0] < left || o[0] > right || o[1] < top || o[1] > bottom)
			continue;
		s = (o[2] < 20 ? 1 : 1 + o[2] * 0.004f) * 440 * w;      /* never smaller than a pixel or two */
		v[0].x = o[0] - s * 0.5f; v[0].y = o[1] - s * 0.5f; v[0].u = 0; v[0].v = 0;
		v[1].x = v[0].x + s * 2;  v[1].y = v[0].y;          v[1].u = 2; v[1].v = 0;
		v[2].x = v[0].x;          v[2].y = v[0].y + s * 2;  v[2].u = 0; v[2].v = 2;
		v[0].z = v[1].z = v[2].z = w;
		v[0].argb = v[1].argb = v[2].argb = argb;
		RTB_Strips (&st, v, fan[3], 3);
	}
}
static void Sky_Draw (void)
{
	/* x: right side, y: behind ... as in the original: corners of the cube for s, t */
	static const int st2vec[6][3] = { {3,-1,2}, {-3,1,2}, {1,3,2}, {-1,-3,2}, {-2,-1,3}, {2,-1,-3} };
	static const int order[6] = { 0, 2, 1, 3, 4, 5 };
	float t[3][4];
	vec3_t a;
	int i, j, k;
	rtState_t st;
	if (!sky.side[0])
		return;
	VectorClear (a);
	if (sky.rotate)
		a[1] = view.time * sky.rotate * (sky.axis[2] < 0 ? -1 : 1);
	Matrix_Entity (view.vieworg, a, t);
	Matrix_Use (t);
	depth = 0.001f;
	for (i=0 ; i<6 ; i++)
	{
		rtVertex_t v[6];
		const image_t *im = sky.side[order[i]];
		if (!im)
			continue;
		State (&st, RT_LIST_OPAQUE, im->slot);
		st.clampU = st.clampV = 1;
		for (j=0 ; j<4 ; j++)
		{
			float s = j == 0 || j == 3 ? -1 : 1, u = j < 2 ? 1 : -1, b[3], o[3];
			vec3_t p;
			b[0] = s * 512; b[1] = u * 512; b[2] = 512;
			for (k=0 ; k<3 ; k++)
				p[k] = st2vec[i][k] < 0 ? -b[-st2vec[i][k]-1] : b[st2vec[i][k]-1];
			Transform (p, o);
			v[j].x = o[0]; v[j].y = o[1]; v[j].z = o[2];
			v[j].u = (s + 1) * 0.5f * (255.0f/256) + 0.5f/256;
			v[j].v = (1 - u) * 0.5f * (255.0f/256) + 0.5f/256;
			v[j].argb = 0xffffffff;
		}
		if ((j = Clip (v, 4)))
			RTB_Strips (&st, v, fan[j], j);
	}
	depth = 1;
	Matrix_Use (base);
}

/* ----------------------------------------------------------- the whole view */
static float windowX, windowY, SCALE = 2;
void R_Window (int x, int y, int w, int h, float scale)
{
	windowX = x;
	windowY = y;
	SCALE = scale;
	viddef.width = w / scale;
	viddef.height = h / scale;
	RTB_Clip (x, y, x + w, y + h);
}
static void View_Setup (void)
{
	float x = windowX + view.x * SCALE, y = windowY + view.y * SCALE, w = view.width * SCALE * 0.5f, h = view.height * SCALE * 0.5f;
	float tx = w / tan (view.fov_x * (M_PI/360)), ty = h / tan (view.fov_y * (M_PI/360));
	int i, k;
	AngleVectors (view.viewangles, vfwd, vright, vup);
	left = x; right = x + 2*w; top = y; bottom = y + 2*h;
	for (i=0 ; i<3 ; i++)
	{
		base[0][i] = vright[i] * tx + vfwd[i] * (x + w);
		base[1][i] = -vup[i] * ty + vfwd[i] * (y + h);
		base[2][i] = vfwd[i];
	}
	for (i=0 ; i<3 ; i++)
		base[i][3] = -DotProduct (base[i], view.vieworg);
	for (i=0 ; i<4 ; i++)
	{
		cplane_t *p = &frustum[i];
		for (k=0 ; k<3 ; k++)
			p->normal[k] = i == 0 ? base[0][k] - left * vfwd[k] : i == 1 ? right * vfwd[k] - base[0][k]
				: i == 2 ? base[1][k] - top * vfwd[k] : bottom * vfwd[k] - base[1][k];
		VectorNormalize (p->normal);
		p->type = PLANE_ANYZ;
		p->dist = DotProduct (view.vieworg, p->normal);
		p->signbits = (p->normal[0] < 0) | (p->normal[1] < 0) << 1 | (p->normal[2] < 0) << 2;
	}
	depth = 1;
	Matrix_Use (base);
}
static float fogDensity;
void R_Fog (float density, float r, float g, float b)
{
	fogDensity = density;
	RTB_Fog (density, r, g, b);
}
static void Flat (float x, float y, float w, float h, uint32_t argb);
static void R_RenderFrame (refdef_t *fd)
{
	int start = Sys_Milliseconds ();
	view = *fd;
	frame++;
	View_Setup ();
	countSurfs = countMesh = ntransparent = 0;
	if (!(view.rdflags & RDF_NOWORLDMODEL))
	{
		if (!world.file)
			return;
		World_Mark ();
		Sky_Draw ();
		foggy = fogDensity > 0;
		World_Walk (0);
		Chains_Draw (vec3_origin);
	}
	Entities_Draw (false);
	Entities_Draw (true);
	Particles_Draw ();
	while (ntransparent > 0)
		Surf_Draw (transparent[--ntransparent], vec3_origin);
	foggy = false;
	if (view.blend[3] > 0)
		Flat (view.x, view.y, view.width, view.height, Color (view.blend[0], view.blend[1], view.blend[2], view.blend[3]));
	if (r_speeds->value)
		Com_Printf ("%4d surfaces %3d figures %3d sparks %3d ms\n", countSurfs, countMesh, view.num_particles, Sys_Milliseconds () - start);
}

/* --------------------------------------------------- pictures on the screen */
static float zNow;
static void Rect (const rtState_t *st, float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t argb)
{
	rtVertex_t v[4];
	float s = SCALE;
	int i;
	zNow += 1;
	for (i=0 ; i<4 ; i++)
	{
		v[i].x = windowX + (i == 1 || i == 2 ? x + w : x) * s;
		v[i].y = windowY + (i >= 2 ? y + h : y) * s;
		v[i].z = zNow;
		v[i].u = i == 1 || i == 2 ? u1 : u0;
		v[i].v = i >= 2 ? v1 : v0;
		v[i].argb = argb;
	}
	RTB_Strips (st, v, fan[4], 4);
}
static void State2D (rtState_t *st, int slot)
{
	State (st, RT_LIST_BLEND, slot);
	st->depth = RT_DEPTH_ALWAYS;
	st->clampU = st->clampV = 1;
}
static void Flat (float x, float y, float w, float h, uint32_t argb)
{
	rtState_t st;
	State2D (&st, -1);
	Rect (&st, x, y, w, h, 0, 0, 0, 0, argb);
}
#ifdef KINGPIN         /* its pictures are made for 640x480 */
#define PICS 2
#else
#define PICS 1
#endif
static void R_DrawGetPicSize (int *w, int *h, char *name)
{
	image_t *i = R_RegisterPic (name);
	*w = i ? i->w / PICS : -1;
	*h = i ? i->h / PICS : -1;
}
static void R_DrawStretchPic (int x, int y, int w, int h, char *name)
{
	image_t *i = R_RegisterPic (name);
	rtState_t st;
	if (!i)
		return;
	State2D (&st, i->slot);
	Rect (&st, x, y, w, h, 0, 0, i->right, i->bottom, 0xffffffff);
}
static void R_DrawPic (int x, int y, char *name)
{
	image_t *i = R_RegisterPic (name);
	if (i)
		R_DrawStretchPic (x, y, i->w / PICS, i->h / PICS, name);
}
static void R_DrawChar (int x, int y, int c)
{
	static image_t *chars;
	rtState_t st;
	float u, v;
	c &= 255;
	if ((c & 127) == 32 || y <= -8)
		return;
	if (!chars && !(chars = R_RegisterPic ("conchars")))
		return;
	u = (c & 15) / 16.0f;
	v = (c >> 4) / 16.0f;
	State2D (&st, chars->slot);
	st.nearest = 1;
	Rect (&st, x, y, 8, 8, u, v, u + 1/16.0f, v + 1/16.0f, 0xffffffff);
}
static void R_DrawTileClear (int x, int y, int w, int h, char *name)
{
	image_t *i = R_RegisterPic (name);
	rtState_t st;
	if (!i)
	{
		Flat (x, y, w, h, 0xff000000);
		return;
	}
	State2D (&st, i->slot);
	st.clampU = st.clampV = 0;
	Rect (&st, x, y, w, h, x / 64.0f, y / 64.0f, (x+w) / 64.0f, (y+h) / 64.0f, 0xffffffff);
}
static void R_DrawFill (int x, int y, int w, int h, int c) { Flat (x, y, w, h, palette32[c & 255] | 0xff000000); }
static void R_DrawFadeScreen (void) { Flat (0, 0, viddef.width, viddef.height, 0xcc000000); }
static void R_DrawStretchRaw (int x, int y, int w, int h, int cols, int rows, byte *data)
{	/* films */
	byte *rgba = Z_Malloc (256*256*4);
	int i, j;
	rtState_t st;
	for (j=0 ; j<256 ; j++)
	{
		const byte *from = data + j * rows / 256 * cols;
		for (i=0 ; i<256 ; i++)
		{
			uint32_t c = cinPalette[from[i * cols / 256]];
			byte *o = rgba + (j*256+i)*4;
			o[0] = c >> 16; o[1] = c >> 8; o[2] = c; o[3] = 255;
		}
	}
	if (rawSlot < 0)
		rawSlot = RTB_NewTexture ();
	RTB_Upload (rawSlot, 256, 256, rgba, 0);
	Z_Free (rgba);
	State2D (&st, rawSlot);
	Rect (&st, x, y, w, h, 0, 0, 1, 1, 0xffffffff);
}
static void R_CinematicSetPalette (const unsigned char *p)
{
	int i;
	for (i=0 ; i<256 ; i++)
		cinPalette[i] = p ? p[i*3]<<16 | p[i*3+1]<<8 | p[i*3+2] : palette32[i];
	if (!p && rawSlot >= 0)
	{
		RTB_FreeTexture (rawSlot);
		rawSlot = -1;
	}
}

/* --------------------------------------------------------------- the frame */
static qboolean inFrame;
static cvar_t *vid_bright, *scr_fps;
static void R_BeginFrame (float separation)
{
	if (!inFrame)
		RTB_BeginFrame ();
	inFrame = true;
	R_Window (0, 0, 640, 480, 2);
	zNow = 100;
	left = top = 0;
	right = 640;
	bottom = 480;
}
static void R_EndFrame (void)
{
	if (inFrame)
	{
		static int count, since, rate;
		int now = Sys_Milliseconds ();
		count++;
		if (now - since > 1000)
		{
			rate = count * 1000 / (now - since);
			since = now;
			count = 0;
		}
		if (scr_fps->value)
		{
			char *p = va("%3i", rate);
			int i;
			for (i=0 ; p[i] ; i++)
				R_DrawChar (viddef.width - 40 + i*8, 8, p[i]);
		}
		if (vid_bright->value > 0)
		{	/* picture x (1 + brightness) */
			rtState_t st;
			int c = vid_bright->value > 1 ? 255 : 255 * vid_bright->value;
			State2D (&st, -1);
			st.src = RT_OTHER;
			st.dst = RT_ONE;
			Rect (&st, 0, 0, viddef.width, viddef.height, 0, 0, 0, 0, 0xff000000 | c * 0x10101);
		}
		RTB_EndFrame ();
	}
	inFrame = false;
}
static qboolean R_Init (void *a, void *b)
{
	byte *p;
	int i;
	RTB_Init ();
	Strips_Init ();
	r_lightlevel = Cvar_Get ("r_lightlevel", "0", 0);
	vid_bright = Cvar_Get ("vid_bright", "0.3", CVAR_ARCHIVE);
	scr_fps = Cvar_Get ("scr_fps", "0", CVAR_ARCHIVE);
	r_speeds = Cvar_Get ("r_speeds", "0", 0);
	r_novis = Cvar_Get ("r_novis", "0", 0);
	r_nolight = Cvar_Get ("r_nolight", "0", 0);
	FS_LoadFile ("palette.bin", (void **)&p);
	if (!p)
		Com_Error (ERR_FATAL, "no palette.bin on the disc");
	for (i=0 ; i<256 ; i++)
	{
		palette32[i] = p[i*3]<<16 | p[i*3+1]<<8 | p[i*3+2];
		palette[i][0] = p[i*3] / 255.0f;
		palette[i][1] = p[i*3+1] / 255.0f;
		palette[i][2] = p[i*3+2] / 255.0f;
	}
	FS_FreeFile (p);
	R_CinematicSetPalette (NULL);
	MakeDots ();
	oldCluster = -9;
	return true;
}
static void R_Shutdown (void) { World_Free (); }
static void R_AppActivate (qboolean a) { }

refexport_t GetRefAPI (refimport_t r)
{
	refexport_t e;
	memset (&e, 0, sizeof(e));
	e.api_version = API_VERSION;
	e.Init = R_Init;
	e.Shutdown = R_Shutdown;
	e.BeginRegistration = R_BeginRegistration;
	e.RegisterModel = R_RegisterModel;
	e.RegisterSkin = R_RegisterSkin;
	e.RegisterPic = R_RegisterPic;
	e.SetSky = R_SetSky;
	e.EndRegistration = R_EndRegistration;
	e.RenderFrame = R_RenderFrame;
	e.DrawGetPicSize = R_DrawGetPicSize;
	e.DrawPic = R_DrawPic;
	e.DrawStretchPic = R_DrawStretchPic;
	e.DrawChar = R_DrawChar;
	e.DrawTileClear = R_DrawTileClear;
	e.DrawFill = R_DrawFill;
	e.DrawFadeScreen = R_DrawFadeScreen;
	e.DrawStretchRaw = R_DrawStretchRaw;
	e.CinematicSetPalette = R_CinematicSetPalette;
	e.BeginFrame = R_BeginFrame;
	e.EndFrame = R_EndFrame;
	e.AppActivate = R_AppActivate;
	return e;
}
