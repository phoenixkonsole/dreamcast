/* Controllers, clock and picture for the game, in the words of SDL. MIT licence. */
#include <kos.h>
#include <dc/flashrom.h>
#include <SDL3/SDL.h>
#include <time.h>
#include "dc.h"

/* ------------------------------------------------------ controllers */
struct SDL_Gamepad { bool in; cont_state_t s; uint32_t old; };
static SDL_Gamepad pads[4];                             /* one for each port, its number + 1 is the ID */

static maple_device_t *pad_at(int port) {
    for (int u = 0; u < 6; u++) { maple_device_t *d = maple_enum_dev(port, u); if (d && d->valid && (d->info.functions & MAPLE_FUNC_CONTROLLER)) return d; }
    return NULL;
}
#ifdef CM_KEYS
/* make KEYS=1: presses buttons at given times, for tests. After "KEYS" in the finished program: tenths of a second,
 * port or * for all, button; "120 1A 135 *S". A small letter holds the button for four seconds,
 * - takes the controller out for four */
static const volatile char keys[512] = "KEYS";
static bool press(int i, cont_state_t *s) {            /* a controller is there from a second before its first button */
    static const char name[] = "ABXYSUDLR"; static const uint32_t bit[] = { CONT_A, CONT_B, CONT_X, CONT_Y, CONT_START, CONT_DPAD_UP, CONT_DPAD_DOWN, CONT_DPAD_LEFT, CONT_DPAD_RIGHT };
    int now = timer_ms_gettime64() / 100; bool in = false, out = false; memset(s, 0, sizeof *s);
    for (int k = 4; keys[k]; ) {
        int t = 0; while (keys[k] == ' ') k++;
        while (keys[k] >= '0' && keys[k] <= '9') t = t * 10 + keys[k++] - '0';
        if (!keys[k] || !keys[k + 1] || !keys[k + 2]) break;
        k++; char port = keys[k++], b = keys[k++], up = b & ~32; const char *f = strchr(name, up);
        if (port != '*' && port - '1' != i) continue;
        if (b != '-' && now >= t - 10) in = true;
        if (b == '-' && now >= t && now < t + 40) out = true;
        if (now >= t && now < t + (b == up ? 2 : 40) && f) s->buttons |= bit[f - name];
    }
    return in && !out;
}
#endif
#ifdef CM_BOT
static void bot(int i, cont_state_t *s) {               /* make BOT=1: plays by itself, for tests */
    static int t; if (!i) t++;
    memset(s, 0, sizeof *s);
    if (t % 40 == i * 3) s->buttons |= CONT_A;
    extern unsigned char gAutoPilot; gAutoPilot = 1;    /* the game steers */
}
#endif
bool SDL_PollEvent(SDL_Event *e) {
    static int port = -1;
    while (++port < 4) {
        SDL_Gamepad *p = &pads[port]; maple_device_t *d = pad_at(port); cont_state_t *s = d ? maple_dev_status(d) : NULL; bool in = s != NULL;
#ifdef CM_KEYS
        static cont_state_t held; in = press(port, &held); s = &held;
#endif
#ifdef CM_BOT
        static cont_state_t fake; in = port < CM_BOT; bot(port, &fake); s = &fake;
#ifdef CM_KEYS
        fake.buttons |= held.buttons;
#endif
#endif
        if (in) {
            p->s = *s;
            if ((s->buttons & CONT_RESET_BUTTONS) == CONT_RESET_BUTTONS) { dc_save_flush(); arch_menu(); }
        } else memset(&p->s, 0, sizeof p->s);
        if (in != p->in) { p->in = in; e->type = in ? SDL_EVENT_GAMEPAD_ADDED : SDL_EVENT_GAMEPAD_REMOVED; e->gdevice.which = port + 1; return true; }
        if (in && p->s.buttons != p->old) { p->old = p->s.buttons; e->type = SDL_EVENT_GAMEPAD_BUTTON_DOWN; return true; }
    }
    port = -1;
    return false;
}
SDL_JoystickID *SDL_GetJoysticks(int *n) {
    SDL_JoystickID *r = malloc(5 * sizeof *r); *n = 0;
    for (int i = 0; i < 4; i++) if (pads[i].in) r[(*n)++] = i + 1;
    r[*n] = 0;
    return r;
}
SDL_Gamepad *SDL_OpenGamepad(SDL_JoystickID i) { return &pads[(i - 1) & 3]; }
SDL_JoystickID SDL_GetGamepadID(SDL_Gamepad *p) { return p - pads + 1; }
int16_t SDL_GetGamepadAxis(SDL_Gamepad *p, int a) {
    int v = 0;
    switch (a) {
    case SDL_GAMEPAD_AXIS_LEFTX: v = p->s.joyx * 258; break;
    case SDL_GAMEPAD_AXIS_LEFTY: v = p->s.joyy * 258; break;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: v = p->s.ltrig * 128; break;
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: v = p->s.rtrig * 128; break;
    default: break;
    }
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}
bool SDL_GetGamepadButton(SDL_Gamepad *p, int b) {
    static const uint32_t m[SDL_GAMEPAD_BUTTON_COUNT] = { [SDL_GAMEPAD_BUTTON_SOUTH] = CONT_A, [SDL_GAMEPAD_BUTTON_EAST] = CONT_B, [SDL_GAMEPAD_BUTTON_WEST] = CONT_X,
        [SDL_GAMEPAD_BUTTON_NORTH] = CONT_Y, [SDL_GAMEPAD_BUTTON_START] = CONT_START, [SDL_GAMEPAD_BUTTON_DPAD_UP] = CONT_DPAD_UP, [SDL_GAMEPAD_BUTTON_DPAD_DOWN] = CONT_DPAD_DOWN,
        [SDL_GAMEPAD_BUTTON_DPAD_LEFT] = CONT_DPAD_LEFT, [SDL_GAMEPAD_BUTTON_DPAD_RIGHT] = CONT_DPAD_RIGHT };
    return b >= 0 && b < SDL_GAMEPAD_BUTTON_COUNT && (p->s.buttons & m[b]);
}
const bool *SDL_GetKeyboardState(int *n) { static const bool none[SDL_SCANCODE_COUNT]; *n = SDL_SCANCODE_COUNT; return none; }

