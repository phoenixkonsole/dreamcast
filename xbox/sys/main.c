/* The Xbox on the Dreamcast: start, choice of the game, controllers, menu.
 *
 * For tests: KEYS="500:start 900-2000:a+up" presses buttons, by the milliseconds since the program began; STATS=1 prints what a second costs.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/flashrom.h>
#include <arch/timer.h>
#include <dc/cdrom.h>
#include <dirent.h>
#include <errno.h>
#include <malloc.h>
#include <stdlib.h>
#include "dc.h"
#include "jit.h"
#include "nv2a.h"
#include "draw.h"
#ifndef KEYS
#define KEYS ""
#endif
KOS_INIT_FLAGS(INIT_DEFAULT);
#ifndef VERBOSE
#define VERBOSE 0
#endif
static int german; int verbose = VERBOSE;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GREEN 0xFF90E040
void krnl_set_time(u64 t); void gpu_tick(void); int gpu_open(void); void gpu_finish(void); u32 nv_screen(void);

void say(const char *f, ...) { va_list a; va_start(a, f); printf("XBOX "); vprintf(f, a); va_end(a); }
static void stop_here(const char *b) {
	printf("XBOX stop: %s\n", b); sound_pause(1); vid_set_mode(DM_640x480, PM_RGB565);
	for (;;) { video_text(320 - video_text_width(b) / 2, 200, WHITE, b); const char *m = T("Start: back to the beginning", "Start: zur\xFC""ck zum Anfang"); video_text(320 - video_text_width(m) / 2, 250, GREY, m); video_again(); maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? maple_dev_status(d) : NULL; if (c && c->buttons & CONT_START) arch_reboot(); }
}
void fatal(const char *f, ...) { static char b[120]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); stop_here(b); __builtin_unreachable(); }
void die(const char *f, ...) { static char b[120]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); stop_here(b); __builtin_unreachable(); }

/* ---- games: GAMEnnn.XIS are images of discs, GAMES.LST has their titles */
#define GAMES 100
static struct Game { char file[24], title[48]; } game[GAMES]; static int games, chosen; static file_t disc = -1; static u32 disc_reads;
static void look_for_games(void) {
	DIR *d = opendir("/cd"); struct dirent *e;
	while (d && games < GAMES && (e = readdir(d))) { const char *p = strrchr(e->d_name, '.'); if (!p || strcasecmp(p, ".xis") || strlen(e->d_name) > 23) continue; strcpy(game[games].file, e->d_name); snprintf(game[games].title, 48, "%.*s", (int)(p - e->d_name), e->d_name); games++; }
	if (d) closedir(d); FILE *f = fopen("/cd/games.lst", "r"); char line[128];
	while (f && fgets(line, sizeof line, f)) { char *b = strchr(line, '|'); if (!b) continue; *b++ = 0; b[strcspn(b, "\r\n")] = 0; for (int i = 0; i < games; i++) if (!strcasecmp(game[i].file, line)) snprintf(game[i].title, 48, "%.40s", b); }
	if (f) fclose(f);
	for (int i = 1; i < games; i++) for (int k = i; k && strcasecmp(game[k].title, game[k - 1].title) < 0; k--) { struct Game t = game[k]; game[k] = game[k - 1]; game[k - 1] = t; }
}
/* Whole sectors into an aligned place. The drive may say that all went well although nothing came: KallistiOS reports that for a stream that has ended. So each sector gets a mark
 * first, and where one is still there, nothing was read. Each attempt has other marks, for one of them may be what is really on the disc */
