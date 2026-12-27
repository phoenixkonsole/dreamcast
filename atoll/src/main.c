/* Atoll Nord: menus, display, sound, controller. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/flashrom.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/sound.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "flow.h"
#include "card.h"
#include "mission.h"
#include "render.h"
#include "script.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
static int german, level = 1, island, nisland, menu = 1, pick, paused; static char names[9][24]; static uint8_t *file; static float menu_t, note_t; static char note[160]; static int nmodels;
const char *say(const char *e, const char *d) { return german ? d : e; }
static void fail(const char *why) { printf("AN failed: %s\n", why); vid_set_mode(DM_640x480, PM_RGB565); bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why); for (;;) thd_sleep(1000); }

static void tell(const char *s, float time) { snprintf(note, sizeof note, "%s", s); note_t = clampf(time, .5f, 15); }

/* -------------------------------------------------- logic and scripts */
static void flow_message(const char *s, float time) { char b[160]; const char *d = strchr(s, '|'); snprintf(b, sizeof b, "%s", s); if (d) { if (german) snprintf(b, sizeof b, "%s", d + 1); else if (d - s < (int)sizeof b) b[d - s] = 0; } tell(b, time); }      /* English|German */
static void flow_token_set(const char *name, const char *value) { script_event("token", name, value); }
static void add_pulses(int n) { g.pulses = g.pulses + n < 0 ? 0 : g.pulses + n > 9 ? 9 : g.pulses + n; }
static void script_message(const char *en, const char *de, float time) { tell(german ? de : en, time); }
static void script_log(const char *s) { static int n; if (n++ < 200) printf("AN script: %s\n", s); }
static void *scripts; static uint32_t scripts_size;
static void logic_start(void) { static const ScriptOut out = { script_message, wake_machines, script_log }; if (scripts && script_start(scripts, scripts_size, &out)) printf("AN no scripts\n"); flow_start(); }
static void logic_frame(float dt) {
    static int kills, freed, tool; if (g.t <= dt * 1.5f) kills = freed = tool = 0;
    for (; kills < g.kills; kills++) { flow_kill(); script_event("kill", NULL, NULL); }
    if (freed != g.freed) { freed = g.freed; char a[8], b[8]; snprintf(a, sizeof a, "%d", freed); snprintf(b, sizeof b, "%d", (int)land.h.nmast); flow_mast(0, freed, (int)land.h.nmast); script_event("mast", a, b); }
    if (tool != g.tool) { tool = g.tool; tell(tools[tool].name, 1.5f); script_event("tool", tools[tool].name, NULL); }
    flow_frame(dt); script_frame(dt);
}

/* ------------------------------------------------------------- files */
uint8_t *load(const char *name, uint32_t *size) {
    char path[48]; snprintf(path, sizeof path, "/cd/%s", name); const file_t f = fs_open(path, O_RDONLY); if (f == FILEHND_INVALID) return NULL;
    const size_t n = fs_total(f); uint8_t *b = n > 0 && n < 8 << 20 ? memalign(32, (n + 31) & ~31u) : NULL; size_t got = 0; if (b) while (got < (n & ~31u)) { const ssize_t k = fs_read(f, b + got, (n & ~31u) - got > 65536 ? 65536 : (n & ~31u) - got); if (k <= 0) break; got += (size_t)k; }
    fs_close(f); if (b && got < n && got == (n & ~31u)) {        /* KallistiOS waits for ever if the last bytes are the end of a stream and of a sector: they come on their own */
        const file_t e = fs_open(path, O_RDONLY); if (e != FILEHND_INVALID) { if (fs_seek(e, (off_t)got, SEEK_SET) >= 0) { const ssize_t k = fs_read(e, b + got, n - got); if (k > 0) got += (size_t)k; } fs_close(e); } }
    if (got != n) { free(b); return NULL; } if (size) *size = (uint32_t)n; return b;
}
static void find_islands(void) {
    for (nisland = 0; nisland < 9; nisland++) { char p[32]; snprintf(p, sizeof p, "/cd/ISLAND%d.BIN", nisland); const file_t f = fs_open(p, O_RDONLY); if (f == FILEHND_INVALID) break; IslandHead h; const int ok = fs_read(f, &h, sizeof h) == sizeof h && !memcmp(h.magic, "ATL1", 4); fs_close(f); if (!ok) break; memcpy(names[nisland], h.name, 23); }
}
static int have = -1, has_mission, mission, failed;         /* have: the island in memory */
static void use_island(int i) {
    if (i != have) { have = -1; free(file); char p[32]; snprintf(p, sizeof p, "ISLAND%d.BIN", i); uint32_t n; file = load(p, &n); if (!file || island_use(file, n)) fail("Cannot read the island"); if (render_land()) fail("Not enough memory for the island"); have = i; printf("AN island %d %s: %d cells of %.0f m\n", i, land.h.name, (int)land.h.n, (double)land.h.cell); malloc_stats(); }
    props_place(render_radii(), nmodels); game_start(level); logic_start(); tell(say("Free the five masts", "Befreie die fünf Masten"), 5);
}

