/*
 * Sound: every sound has a channel of the sound chip, nothing is mixed by the main processor. The
 * samples (ADPCM, made by tools/q2data) stay in the memory of the chip. This takes the place of
 * snd_dma.c, snd_mem.c and snd_mix.c. What does not fit there is read when it is played, by a thread
 * of its own: nobody waits for the disc. Follows rtcw/sys/rt_sound.c. GPL-3.0-or-later.
 */
#include <ctype.h>
#include "../../engine/quake2/client/client.h"
#include "q_local.h"
#include "s_chip.h"

#define SOUNDS 700
#define VOICES 40
#define SIMPLE 65504            /* samples: more needs a ring that is filled again and again */
#define RINGS 6
#define RING 8192
#define NEARBY 80               /* as in the original */

typedef struct sfx_s {
	char name[MAX_QPATH];
	struct sfx_s *after;        /* next one in the memory of the chip */
	int at, size;               /* size 0: not there */
	int samples, rate, level, used, sector, bytes;
	byte ready, missing, stamp;
	float left, right;
} sfx_t;
typedef struct { char id[4]; unsigned short rate; byte channels, late; int samples, mouth, zero[4]; } head_t;
typedef struct {
	sfx_t *sound;
	int start, end, entity, channel, volume, pan, ring, written, last;
	unsigned heard;
	qboolean loop, fixed;
	vec3_t origin;
	float loud, fall;
} voice_t;

static sfx_t sounds[SOUNDS], *first;
static int count, level, base, memory, ringBase;
static voice_t voices[VOICES];
static byte ringUsed[RINGS], picture;
static qboolean started;
static vec3_t ear, earRight, ears[SPLITS];
static int nears = 1;           /* so many players sit before the screen */
static qboolean Own (int entity) { return entity == cl.playernum + 1 || (entity > 0 && entity <= nears); }
static byte part[16384 + 64] __attribute__((aligned(32)));
cvar_t *s_volume;
int snd_loads, snd_dropped;

/* ---- the thread that reads */
static struct { volatile int state; sfx_t *sound; } job;        /* 1: for the thread, 2: done, 3: not to be read */
static qboolean Read (sfx_t *s, byte *buffer)
{
	int done = 0, n;
	for ( ; done < s->bytes ; done += n)
	{	/* the head takes the first 32 bytes of the first sector, they go to the chip, too */
		n = s->bytes - done;
		if (n > 16384)
			n = 16384;
		if (!Q_DiscRead (s->sector + done / 2048, buffer, (n + 2047) & ~2047))
			return false;
		RT_ChipPut (s->at + done, buffer, (n + 31) & ~31);
	}
	return true;
}
void Snd_Read (void)
{
	static byte buffer[16384] __attribute__((aligned(32)));
	if (job.state == 1)
		job.state = Read (job.sound, buffer) ? 2 : 3;
	Music_Read ();
}

/* ---- volume */
static void Level (float left, float right, int *volume, int *pan)
{
	float loud = left > right ? left : right, quiet = left > right ? right : left, whole = 255 * loud * s_volume->value;
	int steps = 0;
	while (steps < 15 && quiet < loud * 0.841f)
	{
		quiet *= 1.4125f;
		steps++;
	}
	*volume = whole > 255 ? 255 : whole < 0 ? 0 : whole;
	*pan = left > right ? 127 - steps * 8 : 128 + steps * 8;
}
static void Place (const vec3_t origin, float loud, float fall, float *left, float *right)
{
	vec3_t to;
	float dist, side, l;
	if (nears > 1)
	{	/* the nearest one hears it, from the middle */
		int i;
		dist = 1e9f;
		for (i=0 ; i<nears ; i++)
		{
			VectorSubtract (origin, ears[i], to);
			l = VectorLength (to);
			dist = l < dist ? l : dist;
		}
		dist = (dist - NEARBY) * fall;
		l = (1 - (dist < 0 ? 0 : dist)) * loud;
		*left = *right = l < 0 ? 0 : fall ? l * 0.5f : l;
		return;
	}
	VectorSubtract (origin, ear, to);
	dist = VectorNormalize (to) - NEARBY;
	if (dist < 0)
		dist = 0;
	dist *= fall;
	side = fall ? DotProduct (earRight, to) : 0;
	l = (1 - dist) * loud;
	*right = l * (fall ? 0.5f * (1 + side) : 1);
	*left = l * (fall ? 0.5f * (1 - side) : 1);
	if (*left < 0) *left = 0;
	if (*right < 0) *right = 0;
}

