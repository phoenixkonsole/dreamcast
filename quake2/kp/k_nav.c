/* The way from one place to another. The demo has a net of places for every level, the converter
 * makes navdata/<level>.nav of it. GPL-2.0-or-later. */
#include "k_local.h"
int FS_LoadFile (char *path, void **buffer);
void FS_FreeFile (void *buffer);
void *Z_Malloc (int size);
void Com_DPrintf (char *fmt, ...);

typedef struct { short at[3], link[16]; } node_t;
static byte *file;
static node_t *node;
static int nodes;
static char loaded[MAX_QPATH];

void K_NavLoad (void)
{
	int size;
	if (!strcmp (loaded, level.mapname))
		return;
	if (file)
		FS_FreeFile (file);
	file = NULL;
	nodes = 0;
	strcpy (loaded, level.mapname);
	size = FS_LoadFile (va("navdata/%s.nav", level.mapname), (void **)&file);
	if (!file || size < 8 || memcmp (file, "KNAV", 4))
		return;
	nodes = *(int *)(file + 4);
	if (size < 8 + nodes * (int)sizeof(node_t))
		nodes = 0;
	node = (node_t *)(file + 8);
	Com_DPrintf ("%d places to walk\n", nodes);
}
int K_NavCount (void) { return nodes; }
void K_NavPlace (int n, vec3_t at) { VectorCopy (node[n].at, at); }
static qboolean Free (edict_t *self, const vec3_t from, const vec3_t to)
{	/* as wide as a figure, above steps */
	static vec3_t mins = { -14, -14, -4 }, maxs = { 14, 14, 24 };
	trace_t t = gi.trace ((float *)from, mins, maxs, (float *)to, self, MASK_SOLID);
	return t.fraction == 1 || (t.ent && t.ent != world && t.ent->use && !t.ent->kp.key);     /* a door */
}
static int Nearest (edict_t *self, const vec3_t p, qboolean check)
{
	int best = -1, i, k, tried[6], n = 0;
	for (k=0 ; k<6 ; k++)
	{
		float bestDist = 768*768;
		vec3_t a;
		best = -1;
		for (i=0 ; i<nodes ; i++)
		{
			float x = node[i].at[0] - p[0], y = node[i].at[1] - p[1], z = (node[i].at[2] - p[2]) * 3, d = x*x + y*y + z*z;
			int j;
			for (j=0 ; j<n && tried[j] != i ; j++) ;
			if (j == n && d < bestDist)
			{
				bestDist = d;
				best = i;
			}
		}
		if (best < 0 || !check)
			break;
		VectorSet (a, node[best].at[0], node[best].at[1], node[best].at[2]);
		if (Free (self, p, a))
			return best;
		tried[n++] = best;
	}
	return n ? tried[0] : best;
}
static short heap[1024 * 4];
static float heapCost[1024 * 4], cost[1024];
static short from[1024];
static int heaps;
static void Push (int n, float c)
{
	int i = heaps++;
	if (i >= 4095)
	{
		heaps--;
		return;
	}
	for ( ; i > 0 && heapCost[(i-1)/2] > c ; i=(i-1)/2)
	{
		heap[i] = heap[(i-1)/2];
		heapCost[i] = heapCost[(i-1)/2];
	}
	heap[i] = n;
	heapCost[i] = c;
}
static int Pop (float *c)
{
	int n = heap[0], i = 0, k;
	float x;
	*c = heapCost[0];
	heaps--;
	x = heapCost[heaps];
	while ((k = i*2 + 1) < heaps)
	{
		if (k+1 < heaps && heapCost[k+1] < heapCost[k])
			k++;
		if (heapCost[k] >= x)
			break;
		heap[i] = heap[k];
		heapCost[i] = heapCost[k];
		i = k;
	}
	heap[i] = heap[heaps];
	heapCost[i] = x;
	return n;
}
static float Dist (const short *a, const short *b)
{
	float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
	return sqrt (x*x + y*y + z*z);
}
/* target -1: as far from "away" as it gets */
static qboolean Way (edict_t *self, int start, int target, const float *away)
{
	kp_t *k = KP(self);
	int i, n, best = -1, length;
	float c, bestScore = -1;
	if (start < 0 || nodes > 1024)
		return false;
	for (i=0 ; i<nodes ; i++)
		cost[i] = 1e9f;
	heaps = 0;
	cost[start] = 0;
	from[start] = -1;
	Push (start, target >= 0 ? Dist (node[start].at, node[target].at) : 0);
	while (heaps)
	{
		n = Pop (&c);
		if (n == target)
		{
			best = n;
			break;
		}
		if (target < 0)
		{
			float x = node[n].at[0] - away[0], y = node[n].at[1] - away[1], s = x*x + y*y;
			if (c > 1200)
				break;
			if (s > bestScore)
			{
				bestScore = s;
				best = n;
			}
		}
		for (i=0 ; i<16 && node[n].link[i] >= 0 ; i++)
		{
			int o = node[n].link[i];
			float d = cost[n] + Dist (node[n].at, node[o].at);
			if (node[o].at[2] > node[n].at[2] + 60)
				d += 2000;          /* they do not climb here */
			if (d >= cost[o])
				continue;
			cost[o] = d;
			from[o] = n;
			Push (o, d + (target >= 0 ? Dist (node[o].at, node[target].at) : 0));
		}
	}
	k->paths = k->at = 0;
	if (best < 0)
		return false;
	for (length=0, n=best ; n >= 0 ; n=from[n])
		length++;
	for (n=best ; n >= 0 ; n=from[n])
		if (--length < K_PATH)
		{
			VectorCopy (node[n].at, k->path[length]);
			if (length >= k->paths)
				k->paths = length + 1;
		}
	return true;
}
qboolean K_NavPath (edict_t *self, const vec3_t to)
{
	int a, b;
	if (!nodes)
		return false;
	a = Nearest (self, self->s.origin, true);
	b = Nearest (self, to, true);
	return b >= 0 && Way (self, a, b, NULL);
}
qboolean K_NavAway (edict_t *self, const vec3_t from)
{
	return nodes && Way (self, Nearest (self, self->s.origin, true), -1, from);
}
