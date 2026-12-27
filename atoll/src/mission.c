/* Atoll Nord: the demo mode: files, controller, what is written on the screen, voices. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/sound/stream.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "card.h"
#include "demo.h"
#include "ears.h"
#include "mission.h"
#include "render.h"
static uint8_t *kept[5]; static DemoPad pad; static int choosing, loud, level_, saved;

/* ------------------------------------------------------------ voices */
#define MOST (192 << 10)
static file_t speech = FILEHND_INVALID; static uint32_t *where; static int nvoice; static uint8_t *words; static volatile int want, reading, ready; static volatile uint32_t length; static uint32_t spoken; static snd_stream_hnd_t stream = SND_STREAM_INVALID; static int talking; static kthread_t *reader; static volatile int leave_;
static void *reads(void *x) {                            /* the disc takes its time, the picture must not wait for it */
    (void)x; while (!leave_) { const int k = want; if (!k) { thd_sleep(15); continue; } want = 0; ready = 0; reading = 1; const uint32_t at = where[2 * k - 2], n = (where[2 * k - 1] > MOST ? MOST : where[2 * k - 1]) & ~31u; uint32_t got = 0; if (fs_seek(speech, (off_t)at, SEEK_SET) >= 0) while (got < n && !want && !leave_) { const uint32_t m = n - got > 16384 ? 16384 : n - got; const ssize_t r = fs_read(speech, words + got, m); if (r <= 0) break; got += (uint32_t)r; } length = got; reading = 0; if (!want && got) ready = 1; } return NULL;
}
static void *more(snd_stream_hnd_t h, int ask, int *got) {
    (void)h; static uint8_t none[SND_STREAM_BUFFER_MAX] __attribute__((aligned(32))); const uint32_t left = length > spoken ? length - spoken : 0; if (!left) { *got = ask; talking = talking > 1 ? talking - 1 : 0; memset(none, 0x80, (size_t)ask); return none; }        /* 0x80: up and down again, that is rest; 0 would go up and up */
    if (left < (uint32_t)ask) { memset(none, 0x80, (size_t)ask); memcpy(none, words + spoken, left); spoken += left; *got = ask; return none; } uint8_t *p = words + spoken; spoken += (uint32_t)ask; *got = ask; return p;
}
static void hush(void) { if (talking && stream != SND_STREAM_INVALID) snd_stream_stop(stream); talking = 0; ready = 0; want = 0; }
static void voices_begin(void) {
    speech = fs_open("/cd/DVOICE.BIN", O_RDONLY); if (speech == FILEHND_INVALID) return; uint32_t h[2]; if (fs_read(speech, h, 8) != 8 || memcmp(h, "DVX1", 4) || h[1] < 1 || h[1] > 5000) goto bad; where = malloc(h[1] * 8); words = memalign(32, MOST + 32); if (!where || !words || fs_read(speech, where, h[1] * 8) != (ssize_t)(h[1] * 8)) goto bad;
    nvoice = (int)h[1]; if (stream == SND_STREAM_INVALID) stream = snd_stream_alloc(more, SND_STREAM_BUFFER_MAX / 4); leave_ = want = ready = 0; if (stream != SND_STREAM_INVALID && (reader = thd_create(0, reads, NULL))) return;
bad: fs_close(speech); speech = FILEHND_INVALID; free(where); free(words); where = NULL; words = NULL; nvoice = 0;
}
static void voices_end(void) { hush(); if (reader) { leave_ = 1; thd_join(reader, NULL); reader = NULL; } if (speech != FILEHND_INVALID) fs_close(speech); speech = FILEHND_INVALID; free(where); free(words); where = NULL; words = NULL; nvoice = 0; }
static void voices_frame(void) {
    if (d.say < 0) hush(); else if (d.say > 0 && d.say <= nvoice) { hush(); want = d.say; } d.say = 0;
    if (ready && !reading) { ready = 0; spoken = 0; talking = 3; snd_stream_start_adpcm(stream, 16000, 0); snd_stream_volume(stream, 230); } if (talking) { snd_stream_poll(stream); if (!talking) snd_stream_stop(stream); }
}
void mission_quiet(void) { hush(); ears_quiet(1); }
int mission_film(void) { return d.film_eye; }