/* ---- voices */
static void Voice_Stop (voice_t *v)
{
	if (!v->sound)
		return;
	RT_ChipStop (v - voices);
	if (v->ring >= 0)
		ringUsed[v->ring] = 0;
	v->sound = NULL;
}
static void Ring_Fill (voice_t *v, int bytes)
{
	static byte carry[RING/4 + 32] __attribute__((aligned(32)));
	const sfx_t *s = v->sound;
	int size = ((s->samples + 1) / 2) & ~3, n, from, to;
	for ( ; bytes > 0 ; bytes -= n, v->written += n)
	{
		from = v->loop ? v->written % size : v->written;
		to = v->written % RING;
		n = RING - to < bytes ? RING - to : bytes;
		if (n > RING/4) n = RING/4;
		if (from < size && n > size - from) n = size - from;
		if (from < size)
			RT_ChipGet (s->at + sizeof(head_t) + from, carry, n);
		else
			memset (carry, 0x80, n);
		RT_ChipPut (ringBase + v->ring * RING + to, carry, n);
	}
}
static void Voice_Start (voice_t *v, sfx_t *s, float left, float right)
{
	int i, now = RT_ChipTime ();
	Level (left, right, &v->volume, &v->pan);
	v->ring = -1;
	if (s->samples > SIMPLE)
	{
		for (i=0 ; i<RINGS && ringUsed[i] ; i++) ;
		if (i == RINGS)
		{
			snd_dropped++;
			return;
		}
		v->ring = i;
		ringUsed[i] = 1;
		v->written = v->last = v->heard = 0;
	}
	v->sound = s;
	v->start = now;
	v->end = now + (int)(s->samples * 1000.0f / s->rate) + 40;
	s->used = now;
	if (v->ring >= 0)
	{
		Ring_Fill (v, RING);
		RT_ChipPlay (v - voices, ringBase + v->ring * RING, RING * 2, CHIP_RING, s->rate, v->volume, v->pan);
	}
	else
		RT_ChipPlay (v - voices, s->at + sizeof(head_t), s->samples, v->loop ? CHIP_LOOP : CHIP_ONCE, s->rate, v->volume, v->pan);
}
static void Voice_Volume (voice_t *v, float left, float right)
{
	int volume, pan;
	Level (left, right, &volume, &pan);
	if (volume == v->volume && pan == v->pan)
		return;
	v->volume = volume;
	v->pan = pan;
	RT_ChipSet (v - voices, volume, pan);
}

/* ---- the memory of the chip */
static void Forget (sfx_t *s)
{
	sfx_t **p;
	int i;
	for (i=0 ; i<VOICES ; i++)
		if (voices[i].sound == s)
			Voice_Stop (&voices[i]);
	for (p=&first ; *p ; p=&(*p)->after)
		if (*p == s)
		{
			*p = s->after;
			break;
		}
	s->size = s->ready = 0;
}
static qboolean Busy (const sfx_t *s)
{
	int i;
	if (job.state && job.sound == s)
		return true;
	for (i=0 ; i<VOICES ; i++)
		if (voices[i].sound == s)
			return true;
	return false;
}
/* A place for it. If there is none, those go that nobody has heard for the longest time; while a
 * level is loaded only sounds of other levels. */
