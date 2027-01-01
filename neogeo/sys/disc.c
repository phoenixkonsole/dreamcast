/* The disc: a cartridge is one file, in pages of 32 KB. As many of them as fit are in memory, the others are fetched by a thread
 * when somebody asks; the game never waits. The disc of a Neo Geo CD is a file with its sectors, its music are tracks of this disc.
 *
 * Head of a file, 2048 bytes: "NGO1", kind (1 cartridge, 2 disc), NGH, how letters change their bank, then for the parts P S M V1 V2
 * and the packed graphics: where (page) and bytes; number of tiles, blocks, where their table and the list of empty tiles is; title;
 * bits of the codes, if the graphics are in the small form (small.c).
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <kos.h>
#include <dc/cdrom.h>
#include <dc/fs_iso9660.h>
#include <stdlib.h>
#include "dc.h"
#include "small.h"
typedef struct { char id[4]; u32 kind, ngh, fix_kind; struct { u32 page, bytes; } part[6]; u32 tiles, blocks, table, empty; u32 pages; u8 music[100]; char title[48]; u8 codes[SMALL_CODES]; } Head;
static union { Head h; u8 b[2048]; } head __attribute__((aligned(32)));
static mutex_t busy = MUTEX_INITIALIZER; static semaphore_t work;
u32 disc_reads, disc_waits, block_count, *block_at; u8 *tile_empty; int block_small;
static u8 *room; static u32 rooms; static u16 *page_in, *room_of; static u32 *used, now;      /* page_in: of a place; room_of: place of a page */
static u8 *several; enum { RUN = 4 };      /* pages that are read at once */
static volatile int asked[64]; static volatile u32 ask_in, ask_out; static volatile int music_do, music_track, music_loop;
enum { MUSIC_PLAY = 1, MUSIC_PAUSE, MUSIC_GO };

