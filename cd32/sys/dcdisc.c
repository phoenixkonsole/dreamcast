/* The CD32's drive in the Dreamcast. The discs of the creator are files, their music is tracks of the Dreamcast disc;
 * and a real CD that is put in after the start is played, too. A thread does all that the drive has to do and
 * reads ahead: the machine never waits for it. (c) 2026 Pascal Papara. GPL v3 or later. */
#include "dc.h"
#include <malloc.h>
#include <string.h>
#include <dc/cdrom.h>
#define SLOTS 128
#define CHUNK 8
#define AHEAD 64
#define MANY 999                                /* as in tools/gdicreator/creator/cd32.py */
cd_toc toc; int cd_present; __typeof__(drive_stats) drive_stats;
disc_head *disc_list; int discs, drive_now = -1;
static disc_track *tracks, *cur; static int first_of[MANY], ncur, size = 2048;
static uint32_t file_at[MANY];                          /* where the files lie on the Dreamcast disc */
static u8 cache[SLOTS * 2048] __attribute__((aligned(32))); static volatile int tag[SLOTS], want = -1, state = DRIVE_WAIT, look, news, away;   /* away: our own disc may be out of the drive */
static volatile uint32_t base, limit;
static volatile int music_new, music_on, music_from, music_to, music_real; static volatile u64 music_began;
static uint32_t play_from, play_to, held; static int playing;
static cd_toc_t dtoc; static semaphore_t wake, came;
static u8 one_[2048] __attribute__((aligned(32)));
static int one(uint32_t fad) { return cdrom_read_sectors_ex(one_, fad, 1, false); }