static qboolean Room (sfx_t *s, int size, qboolean loading)
{
	sfx_t *before, *bestBefore = NULL, *n;
	int bestAge = 0x7fffffff, bestAt = -1;
	for (before=NULL ; ; before = before ? before->after : first)
	{
		int at = before ? before->at + before->size : base, age = 0;
		for (n = before ? before->after : first ; (n ? n->at : base + memory) - at < size ; n=n->after)
		{
			int a;
			if (!n || Busy (n) || (loading && n->level == level))
			{
				age = 0x7fffffff;
				break;
			}
			a = n->level == level ? n->used + 1 : 0;
			if (a > age)
				age = a;
		}
		if (age < bestAge)
		{
			bestAge = age;
			bestAt = at;
			bestBefore = before;
			if (!age && n == (before ? before->after : first))
				break;
		}
		if (before ? !before->after : !first)
			break;
	}
	if (bestAt < 0)
		return false;
	while ((n = bestBefore ? bestBefore->after : first) && n->at < bestAt + size)
		Forget (n);
	s->at = bestAt;
	s->size = size;
	s->after = n;
	*(bestBefore ? &bestBefore->after : &first) = s;
	return true;
}
static void Job_Done (void)
{
	if (job.state < 2)
		return;
	job.sound->ready = job.state == 2;
	if (job.state == 3)
	{
		RT_ChipLock ();
		Forget (job.sound);
		RT_ChipUnlock ();
		job.sound->missing = 1;
	}
	job.state = 0;
}
static void Job_Finish (void)
{
	while (job.state == 1)
		RT_ReadWait ();
	Job_Done ();
}
static qboolean Ready (sfx_t *s)
{
	if (s->ready || s->missing || job.state)
		return s->ready;
	RT_ChipLock ();
	if (Room (s, (s->bytes + 31) & ~31, false))
	{
		job.sound = s;
		job.state = 1;
		snd_loads++;
		RT_ReadSoon ();
	}
	RT_ChipUnlock ();
	return false;
}

/* ---- names */
struct sfx_s *S_FindName (char *name, qboolean create)
{
	int i, size;
	sfx_t *s;
	head_t *h;
	char path[MAX_QPATH + 8];
	for (i=0 ; i<count ; i++)
		if (!strcmp (sounds[i].name, name))
			return &sounds[i];
	if (!create || count == SOUNDS || strlen (name) >= MAX_QPATH)
		return NULL;
	s = &sounds[count++];
	memset (s, 0, sizeof(*s));
	strcpy (s->name, name);
	if (name[0] == '*' || name[0] == '-')
	{
		s->missing = 1;         /* the voice of a player: S_Sexed() */
		return s;
	}
	if (name[0] == '#')
		strcpy (path, name+1);
	else
		Com_sprintf (path, sizeof(path), "sound/%s", name);
	/* what a sound is like stands in the list sounds.bin, so that nothing is read only for that */
	s->sector = Q_FileAt (path, &size);
	s->bytes = size;
	s->missing = s->sector < 0 || size <= (int)sizeof(*h);
	return s;
}
static struct { unsigned hash; int samples; unsigned short rate, zero; } *list;
static int listed;
static void Head (sfx_t *s, const char *path)
{
	unsigned h = 2166136261u;
	int i;
	for ( ; *path ; path++)
		h = (h ^ (byte)tolower (*path)) * 16777619u;
	for (i=0 ; i<listed ; i++)
		if (list[i].hash == h)
		{
			s->samples = list[i].samples;
			s->rate = list[i].rate;
			return;
		}
	s->missing = 1;
}
struct sfx_s *S_RegisterSound (char *name)
{
	sfx_t *s;
	qboolean room;
	if (!started || !(s = S_FindName (name, true)))
		return NULL;
	if (s->level != level)
	{
		s->level = level;
		s->used = 0;
	}
	if (s->missing || s->size)
		return s;
	if (!s->rate)
		Head (s, name[0] == '#' ? name+1 : va("sound/%s", name));
	if (s->missing || (cls.state == ca_active && cl.refresh_prepped))
		return s;
	Job_Finish ();
	RT_ChipLock ();
	room = Room (s, (s->bytes + 31) & ~31, true);
	RT_ChipUnlock ();
	if (room)
	{
		s->ready = Read (s, part);
		if (!s->ready)
			s->missing = 1;
	}
	return s;
}
void S_BeginRegistration (void) { level++; }
void S_EndRegistration (void)
{
	int i, n = 0, all = 0;
	for (i=0 ; i<count ; i++)
		if (sounds[i].level == level && !sounds[i].missing)
		{
			all++;
			n += sounds[i].ready;
		}
	Com_Printf ("%d of %d sounds are in the sound memory\n", n, all);
}
static sfx_t *S_Sexed (entity_state_t *ent, char *name)
{
#ifdef KINGPIN
	return S_RegisterSound (va("actors/player/male/%s", name+1));
#endif
	char model[MAX_QPATH] = "", *p;
	int n = CS_PLAYERSKINS + ent->number - 1;
	sfx_t *s;
	if (n < CS_PLAYERSKINS + MAX_CLIENTS && cl.configstrings[n][0] && (p = strchr (cl.configstrings[n], '\\')))
	{
		Com_sprintf (model, sizeof(model), "%s", p+1);
		if ((p = strchr (model, '/')))
			*p = 0;
	}
	if (model[0])
	{
		s = S_RegisterSound (va("#players/%s/%s", model, name+1));
		if (s && !s->missing)
			return s;
	}
	s = S_RegisterSound (va("#players/male/%s", name+1));
	return s && !s->missing ? s : S_RegisterSound (va("player/male/%s", name+1));
}

