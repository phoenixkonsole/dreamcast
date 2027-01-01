/* The emulator on the PC: runs a program for some pictures and writes what it shows and plays.
 *   host GAME [-n PICTURES] [-s 300,600] [-o PREFIX] [-k "120:start 300-360:a"] [-w sound.wav] [-c]   -c: print a checksum of each picture */
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "md.h"
static const char *const names[] = { "up", "down", "left", "right", "b", "c", "a", "start", "z", "y", "x", "mode" };
static struct { int from, to; u32 mask; } keys[4000]; static int nkeys;
static void parse(char *k) {
	for (char *t = strtok(k, " "); t; t = strtok(NULL, " ")) {
		int a, b, n = 0; char name[16];
		if (sscanf(t, "%d-%d:%15s", &a, &b, name) != 3) { if (sscanf(t, "%d:%15s", &a, name) != 2) continue; b = a + 6; }
		for (int i = 0; i < 12; i++) if (!strcmp(name, names[i])) { keys[nkeys].from = a; keys[nkeys].to = b; keys[nkeys++].mask = 1u << i; n = 1; }
		if (!n) fprintf(stderr, "key %s?\n", name);
	}
}
static void rgb(u16 c, int level, u8 *o) {
	int v[3] = { c >> 1 & 7, c >> 5 & 7, c >> 9 & 7 };
	for (int i = 0; i < 3; i++) o[i] = level == 1 ? v[i] * 18 : level == 2 ? v[i] * 18 + 127 : v[i] * 36;
}
#include "mars.h"
#include "state.h"
static u8 second[240][320][4];                    /* the picture of the 32X: colours, and whether it is in front */
void mars_show(void) {
	const MarsPicture *p = &mars_picture;
	for (int y = 0; y < p->lines && y < 240; y++) {
		u32 at = p->ram[y]; u8 runs[320]; if (p->mode[y] == MARS_RUNS) mars_runs(y, runs);
		for (int x = 0; x < 320; x++) {
			u32 c = 0; const u8 *b = (const u8 *)p->ram;
			switch (p->mode[y]) {
			case MARS_BLANK: second[y][x][3] = 2; continue;
			case MARS_PACKED: c = p->colour[b[((at * 2 + x + p->shift[y]) ^ 1) & 0x1FFFF]]; break;
			case MARS_DIRECT: c = p->ram[(at + x) & 0xFFFF]; break; case MARS_RUNS: c = p->colour[runs[x]]; break;
			}
			second[y][x][0] = (c & 31) * 255 / 31; second[y][x][1] = (c >> 5 & 31) * 255 / 31; second[y][x][2] = (c >> 10 & 31) * 255 / 31; second[y][x][3] = c >> 15 ^ p->pri;
		}
	}
}
static void shot(const char *prefix, int n) {
	char name[400]; snprintf(name, sizeof name, "%s-%05d.ppm", prefix, n); FILE *f = fopen(name, "wb"); if (!f) { perror(name); return; }
	fprintf(f, "P6 320 %d 255\n", picture.lines);
	for (int y = 0; y < picture.lines; y++) {
		u8 line[960]; int w = picture.wide[y] ? 320 : 256;
		for (int x = 0; x < 320; x++) { u32 p = picture.pix[y][16 + x * w / 320]; rgb(picture.colour[picture.set[y]][p & 63], picture.sh[y] ? p >> 6 : 0, line + x * 3);
			if (md.kind & MD_32X && picture.overlay && second[y][x][3] < 2 && (second[y][x][3] || !(p & 63))) memcpy(line + x * 3, second[y][x], 3); }
		fwrite(line, 1, 960, f);
	}
	fclose(f);
}
#ifdef __sh__
#include <signal.h>
#include <ucontext.h>
static void crashed(int s, siginfo_t *i, void *u) {      /* where: for the recompilers under qemu */
	ucontext_t *c = (void *)((char *)u + 8); unsigned pc = c->uc_mcontext.pc;      /* qemu puts it two words further on */ printf("signal %d at %08x, address %p, pr %08x\n", s, pc, i->si_addr, (unsigned)c->uc_mcontext.pr);
	for (int k = 0; k < 16; k++) printf(" r%d %08x", k, (unsigned)c->uc_mcontext.gregs[k]); puts("");
	for (int k = -24; k < 12; k++) printf(k ? " %04x" : " [%04x]", ((unsigned short *)(pc & ~1))[k]); puts(""); extern char *mars_trace(void); puts(mars_trace()); printf("68000 %x %x\n", (unsigned)m68k_pc(&cpu_main), (unsigned)m68k_pc(&cpu_sub)); fflush(stdout); _exit(1);
}
#endif
int load_disc(const char *path); int sound_extra(s16 *mix, int n); void swap_disc(const char *path, int at);
static int test_at = -1;
static u32 two_hundred(void) {
	u32 h = 1; for (int n = 0; n < 200; n++) {
		md_frame(); int c = sound_end(); sound_extra(sound_buf, c); for (int i = 0; i < c * 2; i++) h = (h ^ (u16)sound_buf[i]) * 16777619u; if (md.kind & MD_32X) for (int i = 0; i < pwm_count * 2; i++) h = (h ^ (u16)pwm_buf[i]) * 16777619u; pwm_count = 0;
		for (int y = 0; y < picture.lines; y++) for (int x = 0; x < 80; x++) h = (h ^ (((u32 *)(picture.pix[y] + 16))[x] & (picture.sh[y] ? ~0u : 0x3F3F3F3F))) * 16777619u;
		for (int i = 0; i < 0x10000; i += 4) h = (h ^ *(u32 *)(md_ram + i)) * 16777619u;
	}
	return h;
}
static int state_test(void) {
	u8 *b = malloc(4 << 20); u32 n = state_save(b, 4 << 20), all = ((u32 *)b)[3]; if (!n || !state_load(b, n)) { printf("STATE cannot save\n"); return 1; }
	u32 one = two_hundred(); int r = state_load(b, n); u32 two = two_hundred(); printf("STATE %u -> %u bytes, %s\n", all, n, !r ? "cannot load" : one == two ? "same" : "DIFFERENT"); free(b); return one != two;
}
int main(int argc, char **argv) {
	int most = 600, shots[64], nshots = 0, sums = 0; const char *prefix = "shot", *wav = NULL; char *path = NULL;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-n")) most = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-o")) prefix = argv[++i];
		else if (!strcmp(argv[i], "-w")) wav = argv[++i];
		else if (!strcmp(argv[i], "-c")) sums = 1;
		else if (!strcmp(argv[i], "-d")) { swap_disc(argv[i + 1], atoi(argv[i + 2])); i += 2; }       /* the disc to put in at a picture */
		else if (!strcmp(argv[i], "-q")) test_at = atoi(argv[++i]);       /* saves and loads at this picture, runs 200, loads again, runs 200: is it the same? */
		else if (!strcmp(argv[i], "-6")) md.six = 1;
		else if (!strcmp(argv[i], "-k")) parse(strdup(argv[++i]));
		else if (!strcmp(argv[i], "-s")) for (char *t = strtok(argv[++i], ","); t; t = strtok(NULL, ",")) shots[nshots++] = atoi(t);
		else path = argv[i];
	}
	if (!path) return 2;
	const char *dot = strrchr(path, '.'); int r;
	if (dot && (!strcasecmp(dot, ".cue") || !strcasecmp(dot, ".iso"))) r = load_disc(path);
	else {
		FILE *f = fopen(path, "rb"); if (!f) { perror(path); return 1; }
		fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); u8 *rom = calloc(1, (n + 0x1FFFF) & ~0xFFFF); n = fread(rom, 1, n, f); fclose(f);
		if (n % 1024 == 512 && rom[8] == 0xAA && rom[9] == 0xBB) {             /* SMD: blocks of 16 KB, odd bytes first */
			u8 *t = calloc(1, n + 0x20000); n -= 512;
			for (long b = 0; b + 16384 <= n; b += 16384) for (int i = 0; i < 8192; i++) { t[b + i * 2 + 1] = rom[512 + b + i]; t[b + i * 2] = rom[512 + b + 8192 + i]; }
			free(rom); rom = t;
		}
		int kind = dot && !strcasecmp(dot, ".32x") || !memcmp(rom + 0x100, "SEGA 32X", 8) ? MD_32X : 0;
		for (long i = 0; i < n; i += 2) { u8 t = rom[i]; rom[i] = rom[i + 1]; rom[i + 1] = t; }
		r = md_start(rom, (u32)((n + 1) & ~1), kind);
	}
	if (r) { fprintf(stderr, "cannot start: %d\n", r); return 1; }
	FILE *w = wav ? fopen(wav, "wb") : NULL; u32 bytes = 0; if (w) fseek(w, 44, SEEK_SET);
