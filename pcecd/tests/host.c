/* The emulator on a PC: no window. Runs a HuCard or a disc for some pictures, writes pictures of them and the sound and
 * says what the machine is doing. It is the reference the Dreamcast version is compared with.
 *
 *   host GAME.PCE|CDnnn FRAMES [-out PREFIX] [-every N] [-keys "60:run 90:i+right*30"] [-wav FILE] [-sgx] [-trace] [-state N] [-fast N] [-mem FILE]
 *
 * CDnnn: the path of CDnnn.TOC without its ending, see tools/gdicreator/creator/pcecd.py. -state: saves and loads after N pictures.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "pce.h"
#include "disc.h"
static FILE *data, *wav; static u32 play_from, play_to, play_at; static int play, play_again, frame; static u32 clock_at; static int trace;
int disc_sector(u32 lba, u8 *to) { s32 n = disc_place(lba); if (n < 0) return -1; fseek(data, n * 2048L, SEEK_SET); return fread(to, 2048, 1, data) == 1 ? 1 : -1; }
void disc_ahead(u32 lba) { (void)lba; }
void disc_play(u32 a, u32 b, int g) { if (trace) printf("%5d music %u to %u%s\n", frame, a, b, g ? ", again and again" : ""); play_from = play_at = a; play_to = b; play_again = g; play = 1; clock_at = frame; }
void disc_pause(int on) { (void)on; }
void disc_stop(void) { play = 0; }
u32 disc_position(void) { u32 l = play_at + (frame - clock_at) * 75 / 60; if (l >= play_to) { if (play_again && play_to > play_from) return play_from + (l - play_from) % (play_to - play_from); l = play_to; } return l; }
int disc_playing(void) { return play && (play_again || disc_position() < play_to); }
void disc_volume(int v) { (void)v; }
void bios_note(const char *n, int ax, int bx, int cx, int dx, int a, int x, int y, int from) { printf("%5d %-10s ax %04x bx %04x cx %04x dx %04x  a %02x x %02x y %02x  from %04x\n", frame, n, ax, bx, cx, dx, a, x, y, from); }

static void picture_out(const char *name) {
	int w = 0; for (int i = 0; i < LINES; i++) if (line_info[i].width > w) w = line_info[i].width;
	FILE *f = fopen(name, "wb"); if (!f) return;
	fprintf(f, "P6 %d %d 255\n", w, LINES);
	for (int y = 0; y < LINES; y++) for (int x = 0; x < w; x++) {
		const int s = line_info[y].width == w ? x : x * line_info[y].width / w; const u16 c = picture[y * PITCH + 8 + s];
		fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f);
	}
	fclose(f);
}
static int keys_at(const char *s, int n) {
	static const char *const name[] = { "ii", "i", "select", "run", "up", "right", "down", "left" }; static const u8 bit[] = { 2, 1, 4, 8, 16, 32, 64, 128 }; int r = 0;
	while (s && *s) {
		char *q; int at = strtol(s, &q, 10), hold = 6, b = 0; if (*q != ':') break;
		s = q + 1;
		for (;;) { int k; for (k = 0; k < 8; k++) if (!strncmp(s, name[k], strlen(name[k]))) break; if (k == 8) break; b |= bit[k]; s += strlen(name[k]); if (*s != '+') break; s++; }
		if (*s == '*') hold = strtol(s + 1, (char **)&s, 10);
		if (n >= at && n < at + hold) r |= b;
		while (*s && *s != ' ') s++;
		while (*s == ' ') s++;
	}
	return r;
}
static u8 *saved; static u32 saved_at;
static void save_io(void *p, u32 n) { memcpy(saved + saved_at, p, n); saved_at += n; }
static void load_io(void *p, u32 n) { memcpy(p, saved + saved_at, n); saved_at += n; }
int main(int argc, char **argv) {
	const int every_hash = getenv("HASH_ALL") != NULL;        /* the sum over all pictures, not only the last second */
	const char *out = NULL, *keys = NULL, *mem = NULL; int every = 0, sgx = 0, state = -1;
	if (argc < 3) return fprintf(stderr, "host GAME FRAMES ...\n"), 1;
	for (int i = 3; i < argc; i++) {
		if (!strcmp(argv[i], "-out")) out = argv[++i]; else if (!strcmp(argv[i], "-every")) every = atoi(argv[++i]); else if (!strcmp(argv[i], "-keys")) keys = argv[++i];
		else if (!strcmp(argv[i], "-wav")) wav = fopen(argv[++i], "wb"); else if (!strcmp(argv[i], "-sgx")) sgx = 1; else if (!strcmp(argv[i], "-trace")) trace = 1, bios_trace++;
		else if (!strcmp(argv[i], "-state")) state = atoi(argv[++i]); else if (!strcmp(argv[i], "-fast")) cdu_fast = atoi(argv[++i]); else if (!strcmp(argv[i], "-mem")) mem = argv[++i];
	}
	picture = calloc(PITCH * LINES, 2); arcade_ram = malloc(0x200000); saved = malloc(0x400000);
	char name[600]; snprintf(name, sizeof name, "%s.TOC", argv[1]); FILE *f = fopen(name, "rb");
	if (f) {
		if (!fread(&disc, 1, sizeof disc, f)) return 1;
		fclose(f);
		snprintf(name, sizeof name, "%s.DAT", argv[1]); if (!(data = fopen(name, "rb"))) return 1;
		pce_disc();
	} else {
		if (!(f = fopen(argv[1], "rb"))) return perror(argv[1]), 1;
		u8 *rom = malloc(0x800000); u32 n = fread(rom, 1, 0x800000, f); fclose(f);
		if (pce_card(rom, n, sgx)) return fprintf(stderr, "no card\n"), 1;
	}
	if (wav) for (int i = 0; i < 44; i++) fputc(0, wav);
	const int frames = atoi(argv[2]); u32 bytes = 0; u64 hash = 14695981039346656037ull; static s16 sound[2048 * 2]; long loud = 0;
	const clock_t t0 = clock();
	for (frame = 0; frame < frames; frame++) {
		pce.joy[0] = keys_at(keys, frame);
		pce_frame(1);
		int n = sound_frame_end(sound, 2048); bytes += n * 4; if (wav) fwrite(sound, 4, n, wav);
		for (int i = 0; i < n; i++) loud += abs(sound[i * 2]);
		if (frame == state) { saved_at = 0; pce_state(save_io); printf("state: %u bytes\n", saved_at); memset(&cpu, 0, sizeof cpu); memset(pce.ram, 1, sizeof pce.ram); saved_at = 0; pce_state(load_io); pce_state_done(); }
		if (out && ((every && frame % every == every - 1) || frame == frames - 1)) { snprintf(name, sizeof name, "%s%05d.ppm", out, frame + 1); picture_out(name); }
		if (frame >= frames - 60 || every_hash) for (int y = 0; y < LINES; y++) for (int x = 0; x < line_info[y].width; x++) hash = (hash ^ picture[y * PITCH + 8 + x]) * 1099511628211ull;
	}
	const double t = (double)(clock() - t0) / CLOCKS_PER_SEC;
	int w = 0, colors = 0; static u8 seen[65536]; for (int y = 0; y < LINES; y++) { if (line_info[y].width > w) w = line_info[y].width; for (int x = 0; x < line_info[y].width; x++) { u8 *s = seen + picture[y * PITCH + 8 + x]; colors += !*s; *s = 1; } }
	printf("end: pc %04x irq %d mask %d, width %d, colors %d, loud %ld, hash %016llx, %.0f pictures a second%s\n", cpu.pc, cpu.irq, cpu.mask, w, colors, loud / (frames * 735L), (unsigned long long)hash, frames / t, bios_dead ? ", NOT A DISC" : "");
	if (trace && pce.cd) { printf("used:"); for (int i = 0; i < 0x4D; i++) if (bios_seen[i >> 5] >> (i & 31) & 1) printf(" %s", bios_name(i)); printf("\n"); }
	if (mem && (f = fopen(mem, "wb"))) { fwrite(pce.ram, 1, 0x2000, f); fwrite(vdc[0].vram, 1, 0x10000, f); fclose(f); }
	if (wav) { u32 h[11] = { 0x46464952, bytes + 36, 0x45564157, 0x20746D66, 16, 1 | 2 << 16, RATE, RATE * 4, 4 | 16 << 16, 0x61746164, bytes }; fseek(wav, 0, SEEK_SET); fwrite(h, 44, 1, wav); fclose(wav); }
	return 0;
}