/* ------------------------------------------------------------- sound */
static sfxhnd_t sounds[NSOUND];
static int sea = -1; void own_sounds(void) { sea = -1; static const char *const n[NSOUND] = { "SHOT", "BOLT", "HIT", "BOOM", "STEP", "HURT", "LOAD", "ALERT", "PULSE", "DONE", "SEA" }; for (int i = 0; i < NSOUND; i++) { char p[24]; snprintf(p, sizeof p, "/cd/%s.WAV", n[i]); sounds[i] = snd_sfx_load(p); if (sounds[i] == SFXHND_INVALID) printf("AN no sound %s\n", p); } }
void play(int s, int vol, int pan) { if (sounds[s] != SFXHND_INVALID) snd_sfx_play(sounds[s], vol, pan); }
static void sound_frame(void) {
    if (sea < 0 && sounds[S_SEA] != SFXHND_INVALID) { sfx_play_data_t d = { .chn = -1, .idx = sounds[S_SEA], .vol = 90, .pan = 128, .loop = 1, .freq = 11025 }; sea = snd_sfx_play_ex(&d); if (sea < 0) sea = 1000; }
    static const uint8_t loud[10] = { 150, 110, 120, 210, 60, 190, 150, 130, 200, 200 }; for (int i = 0; i < 10; i++) if (g.events >> i & 1) play(i, loud[i], 128);
    if (g.events & E_TOOL) play(S_LOAD, 90, 128);
}

/* -------------------------------------------------------- controller */
static uint32_t held, pressed; static Pad pad; static int sx, sy, there, left, right;
static float stick(int v) { const float a = clampf((float)(abs(v) - 14) / 110.f, 0, 1); return (v < 0 ? -1 : 1) * a * (.35f + .65f * a); }
static void read_pad(float dt) {
    maple_device_t *m = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *s = m ? (cont_state_t *)maple_dev_status(m) : NULL; there = s != NULL; const uint32_t was = held; held = s ? s->buttons : 0; pressed = held & ~was; memset(&pad, 0, sizeof pad); sx = s ? s->joyx : 0; sy = s ? s->joyy : 0; if (!s) return;
    static int l, r; l = left = s->ltrig > (l ? 40 : 70); r = right = s->rtrig > (r ? 40 : 70);
    pad.movex = (float)(!!(held & CONT_B) - !!(held & CONT_X)); pad.movez = (float)(!!(held & CONT_Y) - !!(held & CONT_A)); pad.turn = stick(sx) * 2.9f * dt; pad.look = stick(sy) * 1.8f * dt; pad.fire = r; pad.run = l;
    pad.jump = !!(pressed & CONT_DPAD_UP); pad.crouch = !!(pressed & CONT_DPAD_DOWN); if (pressed & CONT_DPAD_LEFT) { if (g.clip[g.tool] < (int)tools[g.tool].clip && g.load <= 0) pad.load = 1; else pad.next = 1; }       /* full: the next tool; again while loading, too */ pad.pulse = !!(pressed & CONT_DPAD_RIGHT);
}

