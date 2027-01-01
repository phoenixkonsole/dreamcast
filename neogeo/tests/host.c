/* The same machine on the PC, with a picture drawn line by line as the chip does it: the reference for the Dreamcast.
 *   make -C neogeo/tests && build/neogeo/host GAME [-f frames] [-k keys] [-p from:step] [-o prefix] [-w sound.wav] [-m] [-c country]
 * GAME: a .neo file, a .iso with the data track of a CD, or a folder with its files. keys: frame:letters, for example
 * 100:s,160:,200:r  s start, e select, u d l r, a b c x (D).
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "neo.h"
#include "c68k/c68k.h"
#include "draw.h"
static FILE *file, *wav; static u8 *tiles; static u32 picture[HEIGHT][WIDTH]; static int quiet; static long samples;
static u32 disc_sectors; static u8 *disc;
void neo_say(const char *f, ...) { if (quiet) return; va_list a; va_start(a, f); fprintf(stderr, "%u: ", neo.frame); vfprintf(stderr, f, a); va_end(a); }
void gfx_spr_write(u32 at, const u8 *p, u32 n) { memcpy(tiles + (at & 0x3FFFFF), p, n); }
void gfx_spr_read(u32 at, u8 *p, u32 n) { memcpy(p, tiles + (at & 0x3FFFFF), n); }
void gfx_fix_changed(u32 at, u32 n) { }
int disc_read(u32 s, void *to, u32 n) { if (s + n > disc_sectors) { memset(to, 0, n * 2048); if (s >= disc_sectors) return 1; n = disc_sectors - s; } memcpy(to, disc + s * 2048, n * 2048); return 0; }
void cdda_play(int t, int loop) { neo_say("music: track %d%s\n", t, loop ? ", again and again" : ""); }
void cdda_pause(void) { neo_say("music: pause\n"); } void cdda_resume(void) { neo_say("music: on\n"); }

/* ---- the picture */
static u8 low[256];                                 /* level of a colour of 6 bits */
static u32 rgb(int i) {
	u16 c = neo.pal[neo.palbank][i & 4095]; int d = c >> 15 ^ 1, r = (c >> 6 & 0x3C) | (c >> 13 & 2) | d, g = (c >> 2 & 0x3C) | (c >> 12 & 2) | d, b = (c << 2 & 0x3C) | (c >> 11 & 2) | d;
	r = (r * 259 + 33) >> 6; g = (g * 259 + 33) >> 6; b = (b * 259 + 33) >> 6;
	if (neo.shadow) r >>= 1, g >>= 1, b >>= 1;
	return r | g << 8 | b << 16 | 0xFF000000;
}
void gfx_begin(void) { }
int gfx_keep_sprite(int i, int line) { return 0; }
int gfx_keep_colours(int n, int line) { return 0; }
void gfx_end(void) { }
static const u8 hshrink[16][16] = {
	{0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0},{0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0},{0,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0},{0,0,1,0,1,0,0,0,1,0,0,0,1,0,0,0},{0,0,1,0,1,0,0,0,1,0,0,0,1,0,1,0},{0,0,1,0,1,0,1,0,1,0,0,0,1,0,1,0},
	{0,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0},{1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0},{1,0,1,0,1,0,1,0,1,1,1,0,1,0,1,0},{1,0,1,1,1,0,1,0,1,1,1,0,1,0,1,0},{1,0,1,1,1,0,1,0,1,1,1,0,1,0,1,1},{1,0,1,1,1,0,1,1,1,1,1,0,1,0,1,1},
	{1,0,1,1,1,0,1,1,1,1,1,0,1,1,1,1},{1,1,1,1,1,0,1,1,1,1,1,0,1,1,1,1},{1,1,1,1,1,0,1,1,1,1,1,1,1,1,1,1},{1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1} };