static u32 file_at;                                /* its first sector */
/* Sector by sector and not with the files of KallistiOS: those leave the drive in the middle of a long read, and it plays no music then */
static int sectors(void *to, u32 at, u32 n) {
	int r = 0; for (int t = 0; t < 5; t++) { if (!(r = cdrom_read_sectors_ex(to, at, n, !((u32)to & 31)))) return 0; thd_sleep(30); } return r;
}
static int read_at(u32 at, void *to, u32 n) {      /* at: of a sector */
	static u8 rest[2048] __attribute__((aligned(32))); int r = 0; u32 s = file_at + at / 2048; u8 *p = to;
	mutex_lock(&busy);
	for (u32 k; !r && n >= 2048; n -= k * 2048, p += k * 2048, s += k) { k = n / 2048 > 32 ? 32 : n / 2048; r = sectors(p, s, k); }
	if (!r && n && !(r = sectors(rest, s, 1))) memcpy(p, rest, n);
	mutex_unlock(&busy); return r;
}
/* where a file in the main folder of a disc begins, 0: there is none */
static u32 find_file(const char *name, char *title) {
	static u8 b[2048] __attribute__((aligned(32))); static cd_toc_t toc; int s, t, n = strlen(name); if (cdrom_get_status(&s, &t) < 0 || t == CD_CDDA || cdrom_read_toc(&toc, t == CD_GDROM)) return 0;
	int i = t == CD_GDROM ? 2 : 98; while (i >= 0 && (toc.entry[i] == 0xFFFFFFFF || TOC_CTRL(toc.entry[i]) != 4)) i--; if (i < 0) return 0;
	u32 dir, size; if (sectors(b, TOC_LBA(toc.entry[i]) + 16, 1) || memcmp(b + 1, "CD001", 5)) return 0;
	memcpy(&dir, b + 158, 4); memcpy(&size, b + 166, 4); if (title) { snprintf(title, 40, "Neo Geo CD: %.24s", b + 40); for (int k = strlen(title) - 1; k > 0 && title[k] == ' '; k--) title[k] = 0; }
	for (u32 k = 0; k < (size + 2047) / 2048 && k < 32; k++) { if (sectors(b, dir + 150 + k, 1)) return 0; for (u8 *p = b; p < b + 2048 && *p; p += *p) if (p[32] >= n && !strncasecmp((char *)p + 33, name, n)) { u32 at; memcpy(&at, p + 2, 4); return at + 150; } }
	return 0;
}
static int music_place(int track, u32 *from, u32 *to) {      /* by sectors: by tracks it does not work everywhere */
	static cd_toc_t toc; int s, type; if (cdrom_get_status(&s, &type) < 0 || cdrom_read_toc(&toc, type == CD_GDROM) || track < 1 || track > 99 || toc.entry[track - 1] == 0xFFFFFFFF) return -1;
	*from = TOC_LBA(toc.entry[track - 1]); *to = (track < 99 && toc.entry[track] != 0xFFFFFFFF ? TOC_LBA(toc.entry[track]) : TOC_LBA(toc.leadout_sector)) - 1; return *to <= *from;
}
static void *drive(void *a) {
	for (;;) {
		sem_wait(&work);
		if (music_do) {
			int m = music_do; music_do = 0; mutex_lock(&busy);
			if (m == MUSIC_PLAY) { u32 from, to; if (!music_place(music_track, &from, &to)) { int r = cdrom_cdda_play(from, to, music_loop ? 15 : 0, CDDA_SECTORS); neo_say("music %d: %lu to %lu, %d\n", music_track, (unsigned long)from, (unsigned long)to, r); } } else if (m == MUSIC_PAUSE) cdrom_cdda_pause(); else cdrom_cdda_resume();
			mutex_unlock(&busy);
		}
		while (ask_out != ask_in && !music_do && room) {
			/* the page and, as the drive is just there, up to three behind it, where something old can go for them */
			static int head_at; u32 first = ask_out; for (u32 i = ask_out, in = ask_in, far = ~0u; i != in; i++) { u32 d = (u32)(asked[i & 63] - head_at) & 0xFFFF; if (d < far) { far = d; first = i; } }      /* the way of the head stays short */
			int p = asked[first & 63]; asked[first & 63] = asked[ask_out & 63]; asked[ask_out & 63] = p; for (int k = 0; k < RUN && p + k < (int)head.h.pages; ) {
				int q = p + k, n = 0; u32 place[RUN]; if (room_of[q] != (k ? 0xFFFF : 0xFFFE)) break;
				/* what has been asked for and lies together is one read: each costs the time until the next picture or a turn of the disc */
				while (n < RUN - k && q + n < (int)head.h.pages && room_of[q + n] == (k ? 0xFFFF : 0xFFFE)) {
					u32 best = 0, old = ~0u; for (u32 i = 0; i < rooms; i++) if (used[i] < old) { old = used[i]; best = i; }
					if (old == ~0u || (k && (old + 600 > now || ask_in - ask_out > 1))) break;
					int irq = irq_disable(); if (page_in[best] != 0xFFFF) room_of[page_in[best]] = 0xFFFF; page_in[best] = 0xFFFF; used[best] = ~0u; irq_restore(irq); place[n++] = best;
				}
				if (!n) break;
				if (n > 1) { read_at(q * PAGE, several, n * PAGE); for (int i = 0; i < n; i++) memcpy(room + place[i] * PAGE, several + i * PAGE, PAGE); } else read_at(q * PAGE, room + place[0] * PAGE, PAGE);
				disc_reads += n; head_at = q + n;
				for (int i = 0; i < n; i++) { page_in[place[i]] = q + i; used[place[i]] = now + 30; room_of[q + i] = place[i]; }
				k += n;
			}
			ask_out++;
		}
	}
	return NULL;
}
const u8 *disc_page(u32 n) {
	if (n >= head.h.pages) return NULL;
	u32 r = room_of[n]; if (r < 0xFFFE) { if (used[r] < now) used[r] = now; return room + r * PAGE; }
	if (r == 0xFFFF && ask_in - ask_out < 60) { room_of[n] = 0xFFFE; asked[ask_in & 63] = n; ask_in++; disc_waits++; sem_signal(&work); }
	return NULL;
}
void disc_frame(void) { now++; }
int disc_pending(void) { return ask_in - ask_out; }
const u8 *pcm_part(int which, u32 at) {
	static u8 none[PAGE]; if (!none[0]) memset(none, 0x80, PAGE);
	if (at >= neo.pcm_size[which]) return none; if (neo.cd) return neo.pcm[which] + at;
	const u32 n = head.h.part[3 + which].page + at / PAGE; const u8 *p = disc_page(n); if (p && at + PAGE < neo.pcm_size[which]) disc_page(n + 1);      /* a long one goes on there */
	return p;
}
int disc_init(void) {
	sem_init(&work, 0); kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive" };
	return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int disc_open(const char *name) {
	if (!(file_at = find_file(name, NULL)) || read_at(0, &head, 2048) || memcmp(head.h.id, "NGO1", 4)) return -1;
	neo.cd = head.h.kind == 2; neo.ngh = head.h.ngh; neo.fix_kind = head.h.fix_kind; memcpy(neo.title, head.h.title, 48); neo.title[47] = 0;
	return 0;
}
/* everything the machine needs; at the end what is left of the memory is filled with samples and graphics */
#define PART(i) head.h.part[i]
int disc_load(void) {
		if (neo.cd) {
		neo.fix = calloc(1, neo.fix_size = 0x20000); neo.z80 = calloc(1, neo.z80_size = 0x10000); u8 *p = memalign(32, 0x100000); if (!neo.fix || !neo.z80 || !p) return -1;
		memset(p, 0, 0x100000); neo.pcm[0] = neo.pcm[1] = p; neo.pcm_size[0] = neo.pcm_size[1] = 0x100000; neo.tiles = 0x8000; return 0;
	}
	u32 n = PART(0).bytes, first = n > 0x100000 ? 0x100000 : n, all = 0, done = 0; for (int i = 0; i < 6; i++) all += PART(i).bytes;
	if (read_at(PART(0).page * PAGE, neo.ram, first)) return -1; done += first; loading(done, all);
	if (n > first) { neo.prog_size = n - first; if (!(neo.prog = memalign(32, neo.prog_size)) || read_at(PART(0).page * PAGE + first, neo.prog, n - first)) return -1; done += n - first; }
	/* between the RAM at 0x100000 and the end of these 2 MB there is nothing: room for the letters and the program for the sound */
	u8 *gap = neo.ram + 0x110000, *end = neo.ram + RAM_SIZE; u8 **to[2] = { &neo.fix, &neo.z80 }; u32 *size[2] = { &neo.fix_size, &neo.z80_size };
	for (int i = 0; i < 2; i++) {
		u32 b = (PART(1 + i).bytes + 31) & ~31u; u8 *p = gap; if (gap + b <= end) gap += b; else p = memalign(32, b); if (!p) return -1;
		if (read_at(PART(1 + i).page * PAGE, p, PART(1 + i).bytes)) return -1; *to[i] = p; *size[i] = PART(1 + i).bytes; done += b; loading(done, all);
	}
	neo.pcm_size[0] = PART(3).bytes; neo.pcm_size[1] = PART(4).bytes; if (!neo.pcm_size[1]) { head.h.part[4] = head.h.part[3]; neo.pcm_size[1] = neo.pcm_size[0]; }
	block_small = head.h.codes[0] && !small_codes(head.h.codes); if (head.h.codes[0] && !block_small) return -1;
	neo.tiles = head.h.tiles; block_count = head.h.blocks; block_at = memalign(32, (block_count + 1) * 4 + 31); tile_empty = memalign(32, neo.tiles / 8 + 32); if (!block_at || !tile_empty) return -1;
	if (read_at(head.h.table * PAGE, block_at, (block_count + 1) * 4) || read_at(head.h.empty * PAGE, tile_empty, neo.tiles / 8)) return -1;
	return 0;
}
void disc_end(void) {                               /* the memory of a game is free again */
	while (ask_out != ask_in) thd_sleep(5);
	u8 *gap = neo.ram, *end = gap + RAM_SIZE; if (neo.fix < gap || neo.fix >= end) free(neo.fix); if (neo.z80 < gap || neo.z80 >= end) free(neo.z80); if (neo.cd) free((void *)neo.pcm[0]);
	free(neo.prog); free(block_at); free(tile_empty); free(room); free(several); several = NULL; free(room_of); free(page_in); free(used); neo.fix = neo.z80 = neo.prog = room = tile_empty = NULL; neo.pcm[0] = NULL; block_at = used = NULL; room_of = page_in = NULL; block_count = 0;
}
/* ---- change of the disc */
int disc_drive(void) { int s, t; if (cdrom_get_status(&s, &t) < 0) return 2; return s == CD_STATUS_OPEN ? 1 : s == CD_STATUS_NO_DISC || s == CD_STATUS_BUSY || s == CD_STATUS_SEEKING || s == CD_STATUS_SCANNING ? 2 : 0; }
void disc_changed(void) { mutex_lock(&busy); cdrom_reinit(); iso_reset(); mutex_unlock(&busy); }
static u32 original_at;
int disc_original(char *title) {                    /* does a Neo Geo CD lie in the drive itself? */
	static cd_toc_t toc; int s, t; if (cdrom_get_status(&s, &t) < 0 || t == CD_GDROM || cdrom_read_toc(&toc, false) || TOC_CTRL(toc.entry[0]) != 4 || !find_file("IPL.TXT", title)) return 0;
	original_at = TOC_LBA(toc.entry[0]); return 1;
}
int disc_open_original(void) { file_at = original_at - 1; memset(&head, 0, sizeof head); head.h.kind = 2; neo.cd = 1; neo.ngh = 0; neo.fix_kind = 0; for (int i = 0; i < 100; i++) head.h.music[i] = i; return 0; }
int disc_fill(u32 keep) {                           /* keep: bytes that others still want */
	if (neo.cd) return 0;
	u32 from = PART(3).page, pages = head.h.pages - from; room_of = malloc(head.h.pages * 2); if (!room_of) return -1; memset(room_of, 255, head.h.pages * 2);
	void *volatile spare = malloc(keep); several = memalign(32, RUN * PAGE); for (rooms = pages; rooms && !(room = memalign(32, rooms * PAGE)); rooms -= rooms > 64 ? 8 : 1) ; free(spare); if (rooms == pages) { free(several); several = NULL; } else if (!several) return -1;
	page_in = malloc(rooms * 2 + 2); used = calloc(rooms + 1, 4); if ((!rooms && pages) || !page_in || !used) return -1; memset(page_in, 255, rooms * 2);
	printf("NEO memory: %lu of %lu pages\n", (unsigned long)rooms, (unsigned long)pages);
	/* If not everything fits: samples up to a third, or what the graphics leave. Places that nobody has used yet go first, from the end of the part
	 * that is not there as a whole */
	const u32 sounds = PART(5).page - from, pictures = pages - sounds; u32 s = sounds;
	if (rooms < pages && s > rooms / 3) { s = rooms > pictures ? rooms - pictures : 0; if (s < rooms / 3) s = rooms / 3; if (s > sounds) s = sounds; }
	now = 2000; for (u32 i = 0; i < rooms; i++) used[i] = s < sounds ? (i < s ? s - i : 1 + s + rooms - i) : i < s ? 1 + rooms : rooms - i;
	for (u32 i = 0, k; i < rooms; i += k) {
		k = rooms - i < 4 ? rooms - i : 4; if (i < s && k > s - i) k = s - i; const u32 at = i < s ? from + i : PART(5).page + i - s;
		if (read_at(at * PAGE, room + i * PAGE, k * PAGE)) return -1;
		for (u32 q = 0; q < k; q++) { page_in[i + q] = at + q; room_of[at + q] = i + q; }
		loading(i + k, rooms);
	}
	return 0;
}
int disc_read(u32 s, void *to, u32 n) { loading(0, 0); return read_at(2048 + s * 2048, to, n * 2048); }

/* ---- music */
static void music(int what) { music_do = what; sem_signal(&work); }
void cdda_play(int track, int loop) { int t = track < 100 ? head.h.music[track] : 0; if (!t) return; music_track = t; music_loop = loop; music(MUSIC_PLAY); }
void cdda_pause(void) { music(MUSIC_PAUSE); }
void cdda_resume(void) { music(MUSIC_GO); }
