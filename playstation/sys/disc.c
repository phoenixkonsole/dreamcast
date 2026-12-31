/* The disc drive of the PlayStation, in place of the CD-ROM parts of PCSX: discs that the creator has made, or an
 * original PlayStation CD. A thread does all that the drive has to do and reads ahead. Music plays from the disc itself.
 * Taken from the Saturn emulator (saturn/sys/dcdisc.c). Part of the PlayStation emulator, GPL v2 or later. */
#include <kos.h>
#include <dc/cdrom.h>
#include <dc/spu.h>
#include <string.h>
#include <libpcsxcore/psxcommon.h>
#include <libpcsxcore/plugins.h>
#include <libpcsxcore/cdrom-async.h>
#include "disc.h"

#define SLOTS 512
#define CHUNK 16
#define AHEAD 160
__typeof__(drive_stats) drive_stats;
DiscHead *disc_list, disc; int disc_count, disc_now = -1;
static DiscTrack track[99];
static uint8_t *cache; static volatile int tag[SLOTS];
static volatile int state = DRIVE_WAIT, look, want = -1, tray = 1;
static volatile int music_from, music_to, music_new, music_on;
static int raw;                               /* bytes of a sector as the drive gives it */
static uint32_t base, limit;                  /* where the disc starts and ends in the drive */
static uint32_t toc_at, dat_at;               /* the two files */
static cd_toc_t toc;
static semaphore_t wake, came; static mutex_t drive_lock = MUTEX_INITIALIZER;
static int lid;                               /* pictures until the lid of the PlayStation closes */
static uint8_t sector[2352 * 2] __attribute__((aligned(32)));

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static int one(uint32_t fad) { return cdrom_read_sectors_ex(sector, fad, 1, false); }

