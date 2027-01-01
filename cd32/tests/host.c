/* The CD32 on the PC: runs a disc without a screen, writes pictures and sound.
 *   host ROMDIR DISC.cue|.iso|- [-n frames] [-s 100,200] [-S every] [-o out] [-k "120:red 200-260:right"] [-a sound.wav] [-f disk.adf] [-F 0|1|2] [-N] [-v]
 * -F: without fast memory; -N: NTSC; -m: port 1 is a mouse; -c 500:other.cue changes the CD; -v tells where the CPU is;
 * -r 500:800: keeps a state at 500, plays to 800, goes back and plays it again, which must give the same pictures and the same sound */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifndef NO_ZLIB
#include <zlib.h>
#endif
#include "../sys/cd32.h"
#include "../sys/disc.h"
static uint8_t mem[RAM_SIZE + 64] __attribute__((aligned(64))), r0[ROM_SIZE], r1[ROM_SIZE];
uint8_t *ram = mem, *rom = r0, *ext = r1;
static uint16_t pic[FB_W * FB_H]; static uint8_t fb_wide[FB_H]; static uint32_t known[FB_H][2]; unsigned lines_same, lines_drawn;
void video_line(int y, int r, const uint16_t *p) { memset(pic + y * FB_W, 0, FB_W * 2); memcpy(pic + y * FB_W, p, (size_t)r * 736); fb_wide[y] = (uint8_t)r; lines_drawn++; }
int video_known(int y, uint32_t a, uint32_t b) { if (!getenv("ALL") && known[y][0] == a && known[y][1] == b && b) { lines_same++; return 1; } known[y][0] = a; known[y][1] = b; return 0; }
static const char *out = "."; static int shots[256], nshots, every;
static struct { int from, to; uint32_t pad; int key, port, dx, dy; } K[256]; static int nk;

