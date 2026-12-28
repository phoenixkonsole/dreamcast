/* The Saturn's CD drive. Part of the Saturn emulator, GPL v2 or later. */
#include <string.h>
#include "cdbase.h"
#include "disc.h"
int disc_patient;

DiscIndex disc;
static int music;

static int start(const char *path) { return disc_open(&disc) || memcmp(disc.id, "SAT1", 4) || !disc.tracks || disc.tracks > 99 ? -1 : 0; }
static void end(void) { disc_music_stop(); }
static int status(void) { return disc_tray(); }

static s32 toc(u32 *t) {
	memset(t, 0xFF, 102 * 4);
	for (int i = 0; i < disc.tracks; i++) t[disc.track[i].number - 1] = disc.track[i].control << 24 | disc.track[i].fad;
	const DiscTrack *a = disc.track, *b = a + disc.tracks - 1;
	t[99] = a->control << 24 | a->number << 16;
	t[100] = b->control << 24 | b->number << 16;
	t[101] = b->control << 24 | disc.leadout;
	return 102 * 4;
}
static void msf(u32 fad, u8 *m, u8 *s, u8 *f) { *m = fad / 4500; *s = fad / 75 % 60; *f = fad % 75; }
static s32 toc10(CDInterfaceToc10 *t) {
	const DiscTrack *b = disc.track + disc.tracks - 1;
	memset(t, 0xFF, sizeof *t * 102);
	for (int i = 0; i < 3 + disc.tracks; i++) {
		t[i] = (CDInterfaceToc10){ i < 3 ? b->control : disc.track[i - 3].control, 0, i < 3 ? 0xA0 + i : disc.track[i - 3].number, 0, 2 };
		if (i == 0) t[i].pmin = disc.track[0].number;
		else if (i == 1) t[i].pmin = b->number;
		else msf(i == 2 ? disc.leadout : disc.track[i - 3].fad, &t[i].pmin, &t[i].psec, &t[i].pframe);
	}
	return 3 + disc.tracks;
}
static const DiscTrack *track_of(u32 fad) {
	for (int i = 0; i < disc.tracks; i++) if (fad >= disc.track[i].fad && fad < disc.track[i].fad + disc.track[i].sectors) return disc.track + i;
	return NULL;
}
static u8 bcd(u8 n) { return n / 10 << 4 | n % 10; }

/* A whole sector of 2352 bytes with its header. 0: not here yet, the drive asks again. */
static int read_sector(u32 fad, void *to) {
	u8 *p = to, m, s, f;
	const DiscTrack *t = track_of(fad);
	if (t && !(t->control & 0x40)) {            /* the chip plays it, a program that looks at it sees silence */
		disc_music(t, fad, t->fad + t->sectors); music = 1;
		memset(p, 0, 2352);
		return 1;
	}
	if (music) { disc_music_stop(); music = 0; }
	if (!t)                                     /* the gap before a track of music is silence, not data */
		for (int i = 0; i < disc.tracks; i++) if (disc.track[i].fad > fad) {
			if (disc.track[i].control & 0x40) break;
			memset(p, 0, 2352);
			return 1;
		}
	int mode = t ? t->mode : 1;
	if (t && disc.size == 2352) return disc_data(t->first + fad - t->fad, p);     /* a real CD */
	u8 *data = p + (disc.size == 2048 && mode == 2 ? 24 : 16);
	if (t) { if (!disc_data(t->first + fad - t->fad, data)) return 0; }
	else memset(p + 16, 0, 2336);
	if (disc.size == 2048) {
		if (mode == 2) { memset(p + 16, 0, 8); p[18] = p[22] = 8; memset(p + 2072, 0, 280); }
		else memset(p + 2064, 0, 288);
	}
	p[0] = p[11] = 0; memset(p + 1, 0xFF, 10);
	msf(fad, &m, &s, &f); p[12] = bcd(m); p[13] = bcd(s); p[14] = bcd(f); p[15] = mode;
	return 1;
}
static void ahead(u32 fad) {
	const DiscTrack *t = track_of(fad);
	if (t && t->control & 0x40) disc_ahead(t->first + fad - t->fad);
}
CDInterface SaturnDisc = { 1, "disc", start, end, status, toc, toc10, read_sector, ahead };
