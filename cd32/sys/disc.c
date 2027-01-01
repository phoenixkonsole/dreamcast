/* The CD on the PC: CUE with BIN or WAV, or an ISO. Music is not heard, but its time passes. */
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include "cd32.h"
#include "disc.h"
cd_toc toc; int cd_present;
static struct { FILE *f; long at; int size, user, mode2; uint32_t n; } T[99];
static uint32_t play_from, play_to, play_at; static int playing;
static uint32_t len_of(FILE *f) { long n; fseek(f, 0, SEEK_END); n = ftell(f); return (uint32_t)n; }
int disc_open(const char *path)
{
    static char dir[1024], line[1024], name[1024], file[2100];
    FILE *cue; char *s; int n = 0, wav = 0; uint32_t start = 0; FILE *cur = NULL; long pre = 0;
    memset(&toc, 0, sizeof toc); memset(T, 0, sizeof T); cd_present = 0;
    if (!path) return 0;
    s = strrchr(path, '.');
    if (!s || strcasecmp(s, ".cue")) {
        FILE *f = fopen(path, "rb"); uint8_t h[16]; uint32_t len;
        if (!f) return 0;
        len = len_of(f); rewind(f); if (fread(h, 1, 16, f) != 16) return 0;
        T[0].f = f; T[0].size = !memcmp(h, "\0\377\377\377\377\377\377\377\377\377\377\0", 12) ? 2352 : 2048;
        T[0].mode2 = T[0].size == 2352 && h[15] == 2; T[0].user = T[0].size == 2352 ? T[0].mode2 ? 24 : 16 : 0;
        T[0].n = len / (uint32_t)T[0].size;
        toc.n = 1; toc.t[0].track = 1; toc.t[0].ctl = 4; toc.leadout = T[0].n; cd_present = 1;
        return 1;
    }
    snprintf(dir, sizeof dir, "%s", path); s = strrchr(dir, '/'); if (s) s[1] = 0; else dir[0] = 0;
    if (!(cue = fopen(path, "r"))) return 0;
    while (fgets(line, sizeof line, cue)) {
        int num, m, sec, fr; char type[64];
        s = line; while (*s == ' ' || *s == '\t') s++;
        if (!strncasecmp(s, "FILE", 4)) {
            char *a = strchr(s, '"'), *b = a ? strchr(a + 1, '"') : NULL;
            if (n && cur) { long end = (long)len_of(cur); T[n - 1].n = (uint32_t)((end - T[n - 1].at) / T[n - 1].size); start = toc.t[n - 1].lba + T[n - 1].n; }
            if (a && b) { *b = 0; snprintf(name, sizeof name, "%s", a + 1); b++; } else { sscanf(s + 4, "%1000s", name); b = s; }
            wav = strstr(b, "WAVE") != NULL;
            snprintf(file, sizeof file, "%s%s", dir, name);
            cur = fopen(file, "rb"); if (!cur) { fprintf(stderr, "no %s\n", file); return 0; }
            pre = wav ? 44 : 0;
        } else if (sscanf(s, "TRACK %d %63s", &num, type) == 2 && n < 99) {
            T[n].f = cur; T[n].size = strstr(type, "2048") ? 2048 : strstr(type, "2336") ? 2336 : 2352; T[n].at = -1;
            T[n].mode2 = strstr(type, "MODE2") != NULL; T[n].user = T[n].size == 2048 ? 0 : T[n].size == 2336 ? 8 : T[n].mode2 ? 24 : 16;
            toc.t[n].track = num; toc.t[n].ctl = strstr(type, "AUDIO") ? 0 : 4; toc.t[n].lba = start; n++;
        } else if (sscanf(s, "INDEX 01 %d:%d:%d", &m, &sec, &fr) == 3 && n) {
            uint32_t f = (uint32_t)((m * 60 + sec) * 75 + fr);
            T[n - 1].at = pre + (long)f * T[n - 1].size;
            toc.t[n - 1].lba = start + f;
            if (n > 1 && T[n - 2].f == cur) T[n - 2].n = toc.t[n - 1].lba - toc.t[n - 2].lba;
        } else if (sscanf(s, "PREGAP %d:%d:%d", &m, &sec, &fr) == 3) start += (uint32_t)((m * 60 + sec) * 75 + fr);
    }
    fclose(cue);
    if (!n) return 0;
    T[n - 1].n = (uint32_t)(((long)len_of(T[n - 1].f) - T[n - 1].at) / T[n - 1].size);
    toc.n = n; toc.leadout = toc.t[n - 1].lba + T[n - 1].n; cd_present = 1;
    return 1;
}
int cd_sector(uint32_t lba, uint8_t *raw)
{
    int i; static uint8_t b[2352];
    for (i = toc.n; i--; ) if (lba >= toc.t[i].lba) break;
    if (i < 0 || !T[i].f || lba - toc.t[i].lba >= T[i].n) return -1;
    fseek(T[i].f, T[i].at + (long)(lba - toc.t[i].lba) * T[i].size, SEEK_SET);
    if (T[i].size == 2352) return fread(raw, 1, 2352, T[i].f) == 2352 ? 1 : -1;
    if (fread(b, 1, (size_t)T[i].size, T[i].f) != (size_t)T[i].size) return -1;
    cd_make_raw(lba, T[i].size == 2336 ? b : b, T[i].size == 2336 ? 2 : T[i].mode2, raw);
    return 1;
}
void cd_ahead(uint32_t lba) { (void)lba; }
void cd_play(uint32_t from, uint32_t to) { play_from = from; play_to = to; play_at = clk; playing = 1; }
void cd_pause(int on)
{
    uint32_t at = 0;
    if (!playing) return;
    if (on && playing == 1) { cd_playing(&at); play_from = at; playing = 2; } else if (!on && playing == 2) { play_at = clk; playing = 1; }
}
void cd_stop(void) { playing = 0; }
int cd_playing(uint32_t *lba)
{
    uint32_t p = play_from;
    if (!playing) return 0;
    if (playing == 1) p += (clk - play_at) / (3546895 / 75);
    if (p >= play_to || p >= toc.leadout) { playing = 0; return 0; }
    if (lba) *lba = p;
    return playing;
}
void cd_mute(int on) { (void)on; }
