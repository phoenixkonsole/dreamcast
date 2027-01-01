/* The sound: a ring in the memory of the AICA that two of its voices play without end. No program runs on the ARM.
 * The pitch follows the fill by a thousandth at a time, so the picture gives the beat and the sound never tears.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <dc/spu.h>
#include <dc/g2bus.h>
#include <string.h>
#include "dc.h"
#define RING 8192                              /* samples */
#define LEFT 0x10000
#define RIGHT (LEFT + RING * 2)
#define WANTED 2200
int sound_fill, sound_holes;
static int at, fine, music = 15, paused; static s16 half[2][RING] __attribute__((aligned(32)));

static void reg(int voice, int r, u32 v) { g2_fifo_wait(); g2_write_32(0xA0700000 + voice * 0x80 + r * 4, v); }
static void pitch(int k) { for (int v = 0; v < 2; v++) reg(v, 6, k < 0 ? 0xF << 11 | (1024 + k * 2) : k); }      /* k thousandths above 44100 */
static int playing_at(void) { g2_fifo_wait(); g2_write_32(0xA070280C, 0); g2_fifo_wait(); return g2_read_32(0xA0702814) & 0xFFFF; }
static void start(void) {
	for (int v = 0; v < 2; v++) {
		const u32 a = v ? RIGHT : LEFT;
		reg(v, 1, a & 0xFFFF); reg(v, 2, 0); reg(v, 3, RING); reg(v, 4, 0x1F); reg(v, 5, 0x1F); reg(v, 6, 0); reg(v, 7, 0); reg(v, 8, 0);
		reg(v, 9, 0xF00 | (v ? 0x0F : 0x1F)); reg(v, 10, 0x24);
	}
	reg(0, 0, 0x4000 | 0x200 | LEFT >> 16); reg(1, 0, 0xC000 | 0x200 | RIGHT >> 16);      /* the last bit starts both at once */
	at = WANTED;
}
int sound_init(void) {
	spu_disable();
	for (int v = 0; v < 64; v++) { reg(v, 0, 0x8000); for (int r = 11; r < 17; r++) reg(v, r, r < 16 ? 0x1FFF : 0); }
	spu_memset_sq(LEFT, 0, RING * 4);
	spu_master_mixer(15, 1); sound_music(15); spu_cdda_pan(0, 31);
	start();
	return 0;
}
void sound_music(int v) { music = v; spu_cdda_volume(v, v); }
void sound_pause(int on) { if (paused == on) return; paused = on; spu_master_mixer(on ? 0 : 15, 1); if (!on) { spu_memset_sq(LEFT, 0, RING * 4); at = (playing_at() + WANTED) & (RING - 1) & ~15; } }
static void copy(int from, int n) {            /* n and from in blocks of 16 samples */
	spu_memload_sq(LEFT + from * 2, half[0] + from, n * 2); spu_memload_sq(RIGHT + from * 2, half[1] + from, n * 2);
}
void sound_put(const s16 *s, int n) {
	static int sent;                              /* up to here the memory of the AICA has it: whole blocks */
	const int p = playing_at(); int fill = (at - p) & (RING - 1);
	if (fill > RING * 3 / 4) { sound_holes++; at = (p + WANTED) & (RING - 1) & ~15; sent = at; fill = WANTED; }      /* it was overtaken */
	if (fill + n > RING - 512) { sound_fill = fill; return; }
	for (int i = 0; i < n; i++) { const int k = (at + i) & (RING - 1); half[0][k] = s[i * 2]; half[1][k] = s[i * 2 + 1]; }
	sent = at & ~15; const int end = (at + n) & (RING - 1), stop = (end + 15) & ~15;      /* the block that is not full goes out as well, and again next time */
	if (stop > sent) copy(sent, stop - sent); else { copy(sent, RING - sent); if (stop) copy(0, stop); }
	at = end; sound_fill = fill;
	int k = (fill - WANTED) / 128; if (k > 9) k = 9; if (k < -9) k = -9;
	if (k != fine) { fine += k > fine ? 1 : -1; pitch(fine); }
}
