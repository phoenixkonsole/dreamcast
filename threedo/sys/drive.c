/* The disc of the 3DO in the drive of the Dreamcast: a disc of the creator with one or many games, or a real 3DO CD that is put
 * in after the start. A thread does all that the drive has to do and reads ahead; the machine never waits for it. */
#include "dc.h"
#include <dc/cdrom.h>
#include <kos.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#define CHUNK 16
#define SLOTS 512                                            /* 1 MB; a multiple of CHUNK */
#define AHEAD 160
struct game drive_game[MOST_GAMES]; int drive_games; struct drive_stats drive_stats;
static uint8_t *cache; static volatile uint32_t tag[SLOTS]; /* the sector of the drive in this slot */
static volatile int state = DRIVE_BUSY, look; static volatile uint32_t want, base, limit; static uint32_t sector_now;
static semaphore_t wake, came; static uint8_t sec[2048] __attribute__((aligned(32)));

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t be32(const uint8_t *p) { return p[3] | p[2] << 8 | p[1] << 16 | (uint32_t)p[0] << 24; }
static int one(uint32_t fad) { return cdrom_read_sectors_ex(sec, fad, 1, false); }
static int is_3do(const uint8_t *p) { return p[0] == 1 && !memcmp(p + 1, "ZZZZZ", 5); }

