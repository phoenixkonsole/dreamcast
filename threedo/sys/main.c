/* The 3DO on the Dreamcast: start, controllers, menu, change of discs, pace.
 *
 * For tests: KEYS="60:start 300:a 320:-" presses buttons from that field on, STATS=1 prints what a second costs,
 * SWAP="600:2" puts game 2 of the disc into the drive at field 600, PADS as KEYS, but for the menus too, in fields since the start. PROFILE=n says where the time goes before field n. */
#include "dc.h"
#include "machine.h"
#include "gpu.h"
#include "opera_3do.h"
#include "opera_arm.h"
#include "opera_cdrom.h"
#include "opera_core.h"
#include "opera_dsp.h"
#include "opera_mem.h"
#include "opera_pbus.h"
#include "opera_region.h"
#include "opera_xbus.h"
#include "prng16.h"
#include "prng32.h"
#include "slots.h"
#include <dc/flashrom.h>
#include <dc/maple/controller.h>
#include <dc/scif.h>
#include <kos.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
KOS_INIT_FLAGS(INIT_DEFAULT);
#define WHITE 0xFFFFFFFF
#define GREY 0xFFA0A8B8
#define GOLD 0xFFFFC040
#define T(en, de) (german ? de : en)
#ifndef KEYS
#define KEYS ""
#endif
#ifndef SWAP
#define SWAP ""
#endif
static char keys[8192] = KEYS;                           /* with STATS the disc can have others, in KEYS.TXT; a P before them: PAL */
static int german, playing = -1, pal, layout; static uint32_t field; static volatile uint32_t blanks;
static char note[80]; static uint64_t note_until;
static void say(const char *s) { strncpy(note, s, sizeof note - 1); note_until = timer_ms_gettime64() + 3000; printf("3DO %s\n", s); }
#define CLOCK_LEAST 154                                  /* 60 % */
static uint32_t fields_due(void) { return pal ? (uint32_t)(timer_us_gettime64() / 20000) : blanks; }        /* the fields that television has shown */
static void middle(int y, uint32_t c, const char *s) { video_text(320 - video_width(s) / 2, y, c, s); }
static void show_note(void) {
    if(timer_ms_gettime64() >= note_until) return;
    int w = video_width(note); video_box(320 - w / 2 - 12, 432, w + 24, 32, 0xC0101828); middle(436, WHITE, note);
}
static void blank(uint32_t code, void *a) { blanks++; }

/* ---- controllers */
static uint32_t follow(const char *p, unsigned when, uint32_t now) {      /* what a script presses at that time; now: what it pressed so far */
    unsigned at; int used; char what[40];
    static const struct { const char *n; uint32_t b; } key[] = { { "up", CONT_DPAD_UP }, { "down", CONT_DPAD_DOWN }, { "left", CONT_DPAD_LEFT }, { "right", CONT_DPAD_RIGHT },
        { "a", CONT_A }, { "b", CONT_B }, { "c", CONT_X }, { "x", CONT_Y }, { "start", CONT_START }, { "lt", 1 << 16 }, { "rt", 2 << 16 } };
    while(sscanf(p, " %u:%39s%n", &at, what, &used) == 2) {
        p += used; if(at != when) continue;
        now = 0; for(char *k = strtok(what, "+"); k; k = strtok(NULL, "+")) for(unsigned i = 0; i < sizeof key / sizeof *key; i++) if(!strcmp(k, key[i].n)) now |= key[i].b;
    }
    return now;
}
static uint32_t held(int port) {
#ifdef PADS
    static uint32_t pads, at; if(!port) { for(uint32_t n = blanks; at != n;) pads = follow(PADS, ++at, pads); if(pads) return pads; }
#endif
    maple_device_t *d = maple_enum_type(port, MAPLE_FUNC_CONTROLLER); cont_state_t *s = d ? maple_dev_status(d) : NULL; uint32_t b;
    if(!s) return 0;
    b = s->buttons; if(s->joyx < -50) b |= CONT_DPAD_LEFT; if(s->joyx > 50) b |= CONT_DPAD_RIGHT; if(s->joyy < -50) b |= CONT_DPAD_UP; if(s->joyy > 50) b |= CONT_DPAD_DOWN;
    return (b & 0xFFFF) | (s->ltrig > 60) << 16 | (s->rtrig > 60) << 17;
}
static uint32_t scripted(void) { static uint32_t now; return now = follow(keys, field, now); }
/* A B X Y as A B C or, the other way, as the 3DO has them side by side: X A B */
static const char *layout_name(void) { return layout ? "X A B = A B C, Y = X" : "A B X = A B C, Y = X"; }
static void press(uint32_t b) {
    opera_pbus_joypad_t p = { 0 };
    p.u = !!(b & CONT_DPAD_UP); p.d = !!(b & CONT_DPAD_DOWN); p.l = !!(b & CONT_DPAD_LEFT); p.r = !!(b & CONT_DPAD_RIGHT);
    p.a = !!(b & (layout ? CONT_X : CONT_A)); p.b = !!(b & (layout ? CONT_A : CONT_B)); p.c = !!(b & (layout ? CONT_B : CONT_X));
    p.x = !!(b & CONT_Y); p.p = !!(b & CONT_START); p.lt = b >> 16 & 1; p.rt = b >> 17 & 1;
    opera_pbus_add_joypad(&p);
}
static void released(void) { do { video_skip = 0; video_show(); } while(held(0)); }