/* ------------------------------------------------------------- files */
int mission_there(void) { const file_t f = fs_open("/cd/DEMO.BIN", O_RDONLY); if (f == FILEHND_INVALID) return 0; fs_close(f); return 1; }
static void picture_loading(void) { static float k; k += .125f; pvr_wait_ready(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_TR_POLY); slab(0, 0, 640, 480, 0xff060c10, 0xff0c1c24); middle(214, 1, WHITE, say("Loading the mission", "Mission wird geladen")); bar(220, 262, 200, fmodf(k, 1.001f), 0xff60a8d0); pvr_list_finish(); pvr_scene_finish(); }
void mission_end(void) { card_wait(); ears_end(); if (loud) own_sounds(); loud = 0; guns = NULL; voices_end(); stage_end(); demo_free(); for (int i = 0; i < 5; i++) { free(kept[i]); kept[i] = NULL; } }
int mission_begin(int level, int german, int again) {
    static const char *const names[4] = { "DLAND.BIN", "DMODELS.BIN", "DFIGURE.BIN", "DEMO.BIN" }; mission_end(); const char *what = "DPICS.BIN"; uint32_t n; picture_loading(); uint8_t *b = load(what, &n); if (!b || stage_pictures(b, n)) goto bad; free(b);    picture_loading(); b = load(what = "DCOLOUR.BIN", &n); if (!b || stage_colours(b, n)) goto bad; free(b); b = NULL;
    for (int i = 0; i < 4; i++) { picture_loading(); kept[i] = load(what = names[i], &n); printf("AN read %s %d at %p\n", what, (int)n, kept[i]); if (!kept[i] || (i == 0 ? island_use(kept[i], n) : i == 1 ? demo_models(kept[i], n) : i == 2 ? demo_figures(kept[i], n) : demo_use(kept[i], n))) goto bad; }
    picture_loading(); kept[4] = load("DHANDS.BIN", &n); if (kept[4] && demo_hands(kept[4], n)) { printf("AN hands do not fit\n"); free(kept[4]); kept[4] = NULL; } what = "memory"; if (stage_begin()) goto bad; d.german = german; picture_loading(); loud = ears_begin(); voices_begin(); memset(&pad, 0, sizeof pad); level_ = level; if (!again || card_read()) demo_start(level); else level_ = card_there(); saved = d.checkpoint; printf("AN mission: %d things, %d people, %d voices\n", d.nthing, d.nman, nvoice); malloc_stats(); return 0;
bad: printf("AN mission: cannot use %s\n", what); free(b); mission_end(); return -1;
}

/* -------------------------------------------------------- controller */
void mission_frame(uint32_t held, uint32_t pressed, int left, int right, float x, float y, float dt) {
    static float down_t, left_t, right_t; static int fired; memset(&pad, 0, sizeof pad); Pad *p = &pad.p; const float zoom = d.glass ? 1.3f / demo_magnifies() : 1 - d.zoom * (1 - fminf(.7f, 1.3f / demo_magnifies()));
    p->movex = (float)(!!(held & CONT_B) - !!(held & CONT_X)); p->movez = (float)(!!(held & CONT_Y) - !!(held & CONT_A)); p->turn = x * 2.9f * dt * zoom; p->look = y * 1.8f * dt * zoom; p->fire = right; p->run = left && (held & CONT_Y); pad.aim = left && !(held & (CONT_Y | CONT_A | CONT_X | CONT_B)); pad.skip = !!(pressed & (CONT_A | CONT_START));
    p->jump = !!(pressed & CONT_DPAD_UP); if (pressed & CONT_DPAD_DOWN) { if (g.low || d.prone) { p->crouch = 0; if (d.prone) p->crouch = 1; else { g.low = 0; } } else p->crouch = 1; down_t = 0; } else if (held & CONT_DPAD_DOWN) { const float was = down_t; down_t += dt; if (was < .4f && down_t >= .4f && !d.prone) { if (!g.low) g.low = 1; p->crouch = 1; } }
    if (held & CONT_DPAD_LEFT) { const float was = left_t; left_t += dt; if (was < .4f && left_t >= .4f) (void)0; } else if (left_t > 0) { if (left_t < .4f) { if (d.use >= 0) pad.use = 1; else p->load = 1; } left_t = 0; }
    if (held & CONT_DPAD_LEFT && left_t > .2f && d.car < 0) {          /* what can be done with the weapon */
        choosing = 2; const uint32_t k = pressed; if (k & CONT_Y) p->next = 1; else if (k & CONT_A) pad.mode = 1; else if (k & CONT_X) pad.fit = 2; else if (k & CONT_B) pad.fit = 1; { static int was, was2; if (left && !was) pad.fit = 4; was = left; if (right && !was2) { pad.fit = 8; left_t = 9; } was2 = right; } p->fire = 0; fired = 1; if (k & (CONT_A | CONT_B | CONT_X | CONT_Y)) left_t = 9; p->movex = p->movez = 0; p->run = pad.aim = 0; if (g.state == G_PLAY) pressed &= ~(uint32_t)(CONT_A | CONT_B | CONT_X | CONT_Y);
    } else if (choosing == 2) choosing = 0;
    if (held & CONT_DPAD_RIGHT) {                        /* the suit, as in the original: hold and choose */
        right_t += dt; choosing = right_t > .2f; const int k = pressed & CONT_Y ? SUIT_SPEED : pressed & CONT_B ? SUIT_STRENGTH : pressed & CONT_X ? SUIT_CLOAK : pressed & CONT_A ? SUIT_ARMOUR : -1; if (k >= 0) { pad.suit = k + 1; right_t = 9; } { static int was; if (left && !was) { pad.night = 1; right_t = 9; } was = left; } if (choosing) { static int was; if (right && !was) { pad.glass = 1; right_t = 9; } was = right; p->fire = 0; } p->movex = p->movez = 0; p->run = pad.aim = 0; if (g.state == G_PLAY) pressed &= ~(uint32_t)(CONT_A | CONT_B | CONT_X | CONT_Y);
    } else { if (right_t > 0 && right_t < .25f) pad.nade = 1; right_t = 0; if (choosing == 1) choosing = 0; }
    if (d.glass && !choosing) { static int was, was2; if (right && !was) pad.zoom = 1; was = right; if (left && !was2) pad.glass = 1; was2 = left; p->fire = 0; pad.aim = p->run = 0; } else if (d.zoom > .5f && d.part[g.tool] & 32 && pressed & CONT_DPAD_UP) { pad.zoom = 1; p->jump = 0; }
    if (right && !fired && d.car < 0 && !d.glass) for (int i = 0; i < d.nman; i++) { const Man *m = &men[i]; const float dx = m->x - g.x, dz = m->z - g.z; if (!m->friend_ && m->state != A_DEAD && m->state != A_OFF && dx * dx + dz * dz < 1.9f * 1.9f && dx * sinf(g.yaw) - dz * cosf(g.yaw) > .4f) { pad.melee = 1; p->fire = 0; break; } } fired = right;
    if (g.state == G_LOST && g.over > 1.5f && pressed & (CONT_A | CONT_START)) demo_again();
    demo_frame(&pad, dt); voices_frame(); ears_frame(dt, talking > 0);
    if (d.checkpoint != saved && g.state == G_PLAY && !d.film_eye && d.talk < 0) { saved = d.checkpoint; card_write(level_); }
    if (loud) return;                                    /* no sounds of the game: our own */
    /* what is heard */
    static float foe; foe -= dt; if (g.events & E_SHOT) play(S_SHOT, 190, 128); if (g.events & E_FOE && foe <= 0) { foe = .07f; play(S_SHOT, 90, 128); } if (g.events & E_BANG) play(S_BOOM, 235, 128); if (g.events & E_BREAK) play(S_BOLT, 150, 128); if (g.events & E_HIT) play(S_HIT, 90, 128); if (g.events & E_STEP) play(S_STEP, 60, 128); if (g.events & E_HURT) play(S_HURT, 180, 128);
    if (g.events & (E_LOAD | E_PICK | E_KNIFE | E_EMPTY)) play(S_LOAD, 140, 128); if (g.events & E_ALERT) play(S_ALERT, 90, 128); if (g.events & E_SUIT) play(S_PULSE, 110, 128); if (g.events & E_DONE) play(S_DONE, 180, 128); if (g.events & E_CLINK) play(S_HIT, 60, 128); if (g.events & E_SPLASH) play(S_BOLT, 60, 128);
}

