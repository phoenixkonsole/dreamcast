/* The desktop: icons, taskbar, home menu, overview, previews, mixer, files, settings.
 * After tools/armithlon/desktop/qrx_shell.c of QRX OS One, for 640 x 480 and 16 MB. */
#include "kernel.h"
#include <fcntl.h>
#include <kos/fs.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/vmu.h>
#include <dc/vmu_pkg.h>
#include <arch/arch.h>
#include <dirent.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

QSettings cfg = { "QRX1", 80, 0, 0, 0, 0, 2, 0, { "1111111", "dream", "dreamcast", "", 1 } };
static const char *const walls[] = { "Convergence", "Horizon", "Aurora", "None" };

/* ------------------------------------------------------------------ settings on the VMU */
void cfg_apply(void)
{
    static int wall = -1;
    qsnd_master(cfg.volume, cfg.mute);
    video_overscan(cfg.overscan);
    net_cfg = cfg.net;
    if (wall != cfg.wallpaper) {
        char p[64];
        wall = cfg.wallpaper;
        snprintf(p, sizeof p, "/cd/Wallpapers/%s.565", walls[wall & 3]);
        if (wall < 3) video_load_wallpaper(p); else video_no_wallpaper();
    }
}
static maple_device_t *vmu(void) { return maple_enum_type(0, MAPLE_FUNC_MEMCARD); }
static void vmu_name(char *b, int n) { maple_device_t *d = vmu(); snprintf(b, n, "/vmu/%c%d/QRXOSONE", 'a' + (d ? d->port : 0), d ? d->unit : 1); }
void cfg_load(void)
{
    char b[40];
    file_t f;
    long n;
    uint8_t *p;
    vmu_pkg_t k;
    if (!vmu()) return;
    vmu_name(b, sizeof b);
    if ((f = fs_open(b, O_RDONLY | O_META)) < 0) return;            /* O_META: with the VMU header, which carries the checksum */
    n = fs_total(f);
    p = n > 0 && n < 65536 ? malloc(n) : NULL;
    if (p && fs_read(f, p, n) == n && vmu_pkg_parse(p, n, &k) == 0 && k.data_len == sizeof cfg && !memcmp(k.data, cfg.magic, 4)) memcpy(&cfg, k.data, sizeof cfg);
    free(p); fs_close(f);
}
int cfg_save(void)
{
    static uint8_t icon[512];
    vmu_pkg_t k = { .desc_short = "QRX OS One", .desc_long = "Settings of QRX OS One", .app_id = "QRXOSONE", .icon_cnt = 1, .icon_data = icon,
                    .data_len = sizeof cfg, .data = (const uint8_t *)&cfg };
    char b[40];
    uint8_t *out;
    int n, ok, i;
    file_t f;
    if (!vmu()) return 0;
    k.icon_pal[0] = 0xF127; k.icon_pal[1] = 0xF38F; k.icon_pal[2] = 0xFFFF;
    for (i = 0; i < 512; i++) { int y = i / 16, x = i % 16; icon[i] = y > 7 && y < 24 && x > 3 && x < 12 ? 0x11 : 0; }
    if (vmu_pkg_build(&k, &out, &n) < 0) return 0;
    vmu_name(b, sizeof b);
    f = fs_open(b, O_WRONLY | O_CREAT | O_TRUNC | O_META);
    ok = f >= 0 && fs_write(f, out, n) == n;
    if (f >= 0 && fs_close(f)) ok = 0;
    free(out);
    return ok;
}

/* ------------------------------------------------------------------ helpers */
static QWin *win_open(const char *title, int w, int h, uint32_t flags, int (*fn)(QWin *, const QEvent *), uint32_t icon)
{
    QWin *win = qwin_open(-1, -1, w, h, title, flags | QWF_SHELL);
    if (!win) { qsnd_beep(220, 200); return NULL; }
    win->flags &= ~QWF_SHELL;
    win->handler = fn; win->icon = icon;
    wm_draw_frame(win);
    return win;
}
static int in(const QEvent *e, int x, int y, int w, int h) { return e->x >= x && e->y >= y && e->x < x + w && e->y < y + h; }
static void text_c(QBitmap *b, int cx, int y, const char *s, int font, uint32_t c) { qdraw_text(b, cx - qdraw_textw(s, -1, font) / 2, y, s, -1, font, C(c)); }
static void knob(QBitmap *b, int x, int y, int w, int h, const char *s, int on)
{ qdraw_round(b, x, y, w, h, C(on ? SH_ACCENT : SH_HOVER)); text_c(b, x + w / 2, y + (h - 15) / 2, s, QFONT_UI, 0xFFFFFF); }

static QWin *errw;
static char errt[64], errs[256];
static volatile int err_new;
static int err_ev(QWin *w, const QEvent *e)
{
    if (e->type == QEV_CLOSE || (e->type == QEV_KDOWN && (e->ch == 13 || e->ch == 27)) || (e->type == QEV_MUP && in(e, w->w - 90, w->h - 34, 80, 24))) { errw = NULL; qwin_close(w); }
    return 1;
}
void shell_error(const char *title, const char *text)   /* any thread */
{ snprintf(errt, sizeof errt, "%s", title); snprintf(errs, sizeof errs, "%s", text); err_new = 1; qrx_log("%s: %s", title, text); }
static void err_show(void)
{
    const char *s = errs;
    int y = TITLE_H + 14;
    err_new = 0;
    if (errw) qwin_close(errw);
    errw = win_open(errt, 380, 120, QWF_NODEPTH, err_ev, SH_BAD);
    if (!errw) return;
    qwin_move(errw, 130, 150);
    qdraw_fill(&errw->bm, 1, TITLE_H, errw->w - 2, errw->h - TITLE_H - 1, C(SH_PANEL));
    while (*s && y < errw->h - 40) {                    /* broken at spaces */
        int n = 0, last = 0;
        while (s[n] && qdraw_textw(s, n + 1, QFONT_UI) < 350) { if (s[n] == ' ') last = n; n++; }
        if (s[n] && last) n = last;
        qdraw_text(&errw->bm, 16, y, s, n, QFONT_UI, C(SH_TEXT));
        s += n; while (*s == ' ') s++;
        y += 17;
    }
    knob(&errw->bm, errw->w - 90, errw->h - 34, 80, 24, "OK", 1);
    qwin_damage(errw, 0, 0, errw->w, errw->h);
    qsnd_beep(330, 120);
}

