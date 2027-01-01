/* The drive of the Dreamcast: discs of the creator with modules, programs and .JCD files, or a real CD of the Jaguar that was put in later.
 * A thread reads ahead, the machine does not wait for it. After saturn/sys/dcdisc.c. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/cdrom.h>
#include <malloc.h>
#include <strings.h>
#include "dc.h"
#define SLOTS 256
#define CHUNK 16
#define AHEAD 200
#define RAW 2352
struct DriveStats drive_stats; Game game[GAMES]; int games;
static u8 *cache; static volatile int tag[SLOTS];
static volatile int state = DRIVE_WAIT, look, blocking, want = -1, tray = 1, real, looked;
static int unit = 2048;                  /* bytes of a sector as the drive gives it */
static u32 base, limit; static int in_drive = -2;    /* the file with the CD, -1: the real one, -2: none */
static cd_toc_t toc; static CdIndex real_index;
static semaphore_t wake, came;
static u8 sector[RAW * 2] __attribute__((aligned(32)));
static int one(u32 fad) { return cdrom_read_sectors_ex(sector, fad, 1, false); }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

/* ---- the files of a disc of the creator; its titles stand in GAMES.LST: NAME.EXT|Title */
static int ours(int gd) {
	int first = 0; games = 0;
	for (int i = 0; i < 99; i++) if (toc.entry[i] != 0xFFFFFFFF && TOC_CTRL(toc.entry[i]) == 4) { first = TOC_LBA(toc.entry[i]); if (gd) break; }
	if (!first || one(first + 16) || memcmp(sector + 1, "CD001", 5)) return -1;
	u32 dir = le32(sector + 156 + 2), size = le32(sector + 156 + 10), list = 0, list_size = 0;
	static const char *const kinds[] = { ".J64", ".JAG", ".ROM", ".BIN", ".COF", ".ABS", ".JCD" };
	for (u32 s = 0; s < (size + 2047) / 2048; s++) {
		if (one(dir + 150 + s)) return -1;
		for (u8 *p = sector; p < sector + 2048 && *p; p += *p) {
			char n[16]; int l = p[32] < 15 ? p[32] : 15; memcpy(n, p + 33, l); n[l] = 0; char *v = strchr(n, ';'); if (v) *v = 0;
			if (!strcmp(n, "GAMES.LST")) { list = le32(p + 2); list_size = le32(p + 10); continue; }
			char *e = strrchr(n, '.'); int k = 0; while (e && k < 7 && strcmp(e, kinds[k])) k++;
			if (!e || k == 7 || !strcmp(n, "1ST_READ.BIN") || !strcmp(n, "IP.BIN") || games == GAMES) continue;
			strcpy(game[games].file, n); strcpy(game[games].title, n); game[games].at = le32(p + 2) + 150; game[games++].size = le32(p + 10);
		}
	}
	char line[80]; int l = 0;
	for (u32 i = 0; list && i < list_size; i++) {
		if (!(i & 2047) && one(list + 150 + i / 2048)) break;
		char c = sector[i & 2047];
		if (c != '\n') { if (c != '\r' && l < 79) line[l++] = c; continue; }
		line[l] = 0; l = 0; char *b = strchr(line, '|'); if (!b) continue; *b++ = 0;
		for (int k = 0; k < games; k++) if (!strcmp(game[k].file, line)) snprintf(game[k].title, sizeof game[k].title, "%.40s", b);
	}
	return games ? 0 : -1;
}
/* A real CD of the Jaguar: all its tracks are audio tracks, and the programs are in the second session. The drive does not say where that
 * begins, but its first track carries a mark. Never tried with a real drive: none of the emulators can do it. */