/* ----------------------------------------------- language and clock */
SDL_Locale **SDL_GetPreferredLocales(int *n) {
    static const char *const code[] = { "ja", "en", "de", "fr", "es", "it" }; static SDL_Locale l;
    flashrom_syscfg_t c; SDL_Locale **r = calloc(2, sizeof *r);
    l.language = flashrom_get_syscfg(&c) == 0 && c.language >= 0 && c.language < 6 ? code[c.language] : "en";
    r[0] = &l; *n = 1;
    return r;
}
bool SDL_GetCurrentTime(SDL_Time *t) { *t = (SDL_Time)rtc_unix_secs() * 1000000000; return true; }
bool SDL_TimeToDateTime(SDL_Time t, SDL_DateTime *d, bool local) {
    time_t s = t / 1000000000; struct tm m; (void)local;
    gmtime_r(&s, &m); memset(d, 0, sizeof *d);
    d->year = m.tm_year + 1900; d->month = m.tm_mon + 1; d->day = m.tm_mday; d->hour = m.tm_hour; d->minute = m.tm_min; d->second = m.tm_sec; d->day_of_week = m.tm_wday;
    return true;
}

/* ---------------------------------------------------------- picture */
void SDL_GL_SwapWindow(SDL_Window *w) {
    (void)w;
    dc_gl_swap();
#ifdef CM_PROFILE
    { extern void dc_profile(int); static int f; dc_profile(++f); }
#endif
#ifdef CM_STATS
    static int n, most; static uint64_t last, idle_last; n++;
    if (dc_stats.tris > most) most = dc_stats.tris;
    uint64_t now = timer_us_gettime64();
    if (now - last > 3000000) {
        pvr_stats_t s; pvr_get_stats(&s); struct mallinfo mi = mallinfo(); (void)idle_last;
        printf("CM fps %d.%d tris %d pt %d tr %d lost %d ta %lu/%lu <%d far %d render %lu us vram %lu ram used %d\n", (int)(n * 1000000ull / (now - last)), (int)(n * 10000000ull / (now - last) % 10), most, dc_stats.pt / 1024, dc_stats.tr / 1024,
               dc_stats.lost, (unsigned long)dc_stats.chip / 1024, (unsigned long)dc_stats.lists / 1024, dc_stats.spent / 1024, dc_stats.far, (unsigned long)(s.rnd_last_time / 1000), (unsigned long)pvr_mem_available() / 1024, mi.uordblks / 1024);
#if CM_STATS > 1
        { extern void dc_check_textures(void); static int c; if (++c % 3 == 0) dc_check_textures(); }
#endif
        last = now; n = most = 0; dc_stats.lost = dc_stats.chip = dc_stats.lists = dc_stats.spent = dc_stats.far = 0;
    }
#endif
}
static void text(const char *t) {
    char line[50]; int y = 60;
    pvr_wait_render_done(); vid_clear(60, 20, 10);
    while (*t && y < 440) {
        int n = 0; while (t[n] && t[n] != '\n' && n < 48) n++;
        memcpy(line, t, n); line[n] = 0; bfont_draw_str(vram_s + 640 * y + 32, 640, 1, line); y += 26; t += n; if (*t == '\n') t++;
    }
}
void dc_message(const char *t) { printf("CM message: %s\n", t); text(t); thd_sleep(4000); }
void dc_fatal(const char *t) { printf("CM fatal: %s\n", t); text(t); for (;;) thd_sleep(1000); }