static int sectors(off_t at, u8 *to, u32 n) {
	static u32 mark = 0xD15C0001; mark += 0x01010101; for (u32 o = 0; o + 2048 <= n; o += 2048) *(u32 *)(to + o + 2044) = mark; dcache_purge_range((uintptr_t)to, n);
	if (fs_seek(disc, at, SEEK_SET) != at) return -2; int r;
#ifdef FAILS                                        /* for tests: now and then nothing comes */
	static int count; if (++count % FAILS == 0) r = n; else
#endif
	r = (int)fs_read(disc, to, n); for (int o = 0; o + 2048 <= r; o += 2048) if (*(u32 *)(to + o + 2044) == mark) return -3; return r;
}
int disc_read(u64 at, void *to_, u32 n) {
	static u8 between[8192] __attribute__((aligned(32))); u8 *to = to_; disc_reads++; u32 have = 0; int bad = 0;
	while (have < n) {                              /* a disc may fail now and then */
		u32 rest = n - have, off = (u32)(at + have) & 2047, k; int r, direct = !off && rest >= 2048 && !((u32)(to + have) & 31);
		if (direct) r = sectors(at + have, to + have, rest & ~2047u); else { k = (off + rest + 2047) & ~2047u; if (k > sizeof between) k = sizeof between; r = sectors(at + have - off, between, k); if (r > 0) { r = r > (int)off ? r - (int)off : 0; if (r > (int)rest) r = rest; memcpy(to + have, between + off, r); } }
		if (r > 0) { have += r; continue; } if (!r) break;
		static int told; if (told++ < 12) say("the disc failed: %d, %u bytes at %08lx, errno %d\n", r, (unsigned)rest, (unsigned long)(at + have), errno);
		if (++bad == 12) { memset(to + have, 0, rest); return -1; } if (bad > 1) { cdrom_reinit(); thd_sleep(50); }
	}
#ifdef TWICE                                        /* for tests: the same again in small pieces that go another way, and compare */
	static u8 t[513]; static int out; if (have < n) printf("TW short: %u of %u at %08lx\n", (unsigned)have, (unsigned)n, (unsigned long)at);
	for (u32 o = 0; o < have; o += 512) { u32 k = have - o < 512 ? have - o : 512; fs_seek(disc, at + o, SEEK_SET); fs_read(disc, t + 1, k); if (memcmp(t + 1, to + o, k) && out++ < 60) printf("TW read %u at %08lx (%u asked): wrong in the piece at %u\n", (unsigned)disc_reads, (unsigned long)at, (unsigned)n, (unsigned)o); }
#endif
	memset(to + have, 0, n - have); return 0;
}

/* ---- time */
static u64 zero_time; static u32 rested;            /* rested: how long all threads waited since something was drawn */
/* Two clocks. real_us is that of the world, and sound goes by it. now_us is that of the program: many programs calculate as many steps as time went by since the last picture, and the slower
 * they are the more they have to do, until nearly nothing else is done. So while pictures come, the clock goes as usual for the first PICTURE us after one, and then only with an eighth
 * of the speed: the program runs slower then, but it shows more. Time in which all threads wait counts in full, and when no picture comes for 3 s, as when something is loaded, all of it */
