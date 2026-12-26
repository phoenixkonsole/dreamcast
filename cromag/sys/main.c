/* Start of the game and the memory card. MIT licence. */
#include <kos.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <SDL3/SDL.h>
#include "game.h"
#include "dc.h"

KOS_INIT_FLAGS(INIT_DEFAULT);

SDL_Window *gSDLWindow = (SDL_Window *)&gSDLWindow; FSSpec gDataSpec; CommandLineOptions gCommandLine; int gCurrentAntialiasingLevel;
bool dc_overlay(void) { return gDrawingOverlayPane; }

/* ------------------------------------------------------ memory card */
static maple_device_t *card_with(const char *file, void **b, int *n) {
    maple_device_t *d, *first = NULL;
    for (int i = 0; (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)); i++) { if (!first) first = d; if (vmufs_read(d, file, b, n) >= 0 && *b) return d; }
    return first;
}
static void file_name(char *to, const char *name) { snprintf(to, 13, "CMR%.8s", name); for (; *to; to++) if (*to >= 'a' && *to <= 'z') *to -= 32; }
OSErr DC_Load(const char *name, const char *magic, void *to, long size) {
    char f[16]; void *b = NULL; int n = 0; vmu_pkg_t p; OSErr r = fnfErr; long m = strlen(magic) + 1;
    file_name(f, name); card_with(f, &b, &n);
    if (b && !vmu_pkg_parse(b, n, &p) && p.data_len >= m + size && !memcmp(p.data, magic, m)) { memcpy(to, p.data + m, size); r = noErr; }
    free(b);
    printf("CM load %s: %s\n", f, r ? "nothing" : "ok");
    return r;
}
OSErr DC_Save(const char *name, const char *magic, const void *from, long size) {
    static uint8_t icon[512]; static vmu_pkg_t p; char f[16]; void *old = NULL; uint8_t *b = NULL; int n = 0, r = -1; long m = strlen(magic) + 1;
    file_name(f, name);
    maple_device_t *d = card_with(f, &old, &n); free(old);
    if (!d) return ioErr;
    memset(&p, 0, sizeof p); strcpy(p.desc_short, "Cro-Mag Rally"); snprintf(p.desc_long, sizeof p.desc_long, "Cro-Mag Rally %s", name); strcpy(p.app_id, "CROMAGRALLY");
    static const uint16_t pal[4] = { 0x0000, 0xf421, 0xfb96, 0xffec }; memcpy(p.icon_pal, pal, sizeof pal);
    memset(icon, 0, sizeof icon);
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {         /* a wheel of stone */
        int q = (2 * x - 31) * (2 * x - 31) + (2 * y - 31) * (2 * y - 31), c = q > 900 ? 0 : q > 730 || q < 60 ? 1 : (x * 7 + y * 13) % 11 == 0 ? 3 : 2;
        icon[y * 16 + x / 2] |= x & 1 ? c : c << 4;
    }
    uint8_t *data = malloc(m + size);
    if (!data) return memFullErr;
    memcpy(data, magic, m); memcpy(data + m, from, size);
    p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = m + size;
    if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, f, b, n, VMUFS_OVERWRITE);
    free(b); free(data);
    printf("CM save %s: %s, %d bytes\n", f, r < 0 ? "failed" : "ok", n);
    return r < 0 ? ioErr : noErr;
}
void dc_save_flush(void) {}

int main(void) {
    vid_set_mode(DM_640x480, PM_RGB565);
    bfont_draw_str(vram_s + 640 * 228 + 224, 640, 1, "CRO-MAG RALLY");
    printf("CM start\n");
    if (!dc_pak_init()) dc_fatal("Cannot read CMR.PAK from the disc");
    dc_gl_init();
    dc_sound_init();
    gCommandLine.vsync = 1;
#ifdef CM_TRACK
    static const volatile unsigned track[2] = { 0x4b415254, CM_TRACK };     /* "TRAK": found again to change it in the finished program */
    gCommandLine.bootToTrack = track[1]; gCommandLine.car = 1;
#endif
    LoadPrefs();
    GameMain();
    return 0;
}
