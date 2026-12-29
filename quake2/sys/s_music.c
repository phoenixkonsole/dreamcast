/* Music: ADPCM from the disc (tools/q2data/music.py), two channels of the sound chip, one for each side.
 * The thread of the sounds reads it in pieces of 32 KB and the other one brings it to the chip, so the
 * game never waits. While a level loads there is silence: the drive has other work. GPL-3.0-or-later. */
#include "../../engine/quake2/client/client.h"
#include "q_local.h"
#include "s_chip.h"

#define BLOCK 4096              /* bytes of one side */
#define RING 4                  /* blocks in the memory of the chip, for each side */
#define PAIRS 8                 /* in the main memory: both sides */
#define READ 4
#define LEFT 40                 /* channels: the sounds have 0 to 39 */
static byte buffer[PAIRS][2][BLOCK] __attribute__((aligned(32)));
static int chip, sector, blocks, rate, next, volume;
static volatile int in, out, playing, song;
static int written, last, heard, failed;
static char name[32];
static qboolean on;
static cvar_t *s_music;

int Music_Init (int base)       /* how much of the chip's memory it takes */
{
	chip = base;
	on = true;
	return RING * BLOCK * 2;
}
static int Loud (void) { return 255 * (s_music->value < 0 ? 0 : s_music->value > 1 ? 1 : s_music->value) * 0.8f; }
void CDAudio_Stop (void)
{
	if (!on || !blocks)
		return;
	RT_ChipLock ();
	song++;
	blocks = 0;
	name[0] = 0;
	if (playing)
	{
		RT_ChipStop (LEFT);
		RT_ChipStop (LEFT + 1);
	}
	playing = 0;
	RT_ChipUnlock ();
}
static qboolean Start (const char *n)
{
	static byte head[2048] __attribute__((aligned(32)));
	int size, at;
	if (!strcmp (n, name))
		return true;
	at = Q_FileAt (n, &size);
	if (at < 0)
		return false;
	CDAudio_Stop ();
	if (!Q_DiscRead (at, head, 2048) || memcmp (head, "Q2MU", 4) || ((int *)head)[2] < RING || size < 2048 + ((int *)head)[2] * 2 * BLOCK)
		return true;            /* damaged: silence */
	RT_ChipLock ();
	song++;
	strcpy (name, n);
	sector = at + 1;
	rate = ((int *)head)[1];
	blocks = ((int *)head)[2];
	in = out = next = failed = 0;
	RT_ChipUnlock ();
	return true;
}
/* the number is that of the CD; what is not there is taken from the three pieces of the converter */
void CDAudio_Play (int track, qboolean looping)
{
	int n;
	if (!on || s_music->value <= 0)
		return;
#ifdef KINGPIN
	{
		const char *map = strrchr (cl.configstrings[CS_MODELS+1], '/');
		map = map ? map + 1 : "";
		n = !strncmp (map, "sewer", 5) || !strncmp (map, "sr3", 3) ? 2 : !strncmp (map, "bar", 3) || !strncmp (map, "pawn", 4) ? 3 : 1;
		if (track <= 0)
			track = n + 1;
	}
#else
	{
		const char *map = strrchr (cl.configstrings[CS_MODELS+1], '/');
		if (track <= 0)
			track = map && map[1] ? 2 + map[strcspn (map, ".") - 1] % 3 : 2;
		n = 1 + (track + 1) % 3;
	}
#endif
	if (!Start (va("music/track%02d.mus", track)))
		Start (va("music/piece%d.mus", n));
}
/* from the thread that reads the sounds */
void Music_Read (void)
{
	int s, n, a, b, k;
	if (!on)
		return;
	for ( ; ; )
	{
		s = song;
		if (!blocks || failed || in - out > PAIRS - READ)
			return;
		/* a loop ends anywhere, but the buffer is always filled from a border of READ pairs */
		n = in % PAIRS;
		k = READ - in % READ;
		a = next;
		b = blocks - a < k ? blocks - a : k;
		if (!Q_DiscRead (sector + a * (2 * BLOCK / 2048), buffer[n], b * 2 * BLOCK))
			b = 0;
		RT_ChipLock ();
		if (s == song)
		{
			failed = !b;
			next = (a + b) % blocks;
			in += b;
		}
		RT_ChipUnlock ();
	}
}
static void Give (void)         /* the next pair to the chip */
{
	int at = chip + written % RING * BLOCK;
	RT_ChipPut (at, buffer[out % PAIRS][0], BLOCK);
	RT_ChipPut (at + RING * BLOCK, buffer[out % PAIRS][1], BLOCK);
	written++;
	out++;
}
/* every 40 ms, under the lock */
void Music_Feed (void)
{
	int at, i;
	if (!on || !blocks)
		return;
	if (!playing)
	{
		if (in - out >= RING)
		{
			written = last = heard = 0;
			for (i=0 ; i<RING ; i++)
				Give ();
			volume = Loud ();
			RT_ChipPlay (LEFT, chip, RING * BLOCK * 2, CHIP_RING, rate, volume, 0);
			RT_ChipPlay (LEFT + 1, chip + RING * BLOCK, RING * BLOCK * 2, CHIP_RING, rate, volume, 255);
			playing = RT_ChipTime () | 1;
		}
	}
	else if (RT_ChipTime () - playing > 60)
	{
		at = RT_ChipPos (LEFT) / 2;
		heard += at >= last ? at - last : at - last + RING * BLOCK;
		last = at;
		while (written * BLOCK - heard < (RING - 1) * BLOCK - 128 && in > out)
			Give ();
		if (written * BLOCK - heard < 1200)
		{	/* nothing came from the disc: better silence than the same again */
			RT_ChipStop (LEFT);
			RT_ChipStop (LEFT + 1);
			playing = 0;
		}
		else if (Loud () != volume)
		{
			volume = Loud ();
			RT_ChipSet (LEFT, volume, 0);
			RT_ChipSet (LEFT + 1, volume, 255);
		}
	}
	if (in - out <= PAIRS - READ && !failed)
		RT_ReadSoon ();
}
int CDAudio_Init (void)
{
	s_music = Cvar_Get ("s_music", "0.5", CVAR_ARCHIVE);
	return 0;
}
void CDAudio_Shutdown (void) { CDAudio_Stop (); }
void CDAudio_Update (void)
{
	if (!on)
		return;
	if (s_music->value <= 0)
		CDAudio_Stop ();
	else if (!blocks && cls.state == ca_active && cl.refresh_prepped && !cls.disable_screen)
		CDAudio_Play (atoi (cl.configstrings[CS_CDTRACK]), true);       /* switched on in the menu */
#ifdef KINGPIN
	else if (!blocks && cls.state == ca_disconnected && cls.key_dest == key_menu)
		Start ("music/piece1.mus");                                     /* the title */
#endif
}
void CDAudio_Activate (qboolean active) { }