static int pixel(u32 tile, int x, int y) {
	const u8 *p = tiles + (size_t)(tile & (neo.tiles - 1)) * 128 + (x < 8 ? 64 : 0) + y * 4; int b = x & 7;
	return neo.cd ? (p[1] >> b & 1) | (p[0] >> b & 1) << 1 | (p[3] >> b & 1) << 2 | (p[2] >> b & 1) << 3 : (p[0] >> b & 1) | (p[2] >> b & 1) << 1 | (p[1] >> b & 1) << 2 | (p[3] >> b & 1) << 3;
}
void gfx_sprites(int y0, int y1) {
	u32 back = neo.dark ? 0xFF000000 : rgb(4095);
	for (int line = y0; line < y1; line++) {
		u32 *out = picture[line - TOP]; for (int x = 0; x < WIDTH; x++) out[x] = back;
		if (neo.no_sprites || neo.dark) continue;
		int x = 0, y = 0, size = 0, h = 15, v = 255, count = 0;
		for (int i = 1; i < 382; i++) {
			u16 c = neo.vram[0x8200 + i];
			if (c & 0x40) x += h + 1; else { x = neo.vram[0x8400 + i] >> 7; y = c >> 7; size = c & 63; v = neo.vram[0x8000 + i] & 255; }
			h = neo.vram[0x8000 + i] >> 8 & 15;
			int row = (line + y) & 0x1FF; if (row >= size << 4) continue;
			if (count++ == 96) break;
			int turn = row > 255, r = row & 255; if (turn) r ^= 255;
			if (size > 32) { r %= (v + 1) << 1; if (r > v) { r = ((v + 1) << 1) - 1 - r; turn ^= 1; } }
			r = zoom_row(v, r); if (turn) r ^= 0x1FF;
			const u16 *m = neo.vram + i * 64 + (r >> 3 & 0x3E); u32 t = m[0] | (m[1] & 0xF0) << 12; int a = m[1];
			if (!neo.aa_off) { if (a & 8) t = (t & ~7) | neo.aa; else if (a & 4) t = (t & ~3) | (neo.aa & 3); }
			int ty = a & 2 ? 15 - (r & 15) : r & 15, at = x;
			for (int p = 0; p < 16; p++) if (hshrink[h][p]) { int q = pixel(t, a & 1 ? 15 - p : p, ty), sx = at++ & 0x1FF; if (q && sx < WIDTH) out[sx] = rgb((a >> 8) << 4 | q); }
		}
	}
}
void gfx_fix(int y0, int y1) {
	if (neo.no_fix || neo.dark) return;
	for (int line = y0; line < y1; line++) for (int x = 0; x < 40; x++) {
		u16 e = neo.vram[0x7000 + (line >> 3) + (x << 5)]; const u8 *t = fix_tile(e & 4095, x, line >> 3); static const u8 o[4] = { 16, 24, 0, 8 };
		for (int p = 0; p < 8; p++) { int q = t[o[p >> 1] + (line & 7)] >> (p & 1) * 4 & 15; if (q) picture[line - TOP][x * 8 + p] = rgb((e >> 12) << 4 | q); }
	}
}

/* ---- the sound */
static s16 heard[2][2048]; static int have;
void sound_catch_up(void) { int n = (long)(neo.line + 1) * 384 * 25 / 2700 - have; if (n > 0) { ym_samples(heard[0] + have, heard[1] + have, n); have += n; } }
void sound_out(int unused) { sound_catch_up(); if (wav) for (int i = 0; i < have; i++) { s16 s[2] = { heard[0][i], heard[1][i] }; fwrite(s, 4, 1, wav); } samples += have; have = 0; }

