// IMA-ADPCM für tools/make_music.py: liest PCM16 mono von stdin, schreibt 4-Bit-Codes, unteres Halbbyte zuerst.
// Der Rückgabestrom endet mit dem Rauschabstand auf stderr.
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>
#include "../src/adpcm.h"
int main() {
    std::vector<int16_t> in;
    int16_t s;
    while (fread(&s, 2, 1, stdin)) in.push_back(s);
    adpcm::State a;
    double signal = 0, noise = 0;
    uint8_t byte = 0;
    for (size_t k = 0; k < in.size(); ++k) {
        const int step = adpcm::STEP[a.index];
        int d = in[k] - a.value, code = 0;
        if (d < 0) { code = 8; d = -d; }
        if (d >= step) { code |= 4; d -= step; }
        if (d >= step / 2) { code |= 2; d -= step / 2; }
        if (d >= step / 4) code |= 1;
        const int out = a.next(code);
        signal += double(in[k]) * in[k];
        noise += double(in[k] - out) * (in[k] - out);
        if (k & 1) putchar(byte | code << 4); else byte = uint8_t(code);
    }
    fprintf(stderr, "%.1f", 10 * log10(signal / (noise + 1)));
}