/* ---- start a sound; those that have to be read, or that start later, wait */
#define WAITING 24
static struct { sfx_t *sound; vec3_t origin; qboolean fixed; int entity, channel, time, until; float loud, fall; } waiting[WAITING];
static void Start (sfx_t *s, const float *origin, int entity, int channel, float loud, float fall)
{
	voice_t *v = NULL;
	int i, now = RT_ChipTime ();
	float left, right;
	vec3_t at;
	if (origin)
		VectorCopy (origin, at);
	else if (!Own (entity))
		CL_GetEntitySoundOrigin (entity, at);
	if (Own (entity) && !origin)
		left = right = loud;
	else
		Place (at, loud, fall, &left, &right);
	RT_ChipLock ();
	for (i=0 ; i<VOICES ; i++)
	{
		if (voices[i].sound && !voices[i].loop && channel && voices[i].entity == entity && voices[i].channel == channel)
		{
			v = &voices[i];
			break;
		}
		if (!voices[i].sound && (!v || v->sound))
			v = &voices[i];
	}
	if (!v || (v->sound && !(i < VOICES)))
	{	/* the one that ends first, not one of the player */
		for (i=0, v=NULL ; i<VOICES ; i++)
			if (!voices[i].loop && !Own (voices[i].entity) && (!v || voices[i].end < v->end))
				v = &voices[i];
		snd_dropped++;
	}
	if (v)
	{
		Voice_Stop (v);
		v->loop = false;
		v->entity = entity;
		v->channel = channel;
		v->fixed = origin != NULL;
		if (origin)
			VectorCopy (origin, v->origin);
		v->loud = loud;
		v->fall = fall;
		Voice_Start (v, s, left, right);
	}
	RT_ChipUnlock ();
}
void S_StartSound (vec3_t origin, int entity, int channel, sfx_t *s, float volume, float attenuation, float timeofs)
{
	int i, best = 0;
	float fall;
	if (!started || !s)
		return;
#ifdef KINGPIN
	if (s->name[0] == '-')
	{	/* silence: ends what the channel plays */
		RT_ChipLock ();
		for (i=0 ; i<VOICES ; i++)
			if (voices[i].sound && !voices[i].loop && voices[i].entity == entity && voices[i].channel == (channel & 7))
				Voice_Stop (&voices[i]);
		RT_ChipUnlock ();
		for (i=0 ; i<WAITING ; i++)
			if (waiting[i].entity == entity && waiting[i].channel == (channel & 7))
				waiting[i].sound = NULL;
		return;
	}
#endif
	if (s->name[0] == '*')
		s = S_Sexed (&cl_entities[entity].current, s->name);
	if (!s || s->missing)
		return;
	/* the original counts its volume in 255 / 127 and turns a stereo pair down by half */
	fall = attenuation == ATTN_STATIC ? attenuation * 0.001f : attenuation * 0.0005f;
	channel &= 7;
	if (timeofs <= 0 && Ready (s))
	{
		Start (s, origin, entity, channel, volume, fall);
		return;
	}
	for (i=0 ; i<WAITING && waiting[i].sound ; i++)
		if (waiting[i].time < waiting[best].time)
			best = i;
	if (i == WAITING)
		i = best;
	waiting[i].sound = s;
	waiting[i].fixed = origin != NULL;
	if (origin)
		VectorCopy (origin, waiting[i].origin);
	waiting[i].entity = entity;
	waiting[i].channel = channel;
	waiting[i].loud = volume;
	waiting[i].fall = fall;
	waiting[i].time = RT_ChipTime () + (int)(timeofs > 0 ? timeofs * 1000 : 0);
	waiting[i].until = waiting[i].time + 1500;
}
void S_StartLocalSound (char *name)
{
	sfx_t *s = S_RegisterSound (name);
	if (s)
		S_StartSound (NULL, cl.playernum + 1, 0, s, 1, 1, 0);
}
void S_RawSamples (int samples, int rate, int width, int channels, byte *data) { }