#ifndef PICTURE
#define PICTURE 50000
#endif
static u64 clock_, real_last, picture_at; static u32 since_picture, rest_;
u64 real_us(void) { return timer_us_gettime64() - zero_time; }
u64 now_us(void) {
	u64 r = real_us(); u32 d = r - real_last, k; real_last = r; if (since_picture >= PICTURE && r - picture_at < 3000000) { rest_ += d; k = rest_ >> 3; rest_ &= 7; } else k = d; since_picture += d; return clock_ += k;
}
void clock_picture(void) { now_us(); since_picture = 0; picture_at = real_last; }
static void clock_start(void) { zero_time = timer_us_gettime64(); clock_ = real_last = 0; picture_at = 0; since_picture = 0; }
static void idle_(u32 us) { rested += us; if (us >= 1000) thd_sleep(us / 1000); else { u64 e = timer_us_gettime64() + us; while (timer_us_gettime64() < e) ; } }
void idle_us(u32 us) { now_us(); idle_(us); u64 r = real_us(); clock_ += r - real_last; real_last = r; }
/* PROFILE=1: where the time goes, by 200 samples a second; tools/profile.py makes names of it */
#ifdef PROFILE
static u16 own[32768], theirs[8192]; static u32 theirs_at[8192], samples;
static void sample(u32 pc) {
	samples++; u32 b = jit_where(pc); if (b) { for (u32 h = b * 2654435761u >> 19, k = 0; k < 64; k++, h = (h + 1) & 8191) if (!theirs[h] || theirs_at[h] == b) { theirs_at[h] = b; theirs[h]++; break; } return; }
	u32 k = (pc - 0x8C010000) >> 5; if (k < 32768) own[k]++;
}
static void profile(void) {
	void mem_census(void); static u64 last; u64 t = timer_us_gettime64(); if (t - last < 30000000) return; last = t; mem_census(); printf("PROFILE %u\n", (unsigned)samples);
	for (int i = 0; i < 32768; i++) if (own[i] > 1) printf("PO %x %u\n", 0x8C010000 + i * 32, own[i]); for (int i = 0; i < 8192; i++) if (theirs[i] > 1) printf("PT %x %u\n", (unsigned)theirs_at[i], theirs[i]);
	extern u32 x86_conds[8][16][4]; for (int c = 0; c < 8; c++) for (int k = 0; k < 16; k++) for (int z = 0; z < 4; z++) { if (x86_conds[c][k][z] > 2000) printf("PC cond %d kind %d size %d: %u\n", c, k, z, (unsigned)x86_conds[c][k][z]); x86_conds[c][k][z] = 0; }
	extern u32 jit_x87[1024]; for (int i = 0; i < 1024; i++) { if (jit_x87[i] > 300) printf("PX d%x %02x %u\n", 8 + (i >> 7), i & 64 ? 0xC0 | (i & 63) : i & 56, (unsigned)jit_x87[i]); jit_x87[i] = 0; }
	static u32 was[512]; for (int i = 0; i < 512; i++) { if (jit_stats.by_op[i] - was[i] > 300) printf("PI %x %u\n", i, (unsigned)(jit_stats.by_op[i] - was[i])); was[i] = jit_stats.by_op[i]; }
	printf("PROFILE end\n"); memset(own, 0, sizeof own); memset(theirs, 0, sizeof theirs); samples = 0;
}
#else
#define sample(pc) (void)(pc)
#endif
static void often(irq_t c, irq_context_t *x, void *a) { (void)c; (void)a; sample(x->pc); timer_clear(TMU1); cpu.look = 1; }

/* ---- controllers. Start with Y is Back, with X the white button, with B the black one; Start alone counts when it is let go */
static cont_state_t *state_of(int n) { maple_device_t *d = maple_enum_type(n, MAPLE_FUNC_CONTROLLER); return d ? maple_dev_status(d) : NULL; }
static int ask_menu;
static void pads(void) {
	static u8 held[4], used[4]; static u64 until[4]; u64 now = now_us();
	for (int i = 0; i < 4; i++) {
		struct Pad *p = &pad[i]; cont_state_t *c = state_of(i); p->there = c || !i; p->buttons = 0; memset(p->analog, 0, 8); p->lx = p->ly = p->rx = p->ry = 0; if (!c) continue; u32 b = c->buttons;
		if (b & CONT_DPAD_UP) p->buttons |= P_UP; if (b & CONT_DPAD_DOWN) p->buttons |= P_DOWN; if (b & CONT_DPAD_LEFT) p->buttons |= P_LEFT; if (b & CONT_DPAD_RIGHT) p->buttons |= P_RIGHT;
		if (b & CONT_START) { if (!held[i]) used[i] = 0; held[i] = 1; if (c->ltrig > 90 && c->rtrig > 90) { ask_menu = 1; used[i] = 1; } if (b & CONT_Y) { p->buttons |= P_BACK; used[i] = 1; } if (b & CONT_X) { p->analog[5] = 255; used[i] = 1; } if (b & CONT_B) { p->analog[4] = 255; used[i] = 1; } }
		else { if (held[i] && !used[i]) until[i] = now + 100000; held[i] = 0; if (b & CONT_B) p->analog[1] = 255; if (b & CONT_X) p->analog[2] = 255; if (b & CONT_Y) p->analog[3] = 255; }
		if (now < until[i]) p->buttons |= P_START; if (b & CONT_A) p->analog[0] = 255; p->analog[6] = c->ltrig; p->analog[7] = c->rtrig;
		int x = c->joyx * 256, y = -c->joyy * 256; p->lx = x > 32767 ? 32767 : x; p->ly = y > 32767 ? 32767 : y;
	}
	u64 ms = now / 1000; struct Pad *p = &pad[0]; static const struct { const char *n; u8 b; s8 a; } key[] = { { "up", 1, -1 }, { "down", 2, -1 }, { "left", 4, -1 }, { "right", 8, -1 }, { "start", 16, -1 }, { "back", 32, -1 }, { "a", 0, 0 }, { "b", 0, 1 }, { "x", 0, 2 }, { "y", 0, 3 } };
	for (const char *k = KEYS; *k; ) { char *e; u64 from = strtol(k, &e, 10), to = from + 150; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e;
		while (*k && *k != ' ') { int m = strcspn(k, "+ "); if (ms >= from && ms < to) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) { p->buttons |= key[j].b; if (key[j].a >= 0) p->analog[key[j].a] = 255; } k += m; if (*k == '+') k++; } while (*k == ' ') k++; }
}

