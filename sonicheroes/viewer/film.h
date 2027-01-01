/* Films from the disc. Part of viewer.c. (c) 2026 Pascal Papara, GPL v3. The format: tools/shdata/film.py. Nothing else may be loaded: it takes 1 MB and two pictures of 18 KB */
#define FILM_FRAME 20480
#define FILM_RING 48                                    /* three seconds: the sound runs up to two ahead */
static struct { uint8_t *ring; volatile uint32_t in, out; volatile int quit; uint32_t many; file_t f; uint32_t heard_, each; } film_;

static void *film_reader(void *x) {
    (void)x;
    while (!film_.quit && film_.in < film_.many) {
        if (film_.in - film_.out >= FILM_RING) { thd_sleep(5); continue; }
        uint8_t *to = film_.ring + film_.in % FILM_RING * FILM_FRAME;
        for (uint32_t got = 0; got < FILM_FRAME;) { ssize_t r = fs_read(film_.f, to + got, FILM_FRAME - got); if (r <= 0) { film_.many = film_.in; return NULL; } got += r; }
        film_.in++;
    }
    return NULL;
}

/* the sound, piece by piece out of the pictures that were read */
static void *film_sound(snd_stream_hnd_t h, int wanted, int *got) {
    static uint8_t piece[16384 * 2] __attribute__((aligned(32)));
    (void)h; if (wanted > (int)sizeof piece) wanted = sizeof piece;
    for (int at = 0; at < wanted;) {
        uint32_t k = film_.heard_ / film_.each, in_ = film_.heard_ % film_.each; int n = film_.each - in_;
        if (n > wanted - at) n = wanted - at;
        if (k >= film_.in || k < film_.out - (film_.out > 0)) memset(piece + at, 0x80, n);      /* not there (yet): silence */
        else memcpy(piece + at, film_.ring + k % FILM_RING * FILM_FRAME + 18432 + in_, n);
        at += n; film_.heard_ += n;
    }
    *got = wanted;
    return piece;
}

/* name: without .SHF. A button ends it. 0: there is none */
static int show_film(const char *name_) {
    char path[32]; struct { char magic[4]; uint32_t frames, fps, rate, w, h, channels, zero; } h; pvr_ptr_t pic[2] = { 0 }; pvr_poly_hdr_t head[2] __attribute__((aligned(32))); kthread_t *t = NULL;
    uint32_t was = ~0u, shown = 0, late = 0, now2 = 0; int have = -1;
    snprintf(path, sizeof path, "/cd/%s.SHF", name_); memset(&film_, 0, sizeof film_);
    if (playing >= 0) play_song(-1);
    if ((film_.f = fs_open(path, O_RDONLY)) < 0) return 0;
    if (fs_read(film_.f, &h, sizeof h) != sizeof h || memcmp(h.magic, "SHF1", 4) || !h.frames || !h.fps || h.fps > 60 || h.w > 640 || h.h > 480 || h.channels < 1 || h.channels > 2 || h.rate < 4000 || h.rate > 44100) stop("wrong file:", path);
    film_.ring = memalign(32, FILM_RING * FILM_FRAME); film_.many = h.frames; film_.each = h.rate / h.fps * h.channels / 2;
    for (int i = 0; i < 2; i++) {
        pvr_poly_cxt_t c; pic[i] = pvr_mem_malloc(18432); if (!pic[i]) break;
        pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, 256, 256, pic[i], PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&head[i], &c);
    }
    if (film_.ring && pic[1] && film_.each && film_.each <= 2048) {
        fs_seek(film_.f, 2048, SEEK_SET); t = thd_create(0, film_reader, NULL);
        while (t && film_.in < film_.many && film_.in < FILM_RING) thd_sleep(5);
        snd_stream_set_callback(stream, film_sound); snd_stream_start_adpcm(stream, h.rate, h.channels == 2);
        uint64_t begun = timer_ms_gettime64();
        for (;;) {
            uint32_t want = (timer_ms_gettime64() - begun) * h.fps / 1000;
            if (want >= film_.many) break;
            maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *s = d ? (cont_state_t *)maple_dev_status(d) : NULL; uint32_t held = s ? s->buttons : 0;
            if (held & ~was & (CONT_START | CONT_A | CONT_B)) break;
            was = held;
            while (now2 < want && now2 < film_.in) { now2++; late++; }
            pvr_wait_ready();
            if (now2 < film_.in && now2 <= want) {
                have = have != 0 ? 0 : 1;               /* the other one may still be on its way to the screen */
                pvr_txr_load(film_.ring + now2 % FILM_RING * FILM_FRAME, pic[have], 18432); now2++; shown++; film_.out = now2;
            }
            snd_stream_poll(stream);
            pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY);
            if (have >= 0) {
                pvr_vertex_t v = { .flags = PVR_CMD_VERTEX, .z = 1, .argb = ~0u }; pvr_prim(&head[have], sizeof head[have]);
                for (int i = 0; i < 4; i++) { v.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; v.u = i & 1; v.v = i >> 1; v.x = 320 + (v.u - .5f) * h.w; v.y = 240 + (v.v - .5f) * h.h; pvr_prim(&v, sizeof v); }
            }
            pvr_list_finish(); pvr_scene_finish();
#ifdef TOUR
            if (shown == 60) { printf("[SHOT] film-%s\n", name_); shown++; }
#endif
        }
        snd_stream_stop(stream); snd_stream_set_callback(stream, more);
        printf("SHV film %s: %lu of %lu pictures shown, %lu too late\n", name_, (unsigned long)shown, (unsigned long)h.frames, (unsigned long)late);
    } else printf("SHV no memory for the film %s\n", name_);
    film_.quit = 1; if (t) thd_join(t, NULL);
    pvr_wait_ready(); pvr_wait_render_done(); for (int i = 0; i < 2; i++) if (pic[i]) pvr_mem_free(pic[i]);
    free(film_.ring); fs_close(film_.f);
    return 1;
}
