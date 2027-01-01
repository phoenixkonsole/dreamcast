/* Runs the machine on the PC without a window: to compare the recompilers with, and a quick way to look into a disc.
 *
 *   refhost ROM DISC FRAMES [-k "60:start 300:a+left 320:-"] [-e EVERY] [-o DIR] [-w FILE] [-n NVRAM] [-s FRAME:DISC2] [-v]
 *           [-S FRAME:FILE] [-L FILE] [-P] [-R KANJI.ROM]
 *
 * -k keys from that frame on ("-" lets go), -e a picture every so many frames, -w sound as WAV, -s other disc at that frame,
 * -S writes the state of the machine at that frame, -L goes on from such a file,
 * -P the machine for PAL, -v prints what the program writes to the debug port.
 */
#include "opera_3do.h"
#include "opera_arm.h"
#include "opera_cdrom.h"
#include "opera_clock.h"
#include "opera_core.h"
#include "opera_dsp.h"
#include "opera_madam.h"
#include "opera_mem.h"
#include "opera_nvram.h"
#include "opera_pbus.h"
#include "opera_region.h"
#include "opera_vdlp.h"
#include "opera_xbus.h"
#include "machine.h"
#include "prng16.h"
#include "prng32.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FILE *g_disc; static int g_raw, g_skip; static uint32_t g_sector, g_reads;
static uint32_t g_picture[384 * 288];
static void line(const struct opera_vdlp_line_s *l) {            /* by its number: a program may mix lines of 320 and 384 pixels */
    int w = opera_region_width(), x; uint32_t *d = g_picture + l->y * w;
    if((unsigned)l->y >= opera_region_height()) return;
    for(x = 0; x < w; x++) {
        uint32_t p = l->src && x < l->width ? l->src[x] >> (l->low ? 0 : 16) & 0xFFFF : 0;
        if(!p) d[x] = l->src ? l->background & 0xFFFFFF : 0;
        else if(l->bypass && p & 0x8000) d[x] = (p & 0x7C00) << 9 | (p & 0x3E0) << 6 | (p & 31) << 3;
        else d[x] = l->clut[0][p >> 10 & 31] << 16 | l->clut[1][p >> 5 & 31] << 8 | l->clut[2][p & 31];
    }
}
static uint32_t *g_sound; static size_t g_sounds, g_soundroom;

static void disc_open(const char *name) {
    unsigned char head[16];
    if(g_disc) fclose(g_disc);
    if(!(g_disc = fopen(name, "rb")) || fread(head, 1, 16, g_disc) != 16) { perror(name); exit(1); }
    g_raw = !memcmp(head, "\0\377\377\377\377\377\377\377\377\377\377\0", 12);
    g_skip = g_raw ? (head[15] == 2 ? 24 : 16) : 0;
}
static uint32_t disc_size(void) { fseek(g_disc, 0, SEEK_END); return ftell(g_disc) / (g_raw ? 2352 : 2048); }
static void disc_seek(uint32_t s) { g_sector = s; }
static void disc_read(void *to, size_t n) {
    g_reads++;
    memset(to, 0, n);
    fseek(g_disc, (long)g_sector * (g_raw ? 2352 : 2048) + (n == 2048 ? g_skip : 0), SEEK_SET);
    if(fread(to, 1, n, g_disc) != n) fprintf(stderr, "short read at %u\n", g_sector);
}
static void *callback(int cmd, void *data) {
    if(cmd == EXT_DSP_TRIGGER) {
        if(g_sounds == g_soundroom) g_sound = realloc(g_sound, (g_soundroom = g_soundroom * 2 + 65536) * 4);
        g_sound[g_sounds++] = opera_dsp_loop();
    }
    return NULL;
}
static void picture(const char *dir, int n) {
    char name[600]; FILE *f; unsigned i, w = opera_region_width(), h = opera_region_height();
    snprintf(name, sizeof name, "%s/f%06d.ppm", dir, n);
    if(!(f = fopen(name, "wb"))) { perror(name); exit(1); }
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    for(i = 0; i < w * h; i++) { putc(g_picture[i] >> 16, f); putc(g_picture[i] >> 8, f); putc(g_picture[i], f); }
    fclose(f);
}
static void keys(const char *script, int frame) {
    static opera_pbus_joypad_t pad; const char *p = script; int at, used; char what[80];
    while(p && sscanf(p, " %d:%79s%n", &at, what, &used) == 2) {
        p += used;
        if(at != frame) continue;
        memset(&pad, 0, sizeof pad);
        for(char *k = strtok(what, "+"); k; k = strtok(NULL, "+")) {
            if(!strcmp(k, "up")) pad.u = 1;
            else if(!strcmp(k, "down")) pad.d = 1;
            else if(!strcmp(k, "left")) pad.l = 1;
            else if(!strcmp(k, "right")) pad.r = 1;
            else if(!strcmp(k, "a")) pad.a = 1;
            else if(!strcmp(k, "b")) pad.b = 1;
            else if(!strcmp(k, "c")) pad.c = 1;
            else if(!strcmp(k, "start")) pad.p = 1;
            else if(!strcmp(k, "x")) pad.x = 1;
            else if(!strcmp(k, "lt")) pad.lt = 1;
            else if(!strcmp(k, "rt")) pad.rt = 1;
        }
    }
    opera_pbus_reset(); opera_pbus_add_joypad(&pad); opera_pbus_pad();
}
static void put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }

