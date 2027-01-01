/* The emulator on a PC: no window, no sound. Plays a disc for some frames, writes pictures of them and
 * says what the machine is doing. It is the reference the Dreamcast version is compared with.
 *
 *   host FOLDER FRAMES [OUT_PREFIX] [-every N] [-keys "60:start 90:a"] [-state N] [-write N FILE] [-dump FILE]
 *
 * -dump writes the high work RAM after the last frame, as the Saturn sees it (dc/dis.sh). -write packs the state of that picture into a file; STATE_FILE of ../Makefile starts the Dreamcast version there. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sh2core.h"
#include "sh2int.h"
#include "vdp1.h"
#include "vdp2.h"
#include "cs2.h"
#include "cdbase.h"
#include "m68kc68k.h"
#include "peripheral.h"
#include "vidsoft.h"
#include "titan/titan.h"
#include "scsp.h"
#include "saturn.h"
#include "disc.h"
#include "yabause.h"
int jit_quiet_lines(void) { return 0; }        /* only the JIT leaves out the function for the end of a line, see sh2jit.c */
void jit_lines_gone(int n) { (void)n; }

SH2Interface_struct *SH2CoreList[] = { &SH2Interpreter, NULL };
VideoInterface_struct *VIDCoreList[] = { &VIDSoft, NULL };
CDInterface *CDCoreList[] = { &SaturnDisc, NULL };
PerInterface_struct *PERCoreList[] = { &PERDummy, NULL };
M68K_struct *M68KCoreList[] = { &M68KC68K, NULL };
void YuiSwapBuffers(void) { }
void YuiErrorMsg(const char *s) { fprintf(stderr, "error: %s\n", s); }
u8 *saturn_ram(void) { return calloc(2, 0x100000); }
static const char *folder; static FILE *data;
void voice_init(void) { } void voice_exit(void) { } void voice_stop(int n) { } void voice_ended(int n) { }
static int verbose;
void voice_key_on(int n, const u16 *s) { if (verbose) printf("voice %d on: start %05x loop %04x end %04x pitch %04x level %04x\n", n, (s[0] & 15) << 16 | s[1], s[2], s[3], s[8], s[11]); }
void voice_key_off(int n) { if (verbose) printf("voice %d off\n", n); }
void voice_reg(int n, int r, const u16 *s) { } void voice_master(int v) { } void voice_frame(void) { }

int disc_open(DiscIndex *d) {
	char name[512]; snprintf(name, sizeof name, "%s/SATURN.TOC", folder);
	FILE *f = fopen(name, "rb"); if (!f || !fread(d, 1, sizeof *d, f)) return -1; fclose(f);
	snprintf(name, sizeof name, "%s/SATURN.DAT", folder);
	return (data = fopen(name, "rb")) ? 0 : -1;
}
int disc_data(u32 n, void *to) { if (n >= disc.sectors) return 0; fseek(data, (long)n * disc.size, SEEK_SET); return fread(to, disc.size, 1, data); }
void disc_ahead(u32 n) { }
void disc_music(const DiscTrack *t, u32 fad, u32 end) { static int last; if (verbose && last != t->number) printf("music: track %d, native %d\n", last = t->number, t->native); }
void disc_music_stop(void) { }
int disc_tray(void) { return 0; }

SH2_struct *sh2_context(int slave) { return calloc(1, sizeof(SH2_struct)); }
/* no threads */
int YabThreadStart(unsigned id, void (*f)(void *), void *a) { return -1; } void YabThreadSleep(void) { } void YabThreadWake(unsigned id) { } void YabThreadWait(unsigned id) { } void YabThreadYield(void) { } void YabThreadRemoteSleep(unsigned id) { }

