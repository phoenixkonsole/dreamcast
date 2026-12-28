/* The voices of the Saturn on the AICA. It is the successor of the SCSP: pitch, envelopes, panning and the
 * oscillator for vibrato are the same, bit for bit. So a voice costs nothing but a few registers.
 *
 * The sound RAM exists twice in the memory of the AICA, once for samples of 16 bits and once for those of 8 bits,
 * as the byte order differs. Only what a playing voice needs is brought up to date.
 * Not possible: voices that modulate each other (they play plain), and the programs of the effect processor.
 * Part of the Saturn emulator, GPL v2 or later. */
#include <kos.h>
#include <dc/spu.h>
#include <dc/g2bus.h>
#include "saturn.h"
#include "dcdisc.h"

extern u8 *SoundRam;
static u16 now[32][12];                       /* what the registers hold, to write only changes */
static u8 sounding[32];
static int cd_used;
#define ROOM 2                                /* 6 dB below the loudest: many loud voices at once would be cut off */
int sound_off;                                /* the menu is open */

static void put(int n, int r, u16 v) {
	if (now[n][r] == v) return;
	now[n][r] = v; g2_fifo_wait();
	g2_write_32(0xA0700000 + n * 0x80 + r * 4, v);
}
static void upload(int kb, int bytes) {
	static u32 b[256] __attribute__((aligned(32)));
	const u32 *s = (u32 *)(SoundRam + kb * 1024);
	if (bytes) for (int i = 0; i < 256; i++) { u32 v = s[i]; b[i] = (v & 0x00FF00FF) << 8 | (v >> 8 & 0x00FF00FF); }
	spu_memload_sq((bytes ? 0x80000 : 0) + kb * 1024, bytes ? b : s, 1024);
	scsp_dirty[kb] &= bytes ? ~2 : ~1;
}
static void samples(const u16 *s) {           /* the part of the sound RAM that this voice plays */
	int bytes = s[0] >> 4 & 1; u32 a = (s[0] & 15) << 16 | s[1], n = bytes ? s[3] : s[3] * 2;
	if (s[0] & 0x180) return;
	if (!bytes) a &= ~1;
	for (u32 k = a >> 10; k <= (a + n + 1) >> 10; k++) if (scsp_dirty[k & 511] & (bytes ? 2 : 1)) upload(k & 511, bytes);
}
static u16 base(int n, const u16 *s, int key) {
	int bytes = s[0] >> 4 & 1; u32 a = ((s[0] & 15) << 16 | s[1]) & 0x7FFFF;
	if (bytes) a += 0x80000; else a &= ~1;
	put(n, 1, a & 0xFFFF);
	return (key ? 0x4000 : 0) | ((s[0] >> 7 & 3) == 1 ? 0x400 : 0) | (s[0] & 0x60 ? 0x200 : 0) | bytes << 7 | (a >> 16);
}
static void level(int n, const u16 *s) {
	int d = s[11] >> 13, pan = s[11] >> 8 & 31, e = s[11] >> 5 & 7;
	if (!d && !e && (s[10] & 7)) d = s[10] & 7;            /* only to be heard through the effects */
	else if (!d && e) { d = e; pan = s[11] & 31; }
	if (n > 31) return;
	put(n, 9, (d ? d * 2 + 1 : 0) << 8 | pan);
	put(n, 10, (s[6] & 0x100 ? 0 : s[6] & 0xFF) << 8 | 0x20);
}
static void all(int n, const u16 *s) {
	u32 end = s[3] ? s[3] : 1, loop = s[2] < end ? s[2] : 0;
	put(n, 2, loop); put(n, 3, end);
	put(n, 4, s[4] & 0xFFDF); put(n, 5, s[5] & 0x7FFF);
	put(n, 6, s[8] & 0x7BFF); put(n, 7, s[9]); put(n, 8, 0);
	level(n, s);
}
static void key(int n, u16 v) { now[n][0] = v & 0x7FFF; g2_fifo_wait(); g2_write_32(0xA0700000 + n * 0x80, v | 0x8000); }

void voice_init(void) {
	spu_disable();
	memset(now, 0xFF, sizeof now); memset(sounding, 0, sizeof sounding);
	for (int n = 0; n < 32; n++) for (int r = 11; r < 17; r++) { g2_fifo_wait(); g2_write_32(0xA0700000 + n * 0x80 + r * 4, r < 16 ? 0x1FFF : 0); }
	spu_master_mixer(15 - ROOM, 1);
	spu_cdda_volume(15, 15); spu_cdda_pan(0, 31);
}
void voice_exit(void) { spu_disable(); }
void voice_key_on(int n, const u16 *s) {
	if (sounding[n]) key(n, now[n][0] & ~0x4000);
	samples(s); all(n, s);
	if (s[0] & 0x100) { sounding[n] = 0; return; }        /* silence as a source */
	sounding[n] = 1;
	key(n, base(n, s, 1));
}
void voice_key_off(int n) { if (sounding[n]) { sounding[n] = 0; key(n, now[n][0] & ~0x4000); } }
void voice_stop(int n) { sounding[n] = 0; put(n, 5, 31); key(n, 0); }
void voice_ended(int n) { voice_key_off(n); }
void voice_reg(int n, int r, const u16 *s) {
	if (r <= 1 && sounding[n]) { samples(s); put(n, 0, base(n, s, 1)); }
	else if (r == 6 || r == 10 || r == 11) level(n, s);
	else all(n, s);
}
static int master = 15 - ROOM;
void voice_master(int v) { master = v > ROOM ? v - ROOM : v ? 1 : 0; if (!sound_off) spu_master_mixer(master, 1); }
void sound_pause(int on) { sound_off = on; spu_master_mixer(on ? 0 : master, 1); }
void voice_frame(void) {
	for (int n = 0; n < 32; n++) { const u16 *s = sounding[n] ? scsp_voice(n) : NULL; if (s) samples(s); }
	/* music from the disc comes in through the effect inputs of voices 16 and 17 */
	extern const u16 *scsp_slot(int n);
	int l = scsp_slot(16)[11] >> 5 & 7, r = scsp_slot(17)[11] >> 5 & 7; static int was = -1;
	if (l | r) cd_used = 1;
	int v = cd_used ? (l ? l * 2 + 1 : 0) << 4 | (r ? r * 2 + 1 : 0) : 0xFF;
	if (v != was) { was = v; spu_cdda_volume(v >> 4, v & 15); }
}