static int original(void) {
	CdIndex *c = &real_index; memset(c, 0, sizeof *c); memcpy(c->id, "JCD1", 4);
	int second = 0; u32 out = TOC_LBA(toc.leadout_sector);
	if (cdrom_change_datatype(CDROM_READ_WHOLE_SECTOR, 0, RAW)) return -1;
	for (int i = 0; i < 99 && toc.entry[i] != 0xFFFFFFFF; i++) {
		CdTrack *t = c->track + c->tracks++; u32 at = TOC_LBA(toc.entry[i]), end = i < 98 && toc.entry[i + 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[i + 1]) : out;
		if (TOC_CTRL(toc.entry[i]) & 4) return -1;
		t->number = i + 1; t->lba = t->at = at - 150; t->sectors = end - at;
		for (int s = 0; i && !second && s < 4; s++) {
			if (one(at + s)) break;
			for (int k = 0; k + 64 < RAW; k += 2) if (!memcmp(sector + k, "TAIRTAIR", 8) || !memcmp(sector + k, "ATRIATRI", 8)) second = i;
		}
		if (second) t->session = 2; else t->session = 1;
		if (second == i && i) { CdTrack *b = t - 1; if (b->sectors > 11400) b->sectors -= 11400; }
	}
	c->leadout = out - 150;
	return second ? 0 : -1;
}
static void examine(void) {
	int s, type;
	for (int i = 0; i < SLOTS; i++) tag[i] = -1;
	want = -1; real = 0; games = 0;
	int r = cdrom_reinit(); unit = 2048;
	if (cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; return; }
	memset(&toc, 0xFF, sizeof toc);
	int gd = type == CD_GDROM; tray = 0;
	if (r || cdrom_read_toc(&toc, gd)) { state = DRIVE_WRONG; printf("JAG disc: cannot be read, %d type %x\n", r, type); return; }
	if (ours(gd)) { if (gd || original()) { state = DRIVE_WRONG; printf("JAG disc: none of the Jaguar, type %x\n", type); return; } real = 1; }
	looked++; state = DRIVE_READY;
	printf("JAG disc: %d games%s\n", games, real ? ", a real one" : "");
}
static void read_some(void) {
	int w = want; if (w < 0) return;
	int s = w & ~(CHUNK - 1), at = -1;
	for (int k = s; k < w + AHEAD && k < (int)limit; k++) if (tag[k % SLOTS] != k) { at = k & ~(CHUNK - 1); break; }
	if (at < 0) return;
	int n = CHUNK; if (at + n > (int)limit) n = limit - at;
	u8 *to = cache + (at % SLOTS) * unit; int r = 0;
	for (int i = 0; i < CHUNK; i++) tag[at % SLOTS + i] = -1;
	for (int tries = 0; tries < 3; tries++) {
		r = cdrom_read_sectors_ex(to, base + at, n, !(n * unit & 31));      /* the DMA moves 32 bytes at a time */
		if (!r) break;
		if (r == ERR_NO_DISC || r == ERR_DISC_CHG) { tray = 1; state = DRIVE_OPEN; sem_signal(&came); return; }
		if (want != w) return;
	}
	if (r) { drive_stats.errors++; for (int i = 0; i < n; i++) if (one(base + at + i)) memset(to + i * unit, 0, unit); else memcpy(to + i * unit, sector, unit); }
	for (int i = 0; i < n; i++) tag[at % SLOTS + i] = at + i;
	drive_stats.reads++; sem_signal(&came);
}
static int wanted(void) { int w = want; if (w < 0) return 0; for (int k = w; k < w + AHEAD / 2 && k < (int)limit; k++) if (tag[k % SLOTS] != k) return 1; return 0; }
static void *drive(void *a) {
	int idle = 0;
	for (;;) {
		if (look) { look = 0; examine(); continue; }
		if (state == DRIVE_READY && wanted()) { while (want >= 0 && !look && state == DRIVE_READY) { u32 n = drive_stats.reads; read_some(); if (n == drive_stats.reads) break; } idle = 0; continue; }
		sem_wait_timed(&wake, 20);
		if (++idle >= 25) {                  /* twice a second: is the lid open? */
			int s = 0, t; idle = 0;
			if (cdrom_get_status(&s, &t) < 0) continue;
			if (s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = 1; }
			else if (tray && s != CD_STATUS_BUSY) { state = DRIVE_WAIT; look = 1; }
		}
	}
	return NULL;
}
int drive_init(void) {
	if (!(cache = memalign(32, SLOTS * RAW))) return -1;
	sem_init(&wake, 0); sem_init(&came, 0);
	kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive" };
	return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int drive_state(void) { return state; }
int drive_changed(void) { return looked; }
int drive_real(void) { return real; }
void drive_look(void) { state = DRIVE_WAIT; look = 1; sem_signal(&wake); }
void drive_block(int on) { blocking = on; }
int drive_load(const Game *g, u8 *to, void (*progress)(u32, u32)) {
	in_drive = -2; want = -1;
	if (state != DRIVE_READY || real) return -1;
	for (u32 at = 0; at < g->size; ) {
		u32 n = (g->size - at + 2047) / 2048; if (n > 64) n = 64;
		int r = 1; for (int t = 0; r && t < 4; t++) r = cdrom_read_sectors_ex(to + at, g->at + at / 2048, n, true);
		if (r) return -1;
		at += n * 2048; if (progress) progress(at < g->size ? at : g->size, g->size);
	}
	return 0;
}

/* ---- the CD of the Jaguar */
int drive_insert(int n) {
	want = -1; cd_inside = 0; cd_changed(); in_drive = -2;
	if (state != DRIVE_READY) return -1;
	if (n < 0) { if (!real) return -1; cd_index = real_index; base = 150; limit = cd_index.leadout; unit = RAW; }
	else {
		static u8 head[2048] __attribute__((aligned(32)));
		if (n >= games || cdrom_read_sectors_ex(head, game[n].at, 1, true) || memcmp(head, "JCD1", 4)) return -1;
		memcpy(&cd_index, head, sizeof cd_index); base = game[n].at; limit = (game[n].size + 2047) / 2048; unit = 2048;
	}
	for (int i = 0; i < SLOTS; i++) tag[i] = -1;
	in_drive = n; cd_inside = 1; cd_changed();
	return 0;
}
static int place(u32 lba, u32 *off) {        /* the sector of the drive where it begins */
	for (u32 i = 0; i < cd_index.tracks; i++) { const CdTrack *t = &cd_index.track[i]; if (lba - t->lba < t->sectors) {
		u32 s = t->at + lba - t->lba; if (unit == RAW) { *off = 0; return s; }
		*off = s * RAW & 2047; return 1 + (int)((u64)s * RAW >> 11); } }
	return -1;
}
static void ask(int s) { if (want != s) { want = s; if (sem_count(&wake) < 1) sem_signal(&wake); } }
void cd_ahead(u32 lba) { u32 o; int s = in_drive == -2 ? -1 : place(lba, &o); if (s >= 0) ask(s); }
int cd_sector(u32 lba, u8 *to) {
	u32 off, n = RAW; int s = in_drive == -2 || tray ? -1 : place(lba, &off); if (s < 0) return -1;
	ask(s);
	for (int i = 0; i * unit < (int)(off + RAW); i++) for (int t = 0; tag[(s + i) % SLOTS] != s + i; t++) {
		drive_stats.late++; if (!blocking) return 0; if (tray || t > 500) return -1;
		sem_wait_timed(&came, 10);
	}
	while (n) { u32 k = unit - off < n ? unit - off : n; memcpy(to, cache + (s % SLOTS) * unit + off, k); to += k; n -= k; off = 0; s++; }
	return 1;
}
