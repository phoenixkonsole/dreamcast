/* The drive of the Dreamcast: discs of the creator with any number of games, and real CDs of the PC Engine that are
 * put in after the start. A thread does all that the drive has to do and reads ahead, the machine never waits for it.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <dc/cdrom.h>
#include <string.h>
#include <stdlib.h>
#include "dc.h"

#define SLOTS 128
#define CHUNK 8
#define AHEAD 88
__typeof__(drive_stats) drive_stats; Game games[GAMES]; int game_count;
static u8 *cache; static volatile int tag[SLOTS];
static volatile int state = DRIVE_WAIT, look, want = -1, tray = 1, fresh;
static volatile u32 music_from, music_to; static volatile int music_new, music_on, music_heard, music_again; static volatile u64 music_since;
static u32 lba_from, lba_to;
static u32 base, limit;                       /* place of sector 0 of the data; end of what can be read */
static cd_toc_t toc; static DiscIndex real;
static semaphore_t wake, came;

static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u8 sector[2352] __attribute__((aligned(32)));
static int one(u32 fad) { return cdrom_read_sectors_ex(sector, fad, 1, false); }
static u8 *whole(u32 fad, u32 size) {          /* a file, with a zero behind it */
	u8 *b = memalign(32, ((size + 2047) & ~2047) + 32); if (!b) return NULL;
	for (u32 k = 0; k < (size + 2047) >> 11; k += 32) {
		u32 n = ((size + 2047) >> 11) - k; if (n > 32) n = 32; int r = -1;
		for (int tries = 0; r && tries < 4; tries++) r = cdrom_read_sectors_ex(b + k * 2048, fad + k, n, false);
		if (r) { free(b); return NULL; }
	}
	b[size] = 0; return b;
}

/* GAMES.LST and the files it names, on a disc of the creator */
static int ours(int gd) {
	int first = 0;
	for (int i = 0; i < 99; i++) if (toc.entry[i] != 0xFFFFFFFF && TOC_CTRL(toc.entry[i]) == 4) { first = TOC_LBA(toc.entry[i]); if (gd) break; }
	if (!first || one(first + 16) || memcmp(sector + 1, "CD001", 5)) return -1;
	const u32 at = le32(sector + 156 + 2), size = le32(sector + 156 + 10); u8 *dir = size < 1 << 18 ? whole(at + 150, size) : NULL, *list = NULL;
	if (!dir) return -1;
	for (int pass = 0; pass < 2; pass++) {
		for (u32 s = 0; s < size; s += 2048) for (u8 *p = dir + s; p < dir + s + 2048 && *p; p += *p) {
			const char *name = (char *)p + 33; const int n = p[32];
			if (!pass) { if (n >= 9 && !memcmp(name, "GAMES.LST", 9)) list = whole(le32(p + 2) + 150, le32(p + 10)); continue; }
			for (int g = 0; g < game_count; g++) {
				const int k = strlen(games[g].file); if (n < k + 4 || memcmp(name, games[g].file, k) || name[k] != '.') continue;
				if (!memcmp(name + k, ".TOC", 4)) games[g].toc = le32(p + 2) + 150; else if (!memcmp(name + k, ".DAT", 4) || !memcmp(name + k, ".PCE", 4)) games[g].dat = le32(p + 2) + 150, games[g].size = le32(p + 10);
			}
		}
		if (!pass) {
			if (!list) break;
			for (char *l = (char *)list; *l && game_count < GAMES; ) {
				char *e = strchr(l, '\n'); if (e) *e = 0;
				Game *g = games + game_count; memset(g, 0, sizeof *g); g->kind = *l;
				char *a = strchr(l, '|'), *b = a ? strchr(a + 1, '|') : NULL;
				if (b) { *b = 0; char *dot = strchr(a + 1, '.'); if (dot) *dot = 0; strncpy(g->file, a + 1, 8); strncpy(g->title, b + 1, sizeof g->title - 1); game_count++; }
				if (!e) break;
				l = e + 1;
			}
		}
	}
	free(dir); free(list);
	return game_count ? 0 : -1;
}
/* a real CD of the PC Engine: music, then the program in the first data track */
static int original(void) {
	memset(&real, 0, sizeof real); memcpy(real.id, "PCE1", 4); int data = -1;
	real.leadout = TOC_LBA(toc.leadout_sector) - 150;
	for (int i = 0; i < 99 && toc.entry[i] != 0xFFFFFFFF; i++) {
		DiscTrack *t = real.track + real.tracks++; const u32 end = i < 98 && toc.entry[i + 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[i + 1]) - 150 : real.leadout;
		t->number = t->native = i + 1; t->control = TOC_CTRL(toc.entry[i]) & 4; t->lba = TOC_LBA(toc.entry[i]) - 150; t->first = t->lba + 150; t->sectors = end - t->lba;
		if (t->control && data < 0) data = i;
	}
	if (data < 0) return -1;
	cdrom_change_datatype(CDROM_READ_DEFAULT, -1, 2048);
	if (one(real.track[data].first + 1) || memcmp(sector + 0x20, "PC Engine CD-ROM SYSTEM", 23)) return -1;
	memcpy(real.title, sector + 0x6A, 16); for (int i = 15; i >= 0 && (u8)real.title[i] <= 32; i--) real.title[i] = 0;
	for (char *c = real.title; *c; c++) if ((u8)*c < 32 || (u8)*c > 126) *c = ' ';
	Game *g = games; memset(g, 0, sizeof *g); g->kind = 'R'; strcpy(g->file, "CD"); strcpy(g->title, real.title[0] ? real.title : "PC Engine CD"); game_count = 1;
	return 0;
}
static void examine(void) {
	int s = 0, type = 0;
	want = -1; music_on = 0; for (int i = 0; i < SLOTS; i++) tag[i] = -1;
	const int r = cdrom_reinit();
	if (cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; return; }
	memset(&toc, 0xFF, sizeof toc); const int gd = type == CD_GDROM; game_count = 0;
	if (r || cdrom_read_toc(&toc, gd)) { state = DRIVE_WRONG; tray = 1; printf("PCE disc: cannot be read, %d type %x\n", r, type); return; }
	if (ours(gd) && (gd || original())) { state = DRIVE_WRONG; tray = 1; printf("PCE disc: none for this program, type %x\n", type); return; }
	tray = 0; fresh = 1; state = DRIVE_READY; printf("PCE disc: %d games, the first is %s\n", game_count, games[0].title);
}

