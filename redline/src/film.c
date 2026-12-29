/* Films: the sound is loaded at once, the pictures come from the disc while they are shown.
   (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <string.h>
#include "render.h"
#include "film.h"
#define FRAME 20480
#define NRING 12
static uint8_t *ring; static volatile uint32_t in_, out_; static volatile int quit; static uint32_t many; static file_t f; static Pic pic[2]; static int shown_; static float w2, h2;
static void *reader(void *arg) {
    (void)arg;
    while (!quit && in_ < many) {
        if (in_ - out_ >= NRING) { thd_sleep(5); continue; }
        uint32_t got = 0; uint8_t *to = ring + in_ % NRING * FRAME;
        while (got < FRAME) { ssize_t r = fs_read(f, to + got, FRAME - got); if (r <= 0) { many = in_; return NULL; } got += r; }
        in_++;
    }
    return NULL;
}
static void draw(void) { box(0, 0, 640, 480, 0xff000000, 0xff000000); picture(&pic[shown_], 320 - w2, 240 - h2, 320 + w2, 240 + h2, 0xffffffff); }
int film_play(const char *path, int (*stop)(void), void (*sound)(const void *, uint32_t, uint32_t), void (*poll)(void)) {
    FilmHead h; void *wave = NULL; kthread_t *t = NULL; int bad = -1; uint32_t last = 0, shown = 0, late = 0; uint64_t start;
    if ((f = fs_open(path, O_RDONLY)) < 0) return -1;
    if (fs_read(f, &h, sizeof h) != sizeof h || memcmp(h.magic, "RLF1", 4) || !h.frames || !h.fps || h.fps > 60 || h.soundbytes > 4 << 20 || h.w > 640 || h.h > 480) goto end;
    ring = memalign(32, NRING * FRAME); wave = memalign(32, h.soundbytes + 32); if (!ring || !wave || fs_read(f, wave, h.soundbytes) != (ssize_t)h.soundbytes) goto end;
    fs_seek(f, (sizeof h + h.soundbytes + 2047) & ~2047u, SEEK_SET); in_ = out_ = 0; quit = 0; many = h.frames; w2 = h.w / 2.0f; h2 = h.h / 2.0f; memset(pic, 0, sizeof pic); shown_ = 0;
    if (!(t = thd_create(0, reader, NULL))) goto end;
    while (in_ < NRING - 1 && in_ < many) thd_sleep(5);
    if (sound) sound(wave, h.soundbytes, h.rate);
    start = timer_us_gettime64(); bad = 0;
    while (out_ < many && !stop()) {
        uint32_t want = (uint32_t)((timer_us_gettime64() - start) * h.fps / 1000000); if (want >= h.frames) break;
        if (out_ < in_ && out_ <= want) {
            while (out_ + 1 < in_ && out_ < want) { out_++; late++; }      /* pictures that are too late are left out */
            pvr_wait_ready(); if (pic_load(&pic[!shown_], ring + out_ % NRING * FRAME, 256, 0)) { bad = -1; break; }
            shown_ = !shown_; last = out_; out_++; shown++;
        } else pvr_wait_ready();
        poll(); render_frame(draw, 0, 0);
    }
    printf("RA film %s: %d of %d pictures shown, %d too late, stopped at %d\n", path, (int)shown, (int)h.frames, (int)late, (int)last);
end:
    quit = 1; if (t) thd_join(t, NULL);
    if (sound) sound(NULL, 0, 0);
    pvr_wait_ready(); pvr_wait_render_done(); pic_free(&pic[0]); pic_free(&pic[1]); free(wave); free(ring); ring = NULL; fs_close(f); return bad;
}