/* ---- once per picture */
static void Loops (int now)
{
	int i, k;
	float left, right;
	if (cl_paused->value || cls.state != ca_active || !cl.sound_prepped)
		return;
	for (i=0 ; i<cl.frame.num_entities ; i++)
	{
		entity_state_t *e = &cl_parse_entities[(cl.frame.parse_entities + i) & (MAX_PARSE_ENTITIES-1)];
		sfx_t *s = e->sound ? cl.sound_precache[e->sound] : NULL;
		vec3_t at;
		if (!s || s->missing)
			continue;
		CL_GetEntitySoundOrigin (e->number, at);
		Place (at, 0.4f, 0.003f, &left, &right);
		if (left + right <= 0)
			continue;
		if (s->stamp != picture)
		{
			s->stamp = picture;
			s->left = s->right = 0;
		}
		/* many of the same kind are not louder than half: the chip adds all that plays and has no room above */
		s->left = fminf (s->left + left, 0.45f);
		s->right = fminf (s->right + right, 0.45f);
	}
	RT_ChipLock ();
	for (i=0 ; i<VOICES ; i++)
	{
		voice_t *v = &voices[i];
		if (!v->sound || !v->loop)
			continue;
		if (v->sound->stamp == picture)
		{
			Voice_Volume (v, v->sound->left, v->sound->right);
			v->sound->stamp = 0;
			v->sound->used = v->end = now;
		}
		else if (now - v->end > 400)
			Voice_Stop (v);
		else
			Voice_Volume (v, 0, 0);
	}
	RT_ChipUnlock ();
	for (k=0 ; k<cl.frame.num_entities ; k++)
	{
		entity_state_t *e = &cl_parse_entities[(cl.frame.parse_entities + k) & (MAX_PARSE_ENTITIES-1)];
		sfx_t *s = e->sound ? cl.sound_precache[e->sound] : NULL;
		if (!s || s->stamp != picture)
			continue;
		s->stamp = 0;
		for (i=0 ; i<VOICES && voices[i].sound ; i++) ;
		if (i == VOICES || !Ready (s))
			continue;
		RT_ChipLock ();
		voices[i].loop = true;
		voices[i].entity = -1;
		Voice_Start (&voices[i], s, s->left, s->right);
		voices[i].end = now;
		RT_ChipUnlock ();
	}
}
void S_Update (vec3_t origin, vec3_t forward, vec3_t right, vec3_t up)
{
	int i, now;
	float l, r;
	if (!started)
		return;
	now = RT_ChipTime ();
	VectorCopy (origin, ear);
	VectorCopy (right, earRight);
	nears = Split_Ears (ears);
	if (!++picture)
		picture = 1;
	Job_Done ();
	if (cls.disable_screen)
	{
		S_StopAllSounds ();
		return;
	}
	for (i=0 ; i<WAITING ; i++)
	{
		sfx_t *s = waiting[i].sound;
		if (!s || now < waiting[i].time)
			continue;
		if (s->missing || now > waiting[i].until)
			waiting[i].sound = NULL;
		else if (Ready (s))
		{
			waiting[i].sound = NULL;
			Start (s, waiting[i].fixed ? waiting[i].origin : NULL, waiting[i].entity, waiting[i].channel, waiting[i].loud, waiting[i].fall);
		}
	}
	RT_ChipLock ();
	for (i=0 ; i<VOICES ; i++)
	{
		voice_t *v = &voices[i];
		vec3_t at;
		if (!v->sound || v->loop)
			continue;
		if (Own (v->entity) && !v->fixed)
		{
			Voice_Volume (v, v->loud, v->loud);
			continue;
		}
		if (v->fixed)
			VectorCopy (v->origin, at);
		else
			CL_GetEntitySoundOrigin (v->entity, at);
		Place (at, v->loud, v->fall, &l, &r);
		Voice_Volume (v, l, r);
	}
	RT_ChipUnlock ();
	Loops (now);
}