/* ---- menus */
static u32 held_any(void) { u32 b = 0; for (int i = 0; i < 4; i++) { cont_state_t *c = state_of(i); if (c) b |= c->buttons; } return b; }
static u32 pressed(void) { static u32 last; static int n; u32 b = held_any(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
static void let_go(void) { while (held_any() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static void choose(void) {
	if (games == 1) return;
	for (pressed(); ; ) {
		int top = chosen - 6; if (top > games - 13) top = games - 13; if (top < 0) top = 0;
		video_text(60, 24, GREEN, "XBOX"); video_text(132, 24, GREY, games ? T("Choose a program", "Programm ausw\xE4hlen") : T("There is no program on this disc", "Auf dieser Disc ist kein Programm"));
		for (int i = 0; i < 13 && top + i < games; i++) { int y = 66 + i * 28; if (top + i == chosen) video_box(48, y - 2, 544, 28, 0xFF305030); video_text(60, y, top + i == chosen ? WHITE : GREY, game[top + i].title); }
		video_again(); u32 b = pressed(); if (!games) continue; if (b & CONT_DPAD_DOWN) chosen = (chosen + 1) % games; if (b & CONT_DPAD_UP) chosen = (chosen + games - 1) % games; if (b & (CONT_A | CONT_START)) break;
	}
	let_go();
}
static void menu(void) {
	int at = 0; u64 t = timer_us_gettime64(); sound_pause(1); let_go(); pressed();
	for (;;) {
		const char *what[2] = { T("Continue", "Weiter"), games > 1 ? T("Another program", "Anderes Programm") : T("Start again", "Neu starten") }; video_text(60, 34, GREEN, "XBOX"); video_text(132, 34, GREY, game[chosen].title);
		for (int i = 0; i < 2; i++) { if (i == at) video_box(48, 96 + i * 36, 544, 32, 0xFF305030); video_text(60, 100 + i * 36, i == at ? WHITE : GREY, what[i]); }
		video_text(60, 220, GREY, T("Start + Y: Back", "Start + Y: Back")); video_text(60, 248, GREY, T("Start + X: white button", "Start + X: wei\xDF""e Taste")); video_text(60, 276, GREY, T("Start + B: black button", "Start + B: schwarze Taste"));
		video_again(); u32 b = pressed(); if (b & (CONT_DPAD_UP | CONT_DPAD_DOWN)) at ^= 1; if (b & CONT_B) at = 0; if (b & (CONT_A | CONT_B | CONT_START)) { if (at) arch_reboot(); break; }
	}
	let_go(); sound_pause(0); zero_time += timer_us_gettime64() - t;
}

/* ---- what the kernel wants */
static u64 next_pic; static u32 fields;
#ifdef STATS
static void stats(void) {
	static u64 last; static struct Jit_stats j; static struct Mem m; static struct NvStats n; static u32 reads; u64 t = timer_us_gettime64(); if (t - last < 1000000) return;
	printf("XBOX %lu.%lu s: %lu ms, shown %u (send %u wait %u ms, %u corners, %u K texels), draws %u calculated %u textures %u, blocks %u faults %u interpreted %u odd %u flushes %u, memory %u of %u free (%u packed, %u back, %u tried, %u unchanged, %u tough, %u carried, %u chunks with the PowerVR, %u KB left there), loads %u evicted %u chips %u disc %u, eip %08x\n", (unsigned long)(now_us() / 1000000), (unsigned long)(now_us() / 100000 % 10), (unsigned long)((t - last) / 1000), video_stats.shown, video_stats.us_send / 1000, video_stats.us_wait / 1000, video_stats.corners, video_stats.texels >> 10,
	       nv_stats.draws - n.draws, nv_stats.verts - n.verts, nv_stats.textures - n.textures, jit_stats.blocks - j.blocks, jit_stats.faults - j.faults, jit_stats.steps - j.steps, jit_stats.odd, jit_stats.flushes, mem_stats.free, mem_stats.chunks, mem_stats.packed, mem_stats.unpacked - m.unpacked, mem_stats.tries - m.tries, mem_stats.same - m.same, mem_stats.tough - m.tough, mem_stats.carried - m.carried, mem_stats.annex, (u32)(pvr_mem_available() >> 10), mem_stats.loads - m.loads, mem_stats.evicted - m.evicted, mem_stats.chips - m.chips, disc_reads - reads, cpu.eip);
	static u32 least = 60; void mem_map(void); if (mem_stats.free < least) { mem_map(); least = mem_stats.free > 20 ? mem_stats.free - 20 : 0; }
	last = t; j = jit_stats; m = mem_stats; n = nv_stats; reads = disc_reads; memset(&video_stats, 0, sizeof video_stats);
}
#endif
static void frame(void) {
	u64 t = now_us(); if (t < next_pic) return; next_pic += 16683; if (next_pic < t) next_pic = t + 16683; fields++; hw_vblank();
	/* a program that never says that its picture is complete: then it is when nothing came for a while. Not earlier, for a slow one would be seen in parts */
	static u64 idle; static u32 words; if (gpu_open()) { if (!idle || words != nv_stats.words) { idle = t; rested = 0; } words = nv_stats.words; if (t - idle > (rested > 50000 ? 100000 : 3000000)) { gpu_finish(); idle = 0; } } else idle = 0; gpu_tick();
	u32 a = nv_screen() ? nv_screen() : screen.address & 0x03FFFFFF; if (a && !gpu_drew(a) && fields % 3 == 0) draw_memory(a, screen.pitch ? screen.pitch : 2560, screen.pitch >= 2560 ? 4 : 2, screen.w ? screen.w : 640, screen.h ? screen.h : 480, 0);
	pads(); if (ask_menu) { ask_menu = 0; menu(); }
#ifdef PROFILE
	profile();
#endif
#ifdef STATS
	stats();
#endif
}
void cpu_idle(void) { frame(); }
void cpu_forget(u32 a, u32 n) { jit_forget(a, n); }
void cpu_go(void) { frame(); cpu.look = 0; jit_go(); }
int main(void) {
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD); flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565); if (video_init() || sound_init()) { printf("XBOX no memory\n"); return 1; }
	look_for_games(); choose(); char path[40]; snprintf(path, sizeof path, "/cd/%s", game[chosen].file); disc = fs_open(path, O_RDONLY); if (disc < 0) fatal(T("This disc cannot be read", "Diese Disc ist nicht lesbar"));
	video_text(60, 220, WHITE, game[chosen].title); video_text(60, 250, GREY, T("is being loaded", "wird geladen")); video_again();
	if (!jit_start(1 << 20) || mem_init(588 << 10)) fatal("no memory");
	if (xfs_init()) fatal(T("This is no disc of the Xbox", "Das ist keine Disc der Xbox"));
	printf("XBOX %s: %u pieces of 64 KB\n", game[chosen].title, mem_stats.chunks); pad[0].there = 1; time_t now = time(NULL); krnl_set_time(0x019DB1DED53E8000ull + (u64)now * 10000000);
	irq_set_handler(EXC_TMU1_TUNI1, often, NULL); timer_prime(TMU1, 200, 1); timer_start(TMU1);
#ifdef LATER
	timer_spin_sleep(LATER);
#endif
	int r; snprintf(krnl_next, sizeof krnl_next, "\\Device\\CdRom0\\default.xbe");
	do { char p[520]; strcpy(p, krnl_next); clock_start(); if (krnl_start(p)) fatal(T("The program does not start", "Das Programm startet nicht")); next_pic = now_us() + 16667; r = krnl_run(); } while (r == 1);
	fatal(r ? T("The program cannot go on", "Das Programm kann nicht weiter") : T("The program has ended", "Das Programm ist zu Ende"));
}
