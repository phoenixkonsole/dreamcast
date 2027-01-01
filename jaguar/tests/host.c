/* The emulator on a PC: host FILE FRAMES OUT [keys], keys as "120:a 200:right,b". Writes OUT.ppm at the end (and OUT-N.ppm for each
 * frame named with "N:!") and prints what happened. */
#include "../sys/jag.h"
#include <stdlib.h>
#include <time.h>
static u16 picture[SCREEN_W * SCREEN_H];
static void shot(const char *name) {
	FILE *f = fopen(name, "wb"); if (!f) return;
	fprintf(f, "P6\n%d %d\n255\n", screen_w, screen_h);
	for (int y = 0; y < screen_h; y++) for (int x = 0; x < screen_w; x++) { u32 v = screen[y * SCREEN_W + x]; putc((v >> 11) * 255 / 31, f); putc((v >> 5 & 63) * 255 / 63, f); putc((v & 31) * 255 / 31, f); }
	fclose(f);
}
/* a .JCD: see CdIndex */
static FILE *disc;
int cd_sector(u32 lba, u8 *to) {
	for (u32 i = 0; i < cd_index.tracks; i++) if (lba - cd_index.track[i].lba < cd_index.track[i].sectors)
		return fseek(disc, 2048 + (long)(cd_index.track[i].at + lba - cd_index.track[i].lba) * 2352, SEEK_SET) || fread(to, 2352, 1, disc) != 1 ? -1 : 1;
	return -1;
}
void cd_ahead(u32 lba) {}
static int insert(const char *name) {
	if (disc) fclose(disc);
	cd_inside = (disc = fopen(name, "rb")) && fread(&cd_index, sizeof cd_index, 1, disc) == 1 && !memcmp(cd_index.id, "JCD1", 4);
	cd_changed(); return cd_inside;
}
static const char *const names[] = { "up", "down", "left", "right", "7", "4", "1", "star", "8", "5", "2", "0", "9", "6", "3", "hash", "a", "b", "c", "option", "pause" };
int main(int n, char **v) {
	if (n < 4) return 2;
	int frames = atoi(v[2]); char name[600];
	FILE *f = fopen(v[1], "rb"); if (!f) return 2;
	fseek(f, 0, SEEK_END); u32 size = ftell(f); rewind(f); u8 *file = aligned_alloc(4096, (size + 0x4FFF) & ~0xFFF); memset(file, 0, size); if (fread(file, 1, size, f) != size) return 2; fclose(f);
	screen = picture; jag_pal = !!getenv("PAL");
	if (jag_init()) return 1;
	memset(eeprom, 0xFF, 128);
	const char *before = getenv("FIRST");          /* FIRST=n:file: another program runs n pictures before. Nothing of it may be left */
	if (before) {
		const char *name = strchr(before, ':') + 1; FILE *g = fopen(name, "rb"); if (!g) return 2;
		fseek(g, 0, SEEK_END); u32 m = ftell(g); rewind(g); u8 *other = aligned_alloc(4096, (m + 0x4FFF) & ~0xFFF); memset(other, 0, m); if (fread(other, 1, m, g) != m) return 2; fclose(g);
		if (!jag_load(other, m, name)) { jag_reset(); for (int i = atoi(before); i--; ) jag_frame(); }
		memset(picture, 0, sizeof picture); sound_w = 0;
#ifdef JIT
		risc_jit_reset();
#endif
		free(other);
	}
	if (strstr(v[1], ".jcd")) { if (!insert(v[1]) || cd_boot()) { printf("cannot start %s\n", v[1]); return 1; } }
	else { if (jag_load(file, size, v[1])) { printf("cannot load %s\n", v[1]); return 1; } jag_reset(); }
	if (getenv("TRACE")) for (int i = atoi(getenv("TRACE")); i--; ) { u32 pc = cpu_get(16); fprintf(stderr, "%06X %04X %04X %04X d0 %08X d1 %08X a0 %08X a1 %08X sp %06X sr %04X\n", pc, bus_r16(pc, BLIT), bus_r16(pc + 2, BLIT), bus_r16(pc + 4, BLIT), cpu_get(0), cpu_get(1), cpu_get(8), cpu_get(9), cpu_get(15), cpu_get(18)); cpu_run(1); }
	extern int op_each; const int every = getenv("SKIP") ? atoi(getenv("SKIP")) : 0; op_each = !!getenv("EACH"); u32 sum = 0;      /* SKIP=n: only every n-th picture */
	int colours = 0, moved = 0, loud = 0; u32 last = 0, r = 0; double cpu = 0; clock_t t = clock();
	for (int i = 0; i < frames; i++) {
		jag_pad[0] = 0;
		for (int k = 4; k < n; k++) { char *e; int at = strtol(v[k], &e, 10); if (*e++ != ':') continue;
			if (*e == '!') { if (i == at) { snprintf(name, sizeof name, "%s-%d.ppm", v[3], i); shot(name); } continue; }
			if (*e == '=') { if (i == at) insert(e + 1); continue; }          /* "600:=other.jcd": another disc */
			if (i >= at && i < at + 8) for (char *w = strtok(strdup(e), ","); w; w = strtok(NULL, ",")) for (int b = 0; b < 21; b++) if (!strcmp(w, names[b])) jag_pad[0] |= 1 << b; }
		/* SAVE=n:file, LOAD=n:file: the state before picture n. LOAD: the pictures up to n are not run then */
		static u8 state[3 << 20]; const char *e;
		if ((e = getenv("SAVE")) && atoi(e) == i) { clock_t t = clock(); u32 k = state_save(state, sizeof state, size); printf("STATE %s %u bytes %.0f ms\n", v[1], k, (clock() - t) * 1000. / CLOCKS_PER_SEC); FILE *f = fopen(strchr(e, ':') + 1, "wb"); fwrite(state, 1, k, f); fclose(f); }
		if ((e = getenv("LOAD")) && !i) { FILE *f = fopen(strchr(e, ':') + 1, "rb"); u32 k = fread(state, 1, sizeof state, f); fclose(f); clock_t t = clock(); int x = state_load(state, k, size); printf("LOADED %d %.0f ms\n", x, (clock() - t) * 1000. / CLOCKS_PER_SEC); i = atoi(e); last = 0; moved = 0; }
		if (every) screen_skip = i % every != every - 1;
		jag_frame(); if (screen_skip) continue;
		u32 h = 0; for (int y = 0; y < screen_h; y++) for (int x = 0; x < screen_w; x++) h = h * 31 + screen[y * SCREEN_W + x];
		moved += h != last; last = h; sum = sum * 33 + h;
		for (; r != sound_w; r++) { int s = sound_ring[(r & (SOUND_RING - 1)) * 2]; if (abs(s) > loud) loud = abs(s); }
	}
	static u8 seen[0x10000]; for (int y = 0; y < screen_h; y++) for (int x = 0; x < screen_w; x++) { u32 c = screen[y * SCREEN_W + x]; if (!seen[c]) seen[c] = 1, colours++; }
	snprintf(name, sizeof name, "%s.ppm", v[3]); shot(name);
	printf("%-28.28s pc %06X %dx%d colours %d moved %d/%d loud %d gpu %d@%06X dsp %d@%06X blits %u slow %.0f%% %.1f ms/frame\n", strrchr(v[1], '/') ? strrchr(v[1], '/') + 1 : v[1], cpu_get(16), screen_w, screen_h, colours, moved, frames, loud,
		RUNS(&gpu), gpu.pc, RUNS(&dsp), dsp.pc, blit_stats.blits, blit_stats.pixels ? blit_stats.slow * 100. / blit_stats.pixels : 0, (clock() - t) * 1000. / CLOCKS_PER_SEC / frames);
	if (every) printf("SUM %08X\n", sum);
	if (getenv("DUMP")) {
		for (int k = 0; k < 2; k++) { Risc *p = k ? &dsp : &gpu; snprintf(name, sizeof name, "%s.%s", v[3], k ? "dsp" : "gpu"); FILE *f = fopen(name, "wb"); for (u32 i = 0; i <= p->mask; i++) putc(p->ram[i ^ 1], f); fclose(f);
			for (int i = 0; i < 64; i++) printf("%s%c%d %08X", i % 8 ? " " : "\n  ", k ? 'd' : 'g', i, p->r[i]); }
		puts("");
		u32 at = tom[0x22 >> 1] << 16 | tom[0x20 >> 1], pc = cpu_get(16);
		printf("  vmode %04X vdb %d vde %d vp %d vi %d bg %04X int1 %02X sr %04X OLP %06X gflags %X gctrl %X dflags %X dctrl %X j2 %X code", tom[0x28 >> 1], tom[0x46 >> 1], tom[0x48 >> 1], tom[0x3E >> 1], tom[0x4E >> 1], tom[0x58 >> 1], tom[0x70], cpu_get(18), at, gpu.flags, gpu.ctrl, dsp.flags, dsp.ctrl, jer[0xA154 >> 1]);
		for (int i = -8; i < 12; i += 2) printf(i ? " %04X" : " [%04X]", bus_r16(pc + i, BLIT));
		puts("");
		for (int i = 0; i < 12 && at; i++) { u32 h = bus_r32(at, BLIT), l = bus_r32(at + 4, BLIT), t = l & 7, link = ((h & 0x7FF) << 8 | l >> 24) << 3;
			printf("  %06X: %08X %08X type %d y %d h %d link %06X", at, h, l, t, l >> 3 & 2047, l >> 14 & 1023, link); if (t < 2) printf(" | %08X %08X", bus_r32(at + 8, BLIT), bus_r32(at + 12, BLIT)); puts("");
			if (t == 4) break; at = t < 2 ? link : at + 8; }
	}
	return 0;
}
