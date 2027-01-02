/* The PS2 on the Dreamcast: start, choice of the program, memory with the MMU, files, controllers, menu, memory cards.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/mmu.h>
#include <dc/sq.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/flashrom.h>
#include <arch/timer.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"
#include "film.h"
#include "../../saturn/sys/pack.h"
#ifndef KEYS
#define KEYS ""
#endif
KOS_INIT_FLAGS(INIT_DEFAULT);

static int german;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GOLD  0xFFFFC040
#define BAR   0xFF304878

/* ---- messages */
static char note[80]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("PS2 %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 440, WHITE, note); }
void say(const char *f, ...) { va_list a; va_start(a, f); printf("PS2 "); vprintf(f, a); printf("\n"); va_end(a); }
static void stopped(const char *b) {
	printf("PS2 stop: %s\n", b); sound_pause(1); char l[2][53]; snprintf(l[0], 53, "%s", b); snprintf(l[1], 53, "%s", strlen(b) > 52 ? b + 52 : "");
	for (;;) { for (int i = 0; i < 2; i++) video_text(8, 200 + i * 28, WHITE, l[i]); video_again(); vid_waitvbl(); }
}
void fatal(const char *f, ...) { static char b[120]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); stopped(b); __builtin_unreachable(); }
void tty(const char *s, int n) {                    /* what the program says; the last line is shown if it ends */
#if defined STATS || defined TTY
	fwrite(s, 1, n, stdout);
#endif
	(void)s; (void)n;
}

/* ---- memory. The MMU puts pages of 64 KB where programs of the PS2 expect their memory, when they touch it for the first time. What has no page
 * is a device, or nothing: see jit_fault() */