static void read_some(void) {
	const int w = want; if (w < 0) return;
	const int s = w & ~(CHUNK - 1); int at = -1;
	for (int k = s; k < w + AHEAD && k < (int)limit; k++) if (tag[k % SLOTS] != k) { at = k & ~(CHUNK - 1); break; }
	if (at < 0) return;
	int n = CHUNK, r = 0; if (at + n > (int)limit) n = limit - at;
	u8 *to = cache + (at % SLOTS) * 2048;
	for (int i = 0; i < CHUNK; i++) tag[at % SLOTS + i] = -1;
	for (int tries = 0; tries < 3; tries++) {
		r = cdrom_read_sectors_ex(to, at, n, true);
		if (!r) break;
		if (r == ERR_NO_DISC || r == ERR_DISC_CHG) { tray = 1; state = DRIVE_OPEN; return; }
		if (want != w) return;
	}
	if (r) { drive_stats.errors++; for (int i = 0; i < n; i++) if (one(at + i)) memset(to + i * 2048, 0, 2048); else memcpy(to + i * 2048, sector, 2048); }
	for (int i = 0; i < n; i++) tag[at % SLOTS + i] = at + i;
	drive_stats.reads++;
	sem_signal(&came);
}
static int wanted(void) { const int w = want; if (w < 0) return 0; for (int k = w; k < w + AHEAD / 2 && k < (int)limit; k++) if (tag[k % SLOTS] != k) return 1; return 0; }
static void *drive(void *a) {
	int idle = 0; (void)a;
	for (;;) {
		int s = 0, t = 0;
		if (look) { look = 0; examine(); continue; }
		if (state == DRIVE_READY && music_new) {
			music_new = 0;
			if (music_on) { cdrom_cdda_play(music_from, music_to, music_again ? 15 : 0, CDDA_SECTORS); music_heard = 0; } else cdrom_cdda_pause();
			continue;
		}
		if (state == DRIVE_READY && !music_on && wanted()) { while (want >= 0 && !look && !music_new && state == DRIVE_READY) { const unsigned n = drive_stats.reads; read_some(); if (n == drive_stats.reads) break; } idle = 0; continue; }
		if (state == DRIVE_READY && music_on && !music_heard) {       /* the head is on its way */
			if (cdrom_get_status(&s, &t) >= 0 && s == CD_STATUS_PLAYING) { music_since = timer_ms_gettime64(); music_heard = 1; }
			else thd_sleep(10);
			if (!music_heard) continue;
		}
		sem_wait_timed(&wake, 20);
		if (++idle >= 25) {                          /* twice a second: is the lid open? */
			idle = 0; if (cdrom_get_status(&s, &t) < 0) continue;
			if (s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; }
			else if (tray && state == DRIVE_OPEN && s != CD_STATUS_BUSY) { state = DRIVE_WAIT; look = 1; }
		}
	}
	return NULL;
}
int drive_init(void) {
	if (!(cache = memalign(32, SLOTS * 2048))) return -1;
	sem_init(&wake, 0); sem_init(&came, 0); look = 1;
	const kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive", false };
	return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int drive_state(void) { return state; }
void drive_look(void) { state = DRIVE_WAIT; look = 1; sem_signal(&wake); }
int drive_changed(void) { if (tray || !fresh) return 0; fresh = 0; return 1; }
void drive_out(void) { disc_stop(); want = -1; disc.tracks = 0; }
int drive_disc(int n) {
	drive_out();
	if (n < 0 || n >= game_count || state != DRIVE_READY) return -1;
	const Game *g = games + n;
	if (g->kind == 'R') { disc = real; base = 0; limit = real.leadout + 150; return 0; }
	u8 *p = g->kind == 'C' && g->toc && g->dat ? whole(g->toc, sizeof disc) : NULL;
	if (!p || memcmp(p, "PCE1", 4) || p[4] > 99) { free(p); return -1; }
	for (int i = 0; i < SLOTS; i++) tag[i] = -1;
	base = g->dat; limit = base + ((g->size + 2047) >> 11); memcpy(&disc, p, sizeof disc); free(p);
	return 0;
}
u8 *drive_card(int n, u32 *size) { if (n < 0 || n >= game_count || !games[n].dat) return NULL; *size = games[n].size; return whole(games[n].dat, *size); }

/* ---- what the CD unit asks for */
static void ask(u32 s) { if (want != (int)s) { want = s; if (sem_count(&wake) < 1) sem_signal(&wake); } }
int disc_sector(u32 lba, u8 *to) {
	const s32 n = disc_place(lba); if (n < 0) return -1;
	const u32 s = base + n; if (s >= limit) return -1;
	ask(s);
	if (tag[s % SLOTS] != (int)s) { drive_stats.waits++; return tray ? -1 : 0; }
	memcpy(to, cache + (s % SLOTS) * 2048, 2048);
	return 1;
}
void disc_ahead(u32 lba) { const s32 n = disc_place(lba); if (n >= 0 && !music_on) ask(base + n); }
static int track_of(u32 lba) { int k = -1; for (int i = 0; i < disc.tracks; i++) if (disc.track[i].lba <= lba) k = i; return k; }
static u32 start_of(int k) { const int n = k < 0 ? 0 : disc.track[k].native; return n && toc.entry[n - 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[n - 1]) : 0; }
void disc_play(u32 from, u32 to, int again) {
	int k = track_of(from), e = track_of(to ? to - 1 : 0); lba_from = from; lba_to = to; music_again = again; want = -1; music_heard = 0; music_since = timer_ms_gettime64();
	if (k >= 0 && disc.track[k].control & 4 && k + 1 < disc.tracks) from = disc.track[++k].lba;
	while (e > k && (disc.track[e].control & 4 || !start_of(e))) to = disc.track[e--].lba;      /* music ends where data begins */
	const u32 a = start_of(k), b = start_of(e);
	if (!a || !b || tray || to <= from) { music_on = 0; music_new = 1; lba_to = lba_from; sem_signal(&wake); return; }
	music_from = a + from - disc.track[k].lba; music_to = b + to - disc.track[e].lba - 1; music_on = 1; music_new = 1; sem_signal(&wake);
}
void disc_stop(void) { if (music_on) { music_on = 0; music_new = 1; sem_signal(&wake); } }
u32 disc_position(void) {
	if (!music_on || !music_heard) return lba_from;
	u32 l = (u32)(timer_ms_gettime64() - music_since) * 75 / 1000, n = lba_to > lba_from ? lba_to - lba_from : 1;
	return music_again ? lba_from + l % n : l >= n ? lba_to : lba_from + l;
}
int disc_playing(void) { return music_on && (music_again || disc_position() < lba_to); }
void disc_volume(int v) { static int was = 15; v = (v * 15 + 128) >> 8; if (v != was) sound_music(was = v); }