/* ----------------------------------------------------------- display */
static float lines(float y, float size, uint32_t c, const char *s, int up) {  /* broken where it is too long; -> its height. up: y is the lower edge */
    char b[4][100]; int n = 0; while (*s && n < 4) { int k = 0, cut = 0; char *o = b[n]; while (s[k] && k < 98) { o[k] = s[k]; o[k + 1] = 0; if (s[k] == ' ') { if (text_width(size, o) > 560) break; cut = k; } k++; } if (!s[k] && text_width(size, o) <= 560) cut = k; else if (!cut) cut = k; o[cut] = 0; s += cut; while (*s == ' ') s++; n++; }
    const float h = 24 * size; for (int i = 0; i < n; i++) middle(up ? y - h * (float)(n - i) : y + h * (float)i, size, c, b[i]); return h * (float)n;
}
void mission_goals(float y) { int t[8]; const int n = demo_goals(t, 8); if (n) middle(y, .8f, SAND, say("To do", "Aufträge")); for (int i = 0; i < n && y < 440; i++) y += 4 + lines(y + 26, .7f, WHITE, demo_text(demo_goal_text(t[i])), 0); }
static const char *used(void) {
    static char b[60]; if (d.use < 0) return NULL; const int k = d.things[d.use].kind; const char *w = d.car >= 0 ? say("get out", "aussteigen") : k == C_CAR || k == C_BOAT ? say("get in", "einsteigen") : k == C_DOOR ? say("door", "Tür") : k == C_PICKUP ? say("take", "nehmen") : say("use", "benutzen"); snprintf(b, sizeof b, "%s: %s", say("Pad left", "Kreuz links"), w); return b;
}
void mission_over(void) {
    char s[80]; if (d.fade > .01f) { const uint32_t c = (uint32_t)(clampf(d.fade, 0, 1) * 255) << 24 | (d.fade_white ? 0xffffff : 0); slab(0, 0, 640, 480, c, c); }
    if (d.film_eye) { slab(0, 0, 640, 48, 0xff000000, 0xff000000); slab(0, 432, 640, 480, 0xff000000, 0xff000000); }
    if (d.said_t > 0) lines(d.film_eye ? 474 : 392, .75f, WHITE, demo_text(d.said), 1);
    if (d.note_t > 0) { const char *t = demo_text(d.note); if (*t) lines(84, .85f, SAND, t, 0); }
    if (d.film_eye) { if (d.film_t < 5 && d.film_t > 1) text(500, 14, .6f, GREY, say("A: go on", "A: weiter")); return; }
    if (g.hurt > 0) { const uint32_t c = (uint32_t)(g.hurt * 110) << 24 | 0xc02010, n = c & 0xffffff; slab(0, 0, 640, 90, c, n); slab(0, 390, 640, 480, n, c); bow(g.hurtdir, 118, .42f, 20, (uint32_t)(clampf(g.hurt * 2, 0, 1) * 225) << 24 | 0xff4020); }
    if (d.cloaked) slab(0, 0, 640, 480, 0x28407090, 0x28407090);
    if (g.state == G_PLAY) {
        if (d.hud_off) return; const int through = d.glass || (d.zoom > .7f && d.part[g.tool] & 48); if (through) { const float sp = cosf(g.pitch), v[3] = { sinf(g.yaw) * sp, sinf(g.pitch), -cosf(g.yaw) * sp }, o[3] = { g.x, g.y + g.eye, g.z }; const float l = demo_ray(o, v, 900, NULL, NULL); snprintf(s, sizeof s, l < 899 ? "%.1fx   %d m" : "%.1fx   ---", (double)demo_magnifies(), (int)l); text(320 - text_width(.6f, s) * .5f, 386, .6f, 0xffa0ffc0, s); }
        const float w = (6 + d.spread * 9 + g.kick * 5) * (1 - d.zoom * .6f); if (d.car < 0 && !d.swim && !through && !(d.part[g.tool] & 64)) { slab(320 - w - 7, 239, 320 - w, 241, 0xd0ffffff, 0xd0ffffff); slab(320 + w, 239, 320 + w + 7, 241, 0xd0ffffff, 0xd0ffffff); slab(319, 240 + w, 321, 240 + w + 7, 0xd0ffffff, 0xd0ffffff); slab(319, 239, 321, 241, 0xd0ffffff, 0xd0ffffff); }
        int t[8]; const int n = demo_goals(t, 8), aim = d.goal >= 0 ? d.goal : n ? t[n - 1] : -1; slab(200, 30, 440, 34, 0x80ffffff, 0x80ffffff); static const char *const wind[2][4] = { { "N", "E", "S", "W" }, { "N", "O", "S", "W" } };
        for (int i = 0; i < 4; i++) { float a = (float)i * PI / 2 - g.yaw; while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; if (fabsf(a) < 1.2f) text(320 + a * 100 - 5, 12, .55f, GREY, wind[d.german != 0][i]); }
        if (aim >= 0) { const float *m = d.things[aim].m, dx = m[3] - g.x, dz = m[11] - g.z, l = sqrtf(dx * dx + dz * dz); float a = atan2f(dx, -dz) - g.yaw; while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; const float c = 320 + clampf(a, -1.2f, 1.2f) * 100; slab(c - 4, 26, c + 4, 38, 0xff40ff90, 0xff20c060); snprintf(s, sizeof s, "%d m", (int)l); text(c - text_width(.6f, s) * .5f, 40, .6f, 0xffa0ffc0, s); }
        static const char *const suits[2][4] = { { "ARMOR", "STRENGTH", "SPEED", "CLOAK" }, { "PANZERUNG", "STÄRKE", "TEMPO", "TARNUNG" } }; static const uint32_t sc[4] = { 0xff70b8ff, 0xffff7050, 0xffffd050, 0xffc0d8e0 };
        stage_radar(82, 400, 44); text(140, 408, .65f, sc[d.suit], suits[d.german != 0][d.suit]); bar(140, 430, 130, g.hp * .01f, g.hp < 30 ? 0xffff4030 : 0xff60d070); bar(140, 446, 130, d.energy * .01f, sc[d.suit]);
        if (d.car < 0) { const int k = d.mode[g.tool] == 2 ? (d.launch_t <= 0 && d.shells > 0) * 9 : g.clip[g.tool]; snprintf(s, sizeof s, "%d", d.mode[g.tool] == 2 ? k / 9 : k); const char *const c = g.load > 0 || (d.mode[g.tool] == 2 && d.launch_t > 0) ? "..." : s; text(548 - text_width(1.4f, c), 410, 1.4f, k * 5 <= (int)tools[g.tool].clip ? 0xffff7050 : WHITE, c); snprintf(s, sizeof s, "%d", d.mode[g.tool] == 2 ? d.shells : d.spare[g.tool]); text(556, 422, .8f, GREY, s); snprintf(s, sizeof s, "%s   %s %d", tools[g.tool].name, say("Grenades", "Granaten"), d.nades); text(600 - text_width(.6f, s), 446, .6f, SAND, s); }
        { static const char *const modes[2][4][2] = { { { "rapid", "single" }, { "rapid", "single" }, { "spread", "narrow" }, { "single", "burst" } }, { { "Dauerfeuer", "Einzel" }, { "Dauerfeuer", "Einzel" }, { "Streuung", "eng" }, { "Einzel", "Salve" } } }; if (d.car < 0) { const char *const m = d.mode[g.tool] == 2 ? say("grenade launcher", "Granatwerfer") : modes[d.german != 0][g.tool][d.mode[g.tool] & 1]; text(600 - text_width(.55f, m), 392, .55f, GREY, m); }
          const int c = card_state(); if (c) text(40, 330, .55f, c < 0 ? 0xffff9070 : GREY, c == 1 ? say("saving ...", "speichert ...") : c == 2 ? say("saved", "gespeichert") : say("not saved: no room on the card", "nicht gespeichert: Karte voll")); }
        if (choosing == 2) {
            const int f = demo_fits(g.tool), on = d.part[g.tool]; slab(150, 130, 490, 350, 0xa0081418, 0xa0081418); static const float at[6][2] = { { 320, 318 }, { 408, 238 }, { 232, 238 }, { 320, 158 }, { 232, 188 }, { 408, 188 } };
            const char *const w[6] = { say("A  fire mode", "A  Feuermodus"), say("B  silencer", "B  Dämpfer"), on & 32 ? say("X  sniper scope", "X  Fernvisier") : on & 16 ? say("X  scope", "X  Zielfernrohr") : on & 2 ? say("X  reflex sight", "X  Reflexvisier") : say("X  iron sight", "X  Kimme/Korn"), say("Y  next weapon", "Y  nächste Waffe"), on & 64 ? say("L  laser", "L  Laser") : on & 4 ? say("L  light", "L  Lampe") : say("L  light/laser", "L  Lampe/Laser"), say("R  launcher", "R  Granatwerfer") }; static const int bit[6] = { 0, 1, 50, 0, 68, 8 };
            for (int i = 0; i < 6; i++) text(at[i][0] - text_width(.65f, w[i]) * .5f, at[i][1], .65f, bit[i] && !(f & bit[i]) ? 0xff506068 : bit[i] && on & bit[i] ? 0xff80ffb0 : 0xffc0d8e0, w[i]);
        } else if (choosing) {
            slab(170, 130, 470, 350, 0xa0081418, 0xa0081418);
            text(320 - text_width(.6f, say("R  binoculars", "R  Fernglas")) * .5f, 262, .6f, d.glass ? 0xff80ff90 : 0xffa0c0a8, say("R  binoculars", "R  Fernglas")); text(320 - text_width(.6f, say("L  night vision", "L  Nachtsicht")) * .5f, 214, .6f, d.night ? 0xff80ff90 : 0xffa0c0a8, say("L  night vision", "L  Nachtsicht"));
            static const float at[4][2] = { { 320, 318 }, { 400, 238 }, { 240, 238 }, { 320, 158 } }; static const int what[4] = { SUIT_ARMOUR, SUIT_STRENGTH, SUIT_CLOAK, SUIT_SPEED }; static const char *const key[4] = { "A", "B", "X", "Y" }; 
            for (int i = 0; i < 4; i++) { snprintf(s, sizeof s, "%s  %s", key[i], suits[d.german != 0][what[i]]); text(at[i][0] - text_width(.65f, s) * .5f, at[i][1], .65f, d.suit == what[i] ? WHITE : sc[what[i]], s); }
        }
        const char *u = used(); if (u) middle(286, .7f, 0xffc0f0ff, u); if (d.prone || g.low) text(140, 392, .6f, GREY, d.prone ? say("prone", "liegend") : say("crouched", "geduckt")); if (d.progress_t > 0) bar(220, 320, 200, d.progress > 1 ? d.progress * .01f : d.progress, 0xff40c0ff);
    } else {
        const int won = g.state == G_WON; const float k = clampf(g.over * .7f, 0, 1); slab(0, 0, 640, 480, (uint32_t)(k * 150) << 24 | (won ? 0x0c2030 : 0x300808), (uint32_t)(k * 210) << 24 | (won ? 0x0c2030 : 0x300808));
        if (g.over > 1) { middle(180, 1.6f, WHITE, won ? say("Mission complete", "Mission erfüllt") : say("You are dead", "Du bist gefallen")); if (won) { snprintf(s, sizeof s, "%d:%02d   %s %d", (int)(g.t - g.over) / 60, (int)(g.t - g.over) % 60, say("Enemies", "Gegner"), d.killed); middle(236, .9f, SAND, s); } middle(300, .85f, GREY, won ? say("A: menu", "A: Menü") : say("A: from the last place saved     B: menu", "A: vom letzten Speicherpunkt     B: Menü")); }
    }
}
#ifdef TOUR
void mission_tour(uint32_t *held, uint32_t *pressed, int *left, int *right, float *x, float *y) {      /* TOUR 20: the films; 21 .. : the places, one after another */
    static int f, n, last; static float last_t; f++; static const float at[10][2] = { { 1124, 2056 }, { 1200, 1950 }, { 1465, 1751 }, { 1356, 1584 }, { 1326, 1259 }, { 1479, 1109 }, { 1193, 643 }, { 808, 617 }, { 1143, 461 }, { 966, 319 } }; *held = *pressed = 0; *left = *right = 0; *x = *y = 0;
    if (d.film != last) { last = d.film; printf("AN film %d at %.1f\n", d.film, (double)g.t); } if (TOUR == 20 || TOUR == 51) return; static int films, at_; if ((TOUR > 30 && TOUR < 40) || TOUR > 51) { if (d.film != at_) { at_ = d.film; films++; } if (films > (TOUR > 51 ? TOUR - 50 : TOUR - 30)) return; if (f % 20 == 0) *pressed = CONT_A; return; } if (d.film_eye) { if (f % 20 == 0) *pressed = CONT_A; n = 0; return; }
    if (TOUR == 40 || TOUR == 41) d.blur = d.radial = d.rain = d.wet = d.daze = 0;
    if (TOUR == 50) {                                    /* for a video: looking around, fights, a ride, the night */
        enum { LOOK, FIGHT, RIDE, SHOW }; static const struct { float x, z, yaw, turn, clock, len; int how, gun, part, night; } shots[] = {
            { 1117, 2062, .45f, .06f, 9, 5, LOOK, 0, 0, 0 }, { 1233, 757, 2.75f, .02f, 9.5f, 5, LOOK, 0, 0, 0 }, { 1193, 679, -1.05f, .01f, 9.5f, 5, LOOK, 0, 0, 2 }, { 1210, 1930, 0, 0, 9.5f, 5.5f, SHOW, 0, 7, 0 }, { 1193, 679, -1.05f, 0, 9.5f, 8, FIGHT, 0, 2, 0 }, { 1376, 640, -.52f, 0, 9.5f, 7, FIGHT, 0, 8, 3 }, { 1376, 640, -.52f, 0, 9.5f, 7, FIGHT, 0, 16, 0 },
            { 1125, 722, 0, 0, 10, 5, RIDE, 4457, 0, 0 }, { 1096, 1173, 0, 0, 7, 6, RIDE, 4427, 0, 0 }, { 1193, 679, -1.05f, .02f, 1, 5, LOOK, 0, 66, 0 }, { 823, 623, -.26f, 0, 1, 8, FIGHT, 0, 3, 1 }, { 1479, 1109, -.65f, .05f, 6, 6, LOOK, 0, 0, 0 } };
        static int k = -1; static float t; static int in; if (k < 0 || t > shots[k].len) { k = (k + 1) % (int)(sizeof shots / sizeof *shots); t = 0; in = 0; d.car = -1; g.x = shots[k].x; g.z = shots[k].z; g.y = demo_floor(g.x, 900, g.z, 1, NULL); g.yaw = shots[k].yaw; g.pitch = 0; g.vx = g.vy = g.vz = 0; g.tool = shots[k].how == RIDE ? 0 : shots[k].gun; d.part[g.tool] = shots[k].part; d.night = shots[k].night == 1; d.glass = shots[k].night == 2; d.stage = 0; d.mode[0] = shots[k].night == 3 ? 2 : 0; d.shells = 9; d.hud_off = 0; d.blur = d.radial = d.wet = d.daze = 0; d.follows = 1; for (int i = 0; i < 4; i++) { d.have[i] = 1; d.spare[i] = 120; g.clip[i] = i == 1 ? 30 : i == 2 ? 8 : 40; } g.load = 0; printf("AN shot %d %.2f\n", k, (double)g.t); }
        t += fminf(.1f, g.t - last_t); last_t = g.t; in++; d.clock = shots[k].clock; g.hp = 100; g.state = G_PLAY; d.fade = d.note_t = 0; for (int i = 0; i < d.nthing; i++) if (d.things[i].kind == C_AREA || d.things[i].kind == C_NEAR) d.things[i].on = 0;
        const int how = shots[k].how; if (in == 1) for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m->friend_ || m->state == A_DEAD) continue; m->state = how == FIGHT && hypotf(m->x - g.x, m->z - g.z) < 45 ? A_IDLE : A_OFF; m->ignore = 0; m->mounted = 0; }
        if (how == LOOK) { g.yaw += shots[k].turn / 60 * 1.1f; *held = CONT_Y; return; } if (how == SHOW) { g.yaw = 2; g.x = shots[k].x; g.z = shots[k].z; if (in < 40) return; if (in == 60) g.clip[0] = 1; if (in > 60 && in < 66) *held = CONT_DPAD_LEFT; *left = t > 3.6f; *right = t > 4.2f && t < 5.2f; return; }
        if (how == RIDE) { if (in == 1) { const Thing *q = &d.things[shots[k].gun]; d.values[q->first] = 600; d.shown[shots[k].gun] |= 1; d.car = shots[k].gun; g.yaw = atan2f(-q->m[2], q->m[10]); } *held = CONT_Y; return; }
        int best = -1; float near = 60; for (int i = 0; i < d.nman; i++) if (!men[i].friend_ && men[i].state != A_DEAD && men[i].state != A_OFF) { const float l = hypotf(men[i].x - g.x, men[i].z - g.z) + (men[i].sees ? 0 : 25); if (l < near) { near = l; best = i; } } if (best < 0) { *held = CONT_Y; return; }
        float a = atan2f(men[best].x - g.x, -(men[best].z - g.z)) - g.yaw; while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; if (in == 1) { g.yaw += a; a = 0; } *x = clampf(a * 5, -1, 1); g.hurt = fminf(g.hurt, .2f); *y = clampf((atan2f(men[best].y + 1.0f - g.y - g.eye, hypotf(men[best].x - g.x, men[best].z - g.z)) - g.pitch) * 4, -1, 1); *left = (int)(t / 2.5f) & 1; *right = fabsf(a) < .12f && in > 25 && in / 16 % 3; if (!(*left)) *held = near > 14 && in < 200 ? CONT_Y : in / 40 & 1 ? CONT_B : CONT_X; else if (near > 18) *held = CONT_Y; if (in == 150) *pressed = CONT_DPAD_RIGHT; return;
    }
    if (TOUR == 43) { static int said; if (g.t > 12 && !said) { said = 1; printf("AN before: clock %.2f at %.1f %.1f checkpoint %d talk %d film %d state %d card %d\n", d.clock, g.x, g.z, d.checkpoint, d.talk, d.film_eye != 0, g.state, card_state()); d.checkpoint++; } return; }
    if (TOUR == 42) {                                    /* what is held, and what can be done with it */
        static float t0; if (!t0) t0 = g.t; const float t = g.t - t0; const int k = (int)(t / 3.4f), gun = k / 5 & 3, in = k % 5; static int was = -1; for (int i = 0; i < 4; i++) { d.have[i] = 1; d.spare[i] = 90; } g.x = 1210; g.z = 1930; g.y = demo_floor(g.x, 900, g.z, 1, NULL); g.vx = g.vz = 0; g.yaw = 2; g.pitch = 0; g.hp = 100; g.state = G_PLAY; d.fade = d.note_t = 0; for (int i = 0; i < d.nman; i++) men[i].sense = 0; for (int i = 0; i < d.nthing; i++) if (d.things[i].kind == C_AREA || d.things[i].kind == C_NEAR) d.things[i].on = 0;
        d.clock = in == 3 || in == 4 ? 1 : 9; if (k != was) { was = k; printf("AN show %d %d\n", gun, in); g.tool = gun; d.part[gun] = in == 1 ? 7 : in == 2 ? 2 : in == 3 ? 4 : 0; d.night = in == 4; if (in == 1) { g.clip[gun] = 1; *held = CONT_DPAD_LEFT; } } *left = in == 2; *right = in == 0 && t > 4 && (int)(t * 8) % 3 == 0; if (in == 1) { g.clip[gun] = 1; if ((int)(t * 30) % 100 == 20) g.load = 0; pad.p.load = 1; if (g.load <= 0) { *held = (int)(t * 60) % 8 < 3 ? CONT_DPAD_LEFT : 0; } } return;
    }
    if (TOUR == 44) {                                    /* what one looks through, the launcher, what happens to the picture */
        static float t0; if (!t0) t0 = g.t; const float t = g.t - t0; const int k = (int)(t / 4) % 14; static int was = -1; for (int i = 0; i < 4; i++) { d.have[i] = 1; d.spare[i] = 90; } g.x = k < 3 ? 1233 : 1193; g.z = k < 3 ? 757 : 679; g.y = demo_floor(g.x, 900, g.z, 1, NULL); g.vx = g.vz = 0; g.yaw = k < 3 ? -.6f : -1.05f; d.hud_off = 0; g.pitch = 0; g.hp = 100; g.state = G_PLAY; d.fade = d.note_t = 0; for (int i = 0; i < d.nman; i++) men[i].sense = 0; for (int i = 0; i < d.nthing; i++) if (d.things[i].kind == C_AREA || d.things[i].kind == C_NEAR) d.things[i].on = 0;
        d.clock = k == 3 ? 1 : 9.5f; if (k != was) { was = k; printf("AN show %d\n", k); g.tool = 0; static const int fit[14] = { 16, 32, 0, 66, 8, 8, 10, 0, 0, 0, 8, 0, 24, 96 }; d.part[0] = fit[k]; d.mode[0] = k == 5 ? 2 : 0; d.shells = 9; d.hud_off = 0; d.launch_t = 0; d.stage = k == 1; d.glass = k == 2; d.wet = 0; d.blur = k == 6; d.radial = k == 7; d.alien = k == 8; d.breath = d.frost = k == 9; d.rain = k == 10; d.dof = k == 11; d.dof_at = 12; d.grain = k == 11; d.jam_t = 0; d.jam = 0; }
        *left = k == 0 || k == 1 || k == 13; *right = k == 5 && (int)(t * 4) % 4 == 0; if (k == 4) *held = CONT_DPAD_LEFT; if (k == 12) *held = CONT_DPAD_RIGHT; return;
    }
    if (TOUR == 45) {                                    /* soldiers near and far, an explosion at four moments, animals, a long view */
        static const float see[12][4] = { { 1193, 679, -1.05f, 0 }, { 1193, 679, -1.05f, 0 }, { 1193, 679, -1.05f, 0 }, { 1193, 679, -1.05f, 0 }, { 1193, 679, -1.05f, 0 }, { 1193, 679, -1.05f, 0 }, { 1380, 768, 0, -.55f }, { 1396, 1872, .7f, -.5f }, { 1384, 860, 0, .35f }, { 1208, 1938, 0, -.35f }, { 1384, 802, 3.5f, .02f }, { 1090, 723, 2.4f, .02f } };
        static float t0, b0; if (!t0) t0 = g.t; const int all = (int)((g.t - t0) / 4) % 14, k = all % 12; static int was = -1; static Bit keep[NBIT]; static int kept; const float *q = see[k]; g.x = q[0]; g.z = q[1]; g.y = demo_floor(g.x, 900, g.z, 1, NULL); if (g.y < -1) g.y = .6f; g.vx = g.vy = g.vz = 0; g.yaw = q[2]; g.pitch = q[3]; g.hp = 100; g.state = G_PLAY; d.fade = d.note_t = 0; d.hud_off = 1; d.clock = 9.5f; d.blur = d.radial = d.alien = d.rain = d.wet = d.breath = d.frost = d.dark = d.jam = 0; for (int i = 0; i < d.nthing; i++) if (d.things[i].kind == C_AREA || d.things[i].kind == C_NEAR) d.things[i].on = 0;
        const float fx = sinf(g.yaw), fz = -cosf(g.yaw); int n = 0; for (int i = 0; i < d.nman; i++) { men[i].sense = 0; if (k < 2 && !men[i].friend_ && men[i].state != A_DEAD && n < 6) { if (men[i].state == A_OFF) men[i].state = A_IDLE; d.shown[men[i].thing] |= 1; const float a = k ? 13 + (float)n * 6 : 3.4f + (float)n * 1.3f, b = k ? (float)n * 1.1f - 3 : ((float)n - 2.5f) * .95f; men[i].x = g.x + fx * a - fz * b; men[i].z = g.z + fz * a + fx * b; men[i].y = demo_floor(men[i].x, g.y + 2, men[i].z, 1, NULL); men[i].yaw = g.yaw + PI + ((float)(n % 3) - 1) * .5f; n++; } }
        if (all != was) { was = all; kept = 0; b0 = g.t; printf("AN show %d\n", all); memset(bits, 0, sizeof bits); if (k > 1 && k < 6) { const float x = g.x + fx * 15, z = g.z + fz * 15; demo_boom(x, demo_floor(x, g.y + 3, z, 1, NULL) + .3f, z, 6.5f, 0, 0); } }
        d.shake = d.daze = 0; if (k > 1 && k < 6) { static const float when[4] = { .10f, .35f, .85f, 1.9f }; if (g.t - b0 >= when[k - 2]) { if (!kept) { kept = 1; memcpy(keep, bits, sizeof keep); } memcpy(bits, keep, sizeof keep); } } return;
    }
    if (TOUR >= 40) {                                    /* the same views every time, to compare */
        static const float see[12][4] = { { 1083, 2129, .7f, 0 }, { 1117, 2062, .6f, 0 }, { 1210, 1930, 2.0f, .02f }, { 1356, 1584, .3f, 0 }, { 1479, 1109, -.5f, .03f }, { 1440, 1125, .9f, .03f }, { 1330, 1200, 3.3f, .02f }, { 1225, 690, -.7f, 0 }, { 830, 640, -.9f, .02f }, { 1143, 461, -1.0f, -.06f }, { 1250, 700, 2.6f, 0 }, { 966, 319, 2.2f, 0 } };
        static float t0; static int view = -1; const int v = (int)((g.t - t0) / 3.5f); if (view < 0) { t0 = g.t; view = 100; } else if (v != view) { view = v; printf("AN view %d\n", (v + (TOUR - 40) * 6) % 12); }
        const float *q = see[((view > 99 ? 0 : view) + (TOUR - 40) * 6) % 12]; g.x = q[0]; g.z = q[1]; g.y = fmaxf(demo_floor(g.x, 900, g.z, 1, NULL), -1.35f); g.vx = g.vy = g.vz = 0; g.yaw = q[2]; g.pitch = q[3]; g.hp = 100; g.state = G_PLAY; d.fade = d.note_t = 0; d.hud_off = 0; d.blur = d.radial = d.alien = d.rain = d.wet = d.breath = d.frost = d.dark = d.jam = 0; d.clock = TOUR == 40 ? 6 : 9.5f; for (int i = 0; i < d.nman; i++) men[i].sense = 0; for (int i = 0; i < d.nthing; i++) if (d.things[i].kind == C_AREA || d.things[i].kind == C_NEAR) d.things[i].on = 0; return;
    }
    const int leg = 240, k = (n / leg + TOUR - 21) % 10, in = n % leg; n++; if (in == 0) { g.x = at[k][0]; g.z = at[k][1]; g.y = demo_floor(g.x, 900, g.z, 1, NULL); g.vx = g.vy = g.vz = 0; g.hp = 100; g.state = G_PLAY; g.pitch = 0; d.suit = SUIT_ARMOUR; int t[8]; const int m = demo_goals(t, 8); if (m) g.yaw = atan2f(d.things[t[m - 1]].m[3] - g.x, -(d.things[t[m - 1]].m[11] - g.z)); printf("AN place %d\n", k); }
    g.hp = fmaxf(g.hp, 60); int best = -1; float near = 70; for (int i = 0; i < d.nman; i++) if (!men[i].friend_ && men[i].state != A_DEAD && men[i].state != A_OFF) { const float l = hypotf(men[i].x - g.x, men[i].z - g.z); if (l < near) { near = l; best = i; } }
    if (best >= 0) { float a = atan2f(men[best].x - g.x, -(men[best].z - g.z)) - g.yaw; while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; *x = clampf(a * 3, -1, 1); *y = clampf((atan2f(men[best].y + 1.2f - g.y - g.eye, near) - g.pitch) * 4, -1, 1); *right = fabsf(a) < .1f && in > 100 && in / 8 & 1; } else if (in > 60) { *held = CONT_Y; *left = in > 150; *x = in > 110 && in < 150 ? .4f : 0; }
}
#endif