#define PAGE 65536u
static u32 none[256]; u32 *page_top[256];            /* by bits 24 to 31, then 16 to 23 */
u32 mem_most;
extern u32 jit_fault_pc; int jit_is_code(u32 pc); extern u8 jit_fault_entry[]; int jit_start(void); int vujit_start(void);
extern struct { u32 blocks, bytes, flushes, faults, wide, interp, again, native; } jit_stats; static u32 zeros_skipped;
void jit_flush_icache(void *at, u32 n) { icache_sync_range((uintptr_t)at & ~31u, n + 64); }
void *jit_code_space(u32 n) { static u8 *p; if (!p) p = memalign(32, n); return p; }
static void __attribute__((noreturn)) out_of_memory(void) { pages_report(); fatal(T("The memory of the Dreamcast is not enough for this program.", "Der Speicher der Dreamcast reicht f\xFCr dieses Programm nicht.")); }
static void first_write(irq_t code, irq_context_t *c, void *data) { (void)code; (void)c; (void)data; page_written(*(volatile u32 *)0xFF00000C); }
static void no_memory(irq_t code, irq_context_t *c, void *data) {
	const u32 a = *(volatile u32 *)0xFF00000C; u32 *e = &page_top[a >> 24][a >> 16 & 255]; const int jit = jit_is_code(c->pc);
	if ((code == EXC_DTLB_MISS_READ || code == EXC_DTLB_MISS_WRITE) && (*e == WAITING || *e == AWAY || *e == ONDISC)) {
		if (jit && code == EXC_DTLB_MISS_WRITE && *e == WAITING) {       /* zeros into memory that is not there: it would be full of them anyway */
			const u16 i = *(u16 *)c->pc, k = i >> 12, f = i & 15; if ((k == 1 || (k == 2 && f < 3) || (k == 0 && f > 3 && f < 7)) && !c->r[i >> 4 & 15]) { c->pc += 2; zeros_skipped++; return; }
		}
		if (!page_comes(e, c)) c->pc = (u32)out_of_memory; return;
	}
	if (!jit) {
		dbgio_printf("PS2 crash %x at %08lx pr %08lx, address %08lx, program of the PS2 at %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)a, (unsigned long)cpu.pc);
		for (int i = 0; i < 16; i++) dbgio_printf(" r%d %08lx", i, (unsigned long)c->r[i]); dbgio_printf("\n");
		arch_exit();
	}
	jit_fault_pc = c->pc; c->pc = (u32)jit_fault_entry;
}
/* In place of KallistiOS's own (see the Makefile), which writes the two entries of its window for the store queues anew each time. After some ten thousands
 * of that Flycast sends all to the place before: the ends of the lists do not reach the PowerVR and the picture stands still. So only when it changes */
void __wrap_mmu_set_sq_addr(void *addr) {
	u32 to = ((u32)addr & 0x1FF00000) | 0x1FE; volatile u32 *d = (volatile u32 *)(0xF7000000 + 62 * 256);
	if (*d == to) return; d[0] = to; d[256 / 4] = to + 0x100000;
}
int sq_windows;
u32 *sq_open(u32 to) {
	if (!sq_windows) return sq_lock((void *)to);
	to &= 0x1FFFFFFF; return (u32 *)(to >= 0x10000000 ? 0xE0200000 | (to & 0xFFFE0) : to >= 0x04000000 ? 0xE0800000 | (to & 0x7FFFE0) : 0xE0400000 | (to & 0x1FFFE0));
}
void sq_close(void) { sq_wait(); if (!sq_windows) sq_unlock(); }
extern u8 tlb_code[], tlb_end[], tlb_other[]; extern u8 irq_vma_table[];
int mem_init(void) {
	for (int i = 0; i < 256; i++) page_top[i] = none;
#define TABLE(k) (page_table + (k) * 256)            /* in the order of first[] in pages.c */
	for (int k = 0; k < 4; k++) if (k != 1) for (int i = 0; i < 2; i++) page_top[k << 4 | i] = TABLE(i);      /* and the same without cache */
	page_top[VUMEM_AT >> 24] = TABLE(2); page_top[IOP_AT >> 24] = TABLE(3); page_top[GSMEM_AT >> 24] = TABLE(4); page_top[0x50] = TABLE(5); page_top[SPR_AT >> 24] = TABLE(6);
	if (!jit_code_space(1152 << 10)) return -1;
	if (!(mem_most = pages_init())) return -1;
	/* The emulator Flycast leaves the MMU out unless it finds this name of Windows CE at a certain place in the moment
	 * when the MMU is turned on. It is there for that moment only; for the console it means nothing. */
	static const u16 name[11] = { 'S', 'H', '-', '4', ' ', 'K', 'e', 'r', 'n', 'e', 'l' }; u16 *place = (u16 *)0x8C0110A8, was[11];
	int irq = irq_disable(); memcpy(was, place, sizeof was); memcpy(place, name, sizeof was);
	/* and it looks up missing pages in the tables of Windows CE: here are empty ones */
	static u32 nothing[512], groups[64]; for (int i = 0; i < 64; i++) groups[i] = (u32)nothing & 0x1FFFFFFF; *(volatile u32 *)0xFF000008 = (u32)groups & 0x1FFFFFFF;
	*(volatile u32 *)0xFF000010 = 4;                /* old entries of the TLB are void */
	mmu_init_basic();
	memcpy(place, was, sizeof was);
	mmu_page_map_static(0xE0200000, 0x10000000, PAGE_SIZE_1M, MMU_KERNEL_RDWR, false); for (u32 i = 0; i < 2; i++) mmu_page_map_static(0xE0400000 + (i << 20), 0x00800000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	for (u32 i = 0; i < 8; i++) mmu_page_map_static(0xE0800000 + (i << 20), 0x04000000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	sq_windows = 1;
	static const irq_t code[] = { EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE, EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_DTLB_PV_READ, EXC_DTLB_PV_WRITE };
	for (int i = 0; i < 6; i++) irq_set_handler(code[i], no_memory, NULL); irq_set_handler(EXC_INITIAL_PAGE_WRITE, first_write, NULL);
	/* the short way for pages that are only not in the TLB. Behind a nop KallistiOS has a jump to the routine that saves all registers */
	u8 *v = irq_vma_table + 0x400; const s16 jump = *(s16 *)(v + 2); const u32 save = (u32)v + 6 + ((s32)(s16)(jump << 4) >> 3); memcpy(v, tlb_code, tlb_end - tlb_code); *(u32 *)(v + (tlb_other - tlb_code)) = save; jit_flush_icache(v, 512);
	irq_restore(irq); return 0;
}
void mem_clear(void) { pages_back(); }

/* ---- time */
static u64 stood;                                   /* for so long the PS2 stood still: while a film was playing */
u64 now(void) { const u64 ns = timer_ns_gettime64() - stood; return (ns >> 16) * 19327 + ((ns & 65535) * 38654 >> 17); }      /* 294.912 MHz: 0.294912 x 65536 = 19327.35 */
void idle(u64 until) { for (;;) { const s64 t = (s64)(until - now()); if (t <= 0) return; if (t > EE_HZ / 400) thd_sleep(1); } }

/* ---- programs on the disc: PS2.LST has FOLDER|PROGRAM|TITLE for each */
#define GAMES 200
static struct Game { char folder[16], file[48], title[48]; } *game; static int games, chosen; static char root[32]; static int image = -1;      /* DISC.ISO in the folder: a disc of the PS2 as it is. -2: there is none */
static void look_for_games(void) {
	game = calloc(GAMES, sizeof *game); FILE *f = fopen("/cd/PS2.LST", "r"); char line[160];
	while (f && games < GAMES && fgets(line, sizeof line, f)) {
		char *b = strchr(line, '|'), *c = b ? strchr(b + 1, '|') : NULL; if (!c) continue; *b++ = 0; *c++ = 0; c[strcspn(c, "\r\n")] = 0;
		snprintf(game[games].folder, 16, "%s", line); snprintf(game[games].file, 48, "%s", b); snprintf(game[games++].title, 48, "%.44s", c);
	}
	if (f) fclose(f);
}

/* ---- memory cards of the PS2: its files are kept in memory, and go to a card of the Dreamcast as one file two seconds after the last change */
#define MFILES 64
static struct MFile { char name[64]; u8 *p; u32 n; } mfile[MFILES]; static int m_dirty;
static int m_find(const char *name) { for (int i = 0; i < MFILES; i++) if (mfile[i].name[0] && !strcasecmp(mfile[i].name, name)) return i; return -1; }
static int m_new(const char *name) { for (int i = 0; i < MFILES; i++) if (!mfile[i].name[0] && strlen(name) < 64) { strcpy(mfile[i].name, name); mfile[i].p = NULL; mfile[i].n = 0; m_dirty = 1; return i; } return -1; }
static u8 icon[512]; static const u16 icon_pal[4] = { 0x0000, 0xF24F, 0xF48F, 0xF8CF };
static void make_icon(void) { for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { int c = x > 6 && x < 25 && y > 2 && y < 29 ? y < 7 ? 3 : x > 10 && x < 21 && y > 9 && y < 22 ? 2 : 1 : 0; icon[y * 16 + x / 2] |= x & 1 ? c : c << 4; } }
static maple_device_t *card_with(const char *file, void **b, int *n) {
	maple_device_t *d, *first = NULL;
	for (int i = 0; (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)); i++) { if (!first) first = d; if (b && vmufs_read(d, file, b, n) >= 0 && *b) return d; }
	return first;
}
static void *card_load(const char *file, int *size) {
	void *b = NULL, *r = NULL; int n = 0; vmu_pkg_t p; card_with(file, &b, &n);
	if (b && !vmu_pkg_parse(b, n, &p) && (r = malloc(p.data_len + 1))) { memcpy(r, p.data, p.data_len); *size = p.data_len; }
	free(b); return r;
}
static int card_save(const char *file, const char *text, const void *data, int size) {      /* blocks that it takes, or -1 */
	static vmu_pkg_t p; void *old = NULL; u8 *b = NULL; int n = 0, r = -1; maple_device_t *d = card_with(file, &old, &n); free(old); if (!d) return -1;
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "PS2"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "PS2");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static const char *file_of(void) { static char f[16]; u32 h = 5381; for (const char *s = game[chosen].title; *s; s++) h = h * 33 + (u8)*s; snprintf(f, sizeof f, "P2%08lX", (unsigned long)h); return f; }
/* all of them in a row: name, size, content */
static void keep_load(void) {
	int n = 0; u8 *p = card_load(file_of(), &n); if (!p || n < 8) { free(p); return; } u32 all = *(u32 *)p; u8 *b = all < 1 << 20 ? malloc(all) : NULL;
	if (b && !unpack(p + 4, n - 4, b, all)) for (u32 a = 0; a + 68 <= all;) { int i = m_new((char *)b + a); u32 k = *(u32 *)(b + a + 64); if (i < 0 || a + 68 + k > all) break; mfile[i].p = malloc(k + 1); if (!mfile[i].p) break; memcpy(mfile[i].p, b + a + 68, k); mfile[i].n = k; a += (68 + k + 3) & ~3u; }
	free(b); free(p); m_dirty = 0;
}
static u8 *keep_b, *keep_z; static int keep_n; static volatile int keep_busy;
static void *keep_thread(void *a) {
	*(u32 *)keep_z = keep_n; int n = pack(keep_b, keep_n, keep_z + 4, keep_n + 1024), r = n ? card_save(file_of(), game[chosen].title, keep_z, n + 4) : -1; (void)a;
	if (r < 0) tell(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); else tell(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	free(keep_b); free(keep_z); keep_busy = 0; return NULL;
}
static void keep_frame(void) {
	static int quiet; if (m_dirty) { m_dirty = 0; quiet = 120; return; } if (!quiet || --quiet) return; if (keep_busy) { quiet = 20; return; }
	u32 all = 0; for (int i = 0; i < MFILES; i++) if (mfile[i].name[0]) all += (68 + mfile[i].n + 3) & ~3u; if (!all) return;
	keep_b = calloc(1, all); keep_z = malloc(all + 1028); if (!keep_b || !keep_z) { free(keep_b); free(keep_z); tell(T("Not enough memory to save", "Zu wenig Speicher zum Sichern")); return; }
	u32 a = 0; for (int i = 0; i < MFILES; i++) if (mfile[i].name[0]) { strcpy((char *)keep_b + a, mfile[i].name); *(u32 *)(keep_b + a + 64) = mfile[i].n; memcpy(keep_b + a + 68, mfile[i].p, mfile[i].n); a += (68 + mfile[i].n + 3) & ~3u; }
	keep_n = all; keep_busy = 1; thd_create(1, keep_thread, NULL);
}

/* ---- files: those of the program from the disc, and those of the memory cards */
#define OPEN 32
static struct { int fd, m; u32 at, size, have_at, have, base; u8 kind; } file[OPEN];      /* kind: 1 disc, 2 memory card */
static u8 *have; static int have_of = -1;           /* 32 KB of the file that was read last: programs like to read in small pieces */
#define HAVE 32768u
static void path_to(const char *name, char *o) { snprintf(o, 300, "%s/%s", root, name); char *e = o + strlen(o); while (e > o && e[-1] == '/') *--e = 0; }
/* Sectors of DISC.ISO, where they are in the file or not. What came, in bytes */
static void map_load(void) {
	static u32 *map; free(map); map = NULL; image_map(NULL, 0); char p[300]; path_to("DISC.MAP", p); const int fd = open(p, O_RDONLY); if (fd < 0) return;
	const int n = lseek(fd, 0, SEEK_END); lseek(fd, 0, SEEK_SET); if (n > 0 && n < 128 << 10 && (map = memalign(32, n + 31)) && read(fd, map, n) == n) image_map(map, n); close(fd);
}
static int image_read(int fd, u32 sector, u8 *to, u32 n) {
	u32 got = 0;
	while (n) {
		u32 k = (n + 2047) / 2048; const u32 at_ = image_at(sector, &k); if (!k) break; u32 b = k * 2048; if (b > n) b = n;
		if (at_ == ~0u) memset(to, 0, b); else { if (lseek(fd, at_ * 2048, SEEK_SET) < 0) break; const int r = read(fd, to, b); if (r <= 0) break; if ((u32)r < b) { got += r; break; } }
		got += b; to += b; n -= b; sector += k;
	}
	return got;
}
int ps2_open(const char *name, int flags) {
	int i = 1; while (i < OPEN && file[i].kind) i++; if (i == OPEN || (name[0] == '@' && name[1] == 'n')) return -1;
	if (name[0] == '@') {
		size_t l = strlen(name); int m = m_find(name); if (m < 0 && !(flags & FS_CREATE)) return -1; if (m < 0) m = m_new(name); if (m < 0 || name[l - 1] == '/') return -1;
		if (flags & FS_TRUNC) { mfile[m].n = 0; m_dirty = 1; } file[i].kind = 2; file[i].m = m; file[i].at = flags & FS_APPEND ? mfile[m].n : 0; return i;
	}
	if (flags & FS_WRITE && !(flags & FS_READ)) return -1; char p[300]; path_to(name, p); int fd = open(p, O_RDONLY); u32 on[6]; file[i].base = 0;
	if (fd < 0) {
		if (image == -2 || !strcmp(name, "DISC.ISO") || !find_on_disc(name, on)) return -1; while (i < OPEN && file[i].kind) i++; if (i == OPEN) return -1; file[i].base = 0;      /* the image may have taken the place */
		path_to("DISC.ISO", p); fd = open(p, O_RDONLY); if (fd < 0) return -1;
		file[i].kind = 1; file[i].fd = fd; file[i].at = 0; file[i].base = on[0]; file[i].size = on[1]; file[i].have = 0; return i;
	}
	 struct stat st; if (!fstat(fd, &st) && S_ISDIR(st.st_mode)) { close(fd); return -1; }
	file[i].kind = 1; file[i].fd = fd; file[i].at = 0; file[i].size = lseek(fd, 0, SEEK_END); file[i].have = 0; if (!strcmp(name, "DISC.ISO")) { map_load(); if (image_sectors()) file[i].size = image_sectors() > 0x1FFFFF ? ~2047u : image_sectors() * 2048; } return i;
}
static int disc_get(int f, u8 *to, u32 n) {         /* through a place without the MMU: the drive sends to addresses of its own */
	if (!have && !(have = memalign(32, HAVE))) return -1; u32 got = 0; if (file[f].at >= file[f].size) return 0; if (n > file[f].size - file[f].at) n = file[f].size - file[f].at;
	while (n) {
		if (have_of != f || file[f].at - file[f].have_at >= file[f].have) {
			file[f].have_at = file[f].at & ~2047u; have_of = f; int r; if (file[f].base || f == image) r = image_read(file[f].fd, file[f].base + file[f].have_at / 2048, have, HAVE); else { lseek(file[f].fd, file[f].have_at, SEEK_SET); r = read(file[f].fd, have, HAVE); } file[f].have = r < 0 ? 0 : r; if (file[f].at - file[f].have_at >= file[f].have) break;
		}
		u32 o = file[f].at - file[f].have_at, k = file[f].have - o; if (k > n) k = n; memcpy(to, have + o, k); to += k; n -= k; got += k; file[f].at += k;
	}
	return got;
}
static int disc_read(int f, u8 *to, u32 n) {        /* of an image it is known where it comes from */
	const u32 from = file[f].at; origin_before(to, n); const int r = disc_get(f, to, n); if (r > 0 && (file[f].base || f == image)) { origin_read(to, r, file[f].base + from / 2048, from % 2048); if (!(from % 2048)) film_look(file[f].base + from / 2048, r); } return r;
}
/* Called when a program is in the middle of anything, also of the functions above: has its own file and its own place for what does not begin with a sector */
int disc_part(u32 sector, u32 byte, u8 *to, u32 n) {
	static int fd = -1; static u8 part[8192] __attribute__((aligned(32))); if (fd < 0) { char p[300]; path_to("DISC.ISO", p); fd = open(p, O_RDONLY); if (fd < 0) return 0; }
	for (int k = 0; n; ) {
		const int whole = !byte && !((u32)to & 31) && n >= 2048; const u32 most = whole ? n & ~2047u : sizeof part; const int r = image_read(fd, sector, whole ? to : part, most); if (r < 2048) { if (++k == 4) return 0; continue; }
		u32 g = whole ? (u32)r & ~2047u : ((u32)r & ~2047u) - byte; if (g > n) g = n; if (!whole) memcpy(to, part + byte, g); to += g; n -= g; byte += g; sector += byte / 2048; byte %= 2048;
	}
	return 1;
}
u32 held(void);
/* ---- what film.c needs: a thread reads in advance */
#define AHEAD 4                                     /* pieces of 32 KB */
static struct { int fd; volatile int stop; u8 *ring; u32 n, want; volatile u32 in, out; kthread_t *t; u64 since; } film_ = { .fd = -1 };
static void *film_reads(void *a) {
	for (u32 left = film_.want; left && !film_.stop;) {
		if (film_.in - film_.out > (AHEAD - 1) * HAVE) { thd_sleep(5); continue; } const u32 n = left < HAVE ? left : HAVE; int r = 0;
		for (int k = 0; k < 4 && r <= 0; k++) r = read(film_.fd, film_.ring + film_.in % (AHEAD * HAVE), (n + 2047) & ~2047); if (r <= 0) break; if ((u32)r > n) r = n; if ((u32)r < n && r % 2048) break; film_.in += r; left -= r;
		if (r % HAVE && left) { lseek(film_.fd, 0, SEEK_CUR); break; }
	}
	film_.n = film_.in; film_.stop = 2; (void)a; return NULL;
}
u8 *film_begin(u32 at_, u32 n) {
	char p[300]; path_to("DISC.ISO", p); film_.fd = open(p, O_RDONLY); if (film_.fd < 0) return NULL; film_.since = timer_ns_gettime64(); sound_film(1); video_film(1); const int pages = (FILM_ROOM + AHEAD * HAVE) >> 16; u8 *room = pages_lend(pages);
	if (!room || lseek(film_.fd, at_ * 2048, SEEK_SET) < 0) { if (room) pages_returned(); close(film_.fd); sound_film(0); video_film(0); return NULL; }
	film_.ring = room + FILM_ROOM; film_.in = film_.out = film_.n = 0; film_.stop = 0; film_.want = n; film_.t = thd_create(0, film_reads, NULL); return room;
}
void film_end(void) {
	film_.stop |= 1; thd_join(film_.t, NULL); close(film_.fd); sound_film(0); video_film(0); pages_returned(); while (held() & (CONT_START | CONT_A)) thd_sleep(10); sound_pause(0); stood += timer_ns_gettime64() - film_.since;
}
int film_more(u8 *to, u32 n) {
	const u32 is = film_.in - film_.out; if (!is) return film_.stop && film_.in == film_.out ? -1 : 0; const u32 at_ = film_.out % (AHEAD * HAVE); if (n > is) n = is; if (n > AHEAD * HAVE - at_) n = AHEAD * HAVE - at_; memcpy(to, film_.ring + at_, n); film_.out += n; return n;
}
u64 film_us(void) { return timer_us_gettime64(); }
#ifdef PROFILE
static void profile(void);
#else
#define profile() ((void)0)
#endif
int film_wait(void) { profile(); static u32 was; const u32 h = held() & (CONT_START | CONT_A), now_ = h & ~was; was = h; thd_sleep(2); return now_ != 0; }

int ps2_read(int f, void *to, u32 n) {
	if (file[f].kind == 1) return disc_read(f, to, n);
	struct MFile *m = &mfile[file[f].m]; if (file[f].at >= m->n) return 0; if (n > m->n - file[f].at) n = m->n - file[f].at; memcpy(to, m->p + file[f].at, n); file[f].at += n; return n;
}
int ps2_write(int f, const void *s, u32 n) {
	if (file[f].kind != 2) return -1; struct MFile *m = &mfile[file[f].m]; const u32 end = file[f].at + n; if (end > 512 << 10) return -1;
	if (end > m->n) { u8 *p = realloc(m->p, end); if (!p) return -1; if (file[f].at > m->n) memset(p + m->n, 0, file[f].at - m->n); m->p = p; m->n = end; } memcpy(m->p + file[f].at, s, n); file[f].at = end; m_dirty = 1; return n;
}
int ps2_seek(int f, s32 to, int how) { s32 a = to + (how == 1 ? (s32)file[f].at : how == 2 ? (s32)(file[f].kind == 1 ? file[f].size : mfile[file[f].m].n) : 0); if (a < 0) a = 0; return file[f].at = a; }
void ps2_close(int f) { if (f <= 0 || f >= OPEN || !file[f].kind) return; if (file[f].kind == 1) close(file[f].fd); if (have_of == f) have_of = -1; file[f].kind = 0; }
int fs_list(const char *name, int i, FsEntry *e) {
	static DIR *d; static char last[300]; static int next; char p[300]; if (name[0] == '@' && name[1] == 'n') return -1;
	if (name[0] == '@') {                           /* names with the folder before them; a folder is there when something is in it */
		size_t l = strlen(name); while (l && name[l - 1] == '/') l--; if (l < 5) l = 4;
		for (int k = 0; k < MFILES; k++) {
			const char *q = mfile[k].name; if (!*q || strncasecmp(q, name, l) || q[l] != '/') continue; q += l + 1; const char *z = strchr(q, '/'); int n = z ? z - q : (int)strlen(q); if (!n) continue;
			int first = 1; if (z) for (int j = 0; j < k; j++) if (!strncasecmp(mfile[j].name, mfile[k].name, l + 2 + n)) first = 0; if (!first || i--) continue;
			snprintf(e->name, 64, "%.*s", n, q); e->size = mfile[k].n; e->folder = z != NULL; return 1;
		}
		return i && l > 4 ? 0 : l > 4 ? -1 : 0;
	}
	path_to(name, p); if (!d || strcmp(p, last) || i != next) { if (d) closedir(d); d = opendir(p); if (!d) return -1; strcpy(last, p); next = 0; for (int k = 0; k < i;) { struct dirent *x = readdir(d); if (!x) return 0; if (x->d_name[0] != '.') k++; } next = i; }
	struct dirent *x; do x = readdir(d); while (x && x->d_name[0] == '.'); if (!x) { closedir(d); d = NULL; return 0; } next++; snprintf(e->name, 64, "%s", x->d_name); strncat(p, "/", 299 - strlen(p)); strncat(p, x->d_name, 299 - strlen(p)); struct stat t; memset(&t, 0, sizeof t); stat(p, &t); e->folder = x->d_type == DT_DIR || S_ISDIR(t.st_mode); e->size = e->folder ? 0 : t.st_size; return 1;
}
int fs_sector(u32 sector, int n, void *to) { if (image == -1 && (image = ps2_open("DISC.ISO", FS_READ)) < 0) image = -2; if (image < 0) return 0; file[image].at = sector * 2048; return disc_read(image, to, n * 2048) == n * 2048; }

/* ---- settings */
static struct { char id[4]; u8 smooth, shoulders; } set = { "P2A1", 1, 0 };
static void set_load(void) { int n = 0; void *p = card_load("PS2SET", &n); if (p && n >= (int)sizeof set && !memcmp(p, "P2A1", 4)) memcpy(&set, p, sizeof set); free(p); set.shoulders %= 3; }
static void set_save(void) { card_save("PS2SET", T("Settings", "Einstellungen"), &set, sizeof set); }

/* ---- controllers: A cross, B circle, X square, Y triangle; the left shoulder with Start: Select; both with Start: the menu */
static cont_state_t *state_of(int player) { int k = 0; for (int p = 0; p < 4; p++) { maple_device_t *d = maple_enum_dev(p, 0); if (d && d->info.functions & MAPLE_FUNC_CONTROLLER && k++ == player) return maple_dev_status(d); } return NULL; }
u32 held(void) {
	cont_state_t *c = state_of(0); if (!c) return 0; u32 b = c->buttons; if (c->ltrig > 90) b |= 1 << 16; if (c->rtrig > 90) b |= 1 << 17;
	if (c->joyx < -64) b |= CONT_DPAD_LEFT; if (c->joyx > 64) b |= CONT_DPAD_RIGHT; if (c->joyy < -64) b |= CONT_DPAD_UP; if (c->joyy > 64) b |= CONT_DPAD_DOWN; return b;
}
static void scripted(void) {                        /* like host.c: "60:start 90:x" */
	static const struct { const char *n; u16 b; } key[] = { { "select", P_SELECT }, { "start", P_START }, { "up", P_UP }, { "right", P_RIGHT }, { "down", P_DOWN }, { "left", P_LEFT }, { "l1", P_L1 }, { "r1", P_R1 }, { "tri", P_TRIANGLE }, { "o", P_CIRCLE }, { "x", P_CROSS }, { "sq", P_SQUARE } };
	for (const char *k = KEYS; *k;) { char *e; int from = strtol(k, &e, 10); k = *e == ':' ? e + 1 : e; int m = strcspn(k, " "); if ((int)frames >= from && (int)frames < from + 8) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) pads[0].buttons |= key[j].b; k += m; while (*k == ' ') k++; }
}
static void read_pads(void) {
	for (int i = 0; i < 2; i++) {
		struct Pad *p = &pads[i]; cont_state_t *c = state_of(i); p->there = c || !i; p->buttons = 0; p->lx = p->ly = p->rx = p->ry = 128; if (!c) continue;
		const u32 h = c->buttons; const int l = c->ltrig > 60, r = c->rtrig > 60; u16 b = 0;
		if (h & CONT_A) b |= P_CROSS; if (h & CONT_B) b |= P_CIRCLE; if (h & CONT_X) b |= P_SQUARE; if (h & CONT_Y) b |= P_TRIANGLE;
		if (h & CONT_DPAD_UP) b |= P_UP; if (h & CONT_DPAD_DOWN) b |= P_DOWN; if (h & CONT_DPAD_LEFT) b |= P_LEFT; if (h & CONT_DPAD_RIGHT) b |= P_RIGHT;
		if (h & CONT_START) b |= l ? P_SELECT : P_START; else { if (l) b |= set.shoulders == 1 ? P_L2 : set.shoulders == 2 ? P_L1 | P_L2 : P_L1; if (r) b |= set.shoulders == 1 ? P_R2 : set.shoulders == 2 ? P_R1 | P_R2 : P_R1; }
		p->buttons = b; p->lx = c->joyx + 128; p->ly = c->joyy + 128;
	}
	if (KEYS[0]) scripted();
}

/* ---- menus */
static void wait_release(void) { while (held() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static u32 again_key(void) { static u32 last; static int n; u32 b = held(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
static void choose(void) {
	if (games == 1) { chosen = 0; return; }
	for (again_key(); ; ) {
		int top = chosen - 6; if (top > games - 13) top = games - 13; if (top < 0) top = 0;
		video_text(60, 24, GOLD, "PS2"); video_text(120, 24, GREY, games ? T("Choose a program", "Programm ausw\xE4hlen") : T("There is no program on this disc", "Auf dieser Disc ist kein Programm"));
		for (int i = 0; i < 13 && top + i < games; i++) { int y = 66 + i * 28; if (top + i == chosen) video_box(48, y - 2, 544, 28, BAR); video_text(60, y, top + i == chosen ? WHITE : GREY, game[top + i].title); }
		if (games) { char v[40]; sprintf(v, "%d / %d", chosen + 1, games); video_text(60, 440, GREY, v); video_text(300, 440, GREY, T("A or Start: play", "A oder Start: starten")); }
		video_again(); u32 b = again_key(); if (!games) continue;
		if (b & CONT_DPAD_DOWN) chosen = (chosen + 1) % games; if (b & CONT_DPAD_UP) chosen = (chosen + games - 1) % games;
		if (b & CONT_DPAD_RIGHT) chosen = chosen + 13 < games ? chosen + 13 : games - 1; if (b & CONT_DPAD_LEFT) chosen = chosen > 13 ? chosen - 13 : 0;
		if (b & (CONT_A | CONT_START)) break;
	}
	wait_release();
}
static void __attribute__((noreturn)) again(void) { while (keep_busy) thd_sleep(20); sound_pause(1); sq_windows = 0; mmu_shutdown_basic(); arch_reboot(); }      /* the console starts anew from the disc */
static void menu(void) {
	enum { GO, SHOULDERS, LOOK, BACK, ITEMS }; int at_ = 0, change = 0, leave = 0; sound_pause(1); wait_release(); again_key();
	while (!leave) {
		video_text(60, 34, GOLD, "PS2"); video_text(120, 34, GREY, game[chosen].title);
		for (int i = 0, y = 90; i < ITEMS; i++, y += 36) {
			const char *n = "", *v = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SHOULDERS: n = T("Shoulders", "Schultern"); v = set.shoulders == 1 ? "L2 R2" : set.shoulders == 2 ? "L1+L2 R1+R2" : "L1 R1"; break;
			case LOOK: n = T("Textures", "Texturen"); v = set.smooth ? T("As on the PS2", "Wie an der PS2") : T("Sharp dots", "Scharfe Punkte"); break;
			case BACK: n = games > 1 ? T("Another program", "Anderes Programm") : T("Start again", "Neu starten"); break;
			}
			if (i == at_) video_box(48, y - 4, 544, 32, BAR); video_text(60, y, i == at_ ? WHITE : GREY, n); video_text(290, y, i == at_ ? GOLD : GREY, v);
		}
		video_text(60, 270, GREY, T("Left shoulder and Start: Select", "Linke Schultertaste und Start: Select")); show_note(); video_again(); u32 b = again_key(); int ok = b & (CONT_A | CONT_DPAD_LEFT | CONT_DPAD_RIGHT);
		if (b & CONT_DPAD_DOWN) at_ = (at_ + 1) % ITEMS; if (b & CONT_DPAD_UP) at_ = (at_ + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) leave = 1; if (!ok) continue;
		switch (at_) { case GO: if (b & CONT_A) leave = 1; break; case SHOULDERS: set.shoulders = (set.shoulders + (b & CONT_DPAD_LEFT ? 2 : 1)) % 3; change = 1; break; case LOOK: set.smooth ^= 1; change = 1; break; case BACK: if (b & CONT_A) again(); }
	}
	if (change) set_save(); video_smooth = set.smooth; wait_release(); sound_pause(0);
}
#ifdef PROFILE
/* PROFILE=n: where the SH-4 is, 2000 times a second, in the 300 pictures before n. PROFILE=-n: from second n on, for ten seconds. tests/profile.py reads it */
extern u32 op_count[192]; static u16 hits[0x4000]; static int sampling; u32 jit_where(u32); static u32 in_jit, samples, in_other; static struct { u32 pc, n; } guest[2048];
static void sample(irq_t c, irq_context_t *x, void *a) { timer_clear(TMU1); samples++; u32 p = x->pc & 0x1FFFFFFF; if (jit_is_code(x->pc)) { in_jit++; const u32 w = jit_where(x->pc); for (u32 h = w * 0x9E3779B1u >> 21, k = 0; k < 8; k++, h = (h + 1) & 2047) if (!guest[h].n || guest[h].pc == w) { guest[h].pc = w; guest[h].n++; break; } } else if (p >= 0x0C010000 && p < 0x0C110000) {
		const u32 m = (u32)memcpy & 0x1FFFFFFF; if (p >= m && p < m + 0x300) { const u32 w = x->pr | 1u << 30; for (u32 h = w * 0x9E3779B1u >> 21, k = 0; k < 8; k++, h = (h + 1) & 2047) if (!guest[h].n || guest[h].pc == w) { guest[h].pc = w; guest[h].n++; break; } }      /* who copies so much */
		hits[(p - 0x0C010000) >> 6]++; } else in_other++; }
static void profile(void) {
	static u64 born; const u64 t = timer_ms_gettime64(); if (!born) born = t; const int at = PROFILE < 0 ? (int)((t - born) / 1000) : (int)frames, to = PROFILE < 0 ? 10 - (PROFILE) : PROFILE, from = PROFILE < 0 ? -(PROFILE) : PROFILE - 300;
	if (at >= from && !sampling) { sampling = 1; memset(op_count, 0, sizeof op_count); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 2000, 1); timer_start(TMU1); }
	if (at >= to && sampling == 1) { sampling = 2; timer_stop(TMU1); for (int i = 0; i < 192; i++) if (op_count[i] > 2000) printf("PROF op %d %lu\n", i, (unsigned long)op_count[i]); printf("PROF %lu samples, translated %lu, other %lu\n", (unsigned long)samples, (unsigned long)in_jit, (unsigned long)in_other); for (int i = 0; i < 0x4000; i++) if (hits[i] > samples / 3000) printf("PROF %08x %u\n", 0x8C010000 + i * 64, hits[i]); for (int i = 0; i < 2048; i++) if (guest[i].n > samples / 400) printf("PROG %08lx %lu\n", (unsigned long)guest[i].pc, (unsigned long)guest[i].n); }
}
#endif
#ifdef STATS
/* when the main loop has stood still for ten seconds: where */
static volatile u32 still;
static void look_still(u32 code, void *data) {
	(void)code; (void)data; if (++still % 600) return; const irq_context_t *c = irq_get_context(); const u32 *s = (const u32 *)c->r[15];
	dbgio_printf("PS2 still: pc %08lx pr %08lx sr %08lx, program at %08lx, picture %lu; stack", (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)c->sr, (unsigned long)cpu.pc, (unsigned long)frames);
	for (int i = 0, n = 0; i < 300 && n < 24 && (u32)(s + i) < 0x8D000000; i++) if (s[i] >= 0x8C010000 && s[i] < 0x8C090000) { dbgio_printf(" %08lx", (unsigned long)s[i]); n++; } dbgio_printf("\n");
}
#endif
int main(int argc, char **argv) {
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD);
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565); make_icon(); if (video_init() || sound_init()) { printf("PS2 no memory\n"); return 1; }
	set_load(); video_smooth = set.smooth; look_for_games(); choose();
	snprintf(root, sizeof root, "/cd/%s", game[chosen].folder); keep_load();
	if (mem_init() || !jit_start() || !vujit_start()) fatal("no memory");
	say("%s: %lu KB for the program", game[chosen].title, (unsigned long)mem_most >> 10);
	if (machine_boot(game[chosen].file)) fatal(T("This program cannot be loaded", "Dieses Programm ist nicht lesbar"));
#ifdef STATS
	vblank_handler_add(look_still, NULL);
#endif
	pads[0].there = 1; u64 second = timer_us_gettime64(); u32 of = frames;
	while (!machine_over) {
		const u32 h = held(); if (h >> 16 == 3 && h & CONT_START) { menu(); continue; }
		sound_watch(); read_pads(); machine_frame(); keep_frame(); show_note(); pages_watch(frames % 60 == 0);
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		still = 0; if (timer_us_gettime64() - second >= 2000000) {
			static struct Stats was; static __typeof__(jit_stats) jwas; static struct Video vwas; u64 t = timer_us_gettime64(); u32 ms = (u32)(t - second) / 1000;
			printf("PS2 %lu: %lu ms, %lu vblanks, shown %lu, send %lu wait %lu ms, %lu corners %lu K texels lost %lu, prims %lu tex %lu kept %lu K vu %lu (%lu K ops) sys %lu, blocks %lu (%lu KB) again %lu flushes %lu faults %lu interpreted %lu wide %lu, sound late %lu voices %lu, memory %lu KB (%lu pages put aside, %lu back, %lu left to the disc, %lu read again), zeros %lu, pc %08lx\n",
			       (unsigned long)frames, (unsigned long)ms, (unsigned long)(frames - of), (unsigned long)(video_stats.shown - vwas.shown), (unsigned long)(video_stats.us_send - vwas.us_send) / 1000, (unsigned long)(video_stats.us_wait - vwas.us_wait) / 1000, (unsigned long)(video_stats.corners - vwas.corners), (unsigned long)(video_stats.texels - vwas.texels) >> 10, (unsigned long)video_stats.lost,
			       (unsigned long)(stats.prims - was.prims), (unsigned long)(stats.tex - was.tex), (unsigned long)(stats.kept - was.kept) >> 10, (unsigned long)(stats.vu_runs - was.vu_runs), (unsigned long)(stats.vu_ops - was.vu_ops) / 1000, (unsigned long)(stats.sys - was.sys), (unsigned long)(jit_stats.blocks - jwas.blocks), (unsigned long)jit_stats.bytes >> 10, (unsigned long)jit_stats.again, (unsigned long)jit_stats.flushes,
			       (unsigned long)(jit_stats.faults - jwas.faults), (unsigned long)(jit_stats.interp - jwas.interp), (unsigned long)(jit_stats.wide - jwas.wide), (unsigned long)sound_stats.late, (unsigned long)sound_stats.voices, (unsigned long)pages_taken() >> 10, (unsigned long)pages_stats.out, (unsigned long)pages_stats.in, (unsigned long)pages_stats.dropped, (unsigned long)pages_stats.disc, (unsigned long)zeros_skipped, (unsigned long)cpu.pc);
			was = stats; jwas = jit_stats; vwas = video_stats; second = t; of = frames;
		}
#endif
	}
	sound_pause(1); tell(T("The program has ended", "Das Programm ist zu Ende")); for (u64 t = timer_ms_gettime64() + 2500; timer_ms_gettime64() < t;) { show_note(); video_again(); } (void)second; (void)of; again();
}