#ifdef __sh__
	struct sigaction act = { .sa_sigaction = crashed, .sa_flags = SA_SIGINFO }; sigaction(SIGSEGV, &act, 0); sigaction(SIGILL, &act, 0); sigaction(SIGBUS, &act, 0);
#endif
	clock_t t0 = clock(); u32 last = 0; int moved = 0; s64 power = 0;
	for (int n = 0; n < most; n++) {
		if (n == test_at) return state_test();
		md.pad[0] = 0; for (int i = 0; i < nkeys; i++) if (n >= keys[i].from && n < keys[i].to) md.pad[0] |= keys[i].mask;
#ifdef SH2_HIST
		{ extern int sh2_hist_on; sh2_hist_on = most - n < 60; }
#endif
		md_frame();
		int c = sound_end(); sound_extra(sound_buf, c); if (md.kind & MD_32X) { for (int i = 0; i < c && pwm_count; i++) for (int k = 0; k < 2; k++) { int v = sound_buf[i * 2 + k] + pwm_buf[i * pwm_count / c * 2 + k] / 2; sound_buf[i * 2 + k] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; } pwm_count = 0; } for (int i = 0; i < c * 2; i++) power += abs(sound_buf[i]);
		if (w) { fwrite(sound_buf, 4, c, w); bytes += c * 4; }
		u32 h = 2166136261u; for (int y = 0; y < picture.lines; y++) for (int x = 0; x < 80; x++) h = (h ^ (((u32 *)(picture.pix[y] + 16))[x] & (picture.sh[y] ? ~0u : 0x3F3F3F3F))) * 16777619u;
		if (md.kind & MD_32X) for (int y = 0; y < picture.lines; y++) for (int x = 0; x < 320; x++) h = (h ^ *(u32 *)second[y][x]) * 16777619u;
		if (h != last) moved++; last = h; if (sums) printf("%d %08x\n", n, h);
		for (int i = 0; i < nshots; i++) if (shots[i] == n) shot(prefix, n);
	}
	if (w) { u32 rate = md.pal ? 26400 : 26640, v[] = { 0x46464952, bytes + 36, 0x45564157, 0x20746D66, 16, 0x20001, rate, rate * 4, 0x100004, 0x61746164, bytes }; rewind(w); fwrite(v, 4, 11, w); fclose(w); }
	printf("pictures %d, changed %d, sound %lld, pc %06x, sr %04x, %.0f pictures/s\n", most, moved, (long long)(power / most / 888), m68k_pc(&cpu_main), m68k_sr(&cpu_main), most / ((clock() - t0) / (double)CLOCKS_PER_SEC));
	if (getenv("DUMP")) {                             /* the memories, for looking into them */
		FILE *f = fopen(getenv("DUMP"), "wb"); fwrite(vdp.vram, 1, 65536, f); fwrite(vdp.cram, 1, 128, f); fwrite(vdp.vsram, 1, 128, f); fwrite(vdp.reg, 1, 32, f); fwrite(md_ram, 1, 65536, f); fclose(f);
	}
	if (md.kind & MD_32X) { extern char *mars_trace(void); printf("%s\n", mars_trace());
#ifdef SH2_HIST
		void sh2_hist(void); sh2_hist();
#endif
	}
	if (md.kind & MD_CD) {
		extern int cd_sub_trace(char *); char t[400]; cd_sub_trace(t); printf("%s", t);
	}
	return 0;
}