/* ---- menus */
static int choose(const char *title, const char *(*text)(int), int count, int at) {     /* -1: back; B or left and right come as -2, -3 for the caller */
    uint32_t was = held(0); int rest = 0;
    for(;;) {
        uint32_t b = held(0), hit = b & ~was; const int rows = 13; int top = at - rows / 2;
        if(b != was) rest = 24; else if(b & (CONT_DPAD_UP | CONT_DPAD_DOWN) && !--rest) { hit = b; rest = 5; }
        was = b;
        if(hit & CONT_DPAD_UP) at = (at + count - 1) % count;
        if(hit & CONT_DPAD_DOWN) at = (at + 1) % count;
        if(hit & (CONT_A | CONT_START)) return at;
        if(hit & CONT_B) return -1;
        if(drive_state() != DRIVE_READY && drive_state() != DRIVE_BUSY && text(-1)) return -2;      /* this list is that of a disc */
        if(top > count - rows) top = count - rows;
        if(top < 0) top = 0;
        middle(36, GOLD, title);
        for(int i = top; i < count && i < top + rows; i++) {
            if(i == at) video_box(48, 76 + (i - top) * 28, 544, 28, 0x80305080);
            video_text(64, 78 + (i - top) * 28, i == at ? WHITE : GREY, text(i));
        }
        video_show();
    }
}
static const char *game_text(int i) { return i < 0 ? "disc" : drive_game[i].title; }
/* waits for a disc of the 3DO and returns the game chosen from it; -1: back (only if there is something to go back to) */
static int pick(int back) {
    for(;;) {
        int s = drive_state();
        if(s == DRIVE_READY) {
            int n = drive_games > 1 ? choose(T("Which game?", "Welches Spiel?"), game_text, drive_games, playing < 0 || playing >= drive_games ? 0 : playing) : 0;
            if(n >= 0 || (n == -1 && back)) return n;
            continue;
        }
        middle(180, GOLD, s == DRIVE_BUSY ? T("Reading the disc ...", "Disc wird gelesen ...") : T("Put in a disc", "Bitte Disc einlegen"));
        if(s == DRIVE_WRONG) middle(220, WHITE, T("This is no disc of the 3DO", "Das ist keine Disc des 3DO"));
        else if(s != DRIVE_BUSY) middle(220, GREY, T("a disc of the creator or a 3DO CD", "eine Disc des Creators oder eine 3DO-CD"));
        if(back && s != DRIVE_BUSY) { middle(280, GREY, T("B: back", "B: zur\xFC""ck")); if(held(0) & CONT_B) return -1; }
        video_show();
    }
}
static const char *about_text(int i) {
    static const char *const t[] = { "Dreamcast Port by Pascal Papara", "", "Made with parts of FreeDO and Opera:", "Alexander Troosh, Maxim Grishin,", "Allen Wright, John Sammons,",
        "Felix Lazarev, Antonio SJ Musumeci", "", "Starts games with opera-boot by", "Antonio SJ Musumeci (trapexit).", "It holds nothing of the 3DO Company.", "", "Not for sale, see LICENCE.TXT" };
    return i < 0 ? NULL : t[i];
}
static int restart;
/* another disc is in: it belongs to the game that runs, or it is another game */
static const char *swap_text(int i) { return i < 0 ? NULL : i ? T("Start this disc", "Diese Disc starten") : T("Go on with this disc", "Mit dieser Disc weiter"); }
static const char *menu_text(int i) {
    static char s[80];
    switch(i) {
        case 0: return T("Go on", "Weiter");
        case 1: return T("Change the disc", "Disc wechseln");
        case 2: return T("Start another game", "Anderes Spiel starten");
        case 3: return T("Save this state", "Spielstand sichern");
        case 4: return T("Load a state", "Spielstand laden");
        case 5: snprintf(s, sizeof s, "%s: %s", T("Buttons", "Tasten"), layout_name()); return s;
        case 6: snprintf(s, sizeof s, "%s: %s", T("Picture", "Bild"), video_smooth ? T("smooth", "weich") : T("sharp", "scharf")); return s;
        case 7: snprintf(s, sizeof s, "%s: %s", T("Television", "Fernsehnorm"), pal ? "PAL 50 Hz" : "NTSC 60 Hz"); return s;
        case 8: return T("Restart", "Neustart");
        case 9: return T("About", "\xDC""ber");
    }
    return NULL;
}
static int loading = -1;
static const char *slot_text(int i) {
    static char s[80]; if(i < 0) return NULL;
    if(!slot[i].raw) snprintf(s, sizeof s, "%d  %s", i + 1, T("empty", "leer"));
    else snprintf(s, sizeof s, "%d  %.28s %lu:%02lu", i + 1, slot[i].title, (unsigned long)(slot[i].fields / 3600), (unsigned long)(slot[i].fields / 60 % 60));
    return s;
}
static void keep_state(int i) {
    middle(432, WHITE, T("Saving ...", "Wird gesichert ...")); video_show(); video_show();
    if(slot_save(i)) { say(T("No memory left for another state", "Kein Speicher mehr frei")); return; }
    slot[i].game = playing; slot[i].fields = field; strcpy(slot[i].title, drive_game[playing].title); slot[i].pal = pal;
    printf("3DO state %d: %lu bytes of %lu\n", i + 1, (unsigned long)slot[i].size, (unsigned long)slot[i].raw); say(T("Saved until the console is switched off", "Gesichert bis zum Ausschalten"));
}
static int changing;                                     /* fields until the new disc is in */
static void put_in(int n) { drive_choose(-1); opera_xbus_device_eject(0); playing = n; changing = 60; }
static void menu(void) {
    int at = 0, n;
    sound_pause(); video_dim = 1; released(); nvram_watch(1);
    while((at = choose("3DO", menu_text, 10, at)) >= 0) {
        if(at == 0) break;
        if(at == 1 && (n = pick(1)) >= 0) { put_in(n); break; }
        if(at == 2 && (n = pick(1)) >= 0) { playing = n; restart = 1; break; }
        if(at == 3 && (n = choose(T("Save: kept until the console is off", "Sichern: bleibt bis zum Ausschalten"), slot_text, SLOTS, 0)) >= 0) { keep_state(n); break; }
        if(at == 4 && (n = choose(T("Load a state", "Spielstand laden"), slot_text, SLOTS, 0)) >= 0 && slot[n].raw) { loading = n; break; }
        if(at == 5) layout ^= 1;
        if(at == 6) video_smooth ^= 1;
        if(at == 7) { pal ^= 1; restart = 1; break; }
        if(at == 8) { restart = 1; break; }
        if(at == 9) choose(T("About", "\xDC""ber"), about_text, 12, 0);
    }
    released(); video_dim = 0;
}