/* ---- the thread: every 40 ms */
void RT_SoundFeed (void)
{
	int i;
	if (!started)
		return;
	RT_ChipLock ();
	for (i=0 ; i<VOICES ; i++)
	{
		voice_t *v = &voices[i];
		if (v->sound && !v->loop && RT_ChipTime () - v->end > 0)
			Voice_Stop (v);
		else if (v->sound && v->ring >= 0 && RT_ChipTime () - v->start > 30)
		{
			int at = RT_ChipPos (i) / 2, n = at - v->last, room;
			if (n < 0)
				n += RING;
			v->last = at;
			v->heard += n;
			room = v->heard + RING - v->written - 64;
			if (room >= RING/4)
				Ring_Fill (v, room & ~31);
		}
	}
	Music_Feed ();
	RT_ChipUnlock ();
}
void S_StopAllSounds (void)
{
	int i;
	if (!started)
		return;
	memset (waiting, 0, sizeof(waiting));
	RT_ChipLock ();
	for (i=0 ; i<VOICES ; i++)
		Voice_Stop (&voices[i]);
	RT_ChipUnlock ();
}
void S_Activate (qboolean active) { }
void S_Init (void)
{
	int size, i;
	s_volume = Cvar_Get ("s_volume", "0.55", CVAR_ARCHIVE);
	size = FS_LoadFile ("sounds.bin", (void **)&list);
	if (!list || !RT_ChipInit (&base, &memory))
	{
		Com_Printf ("no sound\n");
		return;
	}
	listed = size / sizeof(*list);
	ringBase = base;
	base += RINGS * RING;
	memory -= RINGS * RING;
	i = Music_Init (base);
	base += i;
	memory -= i;
	Com_Printf ("%d KB for sounds\n", memory / 1024);
	started = true;
}
void S_Shutdown (void)
{
	S_StopAllSounds ();
	Job_Finish ();
	started = false;
}
void Snd_Log (void)
{
	int i, n = 0;
	for (i=0 ; i<VOICES ; i++)
		n += voices[i].sound != NULL;
	printf ("[Q2] sound: %d voices, %d read while playing, %d dropped\n", n, snd_loads, snd_dropped);
	snd_loads = snd_dropped = 0;
}