/* ------------------------------------------------------------------ icons (ARGB4444, tools/assets.py) */
static const uint8_t *icons;
static int nicons;
static const uint16_t *icon_find(const char *n)
{
    int i;
    for (i = 0; i < nicons; i++) if (!strcmp((const char *)icons + 4 + i * 3216, n)) return (const uint16_t *)(icons + 4 + i * 3216 + 16);
    return NULL;
}
static void icon_draw(QBitmap *b, const char *n, int x, int y, int size)
{
    const uint16_t *p = icon_find(n);
    int i, j;
    if (!p) return;
    for (j = 0; j < size; j++) for (i = 0; i < size; i++) {
        uint16_t s = p[j * 40 / size * 40 + i * 40 / size], *d;
        int a = s >> 12;
        if (!a || (unsigned)(x + i) >= (unsigned)b->w || (unsigned)(y + j) >= (unsigned)b->h) continue;
        d = &b->pix[(y + j) * b->pitch + x + i];
        {
            int r = (s >> 8 & 15) * 17, g = (s >> 4 & 15) * 17, bl = (s & 15) * 17, dr = (*d >> 11) << 3, dg = (*d >> 5 & 63) << 2, db = (*d & 31) << 3;
            *d = QRX_RGB((r * a + dr * (15 - a)) / 15, (g * a + dg * (15 - a)) / 15, (bl * a + db * (15 - a)) / 15);
        }
    }
}

/* ------------------------------------------------------------------ the applications */
static void do_term(void) { terminal_open(NULL); }
static void do_files(void) { open_files("/cd"); }
static void do_set(void) { open_settings(0); }
static void do_net(void) { open_settings(2); }
static void do_overview(void) { shell_overview(1); }
static void do_win(void) { open_files("/cd/Windows"); }
static void do_lin(void) { open_files("/cd/Linux"); }
static void do_ami(void) { open_files("/cd/Amiga"); }
static void do_apps(void) { open_files("/cd/Apps"); }
static void do_ram(void) { open_files("/ram"); }
static const struct { const char *name, *icon; void (*fn)(void); const char *path; } apps[] = {
    { "Terminal", "program", do_term, NULL }, { "QRX Drive", "drawer", do_files, NULL }, { "Apps", "apps", do_apps, NULL },
    { "Windows", "windows", do_win, NULL }, { "Linux", "program", do_lin, NULL }, { "Amiga", "disk", do_ami, NULL },
    { "Network", "apps", do_net, NULL }, { "Settings", "apps", do_set, NULL }, { "Tasks", "ram", open_tasks, NULL },
    { "Overview", "windows", do_overview, NULL }, { "About", "file", open_about, NULL }, { "Controls", "file", pad_help, NULL },
    { "Cube 3D", "program", NULL, "/cd/Apps/Cube3D" }, { "Paint", "program", NULL, "/cd/Apps/Paint" }, { "Clock", "windows", NULL, "/cd/Windows/qrxclock.exe" },
};
#define NAPPS (int)(sizeof apps / sizeof apps[0])
static void app_run(int i) { if (apps[i].fn) apps[i].fn(); else open_file(apps[i].path); }
static int ends(const char *s, const char *e) { int a = strlen(s), b = strlen(e); return a >= b && !strcasecmp(s + a - b, e); }
void open_file(const char *path)
{
    struct stat st;
    const char *n = strrchr(path, '/');
    n = n ? n + 1 : path;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) { open_files(path); return; }
    if (ends(path, ".mid") || ends(path, ".midi") || ends(path, ".rmi")) { if (!midi_play_file(path)) shell_error(n, "This is not a MIDI file."); return; }
    if (ends(path, ".wav")) { if (!qsnd_play_wav(path)) shell_error(n, "Only WAV files with PCM sound can be played."); return; }
    if (ends(path, ".565")) { video_load_wallpaper(path); return; }
    if (ends(path, ".txt") || ends(path, ".c") || ends(path, ".h") || ends(path, ".md") || ends(path, "readme")) {
        char b[300];
        snprintf(b, sizeof b, "type \"%s\"", path);
        terminal_open(b);
        return;
    }
    if (ends(path, ".mod") || !strncasecmp(n, "mod.", 4)) {
        char b[300];
        snprintf(b, sizeof b, "\"%s\"", path);
        terminal_run("HippoPlayer", "/cd/Amiga/HippoPlayer/HiP", b);
        return;
    }
    terminal_run(n, path, NULL);
}

/* desktop icons */
static const struct { const char *name, *icon; void (*fn)(void); } desk[] = {
    { "SYS:", "disk", do_files }, { "RAM:", "ram", do_ram }, { "Apps", "apps", do_apps }, { "Windows", "windows", do_win },
    { "Linux", "program", do_lin }, { "Amiga", "drawer", do_ami } };
#define NDESK (int)(sizeof desk / sizeof desk[0])
static QWin *deskw[NDESK];
static int desk_ev(QWin *w, const QEvent *e)
{
    static uint32_t last;
    static QWin *lw;
    if (e->type == QEV_MDOWN && e->button == QBTN_LEFT) {
        if (lw == w && e->ms - last < 500) { int i; lw = NULL; for (i = 0; i < NDESK; i++) if (deskw[i] == w) desk[i].fn(); }
        else { lw = w; last = e->ms; }
    }
    return 1;
}
static void desk_init(void)
{
    int i;
    for (i = 0; i < NDESK; i++) {
        QWin *w = qwin_open(10, 10 + i * 72, 64, 62, NULL, QWF_BORDERLESS | QWF_DESKTOP | QWF_NOFOCUS | QWF_SHELL);
        if (!(deskw[i] = w)) return;
        w->handler = desk_ev; w->alpha = 225;
        qdraw_fill(&w->bm, 0, 0, 64, 62, C(SH_BG));
        icon_draw(&w->bm, desk[i].icon, 12, 3, 40);
        text_c(&w->bm, 32, 45, desk[i].name, QFONT_UI, SH_TEXT);
        qwin_damage(w, 0, 0, 64, 62);
    }
}

