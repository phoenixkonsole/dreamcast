/* The drive: discs of the Mega CD as two files of the creator, NAME.TOC and NAME.DAT, with their music as tracks of the
 * Dreamcast's disc, or a real Mega CD disc that is put in later. A thread does all the reading and reads ahead, so the
 * machine never waits for it. After saturn/sys/dcdisc.c. (c) 2026 Pascal Papara, GPL v2 or later */
#include <kos.h>
#include <dc/cdrom.h>
#include <dc/spu.h>
#include <math.h>
#include <string.h>
#include "dc.h"
#include "cd.h"
#define SLOTS 128
#define CHUNK 8
#define AHEAD 80
struct DriveStats drive_stats; int cdisc_patient;
static u8 *cache; static volatile int tag[SLOTS];                      /* sectors as the drive counts them */
static volatile int state = DRIVE_EMPTY, look, want = -1, tray = 2, limit;
static volatile int music_on, music_paused, music_new, m_from, m_to, m_loop, m_shift, music_at0; static u64 music_ms, pause_ms; static volatile int quiet;
static cd_toc_t toc; static CdDisc next; static char wanted_toc[40]; static u32 dir_at;
static semaphore_t wake, came; static u8 sector[2352] __attribute__((aligned(32)));
static int one(u32 fad) { return cdrom_read_sectors_ex(sector, fad, 1, false); }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