/* ---- the machine */
static void *callback(int cmd, void *data) { if(cmd == EXT_DSP_TRIGGER) sound_sample(opera_dsp_loop()); return NULL; }
extern int arm_jit_blocks, arm_jit_drops, dsp_jit_blocks;
static int kanji;                                        /* KANJI.ROM is there: the font that the second ROM of Japanese consoles has */
static uint8_t rom[ROM1_SIZE], *state; static int state_size;                /* STATE.BIN on the disc of a test: goes on from there */
static void power_on(void) {
    static int again;
    gpu_forget();
    if(again) { opera_3do_destroy(); memset(DRAM, 0, PORT_RAM_BLOCK); }
    memcpy(ROM1, rom, ROM1_SIZE); opera_mem_rom1_byteswap32_if_le(); if(!kanji) opera_mem_rom2_clear();
    if(pal) opera_region_set_PAL1(); else opera_region_set_NTSC();
    prng16_seed(1); prng32_seed(1);
    drive_choose(playing); changing = 0;
    opera_3do_init(callback); machine_code_written(0, 0x300000);
    if(!again) nvram_load();
#ifdef STATS
    if(state) { int r = machine_state_load(state, state_size); printf("3DO state: %d\n", r); free(state); state = NULL; }
#endif
    again = 1;
    printf("3DO start: %s, %lu sectors, %u KB left\n", drive_game[playing].title, (unsigned long)drive_sectors(), (unsigned)(mallinfo().fordblks + 0x8D000000 - (uint32_t)sbrk(0) - 65536) >> 10);
}