#ifdef NO_ZLIB
static void png(const char *name)                               /* a PPM all the same */
{
    int w = FB_W, h = ntsc ? 240 : 284, y, x; FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", w, h * 2);
    for (y = 0; y < h * 2; y++) { const uint16_t *p = pic + y / 2 * FB_W; for (x = 0; x < w; x++) { unsigned v = p[fb_wide[y / 2] == 2 ? x : x / 2]; fputc((int)((v >> 11) * 255 / 31), f); fputc((int)((v >> 5 & 63) * 255 / 63), f); fputc((int)((v & 31) * 255 / 31), f); } }
    fclose(f);
}
#else
static void png(const char *name)
{
    int w = 640, h = ntsc ? 240 : 284, y, x, i; static uint8_t *b; uLongf n; FILE *f; uint8_t *z, hd[13]; uint32_t c;
    w = FB_W; b = realloc(b, (size_t)(w * 3 + 1) * (size_t)h * 2);
    for (y = 0; y < h * 2; y++) { uint8_t *o = b + y * (w * 3 + 1); const uint16_t *p = pic + y / 2 * FB_W; *o++ = 0;
        for (x = 0; x < w; x++) { unsigned v = p[fb_wide[y / 2] == 2 ? x : x / 2]; *o++ = (uint8_t)((v >> 11) * 255 / 31); *o++ = (uint8_t)((v >> 5 & 63) * 255 / 63); *o++ = (uint8_t)((v & 31) * 255 / 31); } }
    n = compressBound((uLong)((w * 3 + 1) * h * 2)); z = malloc(n); compress(z, &n, b, (uLong)((w * 3 + 1) * h * 2));
    if (!(f = fopen(name, "wb"))) return;
    fwrite("\211PNG\r\n\032\n", 1, 8, f);
#define CH(t, d, l) do { uint8_t q[8] = { (uint8_t)((l) >> 24), (uint8_t)((l) >> 16), (uint8_t)((l) >> 8), (uint8_t)(l) }; memcpy(q + 4, t, 4); fwrite(q, 1, 8, f); if (l) fwrite(d, 1, l, f); c = (uint32_t)crc32(0, q + 4, 4); if (l) c = (uint32_t)crc32(c, d, (uInt)(l)); for (i = 24; i >= 0; i -= 8) fputc((int)(c >> i & 255), f); } while (0)
    memset(hd, 0, 13); hd[2] = (uint8_t)(w >> 8); hd[3] = (uint8_t)w; hd[6] = (uint8_t)(h * 2 >> 8); hd[7] = (uint8_t)(h * 2); hd[8] = 8; hd[9] = 2;
    CH("IHDR", hd, 13u); CH("IDAT", z, n); CH("IEND", hd, 0u);
    fclose(f); free(z);
}
#endif
void video_frame(void)
{
    int i; char n[1200];
    for (i = 0; i < nshots; i++) if (shots[i] == (int)frames) goto shoot;
    if (!every || frames % (uint32_t)every) return;
shoot:
    snprintf(n, sizeof n, "%s/f%05u.png", out, frames); png(n);
}
void serial_out(int c) { fputc(c, stderr); }
#ifdef CD32_TRACE
void cd32_wrote(uint32_t a, uint32_t n)
{
    static uint32_t w = 1; if (w == 1) { const char *e = getenv("WATCH"); w = e ? (uint32_t)strtoul(e, NULL, 16) : 0; }
    if (w && a <= w && w < a + n) fprintf(stderr, "frame %u pc %06x wrote %06x+%x bltcon %08x: %08x\n", frames, cpu_pc(), a, n, blt_info(), rd32(ram + w));
}
void cd32_trace(unsigned pc)
{
    static unsigned ring[256], at; static int done; unsigned i;
    ring[at++ & 255] = pc;
    {                                                           /* HOT=2700: the instructions of 50 pictures from there on that ran most often */
        static int hot = -1; static uint32_t *n; if (hot < 0) { const char *e = getenv("HOT"); hot = e ? atoi(e) : 0; if (hot) n = calloc(1 << 23, 4); }
        if (hot && (int)frames >= hot) {
            if ((int)frames < hot + 50) n[(pc & 0xFFFFFF) >> 1]++;
            else { int k, j; for (k = 0; k < 48; k++) { uint32_t b = 0; for (j = 1; j < 1 << 23; j++) if (n[j] > n[b]) b = (uint32_t)j; if (!n[b]) break; { uint32_t a = b * 2; int q; fprintf(stderr, "HOT %06x %8u ", a, n[b]); for (q = 0; q < 8; q += 2) fprintf(stderr, " %04x", bus_r(a + (uint32_t)q, 1)); } fprintf(stderr, "\n"); n[b] = 0; } hot = 0; }
        }
    }
    if (done) return;
    { static unsigned bp = ~0u; if (bp == ~0u) { const char *e = getenv("BP"); bp = e ? (unsigned)strtoul(e, NULL, 16) : 0; } if (bp && pc == bp) { { const char *m = getenv("RAMTO"); FILE *f = m ? fopen(m, "wb") : NULL; if (f) { fwrite(ram, 1, RAM_SIZE, f); fclose(f); for (i = 0; i < 256; i++) fprintf(stderr, "%06x ", ring[(at + i) & 255]); fputc(10, stderr); } } fprintf(stderr, "bp %x", pc); for (i = 0; i < 16; i++) fprintf(stderr, " %08x", cpu_reg((int)i)); fprintf(stderr, " stack"); for (i = 0; i < (getenv("DEEP") ? 90u : 6u); i++) fprintf(stderr, " %08x", rd32(ram + ((cpu_reg(15) + i * 4) & (RAM_SIZE - 1)))); fputc('\n', stderr); if (getenv("STR")) { uint32_t a = cpu_reg(atoi(getenv("STR"))) & 0xFFFFFF, k; fputs(" string ", stderr); for (k = 0; k < 60 && a + k < RAM_SIZE && ram[a + k]; k++) fputc(ram[a + k], stderr); fputc('\n', stderr); } if (getenv("RING")) goto dump; } }
    { static int at_f = -1; if (at_f < 0) { const char *e = getenv("AT"); at_f = e ? atoi(e) : 0; } if (at_f && frames >= (unsigned)at_f) goto dump; }
    if (pc == 0xF800E0 && frames > 5) goto dump;
    if (pc >= 0xF80000 && pc < 0x1000000) return; if (pc >= 0xE00000 && pc < 0xE80000) return; if (pc < RAM_SIZE) return;
dump:
    done = 1; for (i = 0; i < 256; i++) fprintf(stderr, "%06x%c", ring[(at + i) & 255], i % 12 == 11 ? '\n' : ' ');
    for (i = 0; i < 16; i++) fprintf(stderr, " %08x", cpu_reg((int)i)); fprintf(stderr, "\nframe %u\n", frames);
}
#endif
static int load(const char *dir, const char *n, uint8_t *to) { char p[1200]; FILE *f; snprintf(p, sizeof p, "%s/%s", dir, n); f = fopen(p, "rb"); if (!f || fread(to, 1, ROM_SIZE, f) != ROM_SIZE) { fprintf(stderr, "no %s\n", p); return 0; } fclose(f); return 1; }
static void keys(char *s)
{
    static const struct { const char *n; uint32_t b; } P[] = { { "right", 1 }, { "left", 2 }, { "down", 4 }, { "up", 8 }, { "red", 16 }, { "blue", 32 }, { "green", 64 }, { "yellow", 128 }, { "ffw", 256 }, { "rew", 512 }, { "play", 1024 } };
    char *t;
    for (t = strtok(s, " "); t && nk < 256; t = strtok(NULL, " ")) {
        char *c = strchr(t, ':'), *d = strchr(t, '-'), *w; int a = atoi(t), b = d && c && d < c ? atoi(d + 1) : a + 6; unsigned i;
        if (!c) continue;
        K[nk].from = a; K[nk].to = b; K[nk].key = -1; K[nk].port = 1;
        for (w = c + 1; w; ) {                                  /* right+red, key45 (a raw key, hexadecimal), lmb, rmb, mouse3/-2 */
            char *p = strchr(w, '+'); if (p) *p++ = 0;
            if (w[0] == '2' ) { K[nk].port = 0; w++; }
            if (!strncmp(w, "key", 3)) K[nk].key = (int)strtol(w + 3, NULL, 16);
            else if (!strcmp(w, "lmb")) K[nk].pad |= 1u << 16; else if (!strcmp(w, "rmb")) K[nk].pad |= 1u << 17;
            else if (!strncmp(w, "mouse", 5)) sscanf(w + 5, "%d/%d", &K[nk].dx, &K[nk].dy);
            else for (i = 0; i < sizeof P / sizeof *P; i++) if (!strcmp(P[i].n, w)) K[nk].pad |= P[i].b;
            w = p;
        }
        nk++;
    }
}
int main(int n, char **v)
{
    int i, last = 600, verbose = 0, swap_at = 0, back_at = 0, back_to = 0, differ = 0, again = 0; static uint32_t was_pic[100000]; FILE *snd = NULL; long total = 0; const char *other = NULL; clock_t t0;
    static int16_t s[4096]; static uint8_t disk[901120];
    if (n < 3) { fprintf(stderr, "host ROMDIR DISC [-n frames] [-s 100,200] [-S every] [-o dir] [-k keys] [-a wav] [-f adf] [-F 0|1|2] [-N] [-m] [-c frame:disc]\n"); return 2; }
    for (i = 3; i < n; i++) switch (v[i][1]) {
        case 'n': last = atoi(v[++i]); break;
        case 's': { char *t = strtok(v[++i], ","); for (; t; t = strtok(NULL, ",")) shots[nshots++] = atoi(t); break; }
        case 'S': every = atoi(v[++i]); break;
        case 'o': out = v[++i]; break;
        case 'k': keys(v[++i]); break;
        case 'a': snd = fopen(v[++i], "wb"); fseek(snd, 44, SEEK_SET); break;
        case 'f': { FILE *f = fopen(v[++i], "rb"); if (f && fread(disk, 1, sizeof disk, f)) { floppy_on = 1; floppy_insert(disk, sizeof disk); fclose(f); } break; }
        case 'F': fast_on = atoi(v[++i]); break;
        case 'N': ntsc = 1; break;
        case 'm': pad_is_mouse = 1; break;
        case 'c': swap_at = atoi(v[++i]); other = strchr(v[i], ':') + 1; break;
        case 'v': verbose = 1; break;
        case 'r': sscanf(v[++i], "%d:%d", &back_at, &back_to); break;
    }
    if (!load(v[1], "aros-rom.bin", rom) || !load(v[1], "aros-ext.bin", ext)) return 1;
    if (strcmp(v[2], "-") && !disc_open(v[2])) { fprintf(stderr, "no disc %s\n", v[2]); return 1; }
    machine_reset();
    t0 = clock();
    while ((int)frames < last) {
        int k; uint32_t was = 0; static int down[256];
        pad[0] = pad[1] = 0; mouse_buttons = 0;
        for (i = 0; i < nk; i++) {
            int on = (int)frames >= K[i].from && (int)frames < K[i].to;
            if (on) { pad[K[i].port] |= K[i].pad & 0xFFFF; mouse_buttons |= K[i].pad >> 16; if (K[i].dx || K[i].dy) mouse_move(K[i].dx, K[i].dy); }
            if (K[i].key >= 0 && on != down[i]) { key_send(K[i].key | (on ? 0 : 0x80)); down[i] = on; }
        }
        (void)was;
        if (other && (int)frames == swap_at) { disc_open(NULL); akiko_media(0); }
        if (other && (int)frames == swap_at + 100) { disc_open(other); akiko_media(1); }
        machine_frame();
        { uint32_t h = back_to ? 1 : 0, j; if (h) for (j = 0; j < sizeof pic / 4; j++) h = (h ^ ((uint32_t *)pic)[j]) * 16777619u;
        while ((k = paula_out(s, 2048))) { total += k; if (h) for (j = 0; j < (uint32_t)k; j++) h = (h ^ ((uint32_t *)s)[j]) * 16777619u; if (snd) fwrite(s, 4, (size_t)k, snd); }
        if (back_to && !again && (int)frames > back_at && (int)frames <= back_to) was_pic[frames] = h;
        if (again && h != was_pic[frames] && !differ++) fprintf(stderr, "state: picture %u differs\n", frames);
        }
        if (back_to && !again && (int)frames == back_at) { clock_t c = clock(); uint32_t b = state_save(); fprintf(stderr, "state: %u KB in %.0f ms\n", b >> 10, (double)(clock() - c) * 1000 / CLOCKS_PER_SEC); }
        if (back_to && (int)frames == back_to) {
            if (again) { fprintf(stderr, "state: %d of %d pictures differ\n", differ, back_to - back_at); return differ != 0; }
            memset(ram, 0x55, RAM_SIZE); if (!state_load()) return 1;
            again = 1; frames = (uint32_t)back_at;                  /* the same keys at the same pictures */
        }
        if (verbose && frames % 50 == 0) fprintf(stderr, "%5u pc %06x sp %06x dma %04x ena %04x cd %d unknown %u\n", frames, cpu_pc(), cpu_reg(15), dmacon, intena, cd_read_sector, bus_unknown);
    }
    if (snd) {
        uint32_t b = (uint32_t)total * 4, h[11] = { 0x46464952, b + 36, 0x45564157, 0x20746D66, 16, 0x00020001, SOUND_HZ, SOUND_HZ * 4, 0x00100004, 0x61746164, b };
        rewind(snd); fwrite(h, 4, 11, snd); fclose(snd);
    }
    fprintf(stderr, "%u frames in %.1f s, lines drawn %u, the same %u\n", frames, (double)(clock() - t0) / CLOCKS_PER_SEC, lines_drawn, lines_same);
    return 0;
}