/* ------------------------------------------------------------------ the home menu */
#define MENU_W 440
#define MENU_H 330
static QWin *menu;
static char filter[24];
static int shown[NAPPS], nshown, mhover = -1;
static int has(const char *s, const char *f) { int n = strlen(f); for (; *s; s++) if (!strncasecmp(s, f, n)) return 1; return !n; }
static void menu_close(void) { if (menu) { QWin *w = menu; menu = NULL; qwin_close(w); } }
enum { H_RESTART = 100, H_BIOS };                       /* mhover below the programs */
static void menu_draw(void)
{
    QBitmap *b = &menu->bm;
    int i, k;
    nshown = 0;
    for (i = 0; i < NAPPS; i++) if (has(apps[i].name, filter)) shown[nshown++] = i;
    qdraw_fill(b, 0, 0, MENU_W, MENU_H, C(SH_PANEL));
    qdraw_frame(b, 0, 0, MENU_W, MENU_H, C(SH_HOVER));
    qdraw_round(b, 16, 12, MENU_W - 32, 24, C(SH_BG));
    qdraw_text(b, 26, 17, filter[0] ? filter : "Type to search", -1, QFONT_UI, C(filter[0] ? SH_TEXT : SH_DIM));
    for (k = 0; k < nshown && k < 15; k++) {
        int x = 16 + k % 5 * 82, y = 46 + k / 5 * 80;
        if (k == mhover) qdraw_round(b, x, y, 78, 74, C(SH_HOVER));
        icon_draw(b, apps[shown[k]].icon, x + 19, y + 6, 40);
        text_c(b, x + 39, y + 52, apps[shown[k]].name, QFONT_UI, SH_TEXT);
    }
    qdraw_fill(b, 1, MENU_H - 38, MENU_W - 2, 37, C(SH_PANEL2));
    qdraw_text(b, 16, MENU_H - 27, "QRX OS One  Dreamcast", -1, QFONT_BOLD, C(SH_DIM));
    knob(b, MENU_W - 176, MENU_H - 31, 76, 23, "Restart", mhover == H_RESTART);
    knob(b, MENU_W - 92, MENU_H - 31, 76, 23, "BIOS menu", mhover == H_BIOS);
    qwin_damage(menu, 0, 0, MENU_W, MENU_H);
}
static int menu_ev(QWin *w, const QEvent *e)
{
    int k = -1, l;
    (void)w;
    if (e->x >= 16 && e->y >= 46 && e->y < 46 + 240 && e->x < 16 + 410) k = (e->y - 46) / 80 * 5 + (e->x - 16) / 82;
    if (k >= nshown) k = -1;
    switch (e->type) {
    case QEV_MMOVE: if (k != mhover) { mhover = k; menu_draw(); } break;
    case QEV_LEAVE: mhover = -1; menu_draw(); break;
    case QEV_MUP:
        if (in(e, MENU_W - 176, MENU_H - 31, 76, 23)) { net_hangup(); arch_reboot(); }
        if (in(e, MENU_W - 92, MENU_H - 31, 76, 23)) { net_hangup(); arch_menu(); }
        if (k >= 0) { int a = shown[k]; menu_close(); app_run(a); }
        break;
    case QEV_INACTIVE: menu_close(); break;
    case QEV_KDOWN:
        l = strlen(filter);
        if (e->ch == 27) { menu_close(); return 1; }
        if (e->ch == 13 && mhover >= H_RESTART) { net_hangup(); if (mhover == H_BIOS) arch_menu(); else arch_reboot(); }
        if (mhover >= H_RESTART && (e->key == KBD_KEY_LEFT || e->key == KBD_KEY_RIGHT)) { mhover = H_RESTART + H_BIOS - mhover; menu_draw(); return 1; }
        if (mhover >= H_RESTART && e->key == KBD_KEY_UP) { mhover = nshown ? nshown - 1 : -1; menu_draw(); return 1; }
        if (e->key == KBD_KEY_DOWN && mhover >= 0 && mhover / 5 >= (nshown - 1) / 5) { mhover = H_RESTART; menu_draw(); return 1; }
        if (e->ch == 13) { if (nshown) { int a = shown[mhover >= 0 ? mhover : 0]; menu_close(); app_run(a); } return 1; }
        if (e->key == KBD_KEY_RIGHT) { mhover = mhover + 1 < nshown ? mhover + 1 : 0; menu_draw(); return 1; }
        if (e->key == KBD_KEY_LEFT) { mhover = mhover > 0 ? mhover - 1 : nshown - 1; menu_draw(); return 1; }
        if (e->key == KBD_KEY_DOWN) { mhover = mhover < 0 ? 0 : mhover + 5 < nshown ? mhover + 5 : nshown - 1; menu_draw(); return 1; }
        if (e->key == KBD_KEY_UP) { if (mhover >= 5) mhover -= 5; menu_draw(); return 1; }
        if (e->ch == 8 && l) filter[l - 1] = 0;
        else if (e->ch >= 32 && l < 22) { filter[l] = e->ch; filter[l + 1] = 0; }
        else return 1;
        mhover = filter[0] ? 0 : -1;
        menu_draw();
        break;
    }
    return 1;
}
int shell_home(void)
{
    if (menu) { menu_close(); return 1; }
    if (expo_on) shell_overview(0);
    filter[0] = 0; mhover = -1;
    menu = qwin_open((QRX_SCREEN_W - MENU_W) / 2, QRX_SCREEN_H - BAR_H - MENU_H - 6, MENU_W, MENU_H, NULL, QWF_BORDERLESS | QWF_TOPMOST | QWF_SHELL);
    if (!menu) return 0;
    menu->handler = menu_ev; menu->alpha = 246;
    menu_draw();
    return 1;
}
void shell_home_first(void) { if (menu) { mhover = 0; menu_draw(); } }
void shell_overview(int on) { expo_on = on; peek_win = NULL; if (on) menu_close(); video_dirty(); }