/* GAMES.LST has a line "file|title" for each game */
static int ours(uint32_t first) {
    static struct { char name[16]; uint32_t at, size; } file[MOST_GAMES + 8]; int files = 0; char *list = NULL; uint32_t size = 0;
    if(one(first + 16) || memcmp(sec + 1, "CD001", 5)) return -1;
    uint32_t dir = le32(sec + 158), n = (le32(sec + 166) + 2047) / 2048;
    for(uint32_t s = 0; s < n; s++) {
        if(one(dir + 150 + s)) return -1;
        for(uint8_t *p = sec; p < sec + 2048 && *p; p += *p) {
            if(p[25] & 2 || files >= MOST_GAMES + 8) continue;
            int k = p[32] > 15 ? 15 : p[32]; memcpy(file[files].name, p + 33, k); file[files].name[k] = 0;
            char *v = strchr(file[files].name, ';'); if(v) *v = 0;
            file[files].at = le32(p + 2) + 150; file[files++].size = le32(p + 10);
        }
    }
    for(int i = 0; i < files; i++) if(!strcmp(file[i].name, "GAMES.LST")) {
        uint32_t k = (file[i].size + 2047) / 2048; size = file[i].size; if(k > 32) k = 32;
        if(!(list = calloc(k * 2048 + 1, 1))) return -1;
        for(uint32_t s = 0; s < k; s++) { if(one(file[i].at + s)) { free(list); return -1; } memcpy(list + s * 2048, sec, 2048); }
        list[size < k * 2048 ? size : k * 2048] = 0;
    }
    if(!list) return -1;
    for(char *l = strtok(list, "\r\n"); l && drive_games < MOST_GAMES; l = strtok(NULL, "\r\n")) {
        char *t = strchr(l, '|'); if(!t) continue; *t++ = 0;
        for(int i = 0; i < files; i++) if(!strcmp(file[i].name, l)) {
            struct game *g = drive_game + drive_games++; g->fad = file[i].at; g->sectors = file[i].size / 2048;
            strncpy(g->title, t, sizeof g->title - 1); g->title[sizeof g->title - 1] = 0;
        }
    }
    free(list);
    return drive_games ? 0 : -1;
}
static void examine(void) {
    static cd_toc_t toc; int s = 0, type = 0, r, gd;
    base = limit = 0; drive_games = 0; for(int i = 0; i < SLOTS; i++) tag[i] = 0;
    r = cdrom_reinit();
    if(cdrom_get_status(&s, &type) < 0 || s == CD_STATUS_OPEN || s == CD_STATUS_NO_DISC || r == ERR_NO_DISC) { state = s == CD_STATUS_OPEN ? DRIVE_OPEN : DRIVE_EMPTY; return; }
    gd = type == CD_GDROM; memset(&toc, 255, sizeof toc);
    if(r || cdrom_read_toc(&toc, gd)) { state = DRIVE_WRONG; printf("3DO disc: cannot be read, %d type %x\n", r, type); return; }
    for(int i = 0; i < 99 && !drive_games; i++) if(toc.entry[i] != 0xFFFFFFFF && TOC_CTRL(toc.entry[i]) == 4) {
        uint32_t f = TOC_LBA(toc.entry[i]);
        if(!ours(f)) break;
        drive_games = 0;
        if(!gd && !one(f) && is_3do(sec)) {                  /* the volume header has the number of blocks */
            uint32_t n = be32(sec + 80), end = TOC_LBA(toc.leadout_sector) - f;
            drive_game[0].fad = f; drive_game[0].sectors = n && n < end ? n : end; strcpy(drive_game[0].title, "3DO CD"); drive_games = 1;
        }
    }
    state = drive_games ? DRIVE_READY : DRIVE_WRONG;
    printf("3DO disc: type %x, %d games\n", type, drive_games);
}
static int next_wanted(uint32_t *from) {
    uint32_t w = want, s = w - (w - base) % CHUNK; if(!w) return 0;
    for(; s < w + AHEAD && s < limit; s += CHUNK) if(tag[(s - base) % SLOTS] != s) { *from = s; return 1; }
    return 0;
}
static void fetch(uint32_t s) {
    uint32_t n = limit - s < CHUNK ? limit - s : CHUNK; int r = 0; uint8_t *to = cache + (s - base) % SLOTS * 2048;
    for(int i = 0; i < CHUNK; i++) tag[(s - base) % SLOTS + i] = 0;
    for(int t = 0; t < 3 && (r = cdrom_read_sectors_ex(to, s, n, true)); t++) if(r == ERR_NO_DISC || r == ERR_DISC_CHG) { state = DRIVE_OPEN; return; }
    if(r) { drive_stats.errors++; for(uint32_t i = 0; i < n; i++) if(one(s + i)) memset(to + i * 2048, 0, 2048); else memcpy(to + i * 2048, sec, 2048); }
    for(uint32_t i = 0; i < CHUNK; i++) tag[(s - base) % SLOTS + i] = s + i;
    drive_stats.reads++; if(sem_count(&came) < 1) sem_signal(&came);
}
static void *drive(void *a) {
    uint64_t looked = 0;
    for(;;) {
        uint32_t s;
        if(look) { look = 0; examine(); continue; }
        if(state == DRIVE_READY && next_wanted(&s)) { fetch(s); continue; }
        sem_wait_timed(&wake, 100);
        uint64_t t = timer_ms_gettime64(); int st = 0, type;
        if(t - looked < 500) continue;                       /* twice a second: is the lid open? */
        looked = t; if(cdrom_get_status(&st, &type) < 0) continue;
        if(st == CD_STATUS_OPEN) state = DRIVE_OPEN;
        else if(st == CD_STATUS_NO_DISC) state = DRIVE_EMPTY;
        else if((state == DRIVE_OPEN || state == DRIVE_EMPTY) && st != CD_STATUS_BUSY) { state = DRIVE_BUSY; look = 1; }
    }
    return NULL;
}
int drive_init(void) {
    static const kthread_attr_t a = { true, 16384, NULL, PRIO_DEFAULT - 1, "drive" };
    if(!(cache = memalign(32, SLOTS * 2048))) return -1;
    sem_init(&wake, 0); sem_init(&came, 0); look = 1;
    return thd_create_ex(&a, drive, NULL) ? 0 : -1;
}
int drive_state(void) { return look ? DRIVE_BUSY : state; }
void drive_look(void) { state = DRIVE_BUSY; look = 1; sem_signal(&wake); }
void drive_choose(int n) {
    want = 0; thd_sleep(1);
    if(n < 0) { base = limit = 0; return; }
    base = drive_game[n].fad; limit = base + drive_game[n].sectors; want = base; sem_signal(&wake);
}
uint32_t drive_sectors(void) { return limit - base; }
void drive_seek(uint32_t s) { sector_now = s; }
static void ask(uint32_t f) { if(want != f) { uint32_t o = want; want = f; if((o ^ f) / CHUNK && sem_count(&wake) < 1) sem_signal(&wake); } }
int drive_there(uint32_t s) {
    if(s >= limit - base || state != DRIVE_READY) return 1;                  /* read below, as empty */
    s += base; ask(s); if(tag[(s - base) % SLOTS] == s) return 1;
    drive_stats.waits++; return 0;
}
void drive_read(void *to, unsigned long n) {
    uint32_t s = sector_now + base;
    memset(to, 0, n > 2048 ? n : 0);
    if(n > 2048) n = 2048;
    if(s < limit) for(int t = 0; t < 100 && state == DRIVE_READY; t++) {       /* label reads do not ask first */
        ask(s); if(tag[(s - base) % SLOTS] == s) { memcpy(to, cache + (s - base) % SLOTS * 2048, n); return; }
        sem_wait_timed(&came, 20);
    }
    memset(to, 0, n);
}