static int find_files(uint32_t *file_at)                /* our files on the disc that was started from */
{
	int st, type, gd, at = 0, next = 0; uint32_t dir, len;
	cdrom_get_status(&st, &type); gd = type == CD_GDROM;
	if (cdrom_read_toc(&dtoc, gd)) return -1;
	for (int i = 0; i < 99; i++) if (dtoc.entry[i] != 0xFFFFFFFF && TOC_CTRL(dtoc.entry[i]) == 4) { at = TOC_LBA(dtoc.entry[i]); if (gd) break; }
	if (!at || one(at + 16) || memcmp(one_ + 1, "CD001", 5)) return -1;
	memcpy(&dir, one_ + 158, 4); memcpy(&len, one_ + 166, 4);
	for (uint32_t s = 0; s < (len + 2047) / 2048; s++) {
		if (one(dir + 150 + s)) return -1;
		for (u8 *p = one_; p < one_ + 2048 && *p; p += *p)
			for (int i = 0; i < discs; i++) {       /* they come in the order of the list: the next one is tried first */
				int k = (next + i) % discs, n = strlen(disc_list[k].file);
				if (p[32] >= n && !strncasecmp((char *)p + 33, disc_list[k].file, n)) { memcpy(&file_at[k], p + 2, 4); file_at[k] += 150; next = k + 1; break; }
				if (p[33] != 'D') break;
			}
	}
	return 0;
}
static void list_read(void)
{
	file_t f = fs_open("/cd/CD32.LST", O_RDONLY); char *b; int n, at = 8, t = 0;
	if (f < 0) return;
	n = fs_total(f); b = malloc(n + 1);
	if (b && fs_read(f, b, n) == n && !memcmp(b, "CD32", 4)) {
		int k = (u8)b[4] | (u8)b[5] << 8; if (k > MANY) k = MANY;
		disc_list = calloc(k, sizeof *disc_list); tracks = malloc(n);
		for (; discs < k && at + (int)sizeof *disc_list <= n; discs++) {
			memcpy(&disc_list[discs], b + at, sizeof *disc_list); at += sizeof *disc_list;
			first_of[discs] = t; memcpy(tracks + t, b + at, disc_list[discs].tracks * sizeof *tracks);
			at += disc_list[discs].tracks * sizeof *tracks; t += disc_list[discs].tracks;
		}
	}
	free(b); fs_close(f);
}
static void forget(void) { want = -1; for (int i = 0; i < SLOTS; i++) tag[i] = -1; }
static disc_track real[99];
static void original(void)                              /* what lies in the drive: any CD with the files of a computer, or music */
{
	int s = 0, type = 0, r = cdrom_reinit(), n = 0;
	if (cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; return; }
	memset(&dtoc, 0xFF, sizeof dtoc); away = 1;
	if (r || type == CD_GDROM || cdrom_read_toc(&dtoc, 0)) { state = DRIVE_WRONG; return; }
	for (int i = 0; i < 99 && dtoc.entry[i] != 0xFFFFFFFF; i++, n++) {
		real[n].number = real[n].native = i + 1; real[n].ctl = TOC_CTRL(dtoc.entry[i]) & 4; real[n].mode = 1;
		real[n].lba = TOC_LBA(dtoc.entry[i]) - 150; real[n].first = real[n].lba;
	}
	if (!n || (real[0].ctl && (one(real[0].lba + 166) || memcmp(one_ + 1, "CD001", 5)))) { state = DRIVE_WRONG; return; }
	for (int i = 0; i < n; i++) real[i].sectors = (i + 1 < n ? real[i + 1].lba : TOC_LBA(dtoc.leadout_sector) - 150) - real[i].lba;
	cur = real; ncur = n; size = 2048; base = 150; limit = TOC_LBA(dtoc.leadout_sector); state = DRIVE_READY; news = 1;
	printf("CD32 disc: a real one, %d tracks\n", n);
}
static void ready(int i)                                /* one of the list, once our own disc is there */
{
	cur = tracks + first_of[i]; ncur = disc_list[i].tracks; size = disc_list[i].size; base = file_at[i]; limit = 0;
	for (int k = 0; k < ncur; k++) if (cur[k].ctl) { uint32_t e = base + (uint32_t)(((uint64_t)(cur[k].first + cur[k].sectors) * size + 2047) / 2048); if (e > limit) limit = e; }
	state = DRIVE_READY; news = 1;
}
static void ours(void)                                  /* after a real CD: is our own disc back? */
{
	int s = 0, type = 0, r = cdrom_reinit(); static uint32_t at[MANY]; memset(at, 0, sizeof at);
	if (cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; return; }
	if (r || find_files(at) || memcmp(at, file_at, discs * sizeof *at)) { state = DRIVE_WRONG; return; }
	away = 0; ready(drive_now);
}
static void read_some(void)
{
	int w = want, s, at = -1, n = CHUNK, r = 0;
	if (w < 0) return;
	s = w & ~(CHUNK - 1);
	for (int k = s; k < w + AHEAD && k < (int)limit; k++) if (tag[k % SLOTS] != k) { at = k & ~(CHUNK - 1); break; }
	if (at < 0) return;
	if (at + n > (int)limit) n = limit - at;
	for (int i = 0; i < CHUNK; i++) tag[at % SLOTS + i] = -1;
	u8 *to = cache + (at % SLOTS) * 2048;
	for (int tries = 0; tries < 3; tries++) {
		if (!(r = cdrom_read_sectors_ex(to, at, n, true))) break;
		if (drive_now < 0 && (r == ERR_NO_DISC || r == ERR_DISC_CHG)) { state = DRIVE_OPEN; news = -1; return; }
	}
	if (r) { drive_stats.errors++; for (int i = 0; i < n; i++) if (cdrom_read_sectors_ex(one_, at + i, 1, false)) memset(to + i * 2048, 0, 2048); else memcpy(to + i * 2048, one_, 2048); }
	for (int i = 0; i < n; i++) tag[at % SLOTS + i] = at + i;
	drive_stats.reads++; sem_signal(&came);
}
static int missing(void) { int w = want; if (w < 0) return 0; for (int k = w; k < w + AHEAD / 2 && k < (int)limit; k++) if (tag[k % SLOTS] != k) return 1; return 0; }
static void *drive(void *a)
{
	int idle = 0;
	for (;;) {
		if (look) { look = 0; if (drive_now < 0) original(); else ours(); continue; }
		if (music_new) {
			music_new = 0;
			if (music_on) { cdrom_cdda_play(music_from, music_to, 0, CDDA_SECTORS); music_began = timer_us_gettime64(); music_real = 1; } else cdrom_cdda_pause();
			continue;
		}
		if (state == DRIVE_READY && !music_on && missing()) { unsigned n = drive_stats.reads; read_some(); if (n != drive_stats.reads) { idle = 0; continue; } }
		sem_wait_timed(&wake, 20);
		if ((drive_now < 0 || away) && ++idle >= 25) {             /* twice a second: is the lid open? */
			int s = 0, t; idle = 0;
			if (cdrom_get_status(&s, &t) < 0) continue;
			if (s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC) { if (state == DRIVE_READY) news = -1; state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; }
			else if ((state == DRIVE_OPEN || state == DRIVE_EMPTY) && s != CD_STATUS_BUSY) look = 1;
		}
	}
	return NULL;
}
int drive_init(void)
{
	list_read(); if (discs) find_files(file_at);
	forget(); sem_init(&wake, 0); sem_init(&came, 0);
	kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive" };
	return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int drive_state(void) { return state; }
int drive_choose(int i)
{
	if (playing) cd_stop();
	state = DRIVE_WAIT; thd_sleep(1); forget(); drive_now = i; news = 0;
	if (i < 0) { look = 1; sem_signal(&wake); return 0; }
	if (!file_at[i]) { state = DRIVE_WRONG; return -1; }
	if (away) { look = 1; sem_signal(&wake); return 0; }
	ready(i);
	return 0;
}
int drive_poll(void)
{
	int n = news; if (!n) return 0; news = 0;
	if (n > 0) {
		toc.n = ncur; for (int i = 0; i < ncur; i++) { toc.t[i].track = cur[i].number; toc.t[i].ctl = cur[i].ctl; toc.t[i].lba = cur[i].lba; }
		toc.leadout = drive_now < 0 ? cur[ncur - 1].lba + cur[ncur - 1].sectors : disc_list[drive_now].leadout;
	} else toc.n = 0;
	return n;
}

/* ---- for akiko.c */
static disc_track *track_of(uint32_t lba) { for (int i = ncur; i--; ) if (lba >= cur[i].lba) return lba - cur[i].lba < cur[i].sectors ? &cur[i] : NULL; return NULL; }
static void ask(uint32_t s) { if (want != (int)s) { want = s; if (sem_count(&wake) < 1) sem_signal(&wake); } }
int cd_sector(uint32_t lba, uint8_t *raw)
{
	static u8 b[2336] __attribute__((aligned(32)));
	disc_track *t = state == DRIVE_READY ? track_of(lba) : NULL; uint64_t at; uint32_t s, o; int n = size, k = 0;
	if (!t || !t->ctl) return -1;
	at = (uint64_t)(lba - t->lba + t->first) * size; s = base + (uint32_t)(at >> 11); o = at & 2047;
	ask(s);
	if (n == 2048) { if (tag[s % SLOTS] != (int)s) { drive_stats.waits++; return 0; } cd_make_raw(lba, cache + (s % SLOTS) * 2048, t->mode == 2, raw); return 1; }
	while (k < n) {
		int m = 2048 - o; if (m > n - k) m = n - k;
		if (tag[s % SLOTS] != (int)s) { drive_stats.waits++; return 0; }
		memcpy(b + k, cache + (s % SLOTS) * 2048 + o, m); k += m; o = 0; s++;
	}
	if (t->mode == 2) cd_make_raw(lba, b, 2, raw); else cd_make_raw(lba, b + 8, 0, raw);
	return 1;
}
void cd_ahead(uint32_t lba) { disc_track *t = state == DRIVE_READY ? track_of(lba) : NULL; if (t && t->ctl && !music_on) ask(base + (uint32_t)((uint64_t)(lba - t->lba + t->first) * size >> 11)); }
static void start(uint32_t from)
{
	disc_track *t = track_of(from); uint32_t s, e;
	play_from = from; playing = 1; music_real = 0; music_began = timer_us_gettime64();
	if (!t || t->ctl || !t->native || dtoc.entry[t->native - 1] == 0xFFFFFFFF) { music_real = 1; return; }      /* nothing to hear, but its time passes */
	s = TOC_LBA(dtoc.entry[t->native - 1]) + (from - t->lba);
	/* the tracks of a disc may have other gaps here than there: each is started by itself */
	e = play_to < t->lba + t->sectors ? play_to : t->lba + t->sectors;
	music_from = s; music_to = s + (e - from) - 1; want = -1; music_on = 1; music_new = 1; sem_signal(&wake);
}
void cd_play(uint32_t from, uint32_t to) { play_to = to; start(from); }
static void quiet(void) { if (music_on) { music_on = 0; music_new = 1; sem_signal(&wake); } }
void cd_stop(void) { playing = 0; quiet(); }
void cd_pause(int on)
{
	uint32_t at = play_from;
	if (on && playing == 1) { cd_playing(&at); if (!playing) return; held = at; playing = 2; quiet(); } else if (!on && playing == 2) start(held);
}
void cd_mute(int on) { spu_cdda_volume(on ? 0 : 15, on ? 0 : 15); }
int cd_playing(uint32_t *lba)
{
	uint32_t p = play_from; disc_track *t;
	if (!playing) return 0;
	if (playing == 2) { *lba = held; return 2; }
	if (music_real) p += (uint32_t)((timer_us_gettime64() - music_began) * 75 / 1000000);
	if (p >= play_to) { playing = 0; music_on = 0; return 0; }
	t = track_of(play_from);
	if (t && p >= t->lba + t->sectors) { start(p); }     /* on to the next track */
	*lba = p; return 1;
}