static void picture(const char *name) {
	int w, h, i; VIDCore->GetNativeResolution(&w, &h, &i); VIDCore->GetGlSize(&w, &h);
	extern pixel_t *dispbuffer;
	FILE *f = fopen(name, "wb"); if (!f) return;
	fprintf(f, "P6 %d %d 255\n", w, h);
	for (int n = 0; n < w * h; n++) { u32 c = dispbuffer[n]; fputc(c & 255, f); fputc(c >> 8 & 255, f); fputc(c >> 16 & 255, f); }
	fclose(f);
}
int main(int n, char **a) {
	int frames = n > 2 ? atoi(a[2]) : 60, every = 0, state = 0, put = 0; const char *put_name = NULL, *get_name = NULL, *dump = NULL;
	const char *out = n > 3 && a[3][0] != '-' ? a[3] : NULL, *keys = "";
	for (int i = 3; i < n; i++) {
		if (!strcmp(a[i], "-every")) every = atoi(a[++i]);
		else if (!strcmp(a[i], "-keys")) keys = a[++i];
		else if (!strcmp(a[i], "-state")) state = atoi(a[++i]);
		else if (!strcmp(a[i], "-write")) { put = atoi(a[++i]); put_name = a[++i]; }
		else if (!strcmp(a[i], "-dump")) dump = a[++i];
		else if (!strcmp(a[i], "-read")) get_name = a[++i];
		else if (!strcmp(a[i], "-v")) verbose = 1;
	}
	folder = a[1];
	int r = saturn_init(0, -1);
	printf("start: %d %s\n", r, saturn_error ? saturn_error : "");
	if (r) return 1;
	PerPad_struct *pad = PerPadAdd(&PORTDATA1);
	void *st = NULL; size_t size = 0;
	if (get_name) { static u8 all[8 << 20]; FILE *i = fopen(get_name, "rb"); size_t n = i ? fread(all, 1, sizeof all, i) : 0; printf("read %d\n", saturn_unpack(all, n)); }
	for (int f = 1; f <= frames; f++) {
		pad->padbits[0] = pad->padbits[1] = 0xFF;
		for (const char *k = keys; *k; ) {          /* FRAME:BUTTON, held for 6 frames */
			char b[16] = ""; int at = 0, len = 0;
			if (sscanf(k, " %d:%15s%n", &at, b, &len) < 2) break;
			k += len;
			if (f < at || f >= at + 6) continue;
			static const struct { const char *n; u8 i, m; } B[] = { {"right",0,0x80},{"left",0,0x40},{"down",0,0x20},{"up",0,0x10},{"start",0,8},{"a",0,4},{"c",0,2},{"b",0,1},{"r",1,0x80},{"x",1,0x40},{"y",1,0x20},{"z",1,0x10},{"l",1,8} };
			for (int i = 0; i < 13; i++) if (!strcmp(b, B[i].n)) pad->padbits[B[i].i] &= ~B[i].m;
		}
		saturn_frame();
		if (getenv("SUMS") && f == atoi(getenv("SUMS"))) { extern void saturn_sums(void); saturn_sums(); }
		if (state && f == state) { st = malloc(8 << 20); size = saturn_pack(st, 8 << 20); printf("save %zu bytes\n", size); }
		if (put && f == put) { void *p = malloc(8 << 20); size_t n = saturn_pack(p, 8 << 20); FILE *o = fopen(put_name, "wb"); if (!o || fwrite(p, n, 1, o) != 1) return 1; fclose(o); free(p); }
		if (state && f == state + 30) { printf("load %d\n", saturn_unpack(st, size)); state = 0; }
		if (out && every && f % every == 0) { char name[256]; snprintf(name, sizeof name, "%s%04d.ppm", out, f); picture(name); }
	}
	if (out && !every) picture(out);
	if (dump) { FILE *o = fopen(dump, "wb"); if (!o) return 1; for (int i = 0; i < 0x100000; i++) fputc(HighWram[i ^ 1], o); fclose(o); }
	printf("PC %08X slave %d %08X  BGON %04X TVMD %04X\n", MSH2->regs.PC, yabsys.IsSSH2Running, SSH2->regs.PC, Vdp2Regs->BGON, Vdp2Regs->TVMD);
	return 0;
}