#ifdef STATS
char disc_keys[2000];                        /* tests/mk.py: buttons that press themselves */
#endif
/* the files PS1.TOC and PS1.DAT on a disc of the creator */
static int ours(int gd) {
	int first = 0;
	for (int i = 0; i < 99; i++) if (toc.entry[i] != 0xFFFFFFFF && TOC_CTRL(toc.entry[i]) == 4) { first = TOC_LBA(toc.entry[i]); if (gd) break; }
	if (!first || one(first + 16) || memcmp(sector + 1, "CD001", 5)) return -1;
	uint32_t dir = le32(sector + 156 + 2), size = le32(sector + 156 + 10), at[2] = { 0, 0 };
	for (uint32_t s = 0; s < (size + 2047) / 2048; s++) {
		if (one(dir + 150 + s)) return -1;
		for (uint8_t *p = sector; p < sector + 2048 && *p; p += *p)
			for (int k = 0; k < 2; k++) if (p[32] >= 7 && !memcmp(p + 33, k ? "PS1.DAT" : "PS1.TOC", 7)) at[k] = le32(p + 2) + 150;
	}
	if (!at[0] || !at[1] || one(at[0]) || memcmp(sector, "PSD1", 4)) return -1;
#ifdef STATS
	memcpy(disc_keys, sector + sizeof(DiscFile), sizeof disc_keys - 1);
#endif
	int n = ((DiscFile *)sector)->discs; if (n < 1 || n > DISCS) return -1;
	DiscHead *l = calloc(n, sizeof *l); if (!l) return -1;
	for (int i = 0; i < n; i++) { if (one(at[0] + 1 + i)) { free(l); return -1; } l[i] = *(DiscHead *)sector; }
	free(disc_list); disc_list = l; disc_count = n; toc_at = at[0]; dat_at = at[1];
	return 0;
}
/* an original CD; every sector is wanted as it is, with its header */
static int original(void) {
	static const uint8_t sync[12] = { 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0 };
	int first = TOC_LBA(toc.entry[0]);
	if (TOC_CTRL(toc.entry[0]) != 4) return -1;
	if (cdrom_change_datatype(CDROM_READ_WHOLE_SECTOR, 0, 2352) || one(first + 16) || memcmp(sector, sync, 12) || memcmp(sector + 24 + 8, "PLAYSTATION", 11)) return -1;
	DiscHead *l = calloc(1, sizeof *l); if (!l) return -1;
	memcpy(l->title, sector + 24 + 40, 31); for (int i = 30; i >= 0 && l->title[i] == ' '; i--) l->title[i] = 0;
	l->size = 2352; l->leadout = TOC_LBA(toc.leadout_sector) - 150; l->sectors = l->leadout;
	free(disc_list); disc_list = l; disc_count = 1; toc_at = 0; dat_at = 150;
	return 0;
}
static int load(int n) {                       /* the drive is ours while this runs */
	if (n < 0 || n >= disc_count) return -1;
	want = -1; music_on = 0;
	memset(track, 0, sizeof track);
	if (toc_at) {
		raw = 2048;
		if (one(toc_at + 1 + n)) return -1;
		disc = *(DiscHead *)sector; memcpy(track, sector + sizeof disc, disc.tracks * sizeof *track);
	} else {
		disc = disc_list[0]; raw = 2352; disc.tracks = 0;
		for (int i = 0; i < 99 && toc.entry[i] != 0xFFFFFFFF; i++) {
			DiscTrack *t = track + disc.tracks++; uint32_t end = i < 98 && toc.entry[i + 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[i + 1]) - 150 : disc.leadout;
			t->number = t->native = i + 1; t->mode = TOC_CTRL(toc.entry[i]) == 4 ? 2 : 0; t->lba = t->first = TOC_LBA(toc.entry[i]) - 150; t->sectors = end - t->lba;
		}
	}
	base = dat_at + disc.at; limit = base + (disc.sectors * disc.size + raw - 1) / raw;
	for (int i = 0; i < SLOTS; i++) tag[i] = -1;
	disc_now = n;
	printf("PS disc %d: %s, %d tracks, sectors of %d, %s\n", n + 1, disc.title, disc.tracks, disc.size, disc.pal ? "PAL" : "NTSC");
	return 0;
}
static void examine(void) {
	int s = 0, type = 0, r = cdrom_reinit();
	want = -1; music_on = 0;
	if (cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; return; }
	memset(&toc, 0xFF, sizeof toc);
	int gd = type == CD_GDROM;
	if (r || cdrom_read_toc(&toc, gd) || (ours(gd) && (gd || original()))) { state = DRIVE_WRONG; tray = 1; printf("PS disc: none of the PlayStation, %d type %x\n", r, type); return; }
	/* one disc is put in at once; of several, the player chooses */
	if (disc_count == 1 || disc_now >= 0) load(disc_count == 1 || disc_now >= disc_count ? 0 : disc_now);
	tray = 0; state = DRIVE_READY;
}
int disc_select(int n) {
	if (state != DRIVE_READY) return -1;
	mutex_lock(&drive_lock); if (music_on) cdrom_cdda_pause(); int r = load(n); mutex_unlock(&drive_lock);
	return r;
}