/* the files of the creator: name "D001.TOC", or NULL for the first one there is */
static int ours(int gd, const char *name) {
	int first = 0; char file[16] = "", data[16];
	for (int i = 0; i < 99; i++) if (toc.entry[i] != 0xFFFFFFFF && TOC_CTRL(toc.entry[i]) == 4) { first = TOC_LBA(toc.entry[i]); if (gd) break; }
	if (!first || one(first + 16) || memcmp(sector + 1, "CD001", 5)) return -1;
	u32 dir = le32(sector + 156 + 2), size = le32(sector + 156 + 10), at[2] = { 0, 0 }; if (name) strcpy(file, name);
	for (int pass = 0; pass < 2; pass++) {
		if (pass) { if (!at[0]) return -1; strcpy(data, file); strcpy(strchr(data, '.'), ".DAT"); }
		for (u32 s = 0; s < (size + 2047) / 2048; s++) {
			if (one(dir + 150 + s)) return -1;
			for (u8 *p = sector; p < sector + 2048 && *p; p += *p) {
				int n = p[32]; char f[16]; if (n > 15) continue; memcpy(f, p + 33, n); f[n] = 0; f[strcspn(f, ";")] = 0;
				if (!pass && !at[0] && strstr(f, ".TOC") && (!file[0] || !strcasecmp(f, file))) { strcpy(file, f); at[0] = le32(p + 2); }
				if (pass && !strcasecmp(f, data)) at[1] = le32(p + 2);
			}
		}
	}
	if (!at[1] || one(at[0] + 150)) return -1;
	memcpy(&next, sector, sizeof next < 2048 ? sizeof next : 2048);
	for (int i = 0; i < next.tracks && i < 99; i++) next.track[i].first += at[1] + 150;
	limit = 0x7FFFFFFF; return memcmp(next.id, "MCD1", 4) || next.tracks > 99 ? -1 : 0;
}
static int original(void) {
	memset(&next, 0, sizeof next); memcpy(next.id, "MCD1", 4);
	u32 zero = TOC_LBA(toc.entry[0]); if (TOC_CTRL(toc.entry[0]) != 4 || one(zero) || memcmp(sector, "SEGADISCSYSTEM", 14)) return -1;
	for (int i = 0; i < 99 && toc.entry[i] != 0xFFFFFFFF; i++) {
		CdTrack *t = next.track + next.tracks++; u32 end = i < 98 && toc.entry[i + 1] != 0xFFFFFFFF ? TOC_LBA(toc.entry[i + 1]) : TOC_LBA(toc.leadout_sector);
		t->number = t->native = i + 1; t->data = TOC_CTRL(toc.entry[i]) == 4; t->first = TOC_LBA(toc.entry[i]); t->lba = t->first - zero; t->sectors = end - t->first;
	}
	next.leadout = TOC_LBA(toc.leadout_sector) - zero; limit = TOC_LBA(toc.leadout_sector); return 0;
}
static void examine(void) {
	int s = 0, type = 0; for (int i = 0; i < SLOTS; i++) tag[i] = -1; want = -1; music_on = 0;
	int r = cdrom_reinit();
	if (cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = s == CD_STATUS_OPEN ? 1 : 2; return; }
	memset(&toc, 0xFF, sizeof toc); int gd = type == CD_GDROM;
	if (r || cdrom_read_toc(&toc, gd) || ((wanted_toc[0] ? ours(gd, wanted_toc) : ours(gd, NULL)) && (gd || original()))) { state = DRIVE_WRONG; tray = 2; printf("MD disc: none of the Mega CD, %d type %x\n", r, type); return; }
	wanted_toc[0] = 0; cddisc = next; state = DRIVE_READY; tray = 0; printf("MD disc: %d tracks, %lu sectors\n", cddisc.tracks, (unsigned long)cddisc.leadout);
}
static void read_some(void) {
	int w = want; if (w < 0) return;
	int at = -1; for (int k = w & ~(CHUNK - 1); k < w + AHEAD && k < limit; k++) if (tag[k % SLOTS] != k) { at = k & ~(CHUNK - 1); break; }
	if (at < 0) return;
	int n = at + CHUNK > limit ? limit - at : CHUNK; u8 *to = cache + (at % SLOTS) * 2048; for (int i = 0; i < CHUNK; i++) tag[at % SLOTS + i] = -1;
	int r = 0; for (int tries = 0; tries < 3; tries++) { r = cdrom_read_sectors_ex(to, at, n, true); if (!r || want != w) break; if (r == ERR_NO_DISC || r == ERR_DISC_CHG) { tray = 1; state = DRIVE_OPEN; sem_signal(&came); return; } }
	if (r && want != w) return;
	if (r) { drive_stats.errors++; for (int i = 0; i < n; i++) if (one(at + i)) memset(to + i * 2048, 0, 2048); else memcpy(to + i * 2048, sector, 2048); }
	for (int i = 0; i < n; i++) tag[at % SLOTS + i] = at + i;
	drive_stats.reads++; sem_signal(&came);
}
static int lacks(void) { int w = want; if (w < 0) return 0; for (int k = w; k < w + AHEAD / 2 && k < limit; k++) if (tag[k % SLOTS] != k) return 1; return 0; }
static void *drive(void *a) {
	int idle = 0;
	for (;;) {
		if (look) { look = 0; examine(); continue; }
		if (state == DRIVE_READY && music_new) {
			music_new = 0;
			if (music_on && !quiet && !music_paused) { int at = cdisc_music_at(); if (at < 0) at = m_from; cdrom_cdda_play(at + m_shift, m_to + m_shift - 1, m_loop ? 15 : 0, CDDA_SECTORS); if (!m_loop) { } }
			else cdrom_cdda_pause();
			continue;
		}
		if (state == DRIVE_READY && !(music_on && !music_paused) && lacks()) { unsigned n = drive_stats.reads; read_some(); if (n != drive_stats.reads) { idle = 0; continue; } }
		sem_wait_timed(&wake, 20);
		if (++idle >= 25) {                          /* twice a second: is the lid open? */
			int s = 0, t; idle = 0; if (cdrom_get_status(&s, &t) < 0) continue;
			if (s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; tray = s == CD_STATUS_OPEN ? 1 : 2; music_on = 0; }
			else if (tray && (state == DRIVE_OPEN || state == DRIVE_EMPTY) && s != CD_STATUS_BUSY) { state = DRIVE_WAIT; look = 1; }
		}
	}
	return NULL;
}
int drive_init(void) {
	if (!(cache = memalign(32, SLOTS * 2048))) return -1;
	sem_init(&wake, 0); sem_init(&came, 0); kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive" };
	state = DRIVE_WAIT; return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int drive_state(void) { return state; }
int drive_insert(const char *name) {              /* the lid of the pretended drive is open for a moment */
	cdisc_music_stop(); strcpy(wanted_toc, name); state = DRIVE_WAIT; tray = 1; thd_sleep(50); look = 1; sem_signal(&wake); return 0;
}
void drive_quiet(int on) { if (quiet == on) return; if (on) pause_ms = timer_ms_gettime64(); else if (!music_paused) music_ms += timer_ms_gettime64() - pause_ms; quiet = on; if (music_on) { music_new = 1; sem_signal(&wake); } }

/* ---- what cdbios.c asks for */
int cdisc_tray(void) { return tray; }
static CdTrack *track_at(u32 lba) { for (int i = 0; i < cddisc.tracks; i++) if (lba - cddisc.track[i].lba < cddisc.track[i].sectors) return cddisc.track + i; return NULL; }
static void ask(int s) { if (want != s) { want = s; if (sem_count(&wake) < 1) sem_signal(&wake); } }
int cdisc_read(u32 lba, u8 *to) {
	CdTrack *t = track_at(lba); if (!t || !t->data) return -1; if (tray) return -1;
	int s = t->first + lba - t->lba; ask(s);
	for (int n = 0; tag[s % SLOTS] != s; n++) { drive_stats.waits++; if (!cdisc_patient || tray || n > 1000) return 0; sem_wait_timed(&came, 10); }
	memcpy(to, cache + (s % SLOTS) * 2048, 2048); return 1;
}
void cdisc_ahead(u32 lba) { CdTrack *t = track_at(lba); if (t && t->data) ask(t->first + lba - t->lba); }
void cdisc_music(u32 from, u32 to, int loop) {
	CdTrack *t = track_at(from); if (!t || t->data || !t->native || toc.entry[t->native - 1] == 0xFFFFFFFF) return;
	want = -1; m_from = from; m_to = to; m_loop = loop; m_shift = TOC_LBA(toc.entry[t->native - 1]) - t->lba; music_at0 = from; music_ms = timer_ms_gettime64() + 150; music_paused = 0; if (quiet) pause_ms = music_ms; music_on = 1; music_new = 1; sem_signal(&wake);
}
void cdisc_music_pause(int on) {
	if (!music_on || music_paused == on) return;
	if (on) pause_ms = timer_ms_gettime64(); else music_ms += timer_ms_gettime64() - pause_ms;
	music_paused = on; music_new = 1; sem_signal(&wake);
}
void cdisc_music_stop(void) { if (music_on) { music_on = 0; music_new = 1; sem_signal(&wake); } }
int cdisc_music_at(void) {
	if (!music_on) return -1;
	s64 ms = (s64)((music_paused || quiet ? pause_ms : timer_ms_gettime64()) - music_ms); if (ms < 0) ms = 0; int at = m_from + (int)(ms * 75 / 1000);
	if (at < m_to) return at; if (!m_loop) { music_on = 0; return -1; } return m_from + (at - m_from) % (m_to - m_from);
}
void cdisc_volume(int v) { static int was = -1; int l = v < 8 ? 0 : 15 + (int)(log2f(v / 1024.f) * 2); if (l < 0) l = 0; if (l != was) { was = l; spu_cdda_volume(l, l); } }
