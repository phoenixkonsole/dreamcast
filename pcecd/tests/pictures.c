/* Random pictures: memory, registers, sprites, both chips of the SuperGrafx with windows and priorities. Prints a sum for each, to compare
 * two versions of ../sys/video.c:  cc -O2 -I../sys pictures.c -o new && ./new 4000
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include "../sys/video.c"
Pce pce; Cpu cpu; void (*st_io)(void *, u32);
static u32 seed; static u32 rnd(u32 n) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed >> 3) % n; }
static u64 sum; static void add(u32 x) { sum = (sum ^ x) * 1099511628211ull; }
void cpu_run(s32 n) { (void)n; if (!rnd(40)) { const int c = pce.sgx ? rnd(2) : 0, r = rnd(3); vdc_write(c, 0, 7 + r % 2); vdc_write(c, 2, rnd(256)); vdc_write(c, 3, rnd(2)); if (!rnd(4)) vce.win[rnd(2)] = rnd(400); if (!rnd(4)) vce.prio[rnd(2)] = rnd(256); } }
void cdu_line(void) { }
int main(int argc, char **argv) {
	const int n = argc > 1 ? atoi(argv[1]) : 1000; picture = calloc(PITCH * LINES, 2);
	for (int t = 1; t <= n; t++) {
		seed = t * 2654435761u | 1; sum = 14695981039346656037ull; pce.sgx = t & 1; video_reset();
		const int thin = rnd(3);
		for (int c = 0; c < 2; c++) {
			for (int i = 0; i < 0x8000; i++) { u32 w = rnd(65536); if (thin) w &= rnd(65536); if (thin == 2 && (i >> 4) % 3) w = 0; vdc[c].vram[i] = w; }
			for (int i = 0; i < 64; i++) { u16 *q = vdc[c].vram + 0x7F00 + i * 4; q[0] = 40 + rnd(280); q[1] = rnd(340); }
			static const u16 r[][2] = { { 5, 0 }, { 6, 0 }, { 7, 0 }, { 8, 0 }, { 9, 0 }, { 10, 0x0202 }, { 11, 0x041F }, { 12, 0x0D02 }, { 13, 0x00EF }, { 14, 3 }, { 19, 0x7F00 }, { 15, 0x10 } };
			for (unsigned i = 0; i < sizeof r / sizeof *r; i++) { u32 w = r[i][1]; if (i == 0) w = rnd(8) ? 0xC0 | rnd(16) : rnd(256); else if (i < 5) w = rnd(i == 4 ? 256 : 512); else if (i == 6 && rnd(2)) w = 0x0400 | (27 + rnd(40)); vdc_write(c, 0, r[i][0]); vdc_write(c, 2, w); vdc_write(c, 3, w >> 8); }
		}
		video_cells(); for (int i = 0; i < 512; i++) vce.color[i] = rnd(512); video_colors();
		vce.prio[0] = rnd(256); vce.prio[1] = rnd(256); vce.win[0] = rnd(2) ? 0 : rnd(400); vce.win[1] = rnd(2) ? 0 : rnd(400);
		for (int f = 0; f < 3; f++) { video_frame(f != 1); add(vdc[0].status | vdc[1].status << 8 | cpu.irq << 16); for (int y = 0; y < LINES; y++) for (int x = 0; x < line_info[y].width; x++) add(picture[y * PITCH + 8 + x]); }
		printf("%d %016llx\n", t, (unsigned long long)sum);
	}
	return 0;
}