int main(int argc, char **argv) {
    const char *script = NULL, *out = NULL, *wav = NULL, *nv = NULL, *other = NULL; const char *save_to = NULL, *load_from = NULL; int every = 0, i, frames, change = -1, save_at = -1; FILE *f; clock_t t;
    if(argc < 4) { fprintf(stderr, "refhost ROM DISC FRAMES [options]\n"); return 2; }
    frames = atoi(argv[3]);
    disc_open(argv[2]);
    opera_mem_init(DRAM_VRAM_STOCK);
    if(!(f = fopen(argv[1], "rb"))) { perror(argv[1]); return 1; }
    if(!fread(ROM1, 1, ROM1_SIZE, f)) return 1;
    fclose(f);
    opera_mem_rom1_byteswap32_if_le(); opera_mem_rom2_clear();
    opera_cdrom_set_callbacks(disc_size, disc_seek, disc_read, NULL); opera_cdrom_set_speed(2);
    opera_region_set_NTSC();
    opera_vdlp_set_pixel_format(VDLP_PIXEL_FORMAT_XRGB8888);
    opera_vdlp_set_video_buffer(g_picture); opera_vdlp_line_hook = line;
    prng16_seed(1); prng32_seed(1);
    for(i = 4; i < argc; i++) {
        if(!strcmp(argv[i], "-v")) { opera_madam_kprint_enable(); setvbuf(stdout, NULL, _IOLBF, 0); }
        else if(!strcmp(argv[i], "-P")) opera_region_set_PAL1();
        else if(!strcmp(argv[i], "-Q")) opera_region_set_PAL2();         /* for programs with pictures of 384 x 288 */
        else if(i + 1 >= argc) return 2;
        else if(!strcmp(argv[i], "-S")) { save_at = atoi(argv[++i]); save_to = strchr(argv[i], ':') + 1; }
        else if(!strcmp(argv[i], "-L")) load_from = argv[++i];
        else if(!strcmp(argv[i], "-R")) { uint8_t *r = calloc(1, 1 << 20); if(!(f = fopen(argv[++i], "rb")) || !fread(r, 1, 1 << 20, f)) return 1; fclose(f); opera_mem_rom2_set(r, 1 << 20); }
        else if(!strcmp(argv[i], "-k")) script = argv[++i];
        else if(!strcmp(argv[i], "-e")) every = atoi(argv[++i]);
        else if(!strcmp(argv[i], "-o")) out = argv[++i];
        else if(!strcmp(argv[i], "-w")) wav = argv[++i];
        else if(!strcmp(argv[i], "-n")) nv = argv[++i];
        else if(!strcmp(argv[i], "-s")) { change = atoi(argv[++i]); other = strchr(argv[i], ':') + 1; }
    }
    if(opera_3do_init(callback)) { fprintf(stderr, "init failed\n"); return 1; }
    if(nv && (f = fopen(nv, "rb"))) { if(!fread(NVRAM, 1, NVRAM_SIZE, f)) return 1; fclose(f); }
    else opera_nvram_init(NVRAM, NVRAM_SIZE);
    if(load_from && (f = fopen(load_from, "rb"))) { static uint8_t b[5 << 20]; size_t k = fread(b, 1, sizeof b, f); fclose(f); if((i = machine_state_load(b, k))) { fprintf(stderr, "state: %d\n", i); return 1; } }
    t = clock();
    for(i = 1; i <= frames; i++) {
        if(i == save_at) { void *b = malloc(machine_state_size()); uint32_t k = machine_state_save(b); if((f = fopen(save_to, "wb"))) { fwrite(b, 1, k, f); fclose(f); } free(b); }
        if(i == change) { opera_xbus_device_eject(0); disc_open(other); }
        if(i == change + 60 && change > 0) opera_xbus_device_load(0, NULL);
        keys(script, i);
        opera_3do_process_frame();
        if(every && out && i % every == 0) picture(out, i);
    }
    printf("%d frames in %.1f s, %u sectors, %zu samples\n", frames, (double)(clock() - t) / CLOCKS_PER_SEC, g_reads, g_sounds);
    if(nv && (f = fopen(nv, "wb"))) { fwrite(NVRAM, 1, NVRAM_SIZE, f); fclose(f); }
    if(wav && (f = fopen(wav, "wb"))) {
        fwrite("RIFF", 1, 4, f); put32(f, 36 + g_sounds * 4); fwrite("WAVEfmt ", 1, 8, f); put32(f, 16); put32(f, 0x20001);
        put32(f, 44100); put32(f, 176400); put32(f, 0x100004); fwrite("data", 1, 4, f); put32(f, g_sounds * 4);
        fwrite(g_sound, 4, g_sounds, f); fclose(f);
    }
    return 0;
}
