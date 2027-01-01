// Random notes for the YM2610 and for ymfm (https://github.com/aaronsgiles/ymfm, BSD), sample by sample.
//   c++ -I PATH/ymfm/src -I ../sys -I ../../engine/yabause tests/ymtest.cpp PATH/ymfm/src/ymfm_{opn,adpcm,ssg}.cpp ym2610.o
// (c) 2026 Pascal Papara. GPL v2 or later.
#include <cstdlib>
#include <cmath>
#include "ymfm_opn.h"
extern "C" {
#include "neo.h"
struct Neo neo;
void sound_catch_up(void) { }
const u8 *pcm_part(int, u32 at) { extern u8 pcm[]; return pcm + (at & 0xFFFFF); }
}
u8 pcm[1 << 20];
struct Wires : ymfm::ymfm_interface { uint8_t ymfm_external_read(ymfm::access_class, uint32_t a) override { return a < sizeof pcm ? pcm[a] : 0x80; } };
static Wires wires; static ymfm::ym2610 *chip;
static void put(int port, int a, int v) { ym_write(port * 2, a); ym_write(port * 2 + 1, v); chip->write(port * 2, a); chip->write(port * 2 + 1, v); }
static int rnd(int n) { return rand() % n; }
int main(int argc, char **argv) {
	int bad = 0; const char *names[] = { "FM", "FM, slow wave", "FM, repeated envelope", "ADPCM-A", "ADPCM-B", "square" };
	srand(1); for (auto &b : pcm) b = rand() >> 8;
	neo.pcm[0] = neo.pcm[1] = pcm; neo.pcm_size[0] = neo.pcm_size[1] = sizeof pcm;
	for (int kind = 0; kind < 6; kind++) {
		double sum = 0, err = 0, own = 0, both = 0; int most = 0; long n = 0;
		for (int t = 0; t < 40; t++) {
			srand(100 * kind + t); chip = new ymfm::ym2610(wires); chip->reset(); chip->set_fidelity(ymfm::OPN_FIDELITY_MIN); ym_reset();
			put(0, 7, 0x3F); if (kind == 5) { put(0, 7, 0x38); for (int c = 0; c < 3; c++) { put(0, 8 + c, 9); put(0, 2 * c + 1, 1); } }
			for (int step = 0; step < 60; step++) {
				if (kind < 3) {
					int c = rnd(4), p = c >> 1, k = 1 + (c & 1);
					if (kind == 1 && !rnd(3)) put(0, 0x22, rnd(16));
					for (int i = 0; i < 16; i += 4) {
						put(p, 0x30 + i + k, rnd(128)); put(p, 0x40 + i + k, rnd(3) ? rnd(40) : rnd(128)); put(p, 0x50 + i + k, (rnd(4) << 6) | (rnd(2) ? 31 : rnd(32)));
						put(p, 0x60 + i + k, rnd(32) | (kind == 1 ? rnd(2) << 7 : 0)); put(p, 0x70 + i + k, rnd(32)); put(p, 0x80 + i + k, rnd(256)); put(p, 0x90 + i + k, kind == 2 && !rnd(4) ? rnd(16) : 0);
					}
					put(p, 0xA4 + k, rnd(64)); put(p, 0xA0 + k, rnd(256)); put(p, 0xB0 + k, rnd(64)); put(p, 0xB4 + k, 0xC0 | (kind == 1 ? rnd(64) & 0x37 : 0));
					put(0, 0x28, rnd(3) ? (p << 2) | k | (rnd(4) ? 0xF0 : rnd(16) << 4) : (rnd(2) * 4) | (1 + rnd(2)));
				} else if (kind == 3) {
					int c = rnd(6); put(1, 1, 63 - rnd(8)); put(1, 8 + c, 0xC0 | rnd(32)); int a = rnd(4000); put(1, 0x10 + c, a); put(1, 0x18 + c, a >> 8); a += rnd(20); put(1, 0x20 + c, a); put(1, 0x28 + c, a >> 8);
					put(1, 0, 1 << c);
				} else if (kind == 4) {
					if (!rnd(3)) { put(0, 0x10, 1); put(0, 0x11, 0xC0); int a = rnd(4000); put(0, 0x12, a); put(0, 0x13, a >> 8); a += rnd(10); put(0, 0x14, a); put(0, 0x15, a >> 8); put(0, 0x10, rnd(2) ? 0x80 : 0x90); }
					put(0, 0x19, rnd(256)); put(0, 0x1A, rnd(256)); put(0, 0x1B, rnd(256));
				} else {
					int c = rnd(3); put(0, 2 * c, rnd(256)); put(0, 2 * c + 1, 1 + rnd(4)); put(0, 8 + c, 1 + rnd(16));  if (!rnd(4)) put(0, 6, rnd(32)); if (!rnd(6)) { put(0, 11, rnd(256)); put(0, 12, rnd(4)); put(0, 13, rnd(16)); }
				}
				int len = 1 + rnd(1500); s16 l[1500], r[1500]; ym_samples(l, r, len);
				for (int i = 0; i < len; i++) {
					ymfm::ym2610::output_data o; chip->generate(&o, 1);
					int a = kind == 5 ? o.data[2] * 3 / 8 : ymfm::clamp(o.data[0], -32768, 32767), d = abs(a - l[i]); if (d > most) { most = d; if (argc > 1 && kind == atoi(argv[1])) printf("  %d %d.%d+%d: %d for %d\n", kind, t, step, i, l[i], a); }
					sum += (double)a * a; err += (double)d * d; own += (double)l[i] * l[i]; both += (double)a * l[i]; n++;
				}
			}
			delete chip;
		}
		double same = both / sqrt(sum * own + 1), db = 10 * log10((err + 1e-9) / (sum + 1));
		printf("%-20s largest difference %5d, error %6.1f dB, alike %.4f, loudness %.3f\n", names[kind], most, db, same, sqrt(own / (sum + 1)));
		if (same < 0.98) bad = 1;
	}
	return bad;
}
