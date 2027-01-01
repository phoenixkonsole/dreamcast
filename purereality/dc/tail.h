/* Reads a scene from the disc without its textures and sounds: those only pass through on their way to the graphics and the sound chip,
   so that they take no room in memory. For live.c and play.c. (c) 2026 Pascal Papara, GPL v3 */
static file_t tail_f = FILEHND_INVALID; static const uint8_t *tail_file; static uint8_t *tail_room; static uint32_t tail_most;
static file_t tail_g; static int tail_more(uint32_t at, uint32_t bytes, void *to);
static uint8_t *scene_load(const char *name, size_t *size) {
    tail_g = fs_open(name, O_RDONLY); if (tail_g != FILEHND_INVALID) stage_more = tail_more;
    static uint32_t head[37] __attribute__((aligned(32))); tail_f = fs_open(name, O_RDONLY); if (tail_f == FILEHND_INVALID) return NULL; *size = fs_total(tail_f); if (*size < sizeof head || fs_read(tail_f, head, sizeof head) != sizeof head) fatal("a file on the disc is not readable");
    size_t core = scene_core((const uint8_t *)head, *size); fs_seek(tail_f, 0, SEEK_SET); uint8_t *b = memalign(32, core + 32); if (!b || fs_read(tail_f, b, core) != (ssize_t)core) fatal("a file on the disc is not readable"); tail_file = b; return b;
}
static const uint8_t *tail_fetch(const uint8_t *data, uint32_t bytes) {
    if (bytes > tail_most) { free(tail_room); tail_most = (bytes + 65535) & ~65535; tail_room = memalign(32, tail_most); if (!tail_room) fatal("out of memory"); }
    fs_seek(tail_f, data - tail_file, SEEK_SET); if (fs_read(tail_f, tail_room, bytes) < 1) fatal("a file on the disc is not readable"); return tail_room;
}
static void tail_done(void) { free(tail_room); tail_room = NULL; tail_most = 0; if (tail_f != FILEHND_INVALID) fs_close(tail_f); tail_f = FILEHND_INVALID; }
static sfxhnd_t tail_sound(const Sound *q) { return snd_sfx_load_raw_buf((char *)tail_fetch(q->data, (q->size + 31) & ~31), q->size, q->rate, 4, 1); }
static int tail_more(uint32_t at, uint32_t bytes, void *to) { uint32_t n = (bytes + 2047) & ~2047; if (fs_seek(tail_g, at, SEEK_SET) < 0) return 0; return fs_read(tail_g, to, n) >= (ssize_t)bytes; }       /* whole sectors: the drive then does it on its own */