/* ----------------------------------------------------------- display */
void middle(float y, float size, uint32_t c, const char *s) { text(320 - text_width(size, s) * .5f, y, size, c, s); }
void bar(float x, float y, float w, float k, uint32_t c) { slab(x - 2, y - 2, x + w + 2, y + 10, 0x80081418, 0x80081418); if (k > .01f) slab(x, y, x + w * k, y + 8, c, c); }
void row(float y, int n, const char *what, const char *value) { const int on = pick == n; if (on) slab(150, y - 4, 490, y + 26, 0xc0d98a2b, 0x80d98a2b); text(164, y, .9f, on ? WHITE : GREY, what); if (value) text(476 - text_width(.9f, value), y, .9f, on ? WHITE : SAND, value); }
static int more(void) { return has_mission + (has_mission && card_there() >= 0); }
static void show_menu(void) {
    slab(0, 0, 640, 480, 0x60081c28, 0xa0081c28); middle(62, 2.2f, WHITE, "ATOLL NORD"); middle(120, .8f, SAND, say("The machines keep the radio masts. Take them back.", "Die Maschinen halten die Funkmasten. Hol sie zurück."));
    const char *const l[3] = { say("easy", "leicht"), say("normal", "normal"), say("hard", "schwer") }; row(176, 0, say("Start", "Start"), NULL); row(210, 1, say("Island", "Insel"), names[island]); row(244, 2, say("Machines", "Maschinen"), l[level]); row(278, 3, say("Language", "Sprache"), german ? "Deutsch" : "English"); if (has_mission) row(312, 4, say("Mission of the demo", "Mission der Demo"), failed ? say("does not fit", "passt nicht") : NULL); if (more() > 1) row(346, 5, say("Go on with the mission", "Mission fortsetzen"), NULL);
const float low = more() > 1 ? 14 : 0;
    slab(110, 344 + low * 2.4f, 530, 476, 0x90081418, 0x90081418); static const char *const e[5] = { "Stick: look     Y A X B: walk", "R: fire     L: run", "Pad up: jump     Pad down: crouch", "Pad left: reload, next tool     right: pulse", "Stand at a mast until it is yours" }, *const d[5] = { "Stick: umsehen     Y A X B: gehen", "R: schießen     L: rennen", "Kreuz hoch: springen     runter: ducken", "Kreuz links: laden, Werkzeug     rechts: Impuls", "Bleib an einem Mast, bis er dir gehört" }; for (int i = 0; i < 5; i++) middle(346 + low * 2.4f + (float)i * (low ? 19 : 23), low ? .65f : .75f, i < 4 ? GREY : SAND, german ? d[i] : e[i]);
}
static void show_pause(void) { slab(0, 0, 640, 480, 0xa0081c28, 0xa0081c28); middle(130, 1.6f, WHITE, say("Pause", "Pause")); row(210, 0, say("Go on", "Weiter"), NULL); row(244, 1, say("Start again", "Neu beginnen"), NULL); row(278, 2, say("Menu", "Menü"), NULL); }
static void show_game(void) {
    char s[64]; int next = -1; float best = 1e9f; for (int i = 0; i < (int)land.h.nmast; i++) if (!masts[i].free) { const float d = hypotf(masts[i].x - g.x, masts[i].z - g.z); if (d < best) { best = d; next = i; } }
    if (g.hurt > 0) { const uint32_t c = (uint32_t)(g.hurt * 110) << 24 | 0xc02010, n = c & 0xffffff; slab(0, 0, 640, 90, c, n); slab(0, 390, 640, 480, n, c); const float a = g.hurtdir, x = 320 + sinf(a) * 110, y = 240 - cosf(a) * 110; slab(x - 9, y - 9, x + 9, y + 9, 0xe0ff4020, 0xe0ff4020); }
    if (g.state == G_PLAY) {
        const float w = 7 + g.kick * 6; slab(320 - w - 7, 239, 320 - w, 241, 0xd0ffffff, 0xd0ffffff); slab(320 + w, 239, 320 + w + 7, 241, 0xd0ffffff, 0xd0ffffff); slab(319, 240 - w - 7, 321, 240 - w, 0xd0ffffff, 0xd0ffffff); slab(319, 240 + w, 321, 240 + w + 7, 0xd0ffffff, 0xd0ffffff);
        if (next >= 0) {
            float x, y; const Mast *m = &masts[next]; float a = atan2f(m->x - g.x, -(m->z - g.z)) - g.yaw; while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; snprintf(s, sizeof s, "%d m", (int)best);
            slab(200, 30, 440, 34, 0x90ffffff, 0x90ffffff); const float c = 320 + clampf(a, -1.2f, 1.2f) * 100; slab(c - 4, 24, c + 4, 40, 0xffd98a2b, 0xffffc060); text(c - text_width(.7f, s) * .5f, 42, .7f, SAND, s);
            if (best > 14 && on_screen(m->x, m->y + 10, m->z, &x, &y)) slab(x - 4, y - 4, x + 4, y + 4, 0xb0ffc060, 0xb0ffc060);
            if (m->done > 0) { middle(300, .85f, WHITE, say("Resetting the mast ...", "Mast wird zurückgesetzt ...")); bar(220, 328, 200, m->done, 0xff40c0ff); }
        }
        bar(40, 430, 130, g.hp * .01f, g.hp < 30 ? 0xffff4030 : 0xff60d070); bar(40, 446, 130, g.breath * .01f, g.tired ? 0xff907040 : 0xff50a8e0);
        snprintf(s, sizeof s, "%d", g.clip[g.tool]); const char *const c = g.load > 0 ? "..." : s; text(596 - text_width(1.5f, c), 414, 1.5f, g.clip[g.tool] * 5 <= (int)tools[g.tool].clip ? 0xffff7050 : WHITE, c); snprintf(s, sizeof s, "%s %d", say("Pulse", "Impuls"), g.pulses); text(596 - text_width(.7f, s), 446, .7f, 0xff90c8ff, s);
        snprintf(s, sizeof s, "%s %d/%d", say("Masts", "Masten"), g.freed, (int)land.h.nmast); text(40, 400, .8f, SAND, s); if (g.low) text(180, 432, .7f, GREY, say("crouched", "geduckt"));
        if (note_t > 0) middle(96, text_width(1, note) > 600 ? 600 / text_width(1, note) : 1, WHITE, note);
    } else {
        const int won = g.state == G_WON; const float k = clampf(g.over * .8f, 0, 1); slab(0, 0, 640, 480, (uint32_t)(k * 130) << 24 | (won ? 0x0c3040 : 0x300808), (uint32_t)(k * 190) << 24 | (won ? 0x0c3040 : 0x300808));
        if (g.over > 1) { middle(170, 1.8f, WHITE, won ? say("The atoll is on the air", "Das Atoll sendet wieder") : say("The machines have you", "Die Maschinen haben dich")); snprintf(s, sizeof s, "%d:%02d   %s %d/%d   %s %d", (int)(g.t - g.over) / 60, (int)(g.t - g.over) % 60, say("Masts", "Masten"), g.freed, (int)land.h.nmast, say("Machines", "Maschinen"), g.kills); middle(236, .9f, SAND, s); middle(300, .9f, GREY, say("A: again     B: menu", "A: noch einmal     B: Menü")); }
    }
    if (paused) show_pause();
}
static void over(void) { if (menu) show_menu(); else if (mission) { mission_over(); if (paused) { show_pause(); mission_goals(326); } } else show_game(); }
static int cycle(int v, int by, int n) { return (v + by + n) % n; }

