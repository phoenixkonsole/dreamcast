/* Discs on the PC: CUE with BIN or WAV, ISO. Music is mixed in here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cd.h"
static struct { FILE *f; long at; int size, skip; } src[99];
static u32 m_at, m_from, m_to; static int m_on, m_loop, m_pause, m_vol = 1024, tray;
static const char *next_disc; static int next_at;
static CdTrack *find(u32 lba) { for (int i = 0; i < cddisc.tracks; i++) if (lba >= cddisc.track[i].lba && lba < cddisc.track[i].lba + cddisc.track[i].sectors) return cddisc.track + i; return NULL; }
int cdisc_read(u32 lba, u8 *to) {
	CdTrack *t = find(lba); memset(to, 0, 2048); if (!t || !t->data) return -1;
	int i = t - cddisc.track; fseek(src[i].f, src[i].at + (long)(lba - t->lba) * src[i].size + src[i].skip, SEEK_SET); return fread(to, 1, 2048, src[i].f) ? 1 : -1;
}
void cdisc_ahead(u32 lba) { }
void cdisc_music(u32 from, u32 to, int loop) { m_from = m_at = from; m_to = to; m_loop = loop; m_on = 1; m_pause = 0; }
void cdisc_music_pause(int on) { m_pause = on; }
void cdisc_music_stop(void) { m_on = 0; }
int cdisc_music_at(void) { return m_on ? (int)m_at : -1; }
void cdisc_volume(int v) { m_vol = v; }
int cdisc_tray(void) { return tray; }
static int open_disc(const char *path) {
	char line[600], file[1200], dir[600] = ""; const char *slash = strrchr(path, '/'); if (slash) { memcpy(dir, path, slash - path + 1); dir[slash - path + 1] = 0; }
	memset(&cddisc, 0, sizeof cddisc); FILE *f = fopen(path, "rb"); if (!f) return -1;
	if (!strcasecmp(path + strlen(path) - 4, ".iso")) {
		fseek(f, 0, SEEK_END); long n = ftell(f); src[0].f = f; src[0].size = 2048; src[0].at = src[0].skip = 0;
		cddisc.tracks = 1; cddisc.track[0] = (CdTrack){ 1, 1, 0, (u32)(n + 2047) / 2048 }; cddisc.leadout = cddisc.track[0].sectors;
	} else {
		FILE *b = NULL; u32 base = 0, len = 0, gap = 0, after = 0; int n = 0, size = 2352, wav = 0;
		while (fgets(line, sizeof line, f)) {
			char *q = strchr(line, '"'), kind[32]; int no, m, s, r;
			if (strstr(line, "FILE") && q) {
				if (n) { cddisc.track[n - 1].sectors = base + len - cddisc.track[n - 1].lba; } base += len;
				*strchr(q + 1, '"') = 0; snprintf(file, sizeof file, "%s%s", dir, q + 1); if (!(b = fopen(file, "rb"))) { perror(file); return -1; }
				fseek(b, 0, SEEK_END); len = ftell(b); wav = !strcasecmp(file + strlen(file) - 4, ".wav") ? 44 : 0; if (wav) len -= 44;
				len = 0 + len; size = 0;
			} else if (sscanf(line, " TRACK %d %31s", &no, kind) == 2) {
				int data = strncmp(kind, "AUDIO", 5) != 0, sz = strstr(kind, "2048") ? 2048 : 2352; if (!size) { size = sz; len = (len + sz - 1) / sz; }
				cddisc.track[n].number = no; cddisc.track[n].data = data; src[n].f = b; src[n].size = sz; src[n].skip = sz == 2048 ? 0 : strstr(kind, "MODE2") ? 24 : 16; if (!data) src[n].skip = wav; n++; cddisc.tracks = n; gap = 0; base += after; after = 0;
			} else if (sscanf(line, " POSTGAP %d:%d:%d", &m, &s, &r) == 3) after = m * 4500 + s * 75 + r;
			else if (sscanf(line, " PREGAP %d:%d:%d", &m, &s, &r) == 3) { gap = m * 4500 + s * 75 + r; base += gap; if (n > 1) cddisc.track[n - 2].sectors = 0; }
			else if (sscanf(line, " INDEX %d %d:%d:%d", &no, &m, &s, &r) == 4 && no == 1) {
				u32 at = m * 4500 + s * 75 + r; cddisc.track[n - 1].lba = base + at; src[n - 1].at = (long)at * src[n - 1].size;
				if (n > 1) cddisc.track[n - 2].sectors = base + at - gap - cddisc.track[n - 2].lba;
			}
		}
		cddisc.leadout = base + len; if (n) cddisc.track[n - 1].sectors = cddisc.leadout - cddisc.track[n - 1].lba;
	}
	memcpy(cddisc.id, "MCD1", 4); u8 s[2048]; if (cdisc_read(0, s) != 1) return -1;
	if (memcmp(s, "SEGA", 4)) { fprintf(stderr, "no disc of the Mega CD\n"); return -1; }
	int j = memchr(s + 0x1F0, 'J', 4) != NULL, u = memchr(s + 0x1F0, 'U', 4) != NULL, e = memchr(s + 0x1F0, 'E', 4) != NULL; md.overseas = u || !j; md.pal = e && !u && !j;
	return 0;
}
void swap_disc(const char *path, int at) { next_disc = path; next_at = at; }
int load_disc(const char *path) { return open_disc(path) ? -1 : md_start(NULL, 0, MD_CD | (getenv("CD32X") ? MD_32X : 0)); }
int sound_extra(s16 *mix, int n) {                /* what the two chips of the Mega CD play is mixed into the sound of the PC version */
	if (next_disc && md.frame == next_at) { tray = 1; m_on = 0; } if (next_disc && md.frame == next_at + 120) { open_disc(next_disc); tray = 0; next_disc = NULL; }
	static double cda; double by = 44100. / (md.pal ? 26400 : 26640);
	for (int i = 0; i < n; i++) {
		int k = pcm_count ? i * pcm_count / n : 0, l = mix[i * 2], r = mix[i * 2 + 1]; if (pcm_count) { l += pcm_buf[k * 2] >> 1; r += pcm_buf[k * 2 + 1] >> 1; }
		if (m_on && !m_pause) {
			CdTrack *t = find(m_at); s16 v[2] = { 0, 0 };
			if (t && !t->data) { int c = t - cddisc.track; fseek(src[c].f, src[c].skip + src[c].at + (long)(m_at - t->lba) * 2352 + (int)cda * 4, SEEK_SET); if (fread(v, 4, 1, src[c].f) != 1) v[0] = v[1] = 0; }
			l += v[0] * m_vol >> 11; r += v[1] * m_vol >> 11; cda += by;
			if (cda >= 588) { cda -= 588; if (++m_at >= m_to) { if (m_loop) m_at = m_from; else m_on = 0; } }
		}
		mix[i * 2] = l > 32767 ? 32767 : l < -32768 ? -32768 : l; mix[i * 2 + 1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
	}
	return 1;
}
int cd_sub_trace(char *t) {
	t += sprintf(t, "sub: pc %06x, sr %04x, reset %d, bus %d, mask %x, pending %x, mode %d ret %d dmna %d, sectors %d left %u, d0 %08x a0 %08x a7 %08x\n", m68k_pc(&cpu_sub), m68k_sr(&cpu_sub), cd.sub_reset, cd.sub_bus, cd.r[0x19], cd.irq, cd.mode1m, cd.ret, cd.dmna, cd.dc.count, cd.dc.left, cpu_sub.D[0], cpu_sub.A[0], cpu_sub.A[7]);
	for (int i = 8; i < 24; i++) t += sprintf(t, "%04x ", cd.r[i]);
	return sprintf(t, "\n");
}
