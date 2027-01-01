/* Plays a level of a game with the game's own Blueprints: /cd/SCENE.PRS and /cd/GAME.PRG, both of convert/game.py.
   Stick: left stick, digital pad: right stick as well, the triggers are L and R. The game decides what they do.
   A file /cd/PILOT.TXT plays by itself, for tests (tests/shots.py): lines "seconds x y rx ry buttons", "shot NAME", "at x y z". (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <arch/exec.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "game.h"
#include "live.h"
#include "noise.h"
#include "pr.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define DATA(n) extern const uint8_t n[]; __asm__(".section .rodata\n.align 5\n.global _" #n "\n_" #n ":\n.incbin \"" #n ".bin\"\n.previous\n")
DATA(font);
static Scene s; static sfxhnd_t *sound; static char line[96]; static uint64_t heard[64];
static void fatal(const char *e) { printf("[pr] error: %s\n", e); vid_set_mode(DM_640x480, PM_RGB565); vid_clear(60, 0, 0); bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, e); for (;;) thd_sleep(100); }
static uint8_t *load(const char *name, size_t *size) { file_t f = fs_open(name, O_RDONLY); if (f < 0) return NULL; *size = fs_total(f); uint8_t *b = memalign(32, *size + 32); if (!b || fs_read(f, b, *size) != (ssize_t)*size) fatal("a file on the disc is not readable"); fs_close(f); b[*size] = 0; return b; }
#include "tail.h"
static void hear(int n, float loud) { uint64_t now = timer_ms_gettime64(); if (n < 0 || n >= (int)s.nsounds || sound[n] == SFXHND_INVALID || (n < 64 && now - heard[n] < 60)) return; if (n < 64) heard[n] = now; snd_sfx_play(sound[n], (int)(loud * 255), 128); }
static void tune(const char *name, float loud, int again) { noise_loud(loud * 1.3f, again); noise_music(name); }
static void output(Obj *who, const char *text) { printf("[say] %s: %s\n", who ? who->name : "?", text); }
int live_wide(const char *q, int n) { return (int)(stage_wide(q, n) * .88f + .5f); }
void live_text(float x, float y, float size, uint32_t c, const char *q, int n) { stage_slim(.88f); stage_letters(x, y, size, c, q, n); stage_slim(1); }       /* the letters of the engine are narrower */
void live_box(float x0, float y0, float x1, float y1, uint32_t c) { stage_box(x0, y0, x1, y1, c); }
void live_picture(float x0, float y0, float x1, float y1, uint32_t c, int m) { stage_picture(x0, y0, x1, y1, c, m); }
int live_where(const float *p, float *o) { return stage_where(p, o); }
/* From one level to the next the program starts itself again, with an empty memory. What it has to know then lies below the program, where nobody writes */
#define NOTE ((volatile struct Note *)0x8c009000)
struct Note { uint32_t magic; char level[40]; int pilot; char kept[20000]; };
static char scene_[20] = "/cd/SCENE.PRS", game_[20] = "/cd/GAME.PRG"; static char *levels; static uint8_t *files_[2];
static int choose(const char *name) {           /* the files of a level by its name, or of the first */
    for (char *p = levels; p && *p; ) { char n[40], f[12]; if (sscanf(p, "%39s %11s", n, f) == 2 && (!name || !strcasecmp(n, name))) { snprintf(scene_, sizeof scene_, "/cd/%s.PRS", f); snprintf(game_, sizeof game_, "/cd/%s.PRG", f); return 1; } p = strchr(p, '\n'); if (p) p++; } return 0;
}
static void go_on(const char *level, int pilot) {
    size_t size; struct Note *n = (struct Note *)NOTE; char *end = strrchr(level, '/'); int first = !strcmp(level, "?quit"); if (first || !levels || !choose(end ? end + 1 : level)) return; memset(n, 0, sizeof *n); snprintf(n->level, sizeof n->level, "%s", end ? end + 1 : level); n->pilot = pilot; game_keep(n->kept, sizeof n->kept);
    stage_close(); noise_close(); file_t f = fs_open("/cd/LIVE.BIN", O_RDONLY); if (f < 0) return; size = fs_total(f); for (int i = 0; i < 2; i++) free(files_[i]); uint8_t *b = memalign(32, size + 32); if (!b || fs_read(f, b, size) != (ssize_t)size) fatal("the program on the disc is not readable"); fs_close(f); n->magic = 0x50524e54; dcache_wback_range((uintptr_t)n, sizeof *n); printf("[pr] on to %s\n", n->level); arch_exec(b, size);
}
static void over(void) { live_panes(); if (*line) stage_text(20, 20, 0xffffffff, line, sizeof line); }
int main(void) {
    size_t size, more, most; levels = (char *)load("/cd/LEVELS.TXT", &size); static struct Note note; if (NOTE->magic == 0x50524e54) { note = *(struct Note *)NOTE; NOTE->magic = 0; } if (!note.magic || !choose(note.level)) { note.magic = 0; choose(NULL); } if (note.magic) game_recall(note.kept);
    stage_fetch = tail_fetch; uint8_t *file = scene_load(scene_, &size), *logic = load(game_, &more), *pilot = load("/cd/PILOT.TXT", &most); if (!file || !logic) fatal("no SCENE.PRS or no GAME.PRG on the disc");
    files_[0] = file; files_[1] = logic; scene_spare = 400; const char *e = scene_open(&s, file, size); if (e) fatal(e); if (!(sound = malloc(s.nsounds * sizeof *sound + 4))) fatal("out of memory");
    uint64_t t0 = timer_ms_gettime64(); noise_open(); for (uint32_t i = 0; i < s.nsounds; i++) sound[i] = tail_sound(&s.sound[i]);
    pr.output = output; game.sound = hear; game.music = tune; if ((e = game_open(logic, more, &s)) || (e = stage_init(&s, font))) fatal(e); tail_done(); stage_hour(game.relit ? game.hour : 12); game.relit = 0;
    printf("[pr] %d actors, ready after %d ms, %d KB free\n", game.nactors, (int)(timer_ms_gettime64() - t0), (int)((0x8cff0000 - (uint32_t)sbrk(0)) / 1024));
    uint64_t last = timer_us_gettime64(), think = 0, draw = 0; float left = 0, shown = 0; char *p = (char *)pilot, shot[32] = ""; if (pilot && note.pilot > 0) p = (char *)pilot + note.pilot; Pad own; memset(&own, 0, sizeof own); int frames = 0, steps = 0, points = 0, worst = 0;
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = (now - last) / 1e6f; last = now; if (dt > .05f) dt = .05f; Pad d; memset(&d, 0, sizeof d);
        maple_device_t *m = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = m ? (cont_state_t *)maple_dev_status(m) : NULL;
        if (c) {
            static const struct { uint32_t c; int b; } key[] = { { CONT_A, B_A }, { CONT_B, B_B }, { CONT_X, B_X }, { CONT_Y, B_Y }, { CONT_START, B_START }, { CONT_DPAD_UP, B_UP }, { CONT_DPAD_DOWN, B_DOWN }, { CONT_DPAD_LEFT, B_LEFT }, { CONT_DPAD_RIGHT, B_RIGHT } };
            for (int i = 0; i < 9; i++) if (c->buttons & key[i].c) d.buttons |= 1 << key[i].b;
            if (c->ltrig > 90) d.buttons |= 1 << B_L;
            if (c->rtrig > 90) d.buttons |= 1 << B_R;
            d.axis[0] = c->joyx / 127.f; d.axis[1] = -c->joyy / 127.f; for (int i = 0; i < 2; i++) if (fabsf(d.axis[i]) < .15f) d.axis[i] = 0;
            d.axis[2] = !!(c->buttons & CONT_DPAD_RIGHT) - !!(c->buttons & CONT_DPAD_LEFT); d.axis[3] = !!(c->buttons & CONT_DPAD_UP) - !!(c->buttons & CONT_DPAD_DOWN); d.axis[4] = c->ltrig / 255.f; d.axis[5] = c->rtrig / 255.f;
        }
        if (pilot) {
            shown -= dt; if (*shot && shown <= 0) { printf("[shot] %s\n", shot); *shot = 0; shown = 1.5f; }
            left -= dt; while (left <= 0 && !*shot && shown <= 0 && p && *p) {
                char *n = strchr(p, '\n'), who[32], what[48]; if (n) *n = 0; float v[5]; int b; memset(&own, 0, sizeof own);
                if (!strncmp(p, "shot ", 5)) { snprintf(shot, sizeof shot, "%s", p + 5); shown = 0; if (frames) printf("[pr] %s: logic %d us, drawing %d us, worst %d us, %d points, %d people\n", shot, (int)(think / (steps ? steps : 1)), (int)(draw / frames), worst, points, game.npeople);
#ifdef PROF
                    { extern uint32_t prof[10], stage_busy; extern int stage_seen; static const char *const n_[] = { "input+ui", "rest", "ticks", "walk", "anim+fall", "delays", "meet", "show" }; for (int i = 0; i < 8; i++) { printf("[prof] %s %d\n", n_[i], (int)(prof[i] / (steps ? steps : 1))); prof[i] = 0; } printf("[prof] stage work %d, seen %d, last cost %d %d %d %d\n", (int)stage_busy, stage_seen, stage_cost[0], stage_cost[1], stage_cost[2], stage_cost[3]); }
#endif
                    think = draw = frames = steps = worst = 0; }
                else if (sscanf(p, "call %31s %47[^\n]", who, what) == 2) game_call(who, what);
                else if (sscanf(p, "at %f %f %f", v, v + 1, v + 2) == 3) game_put(v);
                else if (sscanf(p, "%f %f %f %f %f %d", v, v + 1, v + 2, v + 3, v + 4, &b) == 6) { left = v[0]; own.buttons = b; memcpy(own.axis, v + 1, 16); }
                p = n ? n + 1 : NULL;
            }
            if ((!p || !*p) && left <= 0 && !*shot && shown <= 0) { printf("[pr] done, warnings %d missing %d\n", pr.warnings, pr.missing); pilot = NULL; }
            if (shown > 0) dt = 0;
            d = own;
        }
        uint64_t a = timer_us_gettime64(); if (dt > 0) { game_step(dt, &d); steps++; } int took = timer_us_gettime64() - a; think += took; if (took > worst) worst = took;
        if (game.relit) { stage_hour(game.hour); stage_relight(); game.relit = 0; }
        stage_wideness(game.fov); stage_look(game.eye, game.at); a = timer_us_gettime64(); stage_sparks(game.spark, game.nsparks, game.mark, game.nmarks); stage_beams(game.beam, game.nbeams); stage_draw(game.person, game.npeople, over); draw += timer_us_gettime64() - a; points = stage_vertices; frames++;
        if (*game.next) { printf("[pr] the game wants to go to %s\n", game.next); go_on(game.next, p ? p - (char *)pilot : 0); snprintf(line, sizeof line, "%s", game.next); *game.next = 0; }
    }
}