static void read_some(void) {
	int w = want; if (w < 0) return;
	int s = w & ~(CHUNK - 1), at = -1;
	for (int k = s; k < w + AHEAD && k < (int)limit; k++) if (tag[k % SLOTS] != k) { at = k & ~(CHUNK - 1); break; }
	if (at < 0) return;
	int n = CHUNK; if (at + n > (int)limit) n = limit - at;
	uint8_t *to = cache + (at % SLOTS) * raw;
	for (int i = 0; i < CHUNK; i++) tag[at % SLOTS + i] = -1;
	int r = 0;
	for (int tries = 0; tries < 3; tries++) {
		r = cdrom_read_sectors_ex(to, at, n, !(n * raw & 31) && !((uint32_t)to & 31));      /* the DMA moves 32 bytes at a time */
		if (!r) break;
		if (r == ERR_NO_DISC || r == ERR_DISC_CHG) { tray = 1; state = DRIVE_OPEN; sem_signal(&came); return; }
		if (want != w) return;
	}
	if (r) {                                      /* one by one, what cannot be read is empty */
		drive_stats.errors++;
		for (int i = 0; i < n; i++) if (cdrom_read_sectors_ex(sector, at + i, 1, false)) memset(to + i * raw, 0, raw); else memcpy(to + i * raw, sector, raw);
	}
	for (int i = 0; i < n; i++) tag[at % SLOTS + i] = at + i;
	drive_stats.reads++;
	sem_signal(&came);
}
static int wanted(void) { int w = want; if (w < 0) return 0; for (int k = w; k < w + AHEAD / 2 && k < (int)limit; k++) if (tag[k % SLOTS] != k) return 1; return 0; }
static void *drive(void *a) {
	int idle = 0;
	for (;;) {
		if (look) { mutex_lock(&drive_lock); look = 0; examine(); mutex_unlock(&drive_lock); continue; }
		if (state == DRIVE_READY && music_new) {
			mutex_lock(&drive_lock); music_new = 0;
			if (music_on) cdrom_cdda_play(music_from, music_to, 0, CDDA_SECTORS); else cdrom_cdda_pause();
			mutex_unlock(&drive_lock);
			continue;
		}
		if (state == DRIVE_READY && !music_on && wanted()) {
			for (;;) {
				mutex_lock(&drive_lock); unsigned n = drive_stats.reads; if (want >= 0 && !look && !music_new && state == DRIVE_READY) read_some(); n = drive_stats.reads - n; mutex_unlock(&drive_lock);
				if (!n) break;
			}
			idle = 0; continue;
		}
		sem_wait_timed(&wake, 20);
		if (++idle >= 25) {                          /* twice a second: is the lid open? */
			int s = 0, t; idle = 0;
			if (cdrom_get_status(&s, &t) < 0) continue;
			if (s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; }
			else if (tray && state == DRIVE_OPEN && s != CD_STATUS_BUSY) { state = DRIVE_WAIT; look = 1; }
			else if (state == DRIVE_EMPTY && s != CD_STATUS_BUSY) look = 1;
		}
	}
	return NULL;
}
int drive_init(void) {
	if (!(cache = memalign(32, SLOTS * 2352))) return -1;
	sem_init(&wake, 0); sem_init(&came, 0); look = 1;
	kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive" };
	return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int drive_state(void) { return state; }
void drive_look(void) { state = DRIVE_WAIT; look = 1; sem_signal(&wake); }

/* some bytes of the disc, which can lie in two sectors */
static uint8_t *here(uint32_t s) { return tag[s % SLOTS] == (int)s ? cache + (s % SLOTS) * raw : NULL; }
static void ask(uint32_t s) { if (want != (int)s) { want = s; if (sem_count(&wake) < 1) sem_signal(&wake); } }
static int fetch(uint32_t s, uint32_t offset, uint8_t *to, uint32_t n) {
	s += base + offset / raw; offset %= raw;
	ask(s);
	while (n) {
		uint8_t *p;
		for (int t = 0; !(p = here(s)); t++) {
			if (!t) drive_stats.waits++;
			if (t > 600 || tray) return 0;
			sem_wait_timed(&came, 10);
		}
		uint32_t k = raw - offset < n ? raw - offset : n;
		memcpy(to, p + offset, k); to += k; n -= k; offset = 0; s++;
	}
	return 1;
}
static const DiscTrack *track_at(uint32_t lba) { for (int i = 0; i < disc.tracks; i++) if (lba >= track[i].lba && lba < track[i].lba + track[i].sectors) return track + i; return NULL; }

/* ---- music */
static uint32_t music_at; static const DiscTrack *music_track; static int music_quiet;
static void music_stop(void) { if (music_on) { music_on = 0; music_new = 1; sem_signal(&wake); } }
static void music(const DiscTrack *t, uint32_t lba) {
	music_quiet = 0;
	if (music_on && music_track == t && lba >= music_at && lba <= music_at + 2) { music_at = lba; return; }
	uint32_t start = t->native && toc.entry[t->native - 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[t->native - 1]) : 0;
	music_at = lba; music_track = t; want = -1;
	if (!start) return;
	music_from = start + lba - t->lba; music_to = start + t->sectors - 1; music_on = 1; music_new = 1;
#ifdef STATS
	printf("PS music: track %d from %u\n", t->number, (unsigned)(lba - t->lba));
#endif
	sem_signal(&wake);
}
void disc_pause(int on) { if (on) music_stop(); music_at = 0; }

/* ---- the lid */
void disc_lid(int frames) { lid = frames; }
int disc_frame(void) {
	static int was; int open;
	if (music_on && ++music_quiet > 12) music_stop();         /* the program has stopped its drive */
	if (lid) lid--;
	open = lid || state != DRIVE_READY;
	int now = open && !was; was = open;
	return now;
}

/* ---- the drive as PCSX asks for it */
static uint8_t local[2352];
static uint8_t bcd(int n) { return n / 10 << 4 | n % 10; }
int cdra_init(void) { return 0; }
void cdra_shutdown(void) { }
int cdra_open(void) { return 0; }
void cdra_close(void) { }
int cdra_getTN(unsigned char *tn) { tn[0] = 1; tn[1] = disc.tracks ? disc.tracks : 1; return 0; }
int cdra_getTD(int n, unsigned char *rt) {
	uint32_t a = (n < 1 || n > disc.tracks ? disc.leadout : track[n - 1].lba) + 150;
	rt[2] = a / 4500; rt[1] = a / 75 % 60; rt[0] = a % 75;
	return n > disc.tracks + 1 ? -1 : 0;
}
int cdra_getStatus(struct CdrStat *s) {
	memset(s, 0, sizeof *s);
	const int open = lid || state != DRIVE_READY;
	s->Type = disc.tracks && track[0].mode ? 1 : disc.tracks ? 2 : 0xFF;
	if (open) s->Status |= 0x10;
	if (state == DRIVE_EMPTY) s->nodisk = 1;
	return 0;
}
int cdra_readTrack(const unsigned char *time) {
	uint32_t lba = (time[0] * 60 + time[1]) * 75 + time[2] - 150;
	const DiscTrack *t = track_at(lba);
	if (lid || state != DRIVE_READY) return -1;
	memset(local, 0, 24); local[12] = bcd(time[0]); local[13] = bcd(time[1]); local[14] = bcd(time[2]); local[15] = t && t->mode ? t->mode : 2;
	if (!t || !t->mode) { memset(local + 24, 0, sizeof local - 24); return lba < disc.leadout ? 0 : -1; }       /* a gap */
	music_stop();
	uint32_t n = t->first + lba - t->lba;
	/* disc.size * n does not fit into 32 bits */
	uint32_t s = n / 2048 * disc.size, o = n % 2048 * disc.size;
	if (disc.size == raw) { s = n; o = 0; }
	/* a plain image; on a disc of the PlayStation these are sectors of mode 2, whatever the image says */
	if (disc.size == 2048) { local[15] = 2; local[18] = local[22] = 8; return fetch(s, o, local + 24, 2048) ? 0 : -1; }
	if (disc.size == 2336) return fetch(s, o, local + 16, 2336) ? 0 : -1;
	return fetch(s, o, local, 2352) ? 0 : -1;
}
void *cdra_getBuffer(void) { return local + 12; }
int cdra_prefetch(unsigned char m, unsigned char s, unsigned char f, int is_cdda) {
	uint32_t lba = (m * 60 + s) * 75 + f - 150; const DiscTrack *t;
	if (is_cdda || music_on || lid || state != DRIVE_READY || !(t = track_at(lba)) || !t->mode) return 1;
	uint32_t n = t->first + lba - t->lba;
	uint32_t k = base + (disc.size == raw ? n : n / 2048 * disc.size + n % 2048 * disc.size / raw);
	ask(k);
	return here(k) != NULL;
}
int cdra_readCDDA(const unsigned char *time, void *to) {
	uint32_t lba = (time[0] * 60 + time[1]) * 75 + time[2] - 150; const DiscTrack *t = track_at(lba);
	memset(to, 0, 2352);
	if (lid || state != DRIVE_READY) return -1;
	if (t && !t->mode) music(t, lba);
	return 0;
}
int cdra_readSub(const unsigned char *time, void *b) { return -1; }
int cdra_is_physical(void) { return 0; }
int cdra_check_eject(int *in) { return 0; }
void cdra_stop_thread(void) { }
void cdra_set_buf_count(int n) { }
int cdra_get_buf_count(void) { return 0; }
int cdra_get_buf_cached_approx(void) { return 0; }