/* ------------------------------------------------------------------ the mixer */
static QWin *mix;
static int mix_drag;
static void mix_close(void) { if (mix) { QWin *w = mix; mix = NULL; qwin_close(w); } }
static void mix_draw(void)
{
    QBitmap *b = &mix->bm;
    char t[24];
    qdraw_fill(b, 0, 0, 230, 84, C(SH_PANEL)); qdraw_frame(b, 0, 0, 230, 84, C(SH_HOVER));
    qdraw_text(b, 14, 8, "Volume", -1, QFONT_BOLD, C(SH_TEXT));
    snprintf(t, sizeof t, cfg.mute ? "muted" : "%d%%", cfg.volume);
    qdraw_text(b, 216 - qdraw_textw(t, -1, QFONT_UI), 8, t, -1, QFONT_UI, C(SH_DIM));
    qdraw_round(b, 14, 34, 200, 8, C(SH_HOVER));
    qdraw_round(b, 14, 34, 6 + cfg.volume * 194 / 100, 8, C(cfg.mute ? SH_DIM : SH_ACCENT));
    qdraw_round(b, 10 + cfg.volume * 194 / 100, 30, 14, 16, C(0xFFFFFF));
    knob(b, 14, 54, 70, 22, cfg.mute ? "Sound on" : "Mute", cfg.mute);
    snprintf(t, sizeof t, "%d voices", sound_voices);
    qdraw_text(b, 100, 58, t, -1, QFONT_UI, C(SH_DIM));
    qwin_damage(mix, 0, 0, 230, 84);
}
static int mix_ev(QWin *w, const QEvent *e)
{
    (void)w;
    if (e->type == QEV_INACTIVE || (e->type == QEV_KDOWN && e->ch == 27)) { mix_close(); return 1; }
    if (e->type == QEV_MDOWN && e->y >= 24 && e->y < 52) mix_drag = 1;
    if (e->type == QEV_MUP) {
        if (mix_drag) { mix_drag = 0; qsnd_beep(660, 80); }
        else if (in(e, 14, 54, 70, 22)) { cfg.mute = !cfg.mute; cfg_apply(); mix_draw(); }
    }
    if (mix_drag && (e->type == QEV_MDOWN || e->type == QEV_MMOVE)) {
        int v = (e->x - 17) * 100 / 194;
        cfg.volume = v < 0 ? 0 : v > 100 ? 100 : v; cfg.mute = 0;
        cfg_apply(); mix_draw();
    }
    return 1;
}
static void mix_open(void)
{
    if (mix) { mix_close(); return; }
    mix = qwin_open(400, QRX_SCREEN_H - BAR_H - 90, 230, 84, NULL, QWF_BORDERLESS | QWF_TOPMOST | QWF_SHELL);
    if (!mix) return;
    mix->handler = mix_ev;
    mix_draw();
}

/* ------------------------------------------------------------------ the taskbar */
static QWin *bar;
static QWin *order[24];
static int norder, bhover = -1, bhover_ticks, bw, bdirty = 1, cpu_hist[14];
#define BTN_X0 88
#define MOD_X 390
static void collect(void)                               /* buttons keep their order */
{
    QWin *w;
    int i, j;
    for (i = j = 0; i < norder; i++) {
        for (w = wm_bottom; w && w != order[i]; w = w->above) ;
        if (w && wm_listed(w)) order[j++] = w;
    }
    if (j != norder) bdirty = 1;
    norder = j;
    for (w = wm_bottom; w; w = w->above) {
        if (!wm_listed(w)) continue;
        for (i = 0; i < norder && order[i] != w; i++) ;
        if (i == norder && norder < 24) { order[norder++] = w; bdirty = 1; }
    }
    bw = norder ? (MOD_X - BTN_X0 - 4) / norder : 0;
    if (bw > 120) bw = 120;
}
static void module(int x, int w, const char *s, uint32_t line)
{
    qdraw_fill(&bar->bm, x, 4, w, BAR_H - 8, C(SH_PANEL));
    qdraw_fill(&bar->bm, x, BAR_H - 6, w, 2, C(line));
    if (s) text_c(&bar->bm, x + w / 2, 8, s, QFONT_UI, SH_TEXT);
}
static void bar_draw(void)
{
    QBitmap *b = &bar->bm;
    int i, x;
    char t[32];
    uint32_t f, tot;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    qdraw_fill(b, 0, 0, QRX_SCREEN_W, BAR_H, C(SH_BAR));
    qdraw_fill(b, 0, 0, QRX_SCREEN_W, 1, C(SH_HOVER));
    qdraw_round(b, 4, 4, 38, BAR_H - 8, C(menu ? SH_ACCENT2 : SH_ACCENT));
    text_c(b, 23, 8, "QRX", QFONT_BOLD, 0xFFFFFF);
    qdraw_round(b, 46, 4, 34, BAR_H - 8, C(expo_on ? SH_HOVER : SH_PANEL));
    for (i = 0; i < 4; i++) qdraw_fill(b, 54 + (i & 1) * 10, 9 + (i >> 1) * 8, 8, 6, C(SH_DIM));
    for (i = 0; i < norder; i++) {
        QWin *w = order[i];
        x = BTN_X0 + i * bw;
        qdraw_round(b, x, 4, bw - 4, BAR_H - 8, C(i == bhover || w->active ? SH_HOVER : SH_PANEL));
        qdraw_fill(b, x + 6, 11, 9, 9, C(w->icon));
        if (bw > 40) qdraw_text_max(b, x + 20, 8, w->title, bw - 30, QFONT_UI, C(w->minimized ? SH_DIM : SH_TEXT));
        if (w->active) qdraw_fill(b, x + (bw - 4) / 4, BAR_H - 6, (bw - 4) / 2, 2, C(SH_ACCENT));
    }
    module(MOD_X, 50, NULL, SH_GOOD);
    for (i = 0; i < 14; i++) { int h = cpu_hist[i] * 14 / 100; qdraw_fill(b, MOD_X + 4 + i * 3, BAR_H - 8 - h, 2, h + 1, C(cpu_hist[i] > 85 ? SH_WARN : SH_GOOD)); }
    qrx_meminfo(&f, &tot, NULL);
    snprintf(t, sizeof t, "%lu.%luM", (unsigned long)f / 1048576, (unsigned long)(f % 1048576) * 10 / 1048576);
    module(MOD_X + 54, 42, t, f < 1500000 ? SH_BAD : SH_WARN);
    module(MOD_X + 100, 36, "NET", net_state == NET_UP ? SH_GOOD : net_state == NET_DIALING || net_state == NET_LOGIN ? SH_WARN : SH_HOVER);
    snprintf(t, sizeof t, cfg.mute ? "mute" : "%d%%", cfg.volume);
    module(MOD_X + 140, 52, NULL, SH_ACCENT);
    qdraw_fill(b, MOD_X + 145, 13, 4, 6, C(SH_TEXT)); qdraw_line(b, MOD_X + 149, 12, MOD_X + 152, 9, C(SH_TEXT)); qdraw_line(b, MOD_X + 149, 19, MOD_X + 152, 22, C(SH_TEXT));
    qdraw_fill(b, MOD_X + 152, 9, 1, 14, C(SH_TEXT));
    qdraw_text(b, MOD_X + 158, 8, t, -1, QFONT_UI, C(SH_TEXT));
    snprintf(t, sizeof t, "%02d:%02d", tm->tm_hour, tm->tm_min);
    module(MOD_X + 196, 50, t, SH_ACCENT2);
    qwin_damage(bar, 0, 0, QRX_SCREEN_W, BAR_H);
    bdirty = 0;
}
static int bar_ev(QWin *w, const QEvent *e)
{
    int i = e->x >= BTN_X0 && bw && e->x < BTN_X0 + norder * bw ? (e->x - BTN_X0) / bw : -1;
    (void)w;
    if (e->type == QEV_LEAVE) { i = -1; peek_win = NULL; }
    if (e->type == QEV_LEAVE || e->type == QEV_MMOVE) {
        if (i != bhover) { bhover = i; bhover_ticks = 0; bdirty = 1; if (peek_win) { peek_win = i >= 0 ? order[i] : NULL; peek_x = BTN_X0 + i * bw + bw / 2; } }
        return 1;
    }
    if (e->type != QEV_MDOWN) return 1;
    peek_win = NULL; bhover_ticks = -200;
    if (e->x < 44) shell_home();
    else if (e->x < 84) shell_overview(!expo_on);
    else if (i >= 0) {
        QWin *o = order[i];
        if (e->button == QBTN_MIDDLE) { QEvent c = { QEV_CLOSE }; qwin_post(o, &c); }
        else if (o->active && !o->minimized) qwin_minimize(o, 1);
        else qwin_activate(o);
    } else if (e->x >= MOD_X && e->x < MOD_X + 96) open_tasks();
    else if (e->x >= MOD_X + 100 && e->x < MOD_X + 136) open_settings(2);
    else if (e->x >= MOD_X + 140 && e->x < MOD_X + 192) { if (e->button == QBTN_RIGHT) { cfg.mute = !cfg.mute; cfg_apply(); } else mix_open(); }
    else if (e->x >= MOD_X + 196) open_about();
    bdirty = 1;
    return 1;
}

