/* Atoll Nord: what is heard in the demo mode: the sounds of the game around the player, its music. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/sound/aica_comm.h>
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "demo.h"
#include "ears.h"
#include "mission.h"
#include "render.h"

/* ------------------------------------------------------------ sounds */
typedef struct { uint16_t what, loud; uint32_t at, bytes; uint16_t rate, loops; uint32_t x; } Rec;
#define NEAR_ 700
static sfxhnd_t *hnd; static Rec *rec; static int nrec, nkind, there; static uint16_t (*kinds)[2]; static float *last;
enum { A_SHORE, A_JUNGLE, A_MOTOR, NLOOP }; static int chan[NLOOP] = { -1, -1, -1 }, vol_[NLOOP]; static float bird;
static void change(int ch, int vol, int freq) {
    AICA_CMDSTR_CHANNEL(tmp, cmd, c); cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = (uint32_t)ch; c->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | (freq ? AICA_CH_UPDATE_SET_FREQ : 0); c->vol = (uint32_t)vol; c->freq = (uint32_t)freq; snd_sh4_to_aica(tmp, cmd->size);
}
static float busy;
static void loop_begin(int k, int kind) { if (chan[k] >= 0 || kind >= nkind || !kinds[kind][1]) return; const int i = kinds[kind][0]; chan[k] = snd_sfx_chn_alloc(); if (chan[k] < 0) return; sfx_play_data_t p = { .chn = chan[k], .idx = hnd[i], .vol = 1, .pan = 128, .loop = 1, .freq = rec[i].rate }; snd_sfx_play_ex(&p); vol_[k] = 0; }
static void loop_end(int k) { if (chan[k] < 0) return; snd_sfx_stop(chan[k]); snd_sfx_chn_free(chan[k]); chan[k] = -1; }
static void loop_set(int k, float v, int freq) { if (chan[k] < 0) return; const int n = (int)(clampf(v, 0, 1) * 200); if (n == vol_[k] && !freq) return; vol_[k] = n; change(chan[k], n, freq); }
static void one(int kind, float loud, int pan, float pitch) {
    if (kind < 0 || kind >= nkind || !kinds[kind][1] || loud < .02f) return; loud = fminf(loud, 1); const float room = loud * .55f / fsqrt(1 + busy * .9f); busy += loud;       /* many at once: each of them lower, or the sum is cut off */
    const int i = kinds[kind][0] + rand() % kinds[kind][1]; sfx_play_data_t p = { .chn = -1, .idx = hnd[i], .vol = (int)(room * rec[i].loud), .pan = pan, .loop = 0, .freq = (int)((float)rec[i].rate * pitch * (.97f + (float)(rand() & 63) * .001f)) }; if (hnd[i] != SFXHND_INVALID) snd_sfx_play_ex(&p);
}
static void around(float dt) {                           /* sea and jungle, birds, the motor */
    if (chan[A_SHORE] < 0) { loop_begin(A_SHORE, H_SHORE); loop_begin(A_JUNGLE, H_JUNGLE); }
    static float sea = .5f, wait; if ((wait += dt) > .4f) { wait = 0; int wet = 0; for (int i = 0; i < 16; i++) { const float a = (float)i * PI / 8, r = i & 1 ? 25 : 60; wet += ground(g.x + sinf(a) * r, g.z + cosf(a) * r) < 0; } sea += (clampf((float)wet / 7, 0, 1) - sea) * .3f; }
    const float night = d.clock < 5.5f || d.clock > 20 ? .7f : 1, film = d.film_eye ? .6f : 1; loop_set(A_SHORE, (.10f + .42f * sea) * film, 0); loop_set(A_JUNGLE, (.40f - .26f * sea) * night * film, 0);
    if (d.car >= 0) { const int boat = d.things[d.car].kind == C_BOAT; loop_begin(A_MOTOR, boat ? H_BOAT : H_CAR); const float v = sqrtf(g.vx * g.vx + g.vz * g.vz); loop_set(A_MOTOR, .55f + v * .02f, (int)(11025 * (.75f + v * .045f))); } else loop_end(A_MOTOR);
    if ((bird -= dt) < 0) { bird = 5 + (float)(rand() % 100) * .1f; if (sea < .8f && !d.film_eye && d.alarm < .9f) one(H_BIRD, .25f + (float)(rand() % 20) * .01f, 40 + rand() % 176, 1); }
}
static void sounds_frame(float dt) {
    for (int k = 0; k < nkind; k++) if (last[k] > 0) last[k] -= dt;
    const float *e = d.eye; const float ex = d.film_eye ? e[0] : g.x, ez = d.film_eye ? e[2] : g.z, yaw = d.film_eye ? atan2f(d.look[0], -d.look[2]) : g.yaw;
    for (int i = 0; i < nheard; i++) {
        const Heard *h = &heard[i]; if (h->kind >= nkind) continue; if (h->mine) { one(h->kind, h->loud * .9f, 128, 1); continue; } if (last[h->kind] > 0) continue; last[h->kind] = .045f;      /* the same twice in a moment is only louder */
        const float x = h->x - ex, z = h->z - ez, l = sqrtf(x * x + z * z), a = atan2f(x, -z) - yaw, v = h->loud / (1 + l * .055f) * (l > NEAR_ ? 0 : 1); one(h->kind, v, 128 + (int)(sinf(a) * clampf(l * .25f, 0, 1) * 100), l > 60 ? .95f : 1);
    }
    around(dt);
}
static int sounds_begin(void) {                          /* one after another: there is no room for all of them beside the mission */
    const file_t f = fs_open("/cd/DSOUND.BIN", O_RDONLY); if (f == FILEHND_INVALID) return 0; const uint32_t n = (uint32_t)fs_total(f); uint32_t h[2]; uint8_t *b = NULL; int bad = 0; nrec = 0;
    if (fs_read(f, h, 8) != 8 || memcmp(h, "DSD1", 4) || h[1] < 1 || h[1] > 600 || n < 8 + h[1] * sizeof(Rec)) goto no; const size_t size = h[1] * sizeof(Rec);
    rec = malloc(size); hnd = malloc(h[1] * sizeof *hnd); b = memalign(32, 65536); if (!rec || !hnd || !b || fs_read(f, rec, size) != (ssize_t)size) goto no; nkind = 0; for (uint32_t i = 0; i < h[1]; i++) { hnd[i] = SFXHND_INVALID; if (rec[i].what >= 1000) goto no; if (rec[i].what >= nkind) nkind = rec[i].what + 1; }
    kinds = calloc((size_t)nkind, sizeof *kinds); last = calloc((size_t)nkind, sizeof *last); if (!kinds || !last) goto no; nrec = (int)h[1]; snd_sfx_stop_all(); snd_sfx_unload_all();
    for (int i = 0; i < nrec; i++) {
        const Rec *r = &rec[i]; if (!kinds[r->what][1]++) kinds[r->what][0] = (uint16_t)i; if (r->at & 31 || r->at > n || r->bytes > n - r->at || r->bytes < 32 || r->bytes > 65536) { bad++; continue; }
        uint32_t got = 0; if (fs_seek(f, (off_t)r->at, SEEK_SET) >= 0) while (got < r->bytes) { const uint32_t left = r->bytes - got; const ssize_t k = fs_read(f, b + got, left); if (k <= 0) break; got += (uint32_t)k; }
        if (got == r->bytes) hnd[i] = snd_sfx_load_raw_buf((char *)b, r->bytes, r->rate, 4, 1); if (hnd[i] == SFXHND_INVALID) bad++;
    }
    fs_close(f); free(b); printf("AN sounds: %d, %d of them not usable, room left %d KB\n", nrec, bad, (int)(snd_mem_available() >> 10)); there = 1; return 1;
no: fs_close(f); free(b); free(rec); free(hnd); free(kinds); free(last); rec = NULL; hnd = NULL; kinds = NULL; last = NULL; nrec = nkind = 0; return 0;
}