/* ------------------------------------------------------------- frame */
static void own_tools(void) { uint32_t n; uint8_t *b = load("TOOLS.BIN", &n); if (!b || tools_use(b, n)) printf("AN no tools\n"); free(b); }
static void back(void) { if (mission) { mission_end(); own_tools(); mission = 0; card_look(); } menu = 1; pick = 0; use_island(island); }
static void begin_mission(int again) { have = -1; free(file); file = NULL; if (mission_begin(level, german, again)) { failed = 1; mission = 1; back(); } else { mission = 1; menu = 0; } }
static void move_menu(float dt) {
    static int tilt; const int t = sy > 70 ? 1 : sy < -70 ? -1 : 0, down = (t != tilt ? t : 0) + !!(pressed & CONT_DPAD_DOWN) - !!(pressed & CONT_DPAD_UP); tilt = t; const int side = !!(pressed & CONT_DPAD_RIGHT) - !!(pressed & CONT_DPAD_LEFT); const int go = !!(pressed & (CONT_A | CONT_START));
    if (down || side || go) play(S_STEP, 200, 128);
    if (menu) {
        menu_t += dt; pick = cycle(pick, down, 4 + more()); const int by = side ? side : go; if (pick == 0 && go) { menu = 0; use_island(island); return; } if (pick == 4 && go) { begin_mission(0); return; } if (pick == 5 && go) { begin_mission(1); return; }
        if (by && pick == 1) { const int was = island; island = cycle(island, by, nisland); if (was != island) use_island(island); } else if (by && pick == 2) level = cycle(level, by, 3); else if (by && pick == 3) german ^= 1;
        g.yaw += dt * .06f; g.pitch = -.06f; g.y = ground(g.x, g.z) + 9; g.t += dt; g.eye = 1.7f;
    } else { pick = cycle(pick, down, 3); if (pressed & CONT_START || (go && pick == 0)) paused = 0; else if (go) { paused = 0; const int p = pick; pick = 0; if (p == 2) back(); else if (mission) begin_mission(0); else use_island(island); } }
}
#ifdef TOUR
static void __attribute__((unused)) tour(void) {                                 /* shows the game by itself, for the emulator */
    static int f; f++; const int leg = 420, k = (f / leg + TOUR - 1) % 7, in = f % leg; memset(&pad, 0, sizeof pad); pressed = 0; there = 1;
    if (in == 0) { printf("AN tour %d\n", k); fflush(stdout); }
    if (k == 0) { if (in == 0) { menu = 1; paused = 0; pick = 0; island = 0; german = 1; use_island(0); } return; }
    if (in == 0) {
        menu = 0; const int i = k < 5 ? 0 : k - 4; if (k == 1 || k > 4) { island = i < nisland ? i : 0; use_island(island); } g.hp = 100; g.state = G_PLAY; g.eye = 1.7f; const Mast *m = &masts[k - 1 < NMAST && k < 5 ? k - 1 : 1];
        if (k > 1) { const float a = (float)k * 1.7f; float x = m->x, z = m->z; for (int e = 0; e < 40; e++) { const float b = a + (float)e * .4f; x = m->x + sinf(b) * 30; z = m->z + cosf(b) * 30; if (ground(x, z) > .5f && slope(x, z) < .5f) break; } g.x = x; g.z = z; g.y = ground(x, z); g.yaw = atan2f(m->x - x, -(m->z - z)); g.pitch = 0; }
    }
    if (k == 1) { pad.movez = 1; pad.run = in > 120; pad.turn = in > 200 ? .006f : 0; return; }
    const Mob *e = NULL; float near = 70; for (int i = 0; i < NMOB; i++) if (mobs[i].state != M_DEAD) { const float d = hypotf(mobs[i].x - g.x, mobs[i].z - g.z); if (d < near && clear_line(g.x, g.y + g.eye, g.z, mobs[i].x, mobs[i].y + 1, mobs[i].z)) { near = d; e = &mobs[i]; } }
    if (e) { float a = atan2f(e->x - g.x, -(e->z - g.z)) - g.yaw; while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; pad.turn = clampf(a, -.06f, .06f); pad.look = clampf(atan2f(e->y + (e->kind == CRAB ? .9f : 0) - g.y - g.eye, near) - g.pitch, -.04f, .04f); pad.fire = in > 60 && fabsf(a) < .1f; }
    pad.movex = in / 80 & 1 ? 1 : -1; pad.pulse = in == 250; pad.next = in == 200; if (in % 2) pad.fire = 0; if (k == 4 && in == 1) { const Mast *m = &masts[3]; g.x = m->x + 2; g.z = m->z; g.y = ground(g.x, g.z); } if (k == 4) { pad.movex = 0; pad.fire = 0; g.hp = 100; }
}
#endif
int main(void) {
    printf("AN start\n"); vid_set_mode(DM_640x480, PM_RGB565); flashrom_syscfg_t sys; if (flashrom_get_syscfg(&sys) >= 0 && sys.language == FLASHROM_LANG_GERMAN) german = 1;
    uint32_t n; uint8_t *art = load("ART.BIN", &n); if (!art) fail("Cannot read ART.BIN"); if (render_init(art, n)) fail("Cannot use ART.BIN"); free(art); snd_init(); own_sounds();
    { static const FlowOut out = { flow_message, flow_token_set, wake_machines, add_pulses }; uint8_t *b = load("MODELS.BIN", &n); if (!b || (nmodels = render_models(b, n)) < 0) { nmodels = 0; printf("AN no models\n"); } own_tools(); b = load("LOGIC.BIN", &n); if (!b || flow_use(b, n, &out)) printf("AN no logic\n"); scripts = load("SCRIPTS.BIN", &scripts_size); }
    has_mission = mission_there(); if (has_mission) card_look(); find_islands(); if (!nisland) fail("No island on the disc"); use_island(0); printf("AN ready: %d islands, %d models, %d tools, scripts use %d KB\n", nisland, nmodels, ntool, script_kbytes());
    uint64_t last = timer_us_gettime64(), mark = last, busy = 0; int frames = 0, most = 0;
    for (;;) {
        const uint64_t t = timer_us_gettime64(); const float dt = clampf((float)(t - last) * 1e-6f, .001f, .07f); last = t; read_pad(dt); g.events = 0;
#ifdef TOUR
#if TOUR < 20
        tour();
#else
        { static int begun; float x = 0, y = 0; if (!begun) { begun = 1; german = TOUR < 30; begin_mission(TOUR == 43 && card_there() >= 0); continue; } there = 1; if (mission) mission_tour(&held, &pressed, &left, &right, &x, &y); sx = (int)(x * 127); sy = (int)(y * 127); }
#endif
#endif
        if (menu || paused) move_menu(dt);
        else if (mission) {
            if ((pressed & CONT_START || !there) && g.state == G_PLAY && !mission_film()) { paused = 1; pick = 0; mission_quiet(); }
            else { const int won = g.state != G_PLAY && g.over > 1.5f; if (won && pressed & (g.state == G_WON ? CONT_A | CONT_START : CONT_B)) back(); else mission_frame(held, pressed, left, right, stick(sx), stick(sy), dt); }
        }
        else {
            if ((pressed & CONT_START || !there) && g.state == G_PLAY) { paused = 1; pick = 0; }
            else { const int freed = g.freed; game_frame(&pad, dt); note_t -= dt; if (g.freed != freed) tell(say("Mast free. One more pulse.", "Mast frei. Ein Impuls mehr."), 4); logic_frame(dt); if (g.state != G_PLAY && g.over > 1.2f) { if (pressed & (CONT_A | CONT_START)) use_island(island); else if (pressed & CONT_B) { menu = 1; pick = 0; use_island(island); } } }
        }
        if (!mission) sound_frame(); const uint64_t a = timer_us_gettime64(); pvr_wait_ready(); const uint64_t b = timer_us_gettime64(); if (mission) stage_frame(over); else render_frame(over, !menu); busy += a - t + timer_us_gettime64() - b; if (stat_tris > most) most = stat_tris;
        if (++frames == 120) { printf("AN fps %.1f cpu %.1f ms triangles %d at %.0f %.0f %.0f hp %.0f freed %d kills %d\n", 120e6 / (double)(t - mark), (double)busy / 120e3, most, (double)g.x, (double)g.y, (double)g.z, (double)g.hp, g.freed, g.kills); frames = most = 0; busy = 0; mark = t; }
    }
}