/* ---- */
const u8 *pcm_part(int w, u32 at) { static u8 none[32768]; if (!none[0]) memset(none, 0x80, sizeof none); return at + 32768 <= neo.pcm_size[w] ? neo.pcm[w] + at : none; }
static void png(const char *name) {
	char cmd[1000]; snprintf(cmd, sizeof cmd, "python3 -I -c \"import sys,zlib,struct;d=sys.stdin.buffer.read();w,h=320,224;c=lambda t,b:struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b));open(sys.argv[1],'wb').write(b'\\x89PNG\\r\\n\\x1a\\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,6,0,0,0))+c(b'IDAT',zlib.compress(b''.join(b'\\0'+d[y*w*4:y*w*4+w*4] for y in range(h))))+c(b'IEND',b''))\" %s", name);
	FILE *p = popen(cmd, "w"); fwrite(picture, 1, sizeof picture, p); pclose(p);
}
static void keys(const char *k) {
	for (; k; k = strchr(k, ','), k = k ? k + 1 : NULL) if (strtoul(k, NULL, 10) == neo.frame) {
		neo.pad[0] = neo.start = 0;
		for (const char *p = strchr(k, ':') + 1; *p && *p != ','; p++) { const char *q = strchr("udlrabcx", *p); if (q) neo.pad[0] |= 1 << (q - "udlrabcx"); if (*p == 's') neo.start |= 1; if (*p == 'e') neo.start |= 2; }
	}
}
int main(int n, char **a) {
	const char *game = NULL, *key = NULL, *out = "frame", *sound = NULL; int frames = 600, from = -1, step = 60, country = 1;
	for (int i = 1; i < n; i++) {
		if (a[i][0] != '-') { game = a[i]; continue; }
		switch (a[i][1]) { case 'f': frames = atoi(a[++i]); break; case 'k': key = a[++i]; break; case 'o': out = a[++i]; break; case 'w': sound = a[++i]; break; case 'm': neo.mvs = 1; break; case 'q': quiet = 1; break;
		case 'c': country = atoi(a[++i]); break; case 'p': sscanf(a[++i], "%d:%d", &from, &step); break; }
	}
	if (!game || !(file = fopen(game, "rb"))) { fprintf(stderr, "no game\n"); return 1; }
	neo.country = country; neo.ram = calloc(1, RAM_SIZE); neo.sram = calloc(1, 0x10000);
	fseek(file, 0, SEEK_END); size_t size = ftell(file); rewind(file); u8 *all = malloc(size); if (fread(all, 1, size, file) != size) return 1;
	NeoFile f;
	if (neo_header(all, &f)) {
		u32 rest = f.size[0] > 0x100000 ? f.size[0] - 0x100000 : 0, first = f.size[0] - rest; const u16 *p = (u16 *)(all + f.at[0]);
		memcpy(neo.ram, p, first); if (rest) { neo.prog = malloc(rest); memcpy(neo.prog, (u8 *)p + first, rest); neo.prog_size = rest; }
		neo.fix = all + f.at[1]; neo.fix_size = f.size[1]; neo.z80 = all + f.at[2]; neo.z80_size = f.size[2];
		neo.pcm[0] = all + f.at[3]; neo.pcm_size[0] = f.size[3]; neo.pcm[1] = f.size[4] ? all + f.at[4] : neo.pcm[0]; neo.pcm_size[1] = f.size[4] ? f.size[4] : f.size[3];
		for (neo.tiles = 1; neo.tiles < f.size[5] / 128; neo.tiles *= 2) ;
		tiles = calloc(neo.tiles, 128); memcpy(tiles, all + f.at[5], f.size[5]);
	} else {
		neo.cd = 1; disc = all; disc_sectors = size / 2048; neo.fix = calloc(1, neo.fix_size = 0x20000); neo.z80 = calloc(1, neo.z80_size = 0x10000); neo.pcm[0] = neo.pcm[1] = calloc(1, 0x100000); neo.pcm_size[0] = neo.pcm_size[1] = 0x100000;
		neo.tiles = 0x8000; tiles = calloc(neo.tiles, 128);
	}
	if (sound) { wav = fopen(sound, "wb"); fseek(wav, 44, SEEK_SET); }
	if (neo_arcade_only()) neo.mvs = 1;
	draw_init(); neo_init(); neo_reset();
	for (int i = 0; i < frames; i++) {
		if (key) keys(key);
		neo_frame();
		if (from >= 0 && i >= from && (i - from) % step == 0) { char name[200]; snprintf(name, sizeof name, "%s%05d.png", out, i); png(name); }
	}
	if (wav) { u32 h[11] = { 0x46464952, samples * 4 + 36, 0x45564157, 0x20746D66, 16, 0x20001, 55555, 55555 * 4, 0x100004, 0x61746164, samples * 4 }; rewind(wav); fwrite(h, 44, 1, wav); fclose(wav); }
	fprintf(stderr, "%s, %d frames, 68000 at %06lx, bands %u\n", neo.title, frames, (long)(C68K.PC - C68K.BasePC), neo_stats.bands);
	return 0;
}
int cpu_run(int n) { int d = C68k_Exec(&C68K, n); return d; }