/* ------------------------------------------------------------- music */
typedef struct { uint32_t at, bytes; float loud; } Piece; typedef struct { uint16_t theme, name, first; uint8_t main, starts, ends, between, stings, x; float fade; } Mood;
#define RING (160 << 10)
#define ENOUGH (56 << 10)
static file_t disc = FILEHND_INVALID; static Piece *pieces; static Mood *moods; static uint16_t *places; static uint32_t npiece, nmood, nplace; static uint8_t *ring; static kthread_t *player; static snd_stream_hnd_t line = SND_STREAM_INVALID;
/* the thread writes, the stream reads; order: number of the wish, what: mood * 2 + begins, or a piece */
static volatile uint32_t written, eaten, order, served; static volatile int wish, want_mood = -1, want_piece, let_end, leave_, dry; static volatile float loudness; static int playing; static float level; static int theme_, mood_;
static uint32_t dice = 77; static uint32_t roll(uint32_t n) { dice = dice * 1664525u + 1013904223u; return n ? (dice >> 9) % n : 0; }
static int choose(const Mood *m, int from, int many, int not_) { if (!many) return 0; int k = 0; for (int t = 0; t < 4; t++) { k = places[m->first + from + (int)roll((uint32_t)many)]; if (k != not_) break; } return k; }
/* where in the ring pieces begin */
#define NSEAM 32
static volatile uint32_t seam[NSEAM], seams; static uint32_t seen_;
static void *plays(void *x) {                            /* fills the ring, piece after piece */
    (void)x; uint32_t mine = 0; int piece = 0, was = 0, begun = 0; uint32_t at = 0; float rest = 0; while (!leave_) {
        if (mine != order) { mine = order; piece = want_piece; was = 0; begun = 0; at = 0; rest = 0; written = eaten = 0; seams = seen_ = 0; dry = 0; if (piece) loudness = pieces[piece - 1].loud; served = mine; }
        if (!piece) {                                    /* what comes next */
            const int k = want_mood; if (dry || k < 0 || (uint32_t)k >= nmood) { dry = 1; thd_sleep(40); continue; } const Mood *m = &moods[k]; if (let_end) { piece = choose(m, m->main + m->starts, m->ends, -1); if (!piece || begun > 1000) { dry = 1; continue; } begun = 2000; }
            else if (m->main) { piece = !begun && m->starts ? choose(m, m->main, m->starts, -1) : choose(m, 0, m->main, was); begun = 1; }
            else if (m->between) { if (rest <= 0 && begun) rest = 14 + (float)roll(22); if (begun && rest > 0) { rest -= .04f; if (rest > 0) { dry = 2; thd_sleep(40); continue; } } dry = 0; begun = 1; piece = choose(m, m->main + m->starts + m->ends, m->between, was); }
            if (!piece) { dry = 1; continue; } was = piece; at = 0; if (!written) loudness = pieces[piece - 1].loud; }
        const Piece *p = &pieces[piece - 1]; const uint32_t left = p->bytes - at, room = RING - (written - eaten); if (room < 16384) { thd_sleep(25); continue; }
        uint32_t n = left < 16384 ? left : 16384; const uint32_t o = written % RING; if (n > RING - o) n = RING - o; if (at == 0 || n < 16384 || 1) if (fs_seek(disc, (off_t)(p->at + at), SEEK_SET) < 0) { dry = 1; piece = 0; continue; }
        const ssize_t r = fs_read(disc, ring + o, n); if (r <= 0) { piece = 0; dry = 1; continue; } if (mine != order) continue; if (at == 0) { seam[seams % NSEAM] = written; seams++; } written += (uint32_t)r; at += (uint32_t)r; if (at >= p->bytes) piece = 0; if (left > 65536 && written - eaten > ENOUGH) thd_sleep(10); else thd_pass(); }
    return NULL;
}
/* The chip goes on from where the last sample was, and a step of it is never larger than 32767. The pieces are written as if each began at rest and without
   that limit, so what is heard would be off by a little more after each seam and each loud beat, up to a crackle. So all is reckoned here once more, against what the chip really does. */