/* the memory of the 3DO for scores stays as it is now: other games may have saved there since */
static void go_on_from(int i) {
    static uint8_t scores[NVRAM_SIZE]; int n = slot[i].game;
    if(n >= drive_games || strcmp(drive_game[n].title, slot[i].title)) { say(T("The disc of this state is not in the drive", "Die Disc dazu liegt nicht im Laufwerk")); return; }
    if(n != playing || changing || pal != slot[i].pal) { playing = n; pal = slot[i].pal; power_on(); }
    memcpy(scores, NVRAM, NVRAM_SIZE);
    int r = slot_load(i); memcpy(NVRAM, scores, NVRAM_SIZE); printf("3DO state %d loaded: %d\n", i + 1, r);
    if(r < -1) power_on();
    say(r ? T("This state could not be loaded", "Der Stand konnte nicht geladen werden") : T("Loaded", "Geladen"));
}

#ifdef PROFILE
/* where the program is, 4000 times a second, during the 90 fields before field PROFILE; see tests/profile.py */
#include <arch/timer.h>
static uint16_t *hits; static uint32_t hits_all, hits_heap;
static void sample(irq_t c, irq_context_t *x, void *a) {
    uint32_t pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; timer_clear(TMU1); hits_all++;
    if(pc < 0x100000) hits[pc >> 5]++; else hits_heap++;
}
static void profile(void) {
    if(field == PROFILE - 90) { hits = calloc(0x8000, 2); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
    if(field != PROFILE) return;
    timer_stop(TMU1); printf("PROF all %lu heap %lu\n", (unsigned long)hits_all, (unsigned long)hits_heap);
    for(int i = 0; i < 0x8000; i++) if(hits[i]) printf("PROF %08x %d\n", 0x8C010000 + i * 32, hits[i]);
    printf("PROF end\n");
}
#endif

static int load_kanji(void) {
    file_t f = fs_open("/cd/KANJI.ROM", O_RDONLY); uint8_t *b; if(f < 0) return 0;
    if(fs_total(f) == 1 << 20 && (b = memalign(32, 1 << 20))) { if(fs_read(f, b, 1 << 20) == 1 << 20) opera_mem_rom2_set(b, 1 << 20), kanji = 1; else free(b); }
    fs_close(f); return 0;
}

int main(void) {
#ifdef STATS
    scif_set_parameters(1562500, 1); scif_init();            /* what is measured must not wait for what it writes */
#endif
    dbgio_dev_select("scif");
    flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
    vid_set_mode(DM_640x480, PM_RGB565);
    file_t f = fs_open("/cd/BOOT.ROM", O_RDONLY); int got = f < 0 ? 0 : fs_read(f, rom, sizeof rom); if(f >= 0) fs_close(f);
#ifdef STATS
    if((f = fs_open("/cd/KEYS.TXT", O_RDONLY)) >= 0) { int k = fs_read(f, keys, sizeof keys - 1); keys[k > 0 ? k : 0] = 0; fs_close(f); if(*keys == 'P') { pal = 1; *keys = ' '; } }
    if((f = fs_open("/cd/STATE.BIN", O_RDONLY)) >= 0) { state_size = fs_total(f); state = memalign(32, state_size + 32); if(state) fs_read(f, state, state_size); fs_close(f); }
#endif
    if(got != sizeof rom || opera_mem_init(DRAM_VRAM_STOCK) || load_kanji() || video_init() || sound_init() || drive_init()) { printf("3DO cannot start: %d\n", got); return 1; }
    vblank_handler_add(blank, NULL);
    opera_cdrom_sector_there = drive_there; opera_cdrom_set_callbacks(drive_sectors, drive_seek, drive_read, NULL); opera_cdrom_set_speed(2);      /* as the drive of the 3DO: a program may rely on it */
#ifdef GAME
    while(drive_state() == DRIVE_BUSY) thd_sleep(10);
    playing = GAME;
#else
    playing = pick(0);
#endif
    released(); power_on();
    say(T("L+R+Start: menu, change of discs", "L+R+Start: Men\xFC, Discwechsel"));
    uint32_t begun = fields_due(), made = 0; int skipped = 0; uint64_t busy = 0, t0, second = timer_us_gettime64(); (void)busy; (void)second; int opened = 0;
    for(;;) {
        uint32_t b = held(0);
        field++;
        if((b >> 16) == 3 && b & CONT_START) { menu(); b = 0; if(restart) { restart = 0; power_on(); } if(loading >= 0) { go_on_from(loading); loading = -1; } begun = fields_due(); made = 0; }
        opera_pbus_reset(); press(b | scripted()); if((b = maple_enum_type(1, MAPLE_FUNC_CONTROLLER) != NULL)) press(held(1)); opera_pbus_pad();
        /* the lid: the 3DO notices too, and the next disc may be another one */
        int s = drive_state();
        if((s == DRIVE_OPEN || s == DRIVE_EMPTY) && !opened) { opened = 1; drive_choose(-1); opera_xbus_device_eject(0); say(T("The lid is open", "Der Deckel ist offen")); }
        if(opened && s == DRIVE_READY) {
            opened = 0; sound_pause(); video_dim = 1; playing = pick(0);
            if(choose(drive_game[playing].title, swap_text, 2, 0) == 1) power_on(); else changing = 60;
            released(); video_dim = 0; begun = fields_due(); made = 0;
        }
        if(opened && s == DRIVE_WRONG && !(field & 127)) say(T("This is no disc of the 3DO", "Das ist keine Disc des 3DO"));
        { const char *p = SWAP; unsigned at, n; int used; while(sscanf(p, " %u:%u%n", &at, &n, &used) == 2) { p += used; if(at == field) { printf("3DO swap to %u\n", n); put_in(n); } } }
        if(changing && !--changing) { drive_choose(playing); opera_xbus_device_load(0, NULL); say(drive_game[playing].title); }
        /* behind the screen: the machine goes on, up to three pictures in a row are left out */
        int behind = (int)(fields_due() - begun - made);
        if(behind > 12) { begun = fields_due(); made = 0; }
        picture_late = GPU_ALONE ? behind : 0;
        video_skip = behind > 0 && skipped < 3; skipped = video_skip ? skipped + 1 : 0;
        /* Too slow for some time: the ARM of the 3DO gets less to do, so that the game stays at its pace and only makes fewer pictures. Back again bit by bit. */
        if(GPU_ALONE) {
            static int mean; static uint64_t before; if(busy < before) before = 0;
            mean += ((int)(busy - before) * 16 - mean) / 32; before = busy;                          /* what a field takes, over some fields */
            const int room = (pal ? 20000 : 16667) * 16;
            if(behind > 1 && mean > room * 15 / 16) { if(machine_clock > CLOCK_LEAST) machine_clock -= 3; }
            else if(machine_clock < 256 && (mean < room * 7 / 8 || (behind <= 0 && !(field & 7)))) machine_clock++;
        }
        t0 = timer_us_gettime64();
        video_field(); gpu_field(); opera_3do_process_frame(); sound_field(); made++;
        busy += timer_us_gettime64() - t0;
        if(!video_skip) { show_note(); video_show(); }
        nvram_watch(0);
        if(nvram_result) { say(nvram_result > 0 ? T("Saved on the memory card", "Auf der Speicherkarte gesichert") : T("No memory card with room: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); nvram_result = 0; }
        while((int)(fields_due() - begun - made) < 0) { if(pal) thd_sleep(1); else thd_pass(); }
#ifdef PROFILE
        profile();
#endif
#ifdef STATS
        if(field % 60 == 0) {
            uint64_t n = timer_us_gettime64(); const uint32_t due = fields_due();
            printf("3DO %lu: %lu ms, busy %lu us a field, shown %lu, lookup %lu, left out %d, sound ahead %d late %d, marks %d %d/%d, disc %lu waits %lu, new blocks %d dropped %d dsp %d clock %d\n", (unsigned long)field, (unsigned long)((n - second) / 1000), (unsigned long)(busy / 60),
                (unsigned long)video_stats.shown, (unsigned long)video_stats.lookup, pictures_left_out, sound_stats.lead, sound_stats.late, marks_seen[0], marks_seen[1], marks_seen[2], (unsigned long)drive_stats.reads, (unsigned long)drive_stats.waits, arm_jit_blocks, arm_jit_drops, dsp_jit_blocks, machine_clock * 100 / 256);
            printf("GPU cels %lu other %lu verts %lu made %lu back %lu scenes %lu pixels %lu stores %lu, %lu KB free\n", (unsigned long)gpu_stats.cels, (unsigned long)gpu_stats.other, (unsigned long)gpu_stats.verts, (unsigned long)gpu_stats.made, (unsigned long)gpu_stats.back, (unsigned long)gpu_stats.scenes, (unsigned long)gpu_stats.pixels, (unsigned long)gpu_stats.stores, (unsigned long)pvr_mem_available() / 1024);
            printf("GPU why"); for(int i = 0; i < WHY_N; i++) if(gpu_why[i]) printf(" %s %lu", (const char *[]){ "buffer", "width", "locked", "way", "frame", "maria", "texture", "read", "mask", "stores", "colors", "copy" }[i], (unsigned long)gpu_why[i]); printf(" last %lx\n", (unsigned long)gpu_what); memset(gpu_why, 0, sizeof gpu_why);
            memset(&gpu_stats, 0, sizeof gpu_stats); marks_seen[0] = 0; busy = 0; pictures_left_out = 0; memset(&video_stats, 0, sizeof video_stats); drive_stats.waits = 0;
            begun += fields_due() - due; printf("3DO telling took %lu us\n", (unsigned long)(timer_us_gettime64() - n)); second = timer_us_gettime64();     /* writing this down takes long and is not the work of the machine */
        }
#endif
    }
}
