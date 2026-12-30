/* Boreout DC: sound. Files: tools/bdata/sound.py, SNS1 and RLM1 as in our other games. GPL v3 */
#include <kos.h>
#include <dc/sound/aica_comm.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <stdlib.h>
#include <string.h>
#include "sound.h"
#define PARTS 9
typedef struct { uint32_t id, rate, at, bytes, loop; } SoundRec;
typedef struct { uint32_t at, bytes, rate; float r0, f0, r1, f1, level, revs[16], pedal[8], gear[7]; } PartRec;
_Static_assert(sizeof(PartRec) == 156, "records");
typedef struct { int ch; sfxhnd_t s; int last; } Loop;
static void *(*get)(const char *, size_t *); static sfxhnd_t snd[NSND], esnd[PARTS]; static int rate_of[NSND]; static PartRec part[PARTS]; static int nparts;
static Loop eng[PARTS], other, loops[4]; static snd_stream_hnd_t stream = SND_STREAM_INVALID; static uint8_t *songfile; static const uint8_t *song; static uint32_t songbytes, songat;

static void *music_cb(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32))); (void)h; const int n = want < (int)sizeof b ? want : (int)sizeof b; *got = n; if (!song) { memset(b, 0, n); return b; }
    for (int k = 0; k < n; ) { uint32_t m = songbytes - songat; if (m > (uint32_t)(n - k)) m = n - k; memcpy(b + k, song + songat, m); k += m; songat += m; if (songat >= songbytes) songat = 0; }
    return b;
}
void sound_music(const char *file) {
    if (stream == SND_STREAM_INVALID) return; if (song) snd_stream_stop(stream); song = NULL; free(songfile); songfile = NULL; if (!file) return;
    size_t size; uint32_t w[2]; if (!(songfile = get(file, &size))) return; if (size > 96) memcpy(w, songfile + 4, 8);
    if (size <= 96 || memcmp(songfile, "RLM1", 4) || w[0] < 8000 || w[0] > 44100 || w[1] < 4096 || w[1] > size - 32) { free(songfile); songfile = NULL; return; }
    song = songfile + 32; songbytes = w[1] & ~31u; songat = 0; snd_stream_start_adpcm(stream, w[0], 0); snd_stream_volume(stream, 150);
}
static void loop_set(Loop *l, sfxhnd_t s, int rate) {
    if (l->ch < 0) { if (s == SFXHND_INVALID) return; l->ch = snd_sfx_chn_alloc(); } else snd_sfx_stop(l->ch);
    l->s = s; l->last = 0; if (l->ch < 0 || s == SFXHND_INVALID) return; sfx_play_data_t d = { .chn = l->ch, .idx = s, .vol = 0, .pan = 128, .loop = 1, .freq = rate }; snd_sfx_play_ex(&d);
}
static void loop_at(Loop *l, float hz, float vol, int pan) {
    int v = clampf(vol, 0, 255); if (l->ch < 0 || l->s == SFXHND_INVALID || (!v && !l->last)) return; l->last = v;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan); cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = l->ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN; chan->freq = (int)clampf(hz, 200, 88200); chan->vol = v; chan->pan = pan; snd_sh4_to_aica(tmp, cmd->size);
}
void sound_play(int s, int vol) { if (s >= 0 && s < NSND && snd[s] != SFXHND_INVALID) snd_sfx_play(snd[s], vol, 128); }
void sound_init(void *(*load)(const char *, size_t *)) {
    get = load; for (int i = 0; i < NSND; i++) snd[i] = SFXHND_INVALID; for (int i = 0; i < PARTS; i++) { esnd[i] = SFXHND_INVALID; eng[i] = (Loop){ -1, SFXHND_INVALID, 0 }; } other = (Loop){ -1, SFXHND_INVALID, 0 }; for (int i = 0; i < 4; i++) loops[i] = other;
    if (snd_stream_init() < 0) return; stream = snd_stream_alloc(music_cb, 16384); size_t size; char *f = load("SOUNDS.BIN", &size); if (!f) return; uint32_t many = 0; if (size > 8) memcpy(&many, f + 4, 4); const SoundRec *r = (const SoundRec *)(f + 8);
    if (size > 8 && !memcmp(f, "SNS1", 4) && many < 64 && 8 + many * sizeof *r <= size) for (uint32_t i = 0; i < many; i++, r++) { if (r->id >= NSND || r->at > size || r->bytes > size - r->at || r->at & 31 || !r->bytes) continue; snd[r->id] = snd_sfx_load_raw_buf(f + r->at, r->bytes, r->rate & 0xffff, r->rate >> 31 ? 4 : 16, 1); rate_of[r->id] = r->rate & 0xffff; }
    free(f); for (int i = 0; i < 4; i++) loop_set(&loops[i], snd[i], rate_of[i]);
}
void sound_engine(const char *file) {
    for (int i = 0; i < PARTS; i++) { loop_set(&eng[i], SFXHND_INVALID, 0); if (i == 0) loop_set(&other, SFXHND_INVALID, 0); if (esnd[i] != SFXHND_INVALID) snd_sfx_unload(esnd[i]); esnd[i] = SFXHND_INVALID; } nparts = 0; if (!file) return;
    size_t size; char *f = get(file, &size); if (!f) return; uint32_t n = 0; if (size > 32) memcpy(&n, f + 4, 4);
    if (size > 32 && !memcmp(f, "BDE1", 4) && n <= PARTS && 32 + n * sizeof(PartRec) <= size) { memcpy(part, f + 32, n * sizeof(PartRec)); for (uint32_t i = 0; i < n; i++) { const PartRec *p = &part[i]; if (p->at > size || p->bytes > size - p->at || p->at & 31 || p->bytes < 64 || p->r1 <= p->r0) break; esnd[i] = snd_sfx_load_raw_buf(f + p->at, p->bytes, p->rate, 16, 1); loop_set(&eng[i], esnd[i], p->rate); nparts = i + 1; } if (nparts) loop_set(&other, esnd[0], part[0].rate); }
    free(f); printf("BD engine of %d parts, %u KB of sound memory left\n", nparts, (unsigned)snd_mem_available() >> 10);
}
static float on(const float *t, int n, float x) { x = clampf(x, 0, n - 1.001f); const int i = (int)x; return t[i] + (t[i + 1] - t[i]) * (x - i); }
static float speed(const PartRec *p, float rpm) { return p->f0 + (p->f1 - p->f0) * (rpm - p->r0) / (p->r1 - p->r0); }
void sound_frame(int driving) {
    const Car *c = &cars[0]; static int gear; static float wait, revs; const int run = driving && c->n && c->crash <= 0; float v = fabsf(c->vf), pedal = clampf(c->pedal, 0, 1); wait -= TICK;
    revs += ((g.state == S_GRID ? 1200 + 4500 * pedal : c->rpm) - revs) * .3f;
    for (int i = 0; i < nparts; i++) { const PartRec *p = &part[i]; loop_at(&eng[i], speed(p, revs), run ? 190 * p->level * on(p->revs, 16, (revs - 1000) / 8000 * 15) * on(p->pedal, 8, pedal * 7) * p->gear[c->gear + 1 > 6 ? 6 : c->gear + 1] : 0, 128); }
    const Car *n = NULL; float far = 60 * 60; for (int i = 1; driving && i < NRACER; i++) if (cars[i].n) { float dx = cars[i].x - c->x, dz = cars[i].z - c->z, d = dx * dx + dz * dz; if (d < far) { far = d; n = &cars[i]; } }
    if (nparts) { float d = sqrtf(far) + 6, s = n ? ((n->x - c->x) * cosf(c->yaw) - (n->z - c->z) * sinf(c->yaw)) / d : 0; loop_at(&other, n ? speed(&part[0], n->rpm) * 1.06f : 1000, n ? 900 / d - 13 : 0, 128 + (int)(s * 90)); }
    const float slide = run && !c->air ? fmaxf(fabsf(c->vl) - 1.5f, c->pedal < -.5f && v > 12 ? 2 : 0) : 0; loop_at(&loops[SND_SKID], rate_of[SND_SKID] * (.85f + v * .004f), slide * 45, 128);
    loop_at(&loops[SND_ROAD], rate_of[SND_ROAD] * (.6f + v * .012f), run && !c->air ? v * 1.4f : 0, 128); loop_at(&loops[SND_WIND], rate_of[SND_WIND] * (.7f + v * .008f), driving ? (v - 22) * 3 : 0, 128); loop_at(&loops[SND_SCRAPE], rate_of[SND_SCRAPE], driving && g.events & E_SCRAPE && v > 5 ? 150 : 0, 128);
    if (driving) {
        static int count; const int now = g.state == S_GRID ? (int)g.count + 1 : 0; if (now != count) { if (now) sound_play(SND_BEEP, 190); else if (count == 1) sound_play(SND_GO, 210); count = now; }
        if (g.events & E_CRASH) sound_play(SND_CRASH + (rand() % 3), 255); else if (g.events & E_HIT && wait < 0) { sound_play(SND_NUDGE + (rand() & 1), 200); wait = .25f; }
        if (g.events & E_NEAR) { sound_play(SND_NEAR, 150); sound_play(SND_PASS + (rand() & 1), 220); if (rand() % 3 == 0) sound_play(SND_HORN + (rand() & 1), 170); }
        if (c->gear != gear) { if (run && v > 5) sound_play(SND_SHIFT, 130); gear = c->gear; }
    }
    if (stream != SND_STREAM_INVALID && song) snd_stream_poll(stream);
}