typedef struct { int at, step; } Tone; static Tone in_[2], out_[2];
static inline int next_step(int s, int q) { static const short k[8] = { 230, 230, 230, 230, 307, 409, 512, 614 }; s = s * k[q & 7] >> 8; return s < 127 ? 127 : s > 24576 ? 24576 : s; }
static inline int held(int x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }
static inline int hear(Tone *t, int q) { const int far = t->step * (2 * (q & 7) + 1) >> 3; t->at = held(q & 8 ? t->at - far : t->at + far); t->step = next_step(t->step, q); return t->at; }
static inline int nearest(Tone *t, int x) {
    int d = x - t->at, q = 0, s = t->step; const int down = d < 0; if (down) d = -d; if (d >= s) { q = 4; d -= s; } if (d >= s >> 1) { q |= 2; d -= s >> 1; } if (d >= s >> 2) q |= 1;
    while (s * (2 * q + 1) >> 3 > 32767) q--; const int far = s * (2 * q + 1) >> 3; t->at = held(down ? t->at - far : t->at + far); t->step = next_step(s, q); return down ? q | 8 : q;
}
static int rise;                                        /* a stream begins as loud as it can and is told its volume a moment later: until then it is silent, and comes up softly */
static void rest(void) { rise = 0; for (int k = 0; k < 2; k++) out_[k] = (Tone){ 0, 127 }; }       /* the chip begins anew */
static void *feed(snd_stream_hnd_t h, int ask, int *got) {
    (void)h; static uint8_t part[SND_STREAM_BUFFER_MAX] __attribute__((aligned(32))); const uint32_t have = written - eaten, n = have < (uint32_t)ask ? have : (uint32_t)ask; uint32_t i = 0;
    while (i < n) {
        uint32_t end = n; if (seen_ != seams) { const uint32_t far = seam[seen_ % NSEAM] - eaten; if (far == i) { in_[0] = in_[1] = (Tone){ 0, 127 }; seen_++; continue; } if (far < end) end = far; }
        for (; i < end; i++) { const int b = ring[(eaten + i) % RING]; int l = hear(&in_[0], b & 15), r = hear(&in_[1], b >> 4); if (rise < 2048) { const int up = rise > 512 ? rise - 512 : 0; l = l * up / 1536; r = r * up / 1536; rise++; } part[i] = (uint8_t)(nearest(&out_[0], l) | nearest(&out_[1], r) << 4); }
    }
    for (; i < (uint32_t)ask; i++) part[i] = (uint8_t)(nearest(&out_[0], out_[0].at * 63 / 64) | nearest(&out_[1], out_[1].at * 63 / 64) << 4);        /* nothing there: softly to rest */
    eaten += n; *got = ask; if (n == 0) playing = playing > 1 ? playing - 1 : 0; else playing = 3; return part;
}
static int find_mood(int theme, int name) { int best = -1; for (uint32_t k = 0; k < nmood; k++) if (moods[k].theme == theme) { if (moods[k].name == name) return (int)k; if (best < 0) best = (int)k; } return name == MOOD_SILENCE || (name == MOOD_NONE && best < 0) ? -1 : best; }
static void ask_for(int mood, int piece) { printf("AN music: mood %d, piece %d\n", mood, piece); want_mood = mood; want_piece = piece; let_end = 0; order++; }
static void stop_line(void) { if (playing) snd_stream_stop(line); playing = 0; }
static void music_frame(float dt, int talking) {
    static float fade = 1; static int going, next_piece, next_mood; if (!player) return;
    if (d.tune_end == 2 && !d.theme) { let_end = 1; theme_ = 0; mood_ = -1; d.tune_end = 0; }
    const int th = d.theme_t > 0 ? theme_ : d.theme; if (d.tune) { next_piece = d.tune <= (int)npiece ? d.tune : 0; next_mood = th ? find_mood(th, d.mood) : -1; theme_ = th; mood_ = d.mood; d.tune = 0; d.tune_end = 0; going = 1; }
    else if (th != theme_ || (th && d.mood != mood_)) { const int now = find_mood(th, d.mood); theme_ = th; mood_ = d.mood; next_piece = 0; next_mood = now; going = 1; d.tune_end = 0; } else if (d.tune_end) { if (d.tune_end == 1 && !th) { next_piece = 0; next_mood = -1; going = 1; } d.tune_end = 0; }
    if (going) { fade -= dt * (next_piece || next_mood < 0 ? .7f : .9f); if (fade <= 0 || !playing) { stop_line(); ask_for(next_mood, next_piece); going = 0; fade = 0; } } else fade = fminf(1, fade + dt * 1.5f);
    if (!going && !playing && served == order && (written - eaten >= ENOUGH || (dry && written != eaten))) { playing = 3; rest(); snd_stream_start_adpcm(line, 32000, 1); level = -1; }
    if (playing) { snd_stream_poll(line); if (!playing) snd_stream_stop(line); else { const float v = fade * d.mvol * loudness * (talking ? .55f : 1) * .48f; if (fabsf(v - level) > .012f) { level = v; snd_stream_volume(line, (int)(clampf(v, 0, 1) * 255)); } } }
}
static void music_begin(void) {
    disc = fs_open("/cd/DMUSIC.BIN", O_RDONLY); if (disc == FILEHND_INVALID) return; uint32_t h[4]; if (fs_read(disc, h, 16) != 16 || memcmp(h, "DMU1", 4) || h[1] < 1 || h[1] > 2000 || h[2] > 2000 || h[3] > 20000) goto bad; npiece = h[1]; nmood = h[2]; nplace = h[3];
    pieces = malloc(npiece * sizeof *pieces); moods = malloc((nmood + 1) * sizeof *moods); places = malloc((nplace + 1) * 2); ring = memalign(32, RING); if (!pieces || !moods || !places || !ring) goto bad; if (fs_read(disc, pieces, npiece * sizeof *pieces) != (ssize_t)(npiece * sizeof *pieces) || fs_read(disc, moods, nmood * sizeof *moods) != (ssize_t)(nmood * sizeof *moods) || fs_read(disc, places, nplace * 2) != (ssize_t)(nplace * 2)) goto bad;
    for (uint32_t k = 0; k < nmood; k++) if (moods[k].first + (uint32_t)moods[k].main + moods[k].starts + moods[k].ends + moods[k].between + moods[k].stings > nplace) goto bad; for (uint32_t k = 0; k < nplace; k++) if (places[k] > npiece) goto bad;
    if (line == SND_STREAM_INVALID) line = snd_stream_alloc(feed, SND_STREAM_BUFFER_MAX_ADPCM / 2 & ~2047u); leave_ = 0; order = served = written = eaten = 0; want_mood = -1; want_piece = 0; dry = 1; theme_ = 0; mood_ = -1; playing = 0; if (line != SND_STREAM_INVALID && (player = thd_create(0, plays, NULL))) { printf("AN music: %d pieces, %d moods\n", (int)npiece, (int)nmood); return; }
bad: printf("AN no music\n"); fs_close(disc); disc = FILEHND_INVALID; free(pieces); free(moods); free(places); free(ring); pieces = NULL; moods = NULL; places = NULL; ring = NULL; npiece = nmood = 0;
}
static void music_end(void) { stop_line(); if (player) { leave_ = 1; thd_join(player, NULL); player = NULL; } if (disc != FILEHND_INVALID) fs_close(disc); disc = FILEHND_INVALID; free(pieces); free(moods); free(places); free(ring); pieces = NULL; moods = NULL; places = NULL; ring = NULL; npiece = nmood = 0; }

int ears_begin(void) { static int once; if (!once) { once = 1; snd_stream_init(); } music_begin(); return sounds_begin(); }
void ears_end(void) { music_end(); for (int k = 0; k < NLOOP; k++) loop_end(k); if (there) { snd_sfx_stop_all(); snd_sfx_unload_all(); } there = 0; free(hnd); free(rec); free(kinds); free(last); hnd = NULL; rec = NULL; kinds = NULL; last = NULL; nrec = nkind = 0; }
void ears_quiet(int on) { if (!there && !player) return; if (on) { for (int k = 0; k < NLOOP; k++) loop_end(k); if (playing) { snd_stream_stop(line); playing = 0; } } }
void ears_frame(float dt, int talking) { busy -= busy * fminf(1, dt * 5); if (there) sounds_frame(dt); music_frame(dt, talking); }
