/* What there is to hear: short effects, made here at the start, and music from the disc (demo/music.py or convert/convert.py) in a thread
   of its own. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "noise.h"
#define RATE 22050
static const char *const effects[4] = { "Treffer", "Block", "Nehmen", "Lade" }; static sfxhnd_t effect[4];
static uint8_t part[32768] __attribute__((aligned(32))); static char now[32], names[2][32], *volatile want = names[0];         /* want changes only as a whole */
 static file_t file = -1; static uint32_t left, whole, rate; static snd_stream_hnd_t stream = SND_STREAM_INVALID; static float loud = 1; static volatile float gain = 1; static volatile int over, once, idle = 1;
static void make(int n) {                               /* a dull hit, a slap, two bright notes, wood on wood */
    static const int length[4] = { 4400, 2600, 5200, 7600 }; int l = length[n]; int16_t *b = memalign(32, l * 2); if (!b) { effect[n] = SFXHND_INVALID; return; } float low = 0; uint32_t r = 77 + n;
    for (int i = 0; i < l; i++) {
        float t = i / (float)RATE, e = 1 - i / (float)l, v; r = r * 1664525 + 1013904223; float w = (int32_t)r / 2147483648.f;
        if (n == 0) { low += (w - low) * .16f; v = sinf(6.2832f * (95 - 160 * t) * t) * expf(-t * 18) + low * 1.6f * expf(-t * 30); }
        else if (n == 1) { low += (w - low) * .45f; v = low * expf(-t * 42) + .5f * sinf(6.2832f * 210 * t) * expf(-t * 45); }
        else if (n == 2) { float f = t < .085f ? 784 : 1175, q = t < .085f ? t : t - .085f; v = .42f * (sinf(6.2832f * f * t) + .3f * sinf(12.566f * f * t)) * expf(-q * 14); }
        else { low += (w - low) * (.05f + .05f * sinf(t * 60)); float q = t - .27f; v = low * 1.7f * e * (t < .27f) + (q > 0 ? (sinf(6.2832f * 170 * q) + low * 2) * expf(-q * 40) * .8f : 0); }
        v *= 24000 * (e < .1f ? e * 10 : 1); b[i] = v > 32000 ? 32000 : v < -32000 ? -32000 : (int16_t)v;
    }
    effect[n] = snd_sfx_load_raw_buf((char *)b, l * 2, RATE, 16, 1); free(b);
}
void noise_effect(const char *name) { for (int i = 0; i < 4; i++) if (!strcasecmp(name, effects[i]) && effect[i] != SFXHND_INVALID) snd_sfx_play(effect[i], 200, 128); }
static void *more(snd_stream_hnd_t h, int asked, int *got) {
    (void)h; if (asked > (int)sizeof part) asked = sizeof part; int n = 0;
    while (n < asked && file >= 0) { if (!left && once) { memset(part + n, 0x80, asked - n); n = asked; break; } if (!left) { fs_seek(file, 32, SEEK_SET); left = whole; } int k = asked - n; if (k > (int)left) k = left; k = fs_read(file, part + n, k); if (k <= 0) { memset(part + n, 0x80, asked - n); n = asked; break; } left -= k; n += k; }
    *got = n; return part;
}
static void *play(void *p) {
    (void)p; while (!over) {
        if (strcmp(now, want)) {
            if (file >= 0) { loud -= .05f; if (loud > 0) { snd_stream_volume(stream, (int)(loud * gain * 150)); snd_stream_poll(stream); thd_sleep(25); continue; } snd_stream_stop(stream); fs_close(file); file = -1; }
            strcpy(now, want); char path[48]; uint32_t head[8]; snprintf(path, sizeof path, "/cd/%.8s.PRM", now); for (char *c = path + 4; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            if (*now && (file = fs_open(path, O_RDONLY)) >= 0) {
                if (fs_read(file, head, 32) != 32 || memcmp(head, "PRM1", 4) || head[1] < 4000 || head[1] > 44100 || head[2] < 1024) { fs_close(file); file = -1; }
                else { rate = head[1]; whole = left = head[2]; loud = 1; snd_stream_start_adpcm(stream, rate, 0); snd_stream_volume(stream, (int)(gain * 150)); printf("[music] %s, %u bytes at %u\n", path, (unsigned)whole, (unsigned)rate); }
            }
        }
        if (file >= 0) { static float was; if (was != gain) snd_stream_volume(stream, (int)((was = gain) * 150)); snd_stream_poll(stream); }
        thd_sleep(40);
    } if (file >= 0) { snd_stream_stop(stream); fs_close(file); file = -1; } idle = 1; return NULL;
}
void noise_music(const char *name) { if (strncmp(want, name, 31)) { char *b = want == names[0] ? names[1] : names[0]; snprintf(b, 32, "%s", name); want = b; } }
void noise_loud(float how, int again) { gain = how < 0 ? 0 : how > 1.6f ? 1.6f : how; once = !again; }
void noise_open(void) { snd_stream_init(); stream = snd_stream_alloc(more, 16384); if (stream != SND_STREAM_INVALID) { idle = 0; thd_create(1, play, NULL); } }
void noise_close(void) { over = 1; while (!idle) thd_sleep(5); }
void noise_init(void) { snd_stream_init(); for (int i = 0; i < 4; i++) make(i); noise_open(); }
