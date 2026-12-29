/* The Saturn's disc in the drive of the Dreamcast: the two files of the creator, or a real Saturn CD that was put
 * in after the start. A thread does all that the drive has to do and reads ahead, the machine never waits
 * for it. Part of the Saturn emulator, GPL v2 or later. */
#include <kos.h>
#include <dc/cdrom.h>
#include <dc/spu.h>
#include <string.h>
#include "disc.h"
#include "dcdisc.h"

#define SLOTS 128
#define CHUNK 8
#define AHEAD 88
__typeof__(drive_stats) drive_stats;
static u8 *cache; static volatile int tag[SLOTS];
static volatile int state = DRIVE_WAIT, look, blocking, want = -1, tray = 1;
static volatile int music_from, music_to, music_track, music_new, music_on;
static int raw;                               /* bytes of a sector as the drive gives it */
static u32 base, limit;                       /* place of sector 0 of SATURN.DAT; end of what can be read */
static cd_toc_t toc; static DiscIndex next;
static semaphore_t wake, came;

static u16 be16(const u8 *p) { return p[0] << 8 | p[1]; }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u8 sector[2352 * 2] __attribute__((aligned(32)));
static int one(u32 fad) { return cdrom_read_sectors_ex(sector, fad, 1, false); }

/* the files SATURN.TOC and SATURN.DAT on a disc of the creator */
static int ours(int gd) {
	int first = 0;
	for (int i = 0; i < 99; i++) if (toc.entry[i] != 0xFFFFFFFF && TOC_CTRL(toc.entry[i]) == 4) { first = TOC_LBA(toc.entry[i]); if (gd) break; }
	if (!first || one(first + 16) || memcmp(sector + 1, "CD001", 5)) return -1;
	u32 dir = le32(sector + 156 + 2), size = le32(sector + 156 + 10), at[2] = { 0, 0 };
	for (u32 s = 0; s < (size + 2047) / 2048; s++) {
		if (one(dir + 150 + s)) return -1;
		for (u8 *p = sector; p < sector + 2048 && *p; p += *p)
			for (int k = 0; k < 2; k++) if (p[32] >= 10 && !memcmp(p + 33, k ? "SATURN.DAT" : "SATURN.TOC", 10)) at[k] = le32(p + 2);
	}
	if (!at[0] || !at[1] || cdrom_read_sectors_ex(sector, at[0] + 150, 1, false)) return -1;
	memcpy(&next, sector, sizeof next < 2048 ? sizeof next : 2048);          /* what stands behind it is the table of contents */
	static u8 rest[2048] __attribute__((aligned(32)));
	if (sizeof next > 2048) { if (cdrom_read_sectors_ex(rest, at[0] + 151, 1, false)) return -1; memcpy((u8 *)&next + 2048, rest, sizeof next - 2048); }
	base = at[1] + 150; raw = 2048; limit = base + ((next.sectors * (u32)next.size + 2047) >> 11);
	return memcmp(next.id, "SAT1", 4) ? -1 : 0;
}
/* a real Saturn CD; every sector is wanted as it is, with its header */
static int original(void) {
	static const u8 sync[12] = { 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0 };
	memset(&next, 0, sizeof next); memcpy(next.id, "SAT1", 4);
	int first = TOC_LBA(toc.entry[0]);
	raw = 2352;
	if (TOC_CTRL(toc.entry[0]) != 4) return -1;
	if (cdrom_change_datatype(CDROM_READ_WHOLE_SECTOR, 0, 2352) || one(first) || memcmp(sector, sync, 12)) {
		raw = 2048; cdrom_change_datatype(CDROM_READ_DEFAULT, -1, 2048);
		if (one(first)) return -1;
	}
	int mode = raw == 2352 ? sector[15] : 1;
	const u8 *head = sector + (raw == 2048 ? 0 : mode == 2 ? 24 : 16);
	if (memcmp(head, "SEGA SEGASATURN", 15)) return -1;
	memcpy(next.product, head + 0x20, 10); memcpy(next.title, head + 0x60, 111);
	next.region = 1;
	for (const char *w = "JUE"; *w; w++) if (memchr(head + 0x40, *w, 10)) { next.region = *w == 'J' ? 1 : *w == 'U' ? 4 : 12; break; }
	next.size = raw; next.leadout = TOC_LBA(toc.leadout_sector); next.sectors = next.leadout;
	for (int i = 0; i < 99 && toc.entry[i] != 0xFFFFFFFF; i++) {
		DiscTrack *t = next.track + next.tracks++; u32 end = i < 98 && toc.entry[i + 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[i + 1]) : next.leadout;
		int data = TOC_CTRL(toc.entry[i]) == 4;
		t->number = i + 1; t->control = data ? 0x41 : 0x01; t->fad = t->first = TOC_LBA(toc.entry[i]); t->sectors = end - t->fad; t->native = i + 1; t->mode = mode;
		if (data && i && raw == 2352 && !one(t->fad)) t->mode = sector[15];
	}
	base = 0; limit = next.leadout;
	return 0;
}
static void examine(int boot) {
	int s, type;
	for (int i = 0; i < SLOTS; i++) tag[i] = -1;
	want = -1; music_on = 0;
	int r = cdrom_reinit();
	if (cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; return; }
	memset(&toc, 0xFF, sizeof toc);
	int gd = type == CD_GDROM;
	if (r || cdrom_read_toc(&toc, gd)) { state = DRIVE_WRONG; tray = 1; printf("SAT disc: cannot be read, %d type %x\n", r, type); return; }
	if ((ours(gd) && (gd || original())) || !next.tracks || next.tracks > 99) { state = boot ? DRIVE_EMPTY : DRIVE_WRONG; tray = 1; printf("SAT disc: none of the Saturn, type %x\n", type); return; }
	disc = next; tray = 0; state = DRIVE_READY;
	printf("SAT disc: %.16s, %d tracks, region %d, sectors of %d, %d\n", disc.product, disc.tracks, disc.region, disc.size, raw);
}