/* ------------------------------------------------------------------ files */
typedef struct { char name[64]; int dir; long size; } Ent;
typedef struct { char path[256]; Ent *e; int n, top, sel; uint32_t click; } Files;
#define F_ROWS 15
#define F_W 420
#define F_X 84
static const struct { const char *name, *path; } vols[] = { { "SYS:", "/cd" }, { "RAM:", "/ram" }, { "VMU:", "/vmu" }, { "SD0:", "/sd" }, { "PC:", "/pc" } };
static int ent_cmp(const void *a, const void *b) { const Ent *x = a, *y = b; return x->dir != y->dir ? y->dir - x->dir : strcasecmp(x->name, y->name); }
static void files_read(QWin *w, const char *path)
{
    Files *f = w->user;
    DIR *d;
    struct dirent *e;
    char t[80];
    if (path != f->path) snprintf(f->path, sizeof f->path, "%s", path);
    f->n = f->top = 0; f->sel = -1;
    if ((d = opendir(f->path))) {
        while (f->n < 200 && (e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            snprintf(f->e[f->n].name, 64, "%s", e->d_name);
            f->e[f->n].dir = e->d_type == DT_DIR; f->e[f->n].size = 0;
            {
                char full[400];
                struct stat st;
                snprintf(full, sizeof full, "%s/%s", f->path, e->d_name);
                if (!f->e[f->n].dir && stat(full, &st) == 0) f->e[f->n].size = st.st_size;
            }
            f->n++;
        }
        closedir(d);
    }
    qsort(f->e, f->n, sizeof(Ent), ent_cmp);
    if (f->n && pad_pointer) f->sel = 0;                /* the controller's pad starts there */
    snprintf(t, sizeof t, "QRX Drive  %.60s", f->path);
    qwin_title(w, t);
}
static void files_draw(QWin *w)
{
    Files *f = w->user;
    QBitmap *b = &w->bm;
    int i, y = TITLE_H;
    char t[80];
    qdraw_fill(b, 1, y, w->w - 2, w->h - y - 1, C(SH_BG));
    qdraw_fill(b, 1, y, F_X - 6, w->h - y - 1, C(SH_PANEL));
    for (i = 0; i < 5; i++) {
        int on = !strncmp(f->path, vols[i].path, strlen(vols[i].path));
        if (on) qdraw_round(b, 5, y + 8 + i * 26, F_X - 15, 22, C(SH_HOVER));
        qdraw_text(b, 16, y + 12 + i * 26, vols[i].name, -1, QFONT_BOLD, C(on ? SH_ACCENT2 : SH_TEXT));
    }
    knob(b, 8, w->h - 32, F_X - 20, 22, "Up", 0);
    for (i = 0; i < F_ROWS && f->top + i < f->n; i++) {
        Ent *e = &f->e[f->top + i];
        int ry = y + 6 + i * 19;
        if (f->top + i == f->sel) qdraw_fill(b, F_X, ry, w->w - F_X - 14, 19, C(SH_HOVER));
        icon_draw(b, e->dir ? "drawer" : ends(e->name, ".exe") ? "windows" : "file", F_X + 4, ry + 1, 17);
        qdraw_text_max(b, F_X + 28, ry + 2, e->name, 210, QFONT_UI, C(e->dir ? SH_ACCENT2 : SH_TEXT));
        if (!e->dir) { snprintf(t, sizeof t, e->size < 10240 ? "%ld" : "%ld K", e->size < 10240 ? e->size : e->size / 1024); qdraw_text(b, w->w - 24 - qdraw_textw(t, -1, QFONT_UI), ry + 2, t, -1, QFONT_UI, C(SH_DIM)); }
    }
    if (!f->n) qdraw_text(b, F_X + 20, y + 20, "Empty, or no medium", -1, QFONT_UI, C(SH_DIM));
    if (f->n > F_ROWS) {
        int h = w->h - y - 8, k = h * F_ROWS / f->n;
        qdraw_fill(b, w->w - 9, y + 4, 5, h, C(SH_PANEL)); qdraw_fill(b, w->w - 9, y + 4 + (h - k) * f->top / (f->n - F_ROWS), 5, k, C(SH_ACCENT));
    }
    qwin_damage(w, 0, y, w->w, w->h);
}
static void files_up(QWin *w)
{
    Files *f = w->user;
    char p[256], *q;
    strcpy(p, f->path); q = strrchr(p, '/');
    if (q && q != p) { *q = 0; files_read(w, p); }
}
static void files_go(QWin *w)
{
    Files *f = w->user;
    char p[340];
    if (f->sel < 0 || f->sel >= f->n) return;
    snprintf(p, sizeof p, "%s/%s", f->path, f->e[f->sel].name);
    if (f->e[f->sel].dir) files_read(w, p); else open_file(p);
}
static int files_ev(QWin *w, const QEvent *e)
{
    Files *f = w->user;
    int max = f->n > F_ROWS ? f->n - F_ROWS : 0, i;
    switch (e->type) {
    case QEV_CLOSE: free(f->e); free(f); qwin_close(w); return 1;
    case QEV_WHEEL: f->top += e->y > 0 ? 3 : -3; break;
    case QEV_MDOWN:
        if (e->x < F_X - 6) {
            if (e->y > w->h - 34) files_up(w);
            else { i = (e->y - TITLE_H - 8) / 26; if (e->y >= TITLE_H + 8 && i < 5) files_read(w, vols[i].path); }
        } else if (e->x > w->w - 14) f->top = (e->y - TITLE_H) * (max + 1) / (w->h - TITLE_H);
        else {
            i = f->top + (e->y - TITLE_H - 6) / 19;
            if (i < f->n && i == f->sel && e->ms - f->click < 500) { f->click = 0; files_go(w); }
            else { f->sel = i < f->n ? i : -1; f->click = e->ms; }
        }
        break;
    case QEV_KDOWN:
        if (e->ch == 13) files_go(w);
        else if (e->ch == 8) files_up(w);
        else if (e->key == KBD_KEY_DOWN && f->sel < f->n - 1) f->sel++;
        else if (e->key == KBD_KEY_UP && f->sel > 0) f->sel--;
        else if (e->key == KBD_KEY_PGDOWN) f->sel = f->sel + F_ROWS < f->n ? f->sel + F_ROWS : f->n - 1;
        else if (e->key == KBD_KEY_PGUP) f->sel = f->sel > F_ROWS ? f->sel - F_ROWS : 0;
        else return 1;
        if (f->sel >= f->top + F_ROWS) f->top = f->sel - F_ROWS + 1;
        if (f->sel >= 0 && f->sel < f->top) f->top = f->sel;
        break;
    default: return 1;
    }
    max = f->n > F_ROWS ? f->n - F_ROWS : 0;
    if (f->top > max) f->top = max;
    if (f->top < 0) f->top = 0;
    files_draw(w);
    return 1;
}
int shell_by_keys(const QWin *w) { return !w || w->minimized ? 0 : w == menu ? 1 : w->handler == files_ev ? 2 : 0; }
void open_files(const char *path)
{
    Files *f = calloc(1, sizeof *f);
    QWin *w;
    if (!f || !(f->e = malloc(200 * sizeof(Ent)))) { free(f); return; }
    if (!(w = win_open("QRX Drive", F_W, F_ROWS * 19 + 12, 0, files_ev, SH_WARN))) { free(f->e); free(f); return; }
    w->user = f;
    files_read(w, path);
    files_draw(w);
}

/* ------------------------------------------------------------------ settings */
static QWin *setw;
static int spage, sfocus = -1;
static char snote[64];
static const char *const pages[] = { "Look", "Input", "Network" };
static struct { const char *label; char *text; int size; } fields[4];
static void set_draw(void)
{
    QBitmap *b = &setw->bm;
    int i, y = TITLE_H + 14, x = 108;
    char t[64];
    qdraw_fill(b, 1, TITLE_H, setw->w - 2, setw->h - TITLE_H - 1, C(SH_BG));
    qdraw_fill(b, 1, TITLE_H, 90, setw->h - TITLE_H - 1, C(SH_PANEL));
    for (i = 0; i < 3; i++) knob(b, 7, y + i * 30, 78, 24, pages[i], i == spage);
    knob(b, 7, setw->h - 34, 78, 24, "Save", 0);
    if (spage == 0) {
        qdraw_text(b, x, y, "Wallpaper", -1, QFONT_BOLD, C(SH_TEXT));
        for (i = 0; i < 4; i++) knob(b, x + (i & 1) * 116, y + 20 + (i >> 1) * 28, 110, 24, walls[i], cfg.wallpaper == i);
        snprintf(t, sizeof t, "Screen margin for televisions: %d%%", cfg.overscan);
        qdraw_text(b, x, y + 90, t, -1, QFONT_BOLD, C(SH_TEXT));
        for (i = 0; i < 5; i++) { snprintf(t, sizeof t, "%d%%", i * 3); knob(b, x + i * 46, y + 110, 42, 24, t, cfg.overscan == i * 3); }
        qdraw_text(b, x, y + 150, video_cable_text(), -1, QFONT_UI, C(SH_DIM));
    } else if (spage == 1) {
        static const char *const lay[] = { "Automatic", "Japanese", "US", "UK", "German", "French", "Italian", "Spanish" };
        qdraw_text(b, x, y, "Keyboard", -1, QFONT_BOLD, C(SH_TEXT));
        for (i = 0; i < 8; i++) knob(b, x + (i % 3) * 82, y + 20 + i / 3 * 28, 78, 24, lay[i], cfg.kbd_layout == i);
        qdraw_text(b, x, y + 112, "Mouse", -1, QFONT_BOLD, C(SH_TEXT));
        for (i = 0; i < 3; i++) { static const char *const sp[] = { "Slow", "Normal", "Fast" }; knob(b, x + i * 82, y + 132, 78, 24, sp[i], cfg.mouse_speed == i + 1); }
        knob(b, x, y + 162, 140, 24, "Swap the buttons", cfg.swap_buttons); knob(b, x + 146, y + 162, 96, 24, "Controller", 0);
        snprintf(t, sizeof t, "Mouse %s, keyboard %s, controller %s", input_have_mouse ? "yes" : "no", input_have_kbd ? "yes" : "no", input_have_pad ? "yes" : "no");
        qdraw_text(b, x, y + 200, t, -1, QFONT_UI, C(SH_DIM));
    } else {
        fields[0].label = "Number"; fields[0].text = cfg.net.number; fields[0].size = sizeof cfg.net.number;
        fields[1].label = "User"; fields[1].text = cfg.net.user; fields[1].size = sizeof cfg.net.user;
        fields[2].label = "Password"; fields[2].text = cfg.net.pass; fields[2].size = sizeof cfg.net.pass;
        fields[3].label = "DNS"; fields[3].text = cfg.net.dns; fields[3].size = sizeof cfg.net.dns;
        for (i = 0; i < 4; i++) {
            int fy = y + i * 30, tx;
            char star[50];
            qdraw_text(b, x, fy + 5, fields[i].label, -1, QFONT_UI, C(SH_TEXT));
            qdraw_round(b, x + 66, fy, 180, 24, C(SH_PANEL));
            if (sfocus == i) qdraw_frame(b, x + 66, fy, 180, 24, C(SH_ACCENT));
            memset(star, '*', sizeof star); star[strlen(fields[2].text) % 49] = 0;
            tx = qdraw_text(b, x + 74, fy + 5, i == 2 ? star : fields[i].text, -1, QFONT_UI, C(SH_TEXT));
            if (sfocus == i) qdraw_fill(b, tx + 1, fy + 5, 1, 14, C(0xFFFFFF));
        }
        knob(b, x + 66, y + 122, 180, 22, cfg.net.blind ? "Without dial tone" : "Wait for the dial tone", cfg.net.blind);
        knob(b, x + 66, y + 154, 86, 26, "Dial", net_state == NET_OFF || net_state == NET_FAILED);
        knob(b, x + 160, y + 154, 86, 26, "Hang up", net_state == NET_UP);
        qdraw_text_max(b, x, y + 192, net_text, 260, QFONT_UI, C(net_state == NET_UP ? SH_GOOD : net_state == NET_FAILED ? SH_BAD : SH_DIM));
    }
    qdraw_text(b, x, setw->h - 26, snote, -1, QFONT_UI, C(SH_DIM));
    qwin_damage(setw, 0, 0, setw->w, setw->h);
}
static int set_ev(QWin *w, const QEvent *e)
{
    int i, y = TITLE_H + 14, x = 108;
    if (e->type == QEV_CLOSE) { setw = NULL; qwin_close(w); return 1; }
    if (e->type == QEV_KDOWN && spage == 2 && sfocus >= 0) {
        char *t = fields[sfocus].text;
        int l = strlen(t);
        if (e->ch == 9) sfocus = (sfocus + 1) & 3;
        else if (e->ch == 8) { if (l) t[l - 1] = 0; }
        else if (e->ch >= 32 && l < fields[sfocus].size - 1) { t[l] = e->ch; t[l + 1] = 0; }
        net_cfg = cfg.net;
        set_draw();
        return 1;
    }
    if (e->type != QEV_MDOWN) return 1;
    for (i = 0; i < 3; i++) if (in(e, 7, y + i * 30, 78, 24)) { spage = i; sfocus = -1; }
    if (in(e, 7, w->h - 34, 78, 24)) snprintf(snote, sizeof snote, cfg_save() ? "Saved on the VMU" : "No VMU with room found");
    else if (e->x >= x) {
        snote[0] = 0;
        if (spage == 0) {
            for (i = 0; i < 4; i++) if (in(e, x + (i & 1) * 116, y + 20 + (i >> 1) * 28, 110, 24)) cfg.wallpaper = i;
            for (i = 0; i < 5; i++) if (in(e, x + i * 46, y + 110, 42, 24)) cfg.overscan = i * 3;
        } else if (spage == 1) {
            for (i = 0; i < 8; i++) if (in(e, x + (i % 3) * 82, y + 20 + i / 3 * 28, 78, 24)) cfg.kbd_layout = i;
            for (i = 0; i < 3; i++) if (in(e, x + i * 82, y + 132, 78, 24)) cfg.mouse_speed = i + 1;
            if (in(e, x, y + 162, 140, 24)) cfg.swap_buttons = !cfg.swap_buttons;
            if (in(e, x + 146, y + 162, 96, 24)) pad_help();
        } else {
            sfocus = -1;
            for (i = 0; i < 4; i++) if (in(e, x + 66, y + i * 30, 180, 24)) sfocus = i;
            if (in(e, x + 66, y + 122, 180, 22)) cfg.net.blind = !cfg.net.blind;
            net_cfg = cfg.net;
            if (in(e, x + 66, y + 154, 86, 26)) net_dial();
            if (in(e, x + 160, y + 154, 86, 26)) net_hangup();
        }
        cfg_apply();
    }
    set_draw();
    return 1;
}
void open_settings(int page)
{
    spage = page; sfocus = -1; snote[0] = 0;
    if (!setw) setw = win_open("Settings", 380, 260, QWF_NODEPTH, set_ev, SH_DIM);
    else qwin_activate(setw);
    if (setw) set_draw();
}

/* ------------------------------------------------------------------ about, tasks */
static int about_ev(QWin *w, const QEvent *e) { if (e->type == QEV_CLOSE || (e->type == QEV_KDOWN && e->ch == 27)) qwin_close(w); return 1; }
void open_about(void)
{
    static const char *const l[] = { "for the Sega Dreamcast", "", "Hitachi SH-4, 200 MHz, 16 MB; PowerVR2, 8 MB; AICA",
        "Kernel: KallistiOS, with the AROS API (exec, dos,", "intuition, graphics) for programs built for SH-4",
        "Windows (Win32) and Linux i386: x86 interpreter", "AmigaOS 3.x: 68k interpreter and system libraries", "", NULL };
    QWin *w = win_open("About QRX OS One", 350, 210, QWF_NODEPTH, about_ev, SH_ACCENT);
    time_t t = time(NULL);
    int i, y = TITLE_H + 40;
    if (!w) return;
    qdraw_fill(&w->bm, 1, TITLE_H, w->w - 2, w->h - TITLE_H - 1, C(SH_BG));
    qdraw_text(&w->bm, 20, TITLE_H + 14, "QRX OS One", -1, QFONT_BOLD, C(SH_ACCENT2));
    for (i = 0; l[i]; i++, y += 17) qdraw_text(&w->bm, 20, y, l[i], -1, QFONT_UI, C(SH_TEXT));
    qdraw_text(&w->bm, 20, y, asctime(localtime(&t)), 24, QFONT_UI, C(SH_DIM));
    qwin_damage(w, 0, 0, w->w, w->h);
}
static QWin *taskw;
static int task_ids[12];
static void tasks_draw(void)
{
    QBitmap *b = &taskw->bm;
    QProc *p;
    uint32_t f, t, vf;
    int n = 0, y = TITLE_H + 8;
    char s[96];
    qdraw_fill(b, 1, TITLE_H, taskw->w - 2, taskw->h - TITLE_H - 1, C(SH_BG));
    qrx_meminfo(&f, &t, &vf);
    snprintf(s, sizeof s, "CPU %d%%   memory %lu KB free   video %lu KB free", qrx_cpu_load(), (unsigned long)f / 1024, (unsigned long)vf / 1024);
    qdraw_text(b, 12, y, s, -1, QFONT_UI, C(SH_DIM));
    y += 24;
    for (p = proc_list; p && n < 9; p = p->next) {
        if (p->done) continue;
        task_ids[n++] = p->id;
        qdraw_text_max(b, 12, y + 3, p->name, 130, QFONT_BOLD, C(SH_TEXT));
        qdraw_text(b, 150, y + 3, p->kind, -1, QFONT_UI, C(SH_ACCENT2));
        snprintf(s, sizeof s, "%lu KB", (unsigned long)(p->image_size + p->mem_used) / 1024);
        qdraw_text(b, 218, y + 3, s, -1, QFONT_UI, C(SH_DIM));
        knob(b, 286, y, 50, 20, "Stop", 0);
        y += 24;
    }
    task_ids[n] = 0;
    if (!n) qdraw_text(b, 12, y, "No program is running.", -1, QFONT_UI, C(SH_DIM));
    qwin_damage(taskw, 0, 0, taskw->w, taskw->h);
}
static int tasks_ev(QWin *w, const QEvent *e)
{
    if (e->type == QEV_CLOSE) { taskw = NULL; qwin_close(w); return 1; }
    if (e->type == QEV_MDOWN && e->x >= 286 && e->y >= TITLE_H + 32) {
        int i = (e->y - TITLE_H - 32) / 24, k;
        QProc *p;
        for (k = 0; k < i && task_ids[k]; k++) ;
        for (p = proc_list; p; p = p->next) if (p->id == task_ids[k] && !p->done) qrx_kill(p);
    }
    return 1;
}
void open_tasks(void)
{
    if (taskw) { qwin_activate(taskw); return; }
    taskw = win_open("Tasks", 346, 260, 0, tasks_ev, SH_GOOD);
    if (taskw) tasks_draw();
}

/* ------------------------------------------------------------------ keys, clock tick */
int shell_hotkey(const QEvent *e)
{
    if (e->type != QEV_KDOWN) return 0;
    if (e->ch == 27 && expo_on) { shell_overview(0); return 1; }
    if ((e->mods & QMOD_CTRL) && e->key == KBD_KEY_ESCAPE) { shell_home(); return 1; }
    if ((e->mods & QMOD_META) && e->key == KBD_KEY_SPACE) { shell_home(); return 1; }
    if ((e->mods & QMOD_ALT) && e->key == KBD_KEY_TAB) {
        QWin *w;
        for (w = wm_bottom; w; w = w->above) if (wm_listed(w) && !w->minimized) { qwin_activate(w); break; }
        return 1;
    }
    if ((e->mods & QMOD_ALT) && e->key == KBD_KEY_F4 && wm_active) { QEvent c = { QEV_CLOSE }; qwin_post(wm_active, &c); return 1; }
    if ((e->mods & QMOD_ALT) && e->key == KBD_KEY_F3) { shell_overview(!expo_on); return 1; }
    if ((e->mods & (QMOD_CTRL | QMOD_ALT)) == (QMOD_CTRL | QMOD_ALT) && e->key == KBD_KEY_T) { terminal_open(NULL); return 1; }
    return 0;
}
void shell_tick(void)
{
    static uint32_t slow;
    static int corner = 1, nstate = -1;
    static QWin *act;
    uint32_t t = qrx_ms();
    if (err_new) err_show();
    qrx_lock();
    collect();
    if (act != wm_active) { act = wm_active; bdirty = 1; }
    if (nstate != net_state) { nstate = net_state; bdirty = 1; if (setw && spage == 2) set_draw(); }
    if (bhover >= 0 && bhover < norder && ++bhover_ticks == 25) { peek_win = order[bhover]; peek_x = BTN_X0 + bhover * bw + bw / 2; video_dirty(); }
    if (wm_mx < 2 && wm_my < 2 && !wm_buttons) { if (!corner) { corner = 1; shell_overview(!expo_on); } } else if (wm_mx > 20 || wm_my > 20) corner = 0;
    if (t - slow >= 1000) {
        memmove(cpu_hist, cpu_hist + 1, 13 * sizeof(int));
        cpu_hist[13] = qrx_cpu_load();
        slow = t; bdirty = 1;
        if (taskw) tasks_draw();
    }
    if (bdirty) bar_draw();
    qrx_unlock();
}
extern const uint8_t icon_data[];
void shell_init(void)
{
    icons = icon_data; nicons = icons[0];
    bar = qwin_open(0, QRX_SCREEN_H - BAR_H, QRX_SCREEN_W, BAR_H, NULL, QWF_BORDERLESS | QWF_TOPMOST | QWF_NOFOCUS | QWF_SHELL);
    bar->handler = bar_ev; bar->alpha = 240;
    desk_init();
    bar_draw();
}