static void read_some(void) {
	int w = want; if (w < 0) return;
	int s = w & ~(CHUNK - 1), at = -1;
	for (int k = s; k < w + AHEAD && k < (int)limit; k++) if (tag[k % SLOTS] != k) { at = k & ~(CHUNK - 1); break; }
	if (at < 0) return;
	int n = CHUNK; if (at + n > (int)limit) n = limit - at;
	u8 *to = cache + (at % SLOTS) * raw;
	for (int i = 0; i < CHUNK; i++) tag[at % SLOTS + i] = -1;
	int r = 0;
	for (int tries = 0; tries < 3; tries++) {
		r = cdrom_read_sectors_ex(to, at, n, !(n * raw & 31));      /* the DMA moves 32 bytes at a time */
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
static int wanted(void) { int w = want; if (w < 0) return 0; for (int k = w; k < w + AHEAD / 2 && k < (int)limit; k += 1) if (tag[k % SLOTS] != k) return 1; return 0; }
static void *drive(void *a) {
	int idle = 0;
	for (;;) {
		if (look) { int b = look; look = 0; examine(b == 2); continue; }
		if (state == DRIVE_READY && music_new) {
			music_new = 0;
			if (music_on) { cdrom_cdda_play(music_from, music_to, 0, CDDA_SECTORS); }
			else cdrom_cdda_pause();
			continue;
		}
		if (state == DRIVE_READY && !music_on && wanted()) { while (want >= 0 && !look && !music_new && state == DRIVE_READY) { unsigned n = drive_stats.reads; read_some(); if (n == drive_stats.reads) break; } idle = 0; continue; }
		sem_wait_timed(&wake, 20);
		if (++idle >= 25) {                          /* twice a second: is the lid open? */
			int s = 0, t; idle = 0;
			if (cdrom_get_status(&s, &t) < 0) continue;
			if (s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; }
			else if (tray && (state == DRIVE_OPEN) && s != CD_STATUS_BUSY) { state = DRIVE_WAIT; look = 1; }
			else if (state == DRIVE_EMPTY && !tray && s != CD_STATUS_BUSY) look = 1;
		}
	}
	return NULL;
}
int drive_init(void) {
	if (!(cache = memalign(32, SLOTS * 2352))) return -1;
	sem_init(&wake, 0); sem_init(&came, 0);
	kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive" };
	return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int drive_state(void) { return state; }
void drive_look(int boot) { state = DRIVE_WAIT; look = boot ? 2 : 1; sem_signal(&wake); }
void drive_block(int on) { blocking = on; }

/* ---- for disc.c */
int disc_open(DiscIndex *d) { return state == DRIVE_READY ? 0 : -1; }
int disc_tray(void) { return tray ? 2 : 0; }
static u8 *here(u32 s) { return tag[s % SLOTS] == (int)s ? cache + (s % SLOTS) * raw : NULL; }
static void ask(u32 s) { if (want != (int)s) { want = s; if (sem_count(&wake) < 1) sem_signal(&wake); } }
/* some bytes of SATURN.DAT, which can lie in two sectors */
static int fetch(u32 s, u32 offset, u8 *to, u32 n) {
	s += base + offset / raw; offset %= raw;
	ask(s);
	while (n) {
		u8 *p;
		for (int t = 0; !(p = here(s)); t++) {
			drive_stats.waits++;
			if (!(blocking || disc_patient) || t > 1000 || tray) return 0;
			sem_wait_timed(&came, 10);
		}
		u32 k = raw - offset < n ? raw - offset : n;
		memcpy(to, p + offset, k); to += k; n -= k; offset = 0; s++;
	}
	return 1;
}
int disc_data(u32 n, void *to) {
	if (n >= disc.sectors) return 0;
	if (disc.size == raw) return fetch(n, 0, to, raw);
	return fetch(n / 2048 * disc.size, (n % 2048) * disc.size, to, disc.size);
}
void disc_ahead(u32 n) { if (n < disc.sectors && !music_on) ask(base + (disc.size == raw ? n : n / 2048 * disc.size + (n % 2048) * disc.size / raw)); }

static u32 music_at; static int music_quiet;
void drive_frame(void) { if (music_on && ++music_quiet > 12) disc_music_stop(); }     /* the program has stopped its drive */
void disc_music(const DiscTrack *t, u32 fad, u32 end) {
	music_quiet = 0;
	if (music_on && music_track == t->number && fad >= music_at && fad <= music_at + 2) { music_at = fad; return; }
	u32 start = t->native && toc.entry[t->native - 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[t->native - 1]) : 0;
	music_at = fad; music_track = t->number; want = -1;
	if (!start) return;
	music_from = start + fad - t->fad; music_to = start + end - t->fad - 1; music_on = 1; music_new = 1;
	sem_signal(&wake);
}
void disc_music_stop(void) { if (music_on) { music_on = 0; music_new = 1; sem_signal(&wake); } }
